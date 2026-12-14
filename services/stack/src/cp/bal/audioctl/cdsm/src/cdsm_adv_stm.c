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

/*
 * 状态机只在CP线程处理事件，DEVD结果由适配层投递后继续推进。
 * 广播生命周期和待启动请求由Stack独立维护，Service只提交启停及目标模式。
 */
typedef bool (*CdsmAdvStmDispatch)(CdsmCoopSet_S *, CdsmAdvStmParam_S);

static bool CdsmDoStart(CdsmCoopSet_S *set);
static bool CdsmPreStart(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode);
static bool CdsmDoDisable(CdsmCoopSet_S *set);
static bool CdsmDoStop(CdsmCoopSet_S *set);
static bool CdsmPreReconfigure(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E targetMode);
static bool CdsmDoRemove(CdsmCoopSet_S *set);
static bool CdsmStopResultProc(CdsmCoopSet_S *set, uint32_t result);
static bool CdsmDoReconfigure(CdsmCoopSet_S *set);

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
    set->advStm.state = next;
}

static bool CdsmStartInviteAdvTimer(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN(set != NULL, false, "[CDSM] coop set is null");
    // 90秒包含开启等待时间；重复请求和调整广播间隔沿用本轮计时，不延长邀请窗口。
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
    CP_LOG_INFO("[CDSM] start invite timer, gid: %u, timer: %d, timeout: %lu ms",
        set->gid, set->timer, CDSM_ADV_TIMEOUT_MS);
    return true;
}

static void CdsmDelInviteAdvTimer(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    if (set->timer != CDSM_TIMER_NO_USED_HANDLE) {
        CP_LOG_INFO("[CDSM] cancel invite timer, gid: %u, timer: %d, handle: %u, state: %s",
            set->gid, set->timer, set->advHandle, CdsmAdvStateName(set->advStm.state));
        CP_TimerDel(set->timer);
        set->timer = CDSM_TIMER_NO_USED_HANDLE;
    }
}

static void CdsmDelCmdTimer(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    if (set->cmdTimer != CDSM_TIMER_NO_USED_HANDLE) {
        CP_LOG_INFO("[CDSM] cancel command timer, gid: %u, timer: %d, state: %s",
            set->gid, set->cmdTimer, CdsmAdvStateName(set->advStm.state));
        CP_TimerDel(set->cmdTimer);
        set->cmdTimer = CDSM_TIMER_NO_USED_HANDLE;
    }
}

/*
 * Start/Disable/Remove 都可能因DEVD提前返回或DLI不回结果而丢失回调，用命令超时兜底。
 */
static void CdsmStartCmdTimer(CdsmCoopSet_S *set, CdsmAdvCmd_E cmd)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    CdsmDelCmdTimer(set);
    set->advStm.pendingCmd = cmd;
    SDF_TimerParam param = {.expires = CDSM_ADV_CMD_TIMEOUT_MS, .period = false,
        .callback = CdsmAdvCmdTimeoutCbk, .args = set};
    uint32_t ret = CP_TimerAdd(&set->cmdTimer, &param);
    if (ret != SDF_OK) {
        set->cmdTimer = CDSM_TIMER_NO_USED_HANDLE;
        CP_LOG_ERROR("[CDSM] command timer failed, gid: %u, result: %u", set->gid, ret);
        return;
    }
    CP_LOG_INFO("[CDSM] start command timer, gid: %u, timer: %d, timeout: %lu ms, state: %s",
        set->gid, set->cmdTimer, CDSM_ADV_CMD_TIMEOUT_MS, CdsmAdvStateName(set->advStm.state));
}

/*
 * 结果与在途命令匹配时才结束该命令的等待：取消看门狗并清空pendingCmd。
 * 迟到或不匹配的结果只记日志，由调用状态决定忽略，避免误清当前命令的超时。
 */
