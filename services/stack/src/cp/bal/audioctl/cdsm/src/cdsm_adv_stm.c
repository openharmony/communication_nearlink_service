/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include "cdsm_adv_stm.h"

#include "cdsm_tbl.h"
#include "cdsm_adv_adapter.h"
#include "cp_worker.h"
#include "cpfwk_log.h"
#include "nlstk_public_define.h"
#include "time_utils.h"

/*
 * 状态机只在CP线程处理事件，DEVD结果由适配层投递后继续推进。
 * advStm.state记录内部执行阶段，advState记录最近上报Service的状态；两者独立更新。
 */
typedef bool (*CdsmAdvStmDispatch)(CdsmCoopSet_S *, CdsmAdvStmParam_S);

static bool CdsmBeginStart(CdsmCoopSet_S *set);
static bool CdsmBeginRound(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode);
static bool CdsmSubmitDisable(CdsmCoopSet_S *set);
static bool CdsmBeginDisable(CdsmCoopSet_S *set);
static bool CdsmBeginReconfigure(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E targetMode);
static bool CdsmBeginRemove(CdsmCoopSet_S *set);
static bool CdsmFinishStopAfterDisable(CdsmCoopSet_S *set, uint32_t result);
static bool CdsmRestartAfterDisable(CdsmCoopSet_S *set);

static const char *CdsmAdvStateName(CdsmAdvStmState_E state)
{
    static const char * const names[CDSM_ADV_STM_STATE_BUTT] = {
        "IDLE", "STARTING", "RUNNING", "STOPPING", "RECONFIGURING", "REMOVING",
    };
    return (uint32_t)state < CDSM_ADV_STM_STATE_BUTT ? names[state] : "INVALID";
}

static void CdsmAdvTransition(CdsmCoopSet_S *set, CdsmAdvStmState_E next)
{
    if (set->advStm.state == next) {
        return;
    }
    CP_LOG_INFO("[CDSM] adv transition, gid: %u, handle: %u, from: %s, to: %s",
        set->gid, set->advHandle, CdsmAdvStateName(set->advStm.state), CdsmAdvStateName(next));
    // 内部迁移不自动通知Service，由事件处理函数选择上报时机。
    set->advStm.state = next;
}

// timerfd到期后仍需CP事件循环执行回调；其他结果可能先处理，因此也检查绝对截止时间。
// 返回true表示应结束本轮，停播仍需结果确认。
static bool CdsmShouldEndRound(const CdsmCoopSet_S *set)
{
    return set->advStm.isNeedEndAdv || DP_GetMonoTimeMs() >= set->advStm.deadlineMs;
}

bool CdsmStartInviteAdvTimer(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN(set != NULL, false, "[CDSM] coop set is null");
    // 90秒包含开启等待时间；重复请求和改频沿用本轮计时，不延长邀请窗口。
    if (set->timer != CDSM_TIMER_NO_USED_HANDLE) {
        CP_LOG_INFO("[CDSM] keep existing invite timer, gid: %u, timer: %d", set->gid, set->timer);
        return true;
    }
    SDF_TimerParam param = {.expires = CDSM_ADV_TIMEOUT_MS, .period = false,
        .callback = CdsmInviteAdvTimeoutCbk, .args = set};
    uint32_t ret = CP_TimerAdd(&set->timer, &param);
    if (ret != SDF_OK) {
        set->timer = CDSM_TIMER_NO_USED_HANDLE;
        CP_LOG_ERROR("[CDSM] lifetime timer failed, gid: %u, result: %u", set->gid, ret);
        return false;
    }
    set->advStm.deadlineMs = DP_GetMonoTimeMs() + CDSM_ADV_TIMEOUT_MS;
    CP_LOG_INFO("[CDSM] start invite timer, gid: %u, timer: %d, timeout: %lu ms, deadline: %llu ms",
        set->gid, set->timer, CDSM_ADV_TIMEOUT_MS, (unsigned long long)set->advStm.deadlineMs);
    return true;
}

void CdsmDelInviteAdvTimer(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    if (set->timer != CDSM_TIMER_NO_USED_HANDLE) {
        CP_LOG_INFO("[CDSM] cancel invite timer, gid: %u, timer: %d, handle: %u, state: %s",
            set->gid, set->timer, set->advHandle, CdsmAdvStateName(set->advStm.state));
        CP_TimerDel(set->timer);
        set->timer = CDSM_TIMER_NO_USED_HANDLE;
    }
}

