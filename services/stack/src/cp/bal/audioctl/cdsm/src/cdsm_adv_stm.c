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

typedef bool (*CdsmAdvStmDispatch)(CdsmCoopSet_S *, CdsmAdvStmParam_S);

static bool CdsmBeginStart(CdsmCoopSet_S *set);
static bool CdsmBeginStop(CdsmCoopSet_S *set);
static bool CdsmBeginRemove(CdsmCoopSet_S *set);
static bool CdsmDisabledResult(CdsmCoopSet_S *set, uint32_t result);

static const char *CdsmAdvStateName(CdsmAdvStmState_E state)
{
    static const char * const names[CDSM_ADV_STM_STATE_BUTT] = {
        "IDLE", "STARTING", "RUNNING", "STOPPING", "REMOVING",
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

static void CdsmCancelRequestTimer(CdsmCoopSet_S *set)
{
    if (set->requestTimer != CDSM_TIMER_NO_USED_HANDLE) {
        CP_LOG_INFO("[CDSM] cancel request timer, gid: %u, timer: %d, handle: %u, state: %s",
            set->gid, set->requestTimer, set->advHandle, CdsmAdvStateName(set->advStm.state));
        CP_TimerDel(set->requestTimer);
        set->requestTimer = CDSM_TIMER_NO_USED_HANDLE;
    }
}

static bool CdsmArmRequestTimer(CdsmCoopSet_S *set)
{
    CdsmCancelRequestTimer(set);
    unsigned long timeoutMs = set->advStm.retryCount > CDSM_ADV_STM_RETRY_MAX ?
        CDSM_ADV_RECOVERY_TIMEOUT_MS : CDSM_ADV_REQUEST_TIMEOUT_MS;
    SDF_TimerParam param = {.expires = timeoutMs, .period = false,
        .callback = CdsmAdvRequestTimeoutCbk, .args = set};
    uint32_t ret = CP_TimerAdd(&set->requestTimer, &param);
    if (ret != SDF_OK) {
        set->requestTimer = CDSM_TIMER_NO_USED_HANDLE;
        CP_LOG_ERROR("[CDSM] request timer failed, gid: %u, state: %d, result: %u",
            set->gid, set->advStm.state, ret);
        return false;
    }
    CP_LOG_INFO("[CDSM] start request timer, gid: %u, timer: %d, timeout: %lu ms, handle: %u, state: %s",
        set->gid, set->requestTimer, timeoutMs, set->advHandle,
        CdsmAdvStateName(set->advStm.state));
    return true;
}

bool CdsmStartInviteAdvTimer(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN(set != NULL, false, "[CDSM] coop set is null");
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

/* 明确的启动失败由CdsmAbortStart/CdsmEnabledResult上报FAILED；此处表示清理尚未确认成功。 */
static void CdsmReportCommandFailure(CdsmCoopSet_S *set, uint32_t result)
{
    NLSTK_CdsmAdvState_E state = set->advStm.state == CDSM_ADV_STM_REMOVING ?
        CDSM_ADV_STATE_REMOVE_FAILED : CDSM_ADV_STATE_STOP_FAILED;
    CP_LOG_ERROR("[CDSM] adv command failed, gid: %u, handle: %u, state: %d, attempt: %u, result: %u",
        set->gid, set->advHandle, set->advStm.state, set->advStm.retryCount, result);
    CdsmNotifyAdvState(set, state, result);
}

static bool CdsmFinishRemove(CdsmCoopSet_S *set)
{
    CdsmCancelRequestTimer(set);
    CdsmDelInviteAdvTimer(set);
    CdsmAdvTransition(set, CDSM_ADV_STM_IDLE);
    set->advHandle = INVALID_ADV_HANDLE;
    set->advStm.removeFailed = false;
    set->advStm.wantRunning = false;
    set->advStm.deadlineMs = 0;
    if (set->advState != CDSM_ADV_STATE_FAILED && set->advState != CDSM_ADV_STATE_STOPPED) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    }
    if (set->deletePending) {
        CdsmDeleteCoopSet(set->gid);
    }
    return true;
}

static bool CdsmBeginRemove(CdsmCoopSet_S *set)
{
    CdsmCancelRequestTimer(set);
    CdsmDelInviteAdvTimer(set);
    set->advStm.wantRunning = false;
    CdsmAdvTransition(set, CDSM_ADV_STM_REMOVING);
    // 参数配置失败时，DEVD可能已经自行释放节点。
    CdsmAdvAdapterState_E state = CdsmAdvAdapterGetState(set->advHandle);
    if (state == CDSM_ADV_ADAPTER_ABSENT) {
        CP_LOG_INFO("[CDSM] skip adv remove: node already absent, gid: %u, handle: %u", set->gid, set->advHandle);
        return CdsmFinishRemove(set);
    }
    bool armed = CdsmArmRequestTimer(set);
    // 无结果的旧命令仍可能在途；只有收到明确的移除失败，才允许重试其遗留的BUSY节点。
    if (state == CDSM_ADV_ADAPTER_BUSY && !set->advStm.removeFailed) {
        CP_LOG_INFO("[CDSM] wait before adv remove, gid: %u, handle: %u", set->gid, set->advHandle);
        return armed;
    }
    uint32_t ret = CdsmAdvAdapterRemove(set->advHandle);
    if (ret == NLSTK_ERRCODE_SUCCESS) {
        set->advStm.removeFailed = false;
    }
    if (ret != NLSTK_ERRCODE_SUCCESS || !armed) {
        CdsmReportCommandFailure(set, ret != NLSTK_ERRCODE_SUCCESS ? ret : NLSTK_ERRCODE_FAIL);
    }
    return ret == NLSTK_ERRCODE_SUCCESS;
}

static bool CdsmBeginStop(CdsmCoopSet_S *set)
{
    // BUSY也是停止流程的一部分，不能继续把该集合对外标记为RUNNING。
    const bool alreadyStopping = set->advStm.state == CDSM_ADV_STM_STOPPING ||
        set->advState == CDSM_ADV_STATE_STOPPING;
    CdsmAdvTransition(set, CDSM_ADV_STM_STOPPING);
    if (!alreadyStopping) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPING, NLSTK_ERRCODE_SUCCESS);
    }
    CdsmAdvAdapterState_E state = CdsmAdvAdapterGetState(set->advHandle);
    if (state == CDSM_ADV_ADAPTER_ABSENT) {
        CP_LOG_INFO("[CDSM] skip adv disable: node absent, gid: %u, handle: %u", set->gid, set->advHandle);
        return CdsmBeginRemove(set);
    }
    bool armed = CdsmArmRequestTimer(set);
    // 开启/关闭结果丢失时可到达BUSY；等待期间不重开，操作超时后以停止清理为目标。
    if (state == CDSM_ADV_ADAPTER_BUSY) {
        CP_LOG_INFO("[CDSM] wait for adv command, gid: %u, handle: %u, status: %u",
            set->gid, set->advHandle, state);
        return armed;
    }
    if (state == CDSM_ADV_ADAPTER_DISABLED) {
        CP_LOG_INFO("[CDSM] skip adv disable: already disabled, gid: %u, handle: %u", set->gid, set->advHandle);
        return CdsmDisabledResult(set, NLSTK_ERRCODE_SUCCESS);
    }
    uint32_t ret = CdsmAdvAdapterDisable(set->advHandle);
    if (ret != NLSTK_ERRCODE_SUCCESS || !armed) {
        CdsmReportCommandFailure(set, ret != NLSTK_ERRCODE_SUCCESS ? ret : NLSTK_ERRCODE_FAIL);
        return false;
    }
    return true;
}

