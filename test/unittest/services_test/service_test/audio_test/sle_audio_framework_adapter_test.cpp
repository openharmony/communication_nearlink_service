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
constexpr size_t LIST_SIZE_TWO = 2;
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
    uint32_t streamUsage, AudioStandard::RendererState status, const std::string& bundleName,
    bool silentMode = false, bool dataMuted = false, bool volumeMuted = false)
{
    return RouteFlagInfo {
        .routeFlag = routeFlag,
        .streamId = streamId,
        .streamUsage = streamUsage,
        .status = status,
        .bundleName = bundleName,
        .silentMode = silentMode,
        .dataMuted = dataMuted,
        .volumeMuted = volumeMuted,
    };
}

AudioStandard::RendererStreamInfo CreateRendererStreamInfo(
    AudioStandard::RendererState state, AudioStandard::StreamUsage usage, uint32_t streamId,
    const std::string& bundleName, bool silentMode = false)
{
    return AudioStandard::RendererStreamInfo {
        .state_ = state,
        .usage_ = usage,
        .streamId_ = streamId,
        .bundleName_ = bundleName,
        .silentMode_ = silentMode,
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
 * @tc.number: UpdateRouteFlagList004
 * @tc.name:
 * @tc.desc: 测试静音记忆跨管道重建保留与清除，数据/音量两维度独立互不覆盖
 */
HWTEST_F(SleAudioFrameworkAdapterTest, UpdateRouteFlagList004, TestSize.Level1)
{
    HILOGI("UpdateRouteFlagList004 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::map<uint32_t, AudioStandard::RendererStreamInfo> rendererStreams;
    rendererStreams[DEFAULT_STREAM_ID] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID,
        "com.merge.test");
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);

    adapter.SetStreamMuted(DEFAULT_STREAM_ID, StreamMuteType::DATA, true);
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();
    EXPECT_EQ(list.size(), LIST_SIZE_ONE);
    EXPECT_TRUE(list[TEST_INDEX_0].dataMuted);
    EXPECT_FALSE(list[TEST_INDEX_0].volumeMuted);

    // 数据维度静音期间，音量维度恢复不得清除数据维度记忆（W2回归）
    adapter.SetStreamMuted(DEFAULT_STREAM_ID, StreamMuteType::VOLUME, false);
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    EXPECT_TRUE(list[TEST_INDEX_0].dataMuted);
    EXPECT_FALSE(list[TEST_INDEX_0].volumeMuted);

    adapter.SetStreamMuted(DEFAULT_STREAM_ID, StreamMuteType::VOLUME, true);
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    EXPECT_TRUE(list[TEST_INDEX_0].dataMuted);
    EXPECT_TRUE(list[TEST_INDEX_0].volumeMuted);

    adapter.SetStreamMuted(DEFAULT_STREAM_ID, StreamMuteType::DATA, false);
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    EXPECT_FALSE(list[TEST_INDEX_0].dataMuted);
    EXPECT_TRUE(list[TEST_INDEX_0].volumeMuted);
    HILOGI("UpdateRouteFlagList004 end");
}

/**
 * @tc.number: PipeCloseIncrementalRemove001
 * @tc.name:
 * @tc.desc: 测试按管道标识增量移除：关闭一条管道只删本管道条目，其他管道流与其静音记忆保留
 */
HWTEST_F(SleAudioFrameworkAdapterTest, PipeCloseIncrementalRemove001, TestSize.Level1)
{
    HILOGI("PipeCloseIncrementalRemove001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::map<uint32_t, AudioStandard::RendererStreamInfo> pipe1Streams;
    pipe1Streams[DEFAULT_STREAM_ID] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID, "com.pipe1");
    std::map<uint32_t, AudioStandard::RendererStreamInfo> pipe2Streams;
    pipe2Streams[DEFAULT_STREAM_ID + 1] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID + 1, "com.pipe2");
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, pipe1Streams);
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG + 1, pipe2Streams);
    adapter.SetStreamMuted(DEFAULT_STREAM_ID + 1, StreamMuteType::VOLUME, true);

    adapter.RemoveMemberRouteFlagList(DEFAULT_ROUTE_FLAG);
    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();
    EXPECT_EQ(list.size(), LIST_SIZE_ONE);
    EXPECT_EQ(list[TEST_INDEX_0].streamId, DEFAULT_STREAM_ID + 1);
    EXPECT_TRUE(list[TEST_INDEX_0].volumeMuted);
    HILOGI("PipeCloseIncrementalRemove001 end");
}

