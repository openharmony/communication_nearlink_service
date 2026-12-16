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
#include "cdsm_api.h"
#include "cdsm_tbl.h"
#include "cdsm.h"
#include "cdsm_control.h"
#include "cdsm_adv_stm.h"
#include "cpfwk_log.h"
#include "cp_worker.h"
#include "sdf_mem.h"
#include "nlstk_public_define.h"
#include "ssapc_app.h"
#include "securec.h"

#define INVALID_GROUP_ID 0xFFFFFFFF

typedef struct {
    SLE_Addr_S addr;
    uint32_t gid;
} AddrGidParam_S;

typedef struct {
    uint32_t gid;
    uint8_t num;
    SLE_Addr_S addr[0];
} RecoverMeb_S;

typedef struct {
    uint32_t gid;
    SDF_Vector_S *addrList;
} AllAddr_S;

static uint32_t GenGroupId(void)
{
    uint32_t newId = INVALID_GROUP_ID;
    for (uint32_t i = 0; i < INVALID_GROUP_ID; i++) {
        if (CdsmFindCoopSetById(i) == NULL) {
            newId = i;
            break;
        }
    }

    return newId;
}

/*
 * 同地址新建请求与未完成的删除冲突时，撤销删除并复用该组。
 * 清空旧成员后把本次地址重新加入，语义等价于"在原对象上重建"：
 * - 清空成员：新组只认本次重建的成员表，避免旧成员残留，也避免
 *   CdsmRecoverMeb 的"已存在"判断把随后恢复的新成员挡掉；
 * - 加回本次地址：ConnectCdsmInterface 只做 CreateSet、不走 CdsmRecoverStackData，
 *   必须保证该成员已在组内；其余成员由 RecoverMeb 或服务发现补齐。
 * 已提交的停播/移除仍由状态机收尾：RemoveComplete 看到 deletePending 为假会保留该组。
 * 仅从 CP 线程调用，与删除、恢复任务串行，无需加锁。
 */
static void CdsmCancelPendingDelete(CdsmCoopSet_S *set, SLE_Addr_S *addr)
{
    CP_LOG_INFO("[CDSM] create cancels pending deletion, gid: %u, handle: %u, state: %d, old members: %zu",
        set->gid, set->advHandle, set->advStm.state, set->mebs->size);
    set->deletePending = false;
    while (set->mebs->size > 0) {
        SDF_VectorRemoveLast(set->mebs);
    }
    set->num = 0;
    (void)memcpy_s(&set->reportAddr, sizeof(SLE_Addr_S), addr, sizeof(SLE_Addr_S));
    CdsmCoopSetMeb_S meb = {0};
    (void)memcpy_s(&meb.addr, sizeof(SLE_Addr_S), addr, sizeof(SLE_Addr_S));
    if (!CdsmAddCoopSetMember(set->gid, &meb)) {
        CP_LOG_ERROR("[CDSM] re-add creating member failed, gid: %u", set->gid);
    }
}

static void CdsmCreateSetInner(void *arg)
{
    AddrGidParam_S *param = (AddrGidParam_S *)arg;
    SLE_Addr_S *addr = &param->addr;
    CdsmCoopSet_S *set = CdsmFindCoopSetByAddr(addr);
    if (set != NULL) {
        if (set->deletePending) {
            CdsmCancelPendingDelete(set, addr);
        }
        CP_LOG_DEBUG("[CDSM] already in coop set, gid = 0x%x", set->gid);
        param->gid = set->gid;
        return;
    }
    uint32_t gid = GenGroupId();
    CP_CHECK_LOG_RETURN_VOID(gid != INVALID_GROUP_ID, "[CDSM] no spare id");
    set = CdsmCreateCoopSet(gid, addr);
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] create coop set error");
    CP_LOG_INFO("[CDSM] create set success, gid = 0x%x", set->gid);
    CdsmCoopSetMeb_S meb = {0};
    (void)memcpy_s(&meb.addr, sizeof(SLE_Addr_S), addr, sizeof(SLE_Addr_S));
    if (!CdsmAddCoopSetMember(set->gid, &meb)) {
        CP_LOG_ERROR("[CDSM] add member into set failed when create set, gid: %d", set->gid);
        CdsmDeleteCoopSet(set->gid);
        return;
    }
    param->gid = gid;
}