static void CdsmAbortStart(CdsmCoopSet_S *set, bool newHandle, uint32_t result)
{
    CP_LOG_ERROR("[CDSM] abort adv start, gid: %u, handle: %u, new handle: %u, result: %u",
        set->gid, set->advHandle, newHandle, result);
    CdsmCancelRequestTimer(set);
    CdsmDelInviteAdvTimer(set);
    set->advStm.wantRunning = false;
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
    if (!set->advStm.wantRunning || DP_GetMonoTimeMs() >= set->advStm.deadlineMs) {
        CP_LOG_INFO("[CDSM] skip adv start: stopped or expired, gid: %u, continue: %u",
            set->gid, set->advStm.wantRunning);
        return CdsmBeginRemove(set);
    }
    bool newHandle = set->advHandle == INVALID_ADV_HANDLE;
    if (newHandle) {
        set->advHandle = CdsmAdvAdapterCreateHandle();
    }
    set->advStm.mode = set->advStm.targetMode;
    CdsmAdvTransition(set, CDSM_ADV_STM_STARTING);
    if (set->advHandle == INVALID_ADV_HANDLE || !CdsmArmRequestTimer(set)) {
        CdsmAbortStart(set, newHandle, NLSTK_ERRCODE_FAIL);
        return false;
    }
    uint32_t ret = CdsmAdvAdapterStart(set);
    if (ret != NLSTK_ERRCODE_SUCCESS) {
        CdsmAbortStart(set, newHandle, ret);
        return false;
    }
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STARTING, ret);
    return true;
}