/**
 * @tc.number: RebuildKeepMuteMemory001
 * @tc.name:
 * @tc.desc: 测试重建前增量清理：仅清本次未出现的管道残留，留存管道条目连同静音记忆保留
 */
HWTEST_F(SleAudioFrameworkAdapterTest, RebuildKeepMuteMemory001, TestSize.Level1)
{
    HILOGI("RebuildKeepMuteMemory001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::map<uint32_t, AudioStandard::RendererStreamInfo> pipe1Streams;
    pipe1Streams[DEFAULT_STREAM_ID] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID, "com.pipe1");
    std::map<uint32_t, AudioStandard::RendererStreamInfo> pipe2Streams;
    pipe2Streams[DEFAULT_STREAM_ID + 1] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID + 1, "com.pipe2");
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, pipe1Streams);
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG + 1, pipe2Streams);
    adapter.SetStreamMuted(DEFAULT_STREAM_ID, StreamMuteType::VOLUME, true);

    // 本次两管道均在：全保留，静音记忆不随重建清理丢失
    std::set<uint32_t> allFlags = {DEFAULT_ROUTE_FLAG, DEFAULT_ROUTE_FLAG + 1};
    adapter.RemoveVanishedPipeMembers(allFlags);
    const std::vector<RouteFlagInfo>& listAll = adapter.GetRouteFlagList();
    EXPECT_EQ(listAll.size(), LIST_SIZE_TWO);
    EXPECT_TRUE(listAll[TEST_INDEX_0].volumeMuted);
    EXPECT_FALSE(listAll[TEST_INDEX_1].volumeMuted);

    // 本次仅pipe2在：pipe1条目清除，pipe2条目保留
    std::set<uint32_t> pipe2Only = {DEFAULT_ROUTE_FLAG + 1};
    adapter.RemoveVanishedPipeMembers(pipe2Only);
    const std::vector<RouteFlagInfo>& listRemain = adapter.GetRouteFlagList();
    EXPECT_EQ(listRemain.size(), LIST_SIZE_ONE);
    EXPECT_EQ(listRemain[TEST_INDEX_0].streamId, DEFAULT_STREAM_ID + 1);
    HILOGI("RebuildKeepMuteMemory001 end");
}

/**
 * @tc.number: JudgeMuteStreamNormalOther001
 * @tc.name:
 * @tc.desc: 测试B/C判定中普通RUNNING其他流仍拦截静音管控（防回归）
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeMuteStreamNormalOther001, TestSize.Level1)
{
    HILOGI("JudgeMuteStreamNormalOther001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID + 1,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app2"));

    RawAddress device = CreateTestDevice();
    adapter.JudgeDataMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO), nullptr);
    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO), nullptr);
    HILOGI("JudgeMuteStreamNormalOther001 end");
}

/**
 * @tc.number: JudgeMuteStreamMutedOther001
 * @tc.name:
 * @tc.desc: 测试B/C判定中静音维度其他流不再拦截静音管控
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeMuteStreamMutedOther001, TestSize.Level1)
{
    HILOGI("JudgeMuteStreamMutedOther001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "app1"));
    // 其他流处于静音维度（数据维/特殊流），RUNNING不再拦截本流的静音管控；
    // 测试桩下McpServerService经ProfileManager获取为空，管控发起的正向断言不可观测，此处验证判定跑通不崩溃
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID + 1,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app2", false, true));
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID + TWO,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app3", true));

    RawAddress device = CreateTestDevice();
    adapter.JudgeDataMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO), nullptr);
    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO), nullptr);
    HILOGI("JudgeMuteStreamMutedOther001 end");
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
 * @tc.number: JudgeVolumeMuteStream002
 * @tc.name:
 * @tc.desc: 测试特殊静音流（silentMode）豁免音量静音管控，不启动防抖定时器
 */
HWTEST_F(SleAudioFrameworkAdapterTest, JudgeVolumeMuteStream002, TestSize.Level1)
{
    HILOGI("JudgeVolumeMuteStream002 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();
    adapter.StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);

    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_STOPPED, "app1", true));

    RawAddress device = CreateTestDevice();
    adapter.JudgeVolumeMuteStreamByRendererState(device, DEFAULT_STREAM_ID, true);
    EXPECT_EQ(adapter.GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO), nullptr);
    HILOGI("JudgeVolumeMuteStream002 end");
}

