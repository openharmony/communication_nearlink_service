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

#include "nearlink_system_config.h"
#include "log.h"

namespace OHOS {
namespace Nearlink {
namespace {
    // 能力注入开关：默认 false 与既有套件行为一致（本端不支持通话自适应/双耳录音），
    // TearDown 统一复位，不跨用例泄漏
    bool g_mockVoiceCallAutorateSupported = false;
    bool g_mockDualRecordSupported = false;
}

void SetMockVoiceCallAutorateSupported(bool supported)
{
    g_mockVoiceCallAutorateSupported = supported;
}

void SetMockDualRecordSupported(bool supported)
{
    g_mockDualRecordSupported = supported;
}

/**
 * @brief NearlinkSystemConfig 的 mock 实现
 */

// 覆盖 IsIcceProfileSupported 方法
bool NearlinkSystemConfig::IsIcceProfileSupported()
{
    return true;
}

// 覆盖 IsAudioSupported 方法
bool NearlinkSystemConfig::IsAudioSupported()
{
    return true;
}

// 覆盖 IsDualRecordSupported 方法（开关驱动，默认 false）
bool NearlinkSystemConfig::IsDualRecordSupported()
{
    return g_mockDualRecordSupported;
}

// 覆盖 IsVoiceCallAutorateSupported 方法（开关驱动，默认 false）
bool NearlinkSystemConfig::IsVoiceCallAutorateSupported()
{
    return g_mockVoiceCallAutorateSupported;
}

// 覆盖 IsFrame4Supported 方法(门控走拒绝分支,配合精确断言)
bool NearlinkSystemConfig::IsFrame4Supported()
{
    return false;
}

} // namespace Nearlink
} // namespace OHOS