static bool CdsmFinishPendingCmd(CdsmCoopSet_S *set, CdsmAdvCmd_E cmd)
{
    if (set->advStm.pendingCmd != cmd) {
        CP_LOG_INFO("[CDSM] ignore unexpected result, gid: %u, state: %s, pending: %d, cmd: %d",
            set->gid, CdsmAdvStateName(set->advStm.state), set->advStm.pendingCmd, cmd);
        return false;
    }
    CdsmDelCmdTimer(set);
    set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
    return true;
}

static void CdsmLogCommandFailure(CdsmCoopSet_S *set, uint32_t result)
{
    CP_LOG_ERROR("[CDSM] adv command failed, gid: %u, handle: %u, state: %d, result: %u",
        set->gid, set->advHandle, set->advStm.state, result);
}

/*
 * 清理本地广播上下文并回到IDLE，再按需释放待删除集合或启动已保存的新轮次。
 */
static bool CdsmRemoveComplete(CdsmCoopSet_S *set)
{
    CdsmDelCmdTimer(set);
    set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
    CdsmDelInviteAdvTimer(set);
    CdsmAdvTransition(set, CDSM_ADV_STM_IDLE);
    set->advStm.isTimerExpired = false;
    set->advHandle = INVALID_ADV_HANDLE;
    const bool startPending = set->advStm.isStartPending;
    set->advStm.isStartPending = false;
    if (set->deletePending) {
        // 这里可能同步释放set，之后不能再访问该合作集。
        CdsmDeleteCoopSet(set->gid);
        return true;
    }
    if (startPending) {
        return CdsmPreStart(set, set->advStm.targetMode);
    }
    return true;
}

/*
 * 取消本轮定时器，进入REMOVING并提交handle移除；收到成功结果后再清理上下文。
 * 非IDLE状态一定持有有效句柄；不变量被破坏时只记日志并拒绝下发，不再走业务分支。
 */
static bool CdsmDoRemove(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN(set->advHandle != INVALID_ADV_HANDLE, false,
        "[CDSM] remove with invalid handle, gid: %u, state: %s",
        set->gid, CdsmAdvStateName(set->advStm.state));
    // 结束旧轮次；Remove成功前保留句柄，新的Start只能等待清理完成。
    CdsmDelInviteAdvTimer(set);
    CdsmAdvTransition(set, CDSM_ADV_STM_REMOVING);
    uint32_t ret = CdsmAdvAdapterRemove(set->advHandle);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmLogCommandFailure(set, ret);
        return CdsmRemoveComplete(set);
    }
    CdsmStartCmdTimer(set, CDSM_ADV_CMD_REMOVE);
    return true;
}

/*
 * 提交关闭当前广播，供停止本轮和调整广播间隔共用；保留当前状态，等待Disable结果。
 * Stop和调整广播间隔只会在非IDLE状态下调用；不变量被破坏时只记日志并拒绝下发。
 */
static bool CdsmDoDisable(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN(set->advHandle != INVALID_ADV_HANDLE, false,
        "[CDSM] disable with invalid handle, gid: %u, state: %s",
        set->gid, CdsmAdvStateName(set->advStm.state));
    uint32_t ret = CdsmAdvAdapterDisable(set->advHandle);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmLogCommandFailure(set, ret);
        return false;
    }
    CdsmStartCmdTimer(set, CDSM_ADV_CMD_DISABLE);
    return true;
}

/*
 * 关闭失败时广播仍在播：回到RUNNING、恢复为当前模式，并放弃待启动请求。
 * 窗口已到期说明本轮周期结束；删除组请求下不能再等窗口到期，必须立即进入移除收尾。
 * 到期与删除都先尝试移除节点：移除结果失败或超时由移除看门狗本地清理。
 */
static bool CdsmHandleStopFailure(CdsmCoopSet_S *set)
{
    if (set->advStm.isTimerExpired || set->deletePending) {
        CP_LOG_ERROR("[CDSM] stop failed, remove handle, gid: %u, handle: %u, expired: %u, removing group: %u",
            set->gid, set->advHandle, set->advStm.isTimerExpired, set->deletePending);
        return CdsmDoRemove(set);
    }
    set->advStm.isStartPending = false;
    set->advStm.targetMode = set->advStm.mode;
    CdsmAdvTransition(set, CDSM_ADV_STM_RUNNING);
    return false;
}