uint32_t NLSTK_CdsmCreateSet(SLE_Addr_S *addr)
{
    CP_CHECK_LOG_RETURN(addr != NULL, INVALID_GROUP_ID, "[CDSM] addr is null");
    AddrGidParam_S *param = (AddrGidParam_S *)SDF_MemZalloc(sizeof(AddrGidParam_S));
    CP_CHECK_LOG_RETURN(param != NULL, INVALID_GROUP_ID, "[CDSM] param malloc error");
    (void)memcpy_s(&param->addr, sizeof(SLE_Addr_S), addr, sizeof(SLE_Addr_S));
    param->gid = INVALID_GROUP_ID;
    uint32_t ret = CP_PostTaskBlocked(CdsmCreateSetInner, param, NULL, SEM_ALWAYS_WAIT);
    if (ret == NLSTK_ERRCODE_TASK_TIMEOUT) {
        (void)CP_PostTask(SDF_MemFree, param, NULL);
        return INVALID_GROUP_ID;
    } else if (ret != CP_OK) {
        SDF_MemFree(param);
        return INVALID_GROUP_ID;
    }
    uint32_t gid = param->gid;
    SDF_MemFree(param);
    return gid;
}

void CdsmRecoverMebInner(void *arg)
{
    RecoverMeb_S *recover = (RecoverMeb_S *)arg;
    CdsmCoopSet_S *set = CdsmFindCoopSetById(recover->gid);
    CP_CHECK_LOG_RETURN_VOID(set != NULL && !set->deletePending, "[CDSM] group missing or cleanup pending");

    for (uint8_t i = 0; i < recover->num; i++) {
        CdsmCoopSetMeb_S meb = {0};
        (void)memcpy_s(&meb.addr, sizeof(SLE_Addr_S), &recover->addr[i], sizeof(SLE_Addr_S));
        if (!CdsmAddCoopSetMember(recover->gid, &meb)) {
            CP_LOG_ERROR("[CDSM] add member into set failed when recover meb, gid: %d", recover->gid);
        }
    }
}

void NLSTK_CdsmRecoverMeb(uint32_t gid, uint8_t num, SLE_Addr_S *addr)
{
    CP_CHECK_LOG_RETURN_VOID(addr != NULL, "[CDSM] addr is null");
    RecoverMeb_S *recover = (RecoverMeb_S *)SDF_MemZalloc(sizeof(RecoverMeb_S) + sizeof(SLE_Addr_S) * num);
    CP_CHECK_LOG_RETURN_VOID(recover != NULL, "[CDSM] recover malloc error");
    recover->gid = gid;
    recover->num = num;
    for (uint8_t i = 0; i < num; i++) {
        (void)memcpy_s(&recover->addr[i], sizeof(SLE_Addr_S), &addr[i], sizeof(SLE_Addr_S));
    }
    CP_CHECK_LOG_RETURN_VOID(CP_PostTask(CdsmRecoverMebInner, recover, SDF_MemFree) == CP_OK,
        "[CDSM] post task error");
}

static void CdsmRemoveSetInner(void *arg)
{
    uint32_t *gid = (uint32_t *)arg;
    CdsmCoopSet_S *coopSet = CdsmFindCoopSetById(*gid);
    CP_CHECK_LOG_RETURN_VOID(coopSet != NULL, "[CDSM] coopSet is null");
    for (size_t i = 0; i < coopSet->mebs->size; i++) {
        CdsmCoopSetMeb_S *meb = SDF_VectorElementAt(coopSet->mebs, i);
        if (meb->appId != SSAP_APP_INVALID_ID) {
            SsapcAppRegParam_S param = {.appId = meb->appId};
            SsapcAppDeregister(&param);
            meb->appId = SSAP_APP_INVALID_ID;
        }
    }
    CdsmDeleteCoopSet(*gid);
}

void NLSTK_CdsmRemoveSet(uint32_t gid)
{
    uint32_t *tempGid = (uint32_t *)SDF_MemZalloc(sizeof(uint32_t));
    CP_CHECK_LOG_RETURN_VOID(tempGid != NULL, "[CDSM] tempGid malloc error");
    *tempGid = gid;
    CP_CHECK_LOG_RETURN_VOID(CP_PostTask(CdsmRemoveSetInner, tempGid, SDF_MemFree) == CP_OK,
        "[CDSM] post task error");
}

