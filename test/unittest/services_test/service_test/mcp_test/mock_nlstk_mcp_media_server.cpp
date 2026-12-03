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

#include "nlstk_mcp_media_server.h"
#include "log.h"

#include <atomic>

namespace OHOS {
namespace Nearlink {
// 测试目的：协议栈 mock 观测点——记录属性上报/控制回告次数并可注入失败返回，
// 用例据此断言媒体属性是否按预期下发、失败分支是否走到。
std::atomic<uint32_t> g_updateMediaPropertyCount {0};
std::atomic<uint32_t> g_playControlResultCount {0};
std::atomic<uint32_t> g_updateMediaPropertyError {0};
std::atomic<int> g_lastPlayControlErrorCode {0};

void NlstkMcpMockReset()
{
    g_updateMediaPropertyCount.store(0);
    g_playControlResultCount.store(0);
    g_updateMediaPropertyError.store(0);
    g_lastPlayControlErrorCode.store(0);
}

uint8_t NlstkMcpMockLastPlayControlErrorCode()
{
    return static_cast<uint8_t>(g_lastPlayControlErrorCode.load());
}

uint32_t NlstkMcpMockUpdateMediaPropertyCount()
{
    return g_updateMediaPropertyCount.load();
}

uint32_t NlstkMcpMockPlayControlResultCount()
{
    return g_playControlResultCount.load();
}

void NlstkMcpMockSetUpdateMediaPropertyError(uint32_t err)
{
    g_updateMediaPropertyError.store(err);
}
} // namespace Nearlink
} // namespace OHOS

int32_t g_mockLastPlaybackState = -1; // 最后一次PLAYBACK_STATE写入值，供用例断言

uint32_t NLSTK_McpCreateMediaInstance(NLSTK_McpMediaInfo_S *basicInfo)
{
    HILOGI("[McpStack Mocker] NLSTK_McpCreateMediaInstance enter");
    return NLSTK_ERRCODE_SUCCESS;
}

uint32_t NLSTK_McpPlayControlResult(uint16_t requestId, int32_t instanceId, uint8_t errorCode)
{
    HILOGI("[McpStack Mocker] NLSTK_McpPlayControlResult enter");
    OHOS::Nearlink::g_playControlResultCount.fetch_add(1);
    OHOS::Nearlink::g_lastPlayControlErrorCode.store(errorCode);
    return NLSTK_ERRCODE_SUCCESS;
}

uint32_t NLSTK_McpMediaAuthorizeResult(uint16_t requestId, int32_t instanceId, NLSTK_McpPropertyType_E property,
    uint8_t errorCode)
{
    HILOGI("[McpStack Mocker] NLSTK_McpMediaAuthorizeResult enter");
    return NLSTK_ERRCODE_SUCCESS;
}

uint32_t NLSTK_McpUpdateMediaProperty(int32_t instanceId, NLSTK_McpPropertyType_E property, void *value)
{
    HILOGI("[McpStack Mocker] NLSTK_McpUpdateMediaProperty enter");
    OHOS::Nearlink::g_updateMediaPropertyCount.fetch_add(1);
    if (property == NLSTK_MCP_PLAYBACK_STATE && value != nullptr) {
        g_mockLastPlaybackState = static_cast<int32_t>(*static_cast<NLSTK_McpReadyState_E *>(value));
    }
    return OHOS::Nearlink::g_updateMediaPropertyError.load();
}

uint32_t NLSTK_McpDeleteMediaInstance(int32_t instanceId)
{
    HILOGI("[McpStack Mocker] NLSTK_McpDeleteMediaInstance enter");
    return NLSTK_ERRCODE_SUCCESS;
}