/* 启动和清理失败通过STOPPED/RUNNING标记及result上报；Service不区分内部失败阶段。 */
static void CdsmReportCommandFailure(CdsmCoopSet_S *set, uint32_t result)
{
    // Disable失败仍未确认停播，Remove失败则广播已停止；Service只接收运行标记。
    NLSTK_CdsmAdvState_E state = set->advStm.state == CDSM_ADV_STM_REMOVING ?
        CDSM_ADV_STATE_STOPPED : CDSM_ADV_STATE_RUNNING;
    CP_LOG_ERROR("[CDSM] adv command failed, gid: %u, handle: %u, state: %d, result: %u",
        set->gid, set->advHandle, set->advStm.state, result);
    CdsmNotifyAdvState(set, state, result);
}

static bool CdsmFinishRemove(CdsmCoopSet_S *set)
{
    CdsmDelInviteAdvTimer(set);
    CdsmAdvTransition(set, CDSM_ADV_STM_IDLE);
    set->advHandle = INVALID_ADV_HANDLE;
    set->advStm.isNeedEndAdv = false;
    set->advStm.deadlineMs = 0;
    const bool startPending = set->advStm.isStartPending;
    set->advStm.isStartPending = false;
    // 已上报STOPPED时不重复通知。
    if (set->advState != CDSM_ADV_STATE_STOPPED) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    }
    if (set->deletePending) {
        // 这里可能同步释放set，之后不能再访问该合作集。
        CdsmDeleteCoopSet(set->gid);
        return true;
    }
    if (startPending) {
        return CdsmBeginRound(set, set->advStm.targetMode);
    }
    return true;
}

static bool CdsmBeginRemove(CdsmCoopSet_S *set)
{
    // 结束旧轮次；Remove成功前保留句柄，新的Start只能等待清理完成。
    CdsmDelInviteAdvTimer(set);
    set->advStm.isNeedEndAdv = true;
    CdsmAdvTransition(set, CDSM_ADV_STM_REMOVING);
    if (set->advHandle == INVALID_ADV_HANDLE) {
        return CdsmFinishRemove(set);
    }
    uint32_t ret = CdsmAdvAdapterRemove(set->advHandle);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmReportCommandFailure(set, ret);
        return false;
    }
    return true;
}

static bool CdsmSubmitDisable(CdsmCoopSet_S *set)
{
    if (set->advHandle == INVALID_ADV_HANDLE) {
        return CdsmBeginRemove(set);
    }
    uint32_t ret = CdsmAdvAdapterDisable(set->advHandle);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmReportCommandFailure(set, ret);
        return false;
    }
    return true;
}

static bool CdsmBeginDisable(CdsmCoopSet_S *set)
{
    // STOPPING只用于结束本轮，改频关闭当前广播时保持RECONFIGURING。
    CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
    return CdsmSubmitDisable(set);
}

static bool CdsmBeginReconfigure(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E targetMode)
{
    if (set->advStm.targetMode == targetMode) {
        return true;
    }
    const CdsmAdvStmState_E previousState = set->advStm.state;
    set->advStm.targetMode = targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
    if (set->advState != CDSM_ADV_STATE_RUNNING) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_RUNNING, NLSTK_ERRCODE_SUCCESS);
    }
    // STARTING等待Enable，收到结果后才允许关闭当前广播。
    if (previousState == CDSM_ADV_STM_STARTING) {
        return true;
    }
    return CdsmSubmitDisable(set);
}

/*
 * 处理启动尚未提交成功的失败。needNewHandle表示本次需要新建句柄；
 * 复用句柄已有DEVD资源，须经Remove收尾，不能当作未提交的新节点直接释放。
 */
static void CdsmHandleStartFailure(CdsmCoopSet_S *set, bool needNewHandle, uint32_t result)
{
    CP_LOG_ERROR("[CDSM] handle adv start failure, gid: %u, handle: %u, new handle: %u, result: %u",
        set->gid, set->advHandle, needNewHandle, result);
    CdsmDelInviteAdvTimer(set);
    set->advStm.isNeedEndAdv = true;
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, result);
    if (!needNewHandle) {
        (void)CdsmBeginRemove(set);
        return;
    }
    // 通过公开DEVD接口回收本次已创建的句柄；迟到回调会因句柄已清空而被忽略。
    if (set->advHandle != INVALID_ADV_HANDLE) {
        uint32_t removeRet = CdsmAdvAdapterRemove(set->advHandle);
        if (removeRet != NLSTK_ERRCODE_SUCCESS) {
            CP_LOG_WARN("[CDSM] release failed start handle, gid: %u, handle: %u, result: %u",
                set->gid, set->advHandle, removeRet);
        }
    }
    (void)CdsmFinishRemove(set);
}

