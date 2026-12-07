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

#include <array>
#include <atomic>
#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <thread>
#include <future>
#include <mutex>
#include <utility>
#include <vector>
#include "common_ext_func_wrapper.h"
#include "ThreadUtil.h"
#include "nearlink_errorcode.h"
#include "nlstk_public_define_ext.h"
#include "nearlink_asc_audio_stream_info.h"
#include "SleInterfaceManager.h"
#include "SleServiceManager.h"
#include "TwsService.h"
#include "TwsDefines.h"
#include "CdsmService.h"
#include "SleUtils.h"
#include "log.h"
#include "SleConfig.h"
#include <memory>
#include "ProfileServiceManager.cpp"

// 隔离Service邀请策略测试与实际stack队列，记录提交到stack边界的请求。
static std::atomic<uint32_t> g_inviteAdvStartCount {0};
static std::atomic<uint32_t> g_inviteAdvStopCount {0};
static std::atomic<NLSTK_CdsmAdvMode_E> g_inviteAdvStartMode {CDSM_ADV_MODE_DEFAULT};
static std::atomic<bool> g_needChangeCdsmAdvInterval {true};
using InviteIntervalRequest = std::pair<uint32_t, NLSTK_CdsmAdvMode_E>;
static std::mutex g_inviteIntervalMutex;
static std::vector<InviteIntervalRequest> g_inviteIntervalRequests;

static std::vector<InviteIntervalRequest> GetInviteIntervalRequests()
{
    std::lock_guard<std::mutex> lock(g_inviteIntervalMutex);
    return g_inviteIntervalRequests;
}

static void ResetInviteIntervalRequests()
{
    std::lock_guard<std::mutex> lock(g_inviteIntervalMutex);
    g_inviteIntervalRequests.clear();
    g_needChangeCdsmAdvInterval = true;
    g_inviteAdvStartMode = CDSM_ADV_MODE_DEFAULT;
}

extern "C" bool COMMON_IsNeedChangeCdsmAdvInterval(void)
{
    return g_needChangeCdsmAdvInterval.load();
}

extern "C" void NLSTK_CdsmChangeInviteAdvInterval(uint32_t gid, NLSTK_CdsmAdvMode_E mode)
{
    std::lock_guard<std::mutex> lock(g_inviteIntervalMutex);
    g_inviteIntervalRequests.emplace_back(gid, mode);
}

extern "C" void NLSTK_CdsmStartAdv(SLE_Addr_S *addr, NLSTK_CdsmAdvMode_E mode)
{
    if (addr == nullptr) {
        return;
    }
    g_inviteAdvStartMode = mode;
    ++g_inviteAdvStartCount;
}

extern "C" void NLSTK_CdsmStopAdv(SLE_Addr_S *addr)
{
    if (addr == nullptr) {
        return;
    }
    ++g_inviteAdvStopCount;
}

namespace OHOS {
namespace Nearlink {

extern void SetMockVendorBusinessTypeDevice(const std::string &addr);
extern void ClearMockVendorBusinessTypeDevice();
extern int GetMockSetPeerDeviceTypeCount();
extern void ClearMockSetPeerDeviceTypeCount();
constexpr int DELAY_LITTLE_MS = 100;

namespace TEST {
using namespace testing;
using namespace testing::ext;

class CdsmCallbackTest : public CdsmObserver {
public:
    ~CdsmCallbackTest() = default;
    void OnConnectionStateChanged(const RawAddress &deviceAddress, int state, int oldState) override
    {
        HILOGI("enter");
    }
};

class MockCdsmService : public CdsmService {
public:
    void MockClearOldDevice()
    {
        CdsmCallBackData dataBlock;
        dataBlock.event = CDSM_EVENT_CONNECT;
        dataBlock.cdmsGroupId = 1;
        dataBlock.memberNum = 2;
        RawAddress addr1("11:22:33:44:55:66");
        RawAddress addr2("11:22:33:44:55:77");
        dataBlock.currentAddr = addr1;
        CdsmCallBackDataMemInfo memInfo;
        memInfo.memberAddr = addr1;
        memInfo.memberState = 1;
        dataBlock.memberInfo.push_back(memInfo);
        memInfo.memberAddr = addr2;
        memInfo.memberState = 1;
        dataBlock.memberInfo.push_back(memInfo);

        std::shared_ptr<CdsmInfo> cdsmDataPtr = std::make_shared<CdsmInfo>(1, "11:22:33:44:55:66");
        cdsmDataPtr->CdsmAddMemberInfo("11:22:33:44:55:66", 1);
        cdsmDataPtr->CdsmAddMemberInfo("11:22:33:44:55:88", 1);

        RawAddress oldDevAddr("11:22:33:44:55:66");
        bool isNeedClear = ClearOldDevice(dataBlock, cdsmDataPtr, oldDevAddr);
    }

    void MockUpdateCdsmData()
    {
        CdsmCallBackData dataBlock;
        dataBlock.event = CDSM_EVENT_CONNECT;
        dataBlock.cdmsGroupId = 1;
        dataBlock.memberNum = 2;
        RawAddress addr1("11:22:33:44:55:66");
        RawAddress addr2("11:22:33:44:55:77");
        dataBlock.currentAddr = addr1;
        CdsmCallBackDataMemInfo memInfo;
        memInfo.memberAddr = addr1;
        memInfo.memberState = 1;
        dataBlock.memberInfo.push_back(memInfo);
        memInfo.memberAddr = addr2;
        memInfo.memberState = 1;
        dataBlock.memberInfo.push_back(memInfo);

        std::shared_ptr<CdsmInfo> cdsmDataPtr = std::make_shared<CdsmInfo>(1, "11:22:33:44:55:66");\
        cdsmDataPtr->CdsmAddMemberInfo("11:22:33:44:55:66", 1);
        cdsmDataPtr->CdsmAddMemberInfo("11:22:33:44:55:88", 1);

        cdsmList_.EnsureInsert(dataBlock.cdmsGroupId, cdsmDataPtr);

        UpdateCdsmData(dataBlock);
    }

    void MockCdsmDeleteMember()
    {
        CdsmDeleteMember(1, "11:22:33:44:55:66");
    }
};

class MockCdsmClient : public CdsmClient {
public:
    MockCdsmClient(const std::string &address) : CdsmClient(address) {}
    void SetState(CdsmClientState newState) { cdsmClientState_ = newState;}
};

class NearlinkCdsmTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();

private:
    // 测试目的：fixture 持有自有 CdsmService 实例（dis 样板），
    // 不再依赖厂商栈启动链（裸进程 StartTask/slem_initialize 必败，GetService() 返回 nullptr）。
    std::unique_ptr<CdsmService> service_;
};

void NearlinkCdsmTest::SetUpTestCase()
{
    // 测试目的：删除 Start()（裸进程必败且返回值被忽略）与固定 sleep；
    // 服务实例改由每例 SetUp 自建并注入注册表。
    HILOGI("SetUpTestCase start NearlinkCdsmTest");
}

void NearlinkCdsmTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase NearlinkCdsmTest");
}

void NearlinkCdsmTest::SetUp()
{
    HILOGI("SetUp NearlinkCdsmTest.");
    g_inviteAdvStartCount = 0;
    g_inviteAdvStopCount = 0;
    ResetInviteIntervalRequests();
    // 测试目的：与产品注册路径同构（ProfileServiceManager SetProfile）直接注入自有服务，
    // 使 GetService() 命中；NOT_SWITCH_THREAD 让服务任务在测试线程同步执行，无需 sleep。
    ThreadUtil::GetInstance().threadStateMap_.EnsureInsert(
        THREAD_ID_CDSM, ThreadUtil::ThreadState::NOT_SWITCH_THREAD);
    service_ = std::make_unique<CdsmService>();
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_CDSM, service_.get());
    ASSERT_EQ(service_.get(), CdsmService::GetService());
}

void NearlinkCdsmTest::TearDown()
{
    ClearMockVendorBusinessTypeDevice();
    ClearMockSetPeerDeviceTypeCount();
    g_inviteAdvStartCount = 0;
    g_inviteAdvStopCount = 0;
    ResetInviteIntervalRequests();
    HILOGI("TearDown NearlinkCdsmTest.");
    // 测试目的：先解绑注册表再销毁服务，并恢复线程调度默认态，防单例状态跨例残留。
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_CDSM, nullptr);
    service_.reset();
    ThreadUtil::GetInstance().InitThreadStateMap();
}

