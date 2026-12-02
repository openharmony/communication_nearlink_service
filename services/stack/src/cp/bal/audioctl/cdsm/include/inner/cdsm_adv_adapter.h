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

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CDSM_ADV_ADAPTER_ABSENT = 0,
    CDSM_ADV_ADAPTER_DISABLED,
    CDSM_ADV_ADAPTER_ENABLED,
} CdsmAdvAdapterState_E;

struct CdsmCoopSet;

// Adapter operations and normalized event delivery execute on the CP thread.
// CDSM serializes commands by state and result.
uint8_t CdsmAdvAdapterCreateHandle(void);
CdsmAdvAdapterState_E CdsmAdvAdapterGetState(uint8_t handle);
uint32_t CdsmAdvAdapterStart(struct CdsmCoopSet *set);
uint32_t CdsmAdvAdapterDisable(uint8_t handle);
uint32_t CdsmAdvAdapterRemove(uint8_t handle);
// Release a local handle only when no DEVD task owns it yet.
void CdsmAdvAdapterReleaseHandle(uint8_t handle);
// Remove a CDSM-owned DEVD node while the CDSM module is being disabled.
void CdsmAdvAdapterForceRemoveHandle(uint8_t handle);

#ifdef __cplusplus
}
#endif

#endif