static bool CdsmBeginStart(CdsmCoopSet_S *set)
{
    if (CdsmShouldEndRound(set)) {
        CP_LOG_INFO("[CDSM] skip adv start: stopped or expired, gid: %u, end current round: %u",
            set->gid, set->advStm.isNeedEndAdv);
        return CdsmBeginRemove(set);
    }
    bool needNewHandle = set->advHandle == INVALID_ADV_HANDLE;
    if (needNewHandle) {
        set->advHandle = CdsmAdvAdapterCreateHandle();
    }
    if (set->advHandle == INVALID_ADV_HANDLE) {
        CdsmHandleStartFailure(set, needNewHandle, NLSTK_ERRCODE_FAIL);
        return false;
    }
    set->advStm.mode = set->advStm.targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_STARTING);
    uint32_t ret = CdsmAdvAdapterStart(set);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmHandleStartFailure(set, needNewHandle, ret);
        return false;
    }
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_RUNNING, ret);
    return true;
}

// DEVD已校验BTC的终止事件；广播已被动停止，本轮只需移除句柄，不再关闭或重配。
static bool CdsmHandleAdvTermination(CdsmCoopSet_S *set)
{
    set->advStm.isNeedEndAdv = true;
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    return CdsmBeginRemove(set);
}

static bool CdsmBeginRound(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode)
{
    CP_CHECK_LOG_RETURN(!set->deletePending, false, "[CDSM] group is being removed, gid: %u", set->gid);
    set->advStm.targetMode = mode;
    // 新一轮从IDLE启动；收尾期间保存的Start也必须等旧句柄清理完成。
    set->advStm.isNeedEndAdv = false;
    if (!CdsmStartInviteAdvTimer(set)) {
        set->advStm.isNeedEndAdv = true;
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_FAIL);
        return false;
    }
    return CdsmBeginStart(set);
}

static bool CdsmIdleState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    if (event.what == CDSM_ADV_STM_START_REQUEST) {
        return CdsmBeginRound(set, event.mode);
    }
    CP_LOG_INFO("[CDSM] no adv operation while idle, gid: %u, event: %d", set->gid, event.what);
    if (event.what == CDSM_ADV_STM_STOP_REQUEST) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    }
    return true;
}

static bool CdsmEnabledResult(CdsmCoopSet_S *set, uint32_t result)
{
    // 首次开启与改频重开共用此结果处理；等待期间可能已收到Stop、到期或最新模式。
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CP_LOG_ERROR("[CDSM] adv enable failed, gid: %u, handle: %u, result: %u", set->gid, set->advHandle, result);
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, result);
        return CdsmBeginRemove(set);
    }
    if (CdsmShouldEndRound(set)) {
        set->advStm.isNeedEndAdv = true;
        return CdsmBeginDisable(set);
    }
    if (set->advStm.mode != set->advStm.targetMode) {
        CP_LOG_INFO("[CDSM] disable outdated adv mode, gid: %u, mode: %d, target: %d",
            set->gid, set->advStm.mode, set->advStm.targetMode);
        CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
        return CdsmSubmitDisable(set);
    }
    CdsmAdvTransition(set, CDSM_ADV_STM_RUNNING);
    CP_LOG_INFO("[CDSM] invite adv enabled, gid: %u, handle: %u, mode: %d",
        set->gid, set->advHandle, set->advStm.mode);
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_RUNNING, result);
    return true;
}

static bool CdsmStartingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_CHANGE_REQUEST:
            return CdsmBeginReconfigure(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            set->advStm.isNeedEndAdv = true;
            CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
            // 开启已提交，先保留本轮结束决定，等Enable结果到达后再关闭，避免命令重叠。
            return true;
        case CDSM_ADV_STM_ENABLE_RESULT:
            return CdsmEnabledResult(set, event.result);
        default:
            CP_LOG_INFO("[CDSM] ignore event while starting, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
}

static bool CdsmRunningState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_CHANGE_REQUEST:
            if (set->advStm.mode == event.mode) {
                CP_LOG_INFO("[CDSM] skip unchanged adv mode, gid: %u, mode: %d", set->gid, event.mode);
                return true;
            }
            // 改频请求到达即进入RECONFIGURING；关闭旧参数的回调只负责推进该状态。
            return CdsmBeginReconfigure(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            set->advStm.isNeedEndAdv = true;
            return CdsmBeginDisable(set);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmHandleAdvTermination(set);
        default:
            CP_LOG_INFO("[CDSM] ignore event while running, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
}

static bool CdsmFinishStopAfterDisable(CdsmCoopSet_S *set, uint32_t result)
{
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CdsmReportCommandFailure(set, result);
        return false;
    }
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, result);
    return CdsmBeginRemove(set);
}

