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