/*
 * 进入STOPPING并提交关闭，执行本轮停止；Disable成功后仍需移除handle。
 */
static bool CdsmDoStop(CdsmCoopSet_S *set)
{
    CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
    if (!CdsmDoDisable(set)) {
        return CdsmHandleStopFailure(set);
    }
    return true;
}

/*
 * 调整广播间隔时关闭旧广播。投递失败时旧广播仍在播，回到RUNNING并回退目标模式，允许同一目标重新下发。
 */
static bool CdsmDoReconfigureDisable(CdsmCoopSet_S *set)
{
    if (CdsmDoDisable(set)) {
        return true;
    }
    return CdsmHandleStopFailure(set);
}

/*
 * 保存最新目标模式并进入RECONFIGURING，准备关闭旧模式。
 * 若原Enable仍在途，先等待其结果；否则提交Disable，再由结果继续调整广播间隔。
 */
static bool CdsmPreReconfigure(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E targetMode)
{
    if (set->advStm.targetMode == targetMode) {
        return true;
    }
    const CdsmAdvStmState_E previousState = set->advStm.state;
    set->advStm.targetMode = targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
    // STARTING等待Enable，收到结果后才允许关闭当前广播。
    if (previousState == CDSM_ADV_STM_STARTING) {
        return true;
    }
    return CdsmDoReconfigureDisable(set);
}

/*
 * 创建或复用广播handle，进入STARTING并提交开启；实际开启结果由Enable回调确认。
 */
static bool CdsmDoStart(CdsmCoopSet_S *set)
{
    bool needNewHandle = set->advHandle == INVALID_ADV_HANDLE;
    if (needNewHandle) {
        set->advHandle = CdsmAdvAdapterCreateHandle();
    }
    if (set->advHandle == INVALID_ADV_HANDLE) {
        CP_LOG_ERROR("[CDSM] create adv handle failure, gid: %u", set->gid);
        (void)CdsmRemoveComplete(set);
        return false;
    }
    set->advStm.mode = set->advStm.targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_STARTING);
    uint32_t ret = CdsmAdvAdapterStart(set);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CP_LOG_ERROR("[CDSM] handle adv start failure, gid: %u, handle: %u, new handle: %u, result: %u",
            set->gid, set->advHandle, needNewHandle, ret);
        (void)CdsmDoRemove(set);
        return false;
    }
    CdsmStartCmdTimer(set, CDSM_ADV_CMD_ENABLE);
    return true;
}

// DEVD已校验BTC的终止事件；广播已被动停止，本轮只需移除句柄，不再关闭或重配。
static bool CdsmHandleAdvTermination(CdsmCoopSet_S *set, uint32_t result)
{
    CP_LOG_INFO("[CDSM] adv terminated, gid: %u, handle: %u, result: %u, state: %d",
        set->gid, set->advHandle, result, set->advStm.state);
    return CdsmDoRemove(set);
}

/*
 * 准备新一轮邀请：设置目标模式，创建90秒窗口，再调用CdsmDoStart。
 * 仅用于新轮次；普通调整广播间隔不经过此处，不重新创建本轮定时器。
 */
static bool CdsmPreStart(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode)
{
    CP_CHECK_LOG_RETURN(!set->deletePending, false, "[CDSM] group is being removed, gid: %u", set->gid);
    set->advStm.isTimerExpired = false;
    if (CdsmGetFirstDisconnectedMeb(set) == NULL) {
        CP_LOG_INFO("[CDSM] no member to invite, skip invite round, gid: %u, handle: %u, mode: %d",
            set->gid, set->advHandle, mode);
        return true;
    }
    set->advStm.targetMode = mode;
    // 新一轮从IDLE启动；收尾期间保存的Start也必须等旧句柄清理完成。
    if (!CdsmStartInviteAdvTimer(set)) {
        return false;
    }
    return CdsmDoStart(set);
}

