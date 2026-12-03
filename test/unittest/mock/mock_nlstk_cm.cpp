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

// NLSTK cm C-API 边界 mock：链接抢占——本文件定义优先于 libnearlink_stack.so
#include <cstdint>

#include "cm_api.h"
#include "nlstk_public_define_ext.h"

#include "mock_nlstk_cm.h"

namespace {
bool g_updateParamSuccess = false;
uint32_t g_updateParamCalls = 0;
} // namespace

void MockNlstkCmSetUpdateParamResult(bool success)
{
    g_updateParamSuccess = success;
}

uint32_t MockNlstkCmGetUpdateParamCalls()
{
    return g_updateParamCalls;
}

void MockNlstkCmResetInjection()
{
    g_updateParamSuccess = false;
    g_updateParamCalls = 0;
}

extern "C" {
uint32_t CM_ConnectUpdateParamReq(CM_ConnectUpdateParamReq_S *param)
{
    (void)param;
    g_updateParamCalls++;
    return g_updateParamSuccess ? NLSTK_ERRCODE_SUCCESS : NLSTK_ERRCODE_FAIL;
}
}