typedef struct {
    SLE_Addr_S addr;
    NLSTK_CdsmAdvMode_E mode;
} CdsmAdvStartRequest_S;

typedef struct {
    NLSTK_CdsmAdvMode_E mode;
} CdsmAdvIntervalRequest_S;

static void CdsmStartAdvInner(void *arg)
{
    CdsmAdvStartRequest_S *request = arg;
    CP_CHECK_LOG_RETURN_VOID(request != NULL, "[CDSM] start request is null");
    (void)CdsmStartAdv(&request->addr, request->mode);
}

/* CP_PostTask在成功和失败时均接管参数；广播生命周期由CP状态机推进。 */
static void CdsmPostStopRequest(SLE_Addr_S *addr, SDF_WorkCb task)
{
    CP_CHECK_LOG_RETURN_VOID(addr != NULL, "[CDSM] addr is null");
    SLE_Addr_S *request = SDF_MemZalloc(sizeof(*request));
    CP_CHECK_LOG_RETURN_VOID(request != NULL, "[CDSM] adv request malloc failed");
    *request = *addr;
    uint32_t ret = CP_PostTask(task, request, SDF_MemFree);
    CP_CHECK_LOG_RETURN_VOID(ret == CP_OK, "[CDSM] adv request post failed: %u", ret);
}

void NLSTK_CdsmStartAdv(SLE_Addr_S *addr, NLSTK_CdsmAdvMode_E mode)
{
    CP_CHECK_LOG_RETURN_VOID(addr != NULL, "[CDSM] addr is null");
    CP_CHECK_LOG_RETURN_VOID(mode == CDSM_ADV_MODE_DEFAULT || mode == CDSM_ADV_MODE_LONG,
        "[CDSM] invalid start mode: %d", mode);
    CdsmAdvStartRequest_S *request = SDF_MemZalloc(sizeof(*request));
    CP_CHECK_LOG_RETURN_VOID(request != NULL, "[CDSM] start request malloc failed");
    request->addr = *addr;
    request->mode = mode;
    CP_CHECK_LOG_RETURN_VOID(CP_PostTask(CdsmStartAdvInner, request, SDF_MemFree) == CP_OK,
        "[CDSM] start request post failed");
}

static void CdsmStopAdvInner(void *arg)
{
    SLE_Addr_S *addr = (SLE_Addr_S *)arg;
    CP_CHECK_LOG_RETURN_VOID(addr != NULL, "[CDSM] addr is null");
    CdsmCoopSet_S *coopSet = CdsmFindCoopSetByAddr(addr);
    CP_CHECK_LOG_RETURN_VOID(coopSet != NULL, "[CDSM] coopSet is null");
    CdsmStopAdv(coopSet);
}

void NLSTK_CdsmStopAdv(SLE_Addr_S *addr)
{
    CdsmPostStopRequest(addr, CdsmStopAdvInner);
}

static void CdsmConnectInner(void *arg)
{
    SLE_Addr_S *addr = (SLE_Addr_S *)arg;
    CP_CHECK_LOG_RETURN_VOID(addr != NULL, "[CDSM] addr is null");
    CdsmCoopSet_S *coopSet = CdsmFindCoopSetByAddr(addr);
    CP_CHECK_LOG_RETURN_VOID(coopSet != NULL && !coopSet->deletePending,
        "[CDSM] group missing or cleanup pending");
    CdsmCoopSetMeb_S *setMeb = CdsmFindCoopSetMember(coopSet->gid, addr);
    CP_CHECK_LOG_RETURN_VOID(setMeb != NULL, "[CDSM] setMeb is null");
    CP_CHECK_LOG_RETURN_VOID(CdsmRegisterSsapApp(setMeb) == NLSTK_OK, "[CDSM] setMeb register failed");
    CdsmConnectProfile(setMeb);
}

