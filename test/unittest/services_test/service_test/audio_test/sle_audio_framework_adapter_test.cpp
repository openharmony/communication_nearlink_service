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

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <thread>
#include <vector>
#include <memory>

#include "nearlink_access_token_mock.h"
#include "SleAudioFrameworkAdapter.cpp"
#include "SleAudioFrameworkAdapter.h"
#include "McpServerService.h"
#include "log.h"
#include "parameter_default_provider.h"
#include "stub.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;
using ::testing::Return;
using ::testing::_;
using ::testing::Invoke;

namespace {
constexpr int TEST_DELAY_100_MS = 100;
constexpr int TEST_DELAY_1000_MS = 1000;
constexpr uint32_t DEFAULT_STREAM_ID = 1;
constexpr uint32_t DEFAULT_ROUTE_FLAG = 1;
constexpr int DEFAULT_STREAM_USAGE = 0;
constexpr int TEST_LIST_SIZE = 5;
constexpr int TEST_INDEX_0 = 0;
constexpr int TEST_INDEX_1 = 1;
constexpr int TEST_INDEX_2 = 2;
constexpr int LOOP_COUNT_TWO = 2;
constexpr int LOOP_COUNT_THREE = 3;
constexpr size_t LIST_SIZE_ONE = 1;
constexpr size_t LIST_SIZE_THREE = 3;
constexpr size_t BUNDLE_NAME_LENGTH_ZERO = 0;
constexpr uint32_t TIMER_STREAM_ID = 100;
constexpr uint32_t MAX_ROUTE_FLAG_LIST_SIZE_TEST = 256;
constexpr int TWO = 2;
constexpr int THREE = 3;
constexpr int INVALID_MUTE_CONTROL_TYPE = 99;
}

class SleAudioFrameworkAdapterTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};

void SleAudioFrameworkAdapterTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase SleAudioFrameworkAdapterTest start");
    NearlinkAccessTokenMock::SetNativeTokenInfo();
    HILOGI("SetUpTestCase SleAudioFrameworkAdapterTest end");
}

void SleAudioFrameworkAdapterTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase SleAudioFrameworkAdapterTest");
}

void SleAudioFrameworkAdapterTest::SetUp()
{
    HILOGI("SetUp SleAudioFrameworkAdapterTest.");
}

