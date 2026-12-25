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
#include <stdio.h>
#include <unistd.h>
#include <time.h>
#include <gtest/gtest.h>
#include <thread>
#include <string>
#include "log.h"
#include "log_util.h"
#include "ASCService.h"
#include "nearlink_access_token_mock.h"
#include "sle_service_data.h"

#include "SleAudioFrameworkAdapter.h"
#include "SleInterfaceManager.h"
#include "SleServiceManager.h"
#include "SleAdapter.h"
#include "SleRemoteDeviceAdapter.h"
#include "ASCUtils.h"
#include "SleDliSnoop.h"
#include "SleInterfaceProfileASC.h"
#include "SleInterfaceProfileCcp.h"
#include "CcpService.h"
#include "CdsmService.h"
#include "actm_callback.h"
#include "nlstk_api_type_ext.h"
#include "ASCService.cpp"
#include "ipc_skeleton.h"
#include "parameters.h"

namespace OHOS {
namespace Nearlink {
using namespace testing;
using namespace testing::ext;

class ASCObserverCommon : public ASCObserver {
public:
    ASCObserverCommon() = default;
    virtual ~ASCObserverCommon() = default;

    void OnConnectionStateChanged(const RawAddress &deviceAddress, int state, int oldState){}
};

namespace {
constexpr int HOST_FUZZ_DELAY_50_MS = 50;
constexpr int HOST_SERVER_TDD_DELAY_1000_MS = 1000;
constexpr int TDD_DELAY_2000_MS = 2000;
const std::string deviceStr = "AA:BB:CC:DD:EE:FF";
const std::string coDeviceStr = "11:22:33:44:55:66";
ASCObserverCommon g_ascServiceObserver_;
}
extern void SetMockVendorAudioDevice(const std::string &addr);
extern void SetMockAudioServiceActivate(bool isActivate);
extern void SetMockBtOut(bool isBtOut);
extern void ClearMockVendorAudioDevice();
extern void ClearMockAudioFwkState();
extern void SetMockCdsmCoMemberEnabled(bool enabled);
extern void ResetMockCdsmNotifyState();
extern uint32_t GetMockCdsmNotifyCount();
extern void ResetMockCdsmCallStateQuery();
extern CdsmService::CdsmCallStateQuery GetMockCdsmCallStateQuery();
extern void SetMockTwsSingleEarMode(bool enabled);
extern void SetMockManuAbility(const std::string &addr, uint8_t index, bool enabled);
extern void ClearMockManuAbility();
extern void SetMockManuAbilityIndexEnabled(bool enabled);
extern void SetMockLocalFrameFourAbility(bool isSupport);
extern void SetMockVoiceCallAutorateSupported(bool supported);
extern void SetMockDualRecordSupported(bool supported);

// 测试目的：跑完所有用例后干净退出。先 fflush stdout/stderr 保住管道缓冲里的汇总行，
// 再按失败用例数 _exit（保留原退出码语义），跳过静态对象析构，避开 ffrt worker
// 在进程退出阶段回调已析构对象导致的环境级竞态崩溃。
// R6（登记册）：_exit 会跳过 gcov 运行时的 atexit 写盘，asc 覆盖率将全部漏采。
// 退出前显式 __gcov_dump() 把计数器落盘到 .gcda（clang coverage profile 运行时符号）。
extern "C" void __gcov_dump(void);

class CleanExitListener : public testing::EmptyTestEventListener {
public:
    void OnTestProgramEnd(const testing::UnitTest &) override
    {
        fflush(stdout);
        fflush(stderr);
        __gcov_dump();
        _exit(testing::UnitTest::GetInstance()->failed_test_count() > 0 ? 1 : 0);
    }
};

class ASCServiceTest : public testing::Test {
public:
    ASCServiceTest() = default;
    ~ASCServiceTest() = default;

    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};

void ASCServiceTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase ASCServiceTest.");
    OHOS::Nearlink::NearlinkAccessTokenMock::SetNativeTokenInfo();
    SleInterfaceManager::GetInstance()->Start();
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::HOST_SERVER_TDD_DELAY_1000_MS));
    // 注册干净退出监听器：汇总输出刷出后直接按失败数退出，避开 ffrt 退出竞态
    testing::UnitTest::GetInstance()->listeners().Append(new CleanExitListener());
}

void ASCServiceTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase ASCServiceTest");
}

void ASCServiceTest::SetUp()
{
    HILOGI("SetUp ASCServiceTest.");
}

void ASCServiceTest::TearDown()
{
    HILOGI("TearDown ASCServiceTest.");
    // 无论断言成败均清理
    ClearMockVendorAudioDevice();
    ClearMockAudioFwkState();
    // 全局语义开关与单例状态不跨用例泄漏（--gtest_repeat 语义）
    SetMockCdsmCoMemberEnabled(false);
    ClearMockManuAbility();
    SetMockManuAbilityIndexEnabled(false);
    SetMockLocalFrameFourAbility(false);
    SetMockVoiceCallAutorateSupported(false);
    SetMockDualRecordSupported(false);
    // 先排空在飞异步任务（50ms），再清共享单例，避免清理与回调并发
    usleep(50000);
    CdsmService::GetService()->cdsmList_.Clear();
    QosM::GetInstance().deviceQosmMap_.clear();
    // 排空用例触发的异步回调（50ms），错开 ffrt worker 退出窗口，缓解收尾竞态
    usleep(50000);
    // 兜住排空窗口内晚到任务对共享单例的回填
    CdsmService::GetService()->cdsmList_.Clear();
    QosM::GetInstance().deviceQosmMap_.clear();
}

/**
 * @tc.name: AddConnectDevices_001
 * @tc.desc: AddConnectDevices
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, AddConnectDevices_001, TestSize.Level1)
{
    HILOGI("AddConnectDevices_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    EXPECT_EQ(true, 0 != asc->GetConnectState());
    asc->DeleteConnectDevices(device);
    EXPECT_EQ(false, 0 != asc->GetConnectState());

    asc->AddConnectDevices(device);
    EXPECT_EQ(true, 0 != asc->GetConnectState());
    asc->IsLeftEarDevice(device);
    RawAddress coSetDevice;
    EXPECT_EQ(false, asc->IsCoSetDeviceExist(device, coSetDevice));
    EXPECT_EQ(false, asc->IsCoSetDeviceStarted(device, coSetDevice));
    std::map<std::string, RawAddress> reportAddrMap {};
    asc->GetAllReportAddr(reportAddrMap);
    EXPECT_EQ(true, 0 != reportAddrMap.size());
    EXPECT_EQ(true, 0 != asc->GetCoSetNum());
    asc->DeleteEarliestDevice();
    EXPECT_EQ(true, 0 != asc->GetConnectState());
    asc->AddConnectDevices(device);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(coDevice);
    asc->activeSinkDevice_ = coDevice;
    asc->SetASCStatus(device, NL_SLE_ASC_DISABLED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_DISABLED);
    asc->DeleteEarliestDevice();
    asc->ShutDown();
    HILOGI("AddConnectDevices_001 end");
}

/**
 * @tc.name: GetAudioProperty_001
 * @tc.desc: GetAudioProperty
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetAudioProperty_001, TestSize.Level1)
{
    HILOGI("GetAudioProperty_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->GetAudioProperty(device);
    EXPECT_EQ(true, 0 != asc->GetConnectState());
    HILOGI("GetAudioProperty_001 end");
}

/**
 * @tc.name: Enable_001
 * @tc.desc: Enable
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, Enable_001, TestSize.Level1)
{
    HILOGI("Enable_001 enter");
    ASCService *asc = new ASCService();
    asc->InitDisconnProcTable();
    RawAddress device = RawAddress(deviceStr);
    asc->Enable();
    asc->Disable();
    asc->StartUp();
    asc->Connect(device);
    EXPECT_EQ(false, 0 != asc->GetConnectState());
    ASCMessage event;
    event.dev_ = device.GetAddress();
    asc->ProcessConnectEvent(event);
    asc->AddConnectDevices(device);
    EXPECT_EQ(true, 0 != asc->GetConnectState());

    asc->Disconnect(device);
    asc->ProcessDisConnectEvent(event);
    asc->ShutDown();
    EXPECT_EQ(true, 0 != asc->GetConnectState());
    HILOGI("Enable_001 end");
}

/**
 * @tc.name: CallStateQuery_001
 * @tc.desc: ASCService StartUp/ShutDown 注册与注销 CDSM 通话状态查询函数
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CallStateQuery_001, TestSize.Level1)
{
    HILOGI("CallStateQuery_001 enter");
    ASCService *asc = new ASCService();
    ASCService *profileAsc = ASCService::GetService();
    ASSERT_NE(profileAsc, nullptr);
    ResetMockCdsmCallStateQuery();
    ResetMockCdsmNotifyState();
    asc->StartUp();
    CdsmService::CdsmCallStateQuery query = GetMockCdsmCallStateQuery();
    ASSERT_NE(query, nullptr);
    profileAsc->SetIsCallingFlag(false);
    EXPECT_FALSE(query());
    profileAsc->SetIsCallingFlag(true);
    EXPECT_TRUE(query());
    profileAsc->SetIsCallingFlag(false);
    asc->ShutDown();
    EXPECT_EQ(GetMockCdsmCallStateQuery(), nullptr);
    HILOGI("CallStateQuery_001 end");
}

/**
 * @tc.name: DisconnProcAction_001
 * @tc.desc: DisconnProcAction
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DisconnProcAction_001, TestSize.Level1)
{
    HILOGI("DisconnProcAction_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->DisconnProcAction(device, NL_SLE_ASC_STARTED);
    EXPECT_EQ(true, 0 == asc->DisconnProcAction(device, NL_SLE_ASC_STARTED));
    HILOGI("DisconnProcAction_001 end");
}

/**
 * @tc.name: DisconnProcSetFlag_001
 * @tc.desc: DisconnProcSetFlag
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DisconnProcSetFlag_001, TestSize.Level1)
{
    HILOGI("DisconnProcSetFlag_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    EXPECT_EQ(true, 0 == asc->DisconnProcSetFlag(device, NL_SLE_ASC_STARTED));
    EXPECT_EQ(false, asc->IsNeedDisconnect(device));
    HILOGI("DisconnProcSetFlag_001 end");
}

/**
 * @tc.name: DisconnProcStatusError_001
 * @tc.desc: DisconnProcStatusError
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DisconnProcStatusError_001, TestSize.Level1)
{
    HILOGI("DisconnProcStatusError_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    EXPECT_EQ(true, NL_NO_ERROR == asc->DisconnProcStatusError(device, NL_SLE_ASC_ENABLING));
    EXPECT_EQ(false, asc->IsNeedDisconnect(device));
    HILOGI("DisconnProcStatusError_001 end");
}

/**
 * @tc.name: DisconnProcStopPlaying_001
 * @tc.desc: DisconnProcStopPlaying
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DisconnProcStopPlaying_001, TestSize.Level1)
{
    HILOGI("DisconnProcStopPlaying_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    asc->SetStopDelayingFlag(device, true);
    EXPECT_EQ(false, asc->IsNeedDisconnect(device));
    EXPECT_EQ(true, NL_NO_ERROR == asc->DisconnProcStopPlaying(device, NL_SLE_ASC_STARTED));
    HILOGI("DisconnProcStopPlaying_001 end");
}

#if 0
/**
 * @tc.name: DisconnProcSetStatus_001
 * @tc.desc: DisconnProcSetStatus
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DisconnProcSetStatus_001, TestSize.Level1)
{
    HILOGI("DisconnProcSetStatus_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(true, NL_NO_ERROR == asc->DisconnProcSetStatus(device, NL_SLE_ASC_STARTED));
    EXPECT_EQ(true, NL_SLE_ASC_DISCONNECTED == asc->GetASCStatus(device));
    HILOGI("DisconnProcSetStatus_001 end");
}
#endif

class ASCCallbackImplTestStub : public InterfaceASCCallback {
public:
    explicit ASCCallbackImplTestStub()
    {
        HILOGI("[NearlinkASCServer]Enter");
    }

    ~ASCCallbackImplTestStub() override = default;

    void OnAudioControlComplete(const NearlinkRawAddress &device, const NearlinkASCAudioControlResult& result) override
    {
        HILOGI("NearlinkASCServer OnAudioControlComplete ret: %{public}d", result.GetResult());
    }

    void OnAddSleAudioDevice(const NearlinkRawAddress &device, uint32_t streamType, int32_t mediaVolume,
        int32_t callVolume) override
    {
        HILOGD("NearlinkASCServer OnAddSleAudioDevice %{public}s streamType %{public}d",
            GetEncryptAddr(device.GetAddress()).c_str(), streamType);
    }

    void OnDeleteSleAudioDevice(const NearlinkRawAddress &device) override
    {
        HILOGD("NearlinkASCServer OnDeleteSleAudioDevice");
    }

    void OnSleAudioDeviceActionChanged(const NearlinkRawAddress &device, const NearlinkASCAudioStreamInfo &streamInfo,
        int action) override
    {
        HILOGD("NearlinkASCServer OnSleAudioDeviceActionChanged");
    }

    void OnAddSleVirtualAudioDevice(const NearlinkRawAddress &device, AudioStreamType streamType) override
    {
        HILOGI("NearlinkASCServer OnAddSleVirtualAudioDevice");
    }

    void OnDeleteSleVirtualAudioDevice(const NearlinkRawAddress &device) override
    {
        HILOGI("NearlinkASCServer OnDeleteSleVirtualAudioDevice");
    }

private:
};

/**
 * @tc.name: ProcessUpdateVirtualDeviceEvent_001
 * @tc.desc: ProcessUpdateVirtualDeviceEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessUpdateVirtualDeviceEvent_001, TestSize.Level1)
{
    HILOGI("ProcessUpdateVirtualDeviceEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    ASCMessage event;
    event.dev_ = device.GetAddress();
    event.arg1M = UpdateVirtualDeviceCmd::NL_SLE_VIRTUAL_DEVICE_CMD_ADD;
    asc->RegisterApplication(std::make_shared<ASCCallbackImplTestStub>());
    asc->callback_ = std::make_shared<ASCCallbackImplTestStub>();
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    asc->ProcessUpdateVirtualDeviceEvent(event);
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    std::set<std::string> virtualAddrSet {};
    asc->GetAllVirtualAudioAddr(virtualAddrSet);
    EXPECT_EQ(true, 0 != virtualAddrSet.size());
    HILOGI("ProcessUpdateVirtualDeviceEvent_001 end");
}

/**
 * @tc.name: ProcessUpdateVirtualDeviceEvent_002
 * @tc.desc: ProcessUpdateVirtualDeviceEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessUpdateVirtualDeviceEvent_002, TestSize.Level1)
{
    HILOGI("ProcessUpdateVirtualDeviceEvent_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    ASCMessage event;
    event.dev_ = device.GetAddress();
    event.arg1M = UpdateVirtualDeviceCmd::NL_SLE_VIRTUAL_DEVICE_CMD_DELETE;
    asc->RegisterApplication(std::make_shared<ASCCallbackImplTestStub>());
    asc->callback_ = std::make_shared<ASCCallbackImplTestStub>();
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    asc->ProcessUpdateVirtualDeviceEvent(event);
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    HILOGI("ProcessUpdateVirtualDeviceEvent_002 end");
}

/**
 * @tc.name: ProcessUpdateVirtualDeviceEvent_003
 * @tc.desc: ProcessUpdateVirtualDeviceEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessUpdateVirtualDeviceEvent_003, TestSize.Level1)
{
    HILOGI("ProcessUpdateVirtualDeviceEvent_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    ASCMessage event;
    event.dev_ = device.GetAddress();
    event.arg1M = 0xFF;
    asc->RegisterApplication(std::make_shared<ASCCallbackImplTestStub>());
    asc->callback_ = std::make_shared<ASCCallbackImplTestStub>();
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    asc->ProcessUpdateVirtualDeviceEvent(event);
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    HILOGI("ProcessUpdateVirtualDeviceEvent_003 end");
}

/**
 * @tc.name: OnAddDeleteAudioDevice_001
 * @tc.desc: OnAddDeleteAudioDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnAddDeleteAudioDevice_001, TestSize.Level1)
{
    HILOGI("OnAddDeleteAudioDevice_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    EXPECT_EQ(0, asc->GetConnectedCnt(device));
    EXPECT_EQ(false, asc->IsNeedReportAudioDevice(device, NL_SLE_ASC_CONN_CMD_CONN));
    EXPECT_EQ(true, asc->IsNeedReportAudioDevice(device, NL_SLE_ASC_CONN_CMD_DISCONN));
    asc->OnAddDeleteAudioDevice(device, NL_SLE_ASC_CONN_CMD_CONN);
    HILOGI("OnAddDeleteAudioDevice_001 end");
}

/**
 * @tc.name: OnAddDeleteAudioDevice_002
 * @tc.desc: OnAddDeleteAudioDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnAddDeleteAudioDevice_002, TestSize.Level1)
{
    HILOGI("OnAddDeleteAudioDevice_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    EXPECT_EQ(false, asc->IsNeedReportAudioDevice(device, NL_SLE_ASC_CONN_CMD_CONN));
    EXPECT_EQ(true, asc->IsNeedReportAudioDevice(device, NL_SLE_ASC_CONN_CMD_DISCONN));
    asc->OnAddDeleteAudioDevice(device, NL_SLE_ASC_CONN_CMD_CONN);
    HILOGI("OnAddDeleteAudioDevice_002 end");
}

/**
 * @tc.name: OnAddDeleteAudioDevice_003
 * @tc.desc: OnAddDeleteAudioDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnAddDeleteAudioDevice_003, TestSize.Level1)
{
    HILOGI("OnAddDeleteAudioDevice_003 enter");
    ASCService *asc = new ASCService();
    RawAddress reportAddr(deviceStr);
    RawAddress memberAddr(coDeviceStr);
    uint32_t testGroupId = 0x12345678;
    CdsmService *cdsmService = CdsmService::GetService();
    auto cdsmInfo = std::make_shared<CdsmInfo>(testGroupId, reportAddr.GetAddress());
    cdsmInfo->CdsmAddMemberInfo(memberAddr.GetAddress(), 1);
    cdsmInfo->CdsmAddMemberInfo(reportAddr.GetAddress(), 1);
    cdsmService->cdsmList_.EnsureInsert(testGroupId, cdsmInfo);
    asc->AddConnectDevices(reportAddr);
    EXPECT_EQ(true, asc->IsConnected(reportAddr));
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_CONNECTED);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_CONNECTED);
    asc->AddConnectDevices(memberAddr);
    EXPECT_EQ(1, asc->GetConnectedCnt(memberAddr));
    asc->OnAddDeleteAudioDevice(reportAddr, NL_SLE_ASC_CONN_CMD_CONN);
    asc->callback_ = std::make_shared<ASCCallbackImplTestStub>();
    asc->OnAddDeleteAudioDevice(reportAddr, NL_SLE_ASC_CONN_CMD_CONN);
    HILOGI("OnAddDeleteAudioDevice_003 end");
}

/**
 * @tc.name: GetConnectedCnt_001
 * @tc.desc: GetConnectedCnt
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetConnectedCnt_001, TestSize.Level1)
{
    HILOGI("GetConnectedCnt_001 enter");
    ASCService *asc = new ASCService();
    RawAddress reportAddr(deviceStr);
    RawAddress memberAddr(coDeviceStr);
    uint32_t testGroupId = 0x12345678;
    CdsmService *cdsmService = CdsmService::GetService();
    auto cdsmInfo = std::make_shared<CdsmInfo>(testGroupId, reportAddr.GetAddress());
    cdsmInfo->CdsmAddMemberInfo(memberAddr.GetAddress(), 1);
    cdsmInfo->CdsmAddMemberInfo(reportAddr.GetAddress(), 1);
    cdsmService->cdsmList_.EnsureInsert(testGroupId, cdsmInfo);
    asc->AddConnectDevices(reportAddr);
    EXPECT_EQ(true, asc->IsConnected(reportAddr));
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_CONNECTED);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_CONNECTED);
    asc->AddConnectDevices(memberAddr);
    asc->GetConnectedCnt(memberAddr);
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_CREATING);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_CREATING);
    asc->GetConnectedCnt(memberAddr);
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_CREATED);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_CREATED);
    asc->GetConnectedCnt(memberAddr);
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_RELEASED);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_RELEASED);
    asc->GetConnectedCnt(memberAddr);
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_STOPPED);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_STOPPED);
    asc->GetConnectedCnt(memberAddr);
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_STARTED);
    asc->GetConnectedCnt(memberAddr);
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_STARTING);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_STARTING);
    asc->GetConnectedCnt(memberAddr);
    asc->SetASCStatus(reportAddr, NL_SLE_ASC_RELEASING);
    asc->SetASCStatus(memberAddr, NL_SLE_ASC_RELEASING);
    asc->GetConnectedCnt(memberAddr);
    HILOGI("GetConnectedCnt_001 end");
}

/**
 * @tc.name: OnConnectionStateChanged_001
 * @tc.desc: OnConnectionStateChanged
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnConnectionStateChanged_001, TestSize.Level1)
{
    HILOGI("OnConnectionStateChanged_001 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    asc->OnConnectionStateChanged(device, NL_SLE_ASC_CONN_CMD_DISCONN, NL_NO_ERROR, 0);
    HILOGI("OnConnectionStateChanged_001 end");
}

/**
 * @tc.name: OnConnectionStateChanged_002
 * @tc.desc: OnConnectionStateChanged
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnConnectionStateChanged_002, TestSize.Level1)
{
    HILOGI("OnConnectionStateChanged_002 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    // 测试前提显式化（repeat 安全）：被测服务是 mock ProfileServiceManager 返回的静态实例，
    // 设备状态跨用例/跨轮残留（如 CbkReadPropFail_001 依设计经 ReportConnectStateChanged
    // 写入 NL_SLE_ASC_DISCONNECTED），--gtest_repeat=2 第二轮会继承该值导致本断言误判。
    // 此处播种为 GetASCStatus 无记录时的默认值 NL_SLE_ASC_ENABLED，与首轮行为完全一致，
    // 被测语义不变：断连失败上报（cmd=DISCONN 且 result!=0）不得把状态改为 DISCONNECTED。
    asc->SetASCStatus(device, NL_SLE_ASC_ENABLED);
    asc->OnConnectionStateChanged(device, NL_SLE_ASC_CONN_CMD_DISCONN, NL_SLE_ASC_ERROR_JUDGE_RECFG_STATE_ERROR, 0);
    EXPECT_EQ(false, NL_SLE_ASC_DISCONNECTED == asc->GetASCStatus(device));
    HILOGI("OnConnectionStateChanged_002 end");
}

/**
 * @tc.name: ReportConnectStateChanged_001
 * @tc.desc: ReportConnectStateChanged
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ReportConnectStateChanged_001, TestSize.Level1)
{
    HILOGI("ReportConnectStateChanged_001 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    // 测试前提显式化（repeat 安全）：被测服务是 mock ProfileServiceManager 返回的静态实例，
    // 设备状态跨用例/跨轮残留（如 CbkReadPropFail_001 依设计经 ReportConnectStateChanged
    // 写入 NL_SLE_ASC_DISCONNECTED），--gtest_repeat=2 第二轮会继承该值导致本断言误判。
    // 此处播种为 GetASCStatus 无记录时的默认值 NL_SLE_ASC_ENABLED，与首轮行为完全一致，
    // 被测语义不变：断连失败上报（cmd=DISCONN 且 result!=0）不得把状态改为 DISCONNECTED。
    asc->SetASCStatus(device, NL_SLE_ASC_ENABLED);
    asc->ReportConnectStateChanged(device, NL_SLE_ASC_CONN_CMD_DISCONN, NL_SLE_ASC_ERROR_JUDGE_RECFG_STATE_ERROR, 0);
    EXPECT_EQ(false, NL_SLE_ASC_DISCONNECTED == asc->GetASCStatus(device));
    HILOGI("ReportConnectStateChanged_001 end");
}

/**
 * @tc.name: GenerateCodecPara_001
 * @tc.desc: GenerateCodecPara
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GenerateCodecPara_001, TestSize.Level1)
{
    HILOGI("GenerateCodecPara_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    EXPECT_EQ(true, "" != asc->GenerateCodecPara(device, AUDIO_STREAM_MUSIC));
    HILOGI("GenerateCodecPara_001 end");
}

/**
 * @tc.name: AddCoSetChannelInfo_001
 * @tc.desc: AddCoSetChannelInfo
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, AddCoSetChannelInfo_001, TestSize.Level1)
{
    HILOGI("AddCoSetChannelInfo_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    std::string channelInfoStr = "";
    asc->AddCoSetChannelInfo(device, channelInfoStr);
    EXPECT_EQ(true, channelInfoStr != "");
    HILOGI("AddCoSetChannelInfo_001 end");
}

/**
 * @tc.name: GenerateChannelInfo_001
 * @tc.desc: GenerateChannelInfo
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GenerateChannelInfo_001, TestSize.Level1)
{
    HILOGI("GenerateChannelInfo_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    std::string channelInfoStr = "";
    EXPECT_EQ(true, "" != asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_START));
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetQosmInfoUpdateFlag(coDevice, true);
    asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_START);
    HILOGI("GenerateChannelInfo_001 end");
}

/**
 * @tc.name: GenerateChannelInfo_002
 * @tc.desc: GenerateChannelInfo
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GenerateChannelInfo_002, TestSize.Level1)
{
    HILOGI("GenerateChannelInfo_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    std::string channelInfoStr = "";
    EXPECT_EQ(true, "" != asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_STOP));
    HILOGI("GenerateChannelInfo_002 end");
}

/**
 * @tc.name: GenerateChannelInfo_003
 * @tc.desc: 合作集尚未起播时单链路清除当前标记，后续双链路仍可正常生成并清除双方标记
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GenerateChannelInfo_003, TestSize.Level1)
{
    HILOGI("GenerateChannelInfo_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_ADD_DATA_PATH);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SaveStreamQosmInfo(coDevice, info);

    std::string singleChannelInfo = asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_START);
    EXPECT_EQ(false, singleChannelInfo.empty());
    EXPECT_NE(std::string::npos, singleChannelInfo.find(",1,"));
    EXPECT_EQ(false, asc->IsQosmInfoUpdated(device));
    EXPECT_EQ(true, asc->IsQosmInfoUpdated(coDevice));

    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    std::string dualChannelInfo = asc->GenerateChannelInfo(coDevice, NL_SLE_ASC_CONTROL_CMD_START);
    EXPECT_EQ(false, dualChannelInfo.empty());
    EXPECT_NE(std::string::npos, dualChannelInfo.find(",2,"));
    EXPECT_EQ(false, asc->IsQosmInfoUpdated(device));
    EXPECT_EQ(false, asc->IsQosmInfoUpdated(coDevice));

    delete asc;
    HILOGI("GenerateChannelInfo_003 end");
}

/**
 * @tc.name: SetAudioDisconnInfo_001
 * @tc.desc: SetAudioDisconnInfo
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetAudioDisconnInfo_001, TestSize.Level1)
{
    HILOGI("SetAudioDisconnInfo_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetAudioDisconnInfo(device, 123);
    HILOGI("SetAudioDisconnInfo_001 end");
}

/**
 * @tc.name: SetStartPlayingResult_001
 * @tc.desc: SetStartPlayingResult
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetStartPlayingResult_001, TestSize.Level1)
{
    HILOGI("SetStartPlayingResult_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetStartPlayingResult(device, AUDIO_STREAM_MUSIC, true, 0);

    ASCService::StreamResult streamResult {};
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(true, true == streamResult.isStartFinished);
    EXPECT_EQ(true, 0 == streamResult.startPlayingResult);
    EXPECT_EQ(true, asc->IsStartPlayingSucc(streamResult));
    EXPECT_EQ(false, asc->IsStartPlayingFail(streamResult));
    EXPECT_EQ(false, asc->IsStartPlayingDoing(streamResult));
    RawAddress coSetDevice {};
    EXPECT_EQ(false, asc->IsNeedReportAudioControlFailed(NL_SLE_ASC_CONTROL_CMD_START, streamResult, coSetDevice,
        NL_SLE_ASC_STARTED));
    EXPECT_EQ(true, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_START, AUDIO_STREAM_MUSIC,
        NL_NO_ERROR));

    asc->ClearStreamResult(device);
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(false, false == streamResult.isStartFinished);
    EXPECT_EQ(true, asc->IsStartPlayingSucc(streamResult));
    EXPECT_EQ(false, asc->IsStartPlayingFail(streamResult));
    EXPECT_EQ(false, asc->IsNeedReportAudioControlFailed(NL_SLE_ASC_CONTROL_CMD_START, streamResult, coSetDevice,
        NL_SLE_ASC_STARTED));
    HILOGI("SetStartPlayingResult_001 end");
}

/**
 * @tc.name: SetStopPlayingResult_001
 * @tc.desc: SetStopPlayingResult
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetStopPlayingResult_001, TestSize.Level1)
{
    HILOGI("SetStopPlayingResult_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetStopPlayingResult(device, AUDIO_STREAM_MUSIC, true, 0);

    ASCService::StreamResult streamResult {};
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(true, true == streamResult.isStopFinished);
    EXPECT_EQ(true, 0 == streamResult.startPlayingResult);
    EXPECT_EQ(true, asc->IsStopPlayingSucc(streamResult));
    EXPECT_EQ(false, asc->IsStopPlayingFail(streamResult));
    EXPECT_EQ(false, asc->IsStopPlayingDoing(streamResult));
    RawAddress coSetDevice {};
    EXPECT_EQ(false, asc->IsNeedReportAudioControlFailed(NL_SLE_ASC_CONTROL_CMD_STOP, streamResult, coSetDevice,
        NL_SLE_ASC_RELEASED));
    EXPECT_EQ(true, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_STOP, AUDIO_STREAM_MUSIC,
        NL_NO_ERROR));

    asc->ClearStreamResult(device);
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(false, false == streamResult.isStopFinished);
    EXPECT_EQ(true, asc->IsStopPlayingSucc(streamResult));
    EXPECT_EQ(false, asc->IsStopPlayingFail(streamResult));
    EXPECT_EQ(false, asc->IsNeedReportAudioControlFailed(NL_SLE_ASC_CONTROL_CMD_STOP, streamResult, coSetDevice,
        NL_SLE_ASC_RELEASED));
    HILOGI("SetStopPlayingResult_001 end");
}

/**
 * @tc.name: ReportAudioControlComplete_001
 * @tc.desc: ReportAudioControlComplete
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ReportAudioControlComplete_001, TestSize.Level1)
{
    HILOGI("ReportAudioControlComplete_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetStopDoingFlag(device, true);
    asc->SetSpatialConfiguringFlag(device, false);
    asc->ReportAudioControlComplete(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_START, NL_NO_ERROR, 0);

    ASCService::StreamResult streamResult {};
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(true, 0 == streamResult.startPlayingResult);
    EXPECT_EQ(true, asc->IsStartPlayingSucc(streamResult));
    EXPECT_EQ(false, asc->IsStartPlayingFail(streamResult));
    HILOGI("ReportAudioControlComplete_001 end");
}

/**
 * @tc.name: ReportAudioControlComplete_002
 * @tc.desc: ReportAudioControlComplete
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ReportAudioControlComplete_002, TestSize.Level1)
{
    HILOGI("ReportAudioControlComplete_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetStopDoingFlag(device, true);
    asc->SetSpatialConfiguringFlag(device, false);
    asc->ReportAudioControlComplete(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_STOP, NL_NO_ERROR, 0);

    ASCService::StreamResult streamResult {};
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(true, 0 == streamResult.stopPlayingResult);
    EXPECT_EQ(true, asc->IsStopPlayingSucc(streamResult));
    EXPECT_EQ(false, asc->IsStopPlayingFail(streamResult));
    HILOGI("ReportAudioControlComplete_002 end");
}

/**
 * @tc.name: ReportAudioControlComplete_003
 * @tc.desc: ReportAudioControlComplete
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ReportAudioControlComplete_003, TestSize.Level1)
{
    HILOGI("ReportAudioControlComplete_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetStopDoingFlag(device, true);
    asc->SetSpatialConfiguringFlag(device, false);
    asc->ReportAudioControlComplete(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_START, 12, 0xC);

    ASCService::StreamResult streamResult {};
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(false, 0 == streamResult.startPlayingResult);
    EXPECT_EQ(false, asc->IsStartPlayingSucc(streamResult));
    EXPECT_EQ(true, asc->IsStartPlayingFail(streamResult));
    HILOGI("ReportAudioControlComplete_003 end");
}

/**
 * @tc.name: ReportAudioControlComplete_004
 * @tc.desc: ReportAudioControlComplete
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ReportAudioControlComplete_004, TestSize.Level1)
{
    HILOGI("ReportAudioControlComplete_004 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AscQosmInfo info {};
    asc->SaveStreamQosmInfo(device, info);
    asc->SetQosmInfoUpdateFlag(device, true);
    asc->SetStopDoingFlag(device, true);
    asc->SetSpatialConfiguringFlag(device, false);
    asc->ReportAudioControlComplete(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_STOP, 12, 0xC);

    ASCService::StreamResult streamResult {};
    asc->GetStreamResult(device, AUDIO_STREAM_MUSIC, streamResult);
    EXPECT_EQ(false, 0 == streamResult.stopPlayingResult);
    EXPECT_EQ(false, asc->IsStopPlayingSucc(streamResult));
    EXPECT_EQ(true, asc->IsStopPlayingFail(streamResult));
    HILOGI("ReportAudioControlComplete_004 end");
}

/**
 * @tc.name: GetSupportBps_001
 * @tc.desc: GetSupportBps
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetSupportBps_001, TestSize.Level1)
{
    HILOGI("GetSupportBps_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = 2;
    prop.ability.codec[0].param.l2hcParam.bps = 1510;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    uint64_t bps = asc->GetSupportBps(device, NLSTK_ACTM_SOURCE_POINT, 2);

    EXPECT_EQ(1510, bps);
    HILOGI("GetSupportBps_001 end");
}

/**
 * @tc.name: GetSupportBps_002
 * @tc.desc: GetSupportBps
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetSupportBps_002, TestSize.Level1)
{
    HILOGI("GetSupportBps_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = 2;
    prop.ability.codec[0].param.l2hcParam.bps = 1510;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    uint64_t bps = asc->GetSupportBps(device, NLSTK_ACTM_SOURCE_POINT, 3);

    EXPECT_EQ(0, bps);
    HILOGI("GetSupportBps_002 end");
}

/**
 * @tc.name: IsVideoExist_001
 * @tc.desc: IsVideoExist
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsVideoExist_001, TestSize.Level1)
{
    HILOGI("IsVideoExist_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    EXPECT_EQ(true, AUDIO_STREAM_NONE == asc->GetStopStreamType(device));
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    EXPECT_EQ(true, asc->IsVideoExist(device, AUDIO_STREAM_VIDEO));
    startedStreamList.emplace_back(AUDIO_STREAM_MUSIC);
    EXPECT_EQ(false, asc->IsVideoExist(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(true, asc->IsStreamExists(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(false, asc->IsStreamExists(device, AUDIO_STREAM_VIDEO));
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);
    EXPECT_EQ(true, asc->IsVideoExist(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetStopStreamType(device));
    asc->RemoveStartedStream(device, AUDIO_STREAM_MUSIC);
    asc->RemoveStartedStream(device, AUDIO_STREAM_VOIP);
    HILOGI("IsVideoExist_001 end");
}

/**
 * @tc.name: ChooseBps_001
 * @tc.desc: ChooseBps
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChooseBps_001, TestSize.Level1)
{
    HILOGI("ChooseBps_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = 2;
    prop.ability.codec[0].param.l2hcParam.bps = 1510;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    uint64_t bpsRange = 0;
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.pointType = NLSTK_ACTM_SOURCE_POINT;
    paramIn.codecId = 2;
    paramIn.qos = NL_SLE_QOS_1;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));

    paramIn.qos = NL_SLE_QOS_2;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));

    paramIn.qos = NL_SLE_QOS_3;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));

    paramIn.qos = NL_SLE_QOS_4;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));

    paramIn.qos = NL_SLE_QOS_5;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));

    paramIn.qos = NL_SLE_QOS_6;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));

    paramIn.qos = NL_SLE_QOS_7;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));

    paramIn.qos = NL_SLE_QOS_8;
    EXPECT_EQ(true, 0 != asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_SINGLE), bpsRange));
    HILOGI("ChooseBps_001 end");
}

/**
 * @tc.name: SelectPeerCodecIdInMedia_001
 * @tc.desc: SelectPeerCodecIdInMedia
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectPeerCodecIdInMedia_001, TestSize.Level1)
{
    HILOGI("SelectPeerCodecIdInMedia_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 0;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId ;
    prop.ability.codec[0].companyId = ASC_L2HC_5_0_CODEC.companyId;
    prop.ability.codec[0].vendorId = ASC_L2HC_5_0_CODEC.vendorId;
    prop.ability.codec[0].param.l2hcParam.version = ASC_L2HC_5_0_CODEC.version;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);

    AscCodecIdKey codec;
    // 通信方式, 0x0: 单播, 0x1: 数据组播
    codec = asc->SelectPeerCodecIdInMedia(device, 0);
    EXPECT_EQ(false, ASC_L2HC_5_0_CODEC.codecId == codec.codecId);
    EXPECT_EQ(false, ASC_L2HC_5_0_CODEC.companyId == codec.companyId);
    EXPECT_EQ(false, ASC_L2HC_5_0_CODEC.vendorId == codec.vendorId);
    HILOGI("SelectPeerCodecId_001 end");
}

/**
 * @tc.name: SelectPeerCodecId_001
 * @tc.desc: SelectPeerCodecId
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectPeerCodecId_001, TestSize.Level1)
{
    HILOGI("SelectPeerCodecId_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_VOICE_CODEC.codecId;
    prop.ability.codec[0].companyId = ASC_L2HC_VOICE_CODEC.companyId;
    prop.ability.codec[0].vendorId = ASC_L2HC_VOICE_CODEC.vendorId;
    prop.ability.codec[0].param.l2hcParam.version = ASC_L2HC_VOICE_CODEC.version;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    Qos qos = NL_SLE_QOS_3;

    AscCodecIdKey codec;
    // 通信方式, 0x0: 单播, 0x1: 数据组播
    codec = asc->SelectPeerCodecId(device, qos, 1);
    EXPECT_EQ(true, ASC_L2HC_VOICE_CODEC.codecId == codec.codecId);
    EXPECT_EQ(true, ASC_L2HC_VOICE_CODEC.companyId == codec.companyId);
    EXPECT_EQ(true, ASC_L2HC_VOICE_CODEC.vendorId == codec.vendorId);
    HILOGI("SelectPeerCodecId_001 end");
}

/**
 * @tc.name: SelectPeerCodecId_002
 * @tc.desc: SelectPeerCodecId
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectPeerCodecId_002, TestSize.Level1)
{
    HILOGI("SelectPeerCodecId_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = ASC_L2HC_5_0_CODEC.companyId;
    prop.ability.codec[0].vendorId = ASC_L2HC_5_0_CODEC.vendorId;
    prop.ability.codec[0].param.l2hcParam.version = ASC_L2HC_5_0_CODEC.version;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    Qos qos = NL_SLE_QOS_1;

    AscCodecIdKey codec;
    // 通信方式, 0x0: 单播, 0x1: 数据组播
    codec = asc->SelectPeerCodecId(device, qos, 0);
    EXPECT_EQ(true, ASC_L2HC_5_0_CODEC.codecId == codec.codecId);
    EXPECT_EQ(true, ASC_L2HC_5_0_CODEC.companyId == codec.companyId);
    EXPECT_EQ(true, ASC_L2HC_5_0_CODEC.vendorId == codec.vendorId);
    HILOGI("SelectPeerCodecId_002 end");
}

/**
 * @tc.name: SelectPeerCodecId_003
 * @tc.desc: SelectPeerCodecId
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectPeerCodecId_03, TestSize.Level1)
{
    HILOGI("SelectPeerCodecId_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_CODEC.codecId;
    prop.ability.codec[0].companyId = ASC_L2HC_CODEC.companyId;
    prop.ability.codec[0].vendorId = ASC_L2HC_CODEC.vendorId;
    prop.ability.codec[0].param.l2hcParam.version = ASC_L2HC_CODEC.version;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    Qos qos = NL_SLE_QOS_8;

    AscCodecIdKey codec;
    // 通信方式, 0x0: 单播, 0x1: 数据组播
    codec = asc->SelectPeerCodecId(device, qos, 0);
    EXPECT_EQ(true, ASC_L2HC_CODEC.codecId == codec.codecId);
    EXPECT_EQ(true, ASC_L2HC_CODEC.companyId == codec.companyId);
    EXPECT_EQ(true, ASC_L2HC_CODEC.vendorId == codec.vendorId);
    HILOGI("SelectPeerCodecId_003 end");
}

/**
 * @tc.name: ConfigStreamToActm_001
 * @tc.desc: ConfigStreamToActm
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ConfigStreamToActm_001, TestSize.Level1)
{
    HILOGI("ConfigStreamToActm_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_3);
    asc->ConfigStreamToActm(device, AUDIO_STREAM_VOIP);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_1);
    asc->ConfigStreamToActm(device, AUDIO_STREAM_MUSIC);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_5);
    asc->ConfigStreamToActm(device, AUDIO_STREAM_MUSIC);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_NONE);
    asc->ConfigStreamToActm(device, AUDIO_STREAM_MUSIC);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_BUTT);
    asc->ConfigStreamToActm(device, AUDIO_STREAM_MUSIC);


    HILOGI("ConfigStreamToActm_001 end");
}


/**
 * @tc.name: ConfigStream_001
 * @tc.desc: ConfigStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ConfigStream_001, TestSize.Level1)
{
    HILOGI("ConfigStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_BUTT);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->ConfigStream(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONFIGURING);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(true, NL_SLE_QOS_1 == asc->GetStreamQos(device, AUDIO_STREAM_MUSIC));
    HILOGI("ConfigStream_001 end");
}

/**
 * @tc.name: JudgeReConfig_001
 * @tc.desc: JudgeReConfig
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, JudgeReConfig_001, TestSize.Level1)
{
    HILOGI("JudgeReConfig_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);

    bool isGoOn = false;
    asc->JudgeReConfig(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_STARTED, isGoOn);
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    HILOGI("JudgeReConfig_001 end");
}

/**
 * @tc.name: JudgeReConfig_002
 * @tc.desc: JudgeReConfig
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, JudgeReConfig_002, TestSize.Level1)
{
    HILOGI("JudgeReConfig_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    // 预置在播通话档位：媒体起播档位优先级更低不触发重配置，保持"未进入重配流程"的断言语义
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_3);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);

    bool isGoOn = false;
    asc->JudgeReConfig(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONFIGED, isGoOn);
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    HILOGI("JudgeReConfig_002 end");
}

/**
 * @tc.name: JudgeReConfig_003
 * @tc.desc: JudgeReConfig
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, JudgeReConfig_003, TestSize.Level1)
{
    HILOGI("JudgeReConfig_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);

    bool isGoOn = false;
    asc->JudgeReConfig(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_STARTING, isGoOn);
    HILOGI("JudgeReConfig_003 end");
}

/**
 * @tc.name: JudgeReConfig_004
 * @tc.desc: JudgeReConfig
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, JudgeReConfig_004, TestSize.Level1)
{
    HILOGI("JudgeReConfig_004 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);
    asc->PrintStartedStreamList(device);

    bool isGoOn = false;
    asc->JudgeReConfig(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_STARTED, isGoOn);
    HILOGI("JudgeReConfig_004 end");
}

/**
 * @tc.name: JudgeReConfig_005
 * @tc.desc: JudgeReConfig
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, JudgeReConfig_005, TestSize.Level1)
{
    HILOGI("JudgeReConfig_005 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    AudioStreamType streamType = static_cast<AudioStreamType>(AUDIO_STREAM_GAME);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_4);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);
    ASCState state = NL_SLE_ASC_STARTED;
    bool isGoOn = false;
    asc->JudgeReConfig(device, streamType, state, isGoOn);
    state = NL_SLE_ASC_CONFIGED;
    asc->JudgeReConfig(device, streamType, state, isGoOn);
    state = NL_SLE_ASC_OPENED;
    asc->JudgeReConfig(device, streamType, state, isGoOn);
    state = NL_SLE_ASC_DISCONNECTED;
    asc->JudgeReConfig(device, streamType, state, isGoOn);
    HILOGI("JudgeReConfig_005 end");
}

/**
 * @tc.name: StartPlaying_001
 * @tc.desc: StartPlaying
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartPlaying_001, TestSize.Level1)
{
    HILOGI("StartPlaying_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);

    bool isGoOn = false;
    AudioStreamType streamType = static_cast<AudioStreamType>(AUDIO_STREAM_GAME);
    AudioStreamType stopDelayingStreamType = static_cast<AudioStreamType>(AUDIO_STREAM_GAME);
    RawAddress reportAddr = asc->GetReportAddr(device);
    asc->SetStopDelayingFlag(reportAddr, true);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->StartPlaying(device, AUDIO_STREAM_MUSIC, false);

    asc->SetASCStatus(device, NL_SLE_ASC_CREATING);
    asc->StartPlaying(device, AUDIO_STREAM_MUSIC, false);
    asc->StartPlayingExcute(device, streamType, true, stopDelayingStreamType);

    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->StartPlaying(device, AUDIO_STREAM_MUSIC, false);
    asc->StartPlayingExcute(device, streamType, true, stopDelayingStreamType);

    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    asc->StartPlaying(device, AUDIO_STREAM_MUSIC, false);
    asc->StartPlayingExcute(device, streamType, true, stopDelayingStreamType);

    asc->SetASCStatus(device, NL_SLE_ASC_ENABLED);
    asc->StartPlaying(device, AUDIO_STREAM_MUSIC, false);
    asc->StartPlayingExcute(device, streamType, true, stopDelayingStreamType);
    HILOGI("StartPlaying_001 end");
}


/**
 * @tc.name: OpenStream_001
 * @tc.desc: OpenStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OpenStream_001, TestSize.Level1)
{
    HILOGI("OpenStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->OpenStream(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    HILOGI("OpenStream_001 end");
}

/**
 * @tc.name: StartStream_001
 * @tc.desc: StartStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartStream_001, TestSize.Level1)
{
    HILOGI("StartStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->StartStream(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetReconfigStream(device));
    HILOGI("StartStream_001 end");
}

/**
 * @tc.name: StopStream_001
 * @tc.desc: StopStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StopStream_001, TestSize.Level1)
{
    HILOGI("StopStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->StopStream(device, AUDIO_STREAM_MUSIC, NL_SLE_QOS_1, NL_SLE_ASC_STOPPING);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetReconfigStream(device));
    HILOGI("StopStream_001 end");
}

/**
 * @tc.name: StopPlaying_001
 * @tc.desc: StopPlaying
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StopPlaying_001, TestSize.Level1)
{
    HILOGI("StopPlaying_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_OPENED);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->StopPlaying(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetReconfigStream(device));
    HILOGI("StopPlaying_001 end");
}

/**
 * @tc.name: StopPlaying_002
 * @tc.desc: StopPlaying
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StopPlaying_002, TestSize.Level1)
{
    HILOGI("StopPlaying_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->StopPlaying(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));

    asc->SetStopDelayingFlag(device, true);
    EXPECT_EQ(true, asc->IsStopDelaying(device));

    asc->SetStopDoingFlag(device, true);
    EXPECT_EQ(true, asc->IsStopDoing(device));

    asc->SetSpatialConfiguringFlag(device, true);
    EXPECT_EQ(true, asc->IsSpatialConfiguring(device));

    asc->SetAutoRateBps(device, 123);
    uint16_t autoRateBps;
    EXPECT_EQ(true, asc->GetAutoRateBps(device, autoRateBps));
    EXPECT_EQ(123, autoRateBps);

    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));

    asc->SetBpsRange(device, 12345);
    EXPECT_EQ(true, 12345 == asc->GetBpsRange(device));

    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    EXPECT_EQ(true, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));

    asc->ASCToDftCacheTime(device, NL_SLE_ASC_CREATED);
    AscStreamInfo streamInfo {};
    streamInfo.pointType = NLSTK_ACTM_SINK_POINT;
    asc->SaveStreamInfo(device, streamInfo);
    streamInfo.pointType = NLSTK_ACTM_SOURCE_POINT;
    asc->SaveStreamInfo(device, streamInfo);
    asc->GetStreamInfo(device, NLSTK_ACTM_SINK_POINT);
    asc->GetStreamInfo(device, NLSTK_ACTM_SOURCE_POINT);
    EXPECT_EQ(true, asc->IsStreamIdValid(device, NLSTK_ACTM_SINK_POINT));
    EXPECT_EQ(true, asc->IsStreamIdValid(device, NLSTK_ACTM_SOURCE_POINT));

    asc->SetNeedDisconnect(device, true);
    EXPECT_EQ(true, asc->IsNeedDisconnect(device));

    asc->SetSyncFlag(device, true);
    EXPECT_EQ(true, asc->IsSync(device));

    asc->SetConnRptDelayingFlag(device, true);
    EXPECT_EQ(true, asc->IsConnRptDelaying(device));
    HILOGI("StopPlaying_002 end");
}

/**
 * @tc.name: ReleaseStream_001
 * @tc.desc: ReleaseStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ReleaseStream_001, TestSize.Level1)
{
    HILOGI("ReleaseStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    RawAddress device2 = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device2);
    EXPECT_EQ(true, asc->IsConnectedMemberExist(device));
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(device2, NL_SLE_ASC_STARTED);
    EXPECT_EQ(true, asc->IsStartMemberExist(device));
    EXPECT_EQ(true, asc->IsConnected(device));
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->ReleaseStream(device, AUDIO_STREAM_MUSIC, NL_SLE_QOS_1, NL_SLE_ASC_STOPPING);
    EXPECT_EQ(true, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetReconfigStream(device));
    HILOGI("ReleaseStream_001 end");
}

/**
 * @tc.name: DeviceReprotDelayCheck_001
 * @tc.desc: DeviceReprotDelayCheck
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeviceReprotDelayCheck_001, TestSize.Level1)
{
    HILOGI("DeviceReprotDelayCheck_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);

    asc->DoDeviceConnectedReprot(device);
    asc->DeviceReprotDelayCheck(device);
    RawAddress coSetDevice;
    asc->SyncWithCoSetDevice(device, coSetDevice, AUDIO_STREAM_MUSIC);
    asc->ChangeBpsRange();
    asc->RegisterListener();
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetReconfigStream(device));
    HILOGI("DeviceReprotDelayCheck_001 end");
}

/**
 * @tc.name: DeviceReprotDelayCheck_002
 * @tc.desc: DeviceReprotDelayCheck
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeviceReprotDelayCheck_002, TestSize.Level1)
{
    HILOGI("DeviceReprotDelayCheck_002 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->activeSinkDevice_ = device;
    asc->DeviceReprotDelayCheck(device);
    asc->SetConnRptDelayingFlag(coDevice, true);
    asc->DeviceReprotDelayCheck(device);
    asc->SetConnRptDelayingFlag(coDevice, false);
    asc->DeviceReprotDelayCheck(device);
    HILOGI("DeviceReprotDelayCheck_002 end");
}

/**
 * @tc.name: DeviceReprotDelayCheck_003
 * @tc.desc: 合作集对端未连接且已学为单耳佩戴，直接上报不启动延迟定时器
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeviceReprotDelayCheck_003, TestSize.Level1)
{
    HILOGI("DeviceReprotDelayCheck_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);

    // 合作集双成员、对端未连接，单耳模式命中：直接上报，不进入 2s 延迟等待
    SetMockCdsmCoMemberEnabled(true);
    SetMockTwsSingleEarMode(true);
    asc->DeviceReprotDelayCheck(device);
    EXPECT_EQ(false, asc->IsConnRptDelaying(device));
    // 直接上报后发起建流，状态推进到流创建中
    EXPECT_EQ(NL_SLE_ASC_CREATING, asc->GetASCStatus(device));

    // 负向对照：关掉单耳标志应进入延迟，证明上面的直接上报确实来自单耳分支
    SetMockTwsSingleEarMode(false);
    asc->DeviceReprotDelayCheck(device);
    EXPECT_EQ(true, asc->IsConnRptDelaying(device));

    // 停掉 2s 延迟定时器并清理标志，避免超时回调影响后续用例
    asc->StopConnRptDelayTimer(device);
    asc->SetConnRptDelayingFlag(device, false);
    SetMockCdsmCoMemberEnabled(false);
    delete asc;
    HILOGI("DeviceReprotDelayCheck_003 end");
}

/**
 * @tc.name: DeviceReprotDelayCheck_004
 * @tc.desc: 合作集对端未连接且非单耳模式，启动 2s 延迟定时器等待对端
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeviceReprotDelayCheck_004, TestSize.Level1)
{
    HILOGI("DeviceReprotDelayCheck_004 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);

    // 合作集双成员、对端未连接，非单耳模式：启动 2s 延迟等待，暂不上报
    SetMockCdsmCoMemberEnabled(true);
    SetMockTwsSingleEarMode(false);
    asc->DeviceReprotDelayCheck(device);
    EXPECT_EQ(true, asc->IsConnRptDelaying(device));
    // 未上报，状态停留在 STARTED
    EXPECT_EQ(NL_SLE_ASC_STARTED, asc->GetASCStatus(device));

    // 停掉 2s 延迟定时器，避免超时回调影响后续用例
    asc->StopConnRptDelayTimer(device);
    asc->SetConnRptDelayingFlag(device, false);
    SetMockCdsmCoMemberEnabled(false);
    delete asc;
    HILOGI("DeviceReprotDelayCheck_004 end");
}

/**
 * @tc.name: CbkGetProperty_001
 * @tc.desc: CbkGetProperty
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkGetProperty_001, TestSize.Level1)
{
    HILOGI("CbkGetProperty_001 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTING);
    asc->CbkGetProperty(device, properties);
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetReconfigStream(device));
    HILOGI("CbkGetProperty_001 end");
}

/**
 * @tc.name: CbkGetProperty_002
 * @tc.desc: CbkGetProperty
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkGetProperty_002, TestSize.Level1)
{
    HILOGI("CbkGetProperty_002 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc->CbkGetProperty(device, properties);
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetProcessingStreamType(device));
    EXPECT_EQ(false, AUDIO_STREAM_MUSIC == asc->GetReconfigStream(device));
    HILOGI("CbkGetProperty_002 end");
}

/**
 * @tc.name: CreateStream_001
 * @tc.desc: CreateStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CreateStream_001, TestSize.Level1)
{
    HILOGI("CreateStream_001 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->CreateStream(device);
    EXPECT_EQ(true, NL_SLE_ASC_CREATING == asc->GetASCStatus(device));
    HILOGI("CreateStream_001 end");
}

/**
 * @tc.name: ProcStartBuff_001
 * @tc.desc: ProcStartBuff
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcStartBuff_001, TestSize.Level1)
{
    HILOGI("ProcStartBuff_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    std::queue<AudioStreamType>& startBuff = asc->GetStartBuff(device);
    startBuff.push(AUDIO_STREAM_MUSIC);
    bool isGoOn = false;
    asc->ProcStartBuff(device, NL_SLE_ASC_STARTED, isGoOn);
    asc->ProcAllMemberStartBuff(device);
    asc->SetStopDelayingFlag(device, true);
    asc->SetStopDelayingFlag(coDevice, true);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->CheckAndSetStopDelayingFlag(device);
    asc->SetStopDelayingFlag(device, true);
    asc->SetStopDelayingFlag(coDevice, true);
    asc->SetASCStatus(device, NL_SLE_ASC_RELEASED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_RELEASED);
    asc->CheckAndSetStopDelayingFlag(device);
    HILOGI("ProcStartBuff_001 end");
}

/**
 * @tc.name: ProcStartBuff_002
 * @tc.desc: ProcStartBuff
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcStartBuff_002, TestSize.Level1)
{
    HILOGI("ProcStartBuff_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    std::queue<AudioStreamType>& startBuff = asc->GetStartBuff(device);
    startBuff.push(AUDIO_STREAM_MUSIC);
    bool isGoOn = false;
    asc->ProcBuff(device, NL_SLE_ASC_RELEASED);
    asc->ProcStartBuff(device, NL_SLE_ASC_RELEASED, isGoOn);
    EXPECT_EQ(false, NL_SLE_ASC_STARTED == asc->GetASCStatus(device));
    HILOGI("ProcStartBuff_002 end");
}

/**
 * @tc.name: ProcStopBuff_001
 * @tc.desc: ProcStopBuff
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcStopBuff_001, TestSize.Level1)
{
    HILOGI("ProcStopBuff_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    std::queue<AudioStreamType>& stopBuff = asc->GetStopBuff(device);
    stopBuff.push(AUDIO_STREAM_MUSIC);
    asc->ProcStopBuff(device, NL_SLE_ASC_STARTED);
    EXPECT_EQ(false, NL_SLE_ASC_STARTED == asc->GetASCStatus(device));
    HILOGI("ProcStopBuff_001 end");
}

/**
 * @tc.name: ProcStopBuff_002
 * @tc.desc: ProcStopBuff
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcStopBuff_002, TestSize.Level1)
{
    HILOGI("ProcStopBuff_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    std::queue<AudioStreamType>& stopBuff = asc->GetStopBuff(device);
    stopBuff.push(AUDIO_STREAM_MUSIC);
    asc->ProcStopBuff(device, NL_SLE_ASC_RELEASED);
    EXPECT_EQ(false, NL_SLE_ASC_STARTED == asc->GetASCStatus(device));
    HILOGI("ProcStopBuff_002 end");
}

/**
 * @tc.name: CbkCreateStream_001
 * @tc.desc: CbkCreateStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkCreateStream_001, TestSize.Level1)
{
    HILOGI("CbkCreateStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscStreamInfo streamInfo {};
    streamInfo.streamId = 1;
    streamInfo.pointType = NLSTK_ACTM_SINK_POINT;
    asc->CbkCreateStream(device, 0, streamInfo);
    streamInfo.streamId = 2;
    streamInfo.pointType = NLSTK_ACTM_ALL_POINT;
    asc->CbkCreateStream(device, 0, streamInfo);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkCreateStream_001 end");
}

/**
 * @tc.name: CbkConfigStream_001
 * @tc.desc: CbkConfigStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkConfigStream_001, TestSize.Level1)
{
    HILOGI("CbkConfigStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONFIG_SUBRATE_CHANGED);
    asc->CbkConfigStream(device, 0);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkConfigStream_001 end");
}

/**
 * @tc.name: CbkReadPropFail_001
 * @tc.desc: CbkReadPropFail
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkReadPropFail_001, TestSize.Level1)
{
    HILOGI("CbkReadPropFail_001 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTING);
    asc->CbkReadPropFail(device, 0);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    asc->CbkReadPropFail(device, 0); // CbkReadPropFail会执行到异常分支，ReportConnectStateChanged会重新SetASCStatus
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkReadPropFail_001 end");
}

/**
 * @tc.name: ProcWhenIOBCreated_001
 * @tc.desc: ProcWhenIOBCreated
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcWhenIOBCreated_001, TestSize.Level1)
{
    HILOGI("ProcWhenIOBCreated_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTING);
    AscQosmInfo qosmInfo {};
    asc->ProcWhenIOBCreated(device, qosmInfo);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    asc->SetQosmInfoUpdateFlag(device, true);
    AscQosmInfo info {};
    asc->GetStreamQosmInfo(device, info);
    EXPECT_EQ(true, asc->IsQosmInfoUpdated(device));
    HILOGI("ProcWhenIOBCreated_001 end");
}

/**
 * @tc.name: CbkOpenStream_001
 * @tc.desc: CbkOpenStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkOpenStream_001, TestSize.Level1)
{
    HILOGI("CbkOpenStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_OPENING);
    asc->CbkOpenStream(device, 0, qosmInfo);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkOpenStream_001 end");
}

/**
 * @tc.name: CbkOpenStream_002
 * @tc.desc: CbkOpenStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkOpenStream_002, TestSize.Level1)
{
    HILOGI("CbkOpenStream_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->CbkOpenStream(device, 0, qosmInfo);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkOpenStream_002 end");
}

/**
 * @tc.name: CbkOpenStream_003
 * @tc.desc: CbkOpenStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkOpenStream_003, TestSize.Level1)
{
    HILOGI("CbkOpenStream_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_OPENING);
    asc->CbkOpenStream(device, 1, qosmInfo);
    EXPECT_EQ(true, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    asc->SetDeviceRole(device);
    HILOGI("CbkOpenStream_003 end");
}

/**
 * @tc.name: SetDeviceRole_001
 * @tc.desc: SetDeviceRole
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetDeviceRole_001, TestSize.Level1)
{
    HILOGI("SetDeviceRole_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress device1 = RawAddress(INVALID_MAC_ADDRESS);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetDeviceRole(device);
    asc->SetDeviceRole(device1);
    HILOGI("SetDeviceRole_001 end");
}

/**
 * @tc.name: ProcSpatialIfNeed_001
 * @tc.desc: ProcSpatialIfNeed
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcSpatialIfNeed_001, TestSize.Level1)
{
    HILOGI("ProcSpatialIfNeed_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    asc->ProcSpatialIfNeed(device, AUDIO_STREAM_MUSIC);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_4);
    asc->ProcSpatialIfNeed(device, AUDIO_STREAM_MUSIC);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_8);
    asc->ProcSpatialIfNeed(device, AUDIO_STREAM_MUSIC);
    HILOGI("ProcSpatialIfNeed_001 end");
}

/**
 * @tc.name: CbkStartStream_001
 * @tc.desc: CbkStartStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkStartStream_001, TestSize.Level1)
{
    HILOGI("CbkStartStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->CbkStartStream(device, 1, qosmInfo);
    EXPECT_EQ(true, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkStartStream_001 end");
}

/**
 * @tc.name: CbkStartStream_002
 * @tc.desc: CbkStartStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkStartStream_002, TestSize.Level1)
{
    HILOGI("CbkStartStream_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->CbkStartStream(device, 0, qosmInfo);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkStartStream_002 end");
}

/**
 * @tc.name: CbkStartStream_003
 * @tc.desc: CbkStartStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkStartStream_003, TestSize.Level1)
{
    HILOGI("CbkStartStream_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_CONFIG_SUBRATE_CHANGED);
    asc->CbkStartStream(device, 0, qosmInfo);
    asc->SetASCStatus(device, NL_SLE_ASC_RECONFIG_SUBRATE_CHANGED);
    asc->CbkStartStream(device, 0, qosmInfo);
    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(coSetDevice);
    asc->SetSyncFlag(device, true);
    RawAddress reportAddr = asc->GetReportAddr(device);
    asc->SetStopDelayingFlag(reportAddr, true);
    asc->SetNeedDisconnect(device, true);
    asc->CbkStartStream(device, 0, qosmInfo);
    HILOGI("CbkStartStream_003 end");
}

/**
 * @tc.name: ClearWhenDisconnect_001
 * @tc.desc: ClearWhenDisconnect
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ClearWhenDisconnect_001, TestSize.Level1)
{
    HILOGI("ClearWhenDisconnect_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->ClearWhenDisconnect(device);
    EXPECT_EQ(true, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("ClearWhenDisconnect_001 end");
}

/**
 * @tc.name: StartStartPlayingTimer_001
 * @tc.desc: StartStartPlayingTimer
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartStartPlayingTimer_001, TestSize.Level1)
{
    HILOGI("StartStartPlayingTimer_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->EnableStartPlayingTimer(device);
    asc->DisableStartPlayingTimer(device);
    asc->activeSinkDevice_ = device;
    asc->StartPlayingTimeout(device);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("StartStartPlayingTimer_001 end");
}

/**
 * @tc.name: StartStopPlayingTimer_001
 * @tc.desc: StartStopPlayingTimer
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartStopPlayingTimer_001, TestSize.Level1)
{
    HILOGI("StartStopPlayingTimer_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->EnableStopPlayingTimer(device);
    asc->DisableStopPlayingTimer(device);
    asc->activeSinkDevice_ = device;
    asc->StopPlayingTimeout();
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("StartStopPlayingTimer_001 end");
}

/**
 * @tc.name: StartStopDelayTimer_001
 * @tc.desc: StartStopDelayTimer
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartStopDelayTimer_001, TestSize.Level1)
{
    HILOGI("StartStopDelayTimer_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->EnableStopDelayTimer(device);
    asc->DisableStopDelayTimer(device);
    asc->StopDelayTimeout();
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    asc->formerSinkDevice_ = device;
    asc->SetStopDelayingFlag(device, true);
    asc->ProcessStopDelayTimeOutEvent(event);
    asc->SetStopDelayingFlag(device, false);
    asc->ProcessStopDelayTimeOutEvent(event);
    asc->ExcuteDelayStop(device);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("StartStopDelayTimer_001 end");
}

/**
 * @tc.name: StartConnRptDelayTimer_001
 * @tc.desc: StartConnRptDelayTimer
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartConnRptDelayTimer_001, TestSize.Level1)
{
    HILOGI("StartConnRptDelayTimer_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    AscQosmInfo qosmInfo {};
    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    asc->StartConnRptDelayTimer(device);
    asc->StopConnRptDelayTimer(device);
    asc->ConnRptDelayTimeout();
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    asc->SetConnRptDelayingFlag(device, true);
    asc->ProcessConnRptDelayTimeOutEvent(event);
    asc->SetConnRptDelayingFlag(device, false);
    asc->ProcessConnRptDelayTimeOutEvent(event);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("StartConnRptDelayTimer_001 end");
}

/**
 * @tc.name: CbkReconfigStopping_001
 * @tc.desc: CbkReconfigStopping
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkReconfigStopping_001, TestSize.Level1)
{
    HILOGI("CbkReconfigStopping_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_STARTING);
    EXPECT_EQ(true, asc->IsInStartProcess(NL_SLE_ASC_STARTING));
    EXPECT_EQ(true, asc->IsInConnectedState(NL_SLE_ASC_STARTING));
    asc->CbkReconfigStopping(device, 1, AUDIO_STREAM_MUSIC);
    asc->CbkReconfigStopping(device, NL_NO_ERROR, AUDIO_STREAM_MUSIC);
    HILOGI("CbkReconfigStopping_001 end");
}

/**
 * @tc.name: CbkReleaseStream_001
 * @tc.desc: CbkReleaseStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkReleaseStream_001, TestSize.Level1)
{
    HILOGI("CbkReleaseStream_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->CbkReleaseStream(device, 0, 1);
    HILOGI("CbkReleaseStream_001 end");
}

/**
 * @tc.name: CbkReleaseStream_002
 * @tc.desc: CbkReleaseStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkReleaseStream_002, TestSize.Level1)
{
    HILOGI("CbkReleaseStream_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->CbkReleaseStream(device, 1, 1);
    EXPECT_EQ(true, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkReleaseStream_002 end");
}

/**
 * @tc.name: CbkReleaseStream_003
 * @tc.desc: CbkReleaseStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkReleaseStream_003, TestSize.Level1)
{
    HILOGI("CbkReleaseStream_003 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RECONFIG_STOPPING);
    asc->CbkReleaseStream(device, 0, 1);
    asc->SetNeedDisconnect(device, true);
    asc->CbkReleaseStream(device, 0, 1);
    HILOGI("CbkReleaseStream_003 end");
}

/**
 * @tc.name: CbkDisconnect_001
 * @tc.desc: CbkDisconnect
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkDisconnect_001, TestSize.Level1)
{
    HILOGI("CbkDisconnect_001 enter");
    ASCService *asc = ASCService::GetService();
    asc->RegisterObserver(g_ascServiceObserver_);
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->CbkDisconnect(device, 0);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("CbkDisconnect_001 end");
}

/**
 * @tc.name: ProcessChangeBitrateEvent_001
 * @tc.desc: ProcessChangeBitrateEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessChangeBitrateEvent_001, TestSize.Level1)
{
    HILOGI("ProcessChangeBitrateEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    ASCMessage event {};
    asc->ProcessChangeBitrateEvent(event);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("ProcessChangeBitrateEvent_001 end");
}

/**
 * @tc.name: AudioControl_001
 * @tc.desc: AudioControl
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, AudioControl_001, TestSize.Level1)
{
    HILOGI("AudioControl_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->AudioControl(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_START);
    asc->AudioControl(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_STOP);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("AudioControl_001 end");
}

/**
 * @tc.name: ProcessSendPlayOrPauseEvent_001
 * @tc.desc: ProcessSendPlayOrPauseEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessSendPlayOrPauseEvent_001, TestSize.Level1)
{
    HILOGI("ProcessSendPlayOrPauseEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    asc->SendPlayOrPauseByWearDetection(device, 1);
    asc->SendEventByWearDetection(device, 1);
    asc->ProcessSendPlayOrPauseEvent(event);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("ProcessSendPlayOrPauseEvent_001 end");
}

/**
 * @tc.name: ProcessStartPlayingEvent_001
 * @tc.desc: ProcessStartPlayingEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessStartPlayingEvent_001, TestSize.Level1)
{
    HILOGI("ProcessStartPlayingEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);


    ASCMessage event {};
    event.dev_ = device.GetAddress();
    asc->SetStopDelayingFlag(device, false);
    asc->SetStopDelayingFlag(coDevice, false);
    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_RELEASING);
    asc->ProcessStartPlayingEvent(event);
    asc->SetStopDelayingFlag(device, true);
    asc->SetStopDelayingFlag(coDevice, true);
    std::list<AudioStreamType>& startedStreamList1 = asc->GetStartedStreamList(device);
    startedStreamList1.emplace_back(AUDIO_STREAM_MUSIC);
    std::list<AudioStreamType>& startedStreamList2 = asc->GetStartedStreamList(coDevice);
    startedStreamList2.emplace_back(AUDIO_STREAM_MUSIC);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->ProcessStartPlayingEvent(event);
    asc->SetASCStatus(device, NL_SLE_ASC_RELEASED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_RELEASED);
    asc->ProcessStartPlayingEvent(event);
    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    asc->ProcessStartPlayingEvent(event);
    HILOGI("ProcessStartPlayingEvent_001 end");
}

/**
 * @tc.name: ProcessStopPlayingEvent_001
 * @tc.desc: ProcessStopPlayingEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessStopPlayingEvent_001, TestSize.Level1)
{
    HILOGI("ProcessStopPlayingEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    asc->ProcessStopPlayingEvent(event);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    asc->ProcessStopPlayingEvent(event);
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    asc->ProcessStopPlayingEvent(event);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->ProcessStopPlayingEvent(event);
    asc->SetASCStatus(device, NL_SLE_ASC_STOPPED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STOPPED);
    asc->ProcessStopPlayingEvent(event);
    asc->SetASCStatus(device, NL_SLE_ASC_RECONFIGED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_RECONFIGED);
    asc->ProcessStopPlayingEvent(event);
    HILOGI("ProcessStopPlayingEvent_001 end");
}

/**
 * @tc.name: SetActiveSinkDevice_001
 * @tc.desc: SetActiveSinkDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetActiveSinkDevice_001, TestSize.Level1)
{
    HILOGI("SetActiveSinkDevice_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SetActiveSinkDevice(static_cast<NearlinkRawAddress>(device), 123);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    HILOGI("SetActiveSinkDevice_001 end");
}

/**
 * @tc.name: ProcessSetActiveSinkDeviceEvent_001
 * @tc.desc: ProcessSetActiveSinkDeviceEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessSetActiveSinkDeviceEvent_001, TestSize.Level1)
{
    HILOGI("ProcessSetActiveSinkDeviceEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    RawAddress device2 = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device2);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(device2, NL_SLE_ASC_STARTED);
    EXPECT_EQ(true, asc->IsStartMemberExist(device));
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SetStopDelayingFlag(device, true);
    EXPECT_EQ(true, asc->IsStopDelaying(device));
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.streamTypeBitMap_ = AUDIO_STREAM_NONE;
    asc->ProcessSetActiveSinkDeviceEvent(event);

    asc->SetStopDelayingFlag(device, false);
    EXPECT_EQ(false, asc->IsStopDelaying(device));
    EXPECT_EQ(true, asc->IsConnectedMemberExist(device));
    asc->activeSinkDevice_ = device2;
    asc->SetStopDelayingFlag(device2, true);
    EXPECT_EQ(true, asc->IsStopDelaying(device2));
    event.streamTypeBitMap_ = AUDIO_STREAM_MUSIC;
    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->formerPlayRecord_.addr = device;
    asc->formerSinkDevice_ = device;
    asc->ProcessSetActiveSinkDeviceEvent(event);
    HILOGI("ProcessSetActiveSinkDeviceEvent_001 end");
}

/**
 * @tc.name: ProcessUpdateDeviceRoleEvent_001
 * @tc.desc: ProcessUpdateDeviceRoleEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessUpdateDeviceRoleEvent_001, TestSize.Level1)
{
    HILOGI("ProcessUpdateDeviceRoleEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    EXPECT_EQ(true, asc->IsCoSetDeviceExist(device, coSetDevice));

    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.devRole_ = static_cast<uint8_t>(TwsRoleType::ROLE_TYPE_PRIMARY);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_1);
    asc->ProcessUpdateDeviceRoleEvent(event);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_2);
    asc->ProcessUpdateDeviceRoleEvent(event);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_4);
    asc->ProcessUpdateDeviceRoleEvent(event);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_3);
    asc->ProcessUpdateDeviceRoleEvent(event);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_5);
    asc->ProcessUpdateDeviceRoleEvent(event);
    event.devRole_ = static_cast<uint8_t>(TwsRoleType::ROLE_TYPE_SECONDARY);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_6);
    asc->ProcessUpdateDeviceRoleEvent(event);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_7);
    asc->ProcessUpdateDeviceRoleEvent(event);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_BUTT);
    asc->ProcessUpdateDeviceRoleEvent(event);
    asc->UpdateDeviceRole(device, 1);
    asc->SetASCStatus(device, NL_SLE_ASC_DISABLED);
    asc->ProcessUpdateDeviceRoleEvent(event);
    HILOGI("ProcessUpdateDeviceRoleEvent_001 end");
}

/**
 * @tc.name: ProcessEvent_001
 * @tc.desc: ProcessEvent ASC_UPDATE_VIRTUAL_DEVICE_EVT ASC_SUBRATE_CHANGE_REQ_EVT
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessEvent_001, TestSize.Level1)
{
    HILOGI("ProcessEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.whatM = ASC_UPDATE_VIRTUAL_DEVICE_EVT;
    asc->ProcessEvent(event);
    event.whatM = ASC_SUBRATE_CHANGE_REQ_EVT;
    asc->ProcessEvent(event);
    EXPECT_EQ(false, NL_SLE_ASC_CREATED == asc->GetASCStatus(device));
    EXPECT_EQ(true, 3 ==
        asc->GetDftUpdateVoiceStackReason(2));
    EXPECT_EQ(true, 0 == asc->GetDftUpdateVoiceStackReason(8));
    HILOGI("ProcessEvent_001 end");
}

/**
 * @tc.name: SleAudioDeviceActionChanged_001
 * @tc.desc: SleAudioDeviceActionChanged
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SleAudioDeviceActionChanged_001, TestSize.Level1)
{
    HILOGI("SleAudioDeviceActionChanged_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SleAudioDeviceActionChanged(NearlinkRawAddress(device), 0);
    std::vector<struct AudioStreamInfo> streamData;
    asc->SleAudioDeviceActionChanged(NearlinkRawAddress(device), streamData, 0);
    asc->callback_ = std::make_shared<ASCCallbackImplTestStub>();
    asc->SleAudioDeviceActionChanged(NearlinkRawAddress(device), streamData, 0);
    asc->SleAudioDeviceActionChanged(NearlinkRawAddress(device), 0);
    HILOGI("SleAudioDeviceActionChanged_001 end");
}

/**
 * @tc.name: ChangeIsoParamIfNeed_001
 * @tc.desc: ChangeIsoParamIfNeed
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChangeIsoParamIfNeed_001, TestSize.Level1)
{
    HILOGI("ChangeIsoParamIfNeed_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SetIsCallingFlag(true);
    EXPECT_EQ(true, asc->IsCalling());
    EXPECT_EQ(true, asc->IsCalling());
    EXPECT_EQ(false, asc->IsPlaying(device));

    asc->RegisterSpatialAudioListener();
    EXPECT_EQ(false, asc->IsSpatialAudioModeEnabled(device.GetAddress()));
    EXPECT_EQ(false, asc->IsSpatialAudioHeadTrackingEnabled(device.GetAddress()));
    asc->SetSpatialAudioModeEnabled(true);
    asc->SetSpatialAudioHeadTrackingEnabled(true);
    EXPECT_EQ(true, asc->IsSpatialAudioModeEnabled());
    EXPECT_EQ(true, asc->IsSpatialAudioHeadTrackingEnabled());
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_MUSIC);
    asc->ChangeIsoParamIfNeed();
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->ChangeIsoParamIfNeed();
    HILOGI("ChangeIsoParamIfNeed_001 end");
}

/**
 * @tc.name: SetIsCallingFlag_001
 * @tc.desc: ASCService::SetIsCallingFlag 只在通话状态变化时通知 CDSM 重新查询（去重且不丢变化）
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetIsCallingFlag_001, TestSize.Level1)
{
    HILOGI("SetIsCallingFlag_001 enter");
    ResetMockCdsmNotifyState();
    ASCService *asc = new ASCService();
    asc->SetIsCallingFlag(true);
    EXPECT_TRUE(asc->IsCalling());
    EXPECT_EQ(GetMockCdsmNotifyCount(), 1u);
    asc->SetIsCallingFlag(true);
    EXPECT_EQ(GetMockCdsmNotifyCount(), 1u);
    asc->SetIsCallingFlag(false);
    EXPECT_FALSE(asc->IsCalling());
    EXPECT_EQ(GetMockCdsmNotifyCount(), 2u);
    delete asc;
    ResetMockCdsmNotifyState();
    HILOGI("SetIsCallingFlag_001 end");
}

/**
 * @tc.name: RegisterAudioSceneListener_001
 * @tc.desc: RegisterAudioSceneListener
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, RegisterAudioSceneListener_001, TestSize.Level1)
{
    HILOGI("RegisterAudioSceneListener_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->RegisterAudioSceneListener();
    HILOGI("RegisterAudioSceneListener_001 end");
}

/**
 * @tc.name: OnAudioSceneChange_001
 * @tc.desc: OnAudioSceneChange
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnAudioSceneChange_001, TestSize.Level1)
{
    HILOGI("OnAudioSceneChange_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    std::shared_ptr<AudioSceneChangedListener> extAudioSceneListener = std::make_shared<AudioSceneChangedListener>();
    extAudioSceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_RINGING);
    extAudioSceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_PHONE_CALL);
    extAudioSceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_PHONE_CHAT);
    extAudioSceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_VOICE_RINGING);
    HILOGI("OnAudioSceneChange_001 end");
}

/**
 * @tc.name: ProcessAudioSceneChangeEvent_001
 * @tc.desc: ProcessAudioSceneChangeEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessAudioSceneChangeEvent_001, TestSize.Level1)
{
    HILOGI("ProcessAudioSceneChangeEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SetIsCallingFlag(false);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.isCalling_ = true;
    asc->ProcessAudioSceneChangeEvent(event);
    HILOGI("ProcessAudioSceneChangeEvent_001 end");
}

/**
 * @tc.name: SwitchAbsVolumeDevice_001
 * @tc.desc: SwitchAbsVolumeDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SwitchAbsVolumeDevice_001, TestSize.Level1)
{
    HILOGI("SwitchAbsVolumeDevice_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SetIsCallingFlag(false);
    asc->SwitchAbsVolumeDevice(device, true);
    HILOGI("SwitchAbsVolumeDevice_001 end");
}

/**
 * @tc.name: OpenVoiceAssistant_001
 * @tc.desc: OpenVoiceAssistant
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OpenVoiceAssistant_001, TestSize.Level1)
{
    HILOGI("OpenVoiceAssistant_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->OpenVoiceAssistant(device, AUDIO_STREAM_VOICE_ASSISTANT);
    asc->CloseVoiceAssistant(device, AUDIO_STREAM_VOICE_ASSISTANT);
    HILOGI("OpenVoiceAssistant_001 end");
}

/**
 * @tc.name: CloseVoiceAssistant_001
 * @tc.desc: Keep the calling flag in call-related audio scenes
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CloseVoiceAssistant_001, TestSize.Level1)
{
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    auto &audioManager = AudioStandard::AudioSystemClientPolicyManager::GetInstance();
    AudioStandard::AudioScene oldScene = audioManager.GetAudioScene();
    const AudioStandard::AudioScene callScenes[] = {
        AudioStandard::AudioScene::AUDIO_SCENE_RINGING,
        AudioStandard::AudioScene::AUDIO_SCENE_PHONE_CALL,
        AudioStandard::AudioScene::AUDIO_SCENE_PHONE_CHAT,
    };
    for (const auto &scene : callScenes) {
        EXPECT_EQ(0, audioManager.SetAudioScene(scene));
        EXPECT_EQ(scene, audioManager.GetAudioScene());
        asc->SetIsCallingFlag(true);
        asc->CloseVoiceAssistant(device, AUDIO_STREAM_VOICE_ASSISTANT);
        EXPECT_TRUE(asc->IsCalling());
    }

    // AUDIO_SCENE_VOICE_RINGING is intentionally excluded: the client-side SetAudioScene()
    // is normalized to AUDIO_SCENE_RINGING inside the audio policy service, so including it
    // would only duplicate the RINGING case above.
    EXPECT_EQ(0, audioManager.SetAudioScene(AudioStandard::AudioScene::AUDIO_SCENE_DEFAULT));
    asc->SetIsCallingFlag(true);
    asc->CloseVoiceAssistant(device, AUDIO_STREAM_VOICE_ASSISTANT);
    EXPECT_FALSE(asc->IsCalling());

    asc->SetIsCallingFlag(true);
    asc->CloseVoiceAssistant(device, AUDIO_STREAM_MUSIC);
    EXPECT_TRUE(asc->IsCalling());
    EXPECT_EQ(0, audioManager.SetAudioScene(oldScene));
    delete asc;
}

/**
 * @tc.name: CheckStreamIsNeedNotifyCcp_001
 * @tc.desc: CheckStreamIsNeedNotifyCcp
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CheckStreamIsNeedNotifyCcp_001, TestSize.Level1)
{
    HILOGI("CheckStreamIsNeedNotifyCcp_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->CheckStreamIsNeedNotifyCcp(device, AUDIO_STREAM_ALARM, NL_SLE_ASC_CONTROL_CMD_START);
    HILOGI("CheckStreamIsNeedNotifyCcp_001 end");
}

/**
 * @tc.name: CheckStreamIsNeedNotifyCcp_002
 * @tc.desc: CheckStreamIsNeedNotifyCcp
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CheckStreamIsNeedNotifyCcp_002, TestSize.Level1)
{
    HILOGI("CheckStreamIsNeedNotifyCcp_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->CheckStreamIsNeedNotifyCcp(device, AUDIO_STREAM_ALARM, NL_SLE_ASC_CONTROL_CMD_STOP);
    CcpService *ccp = new CcpService();
    asc->CheckStreamIsNeedNotifyCcp(device, AUDIO_STREAM_VOIP, NL_SLE_ASC_CONTROL_CMD_START);
    asc->CheckStreamIsNeedNotifyCcp(device, AUDIO_STREAM_VOIP, NL_SLE_ASC_CONTROL_CMD_STOP);
    HILOGI("CheckStreamIsNeedNotifyCcp_002 end");
}

/**
 * @tc.name: ProcessMcpInit_001
 * @tc.desc: ProcessMcpInit
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessMcpInit_001, TestSize.Level1)
{
    HILOGI("ProcessMcpInit_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->ProcessMcpInit(device);
    HILOGI("ProcessMcpInit_001 end");
}

/**
 * @tc.name: ProcessCcpInit_001
 * @tc.desc: ProcessCcpInit
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessCcpInit_001, TestSize.Level1)
{
    HILOGI("ProcessCcpInit_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->ProcessCcpInit(device);
    HILOGI("ProcessCcpInit_001 end");
}

/**
 * @tc.name: RegisterAudioPreferredOutPutDeviceChangeListener_001
 * @tc.desc: RegisterAudioPreferredOutPutDeviceChangeListener
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, RegisterAudioPreferredOutPutDeviceChangeListener_001, TestSize.Level1)
{
    HILOGI("RegisterAudioPreferredOutPutDeviceChangeListener_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->RegisterAudioPreferredOutPutDeviceChangeListener();
    HILOGI("RegisterAudioPreferredOutPutDeviceChangeListener_001 end");
}

/**
 * @tc.name: UnregisterAudioPreferredOutPutDeviceChangeListener_002
 * @tc.desc: UnregisterAudioPreferredOutPutDeviceChangeListener
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, UnregisterAudioPreferredOutPutDeviceChangeListener_002, TestSize.Level1)
{
    HILOGI("UnregisterAudioPreferredOutPutDeviceChangeListener_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->UnregisterAudioPreferredOutPutDeviceChangeListener();
    HILOGI("UnregisterAudioPreferredOutPutDeviceChangeListener_002 end");
}

/**
 * @tc.name: IsMusicActive_001
 * @tc.desc: IsMusicActive
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsMusicActive_001, TestSize.Level1)
{
    HILOGI("IsMusicActive_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    EXPECT_EQ(false, SleAudioFrameworkAdapter::GetInstance().IsMusicActive());
    HILOGI("IsMusicActive_001 end");
}

/**
 * @tc.name: IsAudioOutputToNlAudio_001
 * @tc.desc: IsAudioOutputToNlAudio
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsAudioOutputToNlAudio_001, TestSize.Level1)
{
    HILOGI("IsAudioOutputToNlAudio_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->IsAudioOutputToNlAudio();
    HILOGI("IsAudioOutputToNlAudio_001 end");
}

/**
 * @tc.name: SetCurrentDeviceMute_001
 * @tc.desc: SetCurrentDeviceMute
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetCurrentDeviceMute_001, TestSize.Level1)
{
    HILOGI("SetCurrentDeviceMute_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    ASCService *ascService =
        static_cast<ASCService*>(SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    // 必须这么赋值 asc->activeSinkDevice_ = device 这种赋值不成功, asc对象不同
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = device;
    }
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    asc->activeSinkDevice_ = device;
    asc->timerForRestoreVolumeIfPaused_ = std::make_shared<NearlinkTimer>([this]() -> void {});
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, asc->SetMusicMuteWhenAudioRelease());
    asc->SetCurrentDeviceMute();
    HILOGI("SetCurrentDeviceMute_001 test");
    RawAddress coDevice = RawAddress(coDeviceStr);
    // 必须这么赋值 asc->activeSinkDevice_ = device 这种赋值不成功, asc对象不同
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = coDevice;
        std::list<AudioStreamType>& startedList = ascService->GetStartedStreamList(coDevice);
        startedList.emplace_back(AUDIO_STREAM_MUSIC);
        startedList.emplace_back(AUDIO_STREAM_GUID);
    }
    int32_t uid = IPCSkeleton::GetCallingAppUid();
    AudioStandard::AudioVolumeClientManager::GetInstance().SetVolume(
        AudioStandard::AudioVolumeType::STREAM_MUSIC, 7, uid);
    asc->SetCurrentDeviceMute();
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TDD_DELAY_2000_MS));
    HILOGI("SetCurrentDeviceMute_001 end");
}

/**
 * @tc.name: SetMusicMuteWhenAudioRelease_001
 * @tc.desc: SetMusicMuteWhenAudioRelease
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetMusicMuteWhenAudioRelease_001, TestSize.Level1)
{
    HILOGI("SetMusicMuteWhenAudioRelease_001 enter");
    ASCService *asc = new ASCService();
    ASCService *ascService =
        static_cast<ASCService*>(SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = RawAddress(INVALID_MAC_ADDRESS);
    }
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, asc->SetMusicMuteWhenAudioRelease());

    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = RawAddress();
    }
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, asc->SetMusicMuteWhenAudioRelease());
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    // 必须这么赋值 asc->activeSinkDevice_ = device 这种赋值不成功, asc对象不同
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = device;
    }
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, asc->SetMusicMuteWhenAudioRelease());
    RawAddress coDevice = RawAddress(coDeviceStr);
    // 必须这么赋值 asc->activeSinkDevice_ = device 这种赋值不成功, asc对象不同
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = coDevice;
    }
    asc->AddConnectDevices(coDevice);
    int32_t uid = IPCSkeleton::GetCallingAppUid();
    AudioStandard::AudioVolumeClientManager::GetInstance().SetVolume(
        AudioStandard::AudioVolumeType::STREAM_MUSIC, 0, uid);
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, asc->SetMusicMuteWhenAudioRelease());
    AudioStandard::AudioVolumeClientManager::GetInstance().SetVolume(
        AudioStandard::AudioVolumeType::STREAM_MUSIC, 7, uid);

    // 设置为vendor设备(否则该用例会识别为三方耳机)
    SetMockVendorAudioDevice(coDeviceStr);
    EXPECT_EQ(NL_NO_ERROR, asc->SetMusicMuteWhenAudioRelease());
    HILOGI("SetMusicMuteWhenAudioRelease_001 end");
}

/**
 * @tc.name: SetMusicUnmute_001
 * @tc.desc: SetMusicUnmute
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetMusicUnmute_001, TestSize.Level1)
{
    HILOGI("SetMusicUnmute_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->SetMusicUnmute();
    HILOGI("SetMusicUnmute_001 end");
}

/**
 * @tc.name: AcbSubrateChanged_001
 * @tc.desc: AcbSubrateChanged
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, AcbSubrateChanged_001, TestSize.Level1)
{
    HILOGI("AcbSubrateChanged_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->AcbSubrateChanged(device, 6);
    HILOGI("AcbSubrateChanged_001 end");
}

/**
 * @tc.name: ProcessSubrateChangedEvent_001
 * @tc.desc: ProcessSubrateChangedEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessSubrateChangedEvent_001, TestSize.Level1)
{
    HILOGI("ProcessSubrateChangedEvent_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.subrate_ = NLSTK_DEFAULT_SUBRATE;
    asc->ProcessSubrateChangedEvent(event);
    HILOGI("ProcessSubrateChangedEvent_001 end");
}

/**
 * @tc.name: AcbSubrateChangeReq_001
 * @tc.desc: AcbSubrateChangeReq
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, AcbSubrateChangeReq_001, TestSize.Level1)
{
    HILOGI("AcbSubrateChangeReq_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    SleAcbSubrateParam subrateParam {};
    asc->AcbSubrateChangeReq(device, subrateParam);
    HILOGI("AcbSubrateChangeReq_001 end");
}

/**
 * @tc.name: ProcessSubrateChangeReq_001
 * @tc.desc: ProcessSubrateChangeReq
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessSubrateChangeReq_001, TestSize.Level1)
{
    HILOGI("ProcessSubrateChangeReq_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    SleAcbSubrateParam subrateParam {};
    event.subratePara_ = subrateParam;
    event.subratePara_.subrate = NLSTK_DEFAULT_SUBRATE - 1;
    asc->ProcessSubrateChangeReq(event);
    HILOGI("ProcessSubrateChangeReq_001 end");
}

/**
 * @tc.name: SetSubrate_001
 * @tc.desc: SetSubrate
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetSubrate_001, TestSize.Level1)
{
    HILOGI("SetSubrate_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    SleAcbSubrateParam subrateParam {};
    asc->SetSubrate(device, subrateParam);
    HILOGI("SetSubrate_001 end");
}

/**
 * @tc.name: SetAutoConnectDevice_001
 * @tc.desc: SetAutoConnectDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetAutoConnectDevice_001, TestSize.Level1)
{
    HILOGI("SetAutoConnectDevice_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    asc->SetAutoConnectDevice(device, true);
    HILOGI("SetAutoConnectDevice_001 end");
}

/**
 * @tc.name: SetAutoConnectDevice_002
 * @tc.desc: SetAutoConnectDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetAutoConnectDevice_002, TestSize.Level1)
{
    HILOGI("SetAutoConnectDevice_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    asc->SetAutoConnectDevice(device, false);
    HILOGI("SetAutoConnectDevice_002 end");
}

/**
 * @tc.name: GetBpsBitIndexByBps_001
 * @tc.desc: GetBpsBitIndexByBps
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetBpsBitIndexByBps_001, TestSize.Level1)
{
    HILOGI("GetBpsBitIndexByBps_001 enter");
    EXPECT_EQ(true, L2HC_BPS_S_48_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_48, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_64_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_64, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_96_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_96, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_128_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_128, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_240_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_240, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_320_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_320, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_480_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_480, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_750_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_750, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_960_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_960, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_1150_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_1150, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_2300_BIT == ASCUtils::GetBpsBitIndexByBps(BPS_2300, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(true, L2HC_BPS_S_64_BIT == ASCUtils::GetBpsBitIndexByBps(0, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    HILOGI("GetBpsBitIndexByBps_001 end");
}

/**
 * @tc.name: GetConnectDevices_001
 * @tc.desc: GetConnectDevices
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetConnectDevices_001, TestSize.Level1)
{
    HILOGI("GetConnectDevices_001 start");
    ASCService *asc = new ASCService();
    std::list<RawAddress> connectedDevices = asc->GetConnectDevices();
    EXPECT_EQ(0, connectedDevices.size());
    RawAddress device(coDeviceStr);
    asc->AddConnectDevices(device);
    connectedDevices = asc->GetConnectDevices();
    EXPECT_EQ(1, connectedDevices.size());
    HILOGI("GetConnectDevices_001 end");
}

/**
 * @tc.name: DisconnProcSetStatus_001
 * @tc.desc: DisconnProcSetStatus
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DisconnProcSetStatus_001, TestSize.Level1)
{
    HILOGI("DisconnProcSetStatus_001 start");
    RawAddress device(coDeviceStr);
    ASCState state = NL_SLE_ASC_DISCONNECTED;
    ASCService *asc = new ASCService();
    EXPECT_EQ(NL_NO_ERROR, asc->DisconnProcSetStatus(device, state));
    HILOGI("DisconnProcSetStatus_001 end");
}

/**
 * @tc.name: IsLeftEarDevice_001
 * @tc.desc: IsLeftEarDevice vendor device
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsLeftEarDevice_001, TestSize.Level1)
{
    HILOGI("IsLeftEarDevice_001 start");
    RawAddress targetAddr(INVALID_MAC_ADDRESS);
    RawAddress huaweiAddr(coDeviceStr);
    ASCService *asc = new ASCService();
    asc->AddConnectDevices(targetAddr);
    asc->AddConnectDevices(huaweiAddr);
    asc->IsLeftEarDevice(targetAddr);
    asc->IsLeftEarDevice(huaweiAddr);
    HILOGI("IsLeftEarDevice_001 end");
}

/**
 * @tc.name: IsRolePrimary_001
 * @tc.desc: IsRolePrimary vendor device
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsRolePrimary_001, TestSize.Level1)
{
    HILOGI("IsRolePrimary_001 start");
    RawAddress targetAddr(INVALID_MAC_ADDRESS);
    RawAddress huaweiAddr(coDeviceStr);
    ASCService *asc = new ASCService();
    asc->AddConnectDevices(targetAddr);
    asc->AddConnectDevices(huaweiAddr);
    asc->IsRolePrimary(targetAddr);
    asc->IsRolePrimary(huaweiAddr);
    HILOGI("IsRolePrimary_001 end");
}

/**
 * @tc.name: CreateCommLink_001
 * @tc.desc: CreateCommLink vendor device
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CreateCommLink_001, TestSize.Level1)
{
    HILOGI("CreateCommLink_001 start");
    RawAddress targetAddr(INVALID_MAC_ADDRESS);
    RawAddress huaweiAddr(coDeviceStr);
    AudioStreamType streamType = static_cast<AudioStreamType>(AUDIO_STREAM_GAME);
    ASCService *asc = new ASCService();
    asc->CreateCommLink(targetAddr, streamType);
    asc->CreateCommLink(huaweiAddr, streamType);
    HILOGI("CreateCommLink_001 end");
}

/**
 * @tc.name: DeregisterObserver_001
 * @tc.desc: DeregisterObserver vendor device
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeregisterObserver_001, TestSize.Level1)
{
    HILOGI("DeregisterObserver_001 start");
    ASCObserver observer{};
    ASCService *asc = new ASCService();
    asc->DeregisterObserver(observer);
    delete asc;
    HILOGI("DeregisterObserver_001 end");
}

/**
 * @tc.name: DeregisterApplication_001
 * @tc.desc: DeregisterApplication
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeregisterApplication_001, TestSize.Level1)
{
    HILOGI("DeregisterApplication_001 start");
    const std::shared_ptr<InterfaceASCCallback> callback = nullptr;
    ASCService *asc = new ASCService();
    asc->DeregisterApplication(callback);
    HILOGI("DeregisterApplication_001 end");
}

/**
 * @tc.name: UpdateSleVirtualDevice_001
 * @tc.desc: UpdateSleVirtualDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, UpdateSleVirtualDevice_001, TestSize.Level1)
{
    HILOGI("UpdateSleVirtualDevice_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(coDeviceStr);
    EXPECT_EQ(true, asc->UpdateSleVirtualDevice(0, device));
    HILOGI("UpdateSleVirtualDevice_001 end");
}

/**
 * @tc.name: SetSubrate_002
 * @tc.desc: SetSubrate
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetSubrate_002, TestSize.Level1)
{
    HILOGI("SetSubrate_002 start");
    ASCService *asc = new ASCService();
    RawAddress targetAddr(INVALID_MAC_ADDRESS);
    RawAddress huaweiAddr(coDeviceStr);
    SleAcbSubrateParam subrateParam {};
    subrateParam.onlySubrate = true;
    subrateParam.subrate = static_cast<NLSTK_SubrateType_E>(NLSTK_DEFAULT_SUBRATE);
    asc->SetSubrate(targetAddr, subrateParam);
    asc->SetSubrate(huaweiAddr, subrateParam);
    HILOGI("SetSubrate_002 end");
}

/**
 * @tc.name: StackEventCbk_001
 * @tc.desc: NLSTK_ActmEventCbk StackEventCbk
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StackEventCbk_001, TestSize.Level1)
{
    HILOGI("StackEventCbk_001 start");
    ASCService *asc = new ASCService();
    SLE_Addr_S addr = {.type = PUBLIC_ADDRESS, .addr = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    StackEventCbk(&addr, ASC_STACK_CBK_CFG_STREAM, NLSTK_ACTM_SUCCESS, NULL);
    NLSTK_ActmStreamInfo_S info {};
    StackEventCbk(&addr, ASC_STACK_CBK_READ_PROP_FAIL, NLSTK_ACTM_SUCCESS, &info);
    StackEventCbk(&addr, ASC_STACK_CBK_OPEN_STREAM, NLSTK_ACTM_SUCCESS, &info);
    StackEventCbk(&addr, ASC_STACK_CBK_START_STREAM, NLSTK_ACTM_SUCCESS, &info);
    StackEventCbk(&addr, ASC_STACK_CBK_STOP_STREAM, NLSTK_ACTM_SUCCESS, &info);
    StackEventCbk(&addr, ASC_STACK_CBK_RELEASE_STREAM, NLSTK_ACTM_SUCCESS, &info);
    StackEventCbk(&addr, ASC_STACK_CBK_DISCONNECT, NLSTK_ACTM_SUCCESS, &info);
    StackEventCbk(&addr, ASC_STACK_CBK_RELEASE_STREAM, NLSTK_ACTM_SUCCESS, &info);
    StackEventCbk(&addr, ASC_STACK_CBK_RELEASE_STREAM + 100, NLSTK_ACTM_SUCCESS, &info);
    delete asc;
    StackEventCbk(&addr, ASC_STACK_CBK_CREATE_STREAM, NLSTK_ACTM_SUCCESS, &info);
    asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    ASCMessage event(ASC_SPATIAL_AUDIO_EVT);
    event.dev_ = device.GetAddress();
    event.result_ = true;
    asc->PostEvent(event);
    event.result_ = false;
    asc->PostEvent(event);
    event.whatM = ASC_SPATIAL_AUDIO_HEAD_MOVE_EVT;
    asc->PostEvent(event);
    event.whatM = ASC_UPDATE_VIRTUAL_DEVICE_EVT;
    asc->PostEvent(event);
    asc->UpdateDeviceNature(device);
    event.whatM = ASC_UPDATE_NATURE_EVT;
    asc->PostEvent(event);
    RawAddress reportAddr = asc->GetReportAddr(device);
    asc->activeSinkDevice_ = reportAddr;
    asc->PostEvent(event);
    event.whatM = ASC_UPDATE_NATURE_EVT + 100;
    asc->ProcessAssistEvent(event);
    event.whatM = ASC_UPDATE_VIRTUAL_DEVICE_EVT;
    asc->ProcessAssistEvent(event);
    HILOGI("StackEventCbk_001 end");
}

/**
 * @tc.name: StackPropCbk_001
 * @tc.desc: NLSTK_ActmPropCbk StackPropCbk
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StackPropCbk_001, TestSize.Level1)
{
    HILOGI("StackPropCbk_001 start");
    ASCService *asc = new ASCService();
    SLE_Addr_S addr = {.type = PUBLIC_ADDRESS, .addr = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    NLSTK_ActmProp_S props;
    uint8_t pointNum = 1;
    StackPropCbk(&addr, pointNum, &props);
    delete asc;
    StackPropCbk(&addr, pointNum, &props);
    HILOGI("StackPropCbk_001 end");
}

/**
 * @tc.name: StackBitrateCbk_001
 * @tc.desc: StackBitrateCbk
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StackBitrateCbk_001, TestSize.Level1)
{
    HILOGI("StackBitrateCbk_001 start");
    ASCService *asc = new ASCService();
    NLSTK_ActmBitrateChange_S bitrate {};
    NLSTK_ActmBitrateChange_S *p = nullptr;
    StackBitrateCbk(&bitrate);
    StackBitrateCbk(p);
    delete asc;
    StackBitrateCbk(&bitrate);
    HILOGI("StackBitrateCbk_001 end");
}

/**
 * @tc.name: StackLocationChangeCbk_001
 * @tc.desc:  NLSTK_ActmLocationCbk StackLocationChangeCbk
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StackLocationChangeCbk_001, TestSize.Level1)
{
    HILOGI("StackLocationChangeCbk_001 start");
    ASCService *asc = new ASCService();
    SLE_Addr_S addrSle = {.type = PUBLIC_ADDRESS, .addr = {0x01, 0x01, 0x01, 0x01, 0x01, 0x01}};
    RawAddress device = RawAddress::ConvertToString(addrSle.addr);
    asc->AddConnectDevices(device);
    ASCMessage event(ASC_STACK_LOCATION_CBK_EVT);
    event.dev_ = device.GetAddress();
    event.isLeft_ = false;
    asc->ProcessStackLocationChangeCbk(event);
    StackLocationChangeCbk(&addrSle, true);
    StackLocationChangeCbk(&addrSle, false);
    StackLocationChangeCbk(&addrSle, false);
    HILOGI("StackLocationChangeCbk_001 end");
}

/**
 * @tc.name: IsCoSetDeviceStarted_001
 * @tc.desc: IsCoSetDeviceStarted
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsCoSetDeviceStarted_001, TestSize.Level1)
{
    HILOGI("IsCoSetDeviceStarted_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice;
    EXPECT_EQ(false, asc->IsCoSetDeviceStarted(device, coSetDevice));
    coSetDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    asc->SetASCStatus(coSetDevice, NL_SLE_ASC_STARTED);
    EXPECT_EQ(true, asc->IsCoSetDeviceStarted(device, coSetDevice));
    HILOGI("IsCoSetDeviceStarted_001 end");
}

/**
 * @tc.name: GetAscQosmInfo_001
 * @tc.desc: GetAscQosmInfo
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetAscQosmInfo_001, TestSize.Level1)
{
    HILOGI("GetAscQosmInfo_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    AscQosmInfo qosmInfo {};
    EXPECT_EQ(false, asc->GetAscQosmInfo(device, qosmInfo));
    asc->ProcWhenIOBCreated(device, qosmInfo);
    EXPECT_EQ(true, asc->GetAscQosmInfo(device, qosmInfo));
    HILOGI("GetAscQosmInfo_001 end");
}

/**
 * @tc.name: SyncWhenStartStream_001
 * @tc.desc: SyncWhenStartStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SyncWhenStartStream_001, TestSize.Level1)
{
    HILOGI("SyncWhenStartStream_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    EXPECT_EQ(true, asc->IsCoSetDeviceExist(device, coSetDevice));
    asc->SetASCStatus(coSetDevice, NL_SLE_ASC_CREATED);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SyncWhenStartStream(device, static_cast<AudioStreamType>(1));
    HILOGI("SyncWhenStartStream_001 end");
}

/**
 * @tc.name: ReconfigStream_001
 * @tc.desc: ReconfigStream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ReconfigStream_001, TestSize.Level1)
{
    HILOGI("ReconfigStream_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    AudioStreamType streamType = static_cast<AudioStreamType>(1);
    AudioStreamType streamTypeToReconfig = static_cast<AudioStreamType>(128);
    Qos cos = NL_SLE_QOS_1;
    asc->ReconfigStream(device, streamType, streamTypeToReconfig, cos);
    HILOGI("ReconfigStream_001 end");
}

/**
 * @tc.name: StopPlayingExcute_001
 * @tc.desc: StopPlayingExcute
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StopPlayingExcute_001, TestSize.Level1)
{
    HILOGI("StopPlayingExcute_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    AudioStreamType streamType = static_cast<AudioStreamType>(1);
    asc->StopPlayingExcute(device, streamType);
    HILOGI("StopPlayingExcute_001 end");
}

/**
 * @tc.name: GetAudioDeviceList_001
 * @tc.desc: GetAudioDeviceList
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetAudioDeviceList_001, TestSize.Level1)
{
    HILOGI("GetAudioDeviceList_001 start");
    ASCService *asc = new ASCService();
    std::vector<NearlinkRawAddress> devices;
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->GetAudioDeviceList(devices);
    HILOGI("GetAudioDeviceList_001 end");
}

/**
 * @tc.name: GetVirtualAudioDeviceList_001
 * @tc.desc: GetVirtualAudioDeviceList
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetVirtualAudioDeviceList_001, TestSize.Level1)
{
    HILOGI("GetVirtualAudioDeviceList_001 start");
    ASCService *asc = new ASCService();
    std::vector<NearlinkRawAddress> devices;
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->GetVirtualAudioDeviceList(devices);
    std::set<std::string> virtualAddrSet;
    asc->connectedVirtualDev_.Insert(deviceStr);
    asc->connectedVirtualDev_.Insert(coDeviceStr);
    asc->GetAllVirtualAudioAddr(virtualAddrSet);
    asc->GetVirtualAudioDeviceList(devices);
    HILOGI("GetVirtualAudioDeviceList_001 end");
}

/**
 * @tc.name: GetAudioDeviceCodecInfo_001
 * @tc.desc: GetAudioDeviceCodecInfo
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetAudioDeviceCodecInfo_001, TestSize.Level1)
{
    HILOGI("GetAudioDeviceCodecInfo_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    std::map<AudioStreamType, AudioStreamCodecInfo> info {};
    asc->GetAudioDeviceCodecInfo(static_cast<NearlinkRawAddress>(device), info);
    HILOGI("GetAudioDeviceCodecInfo_001 end");
}

/**
 * @tc.name: StopSink_001
 * @tc.desc: StopSink
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StopSink_001, TestSize.Level1)
{
    HILOGI("StopSink_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    asc->activeSinkDevice_ = device;
    asc->StopSink();
    HILOGI("StopSink_001 end");
}

/**
 * @tc.name: SetASCStartStreamChangeSubrateFlag_001
 * @tc.desc: SetASCStartStreamChangeSubrateFlag
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetASCStartStreamChangeSubrateFlag_001, TestSize.Level1)
{
    HILOGI("SetASCStartStreamChangeSubrateFlag_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStartStreamChangeSubrateFlag(device, true);
    asc->SetASCStartStreamChangeSubrateFlag(device, false);
    HILOGI("SetASCStartStreamChangeSubrateFlag_001 end");
}

/**
 * @tc.name: OnPreferredOutputDeviceUpdated_001
 * @tc.desc: OnPreferredOutputDeviceUpdated
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnPreferredOutputDeviceUpdated_001, TestSize.Level1)
{
    HILOGI("OnPreferredOutputDeviceUpdated_001 start");
    ASCService *asc = new ASCService();
    auto audioPreferredOutPutDeviceCallback_ =
        std::make_shared<ASCService::SleAudioPreferredOutPutDeviceChangeListener>();
    std::vector<std::shared_ptr<AudioStandard::AudioDeviceDescriptor>> deviceDescriptor;
    auto audioDeviceDescriptor = std::make_shared<AudioStandard::AudioDeviceDescriptor>();
    audioPreferredOutPutDeviceCallback_->OnPreferredOutputDeviceUpdated(deviceDescriptor);
    audioDeviceDescriptor->networkId_ = "test";
    audioDeviceDescriptor->deviceType_ = AudioStandard::DEVICE_TYPE_SPEAKER;
    deviceDescriptor.push_back(audioDeviceDescriptor);
    audioPreferredOutPutDeviceCallback_->OnPreferredOutputDeviceUpdated(deviceDescriptor);
    audioDeviceDescriptor->networkId_ = "LocalDevice";
    audioPreferredOutPutDeviceCallback_->outPutDeviceType_ == AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK;
    audioPreferredOutPutDeviceCallback_->OnPreferredOutputDeviceUpdated(deviceDescriptor);
    audioDeviceDescriptor->deviceType_ =  AudioStandard::DEVICE_TYPE_INVALID;
    audioPreferredOutPutDeviceCallback_->OnPreferredOutputDeviceUpdated(deviceDescriptor);
    HILOGI("OnPreferredOutputDeviceUpdated_001 end");
}

/**
 * @tc.name: OnSpatializationEnabledChangeForAnyDevice_001
 * @tc.desc: OnSpatializationEnabledChangeForAnyDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnSpatializationEnabledChangeForAnyDevice_001, TestSize.Level1)
{
    HILOGI("OnSpatializationEnabledChangeForAnyDevice_001 start");
    ASCService *asc = new ASCService();
    ASCService *ascService =
        static_cast<ASCService*>(SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    auto callback_ = std::make_shared<ASCService::SleSpatialAudioModeChangeListener>();
    auto audioDeviceDescriptor = std::make_shared<AudioStandard::AudioDeviceDescriptor>();
    audioDeviceDescriptor->networkId_ = "test";
    audioDeviceDescriptor->deviceType_ = AudioStandard::DEVICE_TYPE_SPEAKER;
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    audioDeviceDescriptor->macAddress_ = device.GetAddress();
    // 必须这么赋值 asc->activeSinkDevice_ = device 这种赋值不成功, asc对象不同
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = device;
    }
    asc->IsSpatialAudioModeEnabled(device.GetAddress());
    callback_->OnSpatializationEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    callback_->OnSpatializationEnabledChangeForAnyDevice(audioDeviceDescriptor, false);
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = coSetDevice;
    }
    audioDeviceDescriptor->macAddress_ = coSetDevice.GetAddress();
    asc->IsSpatialAudioModeEnabled(coSetDevice.GetAddress());
    callback_->OnSpatializationEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    callback_->OnSpatializationEnabledChangeForAnyDevice(audioDeviceDescriptor, false);
    audioDeviceDescriptor->macAddress_ = device.GetAddress();
    callback_->OnSpatializationEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    callback_->OnSpatializationEnabledChangeForAnyDevice(audioDeviceDescriptor, false);
    audioDeviceDescriptor = nullptr;
    callback_->OnSpatializationEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    HILOGI("OnSpatializationEnabledChangeForAnyDevice_001 end");
    // spatial 回调有异步收尾，等 50ms 错开 ffrt worker 退出窗口
    usleep(50000);
}

/**
 * @tc.name: OnHeadTrackingEnabledChangeForAnyDevice_001
 * @tc.desc: OnHeadTrackingEnabledChangeForAnyDevice
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnHeadTrackingEnabledChangeForAnyDevice_001, TestSize.Level1)
{
    HILOGI("OnHeadTrackingEnabledChangeForAnyDevice_001 start");
    ASCService *asc = new ASCService();
    ASCService *ascService =
        static_cast<ASCService*>(SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    auto callback_ = std::make_shared<ASCService::SleSpatialAudioHeadTrackingChangeListener>();
    auto audioDeviceDescriptor = std::make_shared<AudioStandard::AudioDeviceDescriptor>();
    audioDeviceDescriptor->networkId_ = "test";
    audioDeviceDescriptor->deviceType_ = AudioStandard::DEVICE_TYPE_SPEAKER;
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    audioDeviceDescriptor->macAddress_ = device.GetAddress();
    // 必须这么赋值 asc->activeSinkDevice_ = device 这种赋值不成功, asc对象不同
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = device;
    }
    asc->IsSpatialAudioHeadTrackingEnabled(device.GetAddress());
    callback_->OnHeadTrackingEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    callback_->OnHeadTrackingEnabledChangeForAnyDevice(audioDeviceDescriptor, false);
    if (ascService != nullptr) {
        ascService->activeSinkDevice_ = coSetDevice;
    }
    audioDeviceDescriptor->macAddress_ = coSetDevice.GetAddress();
    asc->IsSpatialAudioHeadTrackingEnabled(coSetDevice.GetAddress());
    callback_->OnHeadTrackingEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    callback_->OnHeadTrackingEnabledChangeForAnyDevice(audioDeviceDescriptor, false);
    audioDeviceDescriptor->macAddress_ = device.GetAddress();
    callback_->OnHeadTrackingEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    callback_->OnHeadTrackingEnabledChangeForAnyDevice(audioDeviceDescriptor, false);
    audioDeviceDescriptor = nullptr;
    callback_->OnHeadTrackingEnabledChangeForAnyDevice(audioDeviceDescriptor, true);
    HILOGI("OnHeadTrackingEnabledChangeForAnyDevice_001 end");
    // spatial 回调有异步收尾，等 50ms 错开 ffrt worker 退出窗口
    usleep(50000);
}

/**
 * @tc.name: UnregisterAudioPreferredOutPutDeviceChangeListener_001
 * @tc.desc: UnregisterAudioPreferredOutPutDeviceChangeListener
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, UnregisterAudioPreferredOutPutDeviceChangeListener_001, TestSize.Level1)
{
    HILOGI("UnregisterAudioPreferredOutPutDeviceChangeListener_001 start");
    ASCService *asc = new ASCService();
    asc->RegisterAudioPreferredOutPutDeviceChangeListener();
    asc->UnregisterAudioPreferredOutPutDeviceChangeListener();
    HILOGI("UnregisterAudioPreferredOutPutDeviceChangeListener_001 end");
}

/**
 * @tc.name: SerialManagerSubrate_001
 * @tc.desc: SerialManagerSubrate
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SerialManagerSubrate_001, TestSize.Level1)
{
    HILOGI("SerialManagerSubrate_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    bool needConfigStream = true;
    asc->SetASCStartStreamChangeSubrateFlag(device, true);
    asc->SerialManagerSubrate(needConfigStream, device, 0);
    HILOGI("SerialManagerSubrate_001 end");
}

/**
 * @tc.name: FillActmImgEncpParam_001
 * @tc.desc: FillActmImgEncpParam
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, FillActmImgEncpParam_001, TestSize.Level1)
{
    HILOGI("FillActmImgEncpParam_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    uint32_t testGroupId = 0x12345678;
    CdsmService *cdsmService = CdsmService::GetService();
    auto cdsmInfo = std::make_shared<CdsmInfo>(testGroupId, device.GetAddress());
    cdsmInfo->CdsmAddMemberInfo(device.GetAddress(), 1);
    cdsmInfo->CdsmAddMemberInfo(coSetDevice.GetAddress(), 1);
    cdsmService->cdsmList_.EnsureInsert(testGroupId, cdsmInfo);
    Qos cos = NL_SLE_QOS_6;
    NLSTK_ActmConfigParam_S cfgPara {};
    asc->FillActmImgEncpParam(device, cos, cfgPara);
    HILOGI("FillActmImgEncpParam_001 end");
}

/**
 * @tc.name: SelectCodecSampleRatePolicyInDualRec_001
 * @tc.desc: SelectCodecSampleRatePolicyInDualRec
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecSampleRatePolicyInDualRec_001, TestSize.Level1)
{
    HILOGI("SelectCodecSampleRatePolicyInDualRec_001 start");
    ASCService *asc = new ASCService();
    AscCodecIdKey codec = ASC_L2HC_CODEC;
    uint16_t peerSampleRate = ASC_SAMPLE_RATE_48KHZ;
    asc->SelectCodecSampleRatePolicyInDualRec(codec, peerSampleRate);
    peerSampleRate = ASC_SAMPLE_RATE_96KHZ;
    asc->SelectCodecSampleRatePolicyInDualRec(codec, peerSampleRate);
    HILOGI("SelectCodecSampleRatePolicyInDualRec_001 end");
}

/**
 * @tc.name: SelectCodecBitDepthPolicyInDualRec_001
 * @tc.desc: SelectCodecBitDepthPolicyInDualRec
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecBitDepthPolicyInDualRec_001, TestSize.Level1)
{
    HILOGI("SelectCodecBitDepthPolicyInDualRec_001 start");
    ASCService *asc = new ASCService();
    AscCodecIdKey codec = ASC_L2HC_CODEC;
    uint8_t inDepth = ASC_SAMPLE_DEPTH_24BIT;
    asc->SelectCodecBitDepthPolicyInDualRec(codec, inDepth);
    inDepth = ASC_SAMPLE_DEPTH_16BIT;
    asc->SelectCodecBitDepthPolicyInDualRec(codec, inDepth);
    HILOGI("SelectCodecBitDepthPolicyInDualRec_001 end");
}

/**
 * @tc.name: SelectCodecChannelPolicyInDualRec_001
 * @tc.desc: SelectCodecChannelPolicyInDualRec
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecChannelPolicyInDualRec_001, TestSize.Level1)
{
    HILOGI("SelectCodecChannelPolicyInDualRec_001 start");
    ASCService *asc = new ASCService();
    AscCodecIdKey codec = ASC_L2HC_CODEC;
    uint16_t peerChannel = ASC_CHANNEL_SINGLE;
    asc->SelectCodecChannelPolicyInDualRec(codec, peerChannel);
    peerChannel = 0;
    asc->SelectCodecChannelPolicyInDualRec(codec, peerChannel);
    HILOGI("SelectCodecChannelPolicyInDualRec_001 end");
}

/**
 * @tc.name: GetLocalCodecBitDepthCap_001
 * @tc.desc: GetLocalCodecBitDepthCap
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetLocalCodecBitDepthCap_001, TestSize.Level1)
{
    HILOGI("GetLocalCodecBitDepthCap_001 start");
    ASCService *asc = new ASCService();
    AscCodecIdKey codec {};
    EXPECT_EQ(0, asc->GetLocalCodecBitDepthCap(codec));
    codec = ASC_L2HC_5_0_CODEC;
    EXPECT_EQ(ASC_L2HC_5_0_BIT_DEPTH_CAP, asc->GetLocalCodecBitDepthCap(codec));
    codec = ASC_L2HC_4_0_CODEC;
    EXPECT_EQ(ASC_L2HC_4_0_BIT_DEPTH_CAP, asc->GetLocalCodecBitDepthCap(codec));
    codec = ASC_L2HC_CODEC;
    EXPECT_EQ(ASC_L2HC_BIT_DEPTH_CAP, asc->GetLocalCodecBitDepthCap(codec));
    codec = ASC_L2HC_VOICE_CODEC;
    EXPECT_EQ(ASC_L2HC_VOICE_BIT_DEPTH_CAP, asc->GetLocalCodecBitDepthCap(codec));
    HILOGI("GetLocalCodecBitDepthCap_001 end");
}

/**
 * @tc.name: GetLocalCodecChannelCap_001
 * @tc.desc: GetLocalCodecChannelCap
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetLocalCodecChannelCap_001, TestSize.Level1)
{
    HILOGI("GetLocalCodecChannelCap_001 start");
    ASCService *asc = new ASCService();
    AscCodecIdKey codec {};
    EXPECT_EQ(0, asc->GetLocalCodecChannelCap(codec));
    codec = ASC_L2HC_5_0_CODEC;
    EXPECT_EQ(ASC_L2HC_5_0_CHANNEL_CAP, asc->GetLocalCodecChannelCap(codec));
    codec = ASC_L2HC_4_0_CODEC;
    EXPECT_EQ(ASC_L2HC_4_0_CHANNEL_CAP, asc->GetLocalCodecChannelCap(codec));
    codec = ASC_L2HC_CODEC;
    EXPECT_EQ(ASC_L2HC_CHANNEL_CAP, asc->GetLocalCodecChannelCap(codec));
    codec = ASC_L2HC_VOICE_CODEC;
    EXPECT_EQ(ASC_L2HC_VOICE_CHANNEL_CAP, asc->GetLocalCodecChannelCap(codec));
    HILOGI("GetLocalCodecChannelCap_001 end");
}

/**
 * @tc.name: GetLocalCodecSampleRateCap_001
 * @tc.desc: GetLocalCodecSampleRateCap
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetLocalCodecSampleRateCap_001, TestSize.Level1)
{
    HILOGI("GetLocalCodecSampleRateCap_001 start");
    ASCService *asc = new ASCService();
    AscCodecIdKey codec {};
    EXPECT_EQ(0, asc->GetLocalCodecSampleRateCap(codec));
    codec = ASC_L2HC_5_0_CODEC;
    EXPECT_EQ(ASC_L2HC_5_0_SAMPLE_RATE_CAP, asc->GetLocalCodecSampleRateCap(codec));
    codec = ASC_L2HC_4_0_CODEC;
    EXPECT_EQ(ASC_L2HC_4_0_SAMPLE_RATE_CAP, asc->GetLocalCodecSampleRateCap(codec));
    codec = ASC_L2HC_CODEC;
    EXPECT_EQ(ASC_L2HC_SAMPLE_RATE_CAP, asc->GetLocalCodecSampleRateCap(codec));
    codec = ASC_L2HC_VOICE_CODEC;
    EXPECT_EQ(ASC_L2HC_VOICE_SAMPLE_RATE_CAP, asc->GetLocalCodecSampleRateCap(codec));
    HILOGI("GetLocalCodecSampleRateCap_001 end");
}

/**
 * @tc.name: GetDspL2hcVersion_001
 * @tc.desc: GetDspL2hcVersion
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetDspL2hcVersion_001, TestSize.Level1)
{
    HILOGI("GetDspL2hcVersion_001 start");
    ASCService *asc = new ASCService();
    AscQosmInfo info;
    (void)memset_s(&info, sizeof(AscQosmInfo), 0x0, sizeof(AscQosmInfo));
    EXPECT_EQ(DSP_L2HC_STD_VERSION, asc->GetDspL2hcVersion(info));
    // ASC_L2HC_CODEC
    info.codecId = ASC_L2HC_CODEC.codecId;
    info.companyId = ASC_L2HC_CODEC.companyId;
    info.vendorId = ASC_L2HC_CODEC.vendorId;
    info.version = ASC_L2HC_VERSION_STANDARD;
    EXPECT_EQ(DSP_L2HC_STD_VERSION, asc->GetDspL2hcVersion(info));
    // ASC_L2HC_5_0_CODEC
    info.codecId = ASC_L2HC_5_0_CODEC.codecId;
    info.companyId = ASC_L2HC_5_0_CODEC.companyId;
    info.vendorId = ASC_L2HC_5_0_CODEC.vendorId;
    info.version = ASC_L2HC_5_VERSION;
    EXPECT_EQ(DSP_L2HC_5_0_VERSION, asc->GetDspL2hcVersion(info));
    // ASC_L2HC_4_0_CODEC
    info.codecId = ASC_L2HC_4_0_CODEC.codecId;
    info.companyId = ASC_L2HC_4_0_CODEC.companyId;
    info.vendorId = ASC_L2HC_4_0_CODEC.vendorId;
    info.version = ASC_L2HC_4_0_HISI_VERSION;
    EXPECT_EQ(DSP_L2HC_4_0_VERSION, asc->GetDspL2hcVersion(info));
    // ASC_L2HC_VOICE_CODEC
    info.codecId = ASC_L2HC_VOICE_CODEC.codecId;
    info.companyId = ASC_L2HC_VOICE_CODEC.companyId;
    info.vendorId = ASC_L2HC_VOICE_CODEC.vendorId;
    info.version = ASC_L2HC_VERSION_STANDARD;
    EXPECT_EQ(DSP_L2HC_VOICE_VERSION, asc->GetDspL2hcVersion(info));
    HILOGI("GetDspL2hcVersion_001 end");
}

/**
 * @tc.name: SyncWhenConnect_001
 * @tc.desc: SyncWhenConnect
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SyncWhenConnect_001, TestSize.Level1)
{
    HILOGI("SyncWhenConnect_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    EXPECT_EQ(true, asc->IsCoSetDeviceExist(device, coSetDevice));
    std::list<AudioStreamType>& startedStreamList1 = asc->GetStartedStreamList(device);
    startedStreamList1.emplace_back(AUDIO_STREAM_MUSIC);
    std::list<AudioStreamType>& startedStreamList2 = asc->GetStartedStreamList(coSetDevice);
    startedStreamList2.emplace_back(AUDIO_STREAM_MUSIC);
    asc->SetStopDelayingFlag(device, false);
    EXPECT_EQ(false, asc->IsStopDelaying(device));
    asc->activeSinkDevice_ = device;
    asc->SetASCStatus(coSetDevice, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SyncWhenConnect(device);
    asc->SetStopDelayingFlag(asc->activeSinkDevice_, false);
    HILOGI("SyncWhenConnect_001 end");
}

/**
 * @tc.name: SyncWhenDisconnect_001
 * @tc.desc: SyncWhenDisconnect
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SyncWhenDisconnect_001, TestSize.Level1)
{
    HILOGI("SyncWhenDisconnect_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    EXPECT_EQ(true, asc->IsCoSetDeviceExist(device, coSetDevice));
    asc->SetSyncFlag(device, true);
    asc->SetASCStatus(coSetDevice, NL_SLE_ASC_CONNECTED);
    asc->SyncWhenDisconnect(device, NL_SLE_ASC_STARTED);
    HILOGI("SyncWhenDisconnect_001 end");
}

/**
 * @tc.name: ChangeBpsRange_001
 * @tc.desc: ChangeBpsRange
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChangeBpsRange_001, TestSize.Level1)
{
    HILOGI("ChangeBpsRange_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coSetDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coSetDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coSetDevice, NL_SLE_ASC_STARTED);
    asc->activeSinkDevice_ = device;
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_1);
    QosM::GetInstance().SetCos(coSetDevice, NL_SLE_QOS_1);
    asc->ChangeBpsRange();
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_3);
    QosM::GetInstance().SetCos(coSetDevice, NL_SLE_QOS_3);
    asc->SetBpsRange(device, 12345);
    asc->ChangeBpsRange();
    asc->SetBpsRange(device, 0);
    asc->ChangeBpsRange();
    HILOGI("ChangeBpsRange_001 end");
}

/**
 * @tc.name: SetStopDelayingFlag_001
 * @tc.desc: SetStopDelayingFlag
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetStopDelayingFlag_001, TestSize.Level1)
{
    HILOGI("SetStopDelayingFlag_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetStopDelayingFlag(device, true);
    HILOGI("SetStopDelayingFlag_001 end");
}

/**
 * @tc.name: IsStartingOrStopingMemberExist_001
 * @tc.desc: IsStartingOrStopingMemberExist
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsStartingOrStopingMemberExist_001, TestSize.Level1)
{
    HILOGI("IsStartingOrStopingMemberExist_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->IsStartingOrStopingMemberExist(device);
    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONFIGURING);
    asc->IsStartingOrStopingMemberExist(device);
    HILOGI("IsStartingOrStopingMemberExist_001 end");
}

/**
 * @tc.name: ProcessDisConnectEvent_001
 * @tc.desc: ProcessDisConnectEvent
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessDisConnectEvent_001, TestSize.Level1)
{
    HILOGI("ProcessDisConnectEvent_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->InitDisconnProcTable();
    asc->SetASCStatus(device, NL_SLE_ASC_BUTT);
    ASCMessage event(ASC_DISCONNECT_START_EVT);
    event.dev_ = device.GetAddress();
    asc->ProcessDisConnectEvent(event);
    asc->InitDisconnProcTable();
    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    asc->ProcessDisConnectEvent(event);
    HILOGI("ProcessDisConnectEvent_001 end");
}

/**
 * @tc.name: IsStartAtLowBps_001
 * @tc.desc: IsStartAtLowBps
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsStartAtLowBps_001, TestSize.Level1)
{
    HILOGI("IsStartAtLowBps_001 start");
    ASCService *asc = new ASCService();
    time_t timeStamp = time(nullptr);
    asc->formerPlayRecord_.timeStamp = timeStamp;
    asc->formerPlayRecord_.autoRateBpsBit = L2HC_BPS_S_160_BIT;
    asc->IsStartAtLowBps(asc->formerPlayRecord_, NL_SLE_QOS_1);
    HILOGI("IsStartAtLowBps_001 end");
}

/**
 * @tc.name: StartPlayingExcute_001
 * @tc.desc: StartPlayingExcute
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartPlayingExcute_001, TestSize.Level1)
{
    HILOGI("StartPlayingExcute_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AudioStreamType streamType = static_cast<AudioStreamType>(AUDIO_STREAM_GAME);
    AudioStreamType stopDelayingStreamType = static_cast<AudioStreamType>(AUDIO_STREAM_VOIP);
    asc->AddConnectDevices(device);
    asc->formerSinkDevice_ = device;
    asc->SetStopDelayingFlag(asc->formerSinkDevice_, true);
    EXPECT_EQ(NL_NO_ERROR, asc->StartPlaying(device, streamType, true));
    asc->StartPlayingExcute(device, streamType, true, stopDelayingStreamType);
    asc->SetStopDelayingFlag(asc->formerSinkDevice_, false);
    RawAddress reportAddr = asc->GetReportAddr(device);
    asc->SetStopDelayingFlag(reportAddr, true);
    asc->StartPlayingExcute(device, streamType, true, stopDelayingStreamType);
    HILOGI("StartPlayingExcute_001 end");
}

/**
 * @tc.name: SetAutoRateBps_001
 * @tc.desc: SetAutoRateBps
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetAutoRateBps_001, TestSize.Level1)
{
    HILOGI("SetAutoRateBps_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->SetAutoRateBps(device, 123);
    asc->formerPlayRecord_.addr = device;
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->SetAutoRateBps(device, 123);
    HILOGI("SetAutoRateBps_001 end");
}

/**
 * @tc.name: DelayStop_001
 * @tc.desc: DelayStop
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DelayStop_001, TestSize.Level1)
{
    HILOGI("DelayStop_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    AudioStreamType streamType = static_cast<AudioStreamType>(AUDIO_STREAM_GAME);
    asc->SetStopDelayingFlag(device, true);
    asc->SetStopDelayingFlag(coDevice, true);
    asc->DelayStop(device, streamType);
    asc->SetStopDelayingFlag(device, false);
    asc->SetStopDelayingFlag(coDevice, false);
    asc->DelayStop(device, streamType);
    HILOGI("DelayStop_001 end");
}

/**
 * @tc.name: SendPlayOrPauseIfNeed_001
 * @tc.desc: SendPlayOrPauseIfNeed
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SendPlayOrPauseIfNeed_001, TestSize.Level1)
{
    HILOGI("SendPlayOrPauseIfNeed_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->SendPlayOrPauseIfNeed(device);
    asc->playOrPauseDevice_.EnsureInsert(device.GetAddress(), 1);
    asc->SendPlayOrPauseIfNeed(device);
    asc->playOrPauseDevice_.EnsureInsert(device.GetAddress(), 0);
    asc->SendPlayOrPauseIfNeed(device);
    HILOGI("SendPlayOrPauseIfNeed_001 end");
}

/**
 * @tc.name: StopConnRptDelayTimer_001
 * @tc.desc: StopConnRptDelayTimer
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StopConnRptDelayTimer_001, TestSize.Level1)
{
    HILOGI("StopConnRptDelayTimer_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetConnRptDelayingFlag(device, false);
    asc->StopConnRptDelayTimer(device);
    asc->SetConnRptDelayingFlag(device, true);
    asc->connRptDelayTimer_[device.GetAddress()] = std::make_shared<NearlinkTimer>([this]() -> void {});
    asc->StopConnRptDelayTimer(device);
    asc->connRptDelayTimer_[device.GetAddress()] = nullptr;
    asc->SetConnRptDelayingFlag(device, true);
    asc->StopConnRptDelayTimer(device);
    HILOGI("StopConnRptDelayTimer_001 end");
}

/**
 * @tc.name: TransferProperty_001
 * @tc.desc: TransferProperty
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, TransferProperty_001, TestSize.Level1)
{
    HILOGI("TransferProperty_001 start");
    std::vector<AscProp> properties {};
    AscProp ascProp {};
    ascProp.ability.comm = 1;
    ascProp.ability.codecNum = 1;
    ascProp.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    ascProp.ability.codec[0].companyId = 3;
    ascProp.ability.codec[0].vendorId = 4;
    ascProp.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(ascProp);
    NLSTK_ActmProp_S pro {};
    pro.ability.codecNum = 1;
    pro.ability.comm = 1;
    NLSTK_ActmCodecParam_S codec {};
    codec.codecId = ASC_CODEC_ID_PCM;
    codec.companyId = ASC_COMPANY_ID_STANDARD;
    codec.vendorId = ASC_VENDOR_ID_STANDARD;
    pro.ability.codec = &codec;
    RawAddress device(deviceStr);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    uint8_t num = 1;
    ASCUtils::TransferProperty(device, num, &pro, properties);
    codec.codecId= ASC_CODEC_ID_PCM;
    ASCUtils::TransferProperty(device, num, &pro, properties);
    codec.codecId = ASC_CODEC_ID_L2HC;
    ASCUtils::TransferProperty(device, num, &pro, properties);
    codec.codecId = ASC_CODEC_ID_L2HC_PRI;
    ASCUtils::TransferProperty(device, num, &pro, properties);
    codec.codecId = ASC_CODEC_ID_L2HC_VOICE;
    ASCUtils::TransferProperty(device, num, &pro, properties);
    HILOGI("TransferProperty_001 end");
}

/**
 * @tc.name: IsStopImmediately_001
 * @tc.desc: IsStopImmediately
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsStopImmediately_001, TestSize.Level1)
{
    HILOGI("IsStopImmediately_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    QosM::GetInstance().IsAudioSceneCall();
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_1);
    QosM::GetInstance().IsStopImmediately(device, NL_SLE_QOS_NONE);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_1);
    QosM::GetInstance().IsStopImmediately(device, NL_SLE_QOS_1);
    QosM::GetInstance().SetCos(device, NL_SLE_QOS_5);
    QosM::GetInstance().IsStopImmediately(device, NL_SLE_QOS_NONE);
    HILOGI("IsStopImmediately_001 end");
}

/**
 * @tc.name: IsUpExist_001
 * @tc.desc: IsUpExist
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsUpExist_001, TestSize.Level1)
{
    HILOGI("IsUpExist_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    QosM::GetInstance().deviceQosmMap_.clear();
    EXPECT_EQ(false, QosM::GetInstance().IsUpExist(device));
    // 创建并插入map gosList为空
    DevQosmStru qosm {};
    qosm.cos = NL_SLE_QOS_NONE;
    QosM::GetInstance().deviceQosmMap_[device.GetAddress()] = qosm;
    EXPECT_EQ(false, QosM::GetInstance().IsUpExist(device));
    // 创建并插入map gosList不为空
    std::list<Qos> gosList;
    qosm.cos = NL_SLE_QOS_NONE;
    gosList.emplace_back(NL_SLE_QOS_1);
    qosm.gos = gosList;
    QosM::GetInstance().deviceQosmMap_[device.GetAddress()] = qosm;
    EXPECT_EQ(false, QosM::GetInstance().IsUpExist(device));
    // 创建并插入map gosList不为空
    qosm.cos = NL_SLE_QOS_NONE;
    gosList.emplace_back(NL_SLE_QOS_3);
    qosm.gos = gosList;
    QosM::GetInstance().deviceQosmMap_[device.GetAddress()] = qosm;
    EXPECT_EQ(true, QosM::GetInstance().IsUpExist(device));
    HILOGI("IsUpExist_001 end");
}

/**
 * @tc.name: IsSingleDownExist_001
 * @tc.desc: IsSingleDownExist
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsSingleDownExist_001, TestSize.Level1)
{
    HILOGI("IsSingleDownExist_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    QosM::GetInstance().deviceQosmMap_.clear();
    EXPECT_EQ(false, QosM::GetInstance().IsSingleDownExist(device));
    // 创建并插入map gosList为空
    DevQosmStru qosm {};
    qosm.cos = NL_SLE_QOS_NONE;
    QosM::GetInstance().deviceQosmMap_[device.GetAddress()] = qosm;
    EXPECT_EQ(false, QosM::GetInstance().IsSingleDownExist(device));
    // 创建并插入map gosList不为空
    qosm.cos = NL_SLE_QOS_NONE;
    std::list<Qos> gosList;
    gosList.emplace_back(NL_SLE_QOS_3);
    qosm.gos = gosList;
    QosM::GetInstance().deviceQosmMap_[device.GetAddress()] = qosm;
    EXPECT_EQ(false, QosM::GetInstance().IsSingleDownExist(device));
    // 创建并插入map gosList不为空
    qosm.cos = NL_SLE_QOS_NONE;
    gosList.emplace_back(NL_SLE_QOS_1);
    qosm.gos = gosList;
    QosM::GetInstance().deviceQosmMap_[device.GetAddress()] = qosm;
    EXPECT_EQ(true, QosM::GetInstance().IsSingleDownExist(device));
    HILOGI("IsSingleDownExist_001 end");
}

/**
 * @tc.name: DeleteQos_001
 * @tc.desc: DeleteQos
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeleteQos_001, TestSize.Level1)
{
    HILOGI("DeleteQos_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    Qos qos = NL_SLE_QOS_1;
    bool isStopStream = false;
    bool isStopImmediately = false;
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(device, qos, isStopStream, isStopImmediately));
    qos = NL_SLE_QOS_1;
    QosM::GetInstance().deviceQosmMap_.clear();
    QosM::GetInstance().CheckAndDeleteQos(device, qos);
    QosM::GetInstance().CalculateNos(device);
    QosM::GetInstance().IsQosExist(device, qos);
    QosM::GetInstance().IsQos4Exist(device);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(device, qos, isStopStream, isStopImmediately));
    // 创建并插入map gosList为空
    DevQosmStru qosm {};
    qosm.cos = NL_SLE_QOS_NONE;
    QosM::GetInstance().deviceQosmMap_[device.GetAddress()] = qosm;
    QosM::GetInstance().CheckAndDeleteQos(device, qos);
    QosM::GetInstance().CalculateNos(device);
    QosM::GetInstance().IsQosExist(device, qos);
    QosM::GetInstance().IsQos4Exist(device);
    QosM::GetInstance().ClearQosM(device);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(device, qos, isStopStream, isStopImmediately));
    HILOGI("DeleteQos_001 end");
}

/**
 * @tc.name: SyncQos_001
 * @tc.desc: SyncQos
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SyncQos_001, TestSize.Level1)
{
    HILOGI("SyncQos_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    RawAddress coDevice(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    QosM::GetInstance().deviceQosmMap_.clear();
    QosM::GetInstance().SyncQos(device, coDevice);
    // 创建并插入map gosList为空
    DevQosmStru qosm {};
    std::list<Qos> gosList;
    qosm.cos = NL_SLE_QOS_NONE;
    QosM::GetInstance().deviceQosmMap_[coDevice.GetAddress()] = qosm;
    QosM::GetInstance().SyncQos(device, coDevice);
    // 创建并插入map gosList不为空
    qosm.cos = NL_SLE_QOS_NONE;
    gosList.emplace_back(NL_SLE_QOS_1);
    qosm.gos = gosList;
    QosM::GetInstance().deviceQosmMap_[coDevice.GetAddress()] = qosm;
    HILOGI("SyncQos_001 end");
}

/**
 * @tc.name: IsNeedTransferForColAudio_001
 * @tc.desc: IsNeedTransferForColAudio when col audio enabled
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsNeedTransferForColAudio_001, TestSize.Level1)
{
    HILOGI("IsNeedTransferForColAudio_001 start");
    ASCService *asc = new ASCService();
    asc->isColAudioEnabled_ = true;
    EXPECT_TRUE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_NONE));
    EXPECT_TRUE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_MUSIC));
    EXPECT_TRUE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_GAME));
    EXPECT_TRUE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_VIDEO));
    EXPECT_TRUE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_ALERT));
    EXPECT_TRUE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_GUID));
    EXPECT_TRUE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_ALARM));
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_VOICE_CALL));
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_RECORD));
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_VOICE_ASSISTANT));
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_RING));
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_VOIP));
    delete asc;
    HILOGI("IsNeedTransferForColAudio_001 end");
}

/**
 * @tc.name: IsNeedTransferForColAudio_002
 * @tc.desc: IsNeedTransferForColAudio when col audio disabled
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsNeedTransferForColAudio_002, TestSize.Level1)
{
    HILOGI("IsNeedTransferForColAudio_002 start");
    ASCService *asc = new ASCService();
    asc->isColAudioEnabled_ = false;
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_MUSIC));
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_GAME));
    EXPECT_FALSE(asc->IsNeedTransferForColAudio(AUDIO_STREAM_VIDEO));
    delete asc;
    HILOGI("IsNeedTransferForColAudio_002 end");
}

/**
 * @tc.name: IsColAudioStreamExist_001
 * @tc.desc: IsColAudioStreamExist when video stream exists without qos7
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsColAudioStreamExist_001, TestSize.Level1)
{
    HILOGI("IsColAudioStreamExist_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    QosM::GetInstance().deviceQosmMap_.clear();
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_10);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);
    EXPECT_TRUE(asc->IsColAudioStreamExist(device));
    delete asc;
    HILOGI("IsColAudioStreamExist_001 end");
}

/**
 * @tc.name: IsColAudioStreamExist_002
 * @tc.desc: IsColAudioStreamExist when qos7 exists
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsColAudioStreamExist_002, TestSize.Level1)
{
    HILOGI("IsColAudioStreamExist_002 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    QosM::GetInstance().deviceQosmMap_.clear();
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_7);
    std::list<AudioStreamType>& startedStreamList = asc->GetStartedStreamList(device);
    startedStreamList.emplace_back(AUDIO_STREAM_VIDEO);
    EXPECT_FALSE(asc->IsColAudioStreamExist(device));
    delete asc;
    HILOGI("IsColAudioStreamExist_002 end");
}

/**
 * @tc.name: IsColAudioStreamExist_003
 * @tc.desc: IsColAudioStreamExist when no video stream
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsColAudioStreamExist_003, TestSize.Level1)
{
    HILOGI("IsColAudioStreamExist_003 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    QosM::GetInstance().deviceQosmMap_.clear();
    EXPECT_FALSE(asc->IsColAudioStreamExist(device));
    delete asc;
    HILOGI("IsColAudioStreamExist_003 end");
}

/**
 * @tc.name: SetColAudioSwitchEnabled_001
 * @tc.desc: SetColAudioSwitchEnabled from disabled to enabled triggers ChangeIsoParam
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetColAudioSwitchEnabled_001, TestSize.Level1)
{
    HILOGI("SetColAudioSwitchEnabled_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->activeSinkDevice_ = device;
    asc->isColAudioEnabled_ = false;
    asc->isColAudioBeforeEnabled_ = false;
    QosM::GetInstance().deviceQosmMap_.clear();
    std::list<AudioStreamType>& streamList = asc->GetStartedStreamList(device);
    streamList.emplace_back(AUDIO_STREAM_MUSIC);
    asc->SetColAudioSwitchEnabled(true);
    EXPECT_TRUE(asc->isColAudioEnabled_);
    delete asc;
    HILOGI("SetColAudioSwitchEnabled_001 end");
}

/**
 * @tc.name: SetColAudioSwitchEnabled_002
 * @tc.desc: SetColAudioSwitchEnabled from enabled to disabled does not trigger ChangeIsoParam
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetColAudioSwitchEnabled_002, TestSize.Level1)
{
    HILOGI("SetColAudioSwitchEnabled_002 start");
    ASCService *asc = new ASCService();
    asc->isColAudioEnabled_ = true;
    asc->isColAudioBeforeEnabled_ = true;
    asc->SetColAudioSwitchEnabled(false);
    EXPECT_FALSE(asc->isColAudioEnabled_);
    delete asc;
    HILOGI("SetColAudioSwitchEnabled_002 end");
}

/**
 * @tc.name: SetColAudioSwitchEnabled_003
 * @tc.desc: SetColAudioSwitchEnabled repeated ON does not trigger (anti-bounce)
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetColAudioSwitchEnabled_003, TestSize.Level1)
{
    HILOGI("SetColAudioSwitchEnabled_003 start");
    ASCService *asc = new ASCService();
    asc->isColAudioEnabled_ = true;
    asc->isColAudioBeforeEnabled_ = true;
    asc->SetColAudioSwitchEnabled(true);
    EXPECT_TRUE(asc->isColAudioEnabled_);
    EXPECT_TRUE(asc->isColAudioBeforeEnabled_);
    delete asc;
    HILOGI("SetColAudioSwitchEnabled_003 end");
}

/**
 * @tc.name: ProcColAudioIfNeed_001
 * @tc.desc: ProcColAudioIfNeed adds Qos10 when col audio enabled
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcColAudioIfNeed_001, TestSize.Level1)
{
    HILOGI("ProcColAudioIfNeed_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->isColAudioEnabled_ = true;
    QosM::GetInstance().deviceQosmMap_.clear();
    asc->ProcColAudioIfNeed(device, AUDIO_STREAM_MUSIC);
    EXPECT_TRUE(QosM::GetInstance().IsQosExist(device, NL_SLE_QOS_10));
    delete asc;
    HILOGI("ProcColAudioIfNeed_001 end");
}

/**
 * @tc.name: ProcColAudioIfNeed_002
 * @tc.desc: ProcColAudioIfNeed does not reconfig when Qos10 already exists
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcColAudioIfNeed_002, TestSize.Level1)
{
    HILOGI("ProcColAudioIfNeed_002 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->isColAudioEnabled_ = true;
    QosM::GetInstance().deviceQosmMap_.clear();
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_10);
    EXPECT_TRUE(QosM::GetInstance().IsQosExist(device, NL_SLE_QOS_10));
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->ProcColAudioIfNeed(device, AUDIO_STREAM_MUSIC);
    EXPECT_TRUE(QosM::GetInstance().IsQosExist(device, NL_SLE_QOS_10));
    delete asc;
    HILOGI("ProcColAudioIfNeed_002 end");
}

/**
 * @tc.name: ProcColAudioIfNeed_003
 * @tc.desc: ProcColAudioIfNeed does nothing when col audio disabled
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcColAudioIfNeed_003, TestSize.Level1)
{
    HILOGI("ProcColAudioIfNeed_003 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->isColAudioEnabled_ = false;
    QosM::GetInstance().deviceQosmMap_.clear();
    asc->ProcColAudioIfNeed(device, AUDIO_STREAM_MUSIC);
    EXPECT_FALSE(QosM::GetInstance().IsQosExist(device, NL_SLE_QOS_10));
    delete asc;
    HILOGI("ProcColAudioIfNeed_003 end");
}

/**
 * @tc.name: ProcessColAudioSwitchChangeEvent_001
 * @tc.desc: ProcessColAudioSwitchChangeEvent enable
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessColAudioSwitchChangeEvent_001, TestSize.Level1)
{
    HILOGI("ProcessColAudioSwitchChangeEvent_001 start");
    ASCService *asc = new ASCService();
    asc->isColAudioEnabled_ = false;
    ASCMessage event;
    event.result_ = true;
    asc->ProcessColAudioSwitchChangeEvent(event);
    EXPECT_TRUE(asc->isColAudioEnabled_);
    delete asc;
    HILOGI("ProcessColAudioSwitchChangeEvent_001 end");
}

/**
 * @tc.name: ProcessColAudioSwitchChangeEvent_002
 * @tc.desc: ProcessColAudioSwitchChangeEvent disable
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessColAudioSwitchChangeEvent_002, TestSize.Level1)
{
    HILOGI("ProcessColAudioSwitchChangeEvent_002 start");
    ASCService *asc = new ASCService();
    asc->isColAudioEnabled_ = true;
    ASCMessage event;
    event.result_ = false;
    asc->ProcessColAudioSwitchChangeEvent(event);
    EXPECT_FALSE(asc->isColAudioEnabled_);
    delete asc;
    HILOGI("ProcessColAudioSwitchChangeEvent_002 end");
}

/**
 * @tc.name: ChangeIsoParamForColAudioIfNeed_001
 * @tc.desc: ChangeIsoParamForColAudioIfNeed with started device
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChangeIsoParamForColAudioIfNeed_001, TestSize.Level1)
{
    HILOGI("ChangeIsoParamForColAudioIfNeed_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->activeSinkDevice_ = device;
    asc->isColAudioEnabled_ = true;
    QosM::GetInstance().deviceQosmMap_.clear();
    std::list<AudioStreamType>& streamList = asc->GetStartedStreamList(device);
    streamList.emplace_back(AUDIO_STREAM_MUSIC);
    asc->ChangeIsoParamForColAudioIfNeed();
    delete asc;
    HILOGI("ChangeIsoParamForColAudioIfNeed_001 end");
}

/**
 * @tc.name: ChangeIsoParamForColAudioIfNeed_002
 * @tc.desc: ChangeIsoParamForColAudioIfNeed with no started device
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChangeIsoParamForColAudioIfNeed_002, TestSize.Level1)
{
    HILOGI("ChangeIsoParamForColAudioIfNeed_002 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->activeSinkDevice_ = device;
    asc->isColAudioEnabled_ = true;
    QosM::GetInstance().deviceQosmMap_.clear();
    asc->ChangeIsoParamForColAudioIfNeed();
    delete asc;
    HILOGI("ChangeIsoParamForColAudioIfNeed_002 end");
}

/**
 * @tc.name: GetStreamQos_ColAudio_001
 * @tc.desc: GetStreamQos returns NL_SLE_QOS_10 when col audio enabled
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetStreamQos_ColAudio_001, TestSize.Level1)
{
    HILOGI("GetStreamQos_ColAudio_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->isColAudioEnabled_ = true;
    Qos qos = asc->GetStreamQos(device, AUDIO_STREAM_VIDEO);
    EXPECT_EQ(NL_SLE_QOS_10, qos);
    qos = asc->GetStreamQos(device, AUDIO_STREAM_VOICE_CALL);
    EXPECT_NE(NL_SLE_QOS_10, qos);
    asc->isColAudioEnabled_ = false;
    qos = asc->GetStreamQos(device, AUDIO_STREAM_MUSIC);
    EXPECT_NE(NL_SLE_QOS_10, qos);
    delete asc;
    HILOGI("GetStreamQos_ColAudio_001 end");
}

/**
 * @tc.name: StartPlaying_ColAudio_001
 * @tc.desc: StartPlaying transfers stream type when col audio enabled
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StartPlaying_ColAudio_001, TestSize.Level1)
{
    HILOGI("StartPlaying_ColAudio_001 start");
    ASCService *asc = new ASCService();
    RawAddress device(deviceStr);
    asc->AddConnectDevices(device);
    asc->isColAudioEnabled_ = true;
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->StartPlaying(device, AUDIO_STREAM_MUSIC, false);
    delete asc;
    HILOGI("StartPlaying_ColAudio_001 end");
}

/**
 * @tc.name: CheckStreamIsNeedNotifyCcp_CcpNull_001
 * @tc.desc: CheckStreamIsNeedNotifyCcp when CcpService is not registered (null), should not crash
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CheckStreamIsNeedNotifyCcp_CcpNull_001, TestSize.Level1)
{
    HILOGI("CheckStreamIsNeedNotifyCcp_CcpNull_001 enter");
    ASCService *asc = new ASCService();
    ASSERT_NE(asc, nullptr);
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    asc->CheckStreamIsNeedNotifyCcp(device, AUDIO_STREAM_VOIP, NL_SLE_ASC_CONTROL_CMD_START);
    asc->CheckStreamIsNeedNotifyCcp(device, AUDIO_STREAM_VOIP, NL_SLE_ASC_CONTROL_CMD_STOP);
    QosM::GetInstance().ClearQosM(device);
    delete asc;
    HILOGI("CheckStreamIsNeedNotifyCcp_CcpNull_001 end");
}

/**
 * @tc.name: IsLeftEarDevice_TwsNull_001
 * @tc.desc: IsLeftEarDevice when TwsService is not registered (null), should not crash
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsLeftEarDevice_TwsNull_001, TestSize.Level1)
{
    HILOGI("IsLeftEarDevice_TwsNull_001 start");
    RawAddress targetAddr(INVALID_MAC_ADDRESS);
    RawAddress huaweiAddr(coDeviceStr);
    ASCService *asc = new ASCService();
    ASSERT_NE(asc, nullptr);
    asc->AddConnectDevices(targetAddr);
    asc->AddConnectDevices(huaweiAddr);
    SetMockVendorAudioDevice(targetAddr.GetAddress());
    SetMockVendorAudioDevice(huaweiAddr.GetAddress());
    EXPECT_TRUE(asc->IsLeftEarDevice(targetAddr));
    EXPECT_TRUE(asc->IsLeftEarDevice(huaweiAddr));
    delete asc;
    HILOGI("IsLeftEarDevice_TwsNull_001 end");
}

/**
 * @tc.name: IsRolePrimary_TwsNull_001
 * @tc.desc: IsRolePrimary when TwsService is not registered (null), should not crash
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsRolePrimary_TwsNull_001, TestSize.Level1)
{
    HILOGI("IsRolePrimary_TwsNull_001 start");
    RawAddress targetAddr(INVALID_MAC_ADDRESS);
    RawAddress huaweiAddr(coDeviceStr);
    ASCService *asc = new ASCService();
    ASSERT_NE(asc, nullptr);
    asc->AddConnectDevices(targetAddr);
    asc->AddConnectDevices(huaweiAddr);
    SetMockVendorAudioDevice(targetAddr.GetAddress());
    SetMockVendorAudioDevice(huaweiAddr.GetAddress());
    EXPECT_TRUE(asc->IsRolePrimary(targetAddr));
    EXPECT_TRUE(asc->IsRolePrimary(huaweiAddr));
    delete asc;
    HILOGI("IsRolePrimary_TwsNull_001 end");
}

/**
 * @tc.name: SetDeviceRole_TwsNull_001
 * @tc.desc: SetDeviceRole when TwsService is not registered (null), should not crash
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetDeviceRole_TwsNull_001, TestSize.Level1)
{
    HILOGI("SetDeviceRole_TwsNull_001 start");
    RawAddress targetAddr(INVALID_MAC_ADDRESS);
    RawAddress huaweiAddr(coDeviceStr);
    ASCService *asc = new ASCService();
    ASSERT_NE(asc, nullptr);
    asc->AddConnectDevices(targetAddr);
    asc->AddConnectDevices(huaweiAddr);
    asc->SetDeviceRole(targetAddr);
    asc->SetDeviceRole(huaweiAddr);
    QosM::GetInstance().ClearQosM(targetAddr);
    QosM::GetInstance().ClearQosM(huaweiAddr);
    delete asc;
    HILOGI("SetDeviceRole_TwsNull_001 end");
}

/**
 * @tc.name: StackAddDataPathCbk_001
 * @tc.desc: NLSTK_ActmSetDirectionCbk StackAddDataPathCbk
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StackAddDataPathCbk_001, TestSize.Level1)
{
    HILOGI("StackAddDataPathCbk_001 start");
    SLE_Addr_S addr = {.type = PUBLIC_ADDRESS, .addr = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};
    NLSTK_ActmSetDirection_S param = {.result = NLSTK_ACTM_SUCCESS};
    ASCService *asc = new ASCService();
    StackAddDataPathCbk(&addr, nullptr);
    StackAddDataPathCbk(&addr, &param);
    param.result = 1;
    StackAddDataPathCbk(&addr, &param);
    delete asc;
    HILOGI("StackAddDataPathCbk_001 end");
}

/**
 * @tc.name: CbkAddDataPath_001
 * @tc.desc: CbkAddDataPath
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkAddDataPath_001, TestSize.Level1)
{
    HILOGI("CbkAddDataPath_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.comm = 1;
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_5_0_CODEC.codecId;
    prop.ability.codec[0].companyId = 3;
    prop.ability.codec[0].vendorId = 4;
    prop.ability.codec[0].param.l2hcParam.version = 5;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    
    asc->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    asc->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(true, NL_SLE_ASC_STARTED == asc->GetASCStatus(device));

    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    asc->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(false, NL_SLE_ASC_STARTED == asc->GetASCStatus(device));

    asc->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    asc->CbkAddDataPath(device, 1);
    EXPECT_EQ(false, NL_SLE_ASC_STARTED == asc->GetASCStatus(device));
    delete asc;
    HILOGI("CbkAddDataPath_001 end");
}

/**
 * @tc.name: ContrSubrateOneNumInMulConn_001
 * @tc.desc: change all subrate1 if needed
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ContrSubrateOneNumInMulConn_001, TestSize.Level1)
{
    HILOGI("ContrSubrateOneNumInMulConn_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    asc->SetASCSubRateStatus(coDevice, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    asc->ContrSubrateOneNumInMulConn(device, NLSTK_SUBRATE_1);

    // 非vendor设备应切换subrate(中间态还是subrate1)
    EXPECT_EQ(asc->ascSubrateMap_[device.GetAddress()].subrateValue, NLSTK_SUBRATE_2);
    EXPECT_EQ(asc->ascSubrateMap_[coDevice.GetAddress()].subrateValue, NLSTK_SUBRATE_2);
    asc->ClearASCSubrateInfo(device);
    asc->ClearASCSubrateInfo(coDevice);
    delete asc;
    HILOGI("ContrSubrateOneNumInMulConn_001 end");
}

/**
 * @tc.name: ContrSubrateOneNumInMulConn_002
 * @tc.desc: vendor audio device should keep subrate1
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ContrSubrateOneNumInMulConn_002, TestSize.Level1)
{
    HILOGI("ContrSubrateOneNumInMulConn_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    asc->SetASCSubRateStatus(coDevice, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    // 触发设备为vendor音频设备，应早退不切换任何设备
    SetMockVendorAudioDevice(deviceStr);
    SetMockVendorAudioDevice(coDeviceStr);
    asc->ContrSubrateOneNumInMulConn(device, NLSTK_SUBRATE_1);

    EXPECT_EQ(asc->ascSubrateMap_[device.GetAddress()].subrateValue, NLSTK_SUBRATE_1);
    EXPECT_EQ(asc->ascSubrateMap_[coDevice.GetAddress()].subrateValue, NLSTK_SUBRATE_1);
    asc->ClearASCSubrateInfo(device);
    asc->ClearASCSubrateInfo(coDevice);
    delete asc;
    HILOGI("ContrSubrateOneNumInMulConn_002 end");
}

/**
 * @tc.name: ContrSubrateOneNumInMulConn_003
 * @tc.desc: mixed vendor/non-vendor, no device need to switch to subrate2
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ContrSubrateOneNumInMulConn_003, TestSize.Level1)
{
    HILOGI("ContrSubrateOneNumInMulConn_003 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    asc->SetASCSubRateStatus(coDevice, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    // 触发设备为非vendor音频设备，另一个设备为vendor，循环内vendor设备被跳过
    SetMockVendorAudioDevice(coDeviceStr);
    asc->ContrSubrateOneNumInMulConn(device, NLSTK_SUBRATE_1);

    // vendor和非vendor设备均不满足切换条件
    EXPECT_EQ(asc->ascSubrateMap_[device.GetAddress()].subrateValue, NLSTK_SUBRATE_1);
    EXPECT_EQ(asc->ascSubrateMap_[coDevice.GetAddress()].subrateValue, NLSTK_SUBRATE_1);
    asc->ClearASCSubrateInfo(device);
    asc->ClearASCSubrateInfo(coDevice);
    delete asc;
    HILOGI("ContrSubrateOneNumInMulConn_003 end");
}

/**
 * @tc.name: IsRejectInActivateDeviceReq_001
 * @tc.desc: 激活设备音频业务中拒绝subrate1
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsRejectInActivateDeviceReq_001, TestSize.Level1)
{
    HILOGI("IsRejectInActivateDeviceReq_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);

    // 场景1：激活设备 + subrate1 + 音频业务中
    asc->activeSinkDevice_ = device;
    SetMockAudioServiceActivate(true);
    EXPECT_EQ(true, asc->IsRejectInActivateDeviceReq(device, NLSTK_SUBRATE_1));

    // 边界场景：activeSinkDevice_为空
    asc->activeSinkDevice_ = RawAddress();
    SetMockAudioServiceActivate(false);
    EXPECT_EQ(false, asc->IsRejectInActivateDeviceReq(device, NLSTK_SUBRATE_1));
    delete asc;
    HILOGI("IsRejectInActivateDeviceReq_001 end");
}

/**
 * @tc.name: GetDecodeBitDepth_001
 * @tc.desc: 非双耳录音上行位深默认与下行encodeBitDepth一致
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetDecodeBitDepth_001, TestSize.Level1)
{
    HILOGI("GetDecodeBitDepth_001 start");
    ASCToDSPInfo ascToDspInfo {};
    ascToDspInfo.encodeBitDepth = DSP_BITS_DEPTH_24;
    // 非QOS_5场景，忽略bitDepth入参，上下行一致
    EXPECT_EQ(DSP_BITS_DEPTH_24, ASCUtils::GetDecodeBitDepth(ascToDspInfo, NL_SLE_QOS_1, ASC_SAMPLE_DEPTH_16BIT));
    ascToDspInfo.encodeBitDepth = DSP_BITS_DEPTH_16;
    EXPECT_EQ(DSP_BITS_DEPTH_16, ASCUtils::GetDecodeBitDepth(ascToDspInfo, NL_SLE_QOS_2, ASC_SAMPLE_DEPTH_24BIT));
    ascToDspInfo.encodeBitDepth = DSP_BITS_DEPTH_32;
    EXPECT_EQ(DSP_BITS_DEPTH_32, ASCUtils::GetDecodeBitDepth(ascToDspInfo, NL_SLE_QOS_3));
    HILOGI("GetDecodeBitDepth_001 end");
}

/**
 * @tc.name: GetDecodeBitDepth_002
 * @tc.desc: 双耳录音上行位深将echo 8,E协商的索引转换为DSP真实位宽
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetDecodeBitDepth_002, TestSize.Level1)
{
    HILOGI("GetDecodeBitDepth_002 start");
    ASCToDSPInfo ascToDspInfo {};
    ascToDspInfo.encodeBitDepth = DSP_BITS_DEPTH_32;
    // 24bit协商索引需转换为DSP位宽24，而非透传下行位深
    EXPECT_EQ(DSP_BITS_DEPTH_24,
        ASCUtils::GetDecodeBitDepth(ascToDspInfo, NL_SLE_QOS_5, ASC_SAMPLE_DEPTH_24BIT));
    // 16bit/32bit索引及非法索引均映射16bit，严禁将索引值当作位宽透传
    EXPECT_EQ(DSP_BITS_DEPTH_16,
        ASCUtils::GetDecodeBitDepth(ascToDspInfo, NL_SLE_QOS_5, ASC_SAMPLE_DEPTH_16BIT));
    EXPECT_EQ(DSP_BITS_DEPTH_16,
        ASCUtils::GetDecodeBitDepth(ascToDspInfo, NL_SLE_QOS_5, ASC_SAMPLE_DEPTH_32BIT));
    EXPECT_EQ(DSP_BITS_DEPTH_16,
        ASCUtils::GetDecodeBitDepth(ascToDspInfo, NL_SLE_QOS_5, 0x04));
    HILOGI("GetDecodeBitDepth_002 end");
}

/**
 * @tc.name: SetDualRecCodecInfo_001
 * @tc.desc: 双耳录音协商结果按设备地址缓存与查询
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SetDualRecCodecInfo_001, TestSize.Level1)
{
    HILOGI("SetDualRecCodecInfo_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    DeviceDualRecParmInfo info {};
    info.codecId = ASC_CODEC_ID_L2HC_VOICE;
    info.depth = ASC_SAMPLE_DEPTH_24BIT;
    asc->SetDualRecCodecInfo(device, info);

    DeviceDualRecParmInfo getInfo = asc->GetDualRecCodecInfo(device);
    EXPECT_EQ(info.codecId, getInfo.codecId);
    EXPECT_EQ(ASC_SAMPLE_DEPTH_24BIT, getInfo.depth);

    // 未上报过的设备查询保持全0，由下游回退默认位深
    getInfo = asc->GetDualRecCodecInfo(coDevice);
    EXPECT_EQ(0, getInfo.codecId);
    EXPECT_EQ(0, getInfo.depth);
    delete asc;
    HILOGI("SetDualRecCodecInfo_001 end");
}

/**
 * @tc.name: UpdateASCToDSPInfoDualRecDepth_001
 * @tc.desc: 双耳录音起播DSP上行位深使用协商结果，未协商回退16bit
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, UpdateASCToDSPInfoDualRecDepth_001, TestSize.Level1)
{
    HILOGI("UpdateASCToDSPInfoDualRecDepth_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AscQosmInfo qosmInfo {};
    qosmInfo.bitSamp = DSP_BITS_DEPTH_32;
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_5);

    // 协商24bit时，上行位深为索引转换后的DSP位宽24
    DeviceDualRecParmInfo info {};
    info.codecId = ASC_CODEC_ID_L2HC_VOICE;
    info.depth = ASC_SAMPLE_DEPTH_24BIT;
    asc->SetDualRecCodecInfo(device, info);
    ASCToDSPInfo ascToDspInfo {};
    asc->UpdateASCToDSPInfo(device, qosmInfo, ascToDspInfo);
    EXPECT_EQ(DSP_BITS_DEPTH_24, ascToDspInfo.decodeBitDepth);

    // 协商16bit时，上行位深为DSP位宽16
    info.depth = ASC_SAMPLE_DEPTH_16BIT;
    asc->SetDualRecCodecInfo(device, info);
    asc->UpdateASCToDSPInfo(device, qosmInfo, ascToDspInfo);
    EXPECT_EQ(DSP_BITS_DEPTH_16, ascToDspInfo.decodeBitDepth);

    // 未协商(缓存全0)时，上行位深回退16bit而非透传下行位深
    asc->ClearDualRecCodecInfo(device);
    asc->UpdateASCToDSPInfo(device, qosmInfo, ascToDspInfo);
    EXPECT_EQ(DSP_BITS_DEPTH_16, ascToDspInfo.decodeBitDepth);

    QosM::GetInstance().ClearQosM(device);
    delete asc;
    HILOGI("UpdateASCToDSPInfoDualRecDepth_001 end");
}

/**
 * @tc.name: UpdateASCToDSPInfo_002
 * @tc.desc: 非双耳录音场景上行位深保持与下行一致，不受缓存影响
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, UpdateASCToDSPInfo_002, TestSize.Level1)
{
    HILOGI("UpdateASCToDSPInfo_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AscQosmInfo qosmInfo {};
    qosmInfo.bitSamp = DSP_BITS_DEPTH_16;
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    // 即使缓存了24bit协商结果，非QOS_5也不读取，上下行位深保持一致
    DeviceDualRecParmInfo info {};
    info.codecId = ASC_CODEC_ID_L2HC_VOICE;
    info.depth = ASC_SAMPLE_DEPTH_24BIT;
    asc->SetDualRecCodecInfo(device, info);
    ASCToDSPInfo ascToDspInfo {};
    asc->UpdateASCToDSPInfo(device, qosmInfo, ascToDspInfo);
    EXPECT_EQ(DSP_BITS_DEPTH_16, ascToDspInfo.decodeBitDepth);
    asc->ClearDualRecCodecInfo(device);

    QosM::GetInstance().ClearQosM(device);
    delete asc;
    HILOGI("UpdateASCToDSPInfo_002 end");
}

/**
 * @tc.name: QosmAddQosMatrix_001
 * @tc.desc: 添加服务质量档位时的替换规则矩阵（规则十与通话延迟链）.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmAddQosMatrix_001, TestSize.Level1)
{
    HILOGI("QosmAddQosMatrix_001 enter");
    // 无效档位被拒绝
    RawAddress guardDev = RawAddress("AA:02:02:02:02:01");
    QosM::GetInstance().ClearQosM(guardDev);
    EXPECT_EQ(false, QosM::GetInstance().AddQos(guardDev, NL_SLE_QOS_BUTT));

    // 规则十：当前档位为2且集合无2时，档位4替换2
    RawAddress rule10Dev = RawAddress("AA:02:02:02:02:02");
    QosM::GetInstance().ClearQosM(rule10Dev);
    QosM::GetInstance().AddQos(rule10Dev, NL_SLE_QOS_1);
    QosM::GetInstance().SetCos(rule10Dev, NL_SLE_QOS_2);
    EXPECT_EQ(true, QosM::GetInstance().AddQos(rule10Dev, NL_SLE_QOS_4));
    EXPECT_EQ(NL_SLE_QOS_4, QosM::GetInstance().GetCOS(rule10Dev));

    // 通话延迟断链中起播非通话业务，档位被新计算的档位替换
    RawAddress rule3Dev = RawAddress("AA:02:02:02:02:03");
    QosM::GetInstance().ClearQosM(rule3Dev);
    QosM::GetInstance().AddQos(rule3Dev, NL_SLE_QOS_1);
    QosM::GetInstance().SetCos(rule3Dev, NL_SLE_QOS_3);
    EXPECT_EQ(true, QosM::GetInstance().AddQos(rule3Dev, NL_SLE_QOS_2));
    EXPECT_EQ(NL_SLE_QOS_2, QosM::GetInstance().GetCOS(rule3Dev));
    HILOGI("QosmAddQosMatrix_001 end");
}

/**
 * @tc.name: QosmJudgeQosPriority_001
 * @tc.desc: 档位优先级判定矩阵（10缺席替换、优先级升降、4与8互换）.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmJudgeQosPriority_001, TestSize.Level1)
{
    HILOGI("QosmJudgeQosPriority_001 enter");
    RawAddress device = RawAddress("AA:02:02:02:02:04");
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    // 档位10不在集合内时被新档位替换
    DevQosmStru qosm10 {};
    qosm10.cos = NL_SLE_QOS_10;
    EXPECT_EQ(true, QosM::GetInstance().JudgeQosPriority(device, qosm10, NL_SLE_QOS_1));
    EXPECT_EQ(NL_SLE_QOS_1, qosm10.cos);

    // 当前档位优先级更高时保持不变
    DevQosmStru qosmHigh {};
    qosmHigh.cos = NL_SLE_QOS_2;
    EXPECT_EQ(false, QosM::GetInstance().JudgeQosPriority(device, qosmHigh, NL_SLE_QOS_1));
    EXPECT_EQ(NL_SLE_QOS_2, qosmHigh.cos);

    // 新档位优先级更高时替换
    DevQosmStru qosmLow {};
    qosmLow.cos = NL_SLE_QOS_1;
    EXPECT_EQ(true, QosM::GetInstance().JudgeQosPriority(device, qosmLow, NL_SLE_QOS_2));
    EXPECT_EQ(NL_SLE_QOS_2, qosmLow.cos);

    // 空间音频头动与固定档位同优先级互换
    DevQosmStru qosmHeadTrack {};
    qosmHeadTrack.cos = NL_SLE_QOS_4;
    EXPECT_EQ(true, QosM::GetInstance().JudgeQosPriority(device, qosmHeadTrack, NL_SLE_QOS_8));
    EXPECT_EQ(NL_SLE_QOS_8, qosmHeadTrack.cos);
    DevQosmStru qosmFixed {};
    qosmFixed.cos = NL_SLE_QOS_8;
    EXPECT_EQ(true, QosM::GetInstance().JudgeQosPriority(device, qosmFixed, NL_SLE_QOS_4));
    EXPECT_EQ(NL_SLE_QOS_4, qosmFixed.cos);

    // 同优先级且非4与8组合时保持不变
    DevQosmStru qosmEqual {};
    qosmEqual.cos = NL_SLE_QOS_2;
    EXPECT_EQ(false, QosM::GetInstance().JudgeQosPriority(device, qosmEqual, NL_SLE_QOS_10));
    EXPECT_EQ(NL_SLE_QOS_2, qosmEqual.cos);
    HILOGI("QosmJudgeQosPriority_001 end");
}

/**
 * @tc.name: QosmDeleteQosGuard_001
 * @tc.desc: 删除档位的入参防御矩阵（无效档位、无记录、空集合）.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmDeleteQosGuard_001, TestSize.Level1)
{
    HILOGI("QosmDeleteQosGuard_001 enter");
    bool isStopStream = false;
    bool isStopImmediately = false;

    // 无效档位
    RawAddress invalidDev = RawAddress("AA:02:02:02:02:05");
    QosM::GetInstance().ClearQosM(invalidDev);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(invalidDev, NL_SLE_QOS_BUTT, isStopStream, isStopImmediately));

    // 设备无记录
    RawAddress emptyDev = RawAddress("AA:02:02:02:02:06");
    QosM::GetInstance().ClearQosM(emptyDev);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(emptyDev, NL_SLE_QOS_1, isStopStream, isStopImmediately));

    // 记录存在但集合已清空
    RawAddress clearedDev = RawAddress("AA:02:02:02:02:07");
    QosM::GetInstance().ClearQosM(clearedDev);
    QosM::GetInstance().AddQos(clearedDev, NL_SLE_QOS_1);
    QosM::GetInstance().ClearQosM(clearedDev);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(clearedDev, NL_SLE_QOS_1, isStopStream, isStopImmediately));
    HILOGI("QosmDeleteQosGuard_001 end");
}

/**
 * @tc.name: QosmDeleteQosStopStream_001
 * @tc.desc: 集合清空后的停流判定随当前档位立即结束属性变化.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmDeleteQosStopStream_001, TestSize.Level1)
{
    HILOGI("QosmDeleteQosStopStream_001 enter");
    // 普通档位：延迟结束
    bool isStopStream = false;
    bool isStopImmediately = false;
    RawAddress delayedDev = RawAddress("AA:02:02:02:02:08");
    QosM::GetInstance().ClearQosM(delayedDev);
    QosM::GetInstance().AddQos(delayedDev, NL_SLE_QOS_1);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(delayedDev, NL_SLE_QOS_1, isStopStream, isStopImmediately));
    EXPECT_EQ(true, isStopStream);
    EXPECT_EQ(false, isStopImmediately);

    // 立即结束档位：集合清空即立即停流
    isStopStream = false;
    isStopImmediately = false;
    RawAddress immediateDev = RawAddress("AA:02:02:02:02:09");
    QosM::GetInstance().ClearQosM(immediateDev);
    QosM::GetInstance().AddQos(immediateDev, NL_SLE_QOS_5);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(immediateDev, NL_SLE_QOS_5, isStopStream, isStopImmediately));
    EXPECT_EQ(true, isStopStream);
    EXPECT_EQ(true, isStopImmediately);
    HILOGI("QosmDeleteQosStopStream_001 end");
}

/**
 * @tc.name: QosmDeleteQosReplaceCos_001
 * @tc.desc: 删除档位后当前档位按规则四、七、九、十二被新档位替换或保持.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmDeleteQosReplaceCos_001, TestSize.Level1)
{
    HILOGI("QosmDeleteQosReplaceCos_001 enter");
    bool isStopStream = false;
    bool isStopImmediately = false;

    // 规则七：剩余档位优先级低于当前档位时替换
    RawAddress rule7Dev = RawAddress("AA:02:02:02:02:0A");
    QosM::GetInstance().ClearQosM(rule7Dev);
    QosM::GetInstance().AddQos(rule7Dev, NL_SLE_QOS_3);
    QosM::GetInstance().AddQos(rule7Dev, NL_SLE_QOS_1);
    EXPECT_EQ(true, QosM::GetInstance().DeleteQos(rule7Dev, NL_SLE_QOS_3, isStopStream, isStopImmediately));
    EXPECT_EQ(NL_SLE_QOS_1, QosM::GetInstance().GetCOS(rule7Dev));

    // 规则四：通话档位删除后上行业务仍在时新档位保持通话档位
    RawAddress rule4Dev = RawAddress("AA:02:02:02:02:0B");
    QosM::GetInstance().ClearQosM(rule4Dev);
    QosM::GetInstance().AddQos(rule4Dev, NL_SLE_QOS_3);
    QosM::GetInstance().AddQos(rule4Dev, NL_SLE_QOS_5);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(rule4Dev, NL_SLE_QOS_3, isStopStream, isStopImmediately));
    EXPECT_EQ(NL_SLE_QOS_3, QosM::GetInstance().GetCOS(rule4Dev));

    // 规则九：单下行业务保持档位2
    RawAddress rule9Dev = RawAddress("AA:02:02:02:02:0C");
    QosM::GetInstance().ClearQosM(rule9Dev);
    QosM::GetInstance().AddQos(rule9Dev, NL_SLE_QOS_2);
    QosM::GetInstance().AddQos(rule9Dev, NL_SLE_QOS_1);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(rule9Dev, NL_SLE_QOS_2, isStopStream, isStopImmediately));
    EXPECT_EQ(NL_SLE_QOS_2, QosM::GetInstance().GetCOS(rule9Dev));
    EXPECT_EQ(true, QosM::GetInstance().IsQosExist(rule9Dev, NL_SLE_QOS_1));

    // 规则十二：档位10删除后跟随新档位
    RawAddress rule12Dev = RawAddress("AA:02:02:02:02:0D");
    QosM::GetInstance().ClearQosM(rule12Dev);
    QosM::GetInstance().AddQos(rule12Dev, NL_SLE_QOS_1);
    QosM::GetInstance().AddQos(rule12Dev, NL_SLE_QOS_2);
    QosM::GetInstance().SetCos(rule12Dev, NL_SLE_QOS_10);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(rule12Dev, NL_SLE_QOS_1, isStopStream, isStopImmediately));
    EXPECT_EQ(NL_SLE_QOS_2, QosM::GetInstance().GetCOS(rule12Dev));
    HILOGI("QosmDeleteQosReplaceCos_001 end");
}

/**
 * @tc.name: QosmDeleteQosPurge_001
 * @tc.desc: 媒体全停时头动、固定与全景音档位被一并清理.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmDeleteQosPurge_001, TestSize.Level1)
{
    HILOGI("QosmDeleteQosPurge_001 enter");
    bool isStopStream = false;
    bool isStopImmediately = false;

    // 头动档位随低优先级档位删除被清理
    RawAddress purge4Dev = RawAddress("AA:02:02:02:02:0E");
    QosM::GetInstance().ClearQosM(purge4Dev);
    QosM::GetInstance().AddQos(purge4Dev, NL_SLE_QOS_4);
    QosM::GetInstance().AddQos(purge4Dev, NL_SLE_QOS_1);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(purge4Dev, NL_SLE_QOS_1, isStopStream, isStopImmediately));
    EXPECT_EQ(false, QosM::GetInstance().IsQosExist(purge4Dev, NL_SLE_QOS_4));

    // 固定档位同理
    RawAddress purge8Dev = RawAddress("AA:02:02:02:02:0F");
    QosM::GetInstance().ClearQosM(purge8Dev);
    QosM::GetInstance().AddQos(purge8Dev, NL_SLE_QOS_8);
    QosM::GetInstance().AddQos(purge8Dev, NL_SLE_QOS_1);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(purge8Dev, NL_SLE_QOS_1, isStopStream, isStopImmediately));
    EXPECT_EQ(false, QosM::GetInstance().IsQosExist(purge8Dev, NL_SLE_QOS_8));

    // 全景音档位在其他档位删除时被清理，删除自身时不重复清理
    RawAddress purge10Dev = RawAddress("AA:02:02:02:02:10");
    QosM::GetInstance().ClearQosM(purge10Dev);
    QosM::GetInstance().AddQos(purge10Dev, NL_SLE_QOS_10);
    QosM::GetInstance().AddQos(purge10Dev, NL_SLE_QOS_1);
    EXPECT_EQ(false, QosM::GetInstance().DeleteQos(purge10Dev, NL_SLE_QOS_1, isStopStream, isStopImmediately));
    EXPECT_EQ(false, QosM::GetInstance().IsQosExist(purge10Dev, NL_SLE_QOS_10));

    QosM::GetInstance().AddQos(purge10Dev, NL_SLE_QOS_10);
    QosM::GetInstance().AddQos(purge10Dev, NL_SLE_QOS_1);
    EXPECT_EQ(true, QosM::GetInstance().DeleteQos(purge10Dev, NL_SLE_QOS_10, isStopStream, isStopImmediately));
    EXPECT_EQ(true, QosM::GetInstance().IsQosExist(purge10Dev, NL_SLE_QOS_1));
    HILOGI("QosmDeleteQosPurge_001 end");
}

/**
 * @tc.name: QosmClearQosIfStartFailed_001
 * @tc.desc: 起播失败清理按集合剩余情况决定是否复位当前档位.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmClearQosIfStartFailed_001, TestSize.Level1)
{
    HILOGI("QosmClearQosIfStartFailed_001 enter");
    // 设备无记录时直接返回
    RawAddress noItemDev = RawAddress("AA:02:02:02:02:11");
    QosM::GetInstance().ClearQosM(noItemDev);
    QosM::GetInstance().ClearQosIfStartFailed(noItemDev, NL_SLE_QOS_1);
    EXPECT_EQ(NL_SLE_QOS_NONE, QosM::GetInstance().GetCOS(noItemDev));

    // 集合仍有其他档位时保持当前档位
    RawAddress remainDev = RawAddress("AA:02:02:02:02:12");
    QosM::GetInstance().ClearQosM(remainDev);
    QosM::GetInstance().AddQos(remainDev, NL_SLE_QOS_1);
    QosM::GetInstance().AddQos(remainDev, NL_SLE_QOS_2);
    QosM::GetInstance().ClearQosIfStartFailed(remainDev, NL_SLE_QOS_1);
    EXPECT_EQ(NL_SLE_QOS_2, QosM::GetInstance().GetCOS(remainDev));

    // 集合被清空后当前档位复位
    RawAddress emptyDev = RawAddress("AA:02:02:02:02:13");
    QosM::GetInstance().ClearQosM(emptyDev);
    QosM::GetInstance().AddQos(emptyDev, NL_SLE_QOS_1);
    QosM::GetInstance().SetCos(emptyDev, NL_SLE_QOS_3);
    QosM::GetInstance().ClearQosIfStartFailed(emptyDev, NL_SLE_QOS_1);
    EXPECT_EQ(NL_SLE_QOS_NONE, QosM::GetInstance().GetCOS(emptyDev));
    HILOGI("QosmClearQosIfStartFailed_001 end");
}

/**
 * @tc.name: QosmSetCosGuard_001
 * @tc.desc: 设置当前档位的防御矩阵（无效档位、无记录设备）.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmSetCosGuard_001, TestSize.Level1)
{
    HILOGI("QosmSetCosGuard_001 enter");
    // 无记录设备设置档位不产生记录
    RawAddress noItemDev = RawAddress("AA:02:02:02:02:14");
    QosM::GetInstance().ClearQosM(noItemDev);
    QosM::GetInstance().SetCos(noItemDev, NL_SLE_QOS_3);
    EXPECT_EQ(NL_SLE_QOS_NONE, QosM::GetInstance().GetCOS(noItemDev));

    // 无效档位被拒绝
    RawAddress invalidDev = RawAddress("AA:02:02:02:02:15");
    QosM::GetInstance().ClearQosM(invalidDev);
    QosM::GetInstance().AddQos(invalidDev, NL_SLE_QOS_1);
    QosM::GetInstance().SetCos(invalidDev, NL_SLE_QOS_3);
    QosM::GetInstance().SetCos(invalidDev, NL_SLE_QOS_BUTT);
    EXPECT_EQ(NL_SLE_QOS_3, QosM::GetInstance().GetCOS(invalidDev));
    HILOGI("QosmSetCosGuard_001 end");
}

/**
 * @tc.name: QosmSyncQos_001
 * @tc.desc: 合作设备档位集合同步的三种情形（无记录、空集合、正常同步）.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosmSyncQos_001, TestSize.Level1)
{
    HILOGI("QosmSyncQos_001 enter");
    // 合作设备无记录时同步为空操作
    RawAddress noItemTarget = RawAddress("AA:02:02:02:02:16");
    RawAddress noItemSource = RawAddress("AA:02:02:02:02:17");
    QosM::GetInstance().ClearQosM(noItemTarget);
    QosM::GetInstance().ClearQosM(noItemSource);
    QosM::GetInstance().SyncQos(noItemTarget, noItemSource);
    EXPECT_EQ(NL_SLE_QOS_NONE, QosM::GetInstance().GetCOS(noItemTarget));

    // 合作设备集合为空时同步为空操作
    RawAddress emptyTarget = RawAddress("AA:02:02:02:02:18");
    RawAddress emptySource = RawAddress("AA:02:02:02:02:19");
    QosM::GetInstance().ClearQosM(emptyTarget);
    QosM::GetInstance().ClearQosM(emptySource);
    QosM::GetInstance().AddQos(emptySource, NL_SLE_QOS_1);
    QosM::GetInstance().ClearQosM(emptySource);
    QosM::GetInstance().SyncQos(emptyTarget, emptySource);
    EXPECT_EQ(false, QosM::GetInstance().IsQosExist(emptyTarget, NL_SLE_QOS_1));

    // 正常同步复制全部档位与当前档位
    RawAddress target = RawAddress("AA:02:02:02:02:1A");
    RawAddress source = RawAddress("AA:02:02:02:02:1B");
    QosM::GetInstance().ClearQosM(target);
    QosM::GetInstance().ClearQosM(source);
    QosM::GetInstance().AddQos(source, NL_SLE_QOS_1);
    QosM::GetInstance().AddQos(source, NL_SLE_QOS_2);
    QosM::GetInstance().SetCos(source, NL_SLE_QOS_2);
    QosM::GetInstance().SyncQos(target, source);
    EXPECT_EQ(true, QosM::GetInstance().IsQosExist(target, NL_SLE_QOS_1));
    EXPECT_EQ(true, QosM::GetInstance().IsQosExist(target, NL_SLE_QOS_2));
    EXPECT_EQ(NL_SLE_QOS_2, QosM::GetInstance().GetCOS(target));
    HILOGI("QosmSyncQos_001 end");
}

/**
 * @tc.name: ASCUtilsGetBpsBitIndex_001
 * @tc.desc: 码率到位图索引的映射矩阵与未知码率回退.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtilsGetBpsBitIndex_001, TestSize.Level1)
{
    HILOGI("ASCUtilsGetBpsBitIndex_001 enter");
    EXPECT_EQ(L2HC_BPS_S_48_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_48),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_64_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_64),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_96_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_96),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_128_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_128),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_160_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_160),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_240_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_240),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_320_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_320),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_480_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_480),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_750_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_750),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_960_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_960),
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_64_BIT, ASCUtils::GetBpsBitIndexByBps(55,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    HILOGI("ASCUtilsGetBpsBitIndex_001 end");
}

/**
 * @tc.name: ASCUtilsGetDirection_001
 * @tc.desc: 档位到传输方向的映射矩阵（主从角色仅影响通话类档位）.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtilsGetDirection_001, TestSize.Level1)
{
    HILOGI("ASCUtilsGetDirection_001 enter");
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(true, NL_SLE_QOS_1));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(false, NL_SLE_QOS_2));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_3));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(false, NL_SLE_QOS_3));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_4));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(false, NL_SLE_QOS_5));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_6));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(false, NL_SLE_QOS_6));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(true, NL_SLE_QOS_7));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(false, NL_SLE_QOS_9));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(true, NL_SLE_QOS_10));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_NONE));
    HILOGI("ASCUtilsGetDirection_001 end");
}

/**
 * @tc.name: ASCUtilsGetAutorateTargetBpsRange_001
 * @tc.desc: 通话自动调档目标码率位图按下行掩码截取的矩阵.
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtilsGetAutorateTargetBpsRange_001, TestSize.Level1)
{
    HILOGI("ASCUtilsGetAutorateTargetBpsRange_001 enter");
    EXPECT_EQ(static_cast<uint32_t>(L2HC_VOICE_BPS_S_32),
        ASCUtils::GetAutorateTargetBpsRange(static_cast<uint16_t>(BPS_32)));
    EXPECT_EQ(static_cast<uint32_t>(L2HC_VOICE_BPS_S_64 | L2HC_VOICE_BPS_S_32),
        ASCUtils::GetAutorateTargetBpsRange(static_cast<uint16_t>(BPS_64)));
    EXPECT_EQ(static_cast<uint32_t>(L2HC_VOICE_BPS_S_64 | L2HC_VOICE_BPS_S_32),
        ASCUtils::GetAutorateTargetBpsRange(static_cast<uint16_t>(BPS_128)));
    EXPECT_EQ(static_cast<uint32_t>(L2HC_VOICE_BPS_S_32),
        ASCUtils::GetAutorateTargetBpsRange(static_cast<uint16_t>(BPS_48)));
    EXPECT_EQ(static_cast<uint32_t>(BPS_QOS3_AUTORATE_DOWN), ASCUtils::GetAutorateTargetBpsRange(100));
    HILOGI("ASCUtilsGetAutorateTargetBpsRange_001 end");
}

namespace {
AscProp BuildL2hcCodecProp(uint8_t codecId, uint16_t companyId, uint16_t vendorId, uint16_t rate,
    uint8_t depth, uint16_t channel, uint64_t bps)
{
    AscProp prop {};
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = codecId;
    prop.ability.codec[0].companyId = companyId;
    prop.ability.codec[0].vendorId = vendorId;
    prop.ability.codec[0].param.l2hcParam.rate = rate;
    prop.ability.codec[0].param.l2hcParam.depth = depth;
    prop.ability.codec[0].param.l2hcParam.channel = channel;
    prop.ability.codec[0].param.l2hcParam.bps = bps;
    return prop;
}

AscCodecIdKey BuildCodecKey(uint8_t codecId, uint16_t companyId, uint16_t vendorId)
{
    AscCodecIdKey key {};
    key.codecId = codecId;
    key.companyId = companyId;
    key.vendorId = vendorId;
    key.version = ASC_L2HC_VERSION_STANDARD;
    return key;
}
}

/**
 * @tc.name: GetBpsBitIndex_MediaMatrix_001
 * @tc.desc: 媒体与通话编解码按协议档位选码率：通话固定64k档，媒体按320/160/位图最高位依次选档
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetBpsBitIndex_MediaMatrix_001, TestSize.Level1)
{
    HILOGI("GetBpsBitIndex_MediaMatrix_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    Qos musicQos = NL_SLE_QOS_1;

    // 通话编解码固定返回必选64k档
    EXPECT_EQ(L2HC_VOICE_BPS_S_64_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320, ASC_CODEC_ID_L2HC_VOICE,
        musicQos, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    // 媒体编解码：支持320k时选320k档
    EXPECT_EQ(L2HC_BPS_S_320_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_160, ASC_CODEC_ID_L2HC,
        musicQos, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    // 不支持320k但支持160k时选160k档
    EXPECT_EQ(L2HC_BPS_S_160_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_160 | L2HC_BPS_S_96, ASC_CODEC_ID_L2HC,
        musicQos, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    // 高低档都不支持时回退位图最高位
    EXPECT_EQ(L2HC_BPS_S_48_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_48, ASC_CODEC_ID_L2HC, musicQos,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    uint64_t highBitOnly = 0x01ULL << 12;
    EXPECT_EQ(12, asc->GetBpsBitIndex(device, highBitOnly, ASC_CODEC_ID_L2HC, musicQos,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    // 空位图无可用档位
    EXPECT_EQ(0, asc->GetBpsBitIndex(device, 0, ASC_CODEC_ID_L2HC, musicQos,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    delete asc;
    HILOGI("GetBpsBitIndex_MediaMatrix_001 end");
}

/**
 * @tc.name: GetBpsBitIndex_FormerPlayRecord_001
 * @tc.desc: 保护时间内重复起播同一媒体业务时按上次停播码率就近低码率起播，超时或换业务则不走保护
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetBpsBitIndex_FormerPlayRecord_001, TestSize.Level1)
{
    HILOGI("GetBpsBitIndex_FormerPlayRecord_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    CdsmService::GetService()->cdsmList_.Clear();

    // 上次停播96k且在保护时间内，本次即使支持320k也按96k起播
    asc->formerPlayRecord_.addr = device;
    asc->formerPlayRecord_.qos = NL_SLE_QOS_1;
    asc->formerPlayRecord_.codecId = ASC_CODEC_ID_L2HC;
    asc->formerPlayRecord_.autoRateBpsBit = L2HC_BPS_S_96_BIT;
    asc->formerPlayRecord_.timeStamp = time(nullptr);
    EXPECT_EQ(L2HC_BPS_S_96_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_96, ASC_CODEC_ID_L2HC,
        NL_SLE_QOS_1, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    // 上次停播160k，本次按160k起播
    asc->formerPlayRecord_.autoRateBpsBit = L2HC_BPS_S_160_BIT;
    EXPECT_EQ(L2HC_BPS_S_160_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_160, ASC_CODEC_ID_L2HC,
        NL_SLE_QOS_1, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    // 超出保护时间后不再低码率保护，回到正常选档
    asc->formerPlayRecord_.timeStamp = 0;
    EXPECT_EQ(L2HC_BPS_S_320_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_96, ASC_CODEC_ID_L2HC,
        NL_SLE_QOS_1, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    // 换了业务类型后同样不走保护
    asc->formerPlayRecord_.timeStamp = time(nullptr);
    EXPECT_EQ(L2HC_BPS_S_320_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_96, ASC_CODEC_ID_L2HC,
        NL_SLE_QOS_4, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    delete asc;
    HILOGI("GetBpsBitIndex_FormerPlayRecord_001 end");
}

/**
 * @tc.name: GetBpsBitIndex_SystemParam_001
 * @tc.desc: 测试参数指定的码率档位优先生效，参数恢复默认后回到协议选档
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetBpsBitIndex_SystemParam_001, TestSize.Level1)
{
    HILOGI("GetBpsBitIndex_SystemParam_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);

    (void)OHOS::system::SetParameter("persist.config.nearlink.audiobps", "6");
    EXPECT_EQ(L2HC_BPS_S_160_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_160,
        ASC_CODEC_ID_L2HC, NL_SLE_QOS_1, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    (void)OHOS::system::SetParameter("persist.config.nearlink.audiobps", "-1");
    EXPECT_EQ(-1, OHOS::system::GetIntParameter("persist.config.nearlink.audiobps", -1));
    EXPECT_EQ(L2HC_BPS_S_320_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_160,
        ASC_CODEC_ID_L2HC, NL_SLE_QOS_1, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    delete asc;
    HILOGI("GetBpsBitIndex_SystemParam_001 end");
}

/**
 * @tc.name: SelectCodecSampleRatePolicy_MediaMatrix_001
 * @tc.desc: 双录音场景锁定96k，游戏类业务优先48k，音乐按96k优选48k兜底
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecSampleRatePolicy_MediaMatrix_001, TestSize.Level1)
{
    HILOGI("SelectCodecSampleRatePolicy_MediaMatrix_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AscCodecIdKey l2hcKey = BuildCodecKey(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD);
    uint16_t fullRate = static_cast<uint16_t>((1 << ASC_SAMPLE_RATE_44KHZ) | (1 << ASC_SAMPLE_RATE_48KHZ) |
        (1 << ASC_SAMPLE_RATE_88KHZ) | (1 << ASC_SAMPLE_RATE_96KHZ));
    uint16_t rateWithout96 = static_cast<uint16_t>((1 << ASC_SAMPLE_RATE_44KHZ) | (1 << ASC_SAMPLE_RATE_48KHZ));
    std::vector<AscProp> properties {};
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        fullRate, 0, 0, 0));
    asc->SaveProperty(device, properties);
    ASCService::JudgeL2HCParamStru paramIn {};

    // 双录音业务且双方都支持96k时锁定96k
    paramIn.qos = NL_SLE_QOS_5;
    EXPECT_EQ(ASC_SAMPLE_RATE_96KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));
    // 双录音但对端不支持96k时回退48k
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        rateWithout96, 0, 0, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));

    // 游戏与空间音频类业务优先48k
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        fullRate, 0, 0, 0));
    asc->SaveProperty(device, properties);
    paramIn.qos = NL_SLE_QOS_2;
    EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));
    paramIn.qos = NL_SLE_QOS_4;
    EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));

    // 音乐业务96k优选
    paramIn.qos = NL_SLE_QOS_1;
    EXPECT_EQ(ASC_SAMPLE_RATE_96KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));
    // 音乐业务不支持96k时48k兜底
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        rateWithout96, 0, 0, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));

    delete asc;
    HILOGI("SelectCodecSampleRatePolicy_MediaMatrix_001 end");
}

/**
 * @tc.name: SelectCodecSampleRatePolicy_VoiceMatrix_001
 * @tc.desc: 通话业务采样率优选32k必选16k，对端只报48k时回落16k
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecSampleRatePolicy_VoiceMatrix_001, TestSize.Level1)
{
    HILOGI("SelectCodecSampleRatePolicy_VoiceMatrix_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AscCodecIdKey voiceKey = BuildCodecKey(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD);
    uint16_t voiceRate = static_cast<uint16_t>((1 << ASC_SAMPLE_RATE_16KHZ) | (1 << ASC_SAMPLE_RATE_32KHZ) |
        (1 << ASC_SAMPLE_RATE_48KHZ));
    std::vector<AscProp> properties {};
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD, voiceRate, 0, 0, 0));
    asc->SaveProperty(device, properties);
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.qos = NL_SLE_QOS_3;

    // 通话优选32k
    EXPECT_EQ(ASC_SAMPLE_RATE_32KHZ, asc->SelectCodecSampleRatePolicy(device, voiceKey, paramIn));

    // 对端只支持16k时用必选16k
    uint16_t rate16Only = static_cast<uint16_t>(1 << ASC_SAMPLE_RATE_16KHZ);
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD, rate16Only, 0, 0, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_SAMPLE_RATE_16KHZ, asc->SelectCodecSampleRatePolicy(device, voiceKey, paramIn));

    // 对端只报48k等非通话档位时回落必选16k
    uint16_t rate48Only = static_cast<uint16_t>(1 << ASC_SAMPLE_RATE_48KHZ);
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD, rate48Only, 0, 0, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_SAMPLE_RATE_16KHZ, asc->SelectCodecSampleRatePolicy(device, voiceKey, paramIn));

    delete asc;
    HILOGI("SelectCodecSampleRatePolicy_VoiceMatrix_001 end");
}

/**
 * @tc.name: SelectCodecBitDepthPolicy_Matrix_001
 * @tc.desc: 通话限定16bit采样深度，媒体优选24bit不支持则16bit
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecBitDepthPolicy_Matrix_001, TestSize.Level1)
{
    HILOGI("SelectCodecBitDepthPolicy_Matrix_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AscCodecIdKey l2hcKey = BuildCodecKey(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD);
    AscCodecIdKey voiceKey = BuildCodecKey(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD);
    uint8_t fullDepth = static_cast<uint8_t>((1 << ASC_SAMPLE_DEPTH_16BIT) | (1 << ASC_SAMPLE_DEPTH_24BIT));
    std::vector<AscProp> properties {};
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        0, fullDepth, 0, 0));
    properties[0].ability.codecNum = 2;
    properties[0].ability.codec[1].codecId = ASC_CODEC_ID_L2HC_VOICE;
    properties[0].ability.codec[1].companyId = ASC_COMPANY_ID_STANDARD;
    properties[0].ability.codec[1].vendorId = ASC_VENDOR_ID_STANDARD;
    properties[0].ability.codec[1].param.l2hcParam.depth = fullDepth;
    asc->SaveProperty(device, properties);
    ASCService::JudgeL2HCParamStru paramIn {};

    // 通话限定16bit
    paramIn.qos = NL_SLE_QOS_3;
    EXPECT_EQ(ASC_SAMPLE_DEPTH_16BIT, asc->SelectCodecBitDepthPolicy(device, voiceKey, paramIn));

    // 媒体优选24bit
    paramIn.qos = NL_SLE_QOS_1;
    EXPECT_EQ(ASC_SAMPLE_DEPTH_24BIT, asc->SelectCodecBitDepthPolicy(device, l2hcKey, paramIn));

    // 对端不支持24bit时选16bit
    uint8_t depth16Only = static_cast<uint8_t>(1 << ASC_SAMPLE_DEPTH_16BIT);
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        0, depth16Only, 0, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_SAMPLE_DEPTH_16BIT, asc->SelectCodecBitDepthPolicy(device, l2hcKey, paramIn));

    delete asc;
    HILOGI("SelectCodecBitDepthPolicy_Matrix_001 end");
}

/**
 * @tc.name: SelectCodecChannelPolicy_Matrix_001
 * @tc.desc: 通道协商：未加入合作集的单设备优先双声道；仅支持单声道时用单声道；仅支持双声道时用双声道
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecChannelPolicy_Matrix_001, TestSize.Level1)
{
    HILOGI("SelectCodecChannelPolicy_Matrix_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AscCodecIdKey l2hcKey = BuildCodecKey(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD);
    uint16_t channelBoth = static_cast<uint16_t>(ASC_CHANNEL_SINGLE | ASC_CHANNEL_DOUBLE);
    std::vector<AscProp> properties {};
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        0, 0, channelBoth, 0));
    asc->SaveProperty(device, properties);
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.qos = NL_SLE_QOS_1;

    // 支持双声道且未加入合作集（单设备）时优先双声道，启用单设备立体声
    EXPECT_EQ(ASC_CHANNEL_DOUBLE, asc->SelectCodecChannelPolicy(device, l2hcKey, paramIn));

    // 仅支持单声道时用单声道
    uint16_t channelSingleOnly = static_cast<uint16_t>(ASC_CHANNEL_SINGLE);
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        0, 0, channelSingleOnly, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_CHANNEL_SINGLE, asc->SelectCodecChannelPolicy(device, l2hcKey, paramIn));

    // 只支持双声道时用双声道
    uint16_t channelDoubleOnly = static_cast<uint16_t>(ASC_CHANNEL_DOUBLE);
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        0, 0, channelDoubleOnly, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_CHANNEL_DOUBLE, asc->SelectCodecChannelPolicy(device, l2hcKey, paramIn));

    delete asc;
    HILOGI("SelectCodecChannelPolicy_Matrix_001 end");
}

/**
 * @tc.name: SelectCodecPolicyInDualRec_001
 * @tc.desc: 双耳录音上行按48k采样率、24bit优先位深协商，通道回退单声道
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecPolicyInDualRec_001, TestSize.Level1)
{
    HILOGI("SelectCodecPolicyInDualRec_001 start");
    ASCService *asc = new ASCService();
    AscCodecIdKey voiceKey = BuildCodecKey(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD);

    // 双耳录音上行固定48k，对端不支持48k也兜底48k
    uint16_t rate48 = static_cast<uint16_t>(1 << ASC_SAMPLE_RATE_48KHZ);
    uint16_t rateNo48 = static_cast<uint16_t>((1 << ASC_SAMPLE_RATE_16KHZ) | (1 << ASC_SAMPLE_RATE_32KHZ));
    EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicyInDualRec(voiceKey, rate48));
    EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicyInDualRec(voiceKey, rateNo48));

    // 位深24bit优先，不支持24bit用16bit
    uint8_t depth24 = static_cast<uint8_t>((1 << ASC_SAMPLE_DEPTH_16BIT) | (1 << ASC_SAMPLE_DEPTH_24BIT));
    uint8_t depth16 = static_cast<uint8_t>(1 << ASC_SAMPLE_DEPTH_16BIT);
    EXPECT_EQ(ASC_SAMPLE_DEPTH_24BIT, asc->SelectCodecBitDepthPolicyInDualRec(voiceKey, depth24));
    EXPECT_EQ(ASC_SAMPLE_DEPTH_16BIT, asc->SelectCodecBitDepthPolicyInDualRec(voiceKey, depth16));

    // 通道协商单声道优先，交集为空也回退单声道
    uint16_t channelSingle = static_cast<uint16_t>(ASC_CHANNEL_SINGLE);
    uint16_t channelDouble = static_cast<uint16_t>(ASC_CHANNEL_DOUBLE);
    EXPECT_EQ(ASC_CHANNEL_SINGLE, asc->SelectCodecChannelPolicyInDualRec(voiceKey, channelSingle));
    EXPECT_EQ(ASC_CHANNEL_SINGLE, asc->SelectCodecChannelPolicyInDualRec(voiceKey, channelDouble));

    delete asc;
    HILOGI("SelectCodecPolicyInDualRec_001 end");
}

/**
 * @tc.name: ASCUtils_GetDirection_001
 * @tc.desc: 按业务类型映射数据方向：媒体下行、通话按主从角色、全双工业务双向
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtils_GetDirection_001, TestSize.Level1)
{
    HILOGI("ASCUtils_GetDirection_001 start");

    // 媒体与游戏类业务纯下行
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(true, NL_SLE_QOS_1));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(false, NL_SLE_QOS_2));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(true, NL_SLE_QOS_7));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(true, NL_SLE_QOS_10));

    // 通话类业务主设备双向、从设备纯下行
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_3));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(false, NL_SLE_QOS_3));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_6));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_DOWN, ASCUtils::GetDirection(false, NL_SLE_QOS_6));

    // 双录音与K歌业务双向
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_4));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(false, NL_SLE_QOS_5));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_9));

    // 未定义业务保持默认双向
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, NL_SLE_QOS_8));
    EXPECT_EQ(NLSTK_ACTM_DIRECTION_BOTH, ASCUtils::GetDirection(true, static_cast<Qos>(NL_SLE_QOS_BUTT)));

    HILOGI("ASCUtils_GetDirection_001 end");
}

/**
 * @tc.name: ASCUtils_GetBpsBitIndexByBps_002
 * @tc.desc: 各档位码率换算成位图索引，未定义码率回退64k档索引
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetBpsBitIndexByBps_002, TestSize.Level1)
{
    HILOGI("ASCUtils_GetBpsBitIndexByBps_002 start");

    EXPECT_EQ(L2HC_BPS_S_128_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_128, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_160_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_160, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_240_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_240, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_320_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_320, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_480_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_480, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_750_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_750, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_960_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_960, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_1150_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_1150, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(L2HC_BPS_S_2300_BIT, ASCUtils::GetBpsBitIndexByBps(BPS_2300, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    // 未定义码率回退64k档
    EXPECT_EQ(L2HC_BPS_S_64_BIT, ASCUtils::GetBpsBitIndexByBps(0, static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    HILOGI("ASCUtils_GetBpsBitIndexByBps_002 end");
}

/**
 * @tc.name: ASCUtils_GetAutorateTargetBpsRange_001
 * @tc.desc: 通话自动变档目标码率映射为不高于目标的可用位图，非法目标回退默认下行位图
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtils_GetAutorateTargetBpsRange_001, TestSize.Level1)
{
    HILOGI("ASCUtils_GetAutorateTargetBpsRange_001 start");

    // 目标64k：32/48/64k均不高于目标，取与默认位图的交集
    uint64_t expect64 = BPS_QOS3_AUTORATE_DOWN & (L2HC_VOICE_BPS_S_32 | L2HC_VOICE_BPS_S_48 |
        L2HC_VOICE_BPS_S_64);
    EXPECT_EQ(expect64, ASCUtils::GetAutorateTargetBpsRange(BPS_64));

    // 目标48k：只有32/48k可用
    uint64_t expect48 = BPS_QOS3_AUTORATE_DOWN & (L2HC_VOICE_BPS_S_32 | L2HC_VOICE_BPS_S_48);
    EXPECT_EQ(expect48, ASCUtils::GetAutorateTargetBpsRange(BPS_48));

    // 目标128k及以上：全部可用档位
    uint64_t expect128 = BPS_QOS3_AUTORATE_DOWN & (L2HC_VOICE_BPS_S_32 | L2HC_VOICE_BPS_S_48 |
        L2HC_VOICE_BPS_S_64 | L2HC_VOICE_BPS_S_96 | L2HC_VOICE_BPS_S_128);
    EXPECT_EQ(expect128, ASCUtils::GetAutorateTargetBpsRange(BPS_128));

    // 非法目标码率回退默认下行位图
    EXPECT_EQ(BPS_QOS3_AUTORATE_DOWN, ASCUtils::GetAutorateTargetBpsRange(0));

    HILOGI("ASCUtils_GetAutorateTargetBpsRange_001 end");
}

/**
 * @tc.name: QosM_CosSwitch48_001
 * @tc.desc: 空间音频两种模式互切时等优先级也触发当前业务切换
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosM_CosSwitch48_001, TestSize.Level1)
{
    HILOGI("QosM_CosSwitch48_001 start");
    QosM &qosm = QosM::GetInstance();
    RawAddress device = RawAddress(deviceStr);
    qosm.ClearQosM(device);

    // 当前为空间音频头动模式，加入固定模式后切换为固定模式
    qosm.AddQos(device, NL_SLE_QOS_8);
    qosm.SetCos(device, NL_SLE_QOS_4);
    EXPECT_EQ(true, qosm.AddQos(device, NL_SLE_QOS_4));
    EXPECT_EQ(NL_SLE_QOS_8, qosm.GetCOS(device));

    // 当前为固定模式，加入头动模式后切换回头动模式
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_4);
    qosm.SetCos(device, NL_SLE_QOS_8);
    EXPECT_EQ(true, qosm.AddQos(device, NL_SLE_QOS_8));
    EXPECT_EQ(NL_SLE_QOS_4, qosm.GetCOS(device));

    qosm.ClearQosM(device);
    HILOGI("QosM_CosSwitch48_001 end");
}

/**
 * @tc.name: QosM_AddQosCosReplace_001
 * @tc.desc: 添加业务时按规则切换当前业务：高优先级替换、通话延迟断链让位、全景音失效让位
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosM_AddQosCosReplace_001, TestSize.Level1)
{
    HILOGI("QosM_AddQosCosReplace_001 start");
    QosM &qosm = QosM::GetInstance();
    RawAddress device = RawAddress(deviceStr);
    qosm.ClearQosM(device);

    // 当前业务为媒体2但组内已无媒体2时，新业务4顶替
    qosm.AddQos(device, NL_SLE_QOS_4);
    qosm.SetCos(device, NL_SLE_QOS_2);
    EXPECT_EQ(true, qosm.AddQos(device, NL_SLE_QOS_1));
    EXPECT_EQ(NL_SLE_QOS_4, qosm.GetCOS(device));

    // 通话延迟断链中起播非通话业务且组内已无通话时，让位给新业务
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_1);
    qosm.SetCos(device, NL_SLE_QOS_3);
    EXPECT_EQ(true, qosm.AddQos(device, NL_SLE_QOS_2));
    EXPECT_EQ(NL_SLE_QOS_2, qosm.GetCOS(device));

    // 当前全景音已不在组内时，新业务直接顶替
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_1);
    qosm.SetCos(device, NL_SLE_QOS_10);
    EXPECT_EQ(true, qosm.AddQos(device, NL_SLE_QOS_2));
    EXPECT_EQ(NL_SLE_QOS_2, qosm.GetCOS(device));

    // 低优先级业务加入不改变当前业务
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_3);
    EXPECT_EQ(false, qosm.AddQos(device, NL_SLE_QOS_1));
    EXPECT_EQ(NL_SLE_QOS_3, qosm.GetCOS(device));

    qosm.ClearQosM(device);
    HILOGI("QosM_AddQosCosReplace_001 end");
}

/**
 * @tc.name: QosM_DeleteQosCosReplace_001
 * @tc.desc: 删除业务后按剩余业务切换当前业务，媒体全停时级联清理空间音频档位
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosM_DeleteQosCosReplace_001, TestSize.Level1)
{
    HILOGI("QosM_DeleteQosCosReplace_001 start");
    QosM &qosm = QosM::GetInstance();
    RawAddress device = RawAddress(deviceStr);
    bool isStopStream = false;
    bool isStopImmediately = false;

    // 通话退出后让位给剩余的最高优先级媒体
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_3);
    qosm.AddQos(device, NL_SLE_QOS_1);
    isStopStream = false;
    isStopImmediately = false;
    EXPECT_EQ(true, qosm.DeleteQos(device, NL_SLE_QOS_3, isStopStream, isStopImmediately));
    EXPECT_EQ(NL_SLE_QOS_1, qosm.GetCOS(device));
    EXPECT_EQ(false, isStopStream);

    // 通话退出但组内仍有上行业务时保持通话
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_3);
    qosm.AddQos(device, NL_SLE_QOS_6);
    isStopStream = false;
    EXPECT_EQ(false, qosm.DeleteQos(device, NL_SLE_QOS_3, isStopStream, isStopImmediately));
    EXPECT_EQ(NL_SLE_QOS_3, qosm.GetCOS(device));

    // 媒体全停时空间音频固定档位级联删除并判定停流
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_8);
    qosm.AddQos(device, NL_SLE_QOS_1);
    isStopStream = false;
    EXPECT_EQ(false, qosm.DeleteQos(device, NL_SLE_QOS_1, isStopStream, isStopImmediately));
    EXPECT_EQ(true, isStopStream);
    EXPECT_EQ(false, qosm.IsQosExist(device, NL_SLE_QOS_8));

    // 组内还有更低档位媒体时不级联删除高档位
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_8);
    qosm.AddQos(device, NL_SLE_QOS_1);
    qosm.CheckAndDeleteQos(device, NL_SLE_QOS_8);
    EXPECT_EQ(true, qosm.IsQosExist(device, NL_SLE_QOS_8));

    qosm.ClearQosM(device);
    HILOGI("QosM_DeleteQosCosReplace_001 end");
}

/**
 * @tc.name: QosM_CalculateNosAndClear_001
 * @tc.desc: 剩余最高优先级业务换算、无业务返回空档，清理与同步按设备隔离
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, QosM_CalculateNosAndClear_001, TestSize.Level1)
{
    HILOGI("QosM_CalculateNosAndClear_001 start");
    QosM &qosm = QosM::GetInstance();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    RawAddress unknownDevice = RawAddress("99:88:77:66:55:44");

    // 无记录设备返回空档
    EXPECT_EQ(NL_SLE_QOS_NONE, qosm.CalculateNos(unknownDevice));

    // 清理后的空组返回空档
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_1);
    qosm.ClearQosM(device);
    EXPECT_EQ(NL_SLE_QOS_NONE, qosm.CalculateNos(device));
    // 重复清理空组不报错
    qosm.ClearQosM(device);

    // 多业务时取最高优先级
    qosm.AddQos(device, NL_SLE_QOS_1);
    qosm.AddQos(device, NL_SLE_QOS_3);
    EXPECT_EQ(NL_SLE_QOS_3, qosm.CalculateNos(device));

    // 纯下行业务判定与上行业务判定
    EXPECT_EQ(true, qosm.IsSingleDownExist(device));
    qosm.ClearQosM(device);
    qosm.AddQos(device, NL_SLE_QOS_3);
    EXPECT_EQ(false, qosm.IsSingleDownExist(device));
    EXPECT_EQ(true, qosm.IsUpExist(device));

    // 同步把合作集业务表复制给新设备
    qosm.ClearQosM(coDevice);
    qosm.SyncQos(unknownDevice, device);
    EXPECT_EQ(true, qosm.IsQosExist(unknownDevice, NL_SLE_QOS_3));
    EXPECT_EQ(qosm.GetCOS(device), qosm.GetCOS(unknownDevice));

    // 非法档位设置被拒绝且不改变当前业务
    qosm.SetCos(device, NL_SLE_QOS_BUTT);
    EXPECT_NE(NL_SLE_QOS_BUTT, qosm.GetCOS(device));

    qosm.ClearQosM(device);
    qosm.ClearQosM(coDevice);
    qosm.ClearQosM(unknownDevice);
    HILOGI("QosM_CalculateNosAndClear_001 end");
}

/**
 * @tc.name: GetBpsBitIndex_CoSetSync_001
 * @tc.desc: 单切双场景起播码率同步合作集在播设备，对端未起播或无自动码率时按本端能力选档
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetBpsBitIndex_CoSetSync_001, TestSize.Level1)
{
    HILOGI("GetBpsBitIndex_CoSetSync_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);

    // 标记同步且对端在播并已有自动码率时，新起播设备跟随对端96k档
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc->SetSyncFlag(device, true);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->SetAutoRateBps(coDevice, BPS_96);
    EXPECT_EQ(L2HC_BPS_S_96_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320, ASC_CODEC_ID_L2HC, NL_SLE_QOS_1,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    // 对端无自动码率记录时回退本端能力选档
    asc->SetAutoRateBps(coDevice, 0);
    EXPECT_EQ(L2HC_BPS_S_320_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320, ASC_CODEC_ID_L2HC, NL_SLE_QOS_1,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    // 对端未起播时不同步
    asc->SetAutoRateBps(coDevice, BPS_96);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(L2HC_BPS_S_320_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320, ASC_CODEC_ID_L2HC, NL_SLE_QOS_1,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    // 未标记同步时不同步
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->SetSyncFlag(device, false);
    EXPECT_EQ(L2HC_BPS_S_320_BIT, asc->GetBpsBitIndex(device, L2HC_BPS_S_320, ASC_CODEC_ID_L2HC, NL_SLE_QOS_1,
        static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));

    delete asc;
    HILOGI("GetBpsBitIndex_CoSetSync_001 end");
}

/**
 * @tc.name: GetASCToDspEncodeBps_001
 * @tc.desc: 通知DSP编码码率时同步合作集在播设备码率，非同步场景或对端未就绪时保持本端码率
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetASCToDspEncodeBps_001, TestSize.Level1)
{
    HILOGI("GetASCToDspEncodeBps_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);

    // 无合作集设备在席时直接使用协商码率
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(160, asc->GetASCToDspEncodeBps(device, 160));

    // 合作集在席但未标记同步时仍用本端码率
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(160, asc->GetASCToDspEncodeBps(device, 160));

    // 同步但对端未起播也未加数据路径时不同步
    asc->SetSyncFlag(device, true);
    EXPECT_EQ(160, asc->GetASCToDspEncodeBps(device, 160));

    // 对端起播但无自动码率时保持本端码率
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->SetAutoRateBps(coDevice, 0);
    EXPECT_EQ(160, asc->GetASCToDspEncodeBps(device, 160));

    // 对端起播且有自动码率时同步对端码率
    asc->SetAutoRateBps(coDevice, BPS_96);
    EXPECT_EQ(BPS_96, asc->GetASCToDspEncodeBps(device, 160));

    // 对端处于加数据路径状态同样允许同步
    asc->SetASCStatus(coDevice, NL_SLE_ASC_ADD_DATA_PATH);
    asc->SetAutoRateBps(coDevice, BPS_128);
    EXPECT_EQ(BPS_128, asc->GetASCToDspEncodeBps(device, 160));

    delete asc;
    HILOGI("GetASCToDspEncodeBps_001 end");
}

/**
 * @tc.name: IsRejectInActivateDeviceReq_002
 * @tc.desc: 音频业务进行中拒绝出声设备的提速请求：星闪单设备、蓝牙出声、星闪双设备三种场景
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsRejectInActivateDeviceReq_002, TestSize.Level1)
{
    HILOGI("IsRejectInActivateDeviceReq_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    SleAcbSubrateParam param {};

    // 星闪激活设备业务中拒绝subrate1切换
    SetMockAudioServiceActivate(true);
    asc->activeSinkDevice_ = device;
    param.subrate = NLSTK_SUBRATE_1;
    EXPECT_EQ(true, asc->IsRejectInActivateDeviceReq(device, param.subrate));

    // 音频业务未激活时不拒绝
    SetMockAudioServiceActivate(false);
    EXPECT_EQ(false, asc->IsRejectInActivateDeviceReq(device, param.subrate));

    // 蓝牙出声且星闪提速场景拒绝低档subrate
    SetMockAudioServiceActivate(true);
    SetMockBtOut(true);
    param.subrate = NLSTK_DEFAULT_SUBRATE;
    EXPECT_EQ(true, asc->IsRejectInActivateDeviceReq(device, param.subrate));

    // 高于默认档位的提速请求不拒绝
    param.subrate = NLSTK_DEFAULT_SUBRATE + 1;
    EXPECT_EQ(false, asc->IsRejectInActivateDeviceReq(device, param.subrate));

    // 星闪双设备场景拒绝非出声设备的提速请求
    SetMockBtOut(false);
    asc->activeSinkDevice_ = coDevice;
    param.subrate = NLSTK_DEFAULT_SUBRATE;
    EXPECT_EQ(true, asc->IsRejectInActivateDeviceReq(device, param.subrate));

    delete asc;
    HILOGI("IsRejectInActivateDeviceReq_002 end");
}

/**
 * @tc.name: ProcessStartPlayingEvent_Sync_001
 * @tc.desc: 双耳一播一闲时起播事件给组内两耳登记起播结果，空闲耳挂起不直接起播，播放耳进入重配
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessStartPlayingEvent_Sync_001, TestSize.Level1)
{
    HILOGI("ProcessStartPlayingEvent_Sync_001 start");
    // 本例需要组内可见第二只耳机（单切双判定），结束即关闭，不影响其余用例
    SetMockCdsmCoMemberEnabled(true);
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    QosM::GetInstance().ClearQosM(device);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);

    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.streamType_ = AUDIO_STREAM_MUSIC;
    asc->ProcessStartPlayingEvent(event);

    // 组内两耳都已登记起播结果
    EXPECT_EQ(true, asc->streamResultMap_[device.GetAddress()].count(AUDIO_STREAM_MUSIC) > 0);
    EXPECT_EQ(true, asc->streamResultMap_[coDevice.GetAddress()].count(AUDIO_STREAM_MUSIC) > 0);
    // 空闲耳挂起等待同步，不直接起播
    EXPECT_EQ(false, asc->IsStreamExists(coDevice, AUDIO_STREAM_MUSIC));
    // 播放耳重复起播同流走重配链路
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_STOPPING, asc->GetASCStatus(device));

    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().ClearQosM(coDevice);
    SetMockCdsmCoMemberEnabled(false);
    delete asc;
    HILOGI("ProcessStartPlayingEvent_Sync_001 end");
}

/**
 * @tc.name: SyncWhenConnect_Sync_001
 * @tc.desc: 空闲耳机连接后同步在播耳机的流表与起播结果，对端未在播或本端未连接时不动作
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SyncWhenConnect_Sync_001, TestSize.Level1)
{
    HILOGI("SyncWhenConnect_Sync_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);

    // 对端在播且本端已连接：同步流表并登记本端起播结果
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_GAME);
    asc->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    asc->SyncWhenConnect(coDevice);
    EXPECT_EQ(true, asc->IsStreamExists(coDevice, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(true, asc->streamResultMap_[coDevice.GetAddress()].count(AUDIO_STREAM_GAME) > 0);
    EXPECT_EQ(NL_NO_ERROR, asc->streamResultMap_[coDevice.GetAddress()][AUDIO_STREAM_GAME].startPlayingResult);

    // 对端未在播时不同步
    ASCService *asc2 = new ASCService();
    asc2->AddConnectDevices(device);
    asc2->AddConnectDevices(coDevice);
    asc2->SetASCStatus(device, NL_SLE_ASC_CREATED);
    asc2->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc2->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    asc2->SyncWhenConnect(coDevice);
    EXPECT_EQ(false, asc2->IsStreamExists(coDevice, AUDIO_STREAM_MUSIC));

    // 本端未连接时不同步
    ASCService *asc3 = new ASCService();
    asc3->AddConnectDevices(device);
    asc3->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc3->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc3->SyncWhenConnect(coDevice);
    EXPECT_EQ(false, asc3->IsStreamExists(coDevice, AUDIO_STREAM_MUSIC));

    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().ClearQosM(coDevice);
    delete asc;
    delete asc2;
    delete asc3;
    HILOGI("SyncWhenConnect_Sync_001 end");
}

/**
 * @tc.name: SyncWhenStartPlaying_Gate_001
 * @tc.desc: 单切双同步只在播放耳与空闲耳同时在场且播放耳确实在播时触发
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SyncWhenStartPlaying_Gate_001, TestSize.Level1)
{
    HILOGI("SyncWhenStartPlaying_Gate_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_GAME);
    asc->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);

    // 播放耳与空闲耳齐备：触发对空闲耳的同步
    asc->SyncWhenStartPlaying(true, &device, &coDevice);
    EXPECT_EQ(true, asc->IsStreamExists(coDevice, AUDIO_STREAM_MUSIC));

    // 缺播放耳时不触发
    ASCService *asc2 = new ASCService();
    asc2->AddConnectDevices(device);
    asc2->AddConnectDevices(coDevice);
    asc2->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc2->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc2->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    asc2->SyncWhenStartPlaying(true, nullptr, &coDevice);
    EXPECT_EQ(false, asc2->IsStreamExists(coDevice, AUDIO_STREAM_MUSIC));

    // 非单切双场景不触发
    asc2->SyncWhenStartPlaying(false, &device, &coDevice);
    EXPECT_EQ(false, asc2->IsStreamExists(coDevice, AUDIO_STREAM_MUSIC));

    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().ClearQosM(coDevice);
    delete asc;
    delete asc2;
    HILOGI("SyncWhenStartPlaying_Gate_001 end");
}

/**
 * @tc.name: JudgeQosWhenStopPlaying_001
 * @tc.desc: 停流按流数量与出声设备判定：出声设备最后一流延迟停、多流只摘流、非出声设备立即停
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, JudgeQosWhenStopPlaying_001, TestSize.Level1)
{
    HILOGI("JudgeQosWhenStopPlaying_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    QosM::GetInstance().ClearQosM(device);
    asc->AddConnectDevices(device);
    CdsmService::GetService()->cdsmList_.Clear();

    // 出声设备停最后一流：停流但延迟释放链路
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc->activeSinkDevice_ = device;
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    bool isDelayStop = false;
    bool isStopStream = false;
    bool isNeedReconfig = false;
    asc->JudgeQosWhenStopPlaying(device, AUDIO_STREAM_MUSIC, isDelayStop, isStopStream, isNeedReconfig);
    EXPECT_EQ(true, isStopStream);
    EXPECT_EQ(true, isDelayStop);
    EXPECT_EQ(false, isNeedReconfig);

    // 非出声设备停流：立即停止不延迟
    ASCService *asc2 = new ASCService();
    asc2->AddConnectDevices(device);
    asc2->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc2->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    isDelayStop = false;
    isStopStream = false;
    isNeedReconfig = false;
    asc2->JudgeQosWhenStopPlaying(device, AUDIO_STREAM_MUSIC, isDelayStop, isStopStream, isNeedReconfig);
    EXPECT_EQ(true, isStopStream);
    EXPECT_EQ(false, isDelayStop);

    // 多流场景停一流：只从列表摘除本流，剩余流保留
    ASCService *asc3 = new ASCService();
    asc3->AddConnectDevices(device);
    asc3->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc3->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc3->GetStartedStreamList(device).push_back(AUDIO_STREAM_GAME);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    isDelayStop = false;
    isStopStream = false;
    isNeedReconfig = false;
    asc3->JudgeQosWhenStopPlaying(device, AUDIO_STREAM_MUSIC, isDelayStop, isStopStream, isNeedReconfig);
    EXPECT_EQ(true, isStopStream);
    EXPECT_EQ(false, asc3->IsStreamExists(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(true, asc3->IsStreamExists(device, AUDIO_STREAM_GAME));

    // 组内还有其他业务时不判定整流停止
    ASCService *asc4 = new ASCService();
    asc4->AddConnectDevices(device);
    asc4->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc4->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_3);
    isDelayStop = false;
    isStopStream = false;
    isNeedReconfig = false;
    asc4->JudgeQosWhenStopPlaying(device, AUDIO_STREAM_MUSIC, isDelayStop, isStopStream, isNeedReconfig);
    EXPECT_EQ(false, isStopStream);
    EXPECT_EQ(false, isDelayStop);
    EXPECT_EQ(false, asc4->IsStreamExists(device, AUDIO_STREAM_MUSIC));

    // 设备在播但该流未开时直接返回不处理
    ASCService *asc5 = new ASCService();
    asc5->AddConnectDevices(device);
    asc5->SetASCStatus(device, NL_SLE_ASC_STARTED);
    isDelayStop = true;
    isStopStream = false;
    isNeedReconfig = false;
    asc5->JudgeQosWhenStopPlaying(device, AUDIO_STREAM_MUSIC, isDelayStop, isStopStream, isNeedReconfig);
    EXPECT_EQ(true, isDelayStop);
    EXPECT_EQ(false, isStopStream);

    QosM::GetInstance().ClearQosM(device);
    delete asc;
    delete asc2;
    delete asc3;
    delete asc4;
    delete asc5;
    HILOGI("JudgeQosWhenStopPlaying_001 end");
}

/**
 * @tc.name: HandleChangeFrameType_001
 * @tc.desc: 通话自动变帧逐个推进组内已连接在播成员，未就绪成员跳过且每次只推进一个
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, HandleChangeFrameType_001, TestSize.Level1)
{
    HILOGI("HandleChangeFrameType_001 start");
    // 裸进程下栈初始化不成功，管理器的建适配器链不会随启动执行；这里在用例内完成
    // 注册并触发一次（注册随用例首次执行生效，不引入全局静态初始化），
    // 只创建进程内对象（mock 适配器+状态机），不触碰协议栈
    static const ClassRegister sleAdapterRegister(ADAPTER_NAME_SLE, []() -> void * { return new SleAdapter(); });
    SleServiceManager *sleManager = SleServiceManager::GetInstance();
    if (sleManager->GetAdapter(SleTransport::ADAPTER_SLE) == nullptr) {
        sleManager->CreateAdapters();
    }
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    uint32_t groupId = CdsmService::GetService()->CdsmCreateGroup(device, {device, coDevice});
    asc->activeSinkDevice_ = device;
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);

    AscAutorateInfo autorateInfo {};
    autorateInfo.ascBitrate.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_UP;
    AscPhyStatus phyStarted {};
    phyStarted.addr = device.GetAddress();
    phyStarted.frameChangeState = NL_SLE_ASC_INIT;
    AscPhyStatus phyCoStarted {};
    phyCoStarted.addr = coDevice.GetAddress();
    phyCoStarted.frameChangeState = NL_SLE_ASC_INIT;
    autorateInfo.phyStatusList = {phyStarted, phyCoStarted};
    asc->ascAutorateMap_[groupId] = autorateInfo;

    // 组内首个就绪成员被推进到设置中，其余成员保持待处理
    asc->HandleChangeFrameType();
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState);
    EXPECT_EQ(NL_SLE_ASC_INIT, asc->ascAutorateMap_[groupId].phyStatusList[1].frameChangeState);

    // 未在播成员被跳过，推进下一个就绪成员
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState = NL_SLE_ASC_INIT;
    asc->HandleChangeFrameType();
    EXPECT_EQ(NL_SLE_ASC_INIT, asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState);
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->ascAutorateMap_[groupId].phyStatusList[1].frameChangeState);

    // 降档方向同样可推进
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState = NL_SLE_ASC_INIT;
    asc->ascAutorateMap_[groupId].phyStatusList[1].frameChangeState = NL_SLE_ASC_SETTED;
    asc->ascAutorateMap_[groupId].ascBitrate.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_DOWN;
    asc->HandleChangeFrameType();
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState);

    delete asc;
    HILOGI("HandleChangeFrameType_001 end");
}

/**
 * @tc.name: IsAllCosetFrameTypeChangedSucc_001
 * @tc.desc: 组内全部在播成员变帧完成才算成功，存在未完成成员即失败，未在播成员不参与判定
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsAllCosetFrameTypeChangedSucc_001, TestSize.Level1)
{
    HILOGI("IsAllCosetFrameTypeChangedSucc_001 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    uint32_t groupId = CdsmService::GetService()->CdsmCreateGroup(device, {device, coDevice});
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);

    AscAutorateInfo autorateInfo {};
    AscPhyStatus phyStarted {};
    phyStarted.addr = device.GetAddress();
    phyStarted.frameChangeState = NL_SLE_ASC_SETTED;
    AscPhyStatus phyCoStarted {};
    phyCoStarted.addr = coDevice.GetAddress();
    phyCoStarted.frameChangeState = NL_SLE_ASC_SETTED;
    autorateInfo.phyStatusList = {phyStarted, phyCoStarted};
    asc->ascAutorateMap_[groupId] = autorateInfo;

    // 全部成员完成变帧
    EXPECT_EQ(true, asc->IsAllCosetFrameTypeChangedSucc(groupId));

    // 存在未完成成员
    asc->ascAutorateMap_[groupId].phyStatusList[1].frameChangeState = NL_SLE_ASC_SETTING;
    EXPECT_EQ(false, asc->IsAllCosetFrameTypeChangedSucc(groupId));

    // 未在播成员不参与判定
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(true, asc->IsAllCosetFrameTypeChangedSucc(groupId));

    // 未知组返回失败
    EXPECT_EQ(false, asc->IsAllCosetFrameTypeChangedSucc(groupId + 1));

    delete asc;
    HILOGI("IsAllCosetFrameTypeChangedSucc_001 end");
}

/**
 * @tc.name: DeviceReprotDelayCheck_CoSet_001
 * @tc.desc: 第二只耳机未就绪时延迟上报连接，就绪后取消对端延迟并补报双方连接
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeviceReprotDelayCheck_CoSet_001, TestSize.Level1)
{
    HILOGI("DeviceReprotDelayCheck_CoSet_001 start");
    // 本例需要组内可见第二只耳机（延迟上报判定），结束即关闭，不影响其余用例
    SetMockCdsmCoMemberEnabled(true);
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);

    // 合作集对端尚未连接：进入延迟上报
    asc->DeviceReprotDelayCheck(device);
    EXPECT_EQ(true, asc->IsConnRptDelaying(device));

    // 对端已连接且处于延迟中：取消延迟并补报双方（补报后发起建流，状态推进到流创建中）
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTING);
    asc->SetConnRptDelayingFlag(coDevice, true);
    asc->DeviceReprotDelayCheck(device);
    EXPECT_EQ(false, asc->IsConnRptDelaying(coDevice));
    EXPECT_EQ(NL_SLE_ASC_CREATING, asc->GetASCStatus(coDevice));

    asc->SetConnRptDelayingFlag(device, false);
    SetMockCdsmCoMemberEnabled(false);
    delete asc;
    HILOGI("DeviceReprotDelayCheck_CoSet_001 end");
}

/**
 * @tc.name: ProcessSetActiveSinkDeviceEvent_FormerRecord_001
 * @tc.desc: 切换出声设备时迁移上次播放记录到新设备，空流类型请求先补延迟停且不切设备
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessSetActiveSinkDeviceEvent_FormerRecord_001, TestSize.Level1)
{
    HILOGI("ProcessSetActiveSinkDeviceEvent_FormerRecord_001 start");
    // 本例需要组内可见请求设备自身（在席成员判定），结束即关闭，不影响其余用例
    SetMockCdsmCoMemberEnabled(true);
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);

    // 上次播放记录挂在旧出声设备上，切换后记录迁移到新出声设备
    asc->activeSinkDevice_ = coDevice;
    asc->formerPlayRecord_.addr = coDevice;
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.streamTypeBitMap_ = 1;
    asc->ProcessSetActiveSinkDeviceEvent(event);
    EXPECT_EQ(deviceStr, asc->activeSinkDevice_.GetAddress());
    EXPECT_EQ(coDeviceStr, asc->formerSinkDevice_.GetAddress());
    EXPECT_EQ(deviceStr, asc->formerPlayRecord_.addr.GetAddress());

    // 上次播放记录不在旧出声设备上时不迁移
    ASCService *asc2 = new ASCService();
    asc2->AddConnectDevices(device);
    asc2->AddConnectDevices(coDevice);
    asc2->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc2->activeSinkDevice_ = coDevice;
    asc2->formerPlayRecord_.addr = device;
    asc2->ProcessSetActiveSinkDeviceEvent(event);
    EXPECT_EQ(deviceStr, asc2->formerPlayRecord_.addr.GetAddress());

    // 空流类型请求不切出声设备；处于延迟停流时先补执行停流并清延迟标记
    ASCService *asc3 = new ASCService();
    asc3->AddConnectDevices(device);
    asc3->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc3->SetStopDelayingFlag(device, true);
    ASCMessage noneEvent {};
    noneEvent.dev_ = device.GetAddress();
    noneEvent.streamTypeBitMap_ = AUDIO_STREAM_NONE;
    asc3->ProcessSetActiveSinkDeviceEvent(noneEvent);
    EXPECT_EQ(true, asc3->activeSinkDevice_.GetAddress().empty());
    EXPECT_EQ(false, asc3->IsStopDelaying(device));

    SetMockCdsmCoMemberEnabled(false);
    delete asc;
    delete asc2;
    delete asc3;
    HILOGI("ProcessSetActiveSinkDeviceEvent_FormerRecord_001 end");
}

/**
 * @tc.name: ASCUtilsGetDoubleBpsBitIndexByBps_001
 * @tc.desc: 双声道码率到位图索引的映射与非法值兜底
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtilsGetDoubleBpsBitIndexByBps_001, TestSize.Level1)
{
    HILOGI("ASCUtilsGetDoubleBpsBitIndexByBps_001 enter");
    const uint8_t chanD = static_cast<uint8_t>(ASC_CHANNEL_DOUBLE);
    EXPECT_EQ(L2HC_BPS_D_96_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_96)));
    EXPECT_EQ(L2HC_BPS_D_192_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_192)));
    EXPECT_EQ(L2HC_BPS_D_320_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_320)));
    EXPECT_EQ(L2HC_BPS_D_640_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_640)));
    EXPECT_EQ(L2HC_BPS_D_960_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_960)));
    EXPECT_EQ(L2HC_BPS_D_1500_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_1500)));
    EXPECT_EQ(L2HC_BPS_D_2300_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_2300)));
    EXPECT_EQ(L2HC_BPS_D_4600_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_4600)));
    // 非法/单声道档位值兜底320k双声道档
    EXPECT_EQ(L2HC_BPS_D_320_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(static_cast<uint16_t>(BPS_48)));
    EXPECT_EQ(L2HC_BPS_D_320_BIT, ASCUtils::GetDoubleBpsBitIndexByBps(0));
    EXPECT_EQ(L2HC_BPS_D_320_BIT, ASCUtils::GetBpsBitIndexByBps(55, chanD));
    HILOGI("ASCUtilsGetDoubleBpsBitIndexByBps_001 end");
}

/**
 * @tc.name: ASCUtilsGetBpsBitIndexByBps_002
 * @tc.desc: GetBpsBitIndexByBps按channelConf分派到双/单声道映射
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtilsGetBpsBitIndexByBps_002, TestSize.Level1)
{
    HILOGI("ASCUtilsGetBpsBitIndexByBps_002 enter");
    const uint8_t chanD = static_cast<uint8_t>(ASC_CHANNEL_DOUBLE);
    const uint8_t chanS = static_cast<uint8_t>(ASC_CHANNEL_SINGLE);
    // 同一码率在双/单声道下的索引不同
    EXPECT_EQ(L2HC_BPS_D_96_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_96), chanD));
    EXPECT_EQ(L2HC_BPS_S_96_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_96), chanS));
    EXPECT_EQ(L2HC_BPS_D_320_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_320), chanD));
    EXPECT_EQ(L2HC_BPS_S_320_BIT, ASCUtils::GetBpsBitIndexByBps(static_cast<uint16_t>(BPS_320), chanS));
    // 非法值兜底: 双声道320k，单声道64k
    EXPECT_EQ(L2HC_BPS_D_320_BIT, ASCUtils::GetBpsBitIndexByBps(0, chanD));
    EXPECT_EQ(L2HC_BPS_S_64_BIT, ASCUtils::GetBpsBitIndexByBps(0, chanS));
    // 非Double取值按单声道处理
    EXPECT_EQ(L2HC_BPS_S_64_BIT, ASCUtils::GetBpsBitIndexByBps(0, 0xFF));
    HILOGI("ASCUtilsGetBpsBitIndexByBps_002 end");
}

/**
 * @tc.name: ASCUtilsGetEncodeSoundChannelNum_001
 * @tc.desc: 编码声道数仅在双声道模式下为1
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtilsGetEncodeSoundChannelNum_001, TestSize.Level1)
{
    HILOGI("ASCUtilsGetEncodeSoundChannelNum_001 enter");
    EXPECT_EQ(1, ASCUtils::GetEncodeSoundChannelNum(static_cast<uint8_t>(ASC_CHANNEL_DOUBLE)));
    EXPECT_EQ(0, ASCUtils::GetEncodeSoundChannelNum(static_cast<uint8_t>(ASC_CHANNEL_SINGLE)));
    EXPECT_EQ(0, ASCUtils::GetEncodeSoundChannelNum(0xFF));
    HILOGI("ASCUtilsGetEncodeSoundChannelNum_001 end");
}

/**
 * @tc.name: ASCUtilsGetCustomizeDownChannelNum_001
 * @tc.desc: 单播媒体双声道下行通道数固定为1
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ASCUtilsGetCustomizeDownChannelNum_001, TestSize.Level1)
{
    HILOGI("ASCUtilsGetCustomizeDownChannelNum_001 enter");
    const uint8_t chanD = static_cast<uint8_t>(ASC_CHANNEL_DOUBLE);
    const uint8_t chanS = static_cast<uint8_t>(ASC_CHANNEL_SINGLE);
    const uint8_t mediaCodec = static_cast<uint8_t>(ASC_CODEC_ID_L2HC);
    const uint8_t voiceCodec = static_cast<uint8_t>(ASC_CODEC_ID_L2HC_VOICE);
    // 媒体单播双声道固定1格
    EXPECT_EQ(1, ASCUtils::GetCustomizeDownChannelNum(NLSTK_ACTM_SINK_POINT, mediaCodec, chanD));
    EXPECT_EQ(1, ASCUtils::GetCustomizeDownChannelNum(NLSTK_ACTM_ALL_POINT, mediaCodec, chanD));
    // 单声道媒体维持2格
    EXPECT_EQ(2, ASCUtils::GetCustomizeDownChannelNum(NLSTK_ACTM_SINK_POINT, mediaCodec, chanS));
    EXPECT_EQ(2, ASCUtils::GetCustomizeDownChannelNum(NLSTK_ACTM_ALL_POINT, mediaCodec, chanS));
    // 通话组播不受双声道影响
    EXPECT_EQ(1, ASCUtils::GetCustomizeDownChannelNum(NLSTK_ACTM_SINK_POINT, voiceCodec, chanD));
    EXPECT_EQ(1, ASCUtils::GetCustomizeDownChannelNum(NLSTK_ACTM_ALL_POINT, voiceCodec, chanS));
    // 源点位不需要编码
    EXPECT_EQ(0, ASCUtils::GetCustomizeDownChannelNum(NLSTK_ACTM_SOURCE_POINT, mediaCodec, chanD));
    HILOGI("ASCUtilsGetCustomizeDownChannelNum_001 end");
}

/**
 * @tc.name: ChooseBps_002
 * @tc.desc: 双声道交集为空时兜底必选320k双声道档
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChooseBps_002, TestSize.Level1)
{
    HILOGI("ChooseBps_002 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = static_cast<uint8_t>(ASC_CODEC_ID_L2HC);
    // 仅bit0(非法档)，与任一Qos档位表交集为空
    prop.ability.codec[0].param.l2hcParam.bps = 1;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    uint64_t bpsRange = 0;
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.pointType = NLSTK_ACTM_SOURCE_POINT;
    paramIn.codecId = static_cast<uint8_t>(ASC_CODEC_ID_L2HC);
    paramIn.qos = NL_SLE_QOS_2;
    uint64_t result = asc->ChooseBps(device, paramIn, static_cast<uint8_t>(ASC_CHANNEL_DOUBLE), bpsRange);
    EXPECT_EQ(static_cast<uint64_t>(L2HC_BPS_D_320), bpsRange);
    EXPECT_EQ(static_cast<uint64_t>(L2HC_BPS_D_320_BIT), result);
    delete asc;
    HILOGI("ChooseBps_002 end");
}

/**
 * @tc.name: GetUsableSBps_001
 * @tc.desc: 单声道特性: GetUsableSBps 各QoS档位的单声道位图（单设备/非vendor场景）
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetUsableSBps_001, TestSize.Level1)
{
    HILOGI("GetUsableSBps_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AudioStreamType musicStream = AUDIO_STREAM_MUSIC;
    // 单设备且非vendor设备：QOS1/8砍去4.6M档位
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS1_NO_4600), asc->GetUsableSBps(device, NL_SLE_QOS_1, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS1_NO_4600), asc->GetUsableSBps(device, NL_SLE_QOS_8, musicStream));
    // QOS10 沿用双副门控，不含非vendor砍4.6M判断
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS1), asc->GetUsableSBps(device, NL_SLE_QOS_10, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS2), asc->GetUsableSBps(device, NL_SLE_QOS_2, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS2), asc->GetUsableSBps(device, NL_SLE_QOS_9, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS4), asc->GetUsableSBps(device, NL_SLE_QOS_4, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS5), asc->GetUsableSBps(device, NL_SLE_QOS_5, musicStream));
    // 非视频流/视频流分别走BPS_QOS7/BPS_QOS7_VIDEO
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS7), asc->GetUsableSBps(device, NL_SLE_QOS_7, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS7_VIDEO), asc->GetUsableSBps(device, NL_SLE_QOS_7, AUDIO_STREAM_VIDEO));
    // 非音频Qos返回0
    EXPECT_EQ(static_cast<uint64_t>(0), asc->GetUsableSBps(device, NL_SLE_QOS_3, musicStream));
    delete asc;
    HILOGI("GetUsableSBps_001 end");
}

/**
 * @tc.name: GetUsableDBps_001
 * @tc.desc: 双声道特性: GetUsableDBps_001 各QoS档位的单声道位图（单设备/非vendor场景）
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetUsableDBps_001, TestSize.Level1)
{
    HILOGI("GetUsableDBps_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    AudioStreamType musicStream = AUDIO_STREAM_MUSIC;
    // 单设备且非vendor设备：QOS1/8砍去4.6M档位
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS1_NO_4600_D), asc->GetUsableDBps(device, NL_SLE_QOS_1, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS1_NO_4600_D), asc->GetUsableDBps(device, NL_SLE_QOS_8, musicStream));
    // QOS10 与 QOS1/8 同组门控，双声道最高支持2.3M
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS1_NO_4600_D), asc->GetUsableDBps(device, NL_SLE_QOS_10, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS2_D), asc->GetUsableDBps(device, NL_SLE_QOS_2, musicStream));
    // 通话QOS9双声道使用专用BPS_QOS9_D
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS9_D), asc->GetUsableDBps(device, NL_SLE_QOS_9, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS4_D), asc->GetUsableDBps(device, NL_SLE_QOS_4, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS5_D), asc->GetUsableDBps(device, NL_SLE_QOS_5, musicStream));
    // 非视频流/视频流分别走BPS_QOS7_D/BPS_QOS7_D_VIDEO
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS7_D), asc->GetUsableDBps(device, NL_SLE_QOS_7, musicStream));
    EXPECT_EQ(static_cast<uint64_t>(BPS_QOS7_D_VIDEO), asc->GetUsableDBps(device, NL_SLE_QOS_7, AUDIO_STREAM_VIDEO));
    // 非音频Qos返回0
    EXPECT_EQ(static_cast<uint64_t>(0), asc->GetUsableDBps(device, NL_SLE_QOS_3, musicStream));
    delete asc;
    HILOGI("GetUsableDBps_001 end");
}

/**
 * @tc.name: GetDBpsStartIndex_001
 * @tc.desc: 双声道特性: GetDBpsStartIndex_001(低码率保护按双声部位域判断)
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetDBpsStartIndex_001, TestSize.Level1)
{
    HILOGI("GetDBpsStartIndex_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    uint8_t codecId = static_cast<uint8_t>(ASC_CODEC_ID_L2HC);
    // 构造起播记录: 同设备/同Qos/同codec且在保护时间内
    asc->formerPlayRecord_.addr = asc->GetReportAddr(device);
    asc->formerPlayRecord_.qos = NL_SLE_QOS_1;
    asc->formerPlayRecord_.codecId = codecId;
    asc->formerPlayRecord_.timeStamp = time(nullptr);

    // 上次停流为96k/192k双声道档(bit22/24<=D_192_BIT): 本次按192k双声道起播
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_D_96_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_D_192_BIT),
        asc->GetDBpsStartIndex(device, L2HC_BPS_D_96, codecId, NL_SLE_QOS_1));
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_D_192_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_D_192_BIT),
        asc->GetDBpsStartIndex(device, L2HC_BPS_D_192, codecId, NL_SLE_QOS_1));
    // 上次停流为320k双声道档(bit26>D_192_BIT): 本次按320k双声道起播
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_D_320_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_D_320_BIT),
        asc->GetDBpsStartIndex(device, L2HC_BPS_D_320, codecId, NL_SLE_QOS_1));

    // 非低码率保护场景: 位图含320k双声道档则固定320k起播
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_D_4600_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_D_320_BIT),
        asc->GetDBpsStartIndex(device, L2HC_BPS_D_320 | L2HC_BPS_D_192, codecId, NL_SLE_QOS_1));
    // 否则取位图最高档
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_D_192_BIT),
        asc->GetDBpsStartIndex(device, L2HC_BPS_D_96 | L2HC_BPS_D_192, codecId, NL_SLE_QOS_1));
    delete asc;
    HILOGI("GetDBpsStartIndex_001 end");
}

/**
 * @tc.name: GetSBpsStartIndex_001
 * @tc.desc: 双声道特性: GetDBpsStartIndex_001(低码率保护按双声部位域判断)
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetSBpsStartIndex_001, TestSize.Level1)
{
    HILOGI("GetSBpsStartIndex_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    uint8_t codecId = static_cast<uint8_t>(ASC_CODEC_ID_L2HC);
    // 构造起播记录: 同设备/同Qos/同codec且在保护时间内
    asc->formerPlayRecord_.addr = asc->GetReportAddr(device);
    asc->formerPlayRecord_.qos = NL_SLE_QOS_1;
    asc->formerPlayRecord_.codecId = codecId;
    asc->formerPlayRecord_.timeStamp = time(nullptr);

    // 上次停流为96k/160k单声道档: 本次按原档位起播
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_S_96_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_S_96_BIT),
        asc->GetSBpsStartIndex(device, L2HC_BPS_S_96, codecId, NL_SLE_QOS_1));
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_S_160_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_S_160_BIT),
        asc->GetSBpsStartIndex(device, L2HC_BPS_S_160, codecId, NL_SLE_QOS_1));
    // 上次停流为双声道低码率档(bit22/24落在双声道低码率区间): 映射到96k/160k单声道起播
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_D_96_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_S_96_BIT),
        asc->GetSBpsStartIndex(device, L2HC_BPS_S_96, codecId, NL_SLE_QOS_1));
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_D_192_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_S_160_BIT),
        asc->GetSBpsStartIndex(device, L2HC_BPS_S_160, codecId, NL_SLE_QOS_1));

    // 非低码率保护场景: 位图含320k/160k单声道档则固定该档起播
    asc->formerPlayRecord_.autoRateBpsBit = static_cast<uint8_t>(L2HC_BPS_D_4600_BIT);
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_S_320_BIT),
        asc->GetSBpsStartIndex(device, L2HC_BPS_S_320 | L2HC_BPS_S_160, codecId, NL_SLE_QOS_1));
    // 否则取位图最高档
    EXPECT_EQ(static_cast<uint8_t>(L2HC_BPS_S_160_BIT),
        asc->GetSBpsStartIndex(device, L2HC_BPS_S_160 | L2HC_BPS_S_96, codecId, NL_SLE_QOS_1));
    delete asc;
    HILOGI("GetSBpsStartIndex_001 end");
}

/**
 * @tc.name: SelectCodecChannelPolicy_001
 * @tc.desc: 双声道特性: 对端声明双声道能力时优先协商双声道，声明单声道时回退单声道
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecChannelPolicy_001, TestSize.Level1)
{
    HILOGI("SelectCodecChannelPolicy_001 enter");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->AddConnectDevices(device);
    std::vector<AscProp> properties {};
    AscProp prop {};
    prop.ability.codecNum = 1;
    prop.ability.codec[0].codecId = ASC_L2HC_CODEC.codecId;
    prop.ability.codec[0].companyId = ASC_L2HC_CODEC.companyId;
    prop.ability.codec[0].vendorId = ASC_L2HC_CODEC.vendorId;
    // 对端仅声明双声道能力， 与本地L2HC能力(单|双)交集为双声道
    prop.ability.codec[0].param.l2hcParam.channel = ASC_CHANNEL_DOUBLE;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    AscCodecIdKey codec = ASC_L2HC_CODEC;
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.qos = NL_SLE_QOS_1;
    EXPECT_EQ(static_cast<uint8_t>(ASC_CHANNEL_DOUBLE), asc->SelectCodecChannelPolicy(device, codec, paramIn));

    // 对端仅声明单声道能力: 交集回退单声道
    prop.ability.codec[0].param.l2hcParam.channel = ASC_CHANNEL_SINGLE;
    properties.clear();
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    EXPECT_EQ(static_cast<uint8_t>(ASC_CHANNEL_SINGLE), asc->SelectCodecChannelPolicy(device, codec, paramIn));

    // 对端未保存任何属性: 交集为0, 兜底单声道
    asc->SaveProperty(device, std::vector<AscProp> {});
    EXPECT_EQ(static_cast<uint8_t>(ASC_CHANNEL_SINGLE), asc->SelectCodecChannelPolicy(device, codec, paramIn));
    delete asc;
    HILOGI("SelectCodecChannelPolicy_001 end");
}

namespace {
// 裸进程下 SleServiceManager 的建链不会随启动执行；用例内补齐进程内适配器
// （只创建 mock 适配器对象，不触碰协议栈），注册随首次用例执行生效。
void EnsureSleAdapterForAscTest()
{
    static const ClassRegister sleAdapterRegister(ADAPTER_NAME_SLE, []() -> void * { return new SleAdapter(); });
    SleServiceManager *sleManager = SleServiceManager::GetInstance();
    if (sleManager->GetAdapter(SleTransport::ADAPTER_SLE) == nullptr) {
        sleManager->CreateAdapters();
    }
}

SleAdapter *GetAscTestSleAdapter()
{
    return static_cast<SleAdapter *>(SleInterfaceManager::GetInstance()->GetAdapter(SleTransport::ADAPTER_SLE));
}

// 记录适配器上报的断链地址，用于断言"下线最早设备"等路径实际断开了哪些设备
class AscDisconnectSpy : public ISlePeripheralCallback {
public:
    void OnAcbStateChanged(const RawAddress &device, int state, int reason) override
    {
        (void)state;
        (void)reason;
        disconnectedAddrList_.push_back(device.GetAddress());
    }

    size_t CountOf(const std::string &addr) const
    {
        size_t count = 0;
        for (const auto &item : disconnectedAddrList_) {
            if (item == addr) {
                count++;
            }
        }
        return count;
    }

    void Clear()
    {
        disconnectedAddrList_.clear();
    }

    std::vector<std::string> disconnectedAddrList_;
};

void AddAscConnectedDev(ASCService *asc, const RawAddress &device, time_t connectTime, bool isLeft)
{
    ASCService::ASCConnectedDev connDev {};
    connDev.dev = device;
    connDev.time = connectTime;
    connDev.isLeft = isLeft;
    asc->connectedDev_.EnsureInsert(device.GetAddress(), connDev);
}

AscAutorateInfo BuildAscAutorateInfo(uint8_t direction, const std::vector<std::string> &addrList,
    uint8_t frameChangeState)
{
    AscAutorateInfo autorateInfo {};
    autorateInfo.ascBitrate.direction = direction;
    autorateInfo.ascBitrate.qosIndex = static_cast<uint8_t>(NL_SLE_QOS_3);
    autorateInfo.ascBitrate.labelId = 5;
    autorateInfo.ascBitrate.downBitrate = static_cast<uint16_t>(BPS_64);
    autorateInfo.changeDSPBitState = 0;
    autorateInfo.isGroupFrameChangeSucc = false;
    for (const auto &addr : addrList) {
        AscPhyStatus phyStatus {};
        phyStatus.addr = addr;
        phyStatus.frameChangeState = frameChangeState;
        autorateInfo.phyStatusList.emplace_back(phyStatus);
    }
    return autorateInfo;
}

// 记录音频框架收到的虚拟设备增删回调次数，用于验证"缓存缺席也上报"
class AscVirtualDeviceRecordStub : public InterfaceASCCallback {
public:
    void OnAudioControlComplete(const NearlinkRawAddress &device, const NearlinkASCAudioControlResult &result) override
    {
        (void)device;
        (void)result;
    }

    void OnAddSleAudioDevice(const NearlinkRawAddress &device, uint32_t streamType, int32_t mediaVolume,
        int32_t callVolume) override
    {
        (void)device;
        (void)streamType;
        (void)mediaVolume;
        (void)callVolume;
    }

    void OnDeleteSleAudioDevice(const NearlinkRawAddress &device) override
    {
        (void)device;
    }

    void OnSleAudioDeviceActionChanged(const NearlinkRawAddress &device,
        const NearlinkASCAudioStreamInfo &streamInfo, int action) override
    {
        (void)device;
        (void)streamInfo;
        (void)action;
    }

    void OnAddSleVirtualAudioDevice(const NearlinkRawAddress &device, AudioStreamType streamType) override
    {
        (void)device;
        (void)streamType;
        addCount_++;
    }

    void OnDeleteSleVirtualAudioDevice(const NearlinkRawAddress &device) override
    {
        (void)device;
        deleteCount_++;
    }

    int addCount_ = 0;
    int deleteCount_ = 0;
};

AscQosmInfo BuildAscQosmInfo(uint8_t codecId, uint16_t gHandle, uint16_t connHandle, uint16_t bufNum)
{
    AscQosmInfo info {};
    info.codecId = codecId;
    info.companyId = ASC_COMPANY_ID_STANDARD;
    info.vendorId = ASC_VENDOR_ID_STANDARD;
    info.version = ASC_L2HC_VERSION_STANDARD;
    info.gHandle = gHandle;
    info.connHandle = connHandle;
    info.bufNum = bufNum;
    info.bps = static_cast<uint16_t>(BPS_96);
    info.isUpdated = true;
    return info;
}
}

/**
 * @tc.name: DeviceBookkeeping_002
 * @tc.desc: 已连接设备下线按"最早且未在播且非出声设备"选取，合作集对端一并断开；删除设备按设备对象匹配
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DeviceBookkeeping_002, TestSize.Level1)
{
    HILOGI("DeviceBookkeeping_002 start");
    EnsureSleAdapterForAscTest();
    SleAdapter *adapter = GetAscTestSleAdapter();
    ASSERT_NE(nullptr, adapter);
    AscDisconnectSpy spy;
    adapter->RegisterSlePeripheralCallback(spy);

    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();

    // 在播设备不可下线，空闲设备才能被选中；合作集对端随选中设备一起断开
    AddAscConnectedDev(asc, coDevice, 100, false);
    AddAscConnectedDev(asc, device, 300, false);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc->DeleteEarliestDevice();
    std::vector<std::string> firstList = spy.disconnectedAddrList_;

    // 组内设备都在播时没有可下线目标，仍按接口约定断开一次空地址
    ASCService *ascPlaying = new ASCService();
    ascPlaying->AddConnectDevices(device);
    ascPlaying->SetASCStatus(device, NL_SLE_ASC_STARTED);
    spy.Clear();
    ascPlaying->DeleteEarliestDevice();
    size_t emptyAddrCount = spy.CountOf("");

    // 删除设备按设备对象匹配：命中即移除，重复删除与未连接设备都是空操作
    asc->DeleteConnectDevices(device);
    bool deviceStillConnected = asc->IsConnected(device);
    bool coDeviceStillConnected = asc->IsConnected(coDevice);
    asc->DeleteConnectDevices(device);

    // 先注销观察者再做断言：断言失败不把栈上的桩留在适配器里
    adapter->DeregisterSlePeripheralCallback(spy);
    EXPECT_EQ(2U, firstList.size());
    if (firstList.size() == 2) {
        EXPECT_EQ(coDeviceStr, firstList[0]);
        EXPECT_EQ(deviceStr, firstList[1]);
    }
    EXPECT_EQ(1U, emptyAddrCount);
    EXPECT_EQ(false, deviceStillConnected);
    EXPECT_EQ(true, coDeviceStillConnected);
    delete asc;
    delete ascPlaying;
    HILOGI("DeviceBookkeeping_002 end");
}

/**
 * @tc.name: ConnectedCnt_Member_002
 * @tc.desc: 合作集连接计数只统计"连接态且在音频业务态"的成员，未连接成员不计入
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ConnectedCnt_Member_002, TestSize.Level1)
{
    HILOGI("ConnectedCnt_Member_002 start");
    // 本例需要组内可见查询设备自身与对端（成员判定），结束即关闭
    SetMockCdsmCoMemberEnabled(true);
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);

    // 两成员都在业务态：各算一个
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(2, asc->GetConnectedCnt(device));

    // 成员状态不属于任何业务态：不计入
    asc->SetASCStatus(coDevice, NL_SLE_ASC_ENABLED);
    EXPECT_EQ(1, asc->GetConnectedCnt(device));
    asc->SetASCStatus(coDevice, NL_SLE_ASC_DISCONNECTED);
    EXPECT_EQ(1, asc->GetConnectedCnt(device));

    // 建流/属性配置/停流各阶段都算在业务中
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    asc->SetASCStatus(device, NL_SLE_ASC_CREATING);
    EXPECT_EQ(2, asc->GetConnectedCnt(device));
    asc->SetASCStatus(device, NL_SLE_ASC_CONFIG_SUBRATE_CHANGED);
    EXPECT_EQ(2, asc->GetConnectedCnt(device));
    asc->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    EXPECT_EQ(2, asc->GetConnectedCnt(device));

    // 成员在组里但本端没连上：不计入
    asc->DeleteConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    EXPECT_EQ(1, asc->GetConnectedCnt(device));

    SetMockCdsmCoMemberEnabled(false);
    delete asc;
    HILOGI("ConnectedCnt_Member_002 end");
}

/**
 * @tc.name: IsLeftEarDevice_Common_002
 * @tc.desc: 三方耳机按连接簿记的左右耳属性判定，自研耳机按 TWS 器件属性判定；位置回调可更新该属性
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsLeftEarDevice_Common_002, TestSize.Level1)
{
    HILOGI("IsLeftEarDevice_Common_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);

    // 未连接设备无左右耳记录
    EXPECT_EQ(false, asc->IsLeftEarDevice(device));
    asc->AddConnectDevices(device);
    EXPECT_EQ(false, asc->IsLeftEarDevice(device));

    // 栈上报位置为左耳后，属性随连接簿记更新
    ASCMessage leftEvent {};
    leftEvent.dev_ = device.GetAddress();
    leftEvent.isLeft_ = true;
    asc->ProcessStackLocationChangeCbk(leftEvent);
    EXPECT_EQ(true, asc->IsLeftEarDevice(device));

    // 未连接设备的位置回调不影响其它条目
    RawAddress strangerDevice = RawAddress("33:44:55:66:77:88");
    ASCMessage strangerEvent {};
    strangerEvent.dev_ = strangerDevice.GetAddress();
    strangerEvent.isLeft_ = true;
    asc->ProcessStackLocationChangeCbk(strangerEvent);
    EXPECT_EQ(false, asc->IsLeftEarDevice(strangerDevice));

    // 自研耳机走 TWS 器件属性（mock 自然数 0 对应左耳）
    SetMockVendorAudioDevice(deviceStr);
    EXPECT_EQ(true, asc->IsLeftEarDevice(device));
    ClearMockVendorAudioDevice();

    // 位置回调会上抛异步任务并持有 this：等 50ms 收尾后按既有用例约定不销毁实例
    usleep(50000);
    HILOGI("IsLeftEarDevice_Common_002 end");
}

/**
 * @tc.name: CoSetStarted_Gate_002
 * @tc.desc: 合作集设备在播判定要求对端（非本机）连接且处于已开始传输状态
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CoSetStarted_Gate_002, TestSize.Level1)
{
    HILOGI("CoSetStarted_Gate_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    RawAddress coSetDevice {};
    CdsmService::GetService()->cdsmList_.Clear();

    // 没有其它连接设备时不存在合作集
    asc->AddConnectDevices(device);
    EXPECT_EQ(false, asc->IsCoSetDeviceStarted(device, coSetDevice));

    // 对端在席但未在播
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(false, asc->IsCoSetDeviceStarted(device, coSetDevice));
    EXPECT_EQ(coDeviceStr, coSetDevice.GetAddress());

    // 对端已开始传输
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    EXPECT_EQ(true, asc->IsCoSetDeviceStarted(device, coSetDevice));

    delete asc;
    HILOGI("CoSetStarted_Gate_002 end");
}

/**
 * @tc.name: DspL2hcVersion_Mismatch_002
 * @tc.desc: DSP 版本映射要求编解码标识与协议版本同时命中，版本不符时回退标准版
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DspL2hcVersion_Mismatch_002, TestSize.Level1)
{
    HILOGI("DspL2hcVersion_Mismatch_002 start");
    ASCService *asc = new ASCService();
    AscQosmInfo info {};
    info.codecId = ASC_L2HC_CODEC.codecId;
    info.companyId = ASC_L2HC_CODEC.companyId;
    info.vendorId = ASC_L2HC_CODEC.vendorId;
    info.version = ASC_L2HC_VERSION_STANDARD;
    EXPECT_EQ(DSP_L2HC_STD_VERSION, asc->GetDspL2hcVersion(info));

    // 5.0 标识但版本不是 5.0 协议版本：不映射 5.0
    info.codecId = ASC_L2HC_5_0_CODEC.codecId;
    info.companyId = ASC_L2HC_5_0_CODEC.companyId;
    info.vendorId = ASC_L2HC_5_0_CODEC.vendorId;
    info.version = ASC_L2HC_VERSION_STANDARD;
    EXPECT_EQ(DSP_L2HC_STD_VERSION, asc->GetDspL2hcVersion(info));
    info.version = ASC_L2HC_5_VERSION;
    EXPECT_EQ(DSP_L2HC_5_0_VERSION, asc->GetDspL2hcVersion(info));

    // 4.0 标识与版本命中
    info.codecId = ASC_L2HC_4_0_CODEC.codecId;
    info.companyId = ASC_L2HC_4_0_CODEC.companyId;
    info.vendorId = ASC_L2HC_4_0_CODEC.vendorId;
    info.version = ASC_L2HC_4_0_HISI_VERSION;
    EXPECT_EQ(DSP_L2HC_4_0_VERSION, asc->GetDspL2hcVersion(info));

    // 通话编解码
    info.codecId = ASC_L2HC_VOICE_CODEC.codecId;
    info.companyId = ASC_L2HC_VOICE_CODEC.companyId;
    info.vendorId = ASC_L2HC_VOICE_CODEC.vendorId;
    info.version = ASC_L2HC_VERSION_STANDARD;
    EXPECT_EQ(DSP_L2HC_VOICE_VERSION, asc->GetDspL2hcVersion(info));

    // 全 0 的未知编解码回退标准版
    AscQosmInfo unknownInfo {};
    EXPECT_EQ(DSP_L2HC_STD_VERSION, asc->GetDspL2hcVersion(unknownInfo));

    delete asc;
    HILOGI("DspL2hcVersion_Mismatch_002 end");
}

/**
 * @tc.name: VirtualDevice_DeleteNoCache_002
 * @tc.desc: 虚拟设备删除在缓存缺席时也上报音频框架且不误删缓存；先增后删则缓存同步回收
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, VirtualDevice_DeleteNoCache_002, TestSize.Level1)
{
    HILOGI("VirtualDevice_DeleteNoCache_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    auto stub = std::make_shared<AscVirtualDeviceRecordStub>();
    asc->callback_ = stub;

    // 缓存里没有该设备时删除：仍上报，缓存保持空
    ASCMessage deleteEvent {};
    deleteEvent.dev_ = device.GetAddress();
    deleteEvent.arg1M = UpdateVirtualDeviceCmd::NL_SLE_VIRTUAL_DEVICE_CMD_DELETE;
    asc->ProcessUpdateVirtualDeviceEvent(deleteEvent);
    std::set<std::string> virtualAddrSet {};
    asc->GetAllVirtualAudioAddr(virtualAddrSet);
    EXPECT_EQ(0U, virtualAddrSet.size());
    EXPECT_EQ(1, stub->deleteCount_);
    EXPECT_EQ(0, stub->addCount_);

    // 先增后删：缓存一增一减
    ASCMessage addEvent {};
    addEvent.dev_ = device.GetAddress();
    addEvent.arg1M = UpdateVirtualDeviceCmd::NL_SLE_VIRTUAL_DEVICE_CMD_ADD;
    asc->ProcessUpdateVirtualDeviceEvent(addEvent);
    asc->GetAllVirtualAudioAddr(virtualAddrSet);
    EXPECT_EQ(1U, virtualAddrSet.size());
    asc->ProcessUpdateVirtualDeviceEvent(deleteEvent);
    virtualAddrSet.clear();
    asc->GetAllVirtualAudioAddr(virtualAddrSet);
    EXPECT_EQ(0U, virtualAddrSet.size());
    EXPECT_EQ(1, stub->addCount_);
    EXPECT_EQ(2, stub->deleteCount_);

    delete asc;
    HILOGI("VirtualDevice_DeleteNoCache_002 end");
}

/**
 * @tc.name: BuffClear_002
 * @tc.desc: 起播/停播缓存整体清理在有条目时清空并移除键，无条目时空操作
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, BuffClear_002, TestSize.Level1)
{
    HILOGI("BuffClear_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);

    asc->GetStartBuff(device).push(AUDIO_STREAM_MUSIC);
    asc->GetStartBuff(device).push(AUDIO_STREAM_GAME);
    ASSERT_NE(nullptr, asc->FindStartBuff(device));
    asc->ClearStartBuff(device);
    EXPECT_EQ(nullptr, asc->FindStartBuff(device));

    asc->GetStopBuff(device).push(AUDIO_STREAM_ALERT);
    ASSERT_NE(nullptr, asc->FindStopBuff(device));
    asc->ClearStopBuff(device);
    EXPECT_EQ(nullptr, asc->FindStopBuff(device));

    // 键不存在时的清理是空操作
    asc->ClearStartBuff(device);
    asc->ClearStopBuff(device);
    EXPECT_EQ(nullptr, asc->FindStartBuff(device));
    EXPECT_EQ(nullptr, asc->FindStopBuff(device));

    delete asc;
    HILOGI("BuffClear_002 end");
}

/**
 * @tc.name: MergeStartStopBuff_Pair_002
 * @tc.desc: 起播/停播缓存按净计数重建：成对抵消的条目丢弃，单边剩余按原入队顺序保留
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, MergeStartStopBuff_Pair_002, TestSize.Level1)
{
    HILOGI("MergeStartStopBuff_Pair_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);

    // 起播侧两次音乐、一次游戏，停播侧一次音乐：抵消一对音乐，保留音乐+游戏
    asc->GetStartBuff(device).push(AUDIO_STREAM_MUSIC);
    asc->GetStartBuff(device).push(AUDIO_STREAM_GAME);
    asc->GetStartBuff(device).push(AUDIO_STREAM_MUSIC);
    asc->GetStopBuff(device).push(AUDIO_STREAM_MUSIC);
    asc->MergeStartStopBuff(device);
    ASSERT_NE(nullptr, asc->FindStartBuff(device));
    EXPECT_EQ(2U, asc->FindStartBuff(device)->size());
    EXPECT_EQ(AUDIO_STREAM_MUSIC, asc->FindStartBuff(device)->front());
    ASSERT_NE(nullptr, asc->FindStopBuff(device));
    EXPECT_EQ(0U, asc->FindStopBuff(device)->size());

    // 停播侧剩余更多：起播侧清空，停播侧按原顺序保留
    ASCService *asc2 = new ASCService();
    asc2->GetStartBuff(device).push(AUDIO_STREAM_ALERT);
    asc2->GetStopBuff(device).push(AUDIO_STREAM_ALERT);
    asc2->GetStopBuff(device).push(AUDIO_STREAM_ALERT);
    asc2->GetStopBuff(device).push(AUDIO_STREAM_GUID);
    asc2->MergeStartStopBuff(device);
    ASSERT_NE(nullptr, asc2->FindStartBuff(device));
    EXPECT_EQ(0U, asc2->FindStartBuff(device)->size());
    ASSERT_NE(nullptr, asc2->FindStopBuff(device));
    EXPECT_EQ(2U, asc2->FindStopBuff(device)->size());
    EXPECT_EQ(AUDIO_STREAM_ALERT, asc2->FindStopBuff(device)->front());

    // 任一侧为空时不做重建
    ASCService *asc3 = new ASCService();
    asc3->GetStartBuff(device).push(AUDIO_STREAM_MUSIC);
    asc3->MergeStartStopBuff(device);
    ASSERT_NE(nullptr, asc3->FindStartBuff(device));
    EXPECT_EQ(1U, asc3->FindStartBuff(device)->size());

    delete asc;
    delete asc2;
    delete asc3;
    HILOGI("MergeStartStopBuff_Pair_002 end");
}

/**
 * @tc.name: NotifyConnectAudioDevice_002
 * @tc.desc: 设备连接计数增减有界（上限255、下限0），计数跨过零界时切换全局连接态
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, NotifyConnectAudioDevice_002, TestSize.Level1)
{
    HILOGI("NotifyConnectAudioDevice_002 start");
    ASCService *asc = new ASCService();

    // 由未连接变为已连接：计数1、全局态切到已连接
    asc->NotifyConnectAudioDevice(true);
    EXPECT_EQ(1, asc->connectAudioDevice_.load());
    EXPECT_EQ(static_cast<int32_t>(NL_SLE_ASC_STATE_CONNECTED), asc->lastAudioConnectionState_.load());

    // 再连一台：计数2，全局态不变
    asc->NotifyConnectAudioDevice(true);
    EXPECT_EQ(2, asc->connectAudioDevice_.load());

    // 两台都断开：计数归零，全局态切到未连接；再多减仍停在0
    asc->NotifyConnectAudioDevice(false);
    EXPECT_EQ(1, asc->connectAudioDevice_.load());
    asc->NotifyConnectAudioDevice(false);
    EXPECT_EQ(0, asc->connectAudioDevice_.load());
    EXPECT_EQ(static_cast<int32_t>(NL_SLE_ASC_STATE_NOT_CONNECTED), asc->lastAudioConnectionState_.load());
    asc->NotifyConnectAudioDevice(false);
    EXPECT_EQ(0, asc->connectAudioDevice_.load());

    // 计数到上限后不再增长
    asc->connectAudioDevice_.store(static_cast<uint8_t>(UINT8_MAX));
    asc->NotifyConnectAudioDevice(true);
    EXPECT_EQ(static_cast<int>(UINT8_MAX), static_cast<int>(asc->connectAudioDevice_.load()));

    delete asc;
    HILOGI("NotifyConnectAudioDevice_002 end");
}

/**
 * @tc.name: OnAddDeleteAudioDevice_Delete_002
 * @tc.desc: 组件离线上报时清掉待发送的播放/暂停键值，已连接计数同步回退
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, OnAddDeleteAudioDevice_Delete_002, TestSize.Level1)
{
    HILOGI("OnAddDeleteAudioDevice_Delete_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->callback_ = std::make_shared<ASCCallbackImplTestStub>();

    // 组内业务态成员决定连接计数，先摆好成员状态再触发离线上报
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc->NotifyConnectAudioDevice(true);
    asc->playOrPauseDevice_.EnsureInsert(device.GetAddress(), 1);

    // 连接计数仍为1：离线上报被拦下，待发键值与计数保留
    uint8_t playOrPauseKey = 0;
    asc->OnAddDeleteAudioDevice(device, NL_SLE_ASC_CONN_CMD_DISCONN);
    EXPECT_EQ(true, asc->playOrPauseDevice_.GetValue(device.GetAddress(), playOrPauseKey));
    EXPECT_EQ(1, asc->connectAudioDevice_.load());

    // 成员离开业务态后连接计数为0，离线上报被放行：清键 + 计数回退
    asc->SetASCStatus(coDevice, NL_SLE_ASC_ENABLED);
    asc->OnAddDeleteAudioDevice(device, NL_SLE_ASC_CONN_CMD_DISCONN);
    EXPECT_EQ(false, asc->playOrPauseDevice_.GetValue(device.GetAddress(), playOrPauseKey));
    EXPECT_EQ(0, asc->connectAudioDevice_.load());

    delete asc;
    HILOGI("OnAddDeleteAudioDevice_Delete_002 end");
}

/**
 * @tc.name: GenerateChannelInfo_CoSet_002
 * @tc.desc: 通道信息在双耳场景把两只耳机的链路段拼接上报，单耳上报后对端标记保留，无合作集时清除本端标记
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GenerateChannelInfo_CoSet_002, TestSize.Level1)
{
    HILOGI("GenerateChannelInfo_CoSet_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);

    // 两只都在播：两段链路信息拼接（本机段 + 合作集段）
    asc->SaveStreamQosmInfo(device, BuildAscQosmInfo(ASC_CODEC_ID_L2HC, 7, 9, 3));
    asc->SaveStreamQosmInfo(coDevice, BuildAscQosmInfo(ASC_CODEC_ID_L2HC, 8, 11, 5));
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    EXPECT_EQ(std::string("1,0,1,7,2,9,0,1,3,11,0,1,5"),
        asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_START));
    // 双耳上报后两只耳机的参数更新标记都清掉
    EXPECT_EQ(false, asc->IsQosmInfoUpdated(device));
    EXPECT_EQ(false, asc->IsQosmInfoUpdated(coDevice));

    // 对端未在播：按单耳上报，对端标记保留待其上报时清除；
    // 无合作集场景的单耳上报清本端标记，由下方独立实例段覆盖
    asc->SaveStreamQosmInfo(device, BuildAscQosmInfo(ASC_CODEC_ID_L2HC, 7, 9, 3));
    asc->SaveStreamQosmInfo(coDevice, BuildAscQosmInfo(ASC_CODEC_ID_L2HC, 8, 11, 5));
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(std::string("1,0,1,7,1,9,0,1,3"), asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_START));
    EXPECT_EQ(true, asc->IsQosmInfoUpdated(coDevice));

    // 无合作集：单耳上报完即清标记
    ASCService *ascSingle = new ASCService();
    ascSingle->AddConnectDevices(device);
    ascSingle->SaveStreamQosmInfo(device, BuildAscQosmInfo(ASC_CODEC_ID_L2HC, 7, 9, 3));
    EXPECT_EQ(std::string("1,0,1,7,1,9,0,1,3"), ascSingle->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_START));
    EXPECT_EQ(false, ascSingle->IsQosmInfoUpdated(device));

    // 停播命令：有参数用组播/单播标记加零段，无参数回退全零段
    EXPECT_EQ(std::string("1,0,0,0,0"), asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_STOP));
    asc->SaveStreamQosmInfo(device, BuildAscQosmInfo(ASC_CODEC_ID_L2HC_VOICE, 7, 9, 3));
    EXPECT_EQ(std::string("1,1,0,0,0"), asc->GenerateChannelInfo(device, NL_SLE_ASC_CONTROL_CMD_STOP));
    RawAddress noInfoDevice = RawAddress("44:55:66:77:88:99");
    EXPECT_EQ(std::string("1,0,0,0,0"),
        asc->GenerateChannelInfo(noInfoDevice, NL_SLE_ASC_CONTROL_CMD_STOP));

    delete asc;
    delete ascSingle;
    HILOGI("GenerateChannelInfo_CoSet_002 end");
}

/**
 * @tc.name: IsNeedReportAudioCtrl_Matrix_002
 * @tc.desc: 有合作集时起停播结果只上报一次：本端成功而合作集已完成则抑制，失败时按合作集进度决定
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, IsNeedReportAudioCtrl_Matrix_002, TestSize.Level1)
{
    HILOGI("IsNeedReportAudioCtrl_Matrix_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);

    // 起播成功：合作集还没结果就本端先报
    EXPECT_EQ(true, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_START,
        AUDIO_STREAM_MUSIC, NL_NO_ERROR));
    asc->SetStartPlayingResult(coDevice, AUDIO_STREAM_MUSIC, true, NL_NO_ERROR);
    EXPECT_EQ(false, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_START,
        AUDIO_STREAM_MUSIC, NL_NO_ERROR));

    // 起播失败：合作集成功或仍在起播中都不重复上报，合作集失败才上报
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTING);
    asc->SetStartPlayingResult(coDevice, AUDIO_STREAM_MUSIC, false, NL_NO_ERROR);
    EXPECT_EQ(false, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_START,
        AUDIO_STREAM_MUSIC, NL_SLE_ASC_RESULT_FAIL));
    asc->SetStartPlayingResult(coDevice, AUDIO_STREAM_MUSIC, true, NL_SLE_ASC_RESULT_FAIL);
    EXPECT_EQ(true, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_START,
        AUDIO_STREAM_MUSIC, NL_SLE_ASC_RESULT_FAIL));

    // 停播成功：合作集已完成停播则抑制上报
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->SetStopPlayingResult(coDevice, AUDIO_STREAM_MUSIC, true, NL_NO_ERROR);
    EXPECT_EQ(false, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_STOP,
        AUDIO_STREAM_MUSIC, NL_NO_ERROR));

    // 停播失败：合作集还在停流中不重复上报，合作集已失败则上报
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STOPPING);
    asc->SetStopPlayingResult(coDevice, AUDIO_STREAM_MUSIC, false, NL_NO_ERROR);
    EXPECT_EQ(false, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_STOP,
        AUDIO_STREAM_MUSIC, NL_SLE_ASC_RESULT_FAIL));
    asc->SetStopPlayingResult(coDevice, AUDIO_STREAM_MUSIC, true, NL_SLE_ASC_RESULT_FAIL);
    EXPECT_EQ(true, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_STOP,
        AUDIO_STREAM_MUSIC, NL_SLE_ASC_RESULT_FAIL));

    // 合作集已断连时不属于"有合作集"，直接上报
    asc->SetASCStatus(coDevice, NL_SLE_ASC_DISCONNECTED);
    EXPECT_EQ(true, asc->IsNeedReportAudioControlComplete(device, NL_SLE_ASC_CONTROL_CMD_START,
        AUDIO_STREAM_MUSIC, NL_NO_ERROR));

    delete asc;
    HILOGI("IsNeedReportAudioCtrl_Matrix_002 end");
}

/**
 * @tc.name: GetDefineBps_QosMatrix_002
 * @tc.desc: 各业务档位的协议码率位图：媒体档按合作集数量与是否自研裁剪，通话档区分上下行，视频档加宽
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, GetDefineBps_QosMatrix_002, TestSize.Level1)
{
    HILOGI("GetDefineBps_QosMatrix_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.codecId = ASC_CODEC_ID_L2HC;
    paramIn.streamType = AUDIO_STREAM_MUSIC;

    // 单套星闪非自研：媒体档不含 4.6M
    paramIn.qos = NL_SLE_QOS_1;
    EXPECT_EQ(BPS_QOS1_NO_4600, asc->GetDefineBps(device, paramIn));
    // 自研设备支持 4.6M
    SetMockVendorAudioDevice(deviceStr);
    EXPECT_EQ(BPS_QOS1, asc->GetDefineBps(device, paramIn));
    ClearMockVendorAudioDevice();
    // 两套星闪同时在连：连 2.3M 也不进
    asc->AddConnectDevices(coDevice);
    EXPECT_EQ(BPS_QOS1_NO_2300, asc->GetDefineBps(device, paramIn));

    // 空间音频固定档与全景音档共用媒体档规则（全景音不区分自研）
    paramIn.qos = NL_SLE_QOS_8;
    EXPECT_EQ(BPS_QOS1_NO_2300, asc->GetDefineBps(device, paramIn));
    paramIn.qos = NL_SLE_QOS_10;
    EXPECT_EQ(BPS_QOS1_NO_2300, asc->GetDefineBps(device, paramIn));
    ASCService *ascSingle = new ASCService();
    ascSingle->AddConnectDevices(device);
    EXPECT_EQ(BPS_QOS1, ascSingle->GetDefineBps(device, paramIn));

    // 游戏/录音/铃声/导航档位
    paramIn.qos = NL_SLE_QOS_2;
    EXPECT_EQ(BPS_QOS2, asc->GetDefineBps(device, paramIn));
    paramIn.qos = NL_SLE_QOS_4;
    EXPECT_EQ(BPS_QOS4, asc->GetDefineBps(device, paramIn));
    paramIn.qos = NL_SLE_QOS_5;
    EXPECT_EQ(BPS_QOS5, asc->GetDefineBps(device, paramIn));
    paramIn.qos = NL_SLE_QOS_6;
    EXPECT_EQ(BPS_QOS6, asc->GetDefineBps(device, paramIn));
    paramIn.qos = NL_SLE_QOS_9;
    EXPECT_EQ(BPS_QOS2, asc->GetDefineBps(device, paramIn));

    // 提示音档位区分是否视频在播
    paramIn.qos = NL_SLE_QOS_7;
    paramIn.streamType = AUDIO_STREAM_MUSIC;
    EXPECT_EQ(BPS_QOS7, asc->GetDefineBps(device, paramIn));
    paramIn.streamType = AUDIO_STREAM_VIDEO;
    EXPECT_EQ(BPS_QOS7_VIDEO, asc->GetDefineBps(device, paramIn));

    // 通话档位区分上行与下行访问点
    paramIn.qos = NL_SLE_QOS_3;
    paramIn.pointType = NLSTK_ACTM_SOURCE_POINT;
    EXPECT_EQ(BPS_QOS3_UP, asc->GetDefineBps(device, paramIn));
    paramIn.pointType = NLSTK_ACTM_SINK_POINT;
    EXPECT_EQ(BPS_QOS3_DOWN, asc->GetDefineBps(device, paramIn));

    // 非法档位无协议码率
    paramIn.qos = NL_SLE_QOS_NONE;
    EXPECT_EQ(0U, asc->GetDefineBps(device, paramIn));

    delete asc;
    delete ascSingle;
    HILOGI("GetDefineBps_QosMatrix_002 end");
}

/**
 * @tc.name: SelectCodecPolicy_ParamLegs_002
 * @tc.desc: 采样率/位深调试参数只对媒体业务生效；通话业务固定位深并按本端对端交集选采样率
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SelectCodecPolicy_ParamLegs_002, TestSize.Level1)
{
    HILOGI("SelectCodecPolicy_ParamLegs_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    AscCodecIdKey l2hcKey = BuildCodecKey(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD);
    AscCodecIdKey voiceKey = BuildCodecKey(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD);
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.codecId = ASC_CODEC_ID_L2HC;
    paramIn.streamType = AUDIO_STREAM_MUSIC;

    // 调试参数对媒体业务直接生效
    (void)OHOS::system::SetParameter("persist.config.nearlink.audiosample", "6");
    paramIn.qos = NL_SLE_QOS_1;
    EXPECT_EQ(6, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));
    (void)OHOS::system::SetParameter("persist.config.nearlink.audiosample", "-1");
    (void)OHOS::system::SetParameter("persist.config.nearlink.audiodepth", "1");
    EXPECT_EQ(1, asc->SelectCodecBitDepthPolicy(device, l2hcKey, paramIn));
    (void)OHOS::system::SetParameter("persist.config.nearlink.audiodepth", "-1");

    // 通话业务的采样率不看调试参数：按本端对端交集优先32k
    std::vector<AscProp> properties {};
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD, static_cast<uint16_t>(1 << ASC_SAMPLE_RATE_32KHZ), 0, 0, 0));
    asc->SaveProperty(device, properties);
    paramIn.qos = NL_SLE_QOS_3;
    (void)OHOS::system::SetParameter("persist.config.nearlink.audiosample", "6");
    EXPECT_EQ(ASC_SAMPLE_RATE_32KHZ, asc->SelectCodecSampleRatePolicy(device, voiceKey, paramIn));
    // 对端只支持16k时回退16k
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD, static_cast<uint16_t>(1 << ASC_SAMPLE_RATE_16KHZ), 0, 0, 0));
    asc->SaveProperty(device, properties);
    EXPECT_EQ(ASC_SAMPLE_RATE_16KHZ, asc->SelectCodecSampleRatePolicy(device, voiceKey, paramIn));
    // 通话位深固定16bit
    EXPECT_EQ(ASC_SAMPLE_DEPTH_16BIT, asc->SelectCodecBitDepthPolicy(device, voiceKey, paramIn));
    (void)OHOS::system::SetParameter("persist.config.nearlink.audiosample", "-1");

    // 游戏/空间音频/全景音档位在能力含48k时锁定48k
    properties.clear();
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD, static_cast<uint16_t>(1 << ASC_SAMPLE_RATE_48KHZ), 0, 0, 0));
    asc->SaveProperty(device, properties);
    const std::vector<Qos> fortyEightQos = {NL_SLE_QOS_2, NL_SLE_QOS_4, NL_SLE_QOS_8, NL_SLE_QOS_10};
    for (const auto &qos : fortyEightQos) {
        paramIn.qos = qos;
        EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));
    }
    // 媒体档位在本端对端都不含96k时回退48k
    paramIn.qos = NL_SLE_QOS_1;
    EXPECT_EQ(ASC_SAMPLE_RATE_48KHZ, asc->SelectCodecSampleRatePolicy(device, l2hcKey, paramIn));

    delete asc;
    HILOGI("SelectCodecPolicy_ParamLegs_002 end");
}

/**
 * @tc.name: UpdateL2HCParamByTrans_Null_002
 * @tc.desc: 透传方式更新对空参数是空操作，对端不具备扩展Qosid能力时不覆写传入值
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, UpdateL2HCParamByTrans_Null_002, TestSize.Level1)
{
    HILOGI("UpdateL2HCParamByTrans_Null_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    asc->UpdateL2HCParamByTrans(device, nullptr);
    // 对端不具备扩展Qosid能力时不覆写调用方已设的透传方式
    NLSTK_ActmConfig_S para {};
    para.channel.trans = ASC_TRANSPORT_TYPE_SLE_TRANSPARENT;
    asc->UpdateL2HCParamByTrans(device, &para);
    EXPECT_EQ(ASC_TRANSPORT_TYPE_SLE_TRANSPARENT, para.channel.trans);
    para.channel.trans = ASC_TRANSPORT_TYPE_IMPERMEABLE;
    asc->UpdateL2HCParamByTrans(device, &para);
    EXPECT_EQ(ASC_TRANSPORT_TYPE_IMPERMEABLE, para.channel.trans);
    delete asc;
    HILOGI("UpdateL2HCParamByTrans_Null_002 end");
}

/**
 * @tc.name: ConfigStreamToActm_Encp_002
 * @tc.desc: 仅通话类档位下发组播加密参数，密钥取不到时配置失败；媒体档位跳过加密直接下发
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ConfigStreamToActm_Encp_002, TestSize.Level1)
{
    HILOGI("ConfigStreamToActm_Encp_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);

    // 媒体档位不下发组播加密
    NLSTK_ActmConfigParam_S cfgPara {};
    EXPECT_EQ(NL_NO_ERROR, asc->FillActmImgEncpParam(device, NL_SLE_QOS_1, cfgPara));
    EXPECT_EQ(false, cfgPara.isImg);
    // 通话档位需要组密钥，测试环境取不到时按配置失败上报
    EXPECT_EQ(NL_SLE_ASC_ERROR_CFG_QOS_ERROR, asc->FillActmImgEncpParam(device, NL_SLE_QOS_3, cfgPara));
    std::string encryptGroupKeyStr = "";
    uint64_t giv = 0;
    uint8_t cryptoAlgo = 0;
    EXPECT_EQ(NL_SLE_ASC_ERROR_CFG_QOS_ERROR,
        asc->GetCdsmActmImgEncpParam(device, encryptGroupKeyStr, giv, cryptoAlgo));
    EXPECT_EQ("", encryptGroupKeyStr);

    // 媒体档位配置链路成功：非自研走标准配置接口，并按媒体档位保存码率范围
    std::vector<AscProp> properties {};
    AscProp prop = BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        static_cast<uint16_t>((1 << ASC_SAMPLE_RATE_96KHZ) | (1 << ASC_SAMPLE_RATE_48KHZ)),
        static_cast<uint8_t>((1 << ASC_SAMPLE_DEPTH_24BIT) | (1 << ASC_SAMPLE_DEPTH_16BIT)),
        ASC_CHANNEL_SINGLE, BPS_QOS1_NO_4600);
    prop.ability.comm = 1;
    properties.emplace_back(prop);
    asc->SaveProperty(device, properties);
    asc->SetASCStatus(device, NL_SLE_ASC_CREATED);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    EXPECT_EQ(NL_NO_ERROR, asc->ConfigStreamToActm(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(BPS_QOS1_NO_4600, asc->GetBpsRange(device));
    // 自研设备走自定义配置接口，码率范围一致
    SetMockVendorAudioDevice(deviceStr);
    EXPECT_EQ(NL_NO_ERROR, asc->ConfigStreamToActm(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(BPS_QOS1_NO_4600, asc->GetBpsRange(device));
    ClearMockVendorAudioDevice();
    QosM::GetInstance().ClearQosM(device);

    delete asc;
    HILOGI("ConfigStreamToActm_Encp_002 end");
}

/**
 * @tc.name: ChangeBpsRange_Member_002
 * @tc.desc: 双套星闪同时在连时按成员重算码率范围：范围未变跳过，变化才下发并回写；非媒体档位与未在播成员不处理
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChangeBpsRange_Member_002, TestSize.Level1)
{
    HILOGI("ChangeBpsRange_Member_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->activeSinkDevice_ = device;
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);

    std::vector<AscProp> properties {};
    AscProp prop = BuildL2hcCodecProp(ASC_CODEC_ID_L2HC, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD,
        static_cast<uint16_t>((1 << ASC_SAMPLE_RATE_96KHZ) | (1 << ASC_SAMPLE_RATE_48KHZ)),
        static_cast<uint8_t>((1 << ASC_SAMPLE_DEPTH_24BIT) | (1 << ASC_SAMPLE_DEPTH_16BIT)),
        ASC_CHANNEL_SINGLE, BPS_QOS1_NO_2300);
    prop.ability.comm = 1;
    properties.emplace_back(prop);
    asc->SaveProperty(coDevice, properties);
    QosM::GetInstance().AddQos(coDevice, NL_SLE_QOS_1);

    // 码率范围与当前记录一致：走跳过分支（无返回值可观测，此处锁定记录值不被改写）
    asc->SetBpsRange(coDevice, BPS_QOS1_NO_2300);
    asc->ChangeBpsRange();
    EXPECT_EQ(BPS_QOS1_NO_2300, asc->GetBpsRange(coDevice));

    // 码率范围变化：下发新范围并回写
    asc->SetBpsRange(coDevice, BPS_96);
    asc->ChangeBpsRange();
    EXPECT_EQ(BPS_QOS1_NO_2300, asc->GetBpsRange(coDevice));

    // 成员未在播：完全不参与
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    asc->SetBpsRange(coDevice, BPS_96);
    asc->ChangeBpsRange();
    EXPECT_EQ(BPS_96, asc->GetBpsRange(coDevice));

    // 成员档位不是媒体档：直接返回不改码率
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    QosM::GetInstance().ClearQosM(coDevice);
    QosM::GetInstance().AddQos(coDevice, NL_SLE_QOS_3);
    asc->ChangeBpsRange();
    EXPECT_EQ(BPS_96, asc->GetBpsRange(coDevice));

    QosM::GetInstance().ClearQosM(coDevice);
    delete asc;
    HILOGI("ChangeBpsRange_Member_002 end");
}

/**
 * @tc.name: ProcBuff_StartStop_002
 * @tc.desc: 缓存任务按当前状态分流：已配置态起播入重配置、已建流态起播缓存递归续跑、停播按延迟停与已建流两路处理
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcBuff_StartStop_002, TestSize.Level1)
{
    HILOGI("ProcBuff_StartStop_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    QosM::GetInstance().ClearQosM(device);

    // 已配置态：缓存的起播触发重配置
    asc->SetASCStatus(device, NL_SLE_ASC_CONFIGED);
    asc->SetStopDelayingFlag(device, false);
    asc->GetStartBuff(device).push(AUDIO_STREAM_MUSIC);
    bool isGoOn = false;
    asc->ProcStartBuff(device, NL_SLE_ASC_CONFIGED, isGoOn);
    EXPECT_EQ(false, isGoOn);
    EXPECT_EQ(NL_SLE_ASC_RECONFIGURING, asc->GetASCStatus(device));
    EXPECT_EQ(AUDIO_STREAM_MUSIC, asc->GetProcessingStreamType(device));
    ASSERT_NE(nullptr, asc->FindStartBuff(device));
    EXPECT_EQ(0U, asc->FindStartBuff(device)->size());

    // 已开始传输态：同档位起播不需重配置，递归消化后续缓存的任务
    ASCService *ascPlaying = new ASCService();
    ascPlaying->AddConnectDevices(device);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    ascPlaying->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ascPlaying->SetStopDelayingFlag(device, false);
    ascPlaying->GetStartBuff(device).push(AUDIO_STREAM_MUSIC);
    ascPlaying->GetStartBuff(device).push(AUDIO_STREAM_GAME);
    bool isGoOnPlaying = false;
    ascPlaying->ProcStartBuff(device, NL_SLE_ASC_STARTED, isGoOnPlaying);
    // 第二个任务档位更高，走重配置停流
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_STOPPING, ascPlaying->GetASCStatus(device));
    EXPECT_EQ(false, ascPlaying->IsStreamExists(device, AUDIO_STREAM_GAME));
    ASSERT_NE(nullptr, ascPlaying->FindStartBuff(device));
    EXPECT_EQ(0U, ascPlaying->FindStartBuff(device)->size());

    // 已开始传输态停最后一流：延迟释放同步链路
    ASCService *ascStop = new ASCService();
    ascStop->AddConnectDevices(device);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    ascStop->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ascStop->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    ascStop->activeSinkDevice_ = device;
    ascStop->GetStopBuff(device).push(AUDIO_STREAM_MUSIC);
    ascStop->ProcStopBuff(device, NL_SLE_ASC_STARTED);
    EXPECT_EQ(true, ascStop->IsStopDelaying(device));
    EXPECT_EQ(true, ascStop->IsStreamExists(device, AUDIO_STREAM_MUSIC));
    ASSERT_NE(nullptr, ascStop->FindStopBuff(device));
    EXPECT_EQ(0U, ascStop->FindStopBuff(device)->size());

    // 已建流态停播：直接摘流并删除档位
    ASCService *ascCreated = new ASCService();
    ascCreated->AddConnectDevices(device);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    ascCreated->SetASCStatus(device, NL_SLE_ASC_CREATED);
    ascCreated->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    ascCreated->GetStopBuff(device).push(AUDIO_STREAM_MUSIC);
    ascCreated->ProcStopBuff(device, NL_SLE_ASC_CREATED);
    EXPECT_EQ(false, ascCreated->IsStreamExists(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(false, QosM::GetInstance().IsQosExist(device, NL_SLE_QOS_1));

    ascStop->DisableStopDelayTimer(device);
    ascStop->SetStopDelayingFlag(device, false);
    QosM::GetInstance().ClearQosM(device);
    delete asc;
    delete ascPlaying;
    delete ascStop;
    delete ascCreated;
    HILOGI("ProcBuff_StartStop_002 end");
}

/**
 * @tc.name: CbkAddDataPath_Matrix_002
 * @tc.desc: 加数据路径回调按同步场景决定是否把本流记入已播列表，失败回退已建流态，待断开设备则立即停播
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkAddDataPath_Matrix_002, TestSize.Level1)
{
    HILOGI("CbkAddDataPath_Matrix_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    asc->SetSyncFlag(device, false);
    asc->SetNeedDisconnect(device, false);
    asc->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(NL_SLE_ASC_STARTED, asc->GetASCStatus(device));
    EXPECT_EQ(true, asc->IsStreamExists(device, AUDIO_STREAM_MUSIC));

    // 单切双场景：对端已有同一路流才记入本端列表
    ASCService *ascSync = new ASCService();
    ascSync->AddConnectDevices(device);
    ascSync->AddConnectDevices(coDevice);
    ascSync->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    ascSync->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    ascSync->SetSyncFlag(device, true);
    ascSync->SetNeedDisconnect(device, false);
    ascSync->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(false, ascSync->IsStreamExists(device, AUDIO_STREAM_MUSIC));
    ASCService *ascSyncStart = new ASCService();
    ascSyncStart->AddConnectDevices(device);
    ascSyncStart->AddConnectDevices(coDevice);
    ascSyncStart->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    ascSyncStart->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    ascSyncStart->SetSyncFlag(device, true);
    ascSyncStart->SetNeedDisconnect(device, false);
    ascSyncStart->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    ascSyncStart->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(true, ascSyncStart->IsStreamExists(device, AUDIO_STREAM_MUSIC));

    // 回调失败：状态回退到已建流，并按缓存继续
    ASCService *ascFail = new ASCService();
    ascFail->AddConnectDevices(device);
    ascFail->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    ascFail->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    ascFail->SetSyncFlag(device, false);
    ascFail->SetNeedDisconnect(device, false);
    ascFail->CbkAddDataPath(device, NL_SLE_ASC_RESULT_FAIL);
    EXPECT_EQ(NL_SLE_ASC_CREATED, ascFail->GetASCStatus(device));

    // 待断开设备：起来后立即停播
    ASCService *ascNeedDisconn = new ASCService();
    ascNeedDisconn->AddConnectDevices(device);
    ascNeedDisconn->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    ascNeedDisconn->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    ascNeedDisconn->SetSyncFlag(device, false);
    ascNeedDisconn->SetNeedDisconnect(device, true);
    ascNeedDisconn->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(NL_SLE_ASC_RELEASING, ascNeedDisconn->GetASCStatus(device));
    ascNeedDisconn->DisableStopPlayingTimer(device);

    QosM::GetInstance().ClearQosM(device);
    delete asc;
    delete ascSync;
    delete ascSyncStart;
    delete ascFail;
    delete ascNeedDisconn;
    HILOGI("CbkAddDataPath_Matrix_002 end");
}

/**
 * @tc.name: CbkReleaseStream_Matrix_002
 * @tc.desc: 释放流回调按状态分流：重配置停流继续重配置、主动断链走断连、常规停流回已建流、前出声设备释放后补处理新出声设备
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkReleaseStream_Matrix_002, TestSize.Level1)
{
    HILOGI("CbkReleaseStream_Matrix_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_RECONFIG_STOPPING);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    asc->CbkReleaseStream(device, NL_SLE_ASC_RESULT_FAIL, 7);
    EXPECT_EQ(NL_SLE_ASC_CREATED, asc->GetASCStatus(device));

    // 重配置停流成功：记录重配置流并进入重配置中
    ASCService *ascReconfig = new ASCService();
    ascReconfig->AddConnectDevices(device);
    ascReconfig->SetASCStatus(device, NL_SLE_ASC_RECONFIG_STOPPING);
    ascReconfig->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    ascReconfig->SetNeedDisconnect(device, false);
    ascReconfig->SetReconfigStream(device, AUDIO_STREAM_GAME);
    ascReconfig->CbkReleaseStream(device, NL_NO_ERROR, 7);
    EXPECT_EQ(NL_SLE_ASC_RECONFIGURING, ascReconfig->GetASCStatus(device));

    // 主动断链标记置位：先走断连接动作并清标记，再按断连清理
    ASCService *ascDisconn = new ASCService();
    ascDisconn->AddConnectDevices(device);
    ascDisconn->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ascDisconn->SetNeedDisconnect(device, true);
    ascDisconn->CbkReleaseStream(device, NL_NO_ERROR, 7);
    EXPECT_EQ(false, ascDisconn->IsNeedDisconnect(device));
    EXPECT_EQ(NL_SLE_ASC_CREATED, ascDisconn->GetASCStatus(device));

    // 常规停流失败：回退已建流
    ASCService *ascReleaseFail = new ASCService();
    ascReleaseFail->AddConnectDevices(device);
    ascReleaseFail->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    ascReleaseFail->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    ascReleaseFail->SetNeedDisconnect(device, false);
    ascReleaseFail->CbkReleaseStream(device, NL_SLE_ASC_RESULT_FAIL, 9);
    EXPECT_EQ(NL_SLE_ASC_CREATED, ascReleaseFail->GetASCStatus(device));

    // 常规停流成功且释放的是前出声设备：已播列表摘除并补处理新出声设备的起播缓存
    ASCService *ascFormer = new ASCService();
    ascFormer->AddConnectDevices(device);
    ascFormer->AddConnectDevices(coDevice);
    ascFormer->SetASCStatus(device, NL_SLE_ASC_RELEASING);
    ascFormer->SetProcessingStreamType(device, AUDIO_STREAM_GAME);
    ascFormer->SetNeedDisconnect(device, false);
    ascFormer->GetStartedStreamList(device).push_back(AUDIO_STREAM_GAME);
    ascFormer->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    ascFormer->SetStopDelayingFlag(coDevice, false);
    ascFormer->GetStartBuff(coDevice).push(AUDIO_STREAM_MUSIC);
    ascFormer->activeSinkDevice_ = coDevice;
    ascFormer->formerSinkDevice_ = device;
    ascFormer->CbkReleaseStream(device, NL_NO_ERROR, 9);
    EXPECT_EQ(NL_SLE_ASC_RELEASED, ascFormer->GetASCStatus(device));
    EXPECT_EQ(false, ascFormer->IsStreamExists(device, AUDIO_STREAM_GAME));
    // 新出声设备的起播缓存被补处理，进入配置中
    EXPECT_EQ(NL_SLE_ASC_CONFIGURING, ascFormer->GetASCStatus(coDevice));
    EXPECT_EQ(AUDIO_STREAM_MUSIC, ascFormer->GetProcessingStreamType(coDevice));

    QosM::GetInstance().ClearQosM(device);
    delete asc;
    delete ascReconfig;
    delete ascDisconn;
    delete ascReleaseFail;
    delete ascFormer;
    HILOGI("CbkReleaseStream_Matrix_002 end");
}

/**
 * @tc.name: CbkDisconnect_Cleanup_002
 * @tc.desc: 断连回调清空业务状态并对剩余设备重算码率；出声设备无在席成员时清空出声设备与播放记录
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, CbkDisconnect_Cleanup_002, TestSize.Level1)
{
    HILOGI("CbkDisconnect_Cleanup_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    asc->activeSinkDevice_ = device;
    asc->GetStartedStreamList(device).push_back(AUDIO_STREAM_MUSIC);
    asc->GetStartBuff(device).push(AUDIO_STREAM_GAME);
    asc->SetConnRptDelayingFlag(device, true);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    asc->CbkDisconnect(device, NL_NO_ERROR);
    EXPECT_EQ(NL_SLE_ASC_DISCONNECTED, asc->GetASCStatus(device));
    EXPECT_EQ(false, asc->IsConnected(device));
    EXPECT_EQ(true, asc->IsConnected(coDevice));
    EXPECT_EQ(false, asc->IsConnRptDelaying(device));
    EXPECT_EQ(false, asc->IsStreamExists(device, AUDIO_STREAM_MUSIC));
    EXPECT_EQ(nullptr, asc->FindStartBuff(device));
    EXPECT_EQ(false, QosM::GetInstance().IsQosExist(device, NL_SLE_QOS_1));
    // 组内还有在席成员：出声设备保留
    EXPECT_EQ(deviceStr, asc->activeSinkDevice_.GetAddress());

    // 出声设备断连且组内无在席成员：清空出声设备与播放记录
    ASCService *ascSink = new ASCService();
    ascSink->AddConnectDevices(device);
    ascSink->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    ascSink->activeSinkDevice_ = device;
    ascSink->formerPlayRecord_.addr = device;
    ascSink->formerPlayRecord_.qos = NL_SLE_QOS_1;
    ascSink->CbkDisconnect(device, NL_NO_ERROR);
    EXPECT_EQ(true, ascSink->activeSinkDevice_.GetAddress().empty());
    EXPECT_EQ(true, ascSink->formerPlayRecord_.addr.GetAddress().empty());

    delete asc;
    delete ascSink;
    HILOGI("CbkDisconnect_Cleanup_002 end");
}

/**
 * @tc.name: ProcessStopPlaying_Cache_002
 * @tc.desc: 停播事件按成员状态分流：不在播成员跳过、进行中成员缓存、在播成员按延迟停处理
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessStopPlaying_Cache_002, TestSize.Level1)
{
    HILOGI("ProcessStopPlaying_Cache_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);

    // 已建流/已连接成员不参与停播，仅登记停播结果
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.streamType_ = AUDIO_STREAM_MUSIC;
    asc->ProcessStopPlayingEvent(event);
    EXPECT_EQ(true, asc->streamResultMap_[coDevice.GetAddress()].count(AUDIO_STREAM_MUSIC) > 0);
    EXPECT_EQ(false, asc->IsStopDelaying(device));

    // 属性配置中的成员：本次停播缓存，等流程结束再处理
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONFIGURING);
    asc->ProcessStopPlayingEvent(event);
    ASSERT_NE(nullptr, asc->FindStopBuff(coDevice));
    EXPECT_EQ(1U, asc->FindStopBuff(coDevice)->size());

    // 在播成员停最后一流且是出声设备：延迟释放同步链路
    ASCService *ascPlaying = new ASCService();
    ascPlaying->AddConnectDevices(coDevice);
    ascPlaying->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascPlaying->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    ascPlaying->activeSinkDevice_ = coDevice;
    ascPlaying->SetStopDelayingFlag(device, false);
    QosM::GetInstance().ClearQosM(coDevice);
    QosM::GetInstance().AddQos(coDevice, NL_SLE_QOS_1);
    ascPlaying->ProcessStopPlayingEvent(event);
    EXPECT_EQ(true, ascPlaying->IsStopDelaying(device));

    ascPlaying->DisableStopDelayTimer(device);
    ascPlaying->SetStopDelayingFlag(device, false);
    QosM::GetInstance().ClearQosM(coDevice);
    delete asc;
    delete ascPlaying;
    HILOGI("ProcessStopPlaying_Cache_002 end");
}

/**
 * @tc.name: ProcessSetActiveSink_Immediate_002
 * @tc.desc: 空流类型的出声设备请求只做延迟停补偿不切出声设备；切出声设备时先补偿旧出声设备的延迟停
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessSetActiveSink_Immediate_002, TestSize.Level1)
{
    HILOGI("ProcessSetActiveSink_Immediate_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    asc->SetStopDelayingFlag(device, true);

    // 空流类型 + 延迟停 + 组内在播成员：立即执行延迟停，不切出声设备
    ASCMessage noneEvent {};
    noneEvent.dev_ = device.GetAddress();
    noneEvent.streamTypeBitMap_ = AUDIO_STREAM_NONE;
    asc->ProcessSetActiveSinkDeviceEvent(noneEvent);
    EXPECT_EQ(false, asc->IsStopDelaying(device));
    EXPECT_EQ(NL_SLE_ASC_RELEASING, asc->GetASCStatus(coDevice));
    EXPECT_EQ(true, asc->activeSinkDevice_.GetAddress().empty());

    // 空流类型但未处于延迟停：不动作
    ASCService *ascIdle = new ASCService();
    ascIdle->AddConnectDevices(device);
    ascIdle->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ascIdle->SetStopDelayingFlag(device, false);
    ascIdle->ProcessSetActiveSinkDeviceEvent(noneEvent);
    EXPECT_EQ(NL_SLE_ASC_STARTED, ascIdle->GetASCStatus(device));

    // 组内无在席成员：切换请求被忽略
    ASCService *ascNoMember = new ASCService();
    ascNoMember->AddConnectDevices(device);
    ascNoMember->SetStopDelayingFlag(device, false);
    ASCMessage switchEvent {};
    switchEvent.dev_ = device.GetAddress();
    switchEvent.streamTypeBitMap_ = 1;
    ascNoMember->ProcessSetActiveSinkDeviceEvent(switchEvent);
    EXPECT_EQ(true, ascNoMember->activeSinkDevice_.GetAddress().empty());

    // 旧出声设备在延迟停：切换前先补执行旧设备的延迟停
    ASCService *ascSwitch = new ASCService();
    ascSwitch->AddConnectDevices(device);
    ascSwitch->AddConnectDevices(coDevice);
    ascSwitch->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    ascSwitch->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascSwitch->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    ascSwitch->activeSinkDevice_ = coDevice;
    ascSwitch->SetStopDelayingFlag(coDevice, true);
    ascSwitch->ProcessSetActiveSinkDeviceEvent(switchEvent);
    EXPECT_EQ(deviceStr, ascSwitch->activeSinkDevice_.GetAddress());
    EXPECT_EQ(coDeviceStr, ascSwitch->formerSinkDevice_.GetAddress());
    EXPECT_EQ(NL_SLE_ASC_RELEASING, ascSwitch->GetASCStatus(coDevice));

    // 停播定时器未停时销毁实例会有回调悬挂，用例末显式停表
    asc->DisableStopPlayingTimer(coDevice);
    ascSwitch->DisableStopPlayingTimer(coDevice);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().ClearQosM(coDevice);
    delete asc;
    delete ascIdle;
    delete ascNoMember;
    delete ascSwitch;
    HILOGI("ProcessSetActiveSink_Immediate_002 end");
}

// 记录音频框架收到的输出栈动作，用于断言栈流类型回调给出的启用/禁用动作
class AscActionRecordStub : public InterfaceASCCallback {
public:
    void OnAudioControlComplete(const NearlinkRawAddress &device, const NearlinkASCAudioControlResult &result) override
    {
        (void)device;
        (void)result;
    }

    void OnAddSleAudioDevice(const NearlinkRawAddress &device, uint32_t streamType, int32_t mediaVolume,
        int32_t callVolume) override
    {
        (void)device;
        (void)streamType;
        (void)mediaVolume;
        (void)callVolume;
    }

    void OnDeleteSleAudioDevice(const NearlinkRawAddress &device) override
    {
        (void)device;
    }

    void OnSleAudioDeviceActionChanged(const NearlinkRawAddress &device,
        const NearlinkASCAudioStreamInfo &streamInfo, int action) override
    {
        (void)device;
        (void)streamInfo;
        actionList_.push_back(action);
    }

    void OnAddSleVirtualAudioDevice(const NearlinkRawAddress &device, AudioStreamType streamType) override
    {
        (void)device;
        (void)streamType;
    }

    void OnDeleteSleVirtualAudioDevice(const NearlinkRawAddress &device) override
    {
        (void)device;
    }

    std::vector<int> actionList_;
};

/**
 * @tc.name: SpatialAudio_MaskMatrix_002
 * @tc.desc: 空间音频四个开关位各自独立翻转，重配判定按头动/固定模式在席状态与已有档位组合决定
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SpatialAudio_MaskMatrix_002, TestSize.Level1)
{
    HILOGI("SpatialAudio_MaskMatrix_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    QosM &qosM = QosM::GetInstance();
    QosM::GetInstance().ClearQosM(device);

    // 四个开关位：翻转到目标值后读取一致，重复设置同一值不动作
    asc->SetSpatialAudioModeEnabled(true);
    EXPECT_EQ(true, asc->IsSpatialAudioModeEnabled());
    asc->SetSpatialAudioModeEnabled(true);
    asc->SetSpatialAudioModeEnabled(false);
    EXPECT_EQ(false, asc->IsSpatialAudioModeEnabled());
    asc->SetSpatialAudioHeadTrackingEnabled(true);
    EXPECT_EQ(true, asc->IsSpatialAudioHeadTrackingEnabled());
    asc->SetSpatialAudioHeadTrackingEnabled(false);
    EXPECT_EQ(false, asc->IsSpatialAudioHeadTrackingEnabled());
    asc->SetSpatialAudioSourceTypeSupported(
        static_cast<uint8_t>(NL_SLE_ASC_SPATIAL_AUDIO_SOURCE_TYPE_STEREO));
    EXPECT_EQ(false, asc->IsSpatialAudioSourceTypeSupported());
    asc->SetSpatialAudioSourceTypeSupported(
        static_cast<uint8_t>(NL_SLE_ASC_SPATIAL_AUDIO_SOURCE_TYPE_STEREO + 1));
    EXPECT_EQ(true, asc->IsSpatialAudioSourceTypeSupported());
    asc->SetSpatialAdaptiveSwitchEnabled(true);
    EXPECT_EQ(true, asc->IsSpatialAudioAdaptiveSwitchEnabled());
    asc->SetSpatialAdaptiveSwitchEnabled(false);
    EXPECT_EQ(false, asc->IsSpatialAudioAdaptiveSwitchEnabled());

    // 头动打开且无Qos4：加Qos4需要重配；已存在则不再重配
    asc->SetSpatialAudioHeadTrackingEnabled(true);
    asc->SetSpatialAudioModeEnabled(false);
    asc->SetSpatialAdaptiveSwitchEnabled(false);
    EXPECT_EQ(true, asc->IsNeedReconfigSpatialAudio(device, AUDIO_STREAM_MUSIC, qosM));
    EXPECT_EQ(true, qosM.IsQos4Exist(device));
    EXPECT_EQ(false, asc->IsNeedReconfigSpatialAudio(device, AUDIO_STREAM_MUSIC, qosM));

    // 头动关闭、固定模式打开：先删Qos4再加Qos8
    asc->SetSpatialAudioHeadTrackingEnabled(false);
    asc->SetSpatialAudioModeEnabled(true);
    EXPECT_EQ(true, asc->IsNeedReconfigSpatialAudio(device, AUDIO_STREAM_MUSIC, qosM));
    EXPECT_EQ(false, qosM.IsQos4Exist(device));
    EXPECT_EQ(true, qosM.IsQosExist(device, NL_SLE_QOS_8));

    // 固定模式关闭：删Qos8，无新增档位故不触发重配
    asc->SetSpatialAudioModeEnabled(false);
    EXPECT_EQ(false, asc->IsNeedReconfigSpatialAudio(device, AUDIO_STREAM_MUSIC, qosM));
    EXPECT_EQ(false, qosM.IsQosExist(device, NL_SLE_QOS_8));

    // 视频流在播且全景音档位在席、空间音频打开：先摘掉全景音档位再按空间音频档位重配
    QosM::GetInstance().ClearQosM(device);
    (void)qosM.AddQos(device, NL_SLE_QOS_10);
    asc->GetStartedStreamList(device).push_back(AUDIO_STREAM_VIDEO);
    asc->SetSpatialAudioHeadTrackingEnabled(true);
    EXPECT_EQ(true, asc->IsNeedReconfigSpatialAudio(device, AUDIO_STREAM_VIDEO, qosM));
    EXPECT_EQ(false, qosM.IsQosExist(device, NL_SLE_QOS_10));
    EXPECT_EQ(true, qosM.IsQos4Exist(device));

    QosM::GetInstance().ClearQosM(device);
    delete asc;
    HILOGI("SpatialAudio_MaskMatrix_002 end");
}

/**
 * @tc.name: ChangeIsoParam_Reconfig_002
 * @tc.desc: 空间音频/全景音开关变化在音频业务激活且成员在播时触发重配置停流，未激活或流不相关时不动作
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ChangeIsoParam_Reconfig_002, TestSize.Level1)
{
    HILOGI("ChangeIsoParam_Reconfig_002 start");
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();

    // 音频业务未激活：空转
    ASCService *ascIdle = new ASCService();
    ascIdle->AddConnectDevices(coDevice);
    ascIdle->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascIdle->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    ascIdle->activeSinkDevice_ = coDevice;
    SetMockAudioServiceActivate(false);
    ascIdle->SetSpatialAudioHeadTrackingEnabled(true);
    ascIdle->ChangeIsoParamIfNeed();
    EXPECT_EQ(NL_SLE_ASC_STARTED, ascIdle->GetASCStatus(coDevice));

    // 激活且成员在播：头动打开触发重配置停流
    ASCService *ascSpatial = new ASCService();
    ascSpatial->AddConnectDevices(coDevice);
    ascSpatial->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascSpatial->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    ascSpatial->activeSinkDevice_ = coDevice;
    ascSpatial->SetStopDelayingFlag(coDevice, false);
    QosM::GetInstance().ClearQosM(coDevice);
    SetMockAudioServiceActivate(true);
    // 开关位翻转本身会触发一次重配
    ascSpatial->SetSpatialAudioHeadTrackingEnabled(true);
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_STOPPING, ascSpatial->GetASCStatus(coDevice));
    // 已进入重配后显式调用不再动作
    ascSpatial->ChangeIsoParamIfNeed();
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_STOPPING, ascSpatial->GetASCStatus(coDevice));

    // 开关位已在位（不经过触发器）时，显式调用按空间音频档位重配
    ASCService *ascSpatialExplicit = new ASCService();
    ascSpatialExplicit->AddConnectDevices(coDevice);
    ascSpatialExplicit->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascSpatialExplicit->SetStopDelayingFlag(coDevice, false);
    ascSpatialExplicit->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    ascSpatialExplicit->activeSinkDevice_ = coDevice;
    ascSpatialExplicit->spatialAudioStateMask =
        static_cast<uint8_t>(NL_SLE_ASC_SPATIAL_AUDIO_HEAD_TRACKING_ENABLED);
    QosM::GetInstance().ClearQosM(coDevice);
    ascSpatialExplicit->ChangeIsoParamIfNeed();
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_STOPPING, ascSpatialExplicit->GetASCStatus(coDevice));
    EXPECT_EQ(true, QosM::GetInstance().IsQos4Exist(coDevice));

    // 全景音首次打开：可切换类型的流按视频锁定并重配置
    ASCService *ascCol = new ASCService();
    ascCol->AddConnectDevices(coDevice);
    ascCol->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascCol->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    ascCol->activeSinkDevice_ = coDevice;
    QosM::GetInstance().ClearQosM(coDevice);
    ascCol->SetColAudioSwitchEnabled(true);
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_STOPPING, ascCol->GetASCStatus(coDevice));
    // 重复打开不重复触发（防抖）：状态保持重配置停流不改写
    ascCol->SetColAudioSwitchEnabled(true);
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_STOPPING, ascCol->GetASCStatus(coDevice));

    // 全景音打开但流类型不支持切换：不重配置
    ASCService *ascColVoice = new ASCService();
    ascColVoice->AddConnectDevices(coDevice);
    ascColVoice->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascColVoice->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_VOICE_CALL);
    ascColVoice->activeSinkDevice_ = coDevice;
    ascColVoice->SetColAudioSwitchEnabled(true);
    EXPECT_EQ(NL_SLE_ASC_STARTED, ascColVoice->GetASCStatus(coDevice));

    // 音频场景监听器注册可重复调用
    ASCService *ascListener = new ASCService();
    ascListener->RegisterAudioSceneListener();
    EXPECT_NE(nullptr, ascListener->extAudioSceneListener_);
    ascListener->RegisterAudioSceneListener();
    EXPECT_NE(nullptr, ascListener->extAudioSceneListener_);

    SetMockAudioServiceActivate(false);
    QosM::GetInstance().ClearQosM(coDevice);
    delete ascIdle;
    delete ascSpatial;
    delete ascSpatialExplicit;
    delete ascCol;
    delete ascColVoice;
    delete ascListener;
    HILOGI("ChangeIsoParam_Reconfig_002 end");
}

/**
 * @tc.name: AudioSceneSwitch_002
 * @tc.desc: 音频场景通话标记变化时才下发音量设备切换；未知动作不映射维测原因
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, AudioSceneSwitch_002, TestSize.Level1)
{
    HILOGI("AudioSceneSwitch_002 start");
    ASCService *asc = new ASCService();
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(coDevice);
    asc->activeSinkDevice_ = coDevice;
    asc->SetIsCallingFlag(false);

    ASCMessage event {};
    event.isCalling_ = true;
    asc->ProcessAudioSceneChangeEvent(event);
    EXPECT_EQ(true, asc->IsCalling());
    asc->ProcessAudioSceneChangeEvent(event);
    EXPECT_EQ(true, asc->IsCalling());
    event.isCalling_ = false;
    asc->ProcessAudioSceneChangeEvent(event);
    EXPECT_EQ(false, asc->IsCalling());

    // 维测原因映射：已知动作有原因，未知动作返回无效
    EXPECT_NE(UPDATE_VOICE_STACK_REASON_INVALID,
        asc->GetDftUpdateVoiceStackReason(static_cast<int>(UpdateOutputStackAction::ACTION_WEAR)));
    EXPECT_EQ(UPDATE_VOICE_STACK_REASON_INVALID, asc->GetDftUpdateVoiceStackReason(99));

    // 输出栈动作两个重载：已知动作映射维测原因后上报，未知动作直接上报
    asc->SleAudioDeviceActionChanged(NearlinkRawAddress(coDevice),
        static_cast<int>(UpdateOutputStackAction::ACTION_WEAR));
    asc->SleAudioDeviceActionChanged(NearlinkRawAddress(coDevice), 99);
    std::vector<struct AudioStreamInfo> streamData;
    asc->SleAudioDeviceActionChanged(NearlinkRawAddress(coDevice), streamData,
        static_cast<int>(UpdateOutputStackAction::ACTION_ENABLE_FROM_REMOTE));

    // 音频场景监听回调：通话类场景置通话标记，其余场景不置（映射在回调内同步完成，
    // 事件经异步处理器落到服务单例，映射腿在此已全部执行）
    auto sceneListener = std::make_shared<AudioSceneChangedListener>();
    sceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_RINGING);
    sceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_PHONE_CALL);
    sceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_PHONE_CHAT);
    sceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_VOICE_RINGING);
    sceneListener->OnAudioSceneChange(AudioStandard::AudioScene::AUDIO_SCENE_DEFAULT);

    delete asc;
    HILOGI("AudioSceneSwitch_002 end");
}

/**
 * @tc.name: PreferredOutput_Mute_002
 * @tc.desc: 输出设备变化监听记录上次输出类型，切回本机扬声器且上次是星闪时进入静音流程（无出声设备时流程空转）；空描述符不处理
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, PreferredOutput_Mute_002, TestSize.Level1)
{
    HILOGI("PreferredOutput_Mute_002 start");
    ASCService *asc = new ASCService();
    // 静音链作用在服务单例上，先清空出声设备让静音流程原地返回
    ASCService *ascService =
        static_cast<ASCService *>(SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    ASSERT_NE(nullptr, ascService);
    ascService->activeSinkDevice_.SetAddress("");

    asc->RegisterAudioPreferredOutPutDeviceChangeListener();
    ASSERT_NE(nullptr, asc->audioPreferredOutPutDeviceCallback_);
    asc->RegisterAudioPreferredOutPutDeviceChangeListener();
    auto listener = std::static_pointer_cast<ASCService::SleAudioPreferredOutPutDeviceChangeListener>(
        asc->audioPreferredOutPutDeviceCallback_);
    ASSERT_NE(nullptr, listener);

    std::vector<std::shared_ptr<AudioStandard::AudioDeviceDescriptor>> descriptorList;
    auto nearlinkDescriptor = std::make_shared<AudioStandard::AudioDeviceDescriptor>();
    nearlinkDescriptor->deviceType_ = AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK;
    nearlinkDescriptor->networkId_ = "NearlinkDevice";
    descriptorList.push_back(nearlinkDescriptor);
    listener->OnPreferredOutputDeviceUpdated(descriptorList);
    EXPECT_EQ(AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK, listener->outPutDeviceType_);

    // 切回本机扬声器：上次是星闪，进入静音流程
    auto speakerDescriptor = std::make_shared<AudioStandard::AudioDeviceDescriptor>();
    speakerDescriptor->deviceType_ = AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER;
    speakerDescriptor->networkId_ = "LocalDevice";
    descriptorList.clear();
    descriptorList.push_back(speakerDescriptor);
    listener->OnPreferredOutputDeviceUpdated(descriptorList);
    EXPECT_EQ(AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER, listener->outPutDeviceType_);

    // 空描述符直接返回，不覆盖上次类型
    std::vector<std::shared_ptr<AudioStandard::AudioDeviceDescriptor>> emptyList;
    listener->OnPreferredOutputDeviceUpdated(emptyList);
    EXPECT_EQ(AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER, listener->outPutDeviceType_);

    asc->UnregisterAudioPreferredOutPutDeviceChangeListener();
    EXPECT_EQ(nullptr, asc->audioPreferredOutPutDeviceCallback_);
    asc->UnregisterAudioPreferredOutPutDeviceChangeListener();

    delete asc;
    HILOGI("PreferredOutput_Mute_002 end");
}

/**
 * @tc.name: MusicMute_MediaState_002
 * @tc.desc: 自研出声设备的媒体态不是禁用态时不做释放静音，避免打断仍在播放的媒体
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, MusicMute_MediaState_002, TestSize.Level1)
{
    HILOGI("MusicMute_MediaState_002 start");
    ASCService *asc = new ASCService();
    ASCService *ascService =
        static_cast<ASCService *>(SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    ASSERT_NE(nullptr, ascService);

    // mock 对 deviceStr 返回媒体使能，自研耳机也不进入静音
    ascService->activeSinkDevice_ = RawAddress(deviceStr);
    SetMockVendorAudioDevice(deviceStr);
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, asc->SetMusicMuteWhenAudioRelease());
    // 非自研耳机同样不进入静音
    ClearMockVendorAudioDevice();
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, asc->SetMusicMuteWhenAudioRelease());
    ascService->activeSinkDevice_.SetAddress("");

    delete asc;
    HILOGI("MusicMute_MediaState_002 end");
}

/**
 * @tc.name: SubrateStatus_Matrix_002
 * @tc.desc: 链路周期状态记录与串行化：设置中不再受理新请求，同档位只允许一路提速，多路一起降到常用档
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SubrateStatus_Matrix_002, TestSize.Level1)
{
    HILOGI("SubrateStatus_Matrix_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    QosM::GetInstance().ClearQosM(device);

    // 状态记录：未设置过为初始态，写入与清除后一致
    EXPECT_EQ(NL_SLE_ASC_INIT, asc->GetASCSubRateStatus(device));
    asc->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_DEFAULT_SUBRATE);
    EXPECT_EQ(NL_SLE_ASC_SETTED, asc->GetASCSubRateStatus(device));
    asc->ClearASCSubrateInfo(device);
    EXPECT_EQ(NL_SLE_ASC_INIT, asc->GetASCSubRateStatus(device));

    // 起流时上一次还在设置中：回调后补设默认档并放弃本次起流配置
    asc->SetASCStartStreamChangeSubrateFlag(device, true);
    EXPECT_EQ(true, asc->IsASCNeedStartStreamChangeSubrate(device));
    bool needConfigStream = true;
    asc->SerialManagerSubrate(needConfigStream, device, NLSTK_DEFAULT_SUBRATE);
    EXPECT_EQ(false, needConfigStream);
    EXPECT_EQ(false, asc->IsASCNeedStartStreamChangeSubrate(device));
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->GetASCSubRateStatus(device));
    // 非默认档回调：同样不再继续配置起流
    needConfigStream = true;
    asc->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_DEFAULT_SUBRATE);
    asc->SerialManagerSubrate(needConfigStream, device, NLSTK_SUBRATE_1);
    EXPECT_EQ(false, needConfigStream);

    // 多路同时提速：只有一路时保持，两路已设置完成时一起降到常用档
    ASCService *ascLimit = new ASCService();
    ascLimit->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    ascLimit->ContrSubrateOneNumInMulConn(device, NLSTK_SUBRATE_1);
    EXPECT_EQ(NLSTK_SUBRATE_1, ascLimit->ascSubrateMap_[device.GetAddress()].subrateValue);
    ascLimit->ContrSubrateOneNumInMulConn(device, NLSTK_DEFAULT_SUBRATE);
    EXPECT_EQ(NLSTK_SUBRATE_1, ascLimit->ascSubrateMap_[device.GetAddress()].subrateValue);
    ascLimit->SetASCSubRateStatus(coDevice, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    ascLimit->ContrSubrateOneNumInMulConn(device, NLSTK_SUBRATE_1);
    EXPECT_EQ(NLSTK_SUBRATE_2, ascLimit->ascSubrateMap_[device.GetAddress()].subrateValue);
    EXPECT_EQ(NLSTK_SUBRATE_2, ascLimit->ascSubrateMap_[coDevice.GetAddress()].subrateValue);
    // 自研音频设备不参与限流
    ASCService *ascVendor = new ASCService();
    SetMockVendorAudioDevice(deviceStr);
    SetMockVendorAudioDevice(coDeviceStr);
    ascVendor->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    ascVendor->SetASCSubRateStatus(coDevice, NL_SLE_ASC_SETTED, NLSTK_SUBRATE_1);
    ascVendor->ContrSubrateOneNumInMulConn(device, NLSTK_SUBRATE_1);
    EXPECT_EQ(NLSTK_SUBRATE_1, ascVendor->ascSubrateMap_[device.GetAddress()].subrateValue);
    ClearMockVendorAudioDevice();

    // 请求受理门控：设置中拒绝、起播中拒绝、出声设备提速拒绝、空闲设备放行
    ASCService *ascReq = new ASCService();
    SleAcbSubrateParam param {};
    param.subrate = NLSTK_DEFAULT_SUBRATE;
    ascReq->SetASCSubRateStatus(device, NL_SLE_ASC_SETTING, NLSTK_DEFAULT_SUBRATE);
    EXPECT_EQ(false, ascReq->IsAllowSubrateChangeReq(device, param));
    ascReq->SetASCSubRateStatus(device, NL_SLE_ASC_SETTED, NLSTK_DEFAULT_SUBRATE);
    ascReq->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    EXPECT_EQ(false, ascReq->IsAllowSubrateChangeReq(device, param));
    ascReq->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(true, ascReq->IsAllowSubrateChangeReq(device, param));
    SetMockAudioServiceActivate(true);
    ascReq->activeSinkDevice_ = coDevice;
    param.subrate = NLSTK_SUBRATE_1;
    EXPECT_EQ(false, ascReq->IsAllowSubrateChangeReq(device, param));
    // 被拒请求经事件入口直接终止，不进入周期设置
    ASCMessage rejectEvent {};
    rejectEvent.dev_ = device.GetAddress();
    rejectEvent.subratePara_.subrate = NLSTK_SUBRATE_1;
    ascReq->ProcessSubrateChangeReq(rejectEvent);
    EXPECT_EQ(NL_SLE_ASC_SETTED, ascReq->GetASCSubRateStatus(device));
    SetMockAudioServiceActivate(false);

    // 链路周期回调：配置中推进到"已切换周期"并继续配置音频流；非配置中只记录状态
    ASCService *ascChanged = new ASCService();
    ascChanged->AddConnectDevices(device);
    QosM::GetInstance().ClearQosM(device);
    ascChanged->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.subrate_ = NLSTK_DEFAULT_SUBRATE;
    ascChanged->ProcessSubrateChangedEvent(event);
    EXPECT_EQ(NL_SLE_ASC_CONFIG_SUBRATE_CHANGED, ascChanged->GetASCStatus(device));
    // 重配置中则推进到"重配置已切换周期"
    ASCService *ascReconfig = new ASCService();
    ascReconfig->AddConnectDevices(device);
    QosM::GetInstance().ClearQosM(device);
    ascReconfig->SetASCStatus(device, NL_SLE_ASC_RECONFIGURING);
    ascReconfig->ProcessSubrateChangedEvent(event);
    EXPECT_EQ(NL_SLE_ASC_RECONFIG_SUBRATE_CHANGED, ascReconfig->GetASCStatus(device));
    // 非配置中状态不推进，但周期状态照常记录
    ASCService *ascIdle = new ASCService();
    ASCMessage idleEvent {};
    idleEvent.dev_ = device.GetAddress();
    idleEvent.subrate_ = NLSTK_DEFAULT_SUBRATE;
    ascIdle->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    ascIdle->ProcessSubrateChangedEvent(idleEvent);
    EXPECT_EQ(NL_SLE_ASC_CONNECTED, ascIdle->GetASCStatus(device));
    EXPECT_EQ(NL_SLE_ASC_SETTED, ascIdle->GetASCSubRateStatus(device));
    // 提速档回调：放弃继续配置并回到已设置
    ASCService *ascFast = new ASCService();
    ascFast->AddConnectDevices(device);
    ascFast->SetASCStatus(device, NL_SLE_ASC_CONFIGURING);
    ASCMessage fastEvent {};
    fastEvent.dev_ = device.GetAddress();
    fastEvent.subrate_ = NLSTK_SUBRATE_1;
    ascFast->ProcessSubrateChangedEvent(fastEvent);
    EXPECT_EQ(NL_SLE_ASC_CONFIGURING, ascFast->GetASCStatus(device));
    EXPECT_EQ(NL_SLE_ASC_SETTED, ascFast->GetASCSubRateStatus(device));

    // K歌流打点分支与其他流类型
    asc->AudioStreamTypeUe(device, AUDIO_STREAM_SING, NL_NO_ERROR);
    asc->AudioStreamTypeUe(device, AUDIO_STREAM_MUSIC, NL_NO_ERROR);

    delete asc;
    delete ascLimit;
    delete ascVendor;
    delete ascReq;
    delete ascChanged;
    delete ascReconfig;
    delete ascIdle;
    delete ascFast;
    HILOGI("SubrateStatus_Matrix_002 end");
}

/**
 * @tc.name: StackStreamType_Action_002
 * @tc.desc: 对端可用流类型变化时按音乐与通话两类是否齐备给出启用/禁用输出栈动作
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, StackStreamType_Action_002, TestSize.Level1)
{
    HILOGI("StackStreamType_Action_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    auto stub = std::make_shared<AscActionRecordStub>();
    asc->callback_ = stub;
    asc->AddConnectDevices(device);
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(AUDIO_STREAM_MUSIC, asc->GetProcessingStreamType(device));

    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.availableStreamType_ = static_cast<uint32_t>(AUDIO_STREAM_MUSIC | AUDIO_STREAM_VOICE_CALL);
    asc->ProcessStackStreamTypeChangeCbk(event);
    event.availableStreamType_ = static_cast<uint32_t>(AUDIO_STREAM_MUSIC);
    asc->ProcessStackStreamTypeChangeCbk(event);
    event.availableStreamType_ = 0;
    asc->ProcessStackStreamTypeChangeCbk(event);

    ASSERT_EQ(3U, stub->actionList_.size());
    EXPECT_EQ(static_cast<int>(UpdateOutputStackAction::ACTION_ENABLE_FROM_REMOTE), stub->actionList_[0]);
    EXPECT_EQ(static_cast<int>(UpdateOutputStackAction::ACTION_DISABLE_FROM_REMOTE), stub->actionList_[1]);
    EXPECT_EQ(static_cast<int>(UpdateOutputStackAction::ACTION_DISABLE_FROM_REMOTE), stub->actionList_[2]);

    delete asc;
    HILOGI("StackStreamType_Action_002 end");
}

/**
 * @tc.name: VoiceCallAutorate_Entry_002
 * @tc.desc: 通话自动码率入口按方向/档位/组号/长距能力逐层门控，能力不满足时清掉该组登记
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, VoiceCallAutorate_Entry_002, TestSize.Level1)
{
    HILOGI("VoiceCallAutorate_Entry_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    uint32_t groupId = CdsmService::GetService()->CdsmCreateGroup(device, {device, coDevice});
    ASSERT_EQ(1U, groupId);
    asc->activeSinkDevice_ = device;

    ASCMessage event {};
    event.whatM = ASC_STACK_AUTORATE_MSG_CBK;
    // 非法方向
    event.ascBitrate_.direction = 0;
    asc->ProcessVoiceCallAutoRateEvent(event);
    // 升码率档位不是64k
    event.ascBitrate_.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_UP;
    event.ascBitrate_.downBitrate = static_cast<uint16_t>(BPS_32);
    asc->ProcessVoiceCallAutoRateEvent(event);
    // 降码率档位不是32k
    event.ascBitrate_.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_DOWN;
    event.ascBitrate_.downBitrate = static_cast<uint16_t>(BPS_64);
    asc->ProcessVoiceCallAutoRateEvent(event);
    EXPECT_EQ(true, asc->ascAutorateMap_.empty());
    // 组号与出声设备所在组不一致
    event.ascBitrate_.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_UP;
    event.ascBitrate_.downBitrate = static_cast<uint16_t>(BPS_64);
    event.ascBitrate_.qosIndex = static_cast<uint8_t>(NL_SLE_QOS_3);
    event.ascBitrate_.groupId = static_cast<uint16_t>(groupId + 1);
    asc->ProcessVoiceCallAutoRateEvent(event);
    EXPECT_EQ(true, asc->ascAutorateMap_.empty());
    // 组号一致但长距通话能力不满足：已登记的组被清掉
    event.ascBitrate_.groupId = static_cast<uint16_t>(groupId);
    asc->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {coDeviceStr}, NL_SLE_ASC_INIT);
    asc->ProcessVoiceCallAutoRateEvent(event);
    EXPECT_EQ(0U, asc->ascAutorateMap_.count(groupId));

    CdsmService::GetService()->cdsmList_.Clear();
    delete asc;
    HILOGI("VoiceCallAutorate_Entry_002 end");
}

/**
 * @tc.name: PhyChange_Frame_002
 * @tc.desc: 通话自动变帧按成员逐个推进，全组切换完成才置成功；切换失败回滚并清组
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, PhyChange_Frame_002, TestSize.Level1)
{
    HILOGI("PhyChange_Frame_002 start");
    EnsureSleAdapterForAscTest();
    ASSERT_NE(nullptr, GetAscTestSleAdapter());
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    uint32_t groupId = CdsmService::GetService()->CdsmCreateGroup(device, {device, coDevice});
    ASSERT_EQ(1U, groupId);
    asc->activeSinkDevice_ = device;
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    asc->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr, coDeviceStr}, NL_SLE_ASC_INIT);

    // 推进首台设备的帧格式设置
    asc->HandleChangeFrameType();
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState);

    // 首台设置成功：全组未完成，继续推进第二台
    ASCMessage event {};
    event.dev_ = device.GetAddress();
    event.result_ = NL_NO_ERROR;
    event.frameType_ = CM_RADIO_FRAME_TYPE_1;
    event.phyType_ = CM_PHY_TYPE_1M;
    asc->ProcessFrameTypeChangedEvent(event);
    EXPECT_EQ(NL_SLE_ASC_SETTED, asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState);
    EXPECT_EQ(false, asc->ascAutorateMap_[groupId].isGroupFrameChangeSucc);
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->ascAutorateMap_[groupId].phyStatusList[1].frameChangeState);

    // 第二台设置成功：全组完成
    event.dev_ = coDevice.GetAddress();
    asc->ProcessFrameTypeChangedEvent(event);
    EXPECT_EQ(true, asc->ascAutorateMap_[groupId].isGroupFrameChangeSucc);

    // 组成员状态更新：地址不匹配或不在设置中的成员不受影响
    std::vector<AscPhyStatus> phyStatusList;
    AscPhyStatus otherStatus {};
    otherStatus.addr = "66:77:88:99:AA:BB";
    otherStatus.frameChangeState = NL_SLE_ASC_SETTING;
    phyStatusList.push_back(otherStatus);
    AscPhyStatus initStatus {};
    initStatus.addr = deviceStr;
    initStatus.frameChangeState = NL_SLE_ASC_INIT;
    phyStatusList.push_back(initStatus);
    asc->UpdatePhyStatus(phyStatusList, true, deviceStr, CM_RADIO_FRAME_TYPE_1, CM_PHY_TYPE_1M);
    EXPECT_EQ(NL_SLE_ASC_SETTING, phyStatusList[0].frameChangeState);
    EXPECT_EQ(NL_SLE_ASC_INIT, phyStatusList[1].frameChangeState);

    // 切换失败：回滚并清组
    ASCService *ascFail = new ASCService();
    ascFail->activeSinkDevice_ = device;
    ascFail->AddConnectDevices(device);
    ascFail->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ascFail->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr, coDeviceStr}, NL_SLE_ASC_SETTED);
    // 第二台尚未进入设置中：回滚时跳过，仅还原已切换成员
    ascFail->ascAutorateMap_[groupId].phyStatusList[1].frameChangeState = NL_SLE_ASC_INIT;
    ASCMessage failEvent {};
    failEvent.dev_ = device.GetAddress();
    failEvent.result_ = NL_SLE_ASC_RESULT_FAIL;
    ascFail->ProcessFrameTypeChangedEvent(failEvent);
    EXPECT_EQ(0U, ascFail->ascAutorateMap_.count(groupId));

    CdsmService::GetService()->cdsmList_.Clear();
    delete asc;
    delete ascFail;
    HILOGI("PhyChange_Frame_002 end");
}

/**
 * @tc.name: VoiceCallBitrate_Handler_002
 * @tc.desc: 通话切码率处理：升档失败直接清组，升档成功与降档成功都按目标位图逐成员下发；长距能力不满足时帧格式还原不动作
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, VoiceCallBitrate_Handler_002, TestSize.Level1)
{
    HILOGI("VoiceCallBitrate_Handler_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    uint32_t groupId = CdsmService::GetService()->CdsmCreateGroup(device, {device, coDevice});
    ASSERT_EQ(1U, groupId);
    asc->activeSinkDevice_ = device;
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);

    // 组未登记：直接返回
    asc->HandleChangeVoiceCallBitrate(NL_SLE_ASC_RESULT_SUCC);
    EXPECT_EQ(0U, asc->ascAutorateMap_.count(groupId));

    // 升档且底层通知失败：流程结束并清组
    asc->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr}, NL_SLE_ASC_SETTED);
    asc->HandleChangeVoiceCallBitrate(NL_SLE_ASC_RESULT_FAIL);
    EXPECT_EQ(0U, asc->ascAutorateMap_.count(groupId));

    // 升档成功：按目标位图逐成员下发，组保留
    asc->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr}, NL_SLE_ASC_SETTED);
    asc->HandleChangeVoiceCallBitrate(NL_SLE_ASC_RESULT_SUCC);
    EXPECT_EQ(1U, asc->ascAutorateMap_.count(groupId));

    // 降档：未在播或未连接成员跳过，其余照常下发
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CONNECTED);
    asc->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_DOWN,
        {deviceStr, coDeviceStr}, NL_SLE_ASC_SETTED);
    asc->HandleChangeVoiceCallBitrate(NL_SLE_ASC_RESULT_SUCC);
    EXPECT_EQ(1U, asc->ascAutorateMap_.count(groupId));

    // 长距通话能力不满足：帧格式还原与状态读写都是空操作
    uint8_t frameType = 0;
    uint8_t phyType = 0;
    asc->SetVoiceCallAcbStatus(device, CM_RADIO_FRAME_TYPE_4_M0, CM_PHY_TYPE_2M);
    asc->RecoverFrameTypeWhenReleaseStream(device);
    EXPECT_EQ(true, asc->GetVoiceCallAcbStatus(device, frameType, phyType));
    EXPECT_EQ(CM_RADIO_FRAME_TYPE_4_M0, frameType);
    RawAddress noEntryDevice = RawAddress("77:88:99:AA:BB:CC");
    asc->RecoverFrameTypeWhenReleaseStream(noEntryDevice);
    asc->SetVoiceCallAcbStatus(noEntryDevice, CM_RADIO_FRAME_TYPE_1, CM_PHY_TYPE_1M);
    EXPECT_EQ(false, asc->GetVoiceCallAcbStatus(noEntryDevice, frameType, phyType));

    CdsmService::GetService()->cdsmList_.Clear();
    delete asc;
    HILOGI("VoiceCallBitrate_Handler_002 end");
}

/**
 * @tc.name: BitrateCallback_Chain_002
 * @tc.desc: 码率变化回调与本地执行门控：对端切换结果登记进状态位，三方条件齐备才通知DSP，升档完成即清组
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, BitrateCallback_Chain_002, TestSize.Level1)
{
    HILOGI("BitrateCallback_Chain_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    uint32_t groupId = CdsmService::GetService()->CdsmCreateGroup(device, {device, coDevice});
    ASSERT_EQ(1U, groupId);
    asc->activeSinkDevice_ = device;
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);

    // 本地码率通知只更新组内码率与"本地已通知"状态位，不满足三方条件不通知DSP
    asc->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr}, NL_SLE_ASC_SETTED);
    ASCMessage event {};
    event.whatM = ASC_BITRATE_CBK_EVT;
    event.ascBitrate_.groupId = static_cast<uint16_t>(groupId);
    event.ascBitrate_.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_UP;
    event.ascBitrate_.labelId = 7;
    event.ascBitrate_.downBitrate = static_cast<uint16_t>(BPS_96);
    asc->ProcessChangeBitrateEvent(event);
    EXPECT_EQ(7, asc->ascAutorateMap_[groupId].ascBitrate.labelId);
    EXPECT_EQ(NL_SLE_ASC_VOICE_CALL_LOCAL_BITRATE_NTF, asc->ascAutorateMap_[groupId].changeDSPBitState);
    // 组不存在时直接按本次码率通知DSP
    event.ascBitrate_.groupId = static_cast<uint16_t>(groupId + 1);
    asc->ProcessChangeBitrateEvent(event);

    // 三方条件：升档只要本地+对端，降档还要求全组切帧完成
    EXPECT_EQ(true, asc->IsExcuteChangeLocalBitrateNow(groupId + 1));
    AscAutorateInfo &group = asc->ascAutorateMap_[groupId];
    group.changeDSPBitState = static_cast<uint8_t>(NL_SLE_ASC_VOICE_CALL_LOCAL_BITRATE_NTF |
        NL_SLE_ASC_VOICE_CALL_PEER_BITRATE_CHANED);
    group.ascBitrate.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_UP;
    EXPECT_EQ(true, asc->IsExcuteChangeLocalBitrateNow(groupId));
    group.ascBitrate.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_DOWN;
    group.isGroupFrameChangeSucc = false;
    EXPECT_EQ(false, asc->IsExcuteChangeLocalBitrateNow(groupId));
    group.isGroupFrameChangeSucc = true;
    EXPECT_EQ(true, asc->IsExcuteChangeLocalBitrateNow(groupId));

    // 对端切码率结果失败：上报后清组
    ASCService *ascPeer = new ASCService();
    ascPeer->AddConnectDevices(device);
    ascPeer->activeSinkDevice_ = device;
    ascPeer->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr}, NL_SLE_ASC_SETTED);
    ascPeer->CbkBitrateChanged(device, NL_SLE_ASC_RESULT_FAIL);
    EXPECT_EQ(0U, ascPeer->ascAutorateMap_.count(groupId));

    // 对端切换成功且全组尚未完成：继续推进本端切帧
    EnsureSleAdapterForAscTest();
    ASSERT_NE(nullptr, GetAscTestSleAdapter());
    ASCService *ascSucc = new ASCService();
    ascSucc->AddConnectDevices(device);
    ascSucc->activeSinkDevice_ = device;
    ascSucc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ascSucc->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr}, NL_SLE_ASC_INIT);
    ascSucc->CbkBitrateChanged(device, NL_SLE_ASC_RESULT_SUCC);
    EXPECT_EQ(NL_SLE_ASC_SETTING, ascSucc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState);
    delete ascSucc;

    // 本地码率下发：在播成员写入自动码率，通话升档完成后清组
    ASCService *ascLocal = new ASCService();
    ascLocal->AddConnectDevices(device);
    ascLocal->AddConnectDevices(coDevice);
    ascLocal->activeSinkDevice_ = device;
    ascLocal->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascLocal->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr}, NL_SLE_ASC_SETTED);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_3);
    AscBitrateChange ascBitrate {};
    ascBitrate.groupId = static_cast<uint16_t>(groupId);
    ascBitrate.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_UP;
    ascBitrate.downBitrate = static_cast<uint16_t>(BPS_64);
    ascLocal->UpdateLocalDspBitrate(ascBitrate);
    EXPECT_EQ(static_cast<uint16_t>(BPS_64), ascLocal->ascStatusMap_[coDeviceStr].autoRateBps);
    EXPECT_EQ(0U, ascLocal->ascAutorateMap_.count(groupId));

    // 非通话档位：成员自动码率照常写入，但不因升档清组
    ASCService *ascMedia = new ASCService();
    ascMedia->AddConnectDevices(device);
    ascMedia->AddConnectDevices(coDevice);
    ascMedia->activeSinkDevice_ = device;
    ascMedia->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascMedia->ascAutorateMap_[groupId] = BuildAscAutorateInfo(NL_SLE_ASC_VOICE_CALL_BITRATE_UP,
        {deviceStr}, NL_SLE_ASC_SETTED);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_1);
    ascMedia->UpdateLocalDspBitrate(ascBitrate);
    EXPECT_EQ(static_cast<uint16_t>(BPS_64), ascMedia->ascStatusMap_[coDeviceStr].autoRateBps);
    EXPECT_EQ(1U, ascMedia->ascAutorateMap_.count(groupId));

    QosM::GetInstance().ClearQosM(device);
    CdsmService::GetService()->cdsmList_.Clear();
    delete asc;
    delete ascPeer;
    delete ascLocal;
    delete ascMedia;
    HILOGI("BitrateCallback_Chain_002 end");
}

/**
 * @tc.name: ProcessEventDispatch_002
 * @tc.desc: 事件分发按事件类型进入基础/辅助/自动码率/空间音频四类处理器，未知事件不动作
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, ProcessEventDispatch_002, TestSize.Level1)
{
    HILOGI("ProcessEventDispatch_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);

    // 服务启停事件
    ASCMessage event {};
    event.whatM = ASC_SERVICE_STARTUP_EVT;
    asc->ProcessBaseEvent(event);
    EXPECT_EQ(true, asc->isStarted_.load());
    event.whatM = ASC_SERVICE_SHUTDOWN_EVT;
    asc->ProcessBaseEvent(event);
    EXPECT_EQ(false, asc->isStarted_.load());

    // 辅助事件：状态更新、角色更新、播放暂停缓存、停出声设备、超时事件、链路周期事件
    ASCMessage assist {};
    assist.dev_ = device.GetAddress();
    assist.whatM = ASC_UPDATE_NATURE_EVT;
    asc->ProcessAssistEvent(assist);
    assist.whatM = ASC_UPDATE_DEVICE_ROLE_EVT;
    asc->ProcessAssistEvent(assist);
    assist.whatM = ASC_SEND_PLAY_OR_PAUSE_EVT;
    assist.result_ = 1;
    asc->ProcessAssistEvent(assist);
    uint8_t playOrPauseKey = 0;
    EXPECT_EQ(true, asc->playOrPauseDevice_.GetValue(device.GetAddress(), playOrPauseKey));
    assist.whatM = ASC_STOP_SINK_EVT;
    asc->ProcessAssistEvent(assist);
    assist.whatM = ASC_STOP_DELAY_TIMEOUT_EVT;
    asc->ProcessAssistEvent(assist);
    assist.whatM = ASC_CONN_RPT_DELAY_TIMEOUT_EVT;
    asc->ProcessAssistEvent(assist);
    assist.whatM = ASC_SUBRATE_CHANGED_EVT;
    assist.subrate_ = NLSTK_DEFAULT_SUBRATE;
    asc->ProcessAssistEvent(assist);
    EXPECT_EQ(NL_SLE_ASC_SETTED, asc->GetASCSubRateStatus(device));
    assist.whatM = ASC_SUBRATE_CHANGE_REQ_EVT;
    assist.subratePara_.subrate = NLSTK_DEFAULT_SUBRATE;
    asc->ProcessAssistEvent(assist);
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->GetASCSubRateStatus(device));
    assist.whatM = ASC_AUDIO_SCENE_CHANGE_EVT;
    assist.isCalling_ = false;
    asc->ProcessAssistEvent(assist);
    assist.whatM = ASC_COL_AUDIO_SWITCH_CHANGE_EVT;
    assist.result_ = 1;
    asc->ProcessAssistEvent(assist);
    EXPECT_EQ(true, asc->isColAudioEnabled_.load());
    assist.whatM = 0xFFFF;
    asc->ProcessAssistEvent(assist);

    // 自动码率与空间音频子分发
    ASCMessage autoRate {};
    autoRate.whatM = ASC_BITRATE_CBK_EVT;
    asc->ProcessAutoRateEvent(autoRate);
    autoRate.whatM = ASC_FRAME_CHANGED_EVT;
    autoRate.dev_ = device.GetAddress();
    asc->ProcessAutoRateEvent(autoRate);
    autoRate.whatM = ASC_STACK_AUTORATE_MSG_CBK;
    autoRate.ascBitrate_.direction = 0;
    asc->ProcessAutoRateEvent(autoRate);
    autoRate.whatM = 0xFFFF;
    asc->ProcessAutoRateEvent(autoRate);

    ASCMessage spatial {};
    spatial.result_ = 0;
    spatial.whatM = ASC_SPATIAL_AUDIO_EVT;
    asc->ProcessSpatialAudioEvent(spatial);
    spatial.whatM = ASC_SPATIAL_AUDIO_HEAD_MOVE_EVT;
    asc->ProcessSpatialAudioEvent(spatial);
    spatial.whatM = ASC_SPATIAL_AUDIO_SOURCE_EVT;
    asc->ProcessSpatialAudioEvent(spatial);
    spatial.whatM = ASC_SPATIAL_AUDIO_ADAPTIVE_SWITCH_RENDER_EVT;
    asc->ProcessSpatialAudioEvent(spatial);
    spatial.whatM = 0xFFFF;
    asc->ProcessSpatialAudioEvent(spatial);

    // 顶层分发：栈回调与未知事件
    ASCMessage dispatch {};
    dispatch.dev_ = device.GetAddress();
    dispatch.whatM = ASC_STACK_LOCATION_CBK_EVT;
    dispatch.isLeft_ = false;
    asc->ProcessEvent(dispatch);
    dispatch.whatM = ASC_STACK_STREAM_TYPE_CBK_EVT;
    dispatch.availableStreamType_ = static_cast<uint32_t>(AUDIO_STREAM_MUSIC);
    asc->ProcessEvent(dispatch);
    dispatch.whatM = 0xFFFF;
    asc->ProcessEvent(dispatch);

    // 栈回调分发：0-4/7-9 走状态守卫腿，5/6（释放流/断连）为真清理腿
    //（有存量用例先例，此处实例不再销毁，后续腿跑在清理后的状态上）
    for (uint8_t stackType = 0; stackType <= 9; stackType++) {
        ASCMessage stackEvent {};
        stackEvent.dev_ = device.GetAddress();
        stackEvent.whatM = ASC_STACK_EVENT_CBK_EVT;
        stackEvent.eventType_ = stackType;
        stackEvent.result_ = NL_NO_ERROR;
        asc->ProcessStackCbkEvent(stackEvent);
    }
    ASCMessage unknownStackEvent {};
    unknownStackEvent.dev_ = device.GetAddress();
    unknownStackEvent.whatM = ASC_STACK_EVENT_CBK_EVT;
    unknownStackEvent.eventType_ = 0xFF;
    asc->ProcessStackCbkEvent(unknownStackEvent);

    // 音频流控制入口：非法流类型同步报错，合法命令转事件异步处理
    EXPECT_EQ(NL_SLE_ASC_ERROR_STREAMTYPE_ERROR,
        asc->AudioControl(device, static_cast<AudioStreamType>(AUDIO_STREAM_SING + 1),
            NL_SLE_ASC_CONTROL_CMD_START));
    EXPECT_EQ(NL_NO_ERROR, asc->AudioControl(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_START));
    EXPECT_EQ(NL_NO_ERROR, asc->AudioControl(device, AUDIO_STREAM_MUSIC, NL_SLE_ASC_CONTROL_CMD_STOP));
    EXPECT_EQ(NL_NO_ERROR, asc->AudioControl(device, AUDIO_STREAM_MUSIC, 0xFF));

    // 启停与位置回调会上抛异步任务并持有 this：等 50ms 收尾后按既有用例约定不销毁实例
    usleep(50000);
    CdsmService::GetService()->cdsmList_.Clear();
    HILOGI("ProcessEventDispatch_002 end");
}

/**
 * @tc.name: SyncWhenStartStream_CoSet_002
 * @tc.desc: 本机起来后若合作集对端空闲则同步唤醒对端起播，对端不空闲或本机缓存未清时不动作
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SyncWhenStartStream_CoSet_002, TestSize.Level1)
{
    HILOGI("SyncWhenStartStream_CoSet_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    asc->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    asc->SetSyncFlag(device, false);
    asc->SetNeedDisconnect(device, false);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    asc->GetStartedStreamList(coDevice).push_back(AUDIO_STREAM_MUSIC);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().ClearQosM(coDevice);

    // 对端已建流空闲：同步流表与档位后进入配置中，并打上单切双标记
    asc->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(NL_SLE_ASC_CONFIGURING, asc->GetASCStatus(coDevice));
    EXPECT_EQ(true, asc->IsSync(coDevice));
    EXPECT_EQ(AUDIO_STREAM_MUSIC, asc->GetProcessingStreamType(coDevice));

    // 对端在播时不重复唤醒
    ASCService *ascPlaying = new ASCService();
    ascPlaying->AddConnectDevices(device);
    ascPlaying->AddConnectDevices(coDevice);
    ascPlaying->SetASCStatus(device, NL_SLE_ASC_ADD_DATA_PATH);
    ascPlaying->SetProcessingStreamType(device, AUDIO_STREAM_MUSIC);
    ascPlaying->SetSyncFlag(device, false);
    ascPlaying->SetNeedDisconnect(device, false);
    ascPlaying->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    ascPlaying->SetSyncFlag(coDevice, false);
    QosM::GetInstance().ClearQosM(device);
    ascPlaying->CbkAddDataPath(device, NL_NO_ERROR);
    EXPECT_EQ(NL_SLE_ASC_STARTED, ascPlaying->GetASCStatus(coDevice));
    EXPECT_EQ(false, ascPlaying->IsSync(coDevice));

    // 本机待停缓存未清：本次不唤醒对端
    ASCService *ascBuff = new ASCService();
    ascBuff->AddConnectDevices(device);
    ascBuff->AddConnectDevices(coDevice);
    ascBuff->SetASCStatus(device, NL_SLE_ASC_STARTED);
    ascBuff->SetASCStatus(coDevice, NL_SLE_ASC_CREATED);
    ascBuff->GetStopBuff(device).push(AUDIO_STREAM_GAME);
    ascBuff->SyncWhenStartStream(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(NL_SLE_ASC_CREATED, ascBuff->GetASCStatus(coDevice));
    // 本机未在播：同样不唤醒
    ascBuff->GetStopBuff(device).pop();
    ascBuff->SetASCStatus(device, NL_SLE_ASC_CREATED);
    ascBuff->SyncWhenStartStream(device, AUDIO_STREAM_MUSIC);
    EXPECT_EQ(NL_SLE_ASC_CREATED, ascBuff->GetASCStatus(coDevice));

    asc->DisableStartPlayingTimer(coDevice);
    QosM::GetInstance().ClearQosM(device);
    QosM::GetInstance().ClearQosM(coDevice);
    delete asc;
    delete ascPlaying;
    delete ascBuff;
    HILOGI("SyncWhenStartStream_CoSet_002 end");
}

/**
 * @tc.name: SpatialAdaptiveListener_Gate_002
 * @tc.desc: 自适应空间音频开关监听只对有效地址的出声设备投递事件，空描述符/无效地址/非出声设备一律丢弃
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, SpatialAdaptiveListener_Gate_002, TestSize.Level1)
{
    HILOGI("SpatialAdaptiveListener_Gate_002 start");
    ASCService *ascService =
        static_cast<ASCService *>(SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    ASSERT_NE(nullptr, ascService);
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    ascService->activeSinkDevice_ = device;
    // 开关位从确定态起跑（单例的位可能被其它用例的异步事件改写）
    ascService->spatialAudioStateMask = 0;
    auto listener = std::make_shared<ASCService::SleSpatialAudioAdaptiveSwitchChangeListener>();

    // 空描述符与无效地址：不投递
    listener->OnAdaptiveSpatialRenderingEnabledChangeForAnyDevice(nullptr, true);
    auto descriptor = std::make_shared<AudioStandard::AudioDeviceDescriptor>();
    descriptor->macAddress_ = "invalid";
    listener->OnAdaptiveSpatialRenderingEnabledChangeForAnyDevice(descriptor, true);

    // 非出声设备：不投递
    descriptor->macAddress_ = coDevice.GetAddress();
    listener->OnAdaptiveSpatialRenderingEnabledChangeForAnyDevice(descriptor, true);
    // 三个丢弃分支都不投递：单例开关位保持关闭
    usleep(50000);
    EXPECT_EQ(false, ascService->IsSpatialAudioAdaptiveSwitchEnabled());

    // 出声设备：投递事件（异步处理）
    descriptor->macAddress_ = device.GetAddress();
    listener->OnAdaptiveSpatialRenderingEnabledChangeForAnyDevice(descriptor, false);
    usleep(50000);

    // 事件落地后的开关位由处理器同步驱动：打开置位、关闭复位
    ASCService *asc = new ASCService();
    ASCMessage event {};
    event.result_ = 1;
    asc->ProcessSpatialAudioAdaptiveSwitchRenderEvent(event);
    EXPECT_EQ(true, asc->IsSpatialAudioAdaptiveSwitchEnabled());
    event.result_ = 0;
    asc->ProcessSpatialAudioAdaptiveSwitchRenderEvent(event);
    EXPECT_EQ(false, asc->IsSpatialAudioAdaptiveSwitchEnabled());
    delete asc;
    ascService->spatialAudioStateMask = 0;
    ascService->activeSinkDevice_.SetAddress("");
    HILOGI("SpatialAdaptiveListener_Gate_002 end");
}

/**
 * @tc.name: LongRangeVoiceCall_Matrix_002
 * @tc.desc: 长距通话四道能力门全开后的完整链路：能力判定、自适应码率、16k采样率、自动变帧登记与推进、
 *           切同步链路失败回滚、释放流还原帧格式、合作集帧格式同步
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, LongRangeVoiceCall_Matrix_002, TestSize.Level1)
{
    HILOGI("LongRangeVoiceCall_Matrix_002 start");
    EnsureSleAdapterForAscTest();
    ASSERT_NE(nullptr, GetAscTestSleAdapter());
    // 打开长距通话四与门的全部注入开关（默认关，TearDown 统一复位）：
    // 本端自适应码率 + 本端帧4 + 对端自适应码率 + 对端帧4（能力索引经 mock 加载器提供）
    SetMockVoiceCallAutorateSupported(true);
    SetMockLocalFrameFourAbility(true);
    SetMockManuAbilityIndexEnabled(true);
    SetMockManuAbility(deviceStr, 4, true);
    SetMockManuAbility(deviceStr, 5, true);
    SetMockManuAbility(coDeviceStr, 4, true);
    SetMockManuAbility(coDeviceStr, 5, true);
    // 组内两台成员可见且均在播
    SetMockCdsmCoMemberEnabled(true);

    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);
    RawAddress coDevice = RawAddress(coDeviceStr);
    CdsmService::GetService()->cdsmList_.Clear();
    uint32_t groupId = CdsmService::GetService()->CdsmCreateGroup(device, {device, coDevice});
    ASSERT_EQ(1U, groupId);
    asc->activeSinkDevice_ = device;
    asc->AddConnectDevices(device);
    asc->AddConnectDevices(coDevice);
    asc->SetASCStatus(device, NL_SLE_ASC_STARTED);
    asc->SetASCStatus(coDevice, NL_SLE_ASC_STARTED);
    QosM::GetInstance().AddQos(device, NL_SLE_QOS_3);

    // 四道门全开：长距通话能力成立
    EXPECT_EQ(true, asc->GetLongRangeVoiceCallAbility(device));

    // 通话定义码率切换到自适应位图（上行与下行访问点各自取值）
    ASCService::JudgeL2HCParamStru paramIn {};
    paramIn.qos = NL_SLE_QOS_3;
    paramIn.codecId = ASC_CODEC_ID_L2HC_VOICE;
    paramIn.streamType = AUDIO_STREAM_VOICE_CALL;
    paramIn.pointType = NLSTK_ACTM_SOURCE_POINT;
    EXPECT_EQ(BPS_QOS3_AUTORATE_UP, asc->GetDefineBps(device, paramIn));
    paramIn.pointType = NLSTK_ACTM_SINK_POINT;
    EXPECT_EQ(BPS_QOS3_AUTORATE_DOWN, asc->GetDefineBps(device, paramIn));

    // 通话采样率：对端含 {16k,32k} 交集时帧4通话优先 16k，长距门关闭则回退 32k
    std::vector<AscProp> properties {};
    properties.emplace_back(BuildL2hcCodecProp(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD,
        ASC_VENDOR_ID_STANDARD,
        static_cast<uint16_t>((1 << ASC_SAMPLE_RATE_16KHZ) | (1 << ASC_SAMPLE_RATE_32KHZ)), 0, 0, 0));
    asc->SaveProperty(device, properties);
    SetMockManuAbility(deviceStr, 4, false);
    EXPECT_EQ(ASC_SAMPLE_RATE_32KHZ, asc->SelectCodecSampleRatePolicy(device,
        BuildCodecKey(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD), paramIn));
    SetMockManuAbility(deviceStr, 4, true);
    EXPECT_EQ(ASC_SAMPLE_RATE_16KHZ, asc->SelectCodecSampleRatePolicy(device,
        BuildCodecKey(ASC_CODEC_ID_L2HC_VOICE, ASC_COMPANY_ID_STANDARD, ASC_VENDOR_ID_STANDARD), paramIn));

    // 长距链自动码率事件真正登记并推进切帧：首台进入设置中，帧格式切到帧1/1M
    ASCMessage event {};
    event.whatM = ASC_STACK_AUTORATE_MSG_CBK;
    event.eventType_ = ASC_CHANGE_FRAME_TYPE_REQ;
    event.result_ = NL_NO_ERROR;
    event.ascBitrate_.groupId = static_cast<uint16_t>(groupId);
    event.ascBitrate_.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_UP;
    event.ascBitrate_.qosIndex = static_cast<uint8_t>(NL_SLE_QOS_3);
    event.ascBitrate_.labelId = 5;
    event.ascBitrate_.downBitrate = static_cast<uint16_t>(BPS_64);
    asc->ProcessVoiceCallAutoRateEvent(event);
    EXPECT_EQ(1U, asc->ascAutorateMap_.count(groupId));
    EXPECT_EQ(NL_SLE_ASC_SETTING, asc->ascAutorateMap_[groupId].phyStatusList[0].frameChangeState);
    uint8_t frameType = 0;
    uint8_t phyType = 0;
    EXPECT_EQ(true, asc->GetVoiceCallAcbStatus(device, frameType, phyType));
    EXPECT_EQ(CM_RADIO_FRAME_TYPE_1, frameType);
    EXPECT_EQ(CM_PHY_TYPE_1M, phyType);

    // 升档切同步链路失败：已切换成功的成员回滚到帧4/2M，未切换成员跳过
    asc->ascAutorateMap_[groupId].phyStatusList[1].frameChangeState = NL_SLE_ASC_SETTED;
    event.eventType_ = ASC_CHANGE_LABEL_ID_RSP;
    event.result_ = NL_SLE_ASC_RESULT_FAIL;
    asc->ProcessVoiceCallAutoRateEvent(event);
    EXPECT_EQ(true, asc->GetVoiceCallAcbStatus(coDevice, frameType, phyType));
    EXPECT_EQ(CM_RADIO_FRAME_TYPE_4_M0, frameType);
    EXPECT_EQ(CM_PHY_TYPE_2M, phyType);

    // 降档切同步链路：无论成败流程结束并清组
    event.ascBitrate_.direction = NL_SLE_ASC_VOICE_CALL_BITRATE_DOWN;
    event.ascBitrate_.downBitrate = static_cast<uint16_t>(BPS_32);
    event.result_ = NL_NO_ERROR;
    asc->ProcessVoiceCallAutoRateEvent(event);
    EXPECT_EQ(0U, asc->ascAutorateMap_.count(groupId));

    // 释放流还原帧格式真腿：帧4/2M 回到帧1/1M
    asc->SetVoiceCallAcbStatus(device, CM_RADIO_FRAME_TYPE_4_M0, CM_PHY_TYPE_2M);
    asc->RecoverFrameTypeWhenReleaseStream(device);
    EXPECT_EQ(true, asc->GetVoiceCallAcbStatus(device, frameType, phyType));
    EXPECT_EQ(CM_RADIO_FRAME_TYPE_1, frameType);
    EXPECT_EQ(CM_PHY_TYPE_1M, phyType);

    // 合作集帧格式同步真腿：对端帧格式同步到本机并下发
    asc->SetVoiceCallAcbStatus(coDevice, CM_RADIO_FRAME_TYPE_4_M0, CM_PHY_TYPE_2M);
    asc->SyncAcbPhyStatusWithCoSetDevice(device, coDevice);
    EXPECT_EQ(true, asc->GetVoiceCallAcbStatus(device, frameType, phyType));
    EXPECT_EQ(CM_RADIO_FRAME_TYPE_4_M0, frameType);
    EXPECT_EQ(CM_PHY_TYPE_2M, phyType);

    // 帧4通话与自适应能力通知（栈边界由 mock 承接，冒烟）
    AscQosmInfo qosmInfo {};
    qosmInfo.qosIndex = static_cast<uint8_t>(NL_SLE_QOS_3);
    asc->NotifyVoiceCallAutorateAblityToActm(device, qosmInfo);

    delete asc;
    HILOGI("LongRangeVoiceCall_Matrix_002 end");
}

/**
 * @tc.name: DualRecAbility_StreamQos_002
 * @tc.desc: 双耳录音能力按本端配置与对端能力位与门判定，能力成立时录音流档位锁定 QOS5
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, DualRecAbility_StreamQos_002, TestSize.Level1)
{
    HILOGI("DualRecAbility_StreamQos_002 start");
    // 本端能力状态在实例内首次判定后缓存，三腿各用独立实例
    SetMockManuAbilityIndexEnabled(true);
    RawAddress device = RawAddress(deviceStr);

    // 本端支持且对端具备能力位：能力成立，录音流锁定 QOS5
    SetMockDualRecordSupported(true);
    SetMockManuAbility(deviceStr, 2, true);
    ASCService *ascBoth = new ASCService();
    ascBoth->AddConnectDevices(device);
    EXPECT_EQ(true, ascBoth->GetDualRecordAbility(device));
    EXPECT_EQ(NL_SLE_QOS_5, ascBoth->GetStreamQos(device, AUDIO_STREAM_RECORD));
    delete ascBoth;

    // 对端能力位撤下：能力不成立，录音流回退默认档
    SetMockManuAbility(deviceStr, 2, false);
    ASCService *ascPeerOff = new ASCService();
    ascPeerOff->AddConnectDevices(device);
    EXPECT_EQ(false, ascPeerOff->GetDualRecordAbility(device));
    EXPECT_EQ(NL_SLE_QOS_3, ascPeerOff->GetStreamQos(device, AUDIO_STREAM_RECORD));
    delete ascPeerOff;

    // 本端不支持：对端具备也不成立
    SetMockManuAbility(deviceStr, 2, true);
    SetMockDualRecordSupported(false);
    ASCService *ascLocalOff = new ASCService();
    ascLocalOff->AddConnectDevices(device);
    EXPECT_EQ(false, ascLocalOff->GetDualRecordAbility(device));
    EXPECT_EQ(NL_SLE_QOS_3, ascLocalOff->GetStreamQos(device, AUDIO_STREAM_RECORD));
    delete ascLocalOff;

    HILOGI("DualRecAbility_StreamQos_002 end");
}

/**
 * @tc.name: AscTimerMapReuse_002
 * @tc.desc: 四类定时器重复启动复用同一表项不重复创建，停止时按表项操作，延迟上报停止受标记门控
 * @tc.type: FUNC
 */
HWTEST_F(ASCServiceTest, AscTimerMapReuse_002, TestSize.Level1)
{
    HILOGI("AscTimerMapReuse_002 start");
    ASCService *asc = new ASCService();
    RawAddress device = RawAddress(deviceStr);

    // 起播定时器：重复启动复用同一表项，可停止（Start 返回值依赖定时器注册，
    // 裸进程下不确定，不断言；Stop 无论是否注册过都返回成功）
    asc->EnableStartPlayingTimer(device);
    asc->EnableStartPlayingTimer(device);
    EXPECT_EQ(1U, asc->startPlayingTimer_.size());
    EXPECT_NE(nullptr, asc->startPlayingTimer_[device.GetAddress()]);
    EXPECT_EQ(true, asc->DisableStartPlayingTimer(device));

    // 停播定时器
    asc->EnableStopPlayingTimer(device);
    asc->EnableStopPlayingTimer(device);
    EXPECT_EQ(1U, asc->stopPlayingTimer_.size());
    EXPECT_NE(nullptr, asc->stopPlayingTimer_[device.GetAddress()]);
    EXPECT_EQ(true, asc->DisableStopPlayingTimer(device));

    // 延迟停流定时器
    asc->EnableStopDelayTimer(device);
    asc->EnableStopDelayTimer(device);
    EXPECT_EQ(1U, asc->stopDelayTimer_.size());
    EXPECT_NE(nullptr, asc->stopDelayTimer_[device.GetAddress()]);
    EXPECT_EQ(true, asc->DisableStopDelayTimer(device));

    // 延迟上报定时器：未处于延迟中时停止被拒绝，置位后可停
    asc->SetASCStatus(device, NL_SLE_ASC_CONNECTED);
    EXPECT_EQ(false, asc->StopConnRptDelayTimer(device));
    asc->SetConnRptDelayingFlag(device, true);
    asc->StartConnRptDelayTimer(device);
    asc->StartConnRptDelayTimer(device);
    EXPECT_EQ(1U, asc->connRptDelayTimer_.size());
    EXPECT_NE(nullptr, asc->connRptDelayTimer_[device.GetAddress()]);
    EXPECT_EQ(true, asc->StopConnRptDelayTimer(device));
    asc->SetConnRptDelayingFlag(device, false);

    delete asc;
    HILOGI("AscTimerMapReuse_002 end");
}

}  // namespace Nearlink
}  // namespace OHOS
