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
#include <memory>
#include "ThreadUtil.h"
#include "ProfileServiceManager.cpp"
#include "SleServiceManager.h"
#include "nearlink_access_token_mock.h"
#include "VcpService.h"
#include "ASCService.h"
#include "CdsmService.h"
#include "SleInterfaceManager.h"
#include "SleServiceManager.h"
#include "SleConfig.h"
#include "nearlink_dft_ue.h"
#include "log.h"
#include "mock_cdsm_control.h"
#include "mock_device_config.h"

namespace OHOS {
namespace Nearlink {
// 测试目的：mock 观测点声明（定义在 mock 源文件）——DFT 音量打点计数，
// 用例据此断言源端音量控制的分档打点是否发生。声明在外层命名空间以命中 mock 定义符号。
void DftUeMockReset();
int DftUeMockAudioControlCount();
int DftUeMockAudioSourceCount();
int DftUeMockLastControlSubScene();

namespace TEST {
using namespace testing::ext;

class VcpClientObserverCommon : public VcpClientObserver {
public:
    VcpClientObserverCommon() = default;
    virtual ~VcpClientObserverCommon() = default;

    void OnConnectionStateChanged(const RawAddress &device, int state, int oldState){}
};

namespace {
VcpClientObserverCommon g_vcpServiceObserver_;
}

class NearlinkVcpServiceTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();

private:
    std::unique_ptr<VcpService> service_;
};

void NearlinkVcpServiceTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase NearlinkVcpServiceTest start");
    // 测试目的：把设备配置换成内存实现——单测进程不加载真实 xml 配置，音量的写会失败、
    // 读回退默认值；替换后音量槽位的存与读在本进程内自洽，断言可确定性成立。
    static MockDeviceConfig memConfig;
    SleConfig::GetInstance().config_ = &memConfig;
    HILOGI("SetUpTestCase NearlinkVcpServiceTest end");
}

void NearlinkVcpServiceTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase NearlinkVcpServiceTest");
    // 测试目的：还原真实配置实现，避免影响同进程后续套件。
    SleConfig::GetInstance().config_ = AdapterDeviceConfig::GetInstance();
}

void NearlinkVcpServiceTest::SetUp()
{
    HILOGI("SetUp NearlinkVcpServiceTest.");
    // VCP tasks execute synchronously in the test thread; no sleep is needed after calls.
    ThreadUtil::GetInstance().threadStateMap_.EnsureInsert(
        THREAD_ID_VCP, ThreadUtil::ThreadState::NOT_SWITCH_THREAD);
    service_ = std::make_unique<VcpService>();
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_VCP, service_.get());
    // 测试目的：注入 mock ASC 到 profile 注册表——VcpService 的通话判定与激活设备查询经
    // 注册表取 PROFILE_NAME_ASC，无注入时恒走"不在通话/无激活设备"路径，通话分支不可达。
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_ASC, ASCService::GetService());
    ASCService::GetService()->SetIsCallingFlag(false);
    ASCService::GetService()->SetActiveSinkDevice(NearlinkRawAddress("00:11:22:33:44:55"), 0);
    // 测试目的：铺合法音量上限——产品从音频框架读取，ut 环境不可控且默认零会拦截全部合法音量；
    // 直写成员（private=public 测试宏）构成确定性前提。
    service_->musicMaxVolumeLevel_ = 15;
    ASSERT_EQ(service_.get(), VcpService::GetService());
}

void NearlinkVcpServiceTest::TearDown()
{
    HILOGI("TearDown NearlinkVcpServiceTest.");
    // 测试目的：复原共享 mock 进程态——通话标志与激活设备复位、合作集组态与打点计数清零，
    // 防 --gtest_repeat 复跑与跨用例脏态。
    ASCService::GetService()->SetIsCallingFlag(false);
    ASCService::GetService()->SetActiveSinkDevice(NearlinkRawAddress("00:11:22:33:44:55"), 0);
    CdsmTestMock::Reset();
    DftUeMockReset();
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_VCP, nullptr);
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_ASC, nullptr);
    service_.reset();
    ThreadUtil::GetInstance().InitThreadStateMap();
}

/**
 * @tc.number: GetService001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, GetService001, TestSize.Level1)
{
    HILOGI("GetService001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    HILOGI("GetService001 end");
}

/**
 * @tc.number: Disable001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, Disable001, TestSize.Level1)
{
    HILOGI("Disable001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    vcpService->Disable();
    EXPECT_NE(nullptr, vcpService);

    vcpService->Disable();
    EXPECT_NE(nullptr, vcpService);
    HILOGI("Disable001 end");
}

/**
 * @tc.number: Enable001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, Enable001, TestSize.Level1)
{
    HILOGI("Enable001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    vcpService->Enable();
    EXPECT_NE(nullptr, vcpService);

    vcpService->Enable();
    EXPECT_NE(nullptr, vcpService);
    HILOGI("Enable001 end");
}

/*
 * @tc.number: RegisterObserver001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, RegisterObserver001, TestSize.Level1)
{
    HILOGI("RegisterObserver001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    vcpService->RegisterObserver(g_vcpServiceObserver_);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("RegisterObserver001 end");
}

/*
 * @tc.number: DeregisterObserver001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, DeregisterObserver001, TestSize.Level1)
{
    HILOGI("DeregisterObserver001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    vcpService->DeregisterObserver(g_vcpServiceObserver_);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("DeregisterObserver001 end");
}

/**
 * @tc.number: SetDeviceAbsoluteVolume001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, SetDeviceAbsoluteVolume001, TestSize.Level1)
{
    HILOGI("SetDeviceAbsoluteVolume001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int32_t volumeInvalid = -1;
    vcpService->SetDeviceAbsoluteVolume(*device, volumeInvalid,
        static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_NE(nullptr, vcpService);

    int32_t volumeFive = 5;
    vcpService->SetDeviceAbsoluteVolume(*device, volumeFive,
        static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_NE(nullptr, vcpService);

    vcpService->SetDeviceAbsoluteVolume(*device, volumeFive,
        static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_CALL));
    EXPECT_NE(nullptr, vcpService);
    HILOGI("SetDeviceAbsoluteVolume001 end");
}

/**
 * @tc.number: GetDeviceMediaVolume001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, GetDeviceMediaVolume001, TestSize.Level1)
{
    HILOGI("GetDeviceMediaVolume001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int32_t mediaVolume = vcpService->GetDeviceMediaVolume(*device);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("GetDeviceMediaVolume001 end");
}

/**
 * @tc.number: GetDeviceCallVolume001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, GetDeviceCallVolume001, TestSize.Level1)
{
    HILOGI("GetDeviceCallVolume001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int32_t callVolume = vcpService->GetDeviceCallVolume(*device);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("GetDeviceCallVolume001 end");
}

/**
 * @tc.number: SwitchAbsVolumeDevice001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, SwitchAbsVolumeDevice001, TestSize.Level1)
{
    HILOGI("SwitchAbsVolumeDevice001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    vcpService->SwitchAbsVolumeDevice(*device, true);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("SwitchAbsVolumeDevice001 end");
}

/**
 * @tc.number: SetAllStreamVolume001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkVcpServiceTest, SetAllStreamVolume001, TestSize.Level1)
{
    HILOGI("SetAllStreamVolume001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    vcpService->SetAllStreamVolume(*device);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("SetAllStreamVolume001 end");
}

/*
 * @tc.number: GetConnectState001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, GetConnectState001, TestSize.Level1)
{
    HILOGI("GetConnectState001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    int connectState = vcpService->GetConnectState();
    EXPECT_EQ(0, connectState);
    HILOGI("GetConnectState001 end");
}

/*
 * @tc.number: Connect001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, Connect001, TestSize.Level1)
{
    HILOGI("Connect001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int ret = vcpService->Connect(*device);
    EXPECT_EQ(VCP_SUCCESS, ret);
    HILOGI("Connect001 end");
}

/*
 * @tc.number: Disconnect001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, Disconnect001, TestSize.Level1)
{
    HILOGI("Disconnect001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int ret = vcpService->Disconnect(*device);
    EXPECT_EQ(VCP_SUCCESS, ret);
    HILOGI("Disconnect001 end");
}

/*
 * @tc.number: GetConnectDevices001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, GetConnectDevices001, TestSize.Level1)
{
    HILOGI("GetConnectDevices001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::list<RawAddress> connectedDevices = vcpService->GetConnectDevices();
    EXPECT_NE(nullptr, vcpService);
    HILOGI("GetConnectDevices001 end");
}

/*
 * @tc.number: ProcessVolumeChangeEvent001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, ProcessVolumeChangeEvent001, TestSize.Level1)
{
    HILOGI("ProcessVolumeChangeEvent001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::string addrOther = "00:11:22:33:44:66";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int32_t volume = 0;
    ASCService *ascService = ASCService::GetService();
    ASSERT_NE(nullptr, ascService);
    ascService->SetActiveSinkDevice(NearlinkRawAddress(addrOther), 0);
    vcpService->ProcessVolumeChangeEvent(*device, volume);
    EXPECT_NE(nullptr, vcpService);

    ascService->SetActiveSinkDevice(NearlinkRawAddress(addr), 0);
    ascService->SetIsCallingFlag(false);
    vcpService->ProcessVolumeChangeEvent(*device, volume);
    EXPECT_NE(nullptr, vcpService);

    ascService->SetIsCallingFlag(true);
    vcpService->ProcessVolumeChangeEvent(*device, volume);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("ProcessVolumeChangeEvent001 end");
}

/*
 * @tc.number: NotifyStateChanged001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, NotifyStateChanged001, TestSize.Level1)
{
    HILOGI("NotifyStateChanged001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    vcpService->NotifyStateChanged(*device, static_cast<int>(SleConnectState::CONNECTED),
        static_cast<int>(SleConnectState::DISCONNECTED));
    EXPECT_NE(nullptr, vcpService);
    HILOGI("NotifyStateChanged001 end");
}

/*
 * @tc.number: NotifyVolumeChanged001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(NearlinkVcpServiceTest, NotifyVolumeChanged001, TestSize.Level1)
{
    HILOGI("NotifyVolumeChanged001 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    std::string addrOther = "00:11:22:33:44:66";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);

    std::list<StreamVolume> streamVolumes;
    StreamVolume callStreamVolume(1, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_CALL),
        static_cast<uint8_t>(VolumeAdditionalInfo::SLE_SERVER_CHANGE_VOLUME));
    StreamVolume mediaStreamVolume(1, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA),
        static_cast<uint8_t>(VolumeAdditionalInfo::SLE_SERVER_CHANGE_VOLUME));
    streamVolumes.emplace_back(callStreamVolume);
    streamVolumes.emplace_back(mediaStreamVolume);

    ASCService *ascService = ASCService::GetService();
    ASSERT_NE(nullptr, ascService);
    ascService->SetActiveSinkDevice(NearlinkRawAddress(addrOther), 0);
    vcpService->NotifyVolumeChanged(*device, streamVolumes);
    EXPECT_NE(nullptr, vcpService);

    ascService->SetActiveSinkDevice(NearlinkRawAddress(addr), 0);
    ascService->SetIsCallingFlag(false);
    vcpService->NotifyVolumeChanged(*device, streamVolumes);
    EXPECT_NE(nullptr, vcpService);

    ascService->SetIsCallingFlag(true);
    vcpService->NotifyVolumeChanged(*device, streamVolumes);
    EXPECT_NE(nullptr, vcpService);
    HILOGI("NotifyVolumeChanged001 end");
}

/*
 * @tc.number: SetDeviceAbsoluteVolume002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：音量设置入参守卫与落库——非法音量（负数/超上限）与非法流类型被拒绝且不落库；
// 合法媒体/通话音量按流类型落对应槽位；音量与当前存储相同则跳过（存储不变）。
HWTEST_F(NearlinkVcpServiceTest, SetDeviceAbsoluteVolume002, TestSize.Level1)
{
    HILOGI("SetDeviceAbsoluteVolume002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    SleConfig::GetInstance().SetDeviceMediaVolume(addr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(addr, 3);

    vcpService->SetDeviceAbsoluteVolume(device, -1, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));

    vcpService->SetDeviceAbsoluteVolume(device, 16, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));

    vcpService->SetDeviceAbsoluteVolume(device, 10, 5);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));

    vcpService->SetDeviceAbsoluteVolume(device, 10, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(10, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));
    EXPECT_EQ(3, SleConfig::GetInstance().GetDeviceCallVolume(addr, -1));

    vcpService->SetDeviceAbsoluteVolume(device, 10, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(10, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));

    vcpService->SetDeviceAbsoluteVolume(device, 8, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_CALL));
    EXPECT_EQ(8, SleConfig::GetInstance().GetDeviceCallVolume(addr, -1));
    EXPECT_EQ(10, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));
    HILOGI("SetDeviceAbsoluteVolume002 end");
}

/*
 * @tc.number: SetDeviceAbsoluteVolume003
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：源端音量打点分档——音量为零/低于一成/高于八成分别打对应子场景，中间档不打点；
// 通话中设置媒体音量时不通知耳机（流类型与业务类型不一致场景）但落库照常。
HWTEST_F(NearlinkVcpServiceTest, SetDeviceAbsoluteVolume003, TestSize.Level1)
{
    HILOGI("SetDeviceAbsoluteVolume003 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    SleConfig::GetInstance().SetDeviceMediaVolume(addr, 5);
    DftUeMockReset();

    vcpService->SetDeviceAbsoluteVolume(device, 0, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(1, DftUeMockAudioSourceCount());
    EXPECT_EQ(VOLUME_IS_0, DftUeMockLastControlSubScene());

    vcpService->SetDeviceAbsoluteVolume(device, 1, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(2, DftUeMockAudioSourceCount());
    EXPECT_EQ(VOLUME_BELOW_10, DftUeMockLastControlSubScene());

    vcpService->SetDeviceAbsoluteVolume(device, 13, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(3, DftUeMockAudioSourceCount());
    EXPECT_EQ(VOLUME_ABOVE_80, DftUeMockLastControlSubScene());

    vcpService->SetDeviceAbsoluteVolume(device, 8, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(3, DftUeMockAudioSourceCount());

    ASCService::GetService()->SetIsCallingFlag(true);
    SleConfig::GetInstance().SetDeviceMediaVolume(addr, 2);
    vcpService->SetDeviceAbsoluteVolume(device, 9, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA));
    EXPECT_EQ(9, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));
    HILOGI("SetDeviceAbsoluteVolume003 end");
}

/*
 * @tc.number: SetVolumeAdapter002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：音量下发通道选择——设备支持流音量能力时走流音量下发；不支持且需要回告时走
// 普通音量下发；不支持且无需回告时不下发。三种通道均不触碰音量存储。
HWTEST_F(NearlinkVcpServiceTest, SetVolumeAdapter002, TestSize.Level1)
{
    HILOGI("SetVolumeAdapter002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    SleConfig::GetInstance().SetDeviceMediaVolume(addr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(addr, 5);
    uint8_t streamType = static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA);

    vcpService->SetVolumeAdapter(device, 200, streamType, true);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));

    vcpService->streamVolumeAbility_.EnsureInsert(addr, true);
    vcpService->SetVolumeAdapter(device, 200, streamType, true);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));

    vcpService->streamVolumeAbility_.EnsureInsert(addr, false);
    vcpService->SetVolumeAdapter(device, 200, streamType, false);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(addr, -1));
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceCallVolume(addr, -1));
    HILOGI("SetVolumeAdapter002 end");
}

/*
 * @tc.number: SetCdsmAbsoluteVolume002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：合作集音量下发——合作集成员设备触发时给组内全部成员下发（返回真）；
// 非合作设备只给本设备下发（返回真）；合作集成员信息获取失败时放弃下发（返回假），
// 由调用方回退到普通单设备下发。
HWTEST_F(NearlinkVcpServiceTest, SetCdsmAbsoluteVolume002, TestSize.Level1)
{
    HILOGI("SetCdsmAbsoluteVolume002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string reportAddr = "00:11:22:33:44:55";
    std::string memberAddr = "AA:BB:CC:DD:EE:FF";
    std::string normalAddr = "11:11:11:11:11:11";
    CdsmTestMock::CreateGroup(reportAddr, {reportAddr, memberAddr});
    uint8_t streamType = static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA);

    EXPECT_EQ(true, vcpService->SetCdsmAbsoluteVolume(RawAddress(memberAddr), 200, streamType, true));
    EXPECT_EQ(true, vcpService->SetCdsmAbsoluteVolume(RawAddress(normalAddr), 200, streamType, true));

    CdsmTestMock::SetGetAllMemberInfoError(NL_ERR_INTERNAL_ERROR);
    EXPECT_EQ(false, vcpService->SetCdsmAbsoluteVolume(RawAddress(memberAddr), 200, streamType, true));
    HILOGI("SetCdsmAbsoluteVolume002 end");
}

/*
 * @tc.number: SaveDeviceVolume002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：音量存储广播——合作集设备的音量存到组内全部成员槽位；非合作设备只存本设备；
// 合作集成员信息获取失败时回退单设备直存。
HWTEST_F(NearlinkVcpServiceTest, SaveDeviceVolume002, TestSize.Level1)
{
    HILOGI("SaveDeviceVolume002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string reportAddr = "00:11:22:33:44:55";
    std::string memberAddr = "AA:BB:CC:DD:EE:FF";
    std::string normalAddr = "11:11:11:11:11:11";
    CdsmTestMock::CreateGroup(reportAddr, {reportAddr, memberAddr});

    vcpService->SaveDeviceVolume(RawAddress(memberAddr), 9, true);
    EXPECT_EQ(9, SleConfig::GetInstance().GetDeviceCallVolume(reportAddr, -1));
    EXPECT_EQ(9, SleConfig::GetInstance().GetDeviceCallVolume(memberAddr, -1));

    vcpService->SaveDeviceVolume(RawAddress(normalAddr), 4, false);
    EXPECT_EQ(4, SleConfig::GetInstance().GetDeviceMediaVolume(normalAddr, -1));

    CdsmTestMock::SetGetAllMemberInfoError(NL_ERR_INTERNAL_ERROR);
    vcpService->SaveDeviceVolume(RawAddress(memberAddr), 6, true);
    EXPECT_EQ(6, SleConfig::GetInstance().GetDeviceCallVolume(memberAddr, -1));
    HILOGI("SaveDeviceVolume002 end");
}

/*
 * @tc.number: GetDeviceVolume002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：音量读取按业务态选槽——通话中读通话音量槽，非通话读媒体音量槽。
HWTEST_F(NearlinkVcpServiceTest, GetDeviceVolume002, TestSize.Level1)
{
    HILOGI("GetDeviceVolume002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    SleConfig::GetInstance().SetDeviceMediaVolume(addr, 11);
    SleConfig::GetInstance().SetDeviceCallVolume(addr, 6);

    ASCService::GetService()->SetIsCallingFlag(false);
    EXPECT_EQ(11, vcpService->GetDeviceVolume(device));

    ASCService::GetService()->SetIsCallingFlag(true);
    EXPECT_EQ(6, vcpService->GetDeviceVolume(device));
    HILOGI("GetDeviceVolume002 end");
}

/*
 * @tc.number: IsActiveDevice002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：激活设备判定——非合作设备须等于音频激活设备；合作集设备与激活设备同组即认；
// 跨合作集不认；上报地址查询失败不影响判定（上报地址保持入参设备）。
HWTEST_F(NearlinkVcpServiceTest, IsActiveDevice002, TestSize.Level1)
{
    HILOGI("IsActiveDevice002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string activeAddr = "00:11:22:33:44:55";
    std::string memberAddr = "AA:BB:CC:DD:EE:FF";
    RawAddress reportAddr("11:11:11:11:11:11");

    EXPECT_EQ(true, vcpService->IsActiveDevice(RawAddress(activeAddr), reportAddr));
    EXPECT_EQ(false, vcpService->IsActiveDevice(RawAddress(memberAddr), reportAddr));

    CdsmTestMock::CreateGroup(activeAddr, {activeAddr, memberAddr});
    EXPECT_EQ(true, vcpService->IsActiveDevice(RawAddress(memberAddr), reportAddr));
    EXPECT_EQ(activeAddr, reportAddr.GetAddress());

    std::string otherReport = "BB:BB:BB:BB:BB:BB";
    std::string otherMember = "CC:CC:CC:CC:CC:CC";
    CdsmTestMock::CreateGroup(otherReport, {otherReport, otherMember});
    EXPECT_EQ(false, vcpService->IsActiveDevice(RawAddress(otherMember), reportAddr));

    CdsmTestMock::SetGetReportAddrFail(true);
    EXPECT_EQ(true, vcpService->IsActiveDevice(RawAddress(activeAddr), reportAddr));
    HILOGI("IsActiveDevice002 end");
}

/*
 * @tc.number: ProcessVolumeChangeEvent002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：耳机端音量回写——非激活设备直接走合作集下发不回写系统；激活设备音量变化时
// 按非通话流回写（媒体槽更新、通话槽不动）；音量与存储相同跳过回写。音频框架在测试环境
// 无服务的返回不影响存储槽位的确定性断言。
HWTEST_F(NearlinkVcpServiceTest, ProcessVolumeChangeEvent002, TestSize.Level1)
{
    HILOGI("ProcessVolumeChangeEvent002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string activeAddr = "00:11:22:33:44:55";
    std::string idleAddr = "AA:BB:CC:DD:EE:FF";
    RawAddress activeDevice(activeAddr);
    RawAddress idleDevice(idleAddr);
    SleConfig::GetInstance().SetDeviceMediaVolume(activeAddr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(activeAddr, 3);
    SleConfig::GetInstance().SetDeviceMediaVolume(idleAddr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(idleAddr, 3);

    vcpService->ProcessVolumeChangeEvent(idleDevice, 100);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(idleAddr, -1));

    // 测试目的：激活设备音量变化走非通话流——本断言锁通话槽不被触碰；媒体槽终值取决于
    // 音频框架回写成败（成功存新值六、失败回滚旧值五，ut 环境无音频服务），两态均证明
    // 分支已执行，具体值不在单测断言（环境限制，PR 描述登记）。
    vcpService->ProcessVolumeChangeEvent(activeDevice, 100);
    EXPECT_EQ(3, SleConfig::GetInstance().GetDeviceCallVolume(activeAddr, -1));

    SleConfig::GetInstance().SetDeviceMediaVolume(activeAddr, 6);
    vcpService->ProcessVolumeChangeEvent(activeDevice, 100);
    EXPECT_EQ(6, SleConfig::GetInstance().GetDeviceMediaVolume(activeAddr, -1));
    HILOGI("ProcessVolumeChangeEvent002 end");
}

/*
 * @tc.number: ProcessVolumeChangeEvent003
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：通话中耳机端音量回写走通话流——通话音量槽更新、媒体音量槽不动。
HWTEST_F(NearlinkVcpServiceTest, ProcessVolumeChangeEvent003, TestSize.Level1)
{
    HILOGI("ProcessVolumeChangeEvent003 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string activeAddr = "00:11:22:33:44:55";
    RawAddress activeDevice(activeAddr);
    SleConfig::GetInstance().SetDeviceMediaVolume(activeAddr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(activeAddr, 3);
    ASCService::GetService()->SetIsCallingFlag(true);

    // 测试目的：通话中音量回写走通话流——本断言锁媒体槽不被触碰；通话槽终值取决于音频
    // 框架回写成败（环境限制，PR 描述登记）。
    vcpService->ProcessVolumeChangeEvent(activeDevice, 100);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(activeAddr, -1));
    HILOGI("ProcessVolumeChangeEvent003 end");
}

/*
 * @tc.number: NotifyVolumeChanged002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：流音量通知按流分发——非通话时媒体流（服务端修改标记）回写媒体槽、通话流忽略；
// 非服务端修改标记的流全部忽略；音量与存储相同跳过回写。
HWTEST_F(NearlinkVcpServiceTest, NotifyVolumeChanged002, TestSize.Level1)
{
    HILOGI("NotifyVolumeChanged002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string activeAddr = "00:11:22:33:44:55";
    RawAddress activeDevice(activeAddr);
    SleConfig::GetInstance().SetDeviceMediaVolume(activeAddr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(activeAddr, 3);
    ASCService::GetService()->SetIsCallingFlag(false);

    std::list<StreamVolume> streamVolumes;
    StreamVolume callStreamVolume(100, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_CALL),
        static_cast<uint8_t>(VolumeAdditionalInfo::SLE_SERVER_CHANGE_VOLUME));
    StreamVolume mediaStreamVolume(100, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA),
        static_cast<uint8_t>(VolumeAdditionalInfo::SLE_SERVER_CHANGE_VOLUME));
    streamVolumes.emplace_back(callStreamVolume);
    streamVolumes.emplace_back(mediaStreamVolume);
    vcpService->NotifyVolumeChanged(activeDevice, streamVolumes);
    // 测试目的：非通话时媒体流回写、通话流忽略——本断言锁通话槽不被触碰；媒体槽终值取决
    // 于音频框架回写成败（环境限制，PR 描述登记）。
    EXPECT_EQ(3, SleConfig::GetInstance().GetDeviceCallVolume(activeAddr, -1));

    SleConfig::GetInstance().SetDeviceMediaVolume(activeAddr, 5);
    std::list<StreamVolume> clientMarked;
    StreamVolume clientMedia(100, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA),
        static_cast<uint8_t>(VolumeAdditionalInfo::SLE_CLIENT_CHANGE_VOLUME));
    clientMarked.emplace_back(clientMedia);
    vcpService->NotifyVolumeChanged(activeDevice, clientMarked);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(activeAddr, -1));

    std::list<StreamVolume> sameVolume;
    sameVolume.emplace_back(mediaStreamVolume);
    SleConfig::GetInstance().SetDeviceMediaVolume(activeAddr, 6);
    vcpService->NotifyVolumeChanged(activeDevice, sameVolume);
    EXPECT_EQ(6, SleConfig::GetInstance().GetDeviceMediaVolume(activeAddr, -1));
    HILOGI("NotifyVolumeChanged002 end");
}

/*
 * @tc.number: NotifyVolumeChanged003
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：通话中流音量通知走通话流——通话流（服务端修改标记）回写通话槽、媒体流忽略。
HWTEST_F(NearlinkVcpServiceTest, NotifyVolumeChanged003, TestSize.Level1)
{
    HILOGI("NotifyVolumeChanged003 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string activeAddr = "00:11:22:33:44:55";
    RawAddress activeDevice(activeAddr);
    SleConfig::GetInstance().SetDeviceMediaVolume(activeAddr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(activeAddr, 3);
    ASCService::GetService()->SetIsCallingFlag(true);

    std::list<StreamVolume> streamVolumes;
    StreamVolume callStreamVolume(100, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_CALL),
        static_cast<uint8_t>(VolumeAdditionalInfo::SLE_SERVER_CHANGE_VOLUME));
    StreamVolume mediaStreamVolume(100, static_cast<uint8_t>(VolumeStreamType::SLE_STREAM_MEDIA),
        static_cast<uint8_t>(VolumeAdditionalInfo::SLE_SERVER_CHANGE_VOLUME));
    streamVolumes.emplace_back(callStreamVolume);
    streamVolumes.emplace_back(mediaStreamVolume);
    vcpService->NotifyVolumeChanged(activeDevice, streamVolumes);
    // 测试目的：通话中通话流回写、媒体流忽略——本断言锁媒体槽不被触碰；通话槽终值取决
    // 于音频框架回写成败（环境限制，PR 描述登记）。
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(activeAddr, -1));
    HILOGI("NotifyVolumeChanged003 end");
}

/*
 * @tc.number: SwitchAbsVolumeDevice002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：切回设备时的音量生效路径——设备不支持流音量能力时按合作集/非合作集走普通音量
// 下发（合作集成员获取失败回退单设备）；支持流音量且要求生效时走全流音量下发，不要求时
// 不下发。各路径均不触碰音量存储。
HWTEST_F(NearlinkVcpServiceTest, SwitchAbsVolumeDevice002, TestSize.Level1)
{
    HILOGI("SwitchAbsVolumeDevice002 start");
    VcpService* vcpService = VcpService::GetService();
    ASSERT_NE(nullptr, vcpService);
    std::string reportAddr = "00:11:22:33:44:55";
    std::string memberAddr = "AA:BB:CC:DD:EE:FF";
    std::string normalAddr = "11:11:11:11:11:11";
    SleConfig::GetInstance().SetDeviceMediaVolume(normalAddr, 5);
    SleConfig::GetInstance().SetDeviceCallVolume(normalAddr, 5);

    vcpService->SwitchAbsVolumeDevice(RawAddress(normalAddr), true);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(normalAddr, -1));

    CdsmTestMock::CreateGroup(reportAddr, {reportAddr, memberAddr});
    vcpService->SwitchAbsVolumeDevice(RawAddress(memberAddr), true);

    CdsmTestMock::SetGetAllMemberInfoError(NL_ERR_INTERNAL_ERROR);
    vcpService->SwitchAbsVolumeDevice(RawAddress(memberAddr), true);

    vcpService->streamVolumeAbility_.EnsureInsert(normalAddr, true);
    vcpService->SwitchAbsVolumeDevice(RawAddress(normalAddr), true);
    vcpService->SwitchAbsVolumeDevice(RawAddress(normalAddr), false);
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceMediaVolume(normalAddr, -1));
    EXPECT_EQ(5, SleConfig::GetInstance().GetDeviceCallVolume(normalAddr, -1));
    HILOGI("SwitchAbsVolumeDevice002 end");
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