void SleAudioFrameworkAdapterTest::TearDown()
{
    HILOGI("TearDown SleAudioFrameworkAdapterTest.");
    SleAudioFrameworkAdapter::GetInstance().StopEmptyMuteScMcpPauseTimer(
        MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    SleAudioFrameworkAdapter::GetInstance().StopEmptyMuteScMcpPauseTimer(
        MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
    SleAudioFrameworkAdapter::GetInstance().StopEmptyMuteScMcpPauseTimer(
        MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);
    SleAudioFrameworkAdapter::GetInstance().ClearRouteFlagList();
}

RouteFlagInfo CreateRouteFlagInfo(uint32_t routeFlag, uint32_t streamId,
    uint32_t streamUsage, AudioStandard::RendererState status, const std::string& bundleName)
{
    return RouteFlagInfo {
        .routeFlag = routeFlag,
        .streamId = streamId,
        .streamUsage = streamUsage,
        .status = status,
        .bundleName = bundleName,
    };
}

AudioStandard::RendererStreamInfo CreateRendererStreamInfo(
    AudioStandard::RendererState state, AudioStandard::StreamUsage usage, uint32_t streamId,
    const std::string& bundleName)
{
    return AudioStandard::RendererStreamInfo {
        .state_ = state,
        .usage_ = usage,
        .streamId_ = streamId,
        .bundleName_ = bundleName,
    };
}

static inline RawAddress CreateTestDevice()
{
    return RawAddress("00:11:22:33:44:55");
}

/**
 * @tc.number: GetInstance001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, GetInstance001, TestSize.Level1)
{
    HILOGI("GetInstance001 start");
    SleAudioFrameworkAdapter& instance1 = SleAudioFrameworkAdapter::GetInstance();
    SleAudioFrameworkAdapter& instance2 = SleAudioFrameworkAdapter::GetInstance();
    EXPECT_EQ(&instance1, &instance2);
    HILOGI("GetInstance001 end");
}

/**
 * @tc.number: RouteFlagListOperation001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, RouteFlagListOperation001, TestSize.Level1)
{
    HILOGI("RouteFlagListOperation001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    auto info = CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "com.test.app");
    adapter.AddMemberRouteFlagList(info);

    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();
    EXPECT_EQ(list.size(), LIST_SIZE_ONE);
    EXPECT_EQ(list[TEST_INDEX_0].routeFlag, DEFAULT_ROUTE_FLAG);
    EXPECT_EQ(list[TEST_INDEX_0].streamId, DEFAULT_STREAM_ID);

    adapter.RemoveMemberRouteFlagList(DEFAULT_ROUTE_FLAG);
    EXPECT_TRUE(list.empty());
    HILOGI("RouteFlagListOperation001 end");
}

/**
 * @tc.number: RouteFlagListClear001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, RouteFlagListClear001, TestSize.Level1)
{
    HILOGI("RouteFlagListClear001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    auto info = CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "com.test.app");
    adapter.AddMemberRouteFlagList(info);
    adapter.ClearRouteFlagList();

    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();
    EXPECT_TRUE(list.empty());
    HILOGI("RouteFlagListClear001 end");
}

/**
 * @tc.number: GetBundleName001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, GetBundleName001, TestSize.Level1)
{
    HILOGI("GetBundleName001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    auto info = CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "com.test.bundle");
    adapter.AddMemberRouteFlagList(info);

    std::string bundleName = adapter.GetBundleName(DEFAULT_STREAM_ID);
    EXPECT_STREQ(bundleName.c_str(), "com.test.bundle");
    HILOGI("GetBundleName001 end");
}

/**
 * @tc.number: GetBundleName002
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, GetBundleName002, TestSize.Level1)
{
    HILOGI("GetBundleName002 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::string bundleName = adapter.GetBundleName(DEFAULT_STREAM_ID + 1);
    EXPECT_STREQ(bundleName.c_str(), "");
    HILOGI("GetBundleName002 end");
}

/**
 * @tc.number: IsCallStreamType001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, IsCallStreamType001, TestSize.Level1)
{
    HILOGI("IsCallStreamType001 start");
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_VOICE_RINGTONE));
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_VOICE_ASSISTANT));
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_RINGTONE));
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_VOICE_MODEM_COMMUNICATION));
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_VOICE_CALL_ASSISTANT));
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_VOICE_COMMUNICATION));
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_VIDEO_COMMUNICATION));
    HILOGI("IsCallStreamType001 end");
}

/**
 * @tc.number: IsCallStreamType002
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, IsCallStreamType002, TestSize.Level1)
{
    HILOGI("IsCallStreamType002 start");
    EXPECT_FALSE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_MUSIC));
    EXPECT_FALSE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_MOVIE));
    EXPECT_FALSE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_GAME));
    EXPECT_FALSE(SleAudioFrameworkAdapter::GetInstance().isCallStreamType(
        OHOS::AudioStandard::STREAM_USAGE_AUDIOBOOK));
    HILOGI("IsCallStreamType002 end");
}

/**
 * @tc.number: IsSlePipe001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, IsSlePipe001, TestSize.Level1)
{
    HILOGI("IsSlePipe001 start");
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().IsSlePipe(
        OHOS::AudioStandard::HDI_ADAPTER_TYPE_SLE));
    EXPECT_TRUE(SleAudioFrameworkAdapter::GetInstance().IsSlePipe(
        OHOS::AudioStandard::HDI_ADAPTER_TYPE_PRIMARY));
    EXPECT_FALSE(SleAudioFrameworkAdapter::GetInstance().IsSlePipe(
        OHOS::AudioStandard::HDI_ADAPTER_TYPE_USB));
    EXPECT_FALSE(SleAudioFrameworkAdapter::GetInstance().IsSlePipe(
        OHOS::AudioStandard::HDI_ADAPTER_TYPE_A2DP));
    HILOGI("IsSlePipe001 end");
}

/**
 * @tc.number: TimerOperation001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, TimerOperation001, TestSize.Level1)
{
    HILOGI("TimerOperation001 start");
    auto timer = std::make_shared<NearlinkTimer>([]() {});
    SleAudioFrameworkAdapter::GetInstance().SetEmptyMuteCheckTimer(
        MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM, timer);

    auto retrievedTimer = SleAudioFrameworkAdapter::GetInstance().GetEmptyMuteCheckTimer(
        MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    EXPECT_NE(retrievedTimer, nullptr);

    std::shared_ptr<NearlinkTimer> timer1 = SleAudioFrameworkAdapter::GetInstance().GetEmptyMuteCheckTimer(
        MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
    EXPECT_EQ(timer1, nullptr);

    std::shared_ptr<NearlinkTimer> timer2 = SleAudioFrameworkAdapter::GetInstance().GetEmptyMuteCheckTimer(
        MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);
    EXPECT_EQ(timer2, nullptr);
    HILOGI("TimerOperation001 end");
}

/**
 * @tc.number: TimerOperation002
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, TimerOperation002, TestSize.Level1)
{
    HILOGI("TimerOperation002 start");
    auto timer = std::make_shared<NearlinkTimer>([]() {});
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.SetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM, timer);
    adapter.SetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO, timer);
    adapter.SetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO, timer);

    EXPECT_NE(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM), nullptr);
    EXPECT_NE(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO), nullptr);
    EXPECT_NE(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO), nullptr);

    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);

    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM), nullptr);
    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO), nullptr);
    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO), nullptr);
    HILOGI("TimerOperation002 end");
}

/**
 * @tc.number: UpdateRouteFlagList001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, UpdateRouteFlagList001, TestSize.Level1)
{
    HILOGI("UpdateRouteFlagList001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::map<uint32_t, AudioStandard::RendererStreamInfo> rendererStreams;
    rendererStreams[DEFAULT_STREAM_ID] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID,
        "com.update.test");

    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();
    EXPECT_EQ(list.size(), LIST_SIZE_ONE);
    EXPECT_EQ(list[TEST_INDEX_0].routeFlag, DEFAULT_ROUTE_FLAG);
    EXPECT_EQ(list[TEST_INDEX_0].streamId, DEFAULT_STREAM_ID);
    HILOGI("UpdateRouteFlagList001 end");
}

/**
 * @tc.number: UpdateRouteFlagList002
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, UpdateRouteFlagList002, TestSize.Level1)
{
    HILOGI("UpdateRouteFlagList002 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::map<uint32_t, AudioStandard::RendererStreamInfo> rendererStreams;
    std::vector<AudioStandard::StreamUsage> usageTypes = {
        AudioStandard::STREAM_USAGE_UNKNOWN,
        AudioStandard::STREAM_USAGE_MUSIC,
        AudioStandard::STREAM_USAGE_VOICE_COMMUNICATION
    };

    for (int i = 0; i < LOOP_COUNT_THREE; i++) {
        AudioStandard::RendererStreamInfo info = CreateRendererStreamInfo(
            (i % TWO == 0) ? AudioStandard::RendererState::RENDERER_STOPPED
                           : AudioStandard::RendererState::RENDERER_RUNNING,
            usageTypes[i],
            DEFAULT_STREAM_ID + i,
            "com.test.app" + std::to_string(i));
        rendererStreams[DEFAULT_STREAM_ID + i] = info;
    }

    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();
    EXPECT_EQ(list.size(), LIST_SIZE_THREE);
    HILOGI("UpdateRouteFlagList002 end");
}

/**
 * @tc.number: UpdateRouteFlagList003
 * @tc.name:
 * @tc.desc: 测试bundleName长度超限截断
 */
HWTEST_F(SleAudioFrameworkAdapterTest, UpdateRouteFlagList003, TestSize.Level1)
{
    HILOGI("UpdateRouteFlagList003 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::map<uint32_t, AudioStandard::RendererStreamInfo> rendererStreams;
    std::string longBundleName(MAX_ROUTE_FLAG_LIST_SIZE_TEST, 'a');
    rendererStreams[DEFAULT_STREAM_ID] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID,
        longBundleName);

    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();
    EXPECT_EQ(list.size(), LIST_SIZE_ONE);
    EXPECT_EQ(list[TEST_INDEX_0].bundleName.length(), BUNDLE_NAME_LENGTH_ZERO);
    HILOGI("UpdateRouteFlagList003 end");
}

/**
 * @tc.number: JudgeEmptyStream001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeEmptyStream001, TestSize.Level1)
{
    HILOGI("JudgeEmptyStream001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG + 1, DEFAULT_STREAM_ID + 1,
        TEST_INDEX_1, AudioStandard::RendererState::RENDERER_STOPPED, "app2"));

    RawAddress device = CreateTestDevice();
    adapter.JudgeEmptyStreamByRendererState(device);
    HILOGI("JudgeEmptyStream001 end");
}

/**
 * @tc.number: JudgeEmptyStream002
 * @tc.name:
 * @tc.desc: 测试通话流存在时提前返回
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeEmptyStream002, TestSize.Level1)
{
    HILOGI("JudgeEmptyStream002 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        AudioStandard::STREAM_USAGE_VOICE_RINGTONE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG + 1, DEFAULT_STREAM_ID + 1,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "app2"));

    RawAddress device = CreateTestDevice();
    adapter.JudgeEmptyStreamByRendererState(device);
    HILOGI("JudgeEmptyStream002 end");
}

/**
 * @tc.number: JudgeDataMuteStream001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeDataMuteStream001, TestSize.Level1)
{
    HILOGI("JudgeDataMuteStream001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();
    RawAddress device = CreateTestDevice();
    adapter.JudgeDataMuteStreamByRendererState(
        device, DEFAULT_STREAM_ID, false);
    HILOGI("JudgeDataMuteStream001 end");
}

/**
 * @tc.number: JudgeVolumeMuteStream001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeVolumeMuteStream001, TestSize.Level1)
{
    HILOGI("JudgeVolumeMuteStream001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        AudioStandard::STREAM_USAGE_VOICE_RINGTONE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));

    RawAddress device = CreateTestDevice();
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    HILOGI("JudgeVolumeMuteStream001 end");
}

/**
 * @tc.number: StartEmptyMuteScMcpPauseTimer001
 * @tc.name:
 * @tc.desc: 测试定时器启动和停止
 */
HWTEST_F(SleAudioFrameworkAdapterTest, StartEmptyMuteScMcpPauseTimer001, TestSize.Level1)
{
    HILOGI("StartEmptyMuteScMcpPauseTimer001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);

    RawAddress device = CreateTestDevice();
    adapter.StartEmptyMuteScMcpPauseTimer(
        device, true, TIMER_STREAM_ID, MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    std::this_thread::sleep_for(std::chrono::milliseconds(TEST_DELAY_100_MS));
    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    HILOGI("StartEmptyMuteScMcpPauseTimer001 end");
}

/**
 * @tc.number: StartEmptyMuteScMcpPauseTimer002
 * @tc.name:
 * @tc.desc: 测试isStart为false时不启动定时器
 */
HWTEST_F(SleAudioFrameworkAdapterTest, StartEmptyMuteScMcpPauseTimer002, TestSize.Level1)
{
    HILOGI("StartEmptyMuteScMcpPauseTimer002 start");
    RawAddress device = CreateTestDevice();
    SleAudioFrameworkAdapter::GetInstance().StartEmptyMuteScMcpPauseTimer(
        device, false, TIMER_STREAM_ID, MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    HILOGI("StartEmptyMuteScMcpPauseTimer002 end");
}

/**
 * @tc.number: RegisterAudioFrameworkAdapterListenerEarlyReturn001
 * @tc.name: 静音控制开关未开启时不注册音频监听
 * @tc.desc: 开关参数缺省关闭时注册接口直接返回，不创建任何音频回调对象
 */
HWTEST_F(SleAudioFrameworkAdapterTest, RegisterAudioFrameworkAdapterListenerEarlyReturn001, TestSize.Level1)
{
    HILOGI("RegisterAudioFrameworkAdapterListenerEarlyReturn001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    uint8_t originalParam = ParameterManager::GetMuteControlEnable();
    if (originalParam == SLE_SUPPORT_AND_OPEN) {
        DefaultParameterProvider::GetInstance().UpdateMuteControlEnable(SLE_SUPPORT_AND_CLOSE);
    }
    adapter.RegisterAudioFrameworkAdapterListener();
    adapter.UnregisterAudioFrameworkAdapterListener();
    EXPECT_EQ(nullptr, adapter.audioOutputPipeCallback_);
    EXPECT_EQ(nullptr, adapter.audioRendererDataCallback_);
    DefaultParameterProvider::GetInstance().UpdateMuteControlEnable(originalParam);
    HILOGI("RegisterAudioFrameworkAdapterListenerEarlyReturn001 end");
}

/**
 * @tc.number: DftEmptyMuteCheckAllTypes001
 * @tc.name: 静音流维测场景码分发
 * @tc.desc: 三类静音控制类型与未知类型直调分发不越界，单测环境维测上报链路为空转（分支覆盖）
 */
HWTEST_F(SleAudioFrameworkAdapterTest, DftEmptyMuteCheckAllTypes001, TestSize.Level1)
{
    HILOGI("DftEmptyMuteCheckAllTypes001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    RawAddress device = CreateTestDevice();
    adapter.DftEmptyMuteCheck(device, MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM, DEFAULT_STREAM_ID);
    adapter.DftEmptyMuteCheck(device, MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO, DEFAULT_STREAM_ID);
    adapter.DftEmptyMuteCheck(device, MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO, DEFAULT_STREAM_ID);
    adapter.DftEmptyMuteCheck(device, static_cast<MCP_MUTE_CONTROL>(INVALID_MUTE_CONTROL_TYPE), DEFAULT_STREAM_ID);
    HILOGI("DftEmptyMuteCheckAllTypes001 end");
}

/**
 * @tc.number: EmptyMuteCheckTimerMatrix001
 * @tc.name: 静音检查定时器槽位读写
 * @tc.desc: 三类定时器槽位各自独立存取，未知类型不落槽位
 */
HWTEST_F(SleAudioFrameworkAdapterTest, EmptyMuteCheckTimerMatrix001, TestSize.Level1)
{
    HILOGI("EmptyMuteCheckTimerMatrix001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    MCP_MUTE_CONTROL types[] = {
        MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM,
        MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO,
        MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO,
    };
    for (MCP_MUTE_CONTROL type : types) {
        auto timer = std::make_shared<NearlinkTimer>([]() {});
        adapter.SetEmptyMuteCheckTimer(type, timer);
        EXPECT_EQ(timer, adapter.GetEmptyMuteCheckTimer(type));
        adapter.SetEmptyMuteCheckTimer(type, nullptr);
        EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));
    }
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(static_cast<MCP_MUTE_CONTROL>(INVALID_MUTE_CONTROL_TYPE)));
    auto stranger = std::make_shared<NearlinkTimer>([]() {});
    adapter.SetEmptyMuteCheckTimer(static_cast<MCP_MUTE_CONTROL>(INVALID_MUTE_CONTROL_TYPE), stranger);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(static_cast<MCP_MUTE_CONTROL>(INVALID_MUTE_CONTROL_TYPE)));
    HILOGI("EmptyMuteCheckTimerMatrix001 end");
}

/**
 * @tc.number: JudgeEmptyStreamTimerDecisions001
 * @tc.name: 空静音流判定对定时器的启停决策
 * @tc.desc: 存在通话流或运行中流时停止既有防抖定时器，仅停播流时不误停
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeEmptyStreamTimerDecisions001, TestSize.Level1)
{
    HILOGI("JudgeEmptyStreamTimerDecisions001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    RawAddress device = CreateTestDevice();
    auto type = MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM;
    auto presetTimer = [&adapter, type]() {
        adapter.SetEmptyMuteCheckTimer(type, std::make_shared<NearlinkTimer>([]() {}));
    };

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        AudioStandard::STREAM_USAGE_VOICE_RINGTONE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    presetTimer();
    adapter.JudgeEmptyStreamByRendererState(device);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app1"));
    presetTimer();
    adapter.JudgeEmptyStreamByRendererState(device);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG + 1, DEFAULT_STREAM_ID + 1,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_PAUSED, "app2"));
    presetTimer();
    adapter.JudgeEmptyStreamByRendererState(device);
    EXPECT_NE(nullptr, adapter.GetEmptyMuteCheckTimer(type));
    adapter.StopEmptyMuteScMcpPauseTimer(type);

    adapter.ClearRouteFlagList();
    presetTimer();
    adapter.JudgeEmptyStreamByRendererState(device);
    EXPECT_NE(nullptr, adapter.GetEmptyMuteCheckTimer(type));
    adapter.StopEmptyMuteScMcpPauseTimer(type);
    adapter.ClearRouteFlagList();
    HILOGI("JudgeEmptyStreamTimerDecisions001 end");
}

/**
 * @tc.number: JudgeDataMuteStreamTimerDecisions001
 * @tc.name: 数据静音流判定对定时器的启停决策
 * @tc.desc: 静音恢复立即停表，通话流停表，他流运行中不动作，匹配流忽略自身状态
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeDataMuteStreamTimerDecisions001, TestSize.Level1)
{
    HILOGI("JudgeDataMuteStreamTimerDecisions001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    RawAddress device = CreateTestDevice();
    auto type = MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO;
    auto presetTimer = [&adapter, type]() {
        adapter.SetEmptyMuteCheckTimer(type, std::make_shared<NearlinkTimer>([]() {}));
    };

    presetTimer();
    adapter.JudgeDataMuteStreamByRendererState(device, DEFAULT_STREAM_ID, false);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        AudioStandard::STREAM_USAGE_VOICE_RINGTONE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    presetTimer();
    adapter.JudgeDataMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID + 1,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app2"));
    presetTimer();
    adapter.JudgeDataMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_NE(nullptr, adapter.GetEmptyMuteCheckTimer(type));
    adapter.StopEmptyMuteScMcpPauseTimer(type);

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app1"));
    adapter.JudgeDataMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));
    adapter.ClearRouteFlagList();
    HILOGI("JudgeDataMuteStreamTimerDecisions001 end");
}

/**
 * @tc.number: JudgeVolumeMuteStreamTimerDecisions001
 * @tc.name: 音量静音流判定对定时器的启停决策
 * @tc.desc: 静音恢复立即停表，通话流停表，他流运行中不动作，匹配流忽略自身状态
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeVolumeMuteStreamTimerDecisions001, TestSize.Level1)
{
    HILOGI("JudgeVolumeMuteStreamTimerDecisions001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    RawAddress device = CreateTestDevice();
    auto type = MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO;
    auto presetTimer = [&adapter, type]() {
        adapter.SetEmptyMuteCheckTimer(type, std::make_shared<NearlinkTimer>([]() {}));
    };

    presetTimer();
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, false);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        AudioStandard::STREAM_USAGE_RINGTONE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    presetTimer();
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID + 1,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app2"));
    presetTimer();
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_NE(nullptr, adapter.GetEmptyMuteCheckTimer(type));
    adapter.StopEmptyMuteScMcpPauseTimer(type);

    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app1"));
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_EQ(nullptr, adapter.GetEmptyMuteCheckTimer(type));
    adapter.ClearRouteFlagList();
    HILOGI("JudgeVolumeMuteStreamTimerDecisions001 end");
}

namespace {
AudioStandard::DeviceType g_mockActiveOutputDevice = AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER;
bool g_mockMusicActive = false;
bool g_mockVoiceActive = false;

AudioStandard::DeviceType StubGetActiveOutputDevice(AudioStandard::AudioDevicesClientManager *self)
{
    (void)self;
    return g_mockActiveOutputDevice;
}

bool StubIsStreamActive(AudioStandard::AudioVolumeClientManager *self,
    OHOS::AudioStandard::AudioStreamType streamType)
{
    (void)self;
    if (streamType == OHOS::AudioStandard::AudioStreamType::STREAM_MUSIC) {
        return g_mockMusicActive;
    }
    return g_mockVoiceActive;
}

int32_t StubRegisterOutputPipeChangeCallback(AudioStandard::AudioEngineClientManager *self,
    std::shared_ptr<AudioStandard::AudioOutputPipeCallback> callback)
{
    (void)self;
    (void)callback;
    return 0;
}

int32_t StubUnregisterOutputPipeChangeCallback(AudioStandard::AudioEngineClientManager *self,
    std::shared_ptr<AudioStandard::AudioOutputPipeCallback> callback)
{
    (void)self;
    (void)callback;
    return 0;
}

void StubGetCurrentOutputPipeChangeInfos(AudioStandard::AudioEngineClientManager *self,
    std::vector<std::shared_ptr<AudioStandard::AudioOutputPipeInfo>> &infos)
{
    (void)self;
    infos.clear();
}

int32_t StubRegisterRendererDataTransferCallback(AudioStandard::AudioStreamClientManager *self,
    OHOS::AudioStandard::DataTransferMonitorParam param,
    std::shared_ptr<AudioStandard::AudioRendererDataTransferStateChangeCallback> callback)
{
    (void)self;
    (void)param;
    (void)callback;
    return 0;
}

int32_t StubUnregisterRendererDataTransferCallback(AudioStandard::AudioStreamClientManager *self,
    std::shared_ptr<AudioStandard::AudioRendererDataTransferStateChangeCallback> callback)
{
    (void)self;
    (void)callback;
    return 0;
}

void SetMockOutputDevice(AudioStandard::DeviceType device)
{
    g_mockActiveOutputDevice = device;
    g_mockMusicActive = false;
    g_mockVoiceActive = false;
}
}

/**
 * @tc.number: AudioDeviceAndStreamQueryWithStub001
 * @tc.name: 出声设备与流活跃查询
 * @tc.desc: 打桩音频查询返回值后，蓝牙/星闪出声判定与音乐/通话流活跃判定逐项符合预期
 */
HWTEST_F(SleAudioFrameworkAdapterTest, AudioDeviceAndStreamQueryWithStub001, TestSize.Level1)
{
    HILOGI("AudioDeviceAndStreamQueryWithStub001 start");
    Stub stub;
    stub.set(ADDR(AudioStandard::AudioDevicesClientManager, GetActiveOutputDevice), StubGetActiveOutputDevice);
    stub.set(ADDR(AudioStandard::AudioVolumeClientManager, IsStreamActive), StubIsStreamActive);
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();

    SetMockOutputDevice(AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER);
    EXPECT_FALSE(adapter.IsBtOut());
    EXPECT_FALSE(adapter.IsNearlinkOut());
    EXPECT_FALSE(adapter.IsMusicActive());
    EXPECT_FALSE(adapter.IsVoiceCallActive());
    EXPECT_FALSE(adapter.IsAudioServiceActivate());

    SetMockOutputDevice(AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_SCO);
    EXPECT_TRUE(adapter.IsBtOut());

    SetMockOutputDevice(AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_A2DP);
    EXPECT_TRUE(adapter.IsBtOut());

    SetMockOutputDevice(AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_A2DP_IN);
    EXPECT_TRUE(adapter.IsBtOut());

    SetMockOutputDevice(AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK);
    EXPECT_FALSE(adapter.IsBtOut());
    EXPECT_TRUE(adapter.IsNearlinkOut());

    SetMockOutputDevice(AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER);
    g_mockMusicActive = true;
    EXPECT_TRUE(adapter.IsMusicActive());
    EXPECT_TRUE(adapter.IsAudioServiceActivate());
    g_mockMusicActive = false;
    g_mockVoiceActive = true;
    EXPECT_TRUE(adapter.IsVoiceCallActive());
    EXPECT_TRUE(adapter.IsAudioServiceActivate());
    g_mockVoiceActive = false;
    HILOGI("AudioDeviceAndStreamQueryWithStub001 end");
}

/**
 * @tc.number: RegisterUnregisterAudioListenerWithStub001
 * @tc.name: 静音控制开关开启时的音频监听注册与注销
 * @tc.desc: 开关开启后注册创建回调对象并完成注销清理，回调对象随注销置空
 */
HWTEST_F(SleAudioFrameworkAdapterTest, RegisterUnregisterAudioListenerWithStub001, TestSize.Level1)
{
    HILOGI("RegisterUnregisterAudioListenerWithStub001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    uint8_t originalParam = ParameterManager::GetMuteControlEnable();
    DefaultParameterProvider::GetInstance().UpdateMuteControlEnable(SLE_SUPPORT_AND_OPEN);
    {
        Stub stub;
        stub.set(ADDR(AudioStandard::AudioEngineClientManager, RegisterOutputPipeChangeCallback),
            StubRegisterOutputPipeChangeCallback);
        stub.set(ADDR(AudioStandard::AudioEngineClientManager, UnregisterOutputPipeChangeCallback),
            StubUnregisterOutputPipeChangeCallback);
        stub.set(ADDR(AudioStandard::AudioEngineClientManager, GetCurrentOutputPipeChangeInfos),
            StubGetCurrentOutputPipeChangeInfos);
        stub.set(ADDR(AudioStandard::AudioStreamClientManager, RegisterRendererDataTransferCallback),
            StubRegisterRendererDataTransferCallback);
        stub.set(ADDR(AudioStandard::AudioStreamClientManager, UnregisterRendererDataTransferCallback),
            StubUnregisterRendererDataTransferCallback);

        adapter.RegisterAudioFrameworkAdapterListener();
        std::this_thread::sleep_for(std::chrono::milliseconds(TEST_DELAY_1000_MS));
        EXPECT_NE(nullptr, adapter.audioOutputPipeCallback_);
        EXPECT_NE(nullptr, adapter.audioRendererDataCallback_);

        adapter.UnregisterAudioFrameworkAdapterListener();
        std::this_thread::sleep_for(std::chrono::milliseconds(TEST_DELAY_1000_MS));
        EXPECT_EQ(nullptr, adapter.audioOutputPipeCallback_);
        EXPECT_EQ(nullptr, adapter.audioRendererDataCallback_);
    }
    DefaultParameterProvider::GetInstance().UpdateMuteControlEnable(originalParam);
    HILOGI("RegisterUnregisterAudioListenerWithStub001 end");
}

/**
 * @tc.number: UnregisterRendererDataTransferListenerBranches001
 * @tc.name: 数据静音监听注销的空置与占用分支
 * @tc.desc: 未注册时注销直接返回，已注册时打桩注销后回调对象置空
 */
HWTEST_F(SleAudioFrameworkAdapterTest, UnregisterRendererDataTransferListenerBranches001, TestSize.Level1)
{
    HILOGI("UnregisterRendererDataTransferListenerBranches001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.audioRendererDataCallback_ = nullptr;
    adapter.UnregisterRendererDataTransferListener();
    EXPECT_EQ(nullptr, adapter.audioRendererDataCallback_);

    {
        Stub stub;
        stub.set(ADDR(AudioStandard::AudioStreamClientManager, UnregisterRendererDataTransferCallback),
            StubUnregisterRendererDataTransferCallback);
        adapter.audioRendererDataCallback_ =
            std::make_shared<SleAudioFrameworkAdapter::SleAudioRendererDataTransferListener>();
        adapter.UnregisterRendererDataTransferListener();
        EXPECT_EQ(nullptr, adapter.audioRendererDataCallback_);
    }
    HILOGI("UnregisterRendererDataTransferListenerBranches001 end");
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS