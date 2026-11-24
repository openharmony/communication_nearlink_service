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
#include "cdsm_adv_adapter.h"

#include "cdsm_tbl.h"
#include "cdsm_encp.h"
#include "cp_worker.h"
#include "cpfwk_log.h"
#include "nlstk_public_define.h"
#include "devd_adv.h"
#include "devd_local.h"
#include "nbc_api.h"
#include "nlstk_devd_api.h"
#include "sdf_mem.h"
#include "sdf_string.h"
#include "securec.h"

_Static_assert(DEVD_CBK_EVENT_ENABLE_ADV <= UINT8_MAX && DEVD_CBK_EVENT_DISABLE_ADV <= UINT8_MAX,
    "CDSM DEVD adv status values exceed storage width");
_Static_assert(ADV_DISABLED != ADV_ENABLED && ADV_DISABLED != DEVD_CBK_EVENT_ENABLE_ADV &&
    DEVD_CBK_EVENT_DISABLE_ADV != ADV_ENABLED &&
    DEVD_CBK_EVENT_DISABLE_ADV != DEVD_CBK_EVENT_ENABLE_ADV, "CDSM DEVD adv status values overlap");

#define CDSM_SERVICE_UUID 0x0600
// 广播参数
#define CDSM_SLE_ADV_ACCESS_MODE_SLE 0x02
#define CDSM_SLE_ADV_FLAG_GENERAL_DISC 0x01
#define CDSM_SLE_ADV_GT_ROLE_G_CAN_NOT_NEGO 0x03
#define CDSM_ADV_INTERVAL_MIN_DEFAULT DEVD_ADV_INTERVAL_MIN
#define CDSM_ADV_INTERVAL_MIN_LONG 0x000320
#if CDSM_ADV_INTERVAL_MIN_LONG < DEVD_ADV_INTERVAL_MIN || CDSM_ADV_INTERVAL_MIN_LONG > DEVD_ADV_INTERVAL_MAX
#error "CDSM long advertising interval is outside the DEVD range"
#endif
#define CDSM_ADV_INTERVAL_DEFAULT 0x001388
#define CDSM_ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY 0x00
#define CDSM_ADV_CHNL_ALL 0x07
#define CDSM_CM_CONN_PRIVATE_MIN_INTERVAL 0x50
#define CDSM_CM_CONN_PRIVATE_MAX_INTERVAL 0x50
#define CDSM_CM_CONN_MAX_LATENCY 0x00
#define CDSM_CM_CONN_PRIVATE_TIMEOUT 0xC8

// 广播数据
#define CDSM_ADV_PAYLOAD_LEN 18                 // 广播数据长度
#define CDSM_ADV_DATA_TYPE 0x03         // 合作集广播数据类型
#define CDSM_ADV_DATA_LEN 16            // 合作集广播数据长度
#define CDSM_DEV_SET_DATA_TYPE 0x11     // 定向连接合作设备集合邀请

static bool CdsmBuildAdvPayload(CdsmCoopSet_S *set, uint8_t *payload)
{
    uint8_t *cursor = payload;
    (*cursor++) = CDSM_ADV_DATA_TYPE;
    (*cursor++) = CDSM_ADV_DATA_LEN;
    uint16_t uuid = CDSM_SERVICE_UUID;
    (void)memcpy_s(cursor, sizeof(uuid), &uuid, sizeof(uuid));
    cursor += sizeof(uuid);
    (*cursor++) = CDSM_DEV_SET_DATA_TYPE;
    (*cursor++) = 0;
    (*cursor++) = set->keyId;
    (*cursor++) = set->algoId;
    uint16_t random = 0;
    uint32_t setId = 0;
    uint32_t ret = CDSM_GenCoopSetId(set->key, CDSM_KEY_LEN, set->algoId, &random, &setId);
    CP_CHECK_LOG_RETURN(ret == NLSTK_OK, false, "[CDSM] gen coop id failed, result: %u", ret);
    (void)memcpy_s(cursor, sizeof(random), &random, sizeof(random));
    cursor += sizeof(random);
    (void)memcpy_s(cursor, sizeof(setId), &setId, sizeof(setId));
    cursor += sizeof(setId);
    (*cursor++) = 0;
    (*cursor++) = 0;
    (*cursor++) = 0;
    (*cursor++) = 0;
    CP_LOG_DEBUG("[CDSM] rand: 0x%x, setId: 0x%x", random, setId);
    CP_LOG_DEBUG("[CDSM] adv data: %s", SDF_GET_UINT8_STR(payload, CDSM_ADV_PAYLOAD_LEN));
    return true;
}

