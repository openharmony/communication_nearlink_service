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

#include "SleAudioFrameworkAdapter.h"
#include "log.h"

namespace OHOS {
namespace Nearlink {
namespace {
    bool g_mockAudioServiceActivate = false;
    bool g_mockBtOut = false;
    bool g_mockNearlinkOut = false;
}

void SetMockAudioServiceActivate(bool isActivate)
{
    g_mockAudioServiceActivate = isActivate;
}

void SetMockBtOut(bool isBtOut)
{
    g_mockBtOut = isBtOut;
}

void SetMockNearlinkOut(bool isNearlinkOut)
{
    g_mockNearlinkOut = isNearlinkOut;
}

void ClearMockAudioFwkState()
{
    g_mockAudioServiceActivate = false;
    g_mockBtOut = false;
    g_mockNearlinkOut = false;
}

SleAudioFrameworkAdapter& SleAudioFrameworkAdapter::GetInstance(void)
{
    static SleAudioFrameworkAdapter instance;
    return instance;
}

bool SleAudioFrameworkAdapter::IsAudioServiceActivate()
{
    HILOGI("[SleAudioFrameworkAdapter Mocker] IsAudioServiceActivate");
    return g_mockAudioServiceActivate;
}

bool SleAudioFrameworkAdapter::IsBtOut()
{
    HILOGI("[SleAudioFrameworkAdapter Mocker] IsBtOut");
    return g_mockBtOut;
}


void SleAudioFrameworkAdapter::RegisterAudioFrameworkAdapterListener()
{}

void SleAudioFrameworkAdapter::UnregisterAudioFrameworkAdapterListener()
{}

void SleAudioFrameworkAdapter::GetCurrentOutputPipeInfos()
{}

bool SleAudioFrameworkAdapter::IsMusicActive()
{
    return false;
}

bool SleAudioFrameworkAdapter::IsNearlinkOut()
{
    return g_mockNearlinkOut;
}

void SleAudioFrameworkAdapter::RegisterCollaborativeAudioListener()
{}

bool SleAudioFrameworkAdapter::GetDevicePlaybackInfo(const RawAddress &device, SleDevicePlaybackInfo &info)
{
    info = SleDevicePlaybackInfo{};
    return false;
}

} // namespace Nearlink
} // namespace OHOS
