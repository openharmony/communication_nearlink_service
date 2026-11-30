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

// NLSTK port C-API 边界 mock：链接抢占——本文件定义优先于 libnearlink_stack.so

#include <atomic>

#include "nlstk_port_client.h"
#include "nlstk_public_define_ext.h"

#include "mock_nlstk_port.h"

namespace {
int g_connectState = 0;
/* 计数器由 port ffrt 线程递增、用例线程轮询，atomic 消除数据竞争 */
std::atomic<int> g_connectStateCalls{0};
} // namespace

void MockNlstkPortSetConnectState(int state)
{
    g_connectState = state;
}

int MockNlstkPortGetConnectStateCalls()
{
    return g_connectStateCalls;
}

void MockNlstkPortResetInjection()
{
    g_connectState = 0;
    g_connectStateCalls = 0;
}

extern "C" {
NLSTK_Errcode_E NLSTK_PortGetConnectState(const SLE_Addr_S *addr, int *state)
{
    (void)addr;
    g_connectStateCalls++;
    if (state != nullptr) {
        *state = g_connectState;
    }
    return NLSTK_ERRCODE_SUCCESS;
}
}