static bool CdsmRestartAfterDisable(CdsmCoopSet_S *set)
{
    set->advStm.mode = set->advStm.targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_RUNNING, NLSTK_ERRCODE_SUCCESS);
    uint32_t ret = CdsmAdvAdapterStart(set);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmHandleStartFailure(set, false, ret);
        return false;
    }
    return true;
}

static bool CdsmSavePendingStart(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode)
{
    CP_CHECK_LOG_RETURN(!set->deletePending, false,
        "[CDSM] reject pending start: group deletion pending, gid: %u", set->gid);
    set->advStm.isStartPending = true;
    set->advStm.targetMode = mode;
    CP_LOG_INFO("[CDSM] defer new round until cleanup completes, gid: %u, handle: %u, state: %s, mode: %d",
        set->gid, set->advHandle, CdsmAdvStateName(set->advStm.state), mode);
    return true;
}

static bool CdsmStoppingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_START_REQUEST:
            return CdsmSavePendingStart(set, event.mode);
        case CDSM_ADV_STM_CHANGE_REQUEST:
            CP_LOG_INFO("[CDSM] ignore mode change after stop, gid: %u, mode: %d", set->gid, event.mode);
            return true;
        case CDSM_ADV_STM_STOP_REQUEST:
            set->advStm.isStartPending = false;
            CP_LOG_INFO("[CDSM] cancel pending start while stopping, gid: %u, handle: %u",
                set->gid, set->advHandle);
            return true;
        case CDSM_ADV_STM_TIMEOUT:
            // 旧轮次到期不取消后续显式Start，且不重复提交Disable。
            return true;
        case CDSM_ADV_STM_ENABLE_RESULT:
            if (event.result != NLSTK_ERRCODE_SUCCESS) {
                CP_LOG_ERROR("[CDSM] enable failed while stopping, gid: %u, result: %u", set->gid, event.result);
                return CdsmBeginRemove(set);
            }
            // 迟到的开启结果不能覆盖已接受的停止目标。
            return CdsmBeginDisable(set);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmHandleAdvTermination(set);
        case CDSM_ADV_STM_DISABLE_RESULT:
            return CdsmFinishStopAfterDisable(set, event.result);
        default:
            CP_LOG_INFO("[CDSM] ignore event while stopping, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
}

static bool CdsmReconfiguringState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_CHANGE_REQUEST:
            if (set->advStm.targetMode == event.mode) {
                return true;
            }
            set->advStm.targetMode = event.mode;
            CP_LOG_INFO("[CDSM] merge mode while reconfiguring, gid: %u, mode: %d", set->gid, event.mode);
            return true;
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            // 旧广播关闭或新模式开启仍在途，等对应结果后继续结束本轮。
            set->advStm.isNeedEndAdv = true;
            CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
            return true;
        case CDSM_ADV_STM_DISABLE_RESULT:
            if (event.result != NLSTK_ERRCODE_SUCCESS) {
                CdsmReportCommandFailure(set, event.result);
                return false;
            }
            // 即使TIMEOUT尚未执行，超过固定截止时间也不能重开。
            if (CdsmShouldEndRound(set)) {
                return CdsmFinishStopAfterDisable(set, event.result);
            }
            return CdsmRestartAfterDisable(set);
        case CDSM_ADV_STM_ENABLE_RESULT:
            return CdsmEnabledResult(set, event.result);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmHandleAdvTermination(set);
        default:
            CP_LOG_INFO("[CDSM] ignore event while reconfiguring, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
}