static bool CdsmIdleState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    if (event.what == CDSM_ADV_STM_START_REQUEST) {
        return CdsmPreStart(set, event.mode);
    }
    CP_LOG_INFO("[CDSM] no adv operation while idle, gid: %u, event: %d", set->gid, event.what);
    return true;
}

/*
 * 处理首次开启或调整广播间隔后重开的Enable结果，根据失败和最新目标模式继续流转。
 * 到达此处时本轮尚未决定结束：STOP/TIMEOUT会先把状态切到STOPPING，由该状态处理开启结果。
 */
static bool CdsmEnableResultProc(CdsmCoopSet_S *set, uint32_t result)
{
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CP_LOG_ERROR("[CDSM] adv enable failed, gid: %u, handle: %u, result: %u", set->gid, set->advHandle, result);
        return CdsmDoRemove(set);
    }
    if (set->advStm.mode != set->advStm.targetMode) {
        CP_LOG_INFO("[CDSM] disable outdated adv mode, gid: %u, mode: %d, target: %d",
            set->gid, set->advStm.mode, set->advStm.targetMode);
        CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
        return CdsmDoReconfigureDisable(set);
    }
    CdsmAdvTransition(set, CDSM_ADV_STM_RUNNING);
    CP_LOG_INFO("[CDSM] invite adv enabled, gid: %u, handle: %u, mode: %d",
        set->gid, set->advHandle, set->advStm.mode);
    return true;
}

static bool CdsmStartingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_CHANGE_REQUEST:
            return CdsmPreReconfigure(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
            // 开启已提交，先保留本轮结束决定，等Enable结果到达后再关闭，避免命令重叠。
            return true;
        case CDSM_ADV_STM_ENABLE_RESULT:
            if (!CdsmFinishPendingCmd(set, CDSM_ADV_CMD_ENABLE)) {
                return true;
            }
            return CdsmEnableResultProc(set, event.result);
        case CDSM_ADV_STM_CMD_TIMEOUT:
            // 开启结果超时：按开启失败转移除收尾，等移除结果或下一个命令超时。
            CP_LOG_ERROR("[CDSM] enable result timeout, gid: %u, handle: %u, cmd: %d",
                set->gid, set->advHandle, set->advStm.pendingCmd);
            set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
            return CdsmDoRemove(set);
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
            // 调整广播间隔的请求到达即进入RECONFIGURING；关闭旧参数的回调只负责推进该状态。
            return CdsmPreReconfigure(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            return CdsmDoStop(set);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmHandleAdvTermination(set, event.result);
        default:
            CP_LOG_INFO("[CDSM] ignore event while running, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
}

/*
 * 处理结束本轮时的Disable结果：成功后进入handle移除；失败时未到期回退RUNNING等待重试，窗口已到期则转移除收尾。
 * 停止收尾尚未完成，成功路径仍需等待Remove结果。
 */
static bool CdsmStopResultProc(CdsmCoopSet_S *set, uint32_t result)
{
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CdsmLogCommandFailure(set, result);
        return CdsmHandleStopFailure(set);
    }
    return CdsmDoRemove(set);
}

/*
 * 旧广播关闭后，复用handle按最新目标模式重新配置并开启。
 * 保持RECONFIGURING等待Enable结果，本轮超时仍由既有定时器事件结束。
 */
static bool CdsmDoReconfigure(CdsmCoopSet_S *set)
{
    set->advStm.mode = set->advStm.targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_RECONFIGURING);
    uint32_t ret = CdsmAdvAdapterStart(set);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CP_LOG_ERROR("[CDSM] handle adv start while reconfigure failure, gid: %u, handle: %u, result: %u",
            set->gid, set->advHandle, ret);
        (void)CdsmDoRemove(set);
        return false;
    }
    CdsmStartCmdTimer(set, CDSM_ADV_CMD_ENABLE);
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

