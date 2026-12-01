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
#include "nearlink_dft_ue.h"
#include "log.h"

#include <atomic>

namespace OHOS {
namespace Nearlink {
namespace {
// 测试目的：DFT 打点 mock 观测点——记录音量/媒体控制打点次数与子场景码，
// 用例据此断言产品在成败分支上是否打了预期打点（仅加计数，不改原行为）。
std::atomic<int> g_audioControlUeCount {0};
std::atomic<int> g_audioSourceUeCount {0};
std::atomic<int> g_lastControlSubScene {-1};
} // namespace

void DftUeMockReset()
{
    g_audioControlUeCount.store(0);
    g_audioSourceUeCount.store(0);
    g_lastControlSubScene.store(-1);
}

int DftUeMockAudioControlCount()
{
    return g_audioControlUeCount.load();
}

int DftUeMockAudioSourceCount()
{
    return g_audioSourceUeCount.load();
}

int DftUeMockLastControlSubScene()
{
    return g_lastControlSubScene.load();
}

NearlinkDftUe& NearlinkDftUe::GetInstance()
{
    static NearlinkDftUe instance;
    return instance;
}

void NearlinkDftUe::WriteAudioControlUeAndExcep(const RawAddress &device, int sceneCode, int subSceneCode,
    uint16_t changeReason, NlErrCode controlResult)
{
    HILOGI("[NearlinkDftUe Mocker] WriteAudioControlUeAndExcep enter");
    g_audioControlUeCount.fetch_add(1);
    g_lastControlSubScene.store(subSceneCode);
}

void NearlinkDftUe::WriteAudioSourceDeviceUe(const RawAddress &curDevice, const RawAddress &oldDevice, int sceneCode,
    int subSceneCode)
{
    HILOGI("[NearlinkDftUe Mocker] WriteAudioSourceDeviceUe enter");
    g_audioSourceUeCount.fetch_add(1);
    // 测试目的：源端打点同样记录子场景码——用例按分档（零/低于一成/高于八成）断言
    // 最后一次打点归类，此前只计数不记录导致该值恒为初值。
    g_lastControlSubScene.store(subSceneCode);
}

}  // namespace Nearlink
}  // namespace OHOS