static bool CdsmRemovingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_START_REQUEST:
            return CdsmSavePendingStart(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
            set->advStm.isStartPending = false;
            CP_LOG_INFO("[CDSM] cancel pending start while removing, gid: %u, handle: %u",
                set->gid, set->advHandle);
            return true;
        case CDSM_ADV_STM_REMOVE_RESULT:
            if (event.result == NLSTK_ERRCODE_SUCCESS) {
                return CdsmFinishRemove(set);
            }
            CdsmReportCommandFailure(set, event.result);
            return false;
        default:
            CP_LOG_INFO("[CDSM] ignore event while removing, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
}

bool CdsmAdvStmCall(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    static const CdsmAdvStmDispatch dispatch[CDSM_ADV_STM_STATE_BUTT] = {
        [CDSM_ADV_STM_IDLE] = CdsmIdleState,
        [CDSM_ADV_STM_STARTING] = CdsmStartingState,
        [CDSM_ADV_STM_RUNNING] = CdsmRunningState,
        [CDSM_ADV_STM_STOPPING] = CdsmStoppingState,
        [CDSM_ADV_STM_RECONFIGURING] = CdsmReconfiguringState,
        [CDSM_ADV_STM_REMOVING] = CdsmRemovingState,
    };
    CP_CHECK_LOG_RETURN(set != NULL, false, "[CDSM] coop set is null");
    CP_CHECK_LOG_RETURN((uint32_t)set->advStm.state < CDSM_ADV_STM_STATE_BUTT &&
        (uint32_t)event.what < CDSM_ADV_STM_EVENT_BUTT, false, "[CDSM] invalid adv state/event");
    if (event.what == CDSM_ADV_STM_START_REQUEST || event.what == CDSM_ADV_STM_CHANGE_REQUEST) {
        CP_CHECK_LOG_RETURN(event.mode == CDSM_ADV_MODE_DEFAULT || event.mode == CDSM_ADV_MODE_LONG,
            false, "[CDSM] invalid adv mode: %d", event.mode);
    }
    CP_LOG_INFO("[CDSM] adv stm, gid: %u, handle: %u, state: %d, event: %d, mode: %d, target: %d, "
        "end current round: %u, start pending: %u, result: %u", set->gid, set->advHandle,
        set->advStm.state, event.what, set->advStm.mode, set->advStm.targetMode,
        set->advStm.isNeedEndAdv, set->advStm.isStartPending, event.result);
    return dispatch[set->advStm.state](set, event);
}

bool CdsmStartAdv(SLE_Addr_S *addr, NLSTK_CdsmAdvMode_E mode)
{
    CP_CHECK_LOG_RETURN(addr != NULL, false, "[CDSM] addr is null");
    CdsmCoopSet_S *set = CdsmFindCoopSetByAddr(addr);
    return CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_START_REQUEST, .mode = mode});
}

bool CdsmStopAdv(CdsmCoopSet_S *set)
{
    return CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_STOP_REQUEST});
}

void CdsmChangeAdvInterval(uint32_t gid, NLSTK_CdsmAdvMode_E mode)
{
    CdsmCoopSet_S *set = CdsmFindCoopSetById(gid);
    (void)CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_CHANGE_REQUEST, .mode = mode});
}

void CdsmInviteAdvTimeoutCbk(void *arg)
{
    CdsmCoopSet_S *set = arg;
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    CP_LOG_INFO("[CDSM] invite timer expired, gid: %u, timer: %d, handle: %u, state: %s",
        set->gid, set->timer, set->advHandle, CdsmAdvStateName(set->advStm.state));
    // 单次定时器已触发，先使句柄失效；TIMEOUT请求结束本轮，不能当作停播成功。
    set->timer = CDSM_TIMER_NO_USED_HANDLE;
    (void)CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_TIMEOUT});
}

void CdsmAdvStmInit(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    set->advStm = (CdsmAdvStmContext_S){
        .state = CDSM_ADV_STM_IDLE,
        .mode = CDSM_ADV_MODE_DEFAULT,
        .targetMode = CDSM_ADV_MODE_DEFAULT,
        .isNeedEndAdv = false,
        .deadlineMs = 0,
        .isStartPending = false,
    };
    set->advHandle = INVALID_ADV_HANDLE;
    set->timer = CDSM_TIMER_NO_USED_HANDLE;
    set->advState = CDSM_ADV_STATE_STOPPED;
}

// 此处只复位本地上下文；外层ResetCdsmAdv另行清理DEVD节点，单集合删除须先走正常收尾。
void CdsmAdvStmReset(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    bool notifyStopped = set->advState != CDSM_ADV_STATE_STOPPED;
    CdsmDelInviteAdvTimer(set);
    CdsmAdvTransition(set, CDSM_ADV_STM_IDLE);
    CdsmAdvStmInit(set);
    if (notifyStopped) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    }
}