static bool CdsmUpdatePendingStartMode(CdsmCoopSet_S *set, NLSTK_CdsmAdvMode_E mode)
{
    if (!set->advStm.isStartPending) {
        CP_LOG_INFO("[CDSM] ignore mode change without pending start, gid: %u, mode: %d", set->gid, mode);
        return true;
    }
    set->advStm.targetMode = mode;
    CP_LOG_INFO("[CDSM] update pending start mode, gid: %u, state: %s, mode: %d",
        set->gid, CdsmAdvStateName(set->advStm.state), mode);
    return true;
}

static bool CdsmStoppingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_START_REQUEST:
            return CdsmSavePendingStart(set, event.mode);
        case CDSM_ADV_STM_CHANGE_REQUEST:
            return CdsmUpdatePendingStartMode(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
            set->advStm.isStartPending = false;
            CP_LOG_INFO("[CDSM] cancel pending start while stopping, gid: %u, handle: %u",
                set->gid, set->advHandle);
            return true;
        case CDSM_ADV_STM_TIMEOUT:
            // 旧轮次到期不取消后续显式Start，且不重复提交Disable。
            return true;
        case CDSM_ADV_STM_ENABLE_RESULT:
            if (!CdsmFinishPendingCmd(set, CDSM_ADV_CMD_ENABLE)) {
                return true;
            }
            if (event.result != NLSTK_ERRCODE_SUCCESS) {
                CP_LOG_ERROR("[CDSM] enable failed while stopping, gid: %u, result: %u", set->gid, event.result);
                return CdsmDoRemove(set);
            }
            // 迟到的开启结果不能覆盖已接受的停止目标。
            return CdsmDoStop(set);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmHandleAdvTermination(set, event.result);
        case CDSM_ADV_STM_DISABLE_RESULT:
            if (!CdsmFinishPendingCmd(set, CDSM_ADV_CMD_DISABLE)) {
                return true;
            }
            return CdsmStopResultProc(set, event.result);
        case CDSM_ADV_STM_CMD_TIMEOUT:
            if (set->advStm.pendingCmd == CDSM_ADV_CMD_ENABLE) {
                // 停止时开启仍在途：按开启失败转移除收尾，等移除结果或下一个命令超时。
                CP_LOG_ERROR("[CDSM] enable timeout while stopping, gid: %u, handle: %u",
                    set->gid, set->advHandle);
                set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
                return CdsmDoRemove(set);
            }
            // 关闭结果超时：广播状态未知；未到期回退RUNNING保留句柄，到期则转移除收尾。
            CP_LOG_ERROR("[CDSM] disable result timeout, gid: %u, handle: %u", set->gid, set->advHandle);
            set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
            return CdsmHandleStopFailure(set);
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
            CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
            return true;
        case CDSM_ADV_STM_DISABLE_RESULT:
            if (!CdsmFinishPendingCmd(set, CDSM_ADV_CMD_DISABLE)) {
                return true;
            }
            if (event.result != NLSTK_ERRCODE_SUCCESS) {
                CdsmLogCommandFailure(set, event.result);
                // 关闭失败时旧广播仍在播：回到RUNNING并回退目标模式，允许同一目标重新下发。
                set->advStm.targetMode = set->advStm.mode;
                CdsmAdvTransition(set, CDSM_ADV_STM_RUNNING);
                return false;
            }
            // 到期只由TIMEOUT事件结束本轮；旧广播关闭成功后按最新模式重开。
            return CdsmDoReconfigure(set);
        case CDSM_ADV_STM_ENABLE_RESULT:
            if (!CdsmFinishPendingCmd(set, CDSM_ADV_CMD_ENABLE)) {
                return true;
            }
            return CdsmEnableResultProc(set, event.result);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmHandleAdvTermination(set, event.result);
        case CDSM_ADV_STM_CMD_TIMEOUT:
            if (set->advStm.pendingCmd == CDSM_ADV_CMD_ENABLE) {
                // 关闭已完成、重开结果超时：按开启失败转移除收尾，等移除结果或下一个命令超时。
                CP_LOG_ERROR("[CDSM] reconfigure enable timeout, gid: %u, handle: %u",
                    set->gid, set->advHandle);
                set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
                return CdsmDoRemove(set);
            }
            // 关闭结果超时：旧广播状态未知，回退目标模式并回到RUNNING。
            CP_LOG_ERROR("[CDSM] reconfigure disable timeout, gid: %u, handle: %u", set->gid, set->advHandle);
            set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
            set->advStm.targetMode = set->advStm.mode;
            CdsmAdvTransition(set, CDSM_ADV_STM_RUNNING);
            return false;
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
        case CDSM_ADV_STM_CHANGE_REQUEST:
            return CdsmUpdatePendingStartMode(set, event.mode);
        case CDSM_ADV_STM_STOP_REQUEST:
            set->advStm.isStartPending = false;
            CP_LOG_INFO("[CDSM] cancel pending start while removing, gid: %u, handle: %u",
                set->gid, set->advHandle);
            return true;
        case CDSM_ADV_STM_REMOVE_RESULT:
            if (!CdsmFinishPendingCmd(set, CDSM_ADV_CMD_REMOVE)) {
                return true;
            }
            if (event.result != NLSTK_ERRCODE_SUCCESS) {
                CdsmLogCommandFailure(set, event.result);
            }
            return CdsmRemoveComplete(set);
        case CDSM_ADV_STM_CMD_TIMEOUT:
            // 移除结果超时：节点是否释放已无法确认，直接完成本地清理。
            CP_LOG_ERROR("[CDSM] remove result timeout, gid: %u, handle: %u", set->gid, set->advHandle);
            set->advStm.pendingCmd = CDSM_ADV_CMD_NONE;
            return CdsmRemoveComplete(set);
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
        "start pending: %u, result: %u", set->gid, set->advHandle,
        set->advStm.state, event.what, set->advStm.mode, set->advStm.targetMode,
        set->advStm.isStartPending, event.result);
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
    // 单次定时器已触发，先使句柄失效并标记窗口已到期；TIMEOUT请求结束本轮，不能当作停播成功。
    set->timer = CDSM_TIMER_NO_USED_HANDLE;
    set->advStm.isTimerExpired = true;
    (void)CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_TIMEOUT});
}