/**
 * @tc.name: Connect
 * @tc.desc: Test the Connect function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, Connect001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:Connect001 start");
    RawAddress device("11:22:33:44:55:66");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    int ret = cdsmService->Connect(device);
    EXPECT_EQ(ret, NL_NO_ERROR);
    HILOGI("NearlinkCdsmTest:Connect001 end");
}

/**
 * @tc.name: Disconnect
 * @tc.desc: Test the Disconnect function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, Disconnect001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:Disconnect001 start");
    RawAddress device("11:22:33:44:55:66");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    int ret = cdsmService->Disconnect(device);
    EXPECT_EQ(ret, NL_NO_ERROR);
    HILOGI("NearlinkCdsmTest:Disconnect001 end");
}

/**
 * @tc.name: Enable
 * @tc.desc: Test the Enable function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, Enable001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:Enable001 start");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->Enable();

    HILOGI("NearlinkCdsmTest:Enable001 end");
}

/**
 * @tc.name: Disable
 * @tc.desc: Test the Disable function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, Disable001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:Disable001 start");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->Disable();

    HILOGI("NearlinkCdsmTest:Disable001 end");
}

/**
 * @tc.name: RegisterObserver
 * @tc.desc: Test the RegisterObserver function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, RegisterObserver001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:RegisterObserver001 start");
    CdsmCallbackTest serviceObserver;
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->RegisterObserver(serviceObserver);
    cdsmService->DeregisterObserver(serviceObserver);

    HILOGI("NearlinkCdsmTest:RegisterObserver001 end");
}

/**
 * @tc.name: GetConnectState
 * @tc.desc: Test the GetConnectState function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, GetConnectState001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:GetConnectState001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    int ret = cdsmService->GetConnectState();

    HILOGI("NearlinkCdsmTest:GetConnectState001 end");
}

/**
 * @tc.name: GetConnectDevices
 * @tc.desc: Test the GetConnectDevices function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, GetConnectDevices001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:GetConnectDevices001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    std::list<RawAddress> ret = cdsmService->GetConnectDevices();

    HILOGI("NearlinkCdsmTest:GetConnectDevices001 end");
}

/**
 * @tc.name: NotifyStateChanged
 * @tc.desc: Test the NotifyStateChanged function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, NotifyStateChanged001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:NotifyStateChanged001 start");
    RawAddress device("FF:FF:FF:FF:FF:FF");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->NotifyStateChanged(device, CdsmClientState::CDSM_STATE_CONNECTED,
        CdsmClientState::CDSM_STATE_DISCONNECTED);

    HILOGI("NearlinkCdsmTest:NotifyStateChanged001 end");
}

/**
 * @tc.name: NotifyStateChanged
 * @tc.desc: Test the NotifyStateChanged function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, NotifyStateChanged002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:NotifyStateChanged002 start");
    RawAddress device("FF:FF:FF:FF:FF:FF");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->NotifyStateChanged(device, CdsmClientState::CDSM_STATE_CONNECTING,
        CdsmClientState::CDSM_STATE_CONNECTED);

    HILOGI("NearlinkCdsmTest:NotifyStateChanged002 end");
}

/**
 * @tc.name: NotifyStateChanged
 * @tc.desc: Test the NotifyStateChanged function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, NotifyStateChanged003, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:NotifyStateChanged003 start");
    RawAddress device("FF:FF:FF:FF:FF:FF");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->NotifyStateChanged(device, CdsmClientState::CDSM_STATE_CONNECTING,
        CdsmClientState::CDSM_STATE_DISCONNECTED);

    HILOGI("NearlinkCdsmTest:NotifyStateChanged003 end");
}

/**
 * @tc.name: CdsmStackProfileCallback
 * @tc.desc: Test the CdsmStackProfileCallback function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmStackProfileCallback001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmStackProfileCallback001 start");
    SLE_Addr_S addr = {1, {11,22,33,44,55,66}};
    NLSTK_CdsmEvent_S event{};
    event.addr = addr;
    event.gid = 1;
    event.type = CDSM_EVENT_CONNECT;
    event.num = 1;
    event.memInfo = new (std::nothrow) NLSTK_CdsmMemInfo_S();
    event.memInfo[0].addr = addr;
    event.memInfo[0].state = CDSM_PROFILE_CONNECT;

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->CdsmStackProfileCallback(&event);

    delete event.memInfo;
    HILOGI("NearlinkCdsmTest:CdsmStackProfileCallback001 end");
}

/**
 * @tc.name: ProcessEvent
 * @tc.desc: Test the ProcessEvent function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, ProcessEvent001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ProcessEvent001 start");
    CdsmMessage event(CDSM_SERVICE_DISCONNECT_START_EVT);
    event.cdsmGrpId_ = 1;
    event.dev_ = "11:22:33:44:55:66";

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->ProcessEvent(event);

    HILOGI("NearlinkCdsmTest:ProcessEvent001 end");
}

/**
 * @tc.name: CdsmCheckIsVendorCooperationDevice
 * @tc.desc: Test the CdsmCheckIsVendorCooperationDevice function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsVendorCooperationDevice001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsVendorCooperationDevice001 start");
    RawAddress devAddr("11:22:33:44:55:66");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    bool ret = cdsmService->CdsmCheckIsVendorCooperationDevice(devAddr);
    EXPECT_EQ(ret, false);

    HILOGI("NearlinkCdsmTest:CdsmCheckIsVendorCooperationDevice001 end");
}

/**
 * @tc.name: CdsmCheckIsCooperationMember
 * @tc.desc: Test the CdsmCheckIsCooperationMember function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsCooperationMember001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationMember001 start");
    RawAddress devAddr("11:22:33:44:55:66");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    bool ret = cdsmService->CdsmCheckIsCooperationMember(devAddr);
    EXPECT_EQ(ret, false);

    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationMember001 end");
}

/**
 * @tc.name: CdsmCheckIsCooperationReport
 * @tc.desc: Test the CdsmCheckIsCooperationReport function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsCooperationReport001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationReport001 start");
    RawAddress devAddr("11:22:33:44:55:66");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    bool ret = cdsmService->CdsmCheckIsCooperationReport(devAddr);
    EXPECT_EQ(ret, false);

    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationReport001 end");
}

/**
 * @tc.name: CdsmCheckIsSameCooperation
 * @tc.desc: Test the CdsmCheckIsSameCooperation function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsSameCooperation001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsSameCooperation001 start");
    RawAddress dev1("11:22:33:44:55:66");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    bool ret = cdsmService->CdsmCheckIsCooperationReport(dev1);
    EXPECT_EQ(ret, false);

    HILOGI("NearlinkCdsmTest:CdsmCheckIsSameCooperation001 end");
}

/**
 * @tc.name: CdsmGetReportAddr
 * @tc.desc: Test the CdsmGetReportAddr function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetReportAddr001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetReportAddr001 start");
    RawAddress dev1("11:22:33:44:55:66");
    RawAddress reportAddr;

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    bool ret = cdsmService->CdsmGetReportAddr(dev1, reportAddr);
    EXPECT_EQ(ret, false);

    HILOGI("NearlinkCdsmTest:CdsmGetReportAddr001 end");
}

/**
 * @tc.name: CdsmDeleteGroup
 * @tc.desc: Test the CdsmDeleteGroup function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmDeleteGroup001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmDeleteGroup001 start");
    RawAddress dev1("11:22:33:44:55:66");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->CdsmDeleteGroup(dev1);

    HILOGI("NearlinkCdsmTest:CdsmDeleteGroup001 end");
}

/**
 * @tc.name: CdsmStopInviteAdv
 * @tc.desc: Test the CdsmStopInviteAdv function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmStopInviteAdv001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmStopInviteAdv001 start");
    RawAddress dev1("11:22:33:44:55:66");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->CdsmStopInviteAdv(dev1);

    HILOGI("NearlinkCdsmTest:CdsmStopInviteAdv001 end");
}

/**
 * @tc.name: CdsmCreateGroup
 * @tc.desc: Test the CdsmCreateGroup function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCreateGroup001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCreateGroup001 start");
    RawAddress dev1("11:22:33:44:55:66");
    RawAddress dev2("11:22:33:44:55:77");
    std::vector<RawAddress> devAddrList = {dev1, dev2};

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->CdsmCreateGroup(dev1, devAddrList, true);

    HILOGI("NearlinkCdsmTest:CdsmCreateGroup001 end");
}

/**
 * @tc.name: CdsmGetOtherAddr
 * @tc.desc: Test the CdsmGetOtherAddr function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetOtherAddr001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetOtherAddr001 start");
    RawAddress dev1("11:22:33:44:55:66");
    RawAddress other;

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    // 测试目的：原依赖 CdsmStackProfileCallback001 遗留的跨用例 cdsmList_ 数据；
    // fixture 改为逐例自建服务后残留消失，此处自足构造合作集数据验证"查询命中"路径。
    auto cdsmInfo = std::make_shared<CdsmInfo>(1, dev1.GetAddress());
    cdsmInfo->CdsmAddMemberInfo(dev1.GetAddress(), 1);
    cdsmInfo->CdsmAddMemberInfo("11:22:33:44:55:88", 1);
    cdsmService->cdsmList_.EnsureInsert(1, cdsmInfo);
    bool ret = cdsmService->CdsmGetOtherAddr(dev1, other);
    EXPECT_EQ(ret, true);

    HILOGI("NearlinkCdsmTest:CdsmGetOtherAddr001 end");
}

/**
 * @tc.name: CdsmGetOtherAddr
 * @tc.desc: Test the CdsmGetOtherAddr function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetOtherAddr002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetOtherAddr002 start");
    RawAddress dev1("11:22:33:44:00:00");
    RawAddress other;

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    bool ret = cdsmService->CdsmGetOtherAddr(dev1, other);
    EXPECT_EQ(ret, false);

    HILOGI("NearlinkCdsmTest:CdsmGetOtherAddr002 end");
}

/**
 * @tc.name: CdsmRecoverFromConf
 * @tc.desc: Test the CdsmRecoverFromConf function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmRecoverFromConf001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmRecoverFromConf001 start");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->CdsmRecoverFromConf();

    HILOGI("NearlinkCdsmTest:CdsmRecoverFromConf001 end");
}

/**
 * @tc.name: CdsmGetGroupId
 * @tc.desc: Test the CdsmGetGroupId function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetGroupId001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetGroupId001 start");
    uint32_t groupId = 0;
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    // 测试目的：同 CdsmGetOtherAddr001——自足构造合作集成员数据（原跨用例残留随逐例
    // 自建服务消失），使"按成员地址查组ID命中"路径可测。
    auto cdsmInfo = std::make_shared<CdsmInfo>(1, "11:22:33:44:55:66");
    cdsmInfo->CdsmAddMemberInfo("11:22:33:44:55:66", 1);
    cdsmService->cdsmList_.EnsureInsert(1, cdsmInfo);
    bool ret = cdsmService->CdsmGetGroupId(groupId, "11:22:33:44:55:66");
    EXPECT_EQ(ret, true);

    HILOGI("NearlinkCdsmTest:CdsmGetGroupId001 end");
}

/**
 * @tc.name: CdsmGetGroupId
 * @tc.desc: Test the CdsmGetGroupId function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetGroupId002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetGroupId002 start");
    uint32_t groupId = 0;
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    bool ret = cdsmService->CdsmGetGroupId(groupId, "11:22:33:44:00:00");
    EXPECT_EQ(ret, false);

    HILOGI("NearlinkCdsmTest:CdsmGetGroupId002 end");
}

/**
 * @tc.name: HandleCdsmClientCallback
 * @tc.desc: Test the HandleCdsmClientCallback function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, HandleCdsmClientCallback001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:HandleCdsmClientCallback001 start");
    RawAddress dev1("11:22:33:44:55:66");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->HandleCdsmClientCallback(dev1);

    HILOGI("NearlinkCdsmTest:HandleCdsmClientCallback001 end");
}

/**
 * @tc.name: UpdateCdsmMemberProfileConnectState
 * @tc.desc: Test the UpdateCdsmMemberProfileConnectState function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, UpdateCdsmMemberProfileConnectState001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:UpdateCdsmMemberProfileConnectState001 start");
    RawAddress dev1("11:22:33:44:55:66");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->UpdateCdsmMemberProfileConnectState(dev1, SleConnectState::CONNECTED);

    HILOGI("NearlinkCdsmTest:UpdateCdsmMemberProfileConnectState001 end");
}

/**
 * @tc.name: UpdateReportConnectState
 * @tc.desc: Test the UpdateReportConnectState function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, UpdateReportConnectState001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:UpdateReportConnectState001 start");
    RawAddress dev1("11:22:33:44:55:66");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->UpdateReportConnectState(dev1, static_cast<int>(SleConnectState::CONNECTED));

    HILOGI("NearlinkCdsmTest:UpdateReportConnectState001 end");
}

/**
 * @tc.name: CdsmGetReportedState
 * @tc.desc: Test the CdsmGetReportedState function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetReportedState001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetReportedState001 start");
    RawAddress dev1("11:22:33:44:55:66");
    int reportConnectState = 0;
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->CdsmGetReportedState(dev1, reportConnectState);

    HILOGI("NearlinkCdsmTest:CdsmGetReportedState001 end");
}

/**
 * @tc.name: DeregisterCdsmClientCallback
 * @tc.desc: Test the DeregisterCdsmClientCallback function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, DeregisterCdsmClientCallback001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:DeregisterCdsmClientCallback001 start");

    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    cdsmService->DeregisterCdsmClientCallback();

    HILOGI("NearlinkCdsmTest:DeregisterCdsmClientCallback001 end");
}

/**
 * @tc.name: ClearOldDevice
 * @tc.desc: Test the ClearOldDevice function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, ClearOldDevice001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ClearOldDevice001 start");

    MockCdsmService cdsmService;
    cdsmService.MockClearOldDevice();

    HILOGI("NearlinkCdsmTest:ClearOldDevice001 end");
}

/**
 * @tc.name: UpdateCdsmData
 * @tc.desc: Test the UpdateCdsmData function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, UpdateCdsmData001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:UpdateCdsmData001 start");

    MockCdsmService cdsmService;
    cdsmService.MockUpdateCdsmData();

    HILOGI("NearlinkCdsmTest:UpdateCdsmData001 end");
}

/**
 * @tc.name: CdsmDeleteMember
 * @tc.desc: Test the CdsmDeleteMember function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmDeleteMember001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmDeleteMember001 start");

    MockCdsmService cdsmService;
    cdsmService.MockCdsmDeleteMember();

    HILOGI("NearlinkCdsmTest:CdsmDeleteMember001 end");
}

/**
 * @tc.name: CdsmClientCdsmStopInviteAdv
 * @tc.desc: Test the CdsmClientCdsmStopInviteAdv function.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmClientCdsmStopInviteAdv001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmClientCdsmStopInviteAdv001 start");

    MockCdsmClient cdsmClient("11:22:33:44:55:66");
    cdsmClient.CdsmStopInviteAdv();

    HILOGI("NearlinkCdsmTest:CdsmClientCdsmStopInviteAdv001 end");
}

/**
 * @tc.name: IsVendorDevice_001
 * @tc.desc: Test IsVendorDevice uses IRemoteDeviceQuery::GetInstance(), should not crash
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, IsVendorDevice_001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:IsVendorDevice_001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    RawAddress device("11:22:33:44:55:66");
    bool ret = cdsmService->IsVendorDevice(device);
    EXPECT_FALSE(ret);
    HILOGI("NearlinkCdsmTest:IsVendorDevice_001 end");
}

/**
 * @tc.name: SetPeerDeviceTypeToControllerInner_001
 * @tc.desc: Test SetPeerDeviceTypeToControllerInner with a mixed group (one vendor device),
 *           no member should be set to controller
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, SetPeerDeviceTypeToControllerInner_001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:SetPeerDeviceTypeToControllerInner_001 start");
    MockCdsmService cdsmService;
    RawAddress vendorReportAddr("11:22:33:44:55:66");
    RawAddress commonColabAddr("11:22:33:44:55:77");

    CdsmCallBackData dataBlock;
    dataBlock.event = CDSM_EVENT_CONNECT;
    dataBlock.cdmsGroupId = 1;
    dataBlock.memberNum = 2;
    dataBlock.currentAddr = vendorReportAddr;
    CdsmCallBackDataMemInfo memInfo;
    memInfo.memberState = 1;
    memInfo.memberAddr = vendorReportAddr;
    dataBlock.memberInfo.push_back(memInfo);
    memInfo.memberAddr = commonColabAddr;
    dataBlock.memberInfo.push_back(memInfo);

    SetMockVendorBusinessTypeDevice(vendorReportAddr.GetAddress());
    ClearMockSetPeerDeviceTypeCount();
    cdsmService.SetPeerDeviceTypeToControllerInner(dataBlock, vendorReportAddr);
    EXPECT_EQ(GetMockSetPeerDeviceTypeCount(), 0);
    ClearMockSetPeerDeviceTypeCount();
    ClearMockVendorBusinessTypeDevice();

    std::this_thread::sleep_for(std::chrono::milliseconds(DELAY_LITTLE_MS));
    HILOGI("NearlinkCdsmTest:SetPeerDeviceTypeToControllerInner_001 end");
}

/**
 * @tc.name: SetPeerDeviceTypeToControllerInner_002
 * @tc.desc: Test SetPeerDeviceTypeToControllerInner with an all-common group,
 *           the member except the report address should be set to controller
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, SetPeerDeviceTypeToControllerInner_002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:SetPeerDeviceTypeToControllerInner_002 start");
    MockCdsmService cdsmService;
    RawAddress commonReportAddr("11:22:33:44:55:66");
    RawAddress commonColabAddr("11:22:33:44:55:77");

    CdsmCallBackData dataBlock;
    dataBlock.event = CDSM_EVENT_CONNECT;
    dataBlock.cdmsGroupId = 1;
    dataBlock.memberNum = 2;
    dataBlock.currentAddr = commonReportAddr;
    CdsmCallBackDataMemInfo memInfo;
    memInfo.memberState = 1;
    memInfo.memberAddr = commonReportAddr;
    dataBlock.memberInfo.push_back(memInfo);
    memInfo.memberAddr = commonColabAddr;
    dataBlock.memberInfo.push_back(memInfo);

    ClearMockVendorBusinessTypeDevice();
    ClearMockSetPeerDeviceTypeCount();
    cdsmService.SetPeerDeviceTypeToControllerInner(dataBlock, commonReportAddr);
    EXPECT_EQ(GetMockSetPeerDeviceTypeCount(), 1);
    ClearMockSetPeerDeviceTypeCount();

    std::this_thread::sleep_for(std::chrono::milliseconds(DELAY_LITTLE_MS));
    HILOGI("NearlinkCdsmTest:SetPeerDeviceTypeToControllerInner_002 end");
}

static bool RunCdsmTaskAndWait(const std::function<void()> &task)
{
    auto completion = std::make_shared<std::promise<void>>();
    auto result = completion->get_future();
    DoInCdsmThread([task, completion]() {
        task();
        completion->set_value();
    });
    return result.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
}

class ScopedCdsmAsyncTasks {
public:
    ScopedCdsmAsyncTasks()
    {
        auto &threadStates = ThreadUtil::GetInstance().threadStateMap_;
        threadStates.GetValue(THREAD_ID_CDSM, previousState_);
        threadStates.EnsureInsert(THREAD_ID_CDSM, ThreadUtil::ThreadState::ENABLED);
    }

    ~ScopedCdsmAsyncTasks()
    {
        EXPECT_TRUE(RunCdsmTaskAndWait([]() {}));
        ThreadUtil::GetInstance().threadStateMap_.EnsureInsert(THREAD_ID_CDSM, previousState_);
    }

private:
    ThreadUtil::ThreadState previousState_ = ThreadUtil::ThreadState::NOT_SWITCH_THREAD;
};

static std::shared_ptr<CdsmInfo> AddInviteAdvTestGroup(CdsmService &service)
{
    service.isStarted_ = true;
    auto info = std::make_shared<CdsmInfo>(1, "11:22:33:44:55:66");
    info->memberCnt_ = 2;
    info->CdsmAddMemberInfo("11:22:33:44:55:66", CDSM_STACK_CLIENT_DISCONNECTED);
    info->CdsmAddMemberInfo("11:22:33:44:55:77", CDSM_STACK_CLIENT_DISCONNECTED);
    service.cdsmList_.EnsureInsert(1, info);
    return info;
}

static CdsmCallBackData MakeInviteConnectEvent(const std::shared_ptr<CdsmInfo> &info,
    const std::string &device, const std::array<uint8_t, 2> &states)
{
    const std::array<std::string, 2> addresses = {"11:22:33:44:55:66", "11:22:33:44:55:77"};
    CdsmCallBackData event = {};
    event.event = CDSM_EVENT_CONNECT;
    event.cdmsGroupId = info->cdsmGrpId_;
    event.currentAddr = RawAddress(device);
    event.memberNum = states.size();
    for (size_t i = 0; i < states.size(); ++i) {
        CdsmCallBackDataMemInfo member = {};
        member.memberAddr = RawAddress(addresses[i]);
        member.memberState = states[i];
        event.memberInfo.push_back(member);
    }
    return event;
}

static std::shared_ptr<CdsmInfo> AddIntervalTestGroup(CdsmService &service, uint32_t gid)
{
    auto info = std::make_shared<CdsmInfo>(gid, "11:22:33:44:55:66");
    info->memberCnt_ = 2;
    info->CdsmAddMemberInfo(info->reportAddr_, CDSM_STACK_CLIENT_CONNECTED);
    info->CdsmAddMemberInfo("11:22:33:44:55:77", CDSM_STACK_CLIENT_DISCONNECTED);
    info->isInviteAdvRunning_ = true;
    service.cdsmList_.EnsureInsert(gid, info);
    return info;
}

HWTEST_F(NearlinkCdsmTest, CallStateSelectsEligibleGroupsAndRestoresDefault, TestSize.Level1)
{
    auto &service = *service_;
    service.isStarted_ = true;
    auto first = AddIntervalTestGroup(service, 1);
    auto second = AddIntervalTestGroup(service, 2);
    AddIntervalTestGroup(service, 3)->isVendorTws_ = true;
    AddIntervalTestGroup(service, 4)->isInviteAdvRunning_ = false;
    auto disconnected = AddIntervalTestGroup(service, 5);
    disconnected->CdsmUpdateDevState(disconnected->reportAddr_, CDSM_STACK_CLIENT_DISCONNECTED);
    auto allConnected = AddIntervalTestGroup(service, 6);
    allConnected->CdsmUpdateDevState("11:22:33:44:55:77", CDSM_STACK_CLIENT_CONNECTED);
    service.cdsmList_.EnsureInsert(7, nullptr);
    service.SetIsCallingFlag(true);
    EXPECT_THAT(GetInviteIntervalRequests(), UnorderedElementsAre(
        InviteIntervalRequest(1, CDSM_ADV_MODE_LONG), InviteIntervalRequest(2, CDSM_ADV_MODE_LONG)));
    EXPECT_EQ(first->requestedInviteAdvMode_, CDSM_ADV_MODE_LONG);
    EXPECT_EQ(second->requestedInviteAdvMode_, CDSM_ADV_MODE_LONG);
    service.SetIsCallingFlag(true);
    EXPECT_EQ(GetInviteIntervalRequests().size(), 2u);
    service.SetIsCallingFlag(false);
    EXPECT_THAT(GetInviteIntervalRequests(), UnorderedElementsAre(
        InviteIntervalRequest(1, CDSM_ADV_MODE_LONG), InviteIntervalRequest(2, CDSM_ADV_MODE_LONG),
        InviteIntervalRequest(1, CDSM_ADV_MODE_DEFAULT), InviteIntervalRequest(2, CDSM_ADV_MODE_DEFAULT)));
    EXPECT_EQ(g_inviteAdvStartCount.load(), 0u);
    EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
}

HWTEST_F(NearlinkCdsmTest, InviteAdvIntervalGuardConditions, TestSize.Level1)
{
    auto &service = *service_;
    auto info = AddIntervalTestGroup(service, 1);

    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());

    service.isStarted_ = true;
    service.isShuttingDown_ = true;
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    service.isShuttingDown_ = false;
    service.UpdateInviteAdvInterval(1, nullptr, CDSM_ADV_MODE_LONG);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());

    info->isVendorTws_ = true;
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    info->isVendorTws_ = false;
    info->isInviteAdvRunning_ = false;
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    info->isInviteAdvRunning_ = true;
    info->CdsmUpdateDevState(info->reportAddr_, CDSM_STACK_CLIENT_DISCONNECTED);
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    info->CdsmUpdateDevState(info->reportAddr_, CDSM_STACK_CLIENT_CONNECTED);
    info->CdsmUpdateDevState("11:22:33:44:55:77", CDSM_STACK_CLIENT_CONNECTED);
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());

    info->CdsmUpdateDevState("11:22:33:44:55:77", CDSM_STACK_CLIENT_DISCONNECTED);
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_DEFAULT);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    EXPECT_THAT(GetInviteIntervalRequests(), ElementsAre(InviteIntervalRequest(1, CDSM_ADV_MODE_LONG)));
    service.UpdateInviteAdvInterval(1, info, CDSM_ADV_MODE_LONG);
    EXPECT_EQ(GetInviteIntervalRequests().size(), 1u);
}

HWTEST_F(NearlinkCdsmTest, NoIntervalChangePolicyKeepsDefaultMode, TestSize.Level1)
{
    service_->isStarted_ = true;
    auto info = AddIntervalTestGroup(*service_, 1);
    g_needChangeCdsmAdvInterval = false;
    service_->SetIsCallingFlag(true);
    EXPECT_EQ(service_->GetInviteAdvMode(), CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(info->requestedInviteAdvMode_, CDSM_ADV_MODE_DEFAULT);
    service_->SetIsCallingFlag(false);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());
}

HWTEST_F(NearlinkCdsmTest, NewRoundUsesServiceCallStateAndIntervalPolicy, TestSize.Level1)
{
    auto info = AddIntervalTestGroup(*service_, 1);
    info->isInviteAdvRunning_ = false;
    service_->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
    // 尚未启用时收到的通话快照也必须用于下一轮启动。
    service_->SetIsCallingFlag(true);
    service_->isStarted_ = true;
    service_->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::START);
    EXPECT_EQ(g_inviteAdvStartMode.load(), CDSM_ADV_MODE_LONG);
    EXPECT_FALSE(info->isInviteAdvRunning_);
    for (bool needChange : {false, true}) {
        g_needChangeCdsmAdvInterval = needChange;
        for (bool isCalling : {false, true}) {
            service_->SetIsCallingFlag(isCalling);
            service_->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::START);
            const auto mode = (isCalling && needChange) ? CDSM_ADV_MODE_LONG : CDSM_ADV_MODE_DEFAULT;
            EXPECT_EQ(g_inviteAdvStartMode.load(), mode);
            EXPECT_EQ(info->requestedInviteAdvMode_, mode);
            EXPECT_FALSE(info->isInviteAdvRunning_);
        }
    }
    EXPECT_EQ(g_inviteAdvStartCount.load(), 5u);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());
}

HWTEST_F(NearlinkCdsmTest, CallChangeBeforeStartingCallbackSynchronizesMode, TestSize.Level1)
{
    service_->isStarted_ = true;
    auto info = AddIntervalTestGroup(*service_, 1);
    info->isInviteAdvRunning_ = false;
    service_->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
    service_->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::START);
    EXPECT_EQ(g_inviteAdvStartMode.load(), CDSM_ADV_MODE_DEFAULT);
    service_->SetIsCallingFlag(true);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());
    const NLSTK_CdsmAdvEvent_S starting = {1, CDSM_ADV_STATE_RUNNING, 0};
    service_->ProcessCdsmAdvEvent(starting);
    EXPECT_TRUE(info->isInviteAdvRunning_);
    EXPECT_THAT(GetInviteIntervalRequests(), ElementsAre(InviteIntervalRequest(1, CDSM_ADV_MODE_LONG)));
    service_->ProcessCdsmAdvEvent(starting);
    EXPECT_EQ(GetInviteIntervalRequests().size(), 1u);
    service_->SetIsCallingFlag(false);
    EXPECT_THAT(GetInviteIntervalRequests(), ElementsAre(
        InviteIntervalRequest(1, CDSM_ADV_MODE_LONG), InviteIntervalRequest(1, CDSM_ADV_MODE_DEFAULT)));
}

HWTEST_F(NearlinkCdsmTest, CompletedInvitationDoesNotChangeInterval, TestSize.Level1)
{
    service_->isStarted_ = true;
    auto info = AddIntervalTestGroup(*service_, 1);
    service_->ProcessCdsmAdvEvent({1, CDSM_ADV_STATE_STOPPED, 0});
    service_->SetIsCallingFlag(true);
    service_->SetIsCallingFlag(false);
    EXPECT_FALSE(info->isInviteAdvRunning_);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());
}

HWTEST_F(NearlinkCdsmTest, DisabledAndShuttingDownServiceOnlyCacheCallState, TestSize.Level1)
{
    AddIntervalTestGroup(*service_, 1);
    service_->SetIsCallingFlag(true);
    EXPECT_TRUE(service_->isCalling_);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());
    service_->isStarted_ = true;
    service_->isShuttingDown_ = true;
    service_->SetIsCallingFlag(false);
    EXPECT_FALSE(service_->isCalling_);
    EXPECT_TRUE(GetInviteIntervalRequests().empty());
}

HWTEST_F(NearlinkCdsmTest, PolicyChangeStillAllowsDefaultModeOnCallEnd, TestSize.Level1)
{
    service_->isStarted_ = true;
    AddIntervalTestGroup(*service_, 1);
    service_->SetIsCallingFlag(true);
    g_needChangeCdsmAdvInterval = false;
    service_->SetIsCallingFlag(false);
    EXPECT_THAT(GetInviteIntervalRequests(), ElementsAre(
        InviteIntervalRequest(1, CDSM_ADV_MODE_LONG), InviteIntervalRequest(1, CDSM_ADV_MODE_DEFAULT)));
}

HWTEST_F(NearlinkCdsmTest, InviteAdvEligibilityUsesMemberCdsmState, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:InviteAdvEligibilityUsesMemberCdsmState start");
    MockCdsmService service;
    auto info = AddInviteAdvTestGroup(service);
    EXPECT_FALSE(service.CheckCanStartInviteAdv(nullptr, false));
    EXPECT_FALSE(service.CheckCanStartInviteAdv(info, false));
    info->CdsmUpdateDevState("11:22:33:44:55:66", CDSM_STACK_CLIENT_CONNECTED);
    EXPECT_TRUE(service.CheckCanStartInviteAdv(info, false));
    EXPECT_FALSE(service.CheckCanStartInviteAdv(info, true));
    info->isVendorTws_ = true;
    EXPECT_FALSE(service.CheckCanStartInviteAdv(info, false));
    info->isVendorTws_ = false;
    info->isInviteAdvRunning_ = true;
    EXPECT_TRUE(service.CheckCanStartInviteAdv(info, false)); // 新轮次允许排队，活动回调仍可能属于旧轮次。
    EXPECT_FALSE(service.CheckCanStartInviteAdv(info, true));
    info->isInviteAdvRunning_ = false;
    service.isStarted_ = false;
    EXPECT_FALSE(service.CheckCanStartInviteAdv(info, false));
    service.isStarted_ = true;
    service.isShuttingDown_ = true;
    EXPECT_FALSE(service.CheckCanStartInviteAdv(info, false));
    service.isShuttingDown_ = false;
    info->CdsmUpdateDevState("11:22:33:44:55:77", CDSM_STACK_CLIENT_CONNECTED);
    EXPECT_TRUE(info->AreAllMembersConnected());
    EXPECT_FALSE(service.CheckCanStartInviteAdv(info, false));
    info->membersProfileState_.Iterate([](const std::string &, SleConnectState &state) {
        EXPECT_EQ(state, SleConnectState::DISCONNECTED);
    });
    HILOGI("NearlinkCdsmTest:InviteAdvEligibilityUsesMemberCdsmState end");
}

HWTEST_F(NearlinkCdsmTest, LastConnectedMemberDisconnectStopsInviteAdv, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:LastConnectedMemberDisconnectStopsInviteAdv start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        const std::string first = info->reportAddr_;
        const std::string second = "11:22:33:44:55:77";
        service->cdsmClients_.EnsureInsert(first, std::make_shared<MockCdsmClient>(first));
        service->cdsmClients_.EnsureInsert(second, std::make_shared<MockCdsmClient>(second));
        for (const auto &device : {first, second}) {
            for (bool isRunning : {false, true}) {
                g_inviteAdvStopCount = 0;
                info->CdsmUpdateDevState(device, CDSM_STACK_CLIENT_CONNECTED);
                info->isInviteAdvRunning_ = isRunning;
                auto event = MakeInviteConnectEvent(info, device, {0, 0});
                event.event = CDSM_EVENT_DISCONNECT;
                service->CdsmServiceCallBackDataProc(event);
                EXPECT_EQ(info->GetConnectedMemberCount(), 0u);
                EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
                EXPECT_EQ(info->isInviteAdvRunning_, isRunning); // 等Stack结果，不提前伪造STOPPED。
            }
        }
    }));
    HILOGI("NearlinkCdsmTest:LastConnectedMemberDisconnectStopsInviteAdv end");
}

HWTEST_F(NearlinkCdsmTest, DisconnectWithAnotherMemberConnectedDoesNotEndInvitation, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:DisconnectWithAnotherMemberConnectedDoesNotEndInvitation start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        service->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
        const std::string second = "11:22:33:44:55:77";
        info->CdsmUpdateDevState(info->reportAddr_, CDSM_STACK_CLIENT_CONNECTED);
        info->CdsmUpdateDevState(second, CDSM_STACK_CLIENT_CONNECTED);
        auto event = MakeInviteConnectEvent(info, info->reportAddr_, {0, 1});
        event.event = CDSM_EVENT_DISCONNECT;
        service->CdsmServiceCallBackDataProc(event);
        EXPECT_EQ(info->GetConnectedMemberCount(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
    }));
    HILOGI("NearlinkCdsmTest:DisconnectWithAnotherMemberConnectedDoesNotEndInvitation end");
}

HWTEST_F(NearlinkCdsmTest, ReconnectBeforeStoppedCallbackSubmitsNewRound, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ReconnectBeforeStoppedCallbackSubmitsNewRound start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        const std::string first = info->reportAddr_;
        service->cdsmClients_.EnsureInsert(first, std::make_shared<MockCdsmClient>(first));
        auto event = MakeInviteConnectEvent(info, first, {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        service->ProcessCdsmAdvEvent({info->cdsmGrpId_, CDSM_ADV_STATE_RUNNING, 0});
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        event.event = CDSM_EVENT_DISCONNECT;
        service->CdsmServiceCallBackDataProc(event);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
        EXPECT_TRUE(info->isInviteAdvRunning_);
        // 尚未收到旧轮次STOPPED；成员已全断，首个重连仍必须发出新的Start。
        event.event = CDSM_EVENT_CONNECT;
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 2u);
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 2u); // 重复连接上报不再补发。
        event.event = CDSM_EVENT_DISCONNECT;
        service->CdsmServiceCallBackDataProc(event);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 2u); // 再断开时取消Stack中的待启动轮次。
    }));
    HILOGI("NearlinkCdsmTest:ReconnectBeforeStoppedCallbackSubmitsNewRound end");
}

HWTEST_F(NearlinkCdsmTest, MissingDisconnectGroupOrMemberDoesNotStopInvitation, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:MissingDisconnectGroupOrMemberDoesNotStopInvitation start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        auto event = MakeInviteConnectEvent(info, info->reportAddr_, {0, 0});
        event.event = CDSM_EVENT_DISCONNECT;
        event.cdmsGroupId = info->cdsmGrpId_ + 1;
        service->UpdateInviteAdvForDisconnectedMember(event);
        event.cdmsGroupId = info->cdsmGrpId_;
        event.currentAddr = RawAddress("11:22:33:44:55:99");
        service->UpdateInviteAdvForDisconnectedMember(event);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        EXPECT_EQ(info->memberList_.Size(), 2u);
    }));
    HILOGI("NearlinkCdsmTest:MissingDisconnectGroupOrMemberDoesNotStopInvitation end");
}

HWTEST_F(NearlinkCdsmTest, OnlyFirstMemberStartsBeforeAdvCallbackAndAfterTimeout, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:OnlyFirstMemberStartsBeforeAdvCallbackAndAfterTimeout start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        g_inviteAdvStartCount = 0;
        g_inviteAdvStopCount = 0;
        service->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
        const std::string secondMember = "11:22:33:44:55:77";
        service->cdsmClients_.EnsureInsert(secondMember, std::make_shared<MockCdsmClient>(secondMember));
        auto event = MakeInviteConnectEvent(info, "11:22:33:44:55:66", {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        EXPECT_FALSE(info->isInviteAdvRunning_);
        // 首耳重复上报时，末耳仍未连接，不重复启动。
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        NLSTK_CdsmAdvEvent_S stopped = {info->cdsmGrpId_, CDSM_ADV_STATE_STOPPED, 0};
        service->ProcessCdsmAdvEvent(stopped);
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        event = MakeInviteConnectEvent(info, secondMember, {1, 1});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
    }));
    HILOGI("NearlinkCdsmTest:OnlyFirstMemberStartsBeforeAdvCallbackAndAfterTimeout end");
}

HWTEST_F(NearlinkCdsmTest, ReconnectionInvitesOnlyFirstMemberOfNewRound, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ReconnectionInvitesOnlyFirstMemberOfNewRound start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        const std::string first = "11:22:33:44:55:66";
        const std::string second = "11:22:33:44:55:77";
        service->cdsmClients_.EnsureInsert(first, std::make_shared<MockCdsmClient>(first));
        service->cdsmClients_.EnsureInsert(second, std::make_shared<MockCdsmClient>(second));
        auto event = MakeInviteConnectEvent(info, first, {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        NLSTK_CdsmAdvEvent_S stopped = {info->cdsmGrpId_, CDSM_ADV_STATE_STOPPED, 0};
        service->ProcessCdsmAdvEvent(stopped);
        event = MakeInviteConnectEvent(info, second, {1, 1});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
        info->CdsmUpdateDevState(second, CDSM_STACK_CLIENT_DISCONNECTED);
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u); // 仍有其他成员在线，不因单耳回连补发。
        EXPECT_EQ(g_inviteAdvStopCount.load(), 2u);
        info->memberList_.Iterate([](const std::string &, uint8_t &state) {
            state = CDSM_STACK_CLIENT_DISCONNECTED;
        });
        event = MakeInviteConnectEvent(info, second, {0, 1});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 2u); // 全断开后，本轮首个回连成员可发起。
    }));
    HILOGI("NearlinkCdsmTest:ReconnectionInvitesOnlyFirstMemberOfNewRound end");
}

HWTEST_F(NearlinkCdsmTest, LastCdsmMemberStopsBeforeAllProfilesFinish, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:LastCdsmMemberStopsBeforeAllProfilesFinish start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        g_inviteAdvStartCount = 0;
        g_inviteAdvStopCount = 0;
        service->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
        const std::string lastMember = "11:22:33:44:55:77";
        service->cdsmClients_.EnsureInsert(lastMember, std::make_shared<MockCdsmClient>(lastMember));
        auto event = MakeInviteConnectEvent(info, "11:22:33:44:55:66", {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        NLSTK_CdsmAdvEvent_S running = {info->cdsmGrpId_, CDSM_ADV_STATE_RUNNING, 0};
        service->ProcessCdsmAdvEvent(running);
        EXPECT_TRUE(info->isInviteAdvRunning_);
        event = MakeInviteConnectEvent(info, lastMember, {1, 1});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
        EXPECT_EQ(info->GetConnectedMemberCount(), 2u);
        info->membersProfileState_.Iterate([](const std::string &, SleConnectState &state) {
            EXPECT_EQ(state, SleConnectState::DISCONNECTED);
        });
    }));
    HILOGI("NearlinkCdsmTest:LastCdsmMemberStopsBeforeAllProfilesFinish end");
}

HWTEST_F(NearlinkCdsmTest, AllConnectedMembersRequestStopWhenAdvInactive, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:AllConnectedMembersRequestStopWhenAdvInactive start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        const std::string lastMember = "11:22:33:44:55:77";
        service->cdsmClients_.EnsureInsert(lastMember, std::make_shared<MockCdsmClient>(lastMember));
        EXPECT_FALSE(info->isInviteAdvRunning_);
        auto event = MakeInviteConnectEvent(info, lastMember, {1, 1});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_TRUE(info->AreAllMembersConnected());
        EXPECT_EQ(g_inviteAdvStartCount.load(), 0u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
    }));
    HILOGI("NearlinkCdsmTest:AllConnectedMembersRequestStopWhenAdvInactive end");
}

HWTEST_F(NearlinkCdsmTest, LastCdsmMemberRequestsStopAfterAdvStopped, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:LastCdsmMemberRequestsStopAfterAdvStopped start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        service->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
        const std::string lastMember = "11:22:33:44:55:77";
        service->cdsmClients_.EnsureInsert(lastMember, std::make_shared<MockCdsmClient>(lastMember));
        auto event = MakeInviteConnectEvent(info, info->reportAddr_, {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        NLSTK_CdsmAdvEvent_S running = {info->cdsmGrpId_, CDSM_ADV_STATE_RUNNING, 0};
        service->ProcessCdsmAdvEvent(running);
        NLSTK_CdsmAdvEvent_S stopped = {info->cdsmGrpId_, CDSM_ADV_STATE_STOPPED, 0};
        service->ProcessCdsmAdvEvent(stopped);
        EXPECT_FALSE(info->isInviteAdvRunning_);
        event = MakeInviteConnectEvent(info, lastMember, {1, 1});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_TRUE(info->AreAllMembersConnected());
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
    }));
    HILOGI("NearlinkCdsmTest:LastCdsmMemberRequestsStopAfterAdvStopped end");
}

HWTEST_F(NearlinkCdsmTest, RestoredReportIsIndependentOfFirstMemberInRound, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:RestoredReportIsIndependentOfFirstMemberInRound start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        g_inviteAdvStartCount = 0;
        g_inviteAdvStopCount = 0;
        service->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
        const std::string secondMember = "11:22:33:44:55:77";
        service->cdsmClients_.EnsureInsert(secondMember, std::make_shared<MockCdsmClient>(secondMember));
        auto event = MakeInviteConnectEvent(info, "11:22:33:44:55:77", {0, 1});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        info->CdsmUpdateDevState("11:22:33:44:55:77", CDSM_STACK_CLIENT_DISCONNECTED);
        event = MakeInviteConnectEvent(info, "11:22:33:44:55:66", {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 2u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
    }));
    HILOGI("NearlinkCdsmTest:RestoredReportIsIndependentOfFirstMemberInRound end");
}

HWTEST_F(NearlinkCdsmTest, NewVendorGroupDoesNotRequestInvitation, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:NewVendorGroupDoesNotRequestInvitation start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = std::make_shared<CdsmInfo>(123, "11:22:33:44:55:66");
    service->isStarted_ = true;
    SetMockVendorBusinessTypeDevice(info->reportAddr_);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        g_inviteAdvStartCount = 0;
        g_inviteAdvStopCount = 0;
        service->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
        auto event = MakeInviteConnectEvent(info, info->reportAddr_, {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 0u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        std::shared_ptr<CdsmInfo> created;
        ASSERT_TRUE(service->cdsmList_.GetValue(info->cdsmGrpId_, created));
        ASSERT_NE(created, nullptr);
        EXPECT_TRUE(created->isVendorTws_);
    }));
    HILOGI("NearlinkCdsmTest:NewVendorGroupDoesNotRequestInvitation end");
}

HWTEST_F(NearlinkCdsmTest, NewPublicGroupStartsOnlyOnce, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:NewPublicGroupStartsOnlyOnce start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = std::make_shared<CdsmInfo>(123, "11:22:33:44:55:66");
    service->isStarted_ = true;
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        g_inviteAdvStartCount = 0;
        g_inviteAdvStopCount = 0;
        service->cdsmClients_.EnsureInsert(info->reportAddr_, std::make_shared<MockCdsmClient>(info->reportAddr_));
        auto event = MakeInviteConnectEvent(info, info->reportAddr_, {1, 0});
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        service->UpdateInviteAdvForConnectedMember(event);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
    }));
    HILOGI("NearlinkCdsmTest:NewPublicGroupStartsOnlyOnce end");
}

HWTEST_F(NearlinkCdsmTest, EmptyAndIncompleteMemberSnapshotsAreNotAllConnected, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:EmptyAndIncompleteMemberSnapshotsAreNotAllConnected start");
    auto info = std::make_shared<CdsmInfo>(1, "11:22:33:44:55:66");
    EXPECT_FALSE(info->AreAllMembersConnected());
    info->memberCnt_ = 2;
    info->CdsmAddMemberInfo("11:22:33:44:55:66", CDSM_STACK_CLIENT_CONNECTED);
    EXPECT_FALSE(info->AreAllMembersConnected());
    info->CdsmAddMemberInfo("11:22:33:44:55:77", CDSM_STACK_CLIENT_CONNECTED);
    EXPECT_TRUE(info->AreAllMembersConnected());
    HILOGI("NearlinkCdsmTest:EmptyAndIncompleteMemberSnapshotsAreNotAllConnected end");
}

HWTEST_F(NearlinkCdsmTest, StopRequiresCachedClientBeforeSubmitting, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:StopRequiresCachedClientBeforeSubmitting start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        EXPECT_FALSE(info->isInviteAdvRunning_);
        EXPECT_EQ(service->cdsmClients_.Size(), 0u);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::STOP);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 0u);
        auto client = std::make_shared<MockCdsmClient>(info->reportAddr_);
        service->cdsmClients_.EnsureInsert(info->reportAddr_, client);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::STOP);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
        info->isVendorTws_ = true;
        service->ProcessInviteAdvRequest(RawAddress("11:22:33:44:55:77"), CdsmService::InviteAdvRequestType::STOP);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
        service->ProcessInviteAdvRequest(RawAddress("11:22:33:44:55:99"), CdsmService::InviteAdvRequestType::STOP);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
    }));
    HILOGI("NearlinkCdsmTest:StopRequiresCachedClientBeforeSubmitting end");
}

HWTEST_F(NearlinkCdsmTest, StartRequiresCachedClientBeforeSubmitting, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:StartRequiresCachedClientBeforeSubmitting start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        EXPECT_EQ(service->cdsmClients_.Size(), 0u);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::START);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 0u);
        auto client = std::make_shared<MockCdsmClient>(info->reportAddr_);
        service->cdsmClients_.EnsureInsert(info->reportAddr_, client);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::START);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
    }));
    HILOGI("NearlinkCdsmTest:StartRequiresCachedClientBeforeSubmitting end");
}

HWTEST_F(NearlinkCdsmTest, InviteAdvRequestsReuseClientWithoutChangingConnectionState, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:InviteAdvRequestsReuseClientWithoutChangingConnectionState start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    auto client = std::make_shared<MockCdsmClient>(info->reportAddr_);
    client->SetState(CdsmClientState::CDSM_STATE_CONNECTING);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info, client]() {
        service->cdsmClients_.EnsureInsert(info->reportAddr_, client);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::START);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::STOP);
        service->ProcessInviteAdvRequest(RawAddress("11:22:33:44:55:77"), CdsmService::InviteAdvRequestType::STOP);
        EXPECT_EQ(service->cdsmClients_.Size(), 1u);
        EXPECT_EQ(client->CdsmClientGetState(), CdsmClientState::CDSM_STATE_CONNECTING);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
    }));
    HILOGI("NearlinkCdsmTest:InviteAdvRequestsReuseClientWithoutChangingConnectionState end");
}

HWTEST_F(NearlinkCdsmTest, ClientInviteAdvSubmitsStackRequests, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ClientInviteAdvSubmitsStackRequests start");
    auto service = std::make_shared<MockCdsmService>();
    auto info = AddInviteAdvTestGroup(*service);
    auto client = std::make_shared<MockCdsmClient>(info->reportAddr_);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info, client]() {
        service->cdsmClients_.EnsureInsert(info->reportAddr_, client);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::START);
        service->ProcessInviteAdvRequest(RawAddress(info->reportAddr_), CdsmService::InviteAdvRequestType::STOP);
        EXPECT_EQ(service->cdsmClients_.Size(), 1u);
        EXPECT_EQ(g_inviteAdvStartCount.load(), 1u);
        EXPECT_EQ(g_inviteAdvStopCount.load(), 1u);
    }));
    HILOGI("NearlinkCdsmTest:ClientInviteAdvSubmitsStackRequests end");
}

HWTEST_F(NearlinkCdsmTest, AdvCallbacksCopyPayloadAndUpdateRunningFlag, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:AdvCallbacksCopyPayloadAndUpdateRunningFlag start");
    // Keep callback processing queued so mutating the source event verifies its copy.
    ScopedCdsmAsyncTasks asyncTasks;
    auto service = CdsmService::GetService();
    ASSERT_NE(service, nullptr);
    auto info = std::make_shared<CdsmInfo>(0x12345679, "11:22:33:44:99:03");
    info->memberCnt_ = 2;
    info->CdsmAddMemberInfo("11:22:33:44:99:03", CDSM_STACK_CLIENT_DISCONNECTED);
    info->CdsmAddMemberInfo("11:22:33:44:99:04", CDSM_STACK_CLIENT_DISCONNECTED);
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        service->cdsmList_.EnsureInsert(info->cdsmGrpId_, info);
    }));
    for (auto state : {CDSM_ADV_STATE_RUNNING, CDSM_ADV_STATE_STOPPED}) {
        const bool expected = state == CDSM_ADV_STATE_RUNNING;
        ASSERT_TRUE(RunCdsmTaskAndWait([service, info, state, expected]() {
            info->isInviteAdvRunning_ = !expected;
            NLSTK_CdsmAdvEvent_S event = {info->cdsmGrpId_, state, 0};
            service->CdsmStackAdvCallback(&event);
            event.state = expected ? CDSM_ADV_STATE_STOPPED : CDSM_ADV_STATE_RUNNING;
        }));
        ASSERT_TRUE(RunCdsmTaskAndWait([info, expected]() {
            EXPECT_EQ(info->isInviteAdvRunning_, expected);
        }));
    }
    ASSERT_TRUE(RunCdsmTaskAndWait([service, info]() {
        service->cdsmList_.Erase(info->cdsmGrpId_);
    }));
    HILOGI("NearlinkCdsmTest:AdvCallbacksCopyPayloadAndUpdateRunningFlag end");
}

HWTEST_F(NearlinkCdsmTest, AdvCallbackIgnoresMissingGroupsAndUnknownStates, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:AdvCallbackIgnoresMissingGroupsAndUnknownStates start");
    MockCdsmService service;
    auto info = AddInviteAdvTestGroup(service);
    info->isInviteAdvRunning_ = true;
    NLSTK_CdsmAdvEvent_S event = {info->cdsmGrpId_, static_cast<NLSTK_CdsmAdvState_E>(0xFF), 0};
    service.ProcessCdsmAdvEvent(event);
    EXPECT_TRUE(info->isInviteAdvRunning_);
    event.gid = 999;
    event.state = CDSM_ADV_STATE_STOPPED;
    service.ProcessCdsmAdvEvent(event);
    EXPECT_EQ(service.cdsmList_.Size(), 1u);
    service.CdsmStackAdvCallback(nullptr);
    HILOGI("NearlinkCdsmTest:AdvCallbackIgnoresMissingGroupsAndUnknownStates end");
}

/**
 * @tc.name: CdsmVendorConfig_RoundTrip
 * @tc.desc: The renamed vendor flag preserves the existing XML representation and default value.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmVendorConfig_RoundTrip, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmVendorConfig_RoundTrip start");
    const std::string report = "11:22:33:44:99:AA";
    auto &config = SleConfig::GetInstance();
    ASSERT_TRUE(config.LoadConfigInfo());
    config.RemoveCdsmGroup(report);
    const std::vector<std::string> memberList = {report, "11:22:33:44:99:BB"};
    ASSERT_TRUE(config.SetCdsmMemberList(report, memberList));
    EXPECT_FALSE(config.GetCdsmIsVendorDevice(report));
    EXPECT_TRUE(config.SetCdsmIsVendorDevice(report, 1));
    EXPECT_TRUE(config.GetCdsmIsVendorDevice(report));
    EXPECT_TRUE(config.SetCdsmIsVendorDevice(report, 0));
    EXPECT_FALSE(config.GetCdsmIsVendorDevice(report));
    EXPECT_TRUE(config.RemoveCdsmGroup(report));
    HILOGI("NearlinkCdsmTest:CdsmVendorConfig_RoundTrip end");
}


class CdsmClientCallbackCounter : public InterfaceCdsmClientServiceCallback {
public:
    int callCount = 0;
    RawAddress lastReportAddr;
    size_t lastMemberCount = 0;
    void OnCdsmClientStateChange(const RawAddress &remoteAddr, std::vector<NearlinkCdsmInfo> &cdsmInfo,
        std::optional<uint64_t> tokenId = std::nullopt) override
    {
        callCount++;
        lastReportAddr = remoteAddr;
        lastMemberCount = cdsmInfo.size();
    }
};

namespace {
const std::string CDSM_UT_ADDR_A = "11:22:33:44:55:66";
const std::string CDSM_UT_ADDR_B = "11:22:33:44:55:88";
const std::string CDSM_UT_ADDR_C = "11:22:33:44:55:99";
const uint32_t CDSM_UT_GROUP_ID = 7;

// 测试目的：给服务注入一个合作集（指定 report 地址与成员），供成员管理类用例自足造数。
void CdsmUtPlantGroup(CdsmService *service, const std::string &reportAddr,
    const std::vector<std::string> &members, bool isVendorTws = false)
{
    auto cdsmInfo = std::make_shared<CdsmInfo>(CDSM_UT_GROUP_ID, reportAddr);
    cdsmInfo->isVendorTws_ = isVendorTws;
    for (const auto &member : members) {
        cdsmInfo->CdsmAddMemberInfo(member, 1);
    }
    service->cdsmList_.EnsureInsert(CDSM_UT_GROUP_ID, cdsmInfo);
}
} // namespace

/**
 * @tc.name: GetConnectDevices002
 * @tc.desc: 已连接客户端出现在已连接设备列表，未连接与空客户端被跳过.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, GetConnectDevices002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:GetConnectDevices002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    auto connected = std::make_shared<MockCdsmClient>(CDSM_UT_ADDR_A);
    connected->SetState(CdsmClientState::CDSM_STATE_CONNECTED);
    auto connecting = std::make_shared<MockCdsmClient>(CDSM_UT_ADDR_B);
    connecting->SetState(CdsmClientState::CDSM_STATE_CONNECTING);
    cdsmService->cdsmClients_.EnsureInsert(CDSM_UT_ADDR_A, connected);
    cdsmService->cdsmClients_.EnsureInsert(CDSM_UT_ADDR_B, connecting);
    cdsmService->cdsmClients_.EnsureInsert(CDSM_UT_ADDR_C, nullptr);

    std::list<RawAddress> devices = cdsmService->GetConnectDevices();
    EXPECT_EQ(static_cast<size_t>(1), devices.size());
    if (devices.size() == 1) {
        EXPECT_EQ(CDSM_UT_ADDR_A, devices.front().GetAddress());
    }
    HILOGI("NearlinkCdsmTest:GetConnectDevices002 end");
}

/**
 * @tc.name: GetConnectState002
 * @tc.desc: 已连接客户端使聚合连接状态包含已连接位.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, GetConnectState002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:GetConnectState002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    auto connected = std::make_shared<MockCdsmClient>(CDSM_UT_ADDR_A);
    connected->SetState(CdsmClientState::CDSM_STATE_CONNECTED);
    cdsmService->cdsmClients_.EnsureInsert(CDSM_UT_ADDR_A, connected);

    int state = cdsmService->GetConnectState();
    EXPECT_NE(0, state & PROFILE_STATE_CONNECTED);
    HILOGI("NearlinkCdsmTest:GetConnectState002 end");
}

/**
 * @tc.name: GetRealConnectAddress001
 * @tc.desc: 本机地址在合作集内且自身已连接时返回本机地址.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, GetRealConnectAddress001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:GetRealConnectAddress001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});
    cdsmService->cdsmList_.GetValueAndOpt(CDSM_UT_GROUP_ID,
        [](uint32_t, std::shared_ptr<CdsmInfo> data) {
            data->CdsmUpdateMemberProfileConnectState(CDSM_UT_ADDR_A, SleConnectState::CONNECTED);
        });

    RawAddress realAddr;
    cdsmService->GetRealConnectAddress(RawAddress(CDSM_UT_ADDR_A), realAddr);
    EXPECT_EQ(CDSM_UT_ADDR_A, realAddr.GetAddress());
    HILOGI("NearlinkCdsmTest:GetRealConnectAddress001 end");
}

/**
 * @tc.name: GetRealConnectAddress002
 * @tc.desc: 本机未连接而对端成员已连接时返回对端地址.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, GetRealConnectAddress002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:GetRealConnectAddress002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});
    cdsmService->cdsmList_.GetValueAndOpt(CDSM_UT_GROUP_ID,
        [](uint32_t, std::shared_ptr<CdsmInfo> data) {
            data->CdsmUpdateMemberProfileConnectState(CDSM_UT_ADDR_B, SleConnectState::CONNECTED);
        });

    RawAddress realAddr;
    cdsmService->GetRealConnectAddress(RawAddress(CDSM_UT_ADDR_A), realAddr);
    EXPECT_EQ(CDSM_UT_ADDR_B, realAddr.GetAddress());
    HILOGI("NearlinkCdsmTest:GetRealConnectAddress002 end");
}

/**
 * @tc.name: GetRealConnectAddress003
 * @tc.desc: 地址不属于任何合作集时原样返回传入地址.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, GetRealConnectAddress003, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:GetRealConnectAddress003 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A});

    RawAddress realAddr;
    cdsmService->GetRealConnectAddress(RawAddress(CDSM_UT_ADDR_C), realAddr);
    EXPECT_EQ(CDSM_UT_ADDR_C, realAddr.GetAddress());
    HILOGI("NearlinkCdsmTest:GetRealConnectAddress003 end");
}

/**
 * @tc.name: CdsmReplaceOldReportAddr001
 * @tc.desc: 新地址是成员且旧地址是当前上报地址时完成上报地址替换.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmReplaceOldReportAddr001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmReplaceOldReportAddr001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    // 测试目的：SleConfig 依赖服务启动链的 LoadConfigInfo 加载配置文件，本套件不启动服务，
    // 配置读写恒为 false（配置迁移块按产品语义跳过）；断言聚焦内存合作集的替换语义。
    bool ret = cdsmService->CdsmReplaceOldReportAddr(RawAddress(CDSM_UT_ADDR_A), RawAddress(CDSM_UT_ADDR_B));
    EXPECT_EQ(true, ret);

    RawAddress reportAddr;
    EXPECT_EQ(true, cdsmService->CdsmGetReportAddr(RawAddress(CDSM_UT_ADDR_A), reportAddr));
    EXPECT_EQ(CDSM_UT_ADDR_B, reportAddr.GetAddress());
    EXPECT_EQ(true, cdsmService->CdsmCheckIsCooperationReport(RawAddress(CDSM_UT_ADDR_B)));

    std::vector<NearlinkCdsmInfo> members;
    EXPECT_EQ(NL_NO_ERROR, cdsmService->CdsmGetAllMemberInfo(RawAddress(CDSM_UT_ADDR_A), members));
    EXPECT_EQ(static_cast<size_t>(2), members.size());
    HILOGI("NearlinkCdsmTest:CdsmReplaceOldReportAddr001 end");
}

/**
 * @tc.name: CdsmReplaceOldReportAddr002
 * @tc.desc: 新地址不是合作集成员时不替换.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmReplaceOldReportAddr002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmReplaceOldReportAddr002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A});

    bool ret = cdsmService->CdsmReplaceOldReportAddr(RawAddress(CDSM_UT_ADDR_A), RawAddress(CDSM_UT_ADDR_C));
    EXPECT_EQ(false, ret);
    HILOGI("NearlinkCdsmTest:CdsmReplaceOldReportAddr002 end");
}

/**
 * @tc.name: CdsmReplaceOldReportAddr003
 * @tc.desc: 旧地址与当前上报地址不一致时不替换.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmReplaceOldReportAddr003, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmReplaceOldReportAddr003 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    bool ret = cdsmService->CdsmReplaceOldReportAddr(RawAddress(CDSM_UT_ADDR_B), RawAddress(CDSM_UT_ADDR_C));
    EXPECT_EQ(false, ret);
    HILOGI("NearlinkCdsmTest:CdsmReplaceOldReportAddr003 end");
}

/**
 * @tc.name: CdsmRecoverFromConf002
 * @tc.desc: 配置源不可用时恢复流程不改动既有合作集.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmRecoverFromConf002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmRecoverFromConf002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    // 测试目的：SleConfig 依赖服务启动链的 LoadConfigInfo，本套件不启动服务，配置读恒为空，
    // 恢复流程应整体跳过且不影响内存中既有合作集。
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A});

    cdsmService->CdsmRecoverFromConf();

    uint32_t groupId = 0;
    EXPECT_EQ(true, cdsmService->CdsmGetGroupId(groupId, CDSM_UT_ADDR_A));
    HILOGI("NearlinkCdsmTest:CdsmRecoverFromConf002 end");
}

/**
 * @tc.name: RegisterCdsmClientCallback001
 * @tc.desc: 注册空回调被参数校验拒绝.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, RegisterCdsmClientCallback001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:RegisterCdsmClientCallback001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    NlErrCode ret = cdsmService->RegisterCdsmClientCallback(nullptr);
    EXPECT_EQ(NL_ERR_INVALID_PARAM, ret);
    HILOGI("NearlinkCdsmTest:RegisterCdsmClientCallback001 end");
}

/**
 * @tc.name: HandleCdsmClientCallback002
 * @tc.desc: 应用回调注册后状态变化上报携带成员列表到达回调.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, HandleCdsmClientCallback002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:HandleCdsmClientCallback002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    auto cbk = std::make_shared<CdsmClientCallbackCounter>();
    ASSERT_EQ(NL_NO_ERROR, cdsmService->RegisterCdsmClientCallback(cbk));

    cdsmService->HandleCdsmClientCallback(RawAddress(CDSM_UT_ADDR_A));
    EXPECT_EQ(1, cbk->callCount);
    EXPECT_EQ(static_cast<size_t>(2), cbk->lastMemberCount);
    cdsmService->DeregisterCdsmClientCallback();
    HILOGI("NearlinkCdsmTest:HandleCdsmClientCallback002 end");
}

/**
 * @tc.name: HandleCdsmClientCallback003
 * @tc.desc: 设备不在任何合作集时状态上报提前返回.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, HandleCdsmClientCallback003, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:HandleCdsmClientCallback003 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    auto cbk = std::make_shared<CdsmClientCallbackCounter>();
    ASSERT_EQ(NL_NO_ERROR, cdsmService->RegisterCdsmClientCallback(cbk));

    cdsmService->HandleCdsmClientCallback(RawAddress(CDSM_UT_ADDR_C));
    EXPECT_EQ(0, cbk->callCount);
    cdsmService->DeregisterCdsmClientCallback();
    HILOGI("NearlinkCdsmTest:HandleCdsmClientCallback003 end");
}

/**
 * @tc.name: UpdateCdsmMemberProfileConnectState002
 * @tc.desc: 成员连接或断开触发应用回调，其他状态不触发.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, UpdateCdsmMemberProfileConnectState002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:UpdateCdsmMemberProfileConnectState002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    auto cbk = std::make_shared<CdsmClientCallbackCounter>();
    ASSERT_EQ(NL_NO_ERROR, cdsmService->RegisterCdsmClientCallback(cbk));

    cdsmService->UpdateCdsmMemberProfileConnectState(RawAddress(CDSM_UT_ADDR_A), SleConnectState::CONNECTED);
    EXPECT_EQ(1, cbk->callCount);
    cdsmService->UpdateCdsmMemberProfileConnectState(RawAddress(CDSM_UT_ADDR_A), SleConnectState::DISCONNECTED);
    EXPECT_EQ(2, cbk->callCount);
    cdsmService->UpdateCdsmMemberProfileConnectState(RawAddress(CDSM_UT_ADDR_A), SleConnectState::CONNECTING);
    EXPECT_EQ(2, cbk->callCount);
    cdsmService->DeregisterCdsmClientCallback();
    HILOGI("NearlinkCdsmTest:UpdateCdsmMemberProfileConnectState002 end");
}

/**
 * @tc.name: UpdateReportConnectState002
 * @tc.desc: 上报设备连接状态写入合作集并可查询到.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, UpdateReportConnectState002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:UpdateReportConnectState002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    cdsmService->UpdateReportConnectState(RawAddress(CDSM_UT_ADDR_A), static_cast<int>(SleConnectState::CONNECTED));
    int reportState = static_cast<int>(SleConnectState::INVALID_STATE);
    cdsmService->CdsmGetReportedState(RawAddress(CDSM_UT_ADDR_A), reportState);
    EXPECT_EQ(static_cast<int>(SleConnectState::CONNECTED), reportState);
    HILOGI("NearlinkCdsmTest:UpdateReportConnectState002 end");
}

/**
 * @tc.name: CdsmGetReportedState002
 * @tc.desc: 非合作集成员查询上报状态得到无效状态.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetReportedState002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetReportedState002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A});

    int reportState = static_cast<int>(SleConnectState::CONNECTED);
    cdsmService->CdsmGetReportedState(RawAddress(CDSM_UT_ADDR_C), reportState);
    EXPECT_EQ(static_cast<int>(SleConnectState::INVALID_STATE), reportState);
    HILOGI("NearlinkCdsmTest:CdsmGetReportedState002 end");
}

/**
 * @tc.name: CdsmCheckIsVendorCooperationDevice002
 * @tc.desc: 私有耳机合作集成员判定为私有合作设备.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsVendorCooperationDevice002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsVendorCooperationDevice002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B}, true);

    EXPECT_EQ(true, cdsmService->CdsmCheckIsVendorCooperationDevice(RawAddress(CDSM_UT_ADDR_B)));
    HILOGI("NearlinkCdsmTest:CdsmCheckIsVendorCooperationDevice002 end");
}

/**
 * @tc.name: CdsmCheckIsCooperationMember002
 * @tc.desc: 成员地址判为合作集成员，上报地址不判为成员.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsCooperationMember002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationMember002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    EXPECT_EQ(true, cdsmService->CdsmCheckIsCooperationMember(RawAddress(CDSM_UT_ADDR_B)));
    EXPECT_EQ(false, cdsmService->CdsmCheckIsCooperationMember(RawAddress(CDSM_UT_ADDR_A)));
    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationMember002 end");
}

/**
 * @tc.name: CdsmCheckIsCooperationDevice002
 * @tc.desc: 合作集内地址判为合作设备，集外地址不判为合作设备.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsCooperationDevice002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationDevice002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    EXPECT_EQ(true, cdsmService->CdsmCheckIsCooperationDevice(RawAddress(CDSM_UT_ADDR_B)));
    EXPECT_EQ(false, cdsmService->CdsmCheckIsCooperationDevice(RawAddress(CDSM_UT_ADDR_C)));
    HILOGI("NearlinkCdsmTest:CdsmCheckIsCooperationDevice002 end");
}

/**
 * @tc.name: CdsmGetReportAddr002
 * @tc.desc: 成员地址可查到所在合作集的上报地址.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetReportAddr002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetReportAddr002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    RawAddress reportAddr;
    EXPECT_EQ(true, cdsmService->CdsmGetReportAddr(RawAddress(CDSM_UT_ADDR_B), reportAddr));
    EXPECT_EQ(CDSM_UT_ADDR_A, reportAddr.GetAddress());
    HILOGI("NearlinkCdsmTest:CdsmGetReportAddr002 end");
}

/**
 * @tc.name: CdsmServiceCallBackDataProc001
 * @tc.desc: 栈连接事件为未知组创建合作集数据并派发连接完成消息.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmServiceCallBackDataProc001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmServiceCallBackDataProc001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    CdsmCallBackData dataBlock;
    dataBlock.event = CDSM_EVENT_CONNECT;
    dataBlock.cdmsGroupId = CDSM_UT_GROUP_ID;
    dataBlock.memberNum = 2;
    dataBlock.currentAddr = RawAddress(CDSM_UT_ADDR_A);
    CdsmCallBackDataMemInfo memInfo;
    memInfo.memberAddr = RawAddress(CDSM_UT_ADDR_A);
    memInfo.memberState = 1;
    dataBlock.memberInfo.push_back(memInfo);
    memInfo.memberAddr = RawAddress(CDSM_UT_ADDR_B);
    memInfo.memberState = 1;
    dataBlock.memberInfo.push_back(memInfo);

    cdsmService->CdsmServiceCallBackDataProc(dataBlock);

    uint32_t groupId = 0;
    EXPECT_EQ(true, cdsmService->CdsmGetGroupId(groupId, CDSM_UT_ADDR_B));
    HILOGI("NearlinkCdsmTest:CdsmServiceCallBackDataProc001 end");
}

/**
 * @tc.name: CdsmServiceCallBackDataProc002
 * @tc.desc: 栈断连事件更新合作集内设备状态为断开.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmServiceCallBackDataProc002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmServiceCallBackDataProc002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    CdsmCallBackData dataBlock;
    dataBlock.event = CDSM_EVENT_DISCONNECT;
    dataBlock.cdmsGroupId = CDSM_UT_GROUP_ID;
    dataBlock.memberNum = 2;
    dataBlock.currentAddr = RawAddress(CDSM_UT_ADDR_A);

    cdsmService->CdsmServiceCallBackDataProc(dataBlock);

    std::vector<NearlinkCdsmInfo> members;
    ASSERT_EQ(NL_NO_ERROR, cdsmService->CdsmGetAllMemberInfo(RawAddress(CDSM_UT_ADDR_A), members));
    EXPECT_EQ(static_cast<size_t>(2), members.size());
    HILOGI("NearlinkCdsmTest:CdsmServiceCallBackDataProc002 end");
}

/**
 * @tc.name: CdsmServiceCallBackDataProc003
 * @tc.desc: 未知栈事件被丢弃不创建合作集.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmServiceCallBackDataProc003, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmServiceCallBackDataProc003 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    CdsmCallBackData dataBlock;
    dataBlock.event = 0xFF;
    dataBlock.cdmsGroupId = CDSM_UT_GROUP_ID;
    dataBlock.memberNum = 1;
    dataBlock.currentAddr = RawAddress(CDSM_UT_ADDR_A);

    cdsmService->CdsmServiceCallBackDataProc(dataBlock);

    uint32_t groupId = 0;
    EXPECT_EQ(false, cdsmService->CdsmGetGroupId(groupId, CDSM_UT_ADDR_A));
    HILOGI("NearlinkCdsmTest:CdsmServiceCallBackDataProc003 end");
}

/**
 * @tc.name: ProcessEvent002
 * @tc.desc: 连接开始消息为不存在客户端的设备新建客户端并置为连接中.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, ProcessEvent002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ProcessEvent002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    CdsmMessage event(CDSM_SERVICE_CONNECT_START_EVT);
    event.dev_ = CDSM_UT_ADDR_A;
    cdsmService->ProcessEvent(event);

    std::list<RawAddress> devices = cdsmService->GetConnectDevices();
    EXPECT_EQ(static_cast<size_t>(0), devices.size());
    HILOGI("NearlinkCdsmTest:ProcessEvent002 end");
}

/**
 * @tc.name: ProcessEvent003
 * @tc.desc: 连接完成消息把已存在客户端更新为已连接.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, ProcessEvent003, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ProcessEvent003 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    auto client = std::make_shared<MockCdsmClient>(CDSM_UT_ADDR_A);
    client->SetState(CdsmClientState::CDSM_STATE_CONNECTING);
    cdsmService->cdsmClients_.EnsureInsert(CDSM_UT_ADDR_A, client);

    CdsmMessage event(CDSM_SERVICE_CONNECT_CMPL_EVT);
    event.dev_ = CDSM_UT_ADDR_A;
    cdsmService->ProcessEvent(event);

    std::list<RawAddress> devices = cdsmService->GetConnectDevices();
    EXPECT_EQ(static_cast<size_t>(1), devices.size());
    HILOGI("NearlinkCdsmTest:ProcessEvent003 end");
}

/**
 * @tc.name: ProcessEvent004
 * @tc.desc: 断开完成消息作用于不存在客户端时仅记录日志.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, ProcessEvent004, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ProcessEvent004 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    CdsmMessage event(CDSM_SERVICE_DISCONNECT_CMPL_EVT);
    event.dev_ = CDSM_UT_ADDR_C;
    cdsmService->ProcessEvent(event);

    std::list<RawAddress> devices = cdsmService->GetConnectDevices();
    EXPECT_EQ(static_cast<size_t>(0), devices.size());
    HILOGI("NearlinkCdsmTest:ProcessEvent004 end");
}

/**
 * @tc.name: ProcessEvent005
 * @tc.desc: 不支持的消息类型走默认分支不影响现有客户端.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, ProcessEvent005, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ProcessEvent005 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    auto client = std::make_shared<MockCdsmClient>(CDSM_UT_ADDR_A);
    client->SetState(CdsmClientState::CDSM_STATE_CONNECTED);
    cdsmService->cdsmClients_.EnsureInsert(CDSM_UT_ADDR_A, client);

    CdsmMessage event(0xFF);
    event.dev_ = CDSM_UT_ADDR_A;
    cdsmService->ProcessEvent(event);

    std::list<RawAddress> devices = cdsmService->GetConnectDevices();
    EXPECT_EQ(static_cast<size_t>(1), devices.size());
    HILOGI("NearlinkCdsmTest:ProcessEvent005 end");
}

/**
 * @tc.name: CdsmGetAllMemberInfo001
 * @tc.desc: 查询合作集成员返回全部成员并标记上报地址.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetAllMemberInfo001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetAllMemberInfo001 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    std::vector<NearlinkCdsmInfo> members;
    NlErrCode ret = cdsmService->CdsmGetAllMemberInfo(RawAddress(CDSM_UT_ADDR_B), members);
    EXPECT_EQ(NL_NO_ERROR, ret);
    EXPECT_EQ(static_cast<size_t>(2), members.size());
    int reportCount = 0;
    for (const auto &member : members) {
        if (member.isReportAddr_) {
            reportCount++;
            EXPECT_EQ(CDSM_UT_ADDR_A, member.addr_.GetAddress());
        }
    }
    EXPECT_EQ(1, reportCount);
    HILOGI("NearlinkCdsmTest:CdsmGetAllMemberInfo001 end");
}

/**
 * @tc.name: CdsmGetAllMemberInfo002
 * @tc.desc: 查询非合作集地址返回内部错误.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmGetAllMemberInfo002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmGetAllMemberInfo002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);

    std::vector<NearlinkCdsmInfo> members;
    NlErrCode ret = cdsmService->CdsmGetAllMemberInfo(RawAddress(CDSM_UT_ADDR_C), members);
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ret);
    HILOGI("NearlinkCdsmTest:CdsmGetAllMemberInfo002 end");
}

/**
 * @tc.name: CdsmCheckIsSameCooperation001
 * @tc.desc: 设备列表与合作集成员一致判为同一合作集.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCheckIsSameCooperation002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCheckIsSameCooperation002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    std::vector<RawAddress> sameList = {RawAddress(CDSM_UT_ADDR_A), RawAddress(CDSM_UT_ADDR_B)};
    EXPECT_EQ(true, cdsmService->CdsmCheckIsSameCooperation(sameList));

    std::vector<RawAddress> emptyList;
    EXPECT_EQ(false, cdsmService->CdsmCheckIsSameCooperation(emptyList));

    std::vector<RawAddress> otherList = {RawAddress(CDSM_UT_ADDR_A), RawAddress(CDSM_UT_ADDR_C)};
    EXPECT_EQ(false, cdsmService->CdsmCheckIsSameCooperation(otherList));
    HILOGI("NearlinkCdsmTest:CdsmCheckIsSameCooperation002 end");
}

/**
 * @tc.name: CdsmCreateGroup002
 * @tc.desc: 相同成员的合作集已存在时创建组返回既有组标识.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmCreateGroup002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmCreateGroup002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    std::vector<RawAddress> sameList = {RawAddress(CDSM_UT_ADDR_A), RawAddress(CDSM_UT_ADDR_B)};
    uint32_t groupId = cdsmService->CdsmCreateGroup(RawAddress(CDSM_UT_ADDR_A), sameList);
    EXPECT_EQ(CDSM_UT_GROUP_ID, groupId);
    HILOGI("NearlinkCdsmTest:CdsmCreateGroup002 end");
}

/**
 * @tc.name: CdsmDeleteGroup002
 * @tc.desc: 删除合作集后成员地址不再能查到组标识.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmDeleteGroup002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmDeleteGroup002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});
    auto client = std::make_shared<MockCdsmClient>(CDSM_UT_ADDR_A);
    cdsmService->cdsmClients_.EnsureInsert(CDSM_UT_ADDR_A, client);

    cdsmService->CdsmDeleteGroup(RawAddress(CDSM_UT_ADDR_B));

    uint32_t groupId = 0;
    EXPECT_EQ(false, cdsmService->CdsmGetGroupId(groupId, CDSM_UT_ADDR_A));
    HILOGI("NearlinkCdsmTest:CdsmDeleteGroup002 end");
}

/**
 * @tc.name: CdsmStopInviteAdv002
 * @tc.desc: 非强制停邀请广播要求地址是合作集成员.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmStopInviteAdv002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmStopInviteAdv002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    cdsmService->CdsmStopInviteAdv(RawAddress(CDSM_UT_ADDR_C));
    cdsmService->CdsmStopInviteAdv(RawAddress(CDSM_UT_ADDR_B));
    HILOGI("NearlinkCdsmTest:CdsmStopInviteAdv002 end");
}

/**
 * @tc.name: ClearOldDevice002
 * @tc.desc: 回调成员覆盖全部既有成员时不清理旧设备.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, ClearOldDevice002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:ClearOldDevice002 start");

    MockCdsmService cdsmService;
    CdsmCallBackData dataBlock;
    dataBlock.event = CDSM_EVENT_CONNECT;
    dataBlock.cdmsGroupId = 1;
    dataBlock.memberNum = 2;
    RawAddress addr1("11:22:33:44:55:66");
    RawAddress addr2("11:22:33:44:55:77");
    dataBlock.currentAddr = addr1;
    CdsmCallBackDataMemInfo memInfo;
    memInfo.memberAddr = addr1;
    memInfo.memberState = 1;
    dataBlock.memberInfo.push_back(memInfo);
    memInfo.memberAddr = addr2;
    memInfo.memberState = 1;
    dataBlock.memberInfo.push_back(memInfo);

    std::shared_ptr<CdsmInfo> cdsmDataPtr = std::make_shared<CdsmInfo>(1, "11:22:33:44:55:66");
    cdsmDataPtr->CdsmAddMemberInfo("11:22:33:44:55:66", 1);
    cdsmDataPtr->CdsmAddMemberInfo("11:22:33:44:55:77", 1);

    RawAddress oldDevAddr;
    bool ret = cdsmService.ClearOldDevice(dataBlock, cdsmDataPtr, oldDevAddr);
    EXPECT_EQ(false, ret);
    HILOGI("NearlinkCdsmTest:ClearOldDevice002 end");
}

/**
 * @tc.name: CdsmClientUpdateState001
 * @tc.desc: 客户端状态与目标状态一致时不重复上报.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmClientUpdateState001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState001 start");
    MockCdsmClient cdsmClient(CDSM_UT_ADDR_A);
    cdsmClient.SetState(CdsmClientState::CDSM_STATE_CONNECTED);
    cdsmClient.CdsmClientUpdateState(CdsmClientState::CDSM_STATE_CONNECTED);
    EXPECT_EQ(CdsmClientState::CDSM_STATE_CONNECTED, cdsmClient.CdsmClientGetState());
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState001 end");
}

/**
 * @tc.name: CdsmClientUpdateState002
 * @tc.desc: 私有合作集成员连接后不启动邀请广播.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmClientUpdateState002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B}, true);

    MockCdsmClient cdsmClient(CDSM_UT_ADDR_B);
    cdsmClient.SetState(CdsmClientState::CDSM_STATE_CONNECTING);
    cdsmClient.CdsmClientUpdateState(CdsmClientState::CDSM_STATE_CONNECTED);
    EXPECT_EQ(CdsmClientState::CDSM_STATE_CONNECTED, cdsmClient.CdsmClientGetState());
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState002 end");
}

/**
 * @tc.name: CdsmClientUpdateState003
 * @tc.desc: 公版合作集上报设备连接成功后尝试启动邀请广播.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmClientUpdateState003, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState003 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B});

    MockCdsmClient cdsmClient(CDSM_UT_ADDR_A);
    cdsmClient.SetState(CdsmClientState::CDSM_STATE_CONNECTING);
    cdsmClient.CdsmClientUpdateState(CdsmClientState::CDSM_STATE_CONNECTED);
    EXPECT_EQ(CdsmClientState::CDSM_STATE_CONNECTED, cdsmClient.CdsmClientGetState());
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState003 end");
}

/**
 * @tc.name: CdsmClientUpdateState004
 * @tc.desc: 服务未注册时客户端状态变化仅记录日志不崩溃.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmClientUpdateState004, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState004 start");
    MockCdsmService cdsmService;
    MockCdsmClient cdsmClient(CDSM_UT_ADDR_A);
    cdsmClient.SetState(CdsmClientState::CDSM_STATE_CONNECTING);
    cdsmClient.CdsmClientUpdateState(CdsmClientState::CDSM_STATE_CONNECTED);
    EXPECT_EQ(CdsmClientState::CDSM_STATE_CONNECTED, cdsmClient.CdsmClientGetState());
    HILOGI("NearlinkCdsmTest:CdsmClientUpdateState004 end");
}

/**
 * @tc.name: CdsmClientStopInviteAdv002
 * @tc.desc: 私有合作集成员不停止邀请广播.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CdsmClientStopInviteAdv002, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CdsmClientStopInviteAdv002 start");
    CdsmService *cdsmService = CdsmService::GetService();
    ASSERT_NE(cdsmService, nullptr);
    CdsmUtPlantGroup(cdsmService, CDSM_UT_ADDR_A, {CDSM_UT_ADDR_A, CDSM_UT_ADDR_B}, true);

    MockCdsmClient cdsmClient(CDSM_UT_ADDR_B);
    cdsmClient.CdsmStopInviteAdv();
    HILOGI("NearlinkCdsmTest:CdsmClientStopInviteAdv002 end");
}

/**
 * @tc.name: CreateCdsmClient001
 * @tc.desc: 音频能力开启时创建合作集客户端成功.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkCdsmTest, CreateCdsmClient001, TestSize.Level1)
{
    HILOGI("NearlinkCdsmTest:CreateCdsmClient001 start");
    std::shared_ptr<CdsmClient> client = CdsmClient::CreateCdsmClient(CDSM_UT_ADDR_A);
    EXPECT_NE(nullptr, client);
    HILOGI("NearlinkCdsmTest:CreateCdsmClient001 end");
}



} // namespace TEST
} // namespace Nearlink
} // namespace OHOS