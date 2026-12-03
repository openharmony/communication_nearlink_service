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
static bool CdsmSubmitDisable(CdsmCoopSet_S *set);
static bool CdsmBeginDisable(CdsmCoopSet_S *set);
static bool CdsmBeginReconfigure(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode);
static bool CdsmBeginRemove(CdsmCoopSet_S *set);
static bool CdsmDisabledResult(CdsmCoopSet_S *set, uint32_t result);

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

// TIMEOUT任务可能仍在排队，因此也检查绝对截止时间；返回true表示应结束本轮，停播仍需结果确认。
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

/* 明确的启动失败由CdsmHandleStartFailure/CdsmEnabledResult上报FAILED；清理失败只表示结果尚未成功。 */
static void CdsmReportCommandFailure(CdsmCoopSet_S *set, uint32_t result)
{
    NLSTK_CdsmAdvState_E state = set->advStm.state == CDSM_ADV_STM_REMOVING ?
        CDSM_ADV_STATE_REMOVE_FAILED : CDSM_ADV_STATE_STOP_FAILED;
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
    // 本函数保留明确启动失败的FAILED；已上报STOPPED时不重复通知。
    if (set->advState != CDSM_ADV_STATE_FAILED && set->advState != CDSM_ADV_STATE_STOPPED) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    }
    if (set->deletePending) {
        // 这里可能同步释放set，之后不能再访问该合作集。
        CdsmDeleteCoopSet(set->gid);
    }
    return true;
}

static bool CdsmBeginRemove(CdsmCoopSet_S *set)
{
    // 进入资源清理后不再重开；Remove成功或确认节点不存在时才清空句柄。
    CdsmDelInviteAdvTimer(set);
    set->advStm.isNeedEndAdv = true;
    CdsmAdvTransition(set, CDSM_ADV_STM_REMOVING);
    CdsmAdvAdapterState_E state = CdsmAdvAdapterGetState(set->advHandle);
    if (state == CDSM_ADV_ADAPTER_ABSENT) {
        CP_LOG_INFO("[CDSM] skip adv remove: node already absent, gid: %u, handle: %u", set->gid, set->advHandle);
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
    CdsmAdvAdapterState_E state = CdsmAdvAdapterGetState(set->advHandle);
    if (state == CDSM_ADV_ADAPTER_ABSENT) {
        CP_LOG_INFO("[CDSM] skip adv disable: node absent, gid: %u, handle: %u", set->gid, set->advHandle);
        return CdsmBeginRemove(set);
    }
    if (state == CDSM_ADV_ADAPTER_DISABLED) {
        CP_LOG_INFO("[CDSM] skip adv disable: already disabled, gid: %u, handle: %u", set->gid, set->advHandle);
        return CdsmDisabledResult(set, NLSTK_ERRCODE_SUCCESS);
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
    // 关闭当前广播供停止或改频使用；isNeedEndAdv只表示结束本轮，改频不置位。
    const bool alreadyStopping = set->advStm.state == CDSM_ADV_STM_STOPPING ||
        set->advState == CDSM_ADV_STATE_STOPPING;
    CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
    if (!alreadyStopping) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPING, NLSTK_ERRCODE_SUCCESS);
    }
    return CdsmSubmitDisable(set);
}

static bool CdsmBeginReconfigure(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode)
{
    if (set->advStm.mode == mode && set->advStm.targetMode == mode) {
        return true;
    }
    const CdsmAdvStmState_E previousState = set->advStm.state;
    set->advStm.targetMode = mode;
    CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
    if (set->advState != CDSM_ADV_STATE_RECONFIGURING) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_RECONFIGURING, NLSTK_ERRCODE_SUCCESS);
    }
    // STARTING等待Enable，STOPPING等待Disable；两者均不能并发提交Disable。
    if (previousState == CDSM_ADV_STM_STARTING || previousState == CDSM_ADV_STM_STOPPING ||
        previousState == CDSM_ADV_STM_RECONFIGURING) {
        return true;
    }
    return CdsmSubmitDisable(set);
}

/*
 * 处理启动尚未提交成功的失败。newHandle表示本次需要新建句柄；
 * 复用句柄已有DEVD资源，须经Remove收尾，不能当作未提交的新节点直接释放。
 */
static void CdsmHandleStartFailure(CdsmCoopSet_S *set, bool newHandle, uint32_t result)
{
    CP_LOG_ERROR("[CDSM] handle adv start failure, gid: %u, handle: %u, new handle: %u, result: %u",
        set->gid, set->advHandle, newHandle, result);
    CdsmDelInviteAdvTimer(set);
    set->advStm.isNeedEndAdv = true;
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_FAILED, result);
    if (!newHandle) {
        (void)CdsmBeginRemove(set);
        return;
    }
    // 请求尚未进入DEVD队列，此时没有异步任务持有新节点。
    if (set->advHandle != INVALID_ADV_HANDLE) {
        CdsmAdvAdapterReleaseHandle(set->advHandle);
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
    bool newHandle = set->advHandle == INVALID_ADV_HANDLE;
    if (newHandle) {
        set->advHandle = CdsmAdvAdapterCreateHandle();
    }
    set->advStm.mode = set->advStm.targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_STARTING);
    if (set->advHandle == INVALID_ADV_HANDLE) {
        CdsmHandleStartFailure(set, newHandle, NLSTK_ERRCODE_FAIL);
        return false;
    }
    uint32_t ret = CdsmAdvAdapterStart(set);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmHandleStartFailure(set, newHandle, ret);
        return false;
    }
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STARTING, ret);
    return true;
}