/**
 * @tc.number: HandleVolumeMuteStateInner001
 * @tc.name:
 * @tc.desc: 测试OnMute上报维护普通静音流记忆（静音置位、恢复清除）
 */
HWTEST_F(SleAudioFrameworkAdapterTest, HandleVolumeMuteStateInner001, TestSize.Level1)
{
    HILOGI("HandleVolumeMuteStateInner001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app1"));
    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();

    adapter.HandleVolumeMuteStateInner(DEFAULT_STREAM_ID, true);
    EXPECT_TRUE(list[TEST_INDEX_0].volumeMuted);
    EXPECT_FALSE(list[TEST_INDEX_0].dataMuted);
    adapter.HandleVolumeMuteStateInner(DEFAULT_STREAM_ID, false);
    EXPECT_FALSE(list[TEST_INDEX_0].volumeMuted);
    HILOGI("HandleVolumeMuteStateInner001 end");
}

/**
 * @tc.number: HandleDataTransferStateInner001
 * @tc.name:
 * @tc.desc: 测试数据静音上报维护普通静音流记忆（STOP置位、RESUME清除）
 */
HWTEST_F(SleAudioFrameworkAdapterTest, HandleDataTransferStateInner001, TestSize.Level1)
{
    HILOGI("HandleDataTransferStateInner001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();
    adapter.AddMemberRouteFlagList(CreateRouteFlagInfo(DEFAULT_ROUTE_FLAG, DEFAULT_STREAM_ID,
        DEFAULT_STREAM_USAGE, AudioStandard::RendererState::RENDERER_RUNNING, "app1"));
    const std::vector<RouteFlagInfo>& list = adapter.GetRouteFlagList();

    AudioStandard::AudioRendererDataTransferStateChangeInfo info = {};
    info.sessionId = DEFAULT_STREAM_ID;
    info.stateChangeType = AudioStandard::DataTransferStateChangeType::DATA_TRANS_STOP;
    adapter.HandleDataTransferStateInner(info);
    EXPECT_TRUE(list[TEST_INDEX_0].dataMuted);
    EXPECT_FALSE(list[TEST_INDEX_0].volumeMuted);

    info.stateChangeType = AudioStandard::DataTransferStateChangeType::DATA_TRANS_RESUME;
    adapter.HandleDataTransferStateInner(info);
    EXPECT_FALSE(list[TEST_INDEX_0].dataMuted);
    HILOGI("HandleDataTransferStateInner001 end");
}

/**
 * @tc.number: NotifyMcpRendererStateChange001
 * @tc.name:
 * @tc.desc: 测试含特殊静音流/普通静音流的混合管道通知（静音维度流被过滤，不崩溃）
 */
HWTEST_F(SleAudioFrameworkAdapterTest, NotifyMcpRendererStateChange001, TestSize.Level1)
{
    HILOGI("NotifyMcpRendererStateChange001 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    std::map<uint32_t, AudioStandard::RendererStreamInfo> rendererStreams;
    rendererStreams[DEFAULT_STREAM_ID] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID,
        "com.notify.normal");
    rendererStreams[DEFAULT_STREAM_ID + 1] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID + 1,
        "com.notify.special", true);
    rendererStreams[DEFAULT_STREAM_ID + TWO] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID + TWO,
        "com.notify.muted");
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    adapter.SetStreamMuted(DEFAULT_STREAM_ID + TWO, StreamMuteType::VOLUME, true);

    adapter.NotifyMcpRendererStateChange();
    HILOGI("NotifyMcpRendererStateChange001 end");
}

/**
 * @tc.number: NotifyMcpRendererStateChange002
 * @tc.name:
 * @tc.desc: 测试全部流被过滤时跳过通知，不向MCP发送任何播放状态
 */