void CdsmAdvCmdTimeoutCbk(void *arg)
{
    CdsmCoopSet_S *set = arg;
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    CP_LOG_ERROR("[CDSM] adv command timeout, gid: %u, timer: %d, handle: %u, state: %s",
        set->gid, set->cmdTimer, set->advHandle, CdsmAdvStateName(set->advStm.state));
    // 单次定时器已触发，先使句柄失效，避免重复取消。
    set->cmdTimer = CDSM_TIMER_NO_USED_HANDLE;
    (void)CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_CMD_TIMEOUT});
}

void CdsmAdvStmInit(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    set->advStm = (CdsmAdvStmContext_S){
        .state = CDSM_ADV_STM_IDLE,
        .mode = CDSM_ADV_MODE_DEFAULT,
        .targetMode = CDSM_ADV_MODE_DEFAULT,
        .isStartPending = false,
        .pendingCmd = CDSM_ADV_CMD_NONE,
        .isTimerExpired = false,
    };
    set->advHandle = INVALID_ADV_HANDLE;
    set->timer = CDSM_TIMER_NO_USED_HANDLE;
    set->cmdTimer = CDSM_TIMER_NO_USED_HANDLE;
}

// 此处只复位本地上下文；外层ResetCdsmAdv另行清理DEVD节点，单集合删除须先走正常收尾。
void CdsmAdvStmReset(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    CdsmDelCmdTimer(set);
    CdsmDelInviteAdvTimer(set);
    CdsmAdvTransition(set, CDSM_ADV_STM_IDLE);
    CdsmAdvStmInit(set);
}
