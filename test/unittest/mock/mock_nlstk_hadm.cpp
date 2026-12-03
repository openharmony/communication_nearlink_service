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

// NLSTK hadm C-API 边界 mock：链接抢占——本文件定义优先于 libnearlink_stack.so

#include <atomic>
#include <cstring>

#include "hadm_api.h"
#include "securec.h"

#include "mock_nlstk_hadm.h"

namespace {
bool g_startSuccess = true;
bool g_stopSuccess = true;
bool g_stateSuccess = true;
uint8_t g_state = 0;
uint32_t g_addrCount = 0;
/* 计数器由 hadm ffrt 线程递增、用例线程轮询，atomic 消除数据竞争 */
std::atomic<uint32_t> g_startCalls{0};
std::atomic<uint32_t> g_stopCalls{0};
constexpr uint8_t MOCK_ADDR_LAST_BYTE = 0x66;
} // namespace

void MockNlstkHadmSetSoundingStartResult(bool success)
{
    g_startSuccess = success;
}

void MockNlstkHadmSetSoundingStopResult(bool success)
{
    g_stopSuccess = success;
}

void MockNlstkHadmSetSoundingStateResult(bool success, uint8_t state)
{
    g_stateSuccess = success;
    g_state = state;
}

void MockNlstkHadmSetSoundingAddrCount(uint32_t count)
{
    g_addrCount = count;
}

uint32_t MockNlstkHadmGetStartCalls()
{
    return g_startCalls;
}

uint32_t MockNlstkHadmGetStopCalls()
{
    return g_stopCalls;
}

void MockNlstkHadmResetInjection()
{
    g_startSuccess = true;
    g_stopSuccess = true;
    g_stateSuccess = true;
    g_state = 0;
    g_addrCount = 0;
    g_startCalls = 0;
    g_stopCalls = 0;
}

extern "C" {
NLSTK_Errcode_E HadmRegCbk(HadmSoundingCbk_S *cbk)
{
    (void)cbk;
    return NLSTK_ERRCODE_SUCCESS;
}

NLSTK_Errcode_E HadmStartSounding(SLE_Addr_S *addr, HadmConnectionParam_S *param, HadmSoundingParam_S *soundParam)
{
    (void)addr;
    (void)param;
    (void)soundParam;
    g_startCalls++;
    return g_startSuccess ? NLSTK_ERRCODE_SUCCESS : NLSTK_ERRCODE_FAIL;
}

NLSTK_Errcode_E HadmStopSounding(SLE_Addr_S *addr)
{
    (void)addr;
    g_stopCalls++;
    return g_stopSuccess ? NLSTK_ERRCODE_SUCCESS : NLSTK_ERRCODE_FAIL;
}

NLSTK_Errcode_E HadmGetSoundingState(SLE_Addr_S *addr, uint8_t *state)
{
    (void)addr;
    if (!g_stateSuccess || state == nullptr) {
        return NLSTK_ERRCODE_FAIL;
    }
    *state = g_state;
    return NLSTK_ERRCODE_SUCCESS;
}

uint32_t HadmGetSoundingAddrInfo(SLE_Addr_S *addr, uint32_t maxNum)
{
    if (addr == nullptr || maxNum == 0 || g_addrCount == 0) {
        return 0;
    }
    (void)memset_s(&addr[0], sizeof(SLE_Addr_S), 0, sizeof(SLE_Addr_S));
    addr[0].type = 0;
    addr[0].addr[0] = MOCK_ADDR_LAST_BYTE;
    return g_addrCount;
}
} // extern "C"
