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

#ifndef COMMON_EXT_FUNC_WRAPPER_H
#define COMMON_EXT_FUNC_WRAPPER_H

#include <stdint.h>
#include <stdbool.h>
#include "sdf_addr.h"

#ifdef __cplusplus
extern "C" {
#endif

bool COMMON_IsSupportConnHighSpeed(void);

// true means the CDSM invitation interval needs to be lengthened during a call.
bool COMMON_IsNeedChangeCdsmAdvInterval(void);

bool COMMON_IsSupportQueryQosInfo(void);

bool COMMON_IsSupportSetMaxInterval(void);

bool COMMON_IsSupportConnFramePowerLevel(void);

bool COMMON_IsSupportScanFilter(void);

bool COMMON_IsSupportCustomInterval(const SLE_Addr_S *addr, uint16_t *customInterval);

#ifdef __cplusplus
}
#endif

#endif