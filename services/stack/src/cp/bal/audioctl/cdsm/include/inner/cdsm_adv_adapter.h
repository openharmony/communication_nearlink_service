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
#ifndef CDSM_ADV_ADAPTER_H
#define CDSM_ADV_ADAPTER_H

#include <stdint.h>
#include <cdsm_tbl.h>

/*
 * DEVD 广播回调事件取值，与 DEVD 内部 DevdCbkEventType_E 顺序一致。
 * 适配层只按数值解码 NLSTK_DevdAdvCbkParam_S.event，不引用DEVD内部头文件；
 * 若DEVD调整该枚举顺序，需要同步修改这里。
 */
typedef enum {
    CDSM_DEVD_CBK_EVENT_SET_ADV_PARAMS = 0,
    CDSM_DEVD_CBK_EVENT_SET_ADV_DATA,
    CDSM_DEVD_CBK_EVENT_SET_SCAN_RSP_DATA,
    CDSM_DEVD_CBK_EVENT_ENABLE_ADV,
    CDSM_DEVD_CBK_EVENT_DISABLE_ADV,
    CDSM_DEVD_CBK_EVENT_REMOVE_ADV,
    CDSM_DEVD_CBK_EVENT_CLEAR_ADV,
    CDSM_DEVD_CBK_EVENT_TERMINATED_ADV,
    CDSM_DEVD_CBK_EVENT_SET_SCAN_PARAMS,
    CDSM_DEVD_CBK_EVENT_ENABLE_SCAN,
    CDSM_DEVD_CBK_EVENT_DISABLE_SCAN,
    CDSM_DEVD_CBK_EVENT_ADV_REPORT,
    CDSM_DEVD_CBK_EVENT_SET_SCAN_FILTER,
    CDSM_DEVD_CBK_EVENT_GET_PUBLIC_ADDR,
    CDSM_DEVD_CBK_EVENT_MAX,
} CdsmDevdCbkEvent_E;

#ifdef __cplusplus
extern "C" {
#endif

// Adapter operations and normalized event delivery execute on the CP thread.
// CDSM serializes commands by state and result.
CdsmCoopSetMeb_S *CdsmGetFirstDisconnectedMeb(CdsmCoopSet_S *coopSet);
uint8_t CdsmAdvAdapterCreateHandle(void);
uint32_t CdsmAdvAdapterStart(CdsmCoopSet_S *set);
uint32_t CdsmAdvAdapterDisable(uint8_t handle);
uint32_t CdsmAdvAdapterRemove(uint8_t handle);

#ifdef __cplusplus
}
#endif

#endif