HWTEST_F(SleAudioFrameworkAdapterTest, NotifyMcpRendererStateChange002, TestSize.Level1)
{
    HILOGI("NotifyMcpRendererStateChange002 start");
    SleAudioFrameworkAdapter& adapter = SleAudioFrameworkAdapter::GetInstance();
    adapter.ClearRouteFlagList();

    // 一条特殊静音流 + 一条普通静音流，全部命中过滤
    std::map<uint32_t, AudioStandard::RendererStreamInfo> rendererStreams;
    rendererStreams[DEFAULT_STREAM_ID] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID,
        "com.allmuted.special", true);
    rendererStreams[DEFAULT_STREAM_ID + 1] = CreateRendererStreamInfo(
        AudioStandard::RendererState::RENDERER_RUNNING,
        OHOS::AudioStandard::STREAM_USAGE_UNKNOWN,
        DEFAULT_STREAM_ID + 1,
        "com.allmuted.normal");
    adapter.UpdateRouteFlagList(DEFAULT_ROUTE_FLAG, rendererStreams);
    adapter.SetStreamMuted(DEFAULT_STREAM_ID + 1, StreamMuteType::VOLUME, true);

    adapter.NotifyMcpRendererStateChange();
    HILOGI("NotifyMcpRendererStateChange002 end");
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
 * @tc.name: 音频监听注册与注销
 * @tc.desc: 注册创建回调对象并完成注销清理，回调对象随注销置空
 */