uint32_t NLSTK_CdsmConnect(SLE_Addr_S *addr)
{
    CP_CHECK_LOG_RETURN(addr != NULL, NLSTK_ERRCODE_POINTER_NULL, "[CDSM] addr is null");
    SLE_Addr_S *tempAddr = (SLE_Addr_S *)SDF_MemZalloc(sizeof(SLE_Addr_S));
    CP_CHECK_LOG_RETURN(tempAddr != NULL, NLSTK_ERRCODE_MALLOC_FAIL, "[CDSM] tempAddr is null");
    (void)memcpy_s(tempAddr, sizeof(SLE_Addr_S), addr, sizeof(SLE_Addr_S));
    CP_CHECK_LOG_RETURN(CP_PostTask(CdsmConnectInner, tempAddr, SDF_MemFree) == CP_OK, NLSTK_ERRCODE_TASK_FAIL,
        "[CDSM] post task error");
    return NLSTK_ERRCODE_SUCCESS;
}

static void CdsmDisconnectInner(void *arg)
{
    SLE_Addr_S *addr = (SLE_Addr_S *)arg;
    CP_CHECK_LOG_RETURN_VOID(addr != NULL, "[CDSM] addr is null");
    CdsmCoopSet_S *coopSet = CdsmFindCoopSetByAddr(addr);
    CP_CHECK_LOG_RETURN_VOID(coopSet != NULL, "[CDSM] coopSet is null");
    CdsmCoopSetMeb_S *setMeb = CdsmFindCoopSetMember(coopSet->gid, addr);
    CP_CHECK_LOG_RETURN_VOID(setMeb != NULL, "[CDSM] setMeb is null");
    NLSTK_SsapClientDisconnect(setMeb->appId);
}

uint32_t NLSTK_CdsmDisconnect(SLE_Addr_S *addr)
{
    CP_CHECK_LOG_RETURN(addr != NULL, NLSTK_ERRCODE_POINTER_NULL, "[CDSM] addr is null");
    SLE_Addr_S *tempAddr = (SLE_Addr_S *)SDF_MemZalloc(sizeof(SLE_Addr_S));
    CP_CHECK_LOG_RETURN(tempAddr != NULL, NLSTK_ERRCODE_MALLOC_FAIL, "[CDSM] tempAddr is null");
    (void)memcpy_s(tempAddr, sizeof(SLE_Addr_S), addr, sizeof(SLE_Addr_S));
    CP_CHECK_LOG_RETURN(CP_PostTask(CdsmDisconnectInner, tempAddr, SDF_MemFree) == CP_OK, NLSTK_ERRCODE_TASK_FAIL,
        "[CDSM] post task error");
    return NLSTK_ERRCODE_SUCCESS;
}

static void CdsmFindGidByAddrInner(void *arg)
{
    AddrGidParam_S *param = (AddrGidParam_S *)arg;
    CdsmCoopSet_S *set = CdsmFindCoopSetByAddr(&param->addr);
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] not find set");
    param->gid = set->gid;
}

uint32_t NLSTK_CdsmFindGidByAddr(SLE_Addr_S *addr)
{
    CP_CHECK_LOG_RETURN(addr != NULL, INVALID_GROUP_ID, "[CDSM] addr is null");
    AddrGidParam_S *param = (AddrGidParam_S *)SDF_MemZalloc(sizeof(AddrGidParam_S));
    CP_CHECK_LOG_RETURN(param != NULL, INVALID_GROUP_ID, "[CDSM] param is null");
    (void)memcpy_s(&param->addr, sizeof(SLE_Addr_S), addr, sizeof(SLE_Addr_S));
    param->gid = INVALID_GROUP_ID;
    uint32_t ret = CP_PostTaskBlocked(CdsmFindGidByAddrInner, param, NULL, SEM_ALWAYS_WAIT);
    if (ret == NLSTK_ERRCODE_TASK_TIMEOUT) {
        (void)CP_PostTask(SDF_MemFree, param, NULL);
        return INVALID_GROUP_ID;
    } else if (ret != CP_OK) {
        SDF_MemFree(param);
        return INVALID_GROUP_ID;
    }
    uint32_t gid = param->gid;
    SDF_MemFree(param);
    return gid;
}

static void CdsmFindAllAddrByGidInner(void *arg)
{
    AllAddr_S *allAddr = (AllAddr_S *)arg;
    CdsmCoopSet_S *set = CdsmFindCoopSetById(allAddr->gid);
    CP_CHECK_LOG_RETURN_VOID(set != NULL, "[CDSM] not find coop set");
    CdsmCoopSetMeb_S *meb = NULL;
    SLE_Addr_S *addr = NULL;
    for (size_t i = 0; i < set->mebs->size; i++) {
        meb = SDF_VectorElementAt(set->mebs, i);
        addr = (SLE_Addr_S *)SDF_MemZalloc(sizeof(SLE_Addr_S));
        if (addr == NULL) {
            CP_LOG_ERROR("[CDSM] addr malloc error");
            return;
        }
        (void)memcpy_s(addr, sizeof(SLE_Addr_S), &meb->addr, sizeof(SLE_Addr_S));
        if (!SDF_VectorEmplaceBack(allAddr->addrList, addr)) {
            CP_LOG_ERROR("[CDSM] addr emplace back allAddrList error");
            SDF_MemFree(addr);
            return;
        }
    }
}

static void FreeAllAddr(void *arg)
{
    AllAddr_S *allAddr = (AllAddr_S *)arg;
    SDF_DestroyVector(allAddr->addrList);
    SDF_MemFree(allAddr);
}

SDF_Vector_S *NLSTK_CdsmFindAllAddrByGid(uint32_t gid)
{
    AllAddr_S *allAddr = (AllAddr_S *)SDF_MemZalloc(sizeof(AllAddr_S));
    CP_CHECK_LOG_RETURN(allAddr != NULL, NULL, "[CDSM] allAddr is null");
    allAddr->gid = gid;
    SDF_Traits addrTraits = {.dtor = SDF_MemFree};
    allAddr->addrList = SDF_CreateVector(addrTraits);
    if (allAddr->addrList == NULL) {
        CP_LOG_ERROR("[CDSM] addrList create error");
        SDF_MemFree(allAddr);
        return NULL;
    }
    if (CP_PostTaskBlocked(CdsmFindAllAddrByGidInner, allAddr, NULL, SEM_ALWAYS_WAIT) != CP_OK) {
        CP_LOG_ERROR("[CDSM] post task failed");
        CP_PostTask(NULL, allAddr, FreeAllAddr);
        return NULL;
    }
    SDF_Vector_S *addrList = allAddr->addrList;
    SDF_MemFree(allAddr);
    return addrList;
}

static void CdsmRegisterCallbacksInner(void *arg)
{
    CdsmRegisterCallbacks((const NLSTK_CdsmCallbacks_S *)arg);
}

void NLSTK_CdsmRegisterCallbacks(const NLSTK_CdsmCallbacks_S *callbacks)
{
    CP_CHECK_LOG_RETURN_VOID(callbacks != NULL, "[CDSM] callbacks is null");
    NLSTK_CdsmCallbacks_S *request = SDF_MemZalloc(sizeof(*request));
    CP_CHECK_LOG_RETURN_VOID(request != NULL, "[CDSM] callbacks malloc failed");
    *request = *callbacks;
    CP_CHECK_LOG_RETURN_VOID(CP_PostTask(CdsmRegisterCallbacksInner, request, SDF_MemFree) == CP_OK,
        "[CDSM] callbacks post failed");
}

static void CdsmChangeInviteAdvIntervalInner(void *arg)
{
    CdsmAdvIntervalRequest_S *request = arg;
    CP_CHECK_LOG_RETURN_VOID(request != NULL, "[CDSM] interval request is null");
    CdsmChangeAllAdvIntervals(request->mode);
}

void NLSTK_CdsmChangeInviteAdvInterval(NLSTK_CdsmAdvMode_E mode)
{
    CP_CHECK_LOG_RETURN_VOID(mode == CDSM_ADV_MODE_DEFAULT || mode == CDSM_ADV_MODE_LONG,
        "[CDSM] invalid interval mode: %d", mode);
    CdsmAdvIntervalRequest_S *request = SDF_MemZalloc(sizeof(*request));
    CP_CHECK_LOG_RETURN_VOID(request != NULL, "[CDSM] interval request malloc failed");
    request->mode = mode;
    CP_CHECK_LOG_RETURN_VOID(CP_PostTask(CdsmChangeInviteAdvIntervalInner, request, SDF_MemFree) == CP_OK,
        "[CDSM] interval request post failed");
}