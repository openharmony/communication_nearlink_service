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

// NLSTK hid C-API 边界 mock：链接抢占——本文件定义优先于 libnearlink_stack.so

// ponytail: 失败/成功且未挂 freeFunc 的组合会泄漏本 mock 的分配——产品契约是“内存由栈持有、
// 仅经 freeFunc 释放”，无回调组合属合成场景；每用例有界几笔，repeat 不累积

#include <new>

#include "hid_client_api.h"
#include "nlstk_public_define_ext.h"

#include "mock_nlstk_hid.h"

namespace {
bool g_infoInjected = false;
bool g_infoSuccess = false;
uint8_t g_infoDescType = 0;
uint16_t g_infoDescLen = 0;
bool g_infoWithFree = false;
bool g_connInjected = false;
bool g_connSuccess = false;
size_t g_connNum = 0;
bool g_connWithFree = false;
int g_infoFreeCalls = 0;
int g_connFreeCalls = 0;

void FreeHidInformation(void *ptr)
{
    g_infoFreeCalls++;
    auto *info = static_cast<HidInformation_S *>(ptr);
    if (info == nullptr) {
        return;
    }
    delete[] info->desc.desc;
    delete info;
}

void FreeHidConnectDevices(void *ptr)
{
    g_connFreeCalls++;
    delete[] static_cast<SLE_Addr_S *>(ptr);
}
} // namespace

void MockNlstkHidSetInformationResult(bool success, uint8_t descType, uint16_t descLen, bool attachFreeFunc)
{
    g_infoInjected = true;
    g_infoSuccess = success;
    g_infoDescType = descType;
    g_infoDescLen = descLen;
    g_infoWithFree = attachFreeFunc;
}

void MockNlstkHidSetConnectedDevicesResult(bool success, size_t deviceNum, bool attachFreeFunc)
{
    g_connInjected = true;
    g_connSuccess = success;
    g_connNum = deviceNum;
    g_connWithFree = attachFreeFunc;
}

int MockNlstkHidGetInformationFreeCalls()
{
    return g_infoFreeCalls;
}

int MockNlstkHidGetConnectedFreeCalls()
{
    return g_connFreeCalls;
}

void MockNlstkHidResetInjection()
{
    g_infoInjected = false;
    g_infoSuccess = false;
    g_infoDescType = 0;
    g_infoDescLen = 0;
    g_infoWithFree = false;
    g_connInjected = false;
    g_connSuccess = false;
    g_connNum = 0;
    g_connWithFree = false;
    g_infoFreeCalls = 0;
    g_connFreeCalls = 0;
}

extern "C" {
NLSTK_Errcode_E HidGetInformation(SLE_Addr_S *addr, HidInformation_S **info, HidFreeFunc *freeFunc)
{
    (void)addr;
    if (!g_infoInjected || info == nullptr) {
        if (info != nullptr) {
            *info = nullptr;
        }
        if (freeFunc != nullptr) {
            *freeFunc = nullptr;
        }
        return NLSTK_ERRCODE_FAIL;
    }
    HidInformation_S *value = new (std::nothrow) HidInformation_S();
    if (value == nullptr) {
        return NLSTK_ERRCODE_NOMEM;
    }
    value->desc.type = g_infoDescType;
    value->desc.descLen = g_infoDescLen;
    value->desc.desc = g_infoDescLen > 0 ? new (std::nothrow) uint8_t[g_infoDescLen]() : nullptr;
    *info = value;
    if (freeFunc != nullptr) {
        *freeFunc = g_infoWithFree ? FreeHidInformation : nullptr;
    }
    return g_infoSuccess ? NLSTK_ERRCODE_SUCCESS : NLSTK_ERRCODE_FAIL;
}

NLSTK_Errcode_E HidGetConnectedDevice(SLE_Addr_S **addrs, size_t *num, HidFreeFunc *freeFunc)
{
    if (!g_connInjected || addrs == nullptr || num == nullptr) {
        if (addrs != nullptr) {
            *addrs = nullptr;
        }
        if (num != nullptr) {
            *num = 0;
        }
        if (freeFunc != nullptr) {
            *freeFunc = nullptr;
        }
        return NLSTK_ERRCODE_FAIL;
    }
    SLE_Addr_S *value = new (std::nothrow) SLE_Addr_S[g_connNum]();
    if (value == nullptr) {
        return NLSTK_ERRCODE_NOMEM;
    }
    for (size_t i = 0; i < g_connNum; i++) {
        value[i].type = 0;
        value[i].addr[0] = static_cast<uint8_t>(i + 1);
    }
    *addrs = value;
    *num = g_connNum;
    if (freeFunc != nullptr) {
        *freeFunc = g_connWithFree ? FreeHidConnectDevices : nullptr;
    }
    return g_connSuccess ? NLSTK_ERRCODE_SUCCESS : NLSTK_ERRCODE_FAIL;
}
}
