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
#include "cdsm.h"
#include "cpfwk_log.h"
#include "cdsm_tbl.h"
#include "cdsm_control.h"
#include "nlstk_public_define.h"

static NLSTK_CdsmCallbacks_S g_eventCallbacks;

uint32_t CdsmInit(void)
{
    CdsmResetAdvMode();
    CdsmSetInit();
    return NLSTK_OK;
}

void CdsmDeInit(void)
{
    CdsmSetDeInit();
    CdsmResetAdvMode();
    g_eventCallbacks = (NLSTK_CdsmCallbacks_S){0};
}

void CdsmDisable(void)
{
    CdsmClearSet();
    CdsmResetAdvMode();
}

void CdsmRegisterCallbacks(const NLSTK_CdsmCallbacks_S *callbacks)
{
    CP_CHECK_LOG_RETURN_VOID(callbacks != NULL, "[CDSM] callbacks is null");
    g_eventCallbacks = *callbacks;
}

NLSTK_CdsmEventCbk CdsmGetEventCbk(void)
{
    return g_eventCallbacks.eventCbk;
}

NLSTK_CdsmAdvEventCbk CdsmGetAdvEventCbk(void)
{
    return g_eventCallbacks.advEventCbk;
}