static bool CdsmCanRetryCommand(CdsmCoopSet_S *set)
{
    if (set->advStm.retryCount < CDSM_ADV_STM_RETRY_MAX) {
        ++set->advStm.retryCount;
        return true;
    }
    if (set->advStm.retryCount == CDSM_ADV_STM_RETRY_MAX) {
        ++set->advStm.retryCount; // 饱和，避免长期恢复导致计数溢出。
        CdsmReportCommandFailure(set, NLSTK_ERRCODE_FAIL);
        CP_LOG_WARN("[CDSM] switch to slow adv recovery, gid: %u, handle: %u, state: %s",
            set->gid, set->advHandle, CdsmAdvStateName(set->advStm.state));
        (void)CdsmArmRequestTimer(set);
        return false;
    }
    return true; // 后续30秒定时器继续检查，不丢弃句柄或依赖外部Stop。
}

static bool CdsmTerminatedResult(CdsmCoopSet_S *set, uint32_t result)
{
    set->advStm.wantRunning = false;
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CdsmReportCommandFailure(set, result);
        return CdsmBeginStop(set);
    }
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, result);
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
    set->advStm.wantRunning = true;
    set->advStm.retryCount = 0;
    if (!CdsmStartInviteAdvTimer(set)) {
        set->advStm.wantRunning = false;
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_FAILED, NLSTK_ERRCODE_FAIL);
        return false;
    }
    return CdsmBeginStart(set);
}

