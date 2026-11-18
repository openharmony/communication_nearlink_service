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
#ifndef CDSM_EVENT_H
#define CDSM_EVENT_H

#include <stdint.h>
#include "sdf_addr.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CDSM_EVENT_DISCONNECT = 0,
    CDSM_EVENT_CONNECT,
} NLSTK_CdsmEventType_E;

typedef enum {
    CDSM_PROFILE_DISCONNECT = 0,
    CDSM_PROFILE_CONNECT,
} NLSTK_CdsmProfileState_E;

typedef struct {
    SLE_Addr_S addr;
    uint8_t state;
} NLSTK_CdsmMemInfo_S;

typedef struct {
    SLE_Addr_S addr;
    uint32_t gid;
    uint8_t type;
    uint8_t num;
    NLSTK_CdsmMemInfo_S *memInfo;
} NLSTK_CdsmEvent_S;

typedef void (*NLSTK_CdsmEventCbk)(NLSTK_CdsmEvent_S *event);

typedef enum {
    CDSM_ADV_MODE_DEFAULT = 0,
    CDSM_ADV_MODE_LONG,
} NLSTK_CdsmAdvMode_E;

typedef enum {
    CDSM_ADV_STATE_STARTING = 0,
    CDSM_ADV_STATE_RUNNING,
    CDSM_ADV_STATE_RECONFIGURING,
    CDSM_ADV_STATE_STOPPING,
    CDSM_ADV_STATE_STOPPED,
    CDSM_ADV_STATE_FAILED,
    CDSM_ADV_STATE_STOP_FAILED,
    CDSM_ADV_STATE_REMOVE_FAILED,
} NLSTK_CdsmAdvState_E;

typedef struct {
    uint32_t gid;
    NLSTK_CdsmAdvState_E state;
    uint32_t result;
} NLSTK_CdsmAdvEvent_S;

typedef void (*NLSTK_CdsmAdvEventCbk)(NLSTK_CdsmAdvEvent_S *event);

/* 两类回调一并注册；成员为NULL时不接收对应事件。 */
typedef struct {
    NLSTK_CdsmEventCbk eventCbk;
    NLSTK_CdsmAdvEventCbk advEventCbk;
} NLSTK_CdsmCallbacks_S;

#ifdef __cplusplus
}
#endif

#endif