static CdsmCoopSetMeb_S *GetFirstDisconnectedMeb(CdsmCoopSet_S *coopSet)
{
    CdsmCoopSetMeb_S *meb = NULL;
    for (size_t i = 0; i < coopSet->mebs->size; i++) {
        meb = SDF_VectorElementAt(coopSet->mebs, i);
        if (meb != NULL && meb->state == CDSM_DISCONNECTED) {
            return meb;
        }
    }
    return NULL;
}

static void CdsmInitAdvParams(const CdsmCoopSet_S *coopSet, const CdsmCoopSetMeb_S *meb,
    NLSTK_DevdSetAdvParams_S *setParam, NLSTK_DevdConnParam_S *connParam)
{
    setParam->accessMode = CDSM_SLE_ADV_ACCESS_MODE_SLE;
    setParam->discoveryLevel = CDSM_SLE_ADV_FLAG_GENERAL_DISC;
    setParam->param.advHandle = coopSet->advHandle;
    setParam->param.advMode = ADV_MODE_CONNECTABLE_DIRECTED;
    setParam->param.advGtRole = ADV_GT_ROLE_G_CAN_NEGO; /* 合作集邀请广播暂定为：手机作为G节点，可协商 */
    if (coopSet->advStm.mode == CDSM_ADV_MODE_DEFAULT) {
        setParam->param.advIntervalMin = CDSM_ADV_INTERVAL_MIN_DEFAULT;  // 20ms
    } else {
        setParam->param.advIntervalMin = CDSM_ADV_INTERVAL_MIN_LONG; // 100ms
    }
    setParam->param.advIntervalMax = CDSM_ADV_INTERVAL_DEFAULT;   // ADV_INTERVAL_DEFAULT
    setParam->param.advChannelMap = CDSM_ADV_CHNL_ALL;
    (void)memcpy_s(&setParam->param.ownAddr, sizeof(SLE_Addr_S), NBC_GetPublicAddress(), sizeof(SLE_Addr_S));
    connParam->intervalMin = CDSM_CM_CONN_PRIVATE_MIN_INTERVAL;
    connParam->intervalMax = CDSM_CM_CONN_PRIVATE_MAX_INTERVAL;
    connParam->maxLatency = CDSM_CM_CONN_MAX_LATENCY;
    connParam->supervisionTimeout = CDSM_CM_CONN_PRIVATE_TIMEOUT;
    setParam->param.connParam = connParam;
    (void)memcpy_s(&setParam->param.peerAddr, sizeof(SLE_Addr_S), &meb->addr, sizeof(SLE_Addr_S));
}

uint32_t CdsmAdvAdapterStart(CdsmCoopSet_S *set)
{
    CP_CHECK_LOG_RETURN(set != NULL && set->mebs != NULL,
        NLSTK_ERRCODE_POINTER_NULL, "[CDSM] coop set/member vector is null");
    CdsmCoopSetMeb_S *member = GetFirstDisconnectedMeb(set);
    CP_CHECK_LOG_RETURN(member != NULL, NLSTK_ERRCODE_FAIL, "[CDSM] no disconnected member, gid: %u", set->gid);
    uint8_t payload[CDSM_ADV_PAYLOAD_LEN] = {0};
    CP_CHECK_LOG_RETURN(CdsmBuildAdvPayload(set, payload), NLSTK_ERRCODE_FAIL, "[CDSM] build adv payload failed");
    NLSTK_DevdSetAdvParams_S params = {0};
    NLSTK_DevdConnParam_S connParams = {0};
    CdsmInitAdvParams(set, member, &params, &connParams);
    params.data.advDataLen = sizeof(payload);
    params.data.advData = payload;
    params.data.scanRspDataLen = sizeof(payload);
    params.data.scanRspData = payload;
    CP_LOG_INFO("[CDSM] submit invite adv start, gid: %u, handle: %u, mode: %s(%d)",
        set->gid, set->advHandle,
        set->advStm.mode == CDSM_ADV_MODE_DEFAULT ? "DEFAULT" : "LONG", set->advStm.mode);
    // NLSTK_DevdStartAdv synchronously deep-copies parameters and both payloads before posting.
    return NLSTK_DevdStartAdv(&params);
}