// DEVD已校验BTC的终止事件；广播已被动停止，本轮只需移除句柄，不再关闭或重配。
static bool CdsmHandleAdvTermination(CdsmCoopSet_S *set)
{
    set->advStm.isNeedEndAdv = true;
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    return CdsmBeginRemove(set);
}

static bool CdsmIdleState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    if (event.what != CDSM_ADV_STM_START_REQUEST) {
        CP_LOG_INFO("[CDSM] no adv operation while idle, gid: %u, event: %d", set->gid, event.what);
        if (event.what == CDSM_ADV_STM_STOP_REQUEST) {
            CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
        }
        return true;
    }
    CP_CHECK_LOG_RETURN(!set->deletePending, false, "[CDSM] group is being removed, gid: %u", set->gid);
    set->advStm.targetMode = event.mode;
    // 仅IDLE接受新一轮Start并清除旧结束决定，其他状态的重复Start不能撤销结束决定。
    set->advStm.isNeedEndAdv = false;
    if (!CdsmStartInviteAdvTimer(set)) {
        set->advStm.isNeedEndAdv = true;
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_FAILED, NLSTK_ERRCODE_FAIL);
        return false;
    }
    return CdsmBeginStart(set);
}

static bool CdsmEnabledResult(CdsmCoopSet_S *set, uint32_t result)
{
    // 首次开启与改频重开共用此结果处理；等待期间可能已收到Stop、到期或最新模式。
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CP_LOG_ERROR("[CDSM] adv enable failed, gid: %u, handle: %u, result: %u", set->gid, set->advHandle, result);
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_FAILED, result);
        return CdsmBeginRemove(set);
    }
    if (CdsmShouldEndRound(set) || set->advStm.mode != set->advStm.targetMode) {
        CP_LOG_INFO("[CDSM] disable newly enabled adv, gid: %u, end current round: %u, mode: %d, target: %d",
            set->gid, set->advStm.isNeedEndAdv, set->advStm.mode, set->advStm.targetMode);
        if (set->advStm.state == CDSM_ADV_STM_RECONFIGURING) {
            return CdsmSubmitDisable(set);
        }
        return CdsmBeginDisable(set);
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
            CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPING, NLSTK_ERRCODE_SUCCESS);
            // 开启已提交，先保留本轮结束决定，等Enable结果到达后再关闭，避免命令重叠。
            return true;
        case CDSM_ADV_STM_TERMINATED:
            return CdsmHandleAdvTermination(set);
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

static bool CdsmDisabledResult(CdsmCoopSet_S *set, uint32_t result)
{
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CdsmReportCommandFailure(set, result);
        return false;
    }
    // 先判断是否结束本轮；只有未请求停止且未到期时，才按最新模式重开。
    if (CdsmShouldEndRound(set)) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, result);
        return CdsmBeginRemove(set);
    }
    set->advStm.mode = set->advStm.targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_RECONFIGURING, NLSTK_ERRCODE_SUCCESS);
    uint32_t ret = CdsmAdvAdapterStart(set);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmHandleStartFailure(set, false, ret);
        return false;
    }
    return true;
}

static bool CdsmStoppingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_CHANGE_REQUEST:
            // 结束本轮的Stop优先；仍在同一轮时，改频立即进入RECONFIGURING并等待关闭回调。
            if (set->advStm.isNeedEndAdv) {
                set->advStm.targetMode = event.mode;
                CP_LOG_INFO("[CDSM] merge mode while stopping, gid: %u, mode: %d", set->gid, event.mode);
                return true;
            }
            return CdsmBeginReconfigure(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            // 重复Stop或到期只保留结束决定，不重复提交Disable。
            set->advStm.isNeedEndAdv = true;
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
            return CdsmDisabledResult(set, event.result);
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
            // 新模式开启已提交，结束本轮也须等Enable结果后再关闭，不能直接移除句柄。
            set->advStm.isNeedEndAdv = true;
            CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
            CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPING, NLSTK_ERRCODE_SUCCESS);
            return true;
        case CDSM_ADV_STM_DISABLE_RESULT:
            return CdsmDisabledResult(set, event.result);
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
    // Remove未确认前保留旧句柄，拒绝新Start并忽略重复Stop，避免重叠移除。
    if (event.what == CDSM_ADV_STM_START_REQUEST) {
        CP_LOG_INFO("[CDSM] reject adv start: removal pending, gid: %u, handle: %u", set->gid, set->advHandle);
        return false;
    }
    if (event.what == CDSM_ADV_STM_STOP_REQUEST) {
        CP_LOG_INFO("[CDSM] ignore duplicate stop while removing, gid: %u, handle: %u",
            set->gid, set->advHandle);
        return true;
    }
    if (event.what != CDSM_ADV_STM_REMOVE_RESULT) {
        CP_LOG_INFO("[CDSM] ignore event while removing, gid: %u, event: %d", set->gid, event.what);
        return true;
    }
    if (event.result == NLSTK_ERRCODE_SUCCESS) {
        return CdsmFinishRemove(set);
    }
    CdsmReportCommandFailure(set, event.result);
    return false;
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
        "end current round: %u, result: %u", set->gid, set->advHandle, set->advStm.state, event.what,
        set->advStm.mode, set->advStm.targetMode, set->advStm.isNeedEndAdv, event.result);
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