static bool CdsmEnabledResult(CdsmCoopSet_S *set, uint32_t result)
{
    CdsmCancelRequestTimer(set);
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CP_LOG_ERROR("[CDSM] adv enable failed, gid: %u, handle: %u, result: %u", set->gid, set->advHandle, result);
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_FAILED, result);
        return CdsmBeginRemove(set);
    }
    set->advStm.retryCount = 0;
    if (DP_GetMonoTimeMs() >= set->advStm.deadlineMs) {
        CP_LOG_INFO("[CDSM] adv enabled after deadline, stop invitation, gid: %u", set->gid);
        set->advStm.wantRunning = false;
    }
    if (!set->advStm.wantRunning || set->advStm.mode != set->advStm.targetMode) {
        CP_LOG_INFO("[CDSM] disable newly enabled adv, gid: %u, continue: %u, mode: %d, target: %d",
            set->gid, set->advStm.wantRunning, set->advStm.mode, set->advStm.targetMode);
        return CdsmBeginStop(set);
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
            set->advStm.targetMode = event.mode;
            CP_LOG_INFO("[CDSM] merge mode while starting, gid: %u, mode: %d", set->gid, event.mode);
            return true;
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            set->advStm.wantRunning = false;
            CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPING, NLSTK_ERRCODE_SUCCESS);
            if (set->requestTimer == CDSM_TIMER_NO_USED_HANDLE) {
                set->advStm.retryCount = 0;
                return CdsmBeginStop(set);
            }
            CP_LOG_INFO("[CDSM] retain stop while enabling, gid: %u, handle: %u", set->gid, set->advHandle);
            return true; // 开启结果到达后关闭，保留90秒保护。
        case CDSM_ADV_STM_REQUEST_TIMEOUT:
            set->advStm.wantRunning = false; // 执行结果不确定时结束邀请，不再改频重启。
            return CdsmCanRetryCommand(set) && CdsmBeginStop(set);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmTerminatedResult(set, event.result);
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
            set->advStm.targetMode = event.mode;
            break;
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            set->advStm.wantRunning = false;
            break;
        case CDSM_ADV_STM_REQUEST_TIMEOUT:
            set->advStm.wantRunning = false; // 执行结果不确定时结束邀请，不再改频重启。
            return CdsmCanRetryCommand(set) && CdsmBeginStop(set);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmTerminatedResult(set, event.result);
        default:
            CP_LOG_INFO("[CDSM] ignore event while running, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
    if (set->requestTimer != CDSM_TIMER_NO_USED_HANDLE) {
        return true; // BUSY等待中的重复Stop/改频只合并目标，不重置恢复次数和定时器。
    }
    set->advStm.retryCount = 0;
    return CdsmBeginStop(set);
}

static bool CdsmDisabledResult(CdsmCoopSet_S *set, uint32_t result)
{
    CdsmCancelRequestTimer(set);
    if (result != NLSTK_ERRCODE_SUCCESS) {
        CdsmReportCommandFailure(set, result);
        (void)CdsmArmRequestTimer(set);
        return false;
    }
    set->advStm.retryCount = 0;
    if (set->advStm.wantRunning && DP_GetMonoTimeMs() < set->advStm.deadlineMs) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_RECONFIGURING, result);
        return CdsmBeginStart(set);
    }
    CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, result);
    return CdsmBeginRemove(set);
}

static bool CdsmStoppingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    switch (event.what) {
        case CDSM_ADV_STM_CHANGE_REQUEST:
            set->advStm.targetMode = event.mode;
            CP_LOG_INFO("[CDSM] merge mode while stopping, gid: %u, mode: %d", set->gid, event.mode);
            return true;
        case CDSM_ADV_STM_STOP_REQUEST:
        case CDSM_ADV_STM_TIMEOUT:
            set->advStm.wantRunning = false;
            if (set->requestTimer == CDSM_TIMER_NO_USED_HANDLE) {
                set->advStm.retryCount = 0;
                return CdsmBeginStop(set);
            }
            CP_LOG_INFO("[CDSM] adv stop already pending, gid: %u, handle: %u", set->gid, set->advHandle);
            return true;
        case CDSM_ADV_STM_ENABLE_RESULT:
            if (event.result != NLSTK_ERRCODE_SUCCESS) {
                CP_LOG_ERROR("[CDSM] enable failed while stopping, gid: %u, result: %u", set->gid, event.result);
                return CdsmBeginRemove(set);
            }
            // 迟到的开启结果不能覆盖已接受的停止目标。
            return CdsmBeginStop(set);
        case CDSM_ADV_STM_REQUEST_TIMEOUT:
            set->advStm.wantRunning = false; // 执行结果不确定时结束邀请，不再改频重启。
            return CdsmCanRetryCommand(set) && CdsmBeginStop(set);
        case CDSM_ADV_STM_TERMINATED:
            return CdsmTerminatedResult(set, event.result);
        case CDSM_ADV_STM_DISABLE_RESULT:
            return CdsmDisabledResult(set, event.result);
        default:
            CP_LOG_INFO("[CDSM] ignore event while stopping, gid: %u, event: %d", set->gid, event.what);
            return true;
    }
}