CdsmAdvAdapterState_E CdsmAdvAdapterGetState(uint8_t handle)
{
    DevdAdvNode_S *node = DevdGetAdvNode(handle, DEVD_ADV_LIST);
    if (node == NULL) {
        return CDSM_ADV_ADAPTER_ABSENT;
    }
    if (node->status != DEVD_SLE_STATUS_IDLE) {
        return CDSM_ADV_ADAPTER_BUSY;
    }
    // Normalize DEVD's legacy event-valued status and the standard enabled/disabled status.
    if (node->advStatus == ADV_DISABLED || node->advStatus == DEVD_CBK_EVENT_DISABLE_ADV) {
        return CDSM_ADV_ADAPTER_DISABLED;
    }
    if (node->advStatus != ADV_ENABLED && node->advStatus != DEVD_CBK_EVENT_ENABLE_ADV) {
        CP_LOG_WARN("[CDSM] unknown DEVD adv status, handle: %u, status: %u; assume enabled",
            handle, node->advStatus);
    }
    return CDSM_ADV_ADAPTER_ENABLED;
}

uint32_t CdsmAdvAdapterDisable(uint8_t handle)
{
    NLSTK_DevdSetAdvEnable_S enable = {.advHandle = handle};
    return NLSTK_DevdEnableAdv(&enable);
}

uint32_t CdsmAdvAdapterRemove(uint8_t handle)
{
    return NLSTK_DevdRemoveAdv(&handle);
}

void CdsmAdvAdapterReleaseHandle(uint8_t handle)
{
    // Only for a newly allocated handle whose start request has not been accepted by DEVD.
    DevdRemoveAdvNode(handle, DEVD_ADV_LIST);
}

void CdsmAdvAdapterForceRemoveHandle(uint8_t handle)
{
    if (handle == INVALID_ADV_HANDLE || DevdGetAdvNode(handle, DEVD_ADV_LIST) == NULL) {
        return;
    }
    DevdRemoveAdvNode(handle, DEVD_ADV_LIST);
}

static void CdsmAdvAdapterEventTask(void *arg)
{
    NLSTK_DevdAdvCbkParam_S *param = arg;
    CdsmCoopSet_S *set = CdsmFindCoopSetByAdvHandle(param->advHandle);
    if (set == NULL) {
        CP_LOG_INFO("[CDSM] ignore adv result: group missing, handle: %u, event: %u, result: %u",
            param->advHandle, param->event, param->result);
        return; // 模块关闭后不再处理旧回调。
    }
    CdsmAdvStmParam_S event = {.result = param->result};
    switch (param->event) {
        case DEVD_CBK_EVENT_ENABLE_ADV:
            event.what = CDSM_ADV_STM_ENABLE_RESULT;
            break;
        case DEVD_CBK_EVENT_DISABLE_ADV:
            event.what = CDSM_ADV_STM_DISABLE_RESULT;
            break;
        case DEVD_CBK_EVENT_REMOVE_ADV:
            event.what = CDSM_ADV_STM_REMOVE_RESULT;
            break;
        case DEVD_CBK_EVENT_TERMINATED_ADV:
            event.what = CDSM_ADV_STM_TERMINATED;
            break;
        default:
            CP_LOG_INFO("[CDSM] ignore unsupported adv result, gid: %u, handle: %u, event: %u",
                set->gid, param->advHandle, param->event);
            return;
    }
    (void)CdsmAdvStmCall(set, event);
}

static void CdsmAdvAdapterEventResultCbk(NLSTK_DevdAdvCbkParam_S *param)
{
    CP_CHECK_LOG_RETURN_VOID(param != NULL, "[CDSM] adv event is null");
    NLSTK_DevdAdvCbkParam_S *result = SDF_MemZalloc(sizeof(*result));
    CP_CHECK_LOG_RETURN_VOID(result != NULL, "[CDSM] adv result malloc failed");
    *result = *param;
    // DEVD返回上层回调后仍会访问node，下一步命令在回调退出后处理。
    CP_CHECK_LOG_RETURN_VOID(CP_PostTask(CdsmAdvAdapterEventTask, result, SDF_MemFree) == CP_OK,
        "[CDSM] adv event task failed, handle: %u", param->advHandle);
}

uint8_t CdsmAdvAdapterCreateHandle(void)
{
    return DevdCreateAdvHandle(CdsmAdvAdapterEventResultCbk);
}