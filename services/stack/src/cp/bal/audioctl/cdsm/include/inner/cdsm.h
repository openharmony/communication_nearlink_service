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
#ifndef CDSM_H
#define CDSM_H

#include <stdint.h>
#include "cdsm_event.h"

#ifdef __cplusplus
extern "C" {
#endif

uint32_t CdsmInit(void);

void CdsmDeInit(void);

void CdsmDisable(void);

void CdsmResetAdvMode(void);

void CdsmRegisterCallbacks(const NLSTK_CdsmCallbacks_S *callbacks);

NLSTK_CdsmEventCbk CdsmGetEventCbk(void);

NLSTK_CdsmAdvEventCbk CdsmGetAdvEventCbk(void);

#ifdef __cplusplus
}
#endif

#endif