static bool CdsmRemovingState(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    if (event.what == CDSM_ADV_STM_REQUEST_TIMEOUT) {
        return CdsmCanRetryCommand(set) && CdsmBeginRemove(set);
    }
    if (event.what == CDSM_ADV_STM_START_REQUEST) {
        CP_LOG_INFO("[CDSM] reject adv start: removal pending, gid: %u, handle: %u", set->gid, set->advHandle);
        return false; // 新一轮须等待旧资源清理完成，不能把旧Stop改成重启。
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
    CdsmCancelRequestTimer(set);
    if (event.result == NLSTK_ERRCODE_SUCCESS) {
        return CdsmFinishRemove(set);
    }
    set->advStm.removeFailed = true;
    CdsmReportCommandFailure(set, event.result);
    return CdsmArmRequestTimer(set);
}

bool CdsmAdvStmCall(CdsmCoopSet_S *set, CdsmAdvStmParam_S event)
{
    static const CdsmAdvStmDispatch dispatch[CDSM_ADV_STM_STATE_BUTT] = {
        [CDSM_ADV_STM_IDLE] = CdsmIdleState,
        [CDSM_ADV_STM_STARTING] = CdsmStartingState,
        [CDSM_ADV_STM_RUNNING] = CdsmRunningState,
        [CDSM_ADV_STM_STOPPING] = CdsmStoppingState,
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
        "continue: %u, result: %u", set->gid, set->advHandle, set->advStm.state, event.what,
        set->advStm.mode, set->advStm.targetMode, set->advStm.wantRunning, event.result);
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
    set->timer = CDSM_TIMER_NO_USED_HANDLE;
    (void)CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_TIMEOUT});
}

void CdsmAdvRequestTimeoutCbk(void *arg)
{
    CdsmCoopSet_S *set = arg;
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    CP_LOG_WARN("[CDSM] request timer expired, gid: %u, timer: %d, handle: %u, state: %s, retry: %u",
        set->gid, set->requestTimer, set->advHandle, CdsmAdvStateName(set->advStm.state), set->advStm.retryCount);
    set->requestTimer = CDSM_TIMER_NO_USED_HANDLE;
    (void)CdsmAdvStmCall(set, (CdsmAdvStmParam_S){.what = CDSM_ADV_STM_REQUEST_TIMEOUT});
}

void CdsmAdvStmInit(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    set->advStm = (CdsmAdvStmContext_S){
        .state = CDSM_ADV_STM_IDLE,
        .mode = CDSM_ADV_MODE_DEFAULT,
        .targetMode = CDSM_ADV_MODE_DEFAULT,
        .wantRunning = false,
        .retryCount = 0,
        .removeFailed = false,
        .deadlineMs = 0,
    };
    set->advHandle = INVALID_ADV_HANDLE;
    set->timer = CDSM_TIMER_NO_USED_HANDLE;
    set->requestTimer = CDSM_TIMER_NO_USED_HANDLE;
    set->advState = CDSM_ADV_STATE_STOPPED;
}

void CdsmAdvStmReset(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] coop set is null");
    bool notifyStopped = set->advState != CDSM_ADV_STATE_STOPPED;
    CdsmDelInviteAdvTimer(set);
    CdsmCancelRequestTimer(set);
    CdsmAdvTransition(set, CDSM_ADV_STM_IDLE);
    CdsmAdvStmInit(set);
    if (notifyStopped) {
        CdsmNotifyAdvState(set, CDSM_ADV_STATE_STOPPED, NLSTK_ERRCODE_SUCCESS);
    }
}