HWTEST_F(SleAudioFrameworkAdapterTest, RegisterUnregisterAudioListenerWithStub001, TestSize.Level1)
{
    HILOGI("RegisterUnregisterAudioListenerWithStub001 start");
    SleAudioFrameworkAdapter &adapter = SleAudioFrameworkAdapter::GetInstance();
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

std::shared_ptr<AudioStandard::AudioRendererChangeInfo> CreateRendererChangeInfo(int32_t uid,
    const std::string &macAddress, bool isSplitDevice,
    AudioStandard::RendererState state = AudioStandard::RendererState::RENDERER_RUNNING,
    AudioStandard::DeviceType deviceType = AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK,
    AudioStandard::StreamUsage streamUsage = AudioStandard::StreamUsage::STREAM_USAGE_MUSIC)
{
    auto info = std::make_shared<AudioStandard::AudioRendererChangeInfo>();
    info->clientUID = uid;
    info->outputDeviceInfo.deviceType_ = deviceType;
    info->outputDeviceInfo.macAddress_ = macAddress;
    info->outputDeviceInfo.isSplitDevice_ = isSplitDevice;
    info->rendererState = state;
    info->rendererInfo.streamUsage = streamUsage;
    return info;
}

/**
 * @tc.number: CollectDevicePlaybackInfo001
 * @tc.name:
 * @tc.desc: 仅收集输出到目标星闪设备的分流流，uid去重，非分流/不匹配流不计入
 */
HWTEST_F(SleAudioFrameworkAdapterTest, CollectDevicePlaybackInfo001, TestSize.Level1)
{
    HILOGI("CollectDevicePlaybackInfo001 start");
    const std::string targetDevAddr = "AA:BB:CC:DD:EE:FF";
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> rendererInfos = {
        CreateRendererChangeInfo(1001, "AA:BB:CC:DD:EE:FF", true),
        CreateRendererChangeInfo(1001, "AA:BB:CC:DD:EE:FF", true),
        CreateRendererChangeInfo(1005, "aa-bb-cc-dd-ee-ff", true),
        CreateRendererChangeInfo(1002, "AA:BB:CC:DD:EE:FF", false,
            AudioStandard::RendererState::RENDERER_PAUSED),
        CreateRendererChangeInfo(1003, "11:22:33:44:55:66", true),
        CreateRendererChangeInfo(1004, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_RUNNING,
            AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_A2DP),
        CreateRendererChangeInfo(-1, "AA:BB:CC:DD:EE:FF", true),
        nullptr,
    };
    SleDevicePlaybackInfo info;
    bool hasSplitStream = CollectDevicePlaybackInfo(rendererInfos, targetDevAddr, info);
    EXPECT_TRUE(hasSplitStream);
    ASSERT_EQ(info.splitUids.size(), 1u);
    EXPECT_EQ(info.splitUids[0], 1001);
    EXPECT_TRUE(info.hasPlayingSplitStream);
    EXPECT_FALSE(info.hasPausedMediaSplitStream);
    HILOGI("CollectDevicePlaybackInfo001 end");
}

/**
 * @tc.number: CollectDevicePlaybackInfo002
 * @tc.name:
 * @tc.desc: STOPPED/RELEASED/PREPARED流不纳入统计，空快照返回空集合
 */
HWTEST_F(SleAudioFrameworkAdapterTest, CollectDevicePlaybackInfo002, TestSize.Level1)
{
    HILOGI("CollectDevicePlaybackInfo002 start");
    const std::string targetDevAddr = "AA:BB:CC:DD:EE:FF";
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> rendererInfos = {
        CreateRendererChangeInfo(2001, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_STOPPED),
        CreateRendererChangeInfo(2002, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_RELEASED),
        CreateRendererChangeInfo(2003, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_PREPARED),
    };
    SleDevicePlaybackInfo info;
    bool hasSplitStream = CollectDevicePlaybackInfo(rendererInfos, targetDevAddr, info);
    EXPECT_FALSE(hasSplitStream);
    EXPECT_TRUE(info.splitUids.empty());
    EXPECT_FALSE(info.hasPlayingSplitStream);
    EXPECT_FALSE(info.hasPausedMediaSplitStream);

    rendererInfos.clear();
    hasSplitStream = CollectDevicePlaybackInfo(rendererInfos, targetDevAddr, info);
    EXPECT_FALSE(hasSplitStream);
    EXPECT_TRUE(info.splitUids.empty());
    HILOGI("CollectDevicePlaybackInfo002 end");
}

/**
 * @tc.number: CollectDevicePlaybackInfo003
 * @tc.name:
 * @tc.desc: 仅带isSplitDevice_标记的流被收集，暂停流区分媒体类与非媒体类
 */
HWTEST_F(SleAudioFrameworkAdapterTest, CollectDevicePlaybackInfo003, TestSize.Level1)
{
    HILOGI("CollectDevicePlaybackInfo003 start");
    const std::string targetDevAddr = "AA:BB:CC:DD:EE:FF";
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> rendererInfos = {
        CreateRendererChangeInfo(3001, "AA:BB:CC:DD:EE:FF", false),
        CreateRendererChangeInfo(3002, "AA:BB:CC:DD:EE:FF", false,
            AudioStandard::RendererState::RENDERER_PAUSED),
    };
    SleDevicePlaybackInfo info;
    bool hasSplitStream = CollectDevicePlaybackInfo(rendererInfos, targetDevAddr, info);
    EXPECT_FALSE(hasSplitStream);
    EXPECT_TRUE(info.splitUids.empty());

    // 其它设备、其它设备类型的流即使带标记也不计入
    rendererInfos.push_back(CreateRendererChangeInfo(3003, "11:22:33:44:55:66", true));
    rendererInfos.push_back(CreateRendererChangeInfo(3004, "AA:BB:CC:DD:EE:FF", true,
        AudioStandard::RendererState::RENDERER_RUNNING, AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER));
    hasSplitStream = CollectDevicePlaybackInfo(rendererInfos, targetDevAddr, info);
    EXPECT_FALSE(hasSplitStream);
    EXPECT_TRUE(info.splitUids.empty());

    // 本设备暂停的分流媒体流计入
    rendererInfos.push_back(CreateRendererChangeInfo(3005, "AA:BB:CC:DD:EE:FF", true,
        AudioStandard::RendererState::RENDERER_PAUSED));
    hasSplitStream = CollectDevicePlaybackInfo(rendererInfos, targetDevAddr, info);
    EXPECT_TRUE(hasSplitStream);
    ASSERT_EQ(info.splitUids.size(), 1u);
    EXPECT_EQ(info.splitUids[0], 3005);
    EXPECT_FALSE(info.hasPlayingSplitStream);
    EXPECT_TRUE(info.hasPausedMediaSplitStream);

    // 暂停的非媒体分流流不置位 hasPausedMediaSplitStream
    rendererInfos.clear();
    rendererInfos.push_back(CreateRendererChangeInfo(3006, "AA:BB:CC:DD:EE:FF", true,
        AudioStandard::RendererState::RENDERER_PAUSED, AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK,
        AudioStandard::StreamUsage::STREAM_USAGE_VOICE_COMMUNICATION));
    hasSplitStream = CollectDevicePlaybackInfo(rendererInfos, targetDevAddr, info);
    EXPECT_TRUE(hasSplitStream);
    ASSERT_EQ(info.splitUids.size(), 1u);
    EXPECT_EQ(info.splitUids[0], 3006);
    EXPECT_FALSE(info.hasPlayingSplitStream);
    EXPECT_FALSE(info.hasPausedMediaSplitStream);
    HILOGI("CollectDevicePlaybackInfo003 end");
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS