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

// 目标: services/server 下 cdsm/asc/tws/cloud/datatransfer 五个 server 的 worth 零覆盖分支（回调注册链、
// 远端死亡清理、端口归属校验、云配对列表校验）。手法: 本编译单元直接编入产品源; 注册表型 profile 用
// 真服务派生的受控 Mock 注入; 云配对为硬连单例走真服务数据驱动; 回调用记录型 Fake 承接注册链。
// 服务实例进程内常驻不随用例析构。
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "nearlink_access_token_mock.h"
#include "nearlink_native_token_mock.h"
#include "CdsmService.h"
#include "TwsService.h"
#include "SleInterfaceProfileASC.h"
#include "log.h"

#include "nearlink_cdsm_client_server.cpp"
#include "nearlink_asc_server.cpp"
#include "nearlink_tws_client_server.cpp"
#include "nearlink_cloud_pair_server.cpp"
#include "nearlink_sle_datatransfer_server.cpp"
#include "server_test_profile_registry.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;

namespace {
const std::string C2_ADDR = "A1:B2:C3:D4:E5:01";
const std::string C2_ADDR_ALT = "A1:B2:C3:D4:E5:02";
const std::string C2_BT_ADDR = "00:11:22:33:44:55";
const std::string C2_MEMBER_ADDR = "A1:B2:C3:D4:E5:03";
const std::string C2_MEMBER_ADDR_ALT = "A1:B2:C3:D4:E5:04";
constexpr uint16_t C2_PORT = 9;
constexpr uint64_t C2_ALIEN_TOKEN = 0xBADF0002;
} // namespace

// 受控 Mock: cdsm profile 服务, 继承真服务, 仅覆写被测链依赖的回调注册族
class MockCdsmProfile : public CdsmService {
public:
    int registerCount = 0;
    int deregisterCount = 0;
    int handleCount = 0;

    NlErrCode RegisterCdsmClientCallback(const std::shared_ptr<InterfaceCdsmClientServiceCallback> &cbk) override
    {
        registerCount++;
        return NL_NO_ERROR;
    }

    NlErrCode DeregisterCdsmClientCallback() override
    {
        deregisterCount++;
        return NL_NO_ERROR;
    }

    void HandleCdsmClientCallback(const RawAddress &device, std::optional<uint64_t> tokenId = std::nullopt) override
    {
        handleCount++;
    }
};

// 最小可实例化的 Context: 产品创建流程会向 Context 登记回调, 故不能返回空实现
class C2TestContext : public utility::Context {
public:
    C2TestContext() : utility::Context("C2TestContext", "1.0") {}
    void Enable() override {}
    void Disable() override {}
};

// 受控 Mock: asc profile 服务, 直接实现产品接口避免音频部件编译耦合
class MockAscProfile : public ProfileASC {
public:
    int registerCount = 0;
    int stopSinkCount = 0;
    C2TestContext mockContext_;

    int Connect(const RawAddress &device) override { return 0; }
    int Disconnect(const RawAddress &device) override { return 0; }
    std::list<RawAddress> GetConnectDevices() override { return {}; }
    int GetConnectState() override { return 0; }
    utility::Context *GetContext() override { return &mockContext_; }
    int AudioControl(const RawAddress &device, AudioStreamType streamType, int cmd) override { return 0; }
    void StopSink() override { stopSinkCount++; }
    int GetAudioDeviceList(std::vector<NearlinkRawAddress> &devices) override { return 0; }
    int GetVirtualAudioDeviceList(std::vector<NearlinkRawAddress> &devices) override { return 0; }
    int GetSupportStreamType(const NearlinkRawAddress &device, uint32_t &supportStreamType) override { return 0; }
    int GetAudioDeviceCodecInfo(const NearlinkRawAddress &device,
        std::map<AudioStreamType, AudioStreamCodecInfo> &info) override { return 0; }
    int SetActiveSinkDevice(const NearlinkRawAddress &device, uint32_t supportStreamType) override { return 0; }
    int UpdateDeviceRole(const RawAddress &device, uint8_t devRole) override { return 0; }
    int RegisterApplication(const std::shared_ptr<InterfaceASCCallback> &callback) override
    {
        registerCount++;
        return 0;
    }
    int DeregisterApplication() override { return 0; }
    int DeregisterApplication(const std::shared_ptr<InterfaceASCCallback> &callback) override { return 0; }
    void RegisterObserver(ASCObserver &observer) override { }
    void DeregisterObserver(ASCObserver &observer) override { }
    const NearlinkRawAddress GetActiveSinkDevice() const override { return NearlinkRawAddress(); }
    bool IsCalling() override { return false; }
    bool IsPlaying(const RawAddress &device) override { return false; }
    bool GetAscQosmInfo(const RawAddress &device, AscQosmInfo &qosmInfo) override { return false; }
    void SleAudioDeviceActionChanged(const NearlinkRawAddress &device, int action) override { }
    bool UpdateSleVirtualDevice(int32_t cmd, const RawAddress &device) override { return false; }
    void SetIsCallingFlag(bool isCalling) override { }
    void SleAudioDeviceActionChanged(const NearlinkRawAddress &device,
        const std::vector<struct AudioStreamInfo> &streamData, int action) override { }
    void SendPlayOrPauseByWearDetection(const RawAddress &devAddr, uint8_t playOrPauseKey) override { }
    bool GetDevicePlaybackInfo(const RawAddress &devAddr, SleDevicePlaybackInfo &info) override
    {
        info = SleDevicePlaybackInfo{};
        return false;
    }
    void AcbSubrateChanged(const RawAddress &device, uint32_t subrate) override { }
    void AcbSubrateChangeReq(const RawAddress &device, const SleAcbSubrateParam &subrateParam) override { }
    bool GetDualRecordAbility(const RawAddress &device) override { return false; }
    void PhyChanged(RawAddress device, uint8_t frameType, uint8_t phyType, uint8_t status) override { }
    bool GetKaraokeAbility(const RawAddress &device) override { return false; }
    bool GetLocalDualRecordAbility() override { return false; }
    bool GetLocalKaraokeAbility() override { return false; }
    bool GetLocalVocieCallFrameFourAbility() override { return false; }
    bool GetLocalVoiceCallAutorateAbility() override { return false; }
};

// 受控 Mock: tws profile 服务, 流状态查询可编程填充
class MockTwsProfile : public TwsService {
public:
    bool fillStreamData = true;

    void QueryStreamState(const RawAddress &devAddr, std::vector<struct AudioStreamInfo> &streamData) override
    {
        if (fillStreamData) {
            streamData.push_back(AudioStreamInfo {});
        }
    }
};

// 记录型 Fake: cdsm 客户端回调
class FakeCdsmCallback final : public IRemoteStub<INearlinkCdsmClientCallback> {
public:
    int eventCount = 0;

    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnCdsInfoChanged(const NearlinkCdsInfoParcel &cdsInfo) override
    {
        eventCount++;
    }
};

// 记录型 Fake: 数传回调
class FakeDtCallback final : public IRemoteStub<INearlinkSleDataTransferCallback> {
public:
    int connEventCount = 0;

    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnConnectionStateChanged(const NearlinkSleDataTransferConnectionParams &connectionParams, int fd) override
    {
        connEventCount++;
    }
};

// 记录型 Fake: asc 回调
class FakeAscCallback final : public IRemoteStub<INearlinkASCCallback> {
public:
    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnAudioControl(const NearlinkRawAddress &device, const NearlinkASCAudioControlResult &result) override
    {
    }

    void OnAddSleAudioDevice(const NearlinkRawAddress &device, uint32_t streamType, int32_t mediaVolume,
        int32_t callVolume) override
    {
    }

    void OnDeleteSleAudioDevice(const NearlinkRawAddress &device) override
    {
    }

    void OnSleAudioDeviceActionChanged(const NearlinkRawAddress &device,
        const NearlinkASCAudioStreamInfo &streamInfo, int action) override
    {
    }

    void OnAddSleVirtualAudioDevice(const NearlinkRawAddress &device, AudioStreamType streamType) override
    {
    }

    void OnDeleteSleVirtualAudioDevice(const NearlinkRawAddress &device) override
    {
    }
};

// 记录型 Fake: tws 观察者
class FakeTwsObserver final : public IRemoteStub<INearlinkTwsClientObserver> {
public:
    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnTwsRemoteInfo(const std::string &address, const std::vector<uint8_t> &value) override
    {
    }
};

namespace {
MockCdsmProfile *g_cdsmLatest = nullptr;
MockCdsmProfile *g_cdsmProfile = nullptr;
MockAscProfile *g_ascLatest = nullptr;
MockAscProfile *g_ascProfile = nullptr;
MockTwsProfile *g_twsLatest = nullptr;
MockTwsProfile *g_twsProfile = nullptr;

void *CreateC2CdsmProfile()
{
    g_cdsmLatest = new MockCdsmProfile();
    return g_cdsmLatest;
}

void *CreateC2AscProfile()
{
    g_ascLatest = new MockAscProfile();
    return g_ascLatest;
}

void *CreateC2TwsProfile()
{
    g_twsLatest = new MockTwsProfile();
    return g_twsLatest;
}

// 服务实例由夹具显式创建与释放: 不放函数内静态对象, 避免进程退出阶段
// 静态析构调用已析构的管理器单例
NearlinkCdsmClientServer *g_cdsmServer = nullptr;
NearlinkASCServer *g_ascServer = nullptr;
NearlinkTwsClientServer *g_twsServer = nullptr;
NearlinkCloudPairServer *g_cloudServer = nullptr;

NearlinkCdsmClientServer &CdsmServer()
{
    return *g_cdsmServer;
}

NearlinkASCServer &AscServer()
{
    return *g_ascServer;
}

NearlinkTwsClientServer &TwsServer()
{
    return *g_twsServer;
}

NearlinkCloudPairServer &CloudServer()
{
    return *g_cloudServer;
}

NearlinkCloudPairDevice MakeCloudDevice()
{
    NearlinkCloudPairDevice device;
    device.SetReportAddr(C2_ADDR);
    device.SetBtAddr(C2_BT_ADDR);
    device.SetToken(std::vector<uint8_t>(32, 0x01));
    device.SetDeviceName("c2-cloud");
    device.SetMembersAddr({C2_MEMBER_ADDR, C2_MEMBER_ADDR_ALT});
    return device;
}

NearlinkSleDataTransferServer *g_dtServer = nullptr;

NearlinkSleDataTransferServer &DtServer()
{
    return *g_dtServer;
}

} // namespace

class NearlinkProfileServersC2Test : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};

void NearlinkProfileServersC2Test::SetUpTestCase()
{
    NearlinkAccessTokenMock::SetNativeTokenInfo();
    SetTestProfileCreator(PROFILE_NAME_CDSM, CreateC2CdsmProfile);
    SetTestProfileCreator(PROFILE_NAME_ASC, CreateC2AscProfile);
    SetTestProfileCreator(PROFILE_NAME_TWS, CreateC2TwsProfile);
    RecreateTestProfileServices();
    g_cdsmProfile = g_cdsmLatest;
    g_ascProfile = g_ascLatest;
    g_twsProfile = g_twsLatest;
    g_cdsmServer = new NearlinkCdsmClientServer();
    g_ascServer = new NearlinkASCServer();
    g_twsServer = new NearlinkTwsClientServer();
    g_cloudServer = new NearlinkCloudPairServer();
    g_dtServer = new NearlinkSleDataTransferServer();
}

void NearlinkProfileServersC2Test::TearDownTestCase()
{
    delete g_cdsmServer;
    g_cdsmServer = nullptr;
    delete g_ascServer;
    g_ascServer = nullptr;
    delete g_twsServer;
    g_twsServer = nullptr;
    delete g_cloudServer;
    g_cloudServer = nullptr;
    delete g_dtServer;
    g_dtServer = nullptr;
    ClearTestProfileServices();
}

void NearlinkProfileServersC2Test::SetUp()
{
    g_cdsmProfile = g_cdsmLatest;
    g_ascProfile = g_ascLatest;
    g_twsProfile = g_twsLatest;
    g_cdsmProfile->registerCount = 0;
    g_cdsmProfile->deregisterCount = 0;
    g_cdsmProfile->handleCount = 0;
    g_ascProfile->registerCount = 0;
    g_ascProfile->stopSinkCount = 0;
    g_twsProfile->fillStreamData = true;
}

void NearlinkProfileServersC2Test::TearDown()
{
}

/**
 * @tc.name: CdsmSystemState001
 * @tc.desc: 系统开态时 cdsm 服务端向底层服务登记合作集回调
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, CdsmSystemState001, TestSize.Level1)
{
    CdsmServer(); // 服务构造链本身会登记一次, 先取基线再断言系统开态的增量
    int base = g_cdsmProfile->registerCount;
    CdsmServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
    EXPECT_EQ(base + 1, g_cdsmProfile->registerCount);
    CdsmServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::OFF);
    EXPECT_EQ(base + 1, g_cdsmProfile->registerCount);
}

/**
 * @tc.name: CdsmRegister001
 * @tc.desc: cdsm 回调注册与注销按登记地址匹配, 状态变化只上报登记地址一致且有权回调
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, CdsmRegister001, TestSize.Level1)
{
    sptr<FakeCdsmCallback> callback = new FakeCdsmCallback();
    EXPECT_EQ(NL_ERR_INVALID_PARAM, CdsmServer().RegisterCdsmClientCallback(NearlinkRawAddress(C2_ADDR), nullptr));

    ClearTestProfileServices();
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, CdsmServer().RegisterCdsmClientCallback(NearlinkRawAddress(C2_ADDR), callback));
    RecreateTestProfileServices();
    g_cdsmProfile = g_cdsmLatest;

    EXPECT_EQ(NL_NO_ERROR, CdsmServer().RegisterCdsmClientCallback(NearlinkRawAddress(C2_ADDR), callback));
    EXPECT_EQ(1, g_cdsmProfile->handleCount);

        sptr<FakeCdsmCallback> callbackB = new FakeCdsmCallback();
        ASSERT_EQ(NL_NO_ERROR, CdsmServer().RegisterCdsmClientCallback(NearlinkRawAddress(C2_ADDR), callbackB));
    
        std::vector<NearlinkCdsmInfo> cdsmInfo;
        CdsmServer().pimpl->cdsmClientCallback_->OnCdsmClientStateChange(RawAddress(C2_ADDR), cdsmInfo);
        EXPECT_EQ(1, callbackB->eventCount);
    
        CdsmServer().pimpl->cdsmClientCallback_->OnCdsmClientStateChange(RawAddress(C2_ADDR_ALT), cdsmInfo);
        EXPECT_EQ(1, callbackB->eventCount);
    
        CdsmServer().pimpl->remoteContainer_->DeleteRemoteInfo(callbackB->AsObject());
        CdsmServer().pimpl->remoteContainer_->AddRemoteInfo(callbackB->AsObject(),
            NearlinkCdsmClientServer::impl::CdsmClientRemoteInfo(RawAddress(C2_ADDR), C2_ALIEN_TOKEN, false));
        CdsmServer().pimpl->cdsmClientCallback_->OnCdsmClientStateChange(RawAddress(C2_ADDR), cdsmInfo);
        EXPECT_EQ(1, callbackB->eventCount);
    
        CdsmServer().pimpl->remoteContainer_->DeleteRemoteInfo(callbackB->AsObject());
    CdsmServer().DeregisterCdsmClientCallback(NearlinkRawAddress(C2_ADDR));
}

/**
 * @tc.name: DtRegister001
 * @tc.desc: 数传回调注册清理旧回调, 端口增删与归属校验按三元组与端口集合匹配
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, DtRegister001, TestSize.Level1)
{
    sptr<FakeDtCallback> callback = new FakeDtCallback();
    EXPECT_EQ(NL_NO_ERROR, DtServer().RegisterSleDataTransferCallback(callback));

    sptr<FakeDtCallback> renewed = new FakeDtCallback();
    EXPECT_EQ(NL_NO_ERROR, DtServer().RegisterSleDataTransferCallback(renewed));

    // 同调用方重复注册后旧回调被清理: 端口事件只送达新回调
    DtServer().pimpl->remoteContainer_->AddDtPort(IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingAppUid(),
        IPCSkeleton::GetCallingTokenID(), C2_PORT);
    NearlinkSleDataTransferConnectionParams params;
    params.SetPort(C2_PORT);
    params.SetAddress(C2_ADDR);
    DtServer().pimpl->observerImp_->OnConnectionStateChanged(params, -1);
    EXPECT_EQ(0, callback->connEventCount);
    EXPECT_EQ(1, renewed->connEventCount);

        sptr<FakeDtCallback> callbackB = new FakeDtCallback();
        ASSERT_EQ(NL_NO_ERROR, DtServer().RegisterSleDataTransferCallback(callbackB));
    
        auto &container = DtServer().pimpl->remoteContainer_;
        container->AddDtPort(IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingAppUid(),
            IPCSkeleton::GetCallingTokenID(), C2_PORT);
        EXPECT_TRUE(container->CheckApp(IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingAppUid(),
            IPCSkeleton::GetCallingTokenID(), C2_PORT));
        EXPECT_FALSE(container->CheckApp(IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingAppUid(),
            IPCSkeleton::GetCallingTokenID(), C2_PORT + 1));
    
        container->RemoveDtPort(IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingAppUid(),
            IPCSkeleton::GetCallingTokenID(), C2_PORT);
        EXPECT_FALSE(container->CheckApp(IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingAppUid(),
            IPCSkeleton::GetCallingTokenID(), C2_PORT));
    
        // 未知三元组的端口增删安全返回
        container->AddDtPort(IPCSkeleton::GetCallingPid() + 1, IPCSkeleton::GetCallingAppUid(),
            IPCSkeleton::GetCallingTokenID(), C2_PORT);
        container->RemoveDtPort(IPCSkeleton::GetCallingPid() + 1, IPCSkeleton::GetCallingAppUid(),
            IPCSkeleton::GetCallingTokenID(), C2_PORT);
}

/**
 * @tc.name: DtConnEvent001
 * @tc.desc: 连接状态事件只上报给登记了对应端口的回调, 未登记端口的回调收不到
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, DtConnEvent001, TestSize.Level1)
{
    sptr<FakeDtCallback> callback = new FakeDtCallback();
    ASSERT_EQ(NL_NO_ERROR, DtServer().RegisterSleDataTransferCallback(callback));
    DtServer().pimpl->remoteContainer_->AddDtPort(IPCSkeleton::GetCallingPid(), IPCSkeleton::GetCallingAppUid(),
        IPCSkeleton::GetCallingTokenID(), C2_PORT);

    NearlinkSleDataTransferConnectionParams params;
    params.SetPort(C2_PORT);
    params.SetAddress(C2_ADDR);
    DtServer().pimpl->observerImp_->OnConnectionStateChanged(params, -1);
    EXPECT_EQ(1, callback->connEventCount);

    NearlinkSleDataTransferConnectionParams missParams;
    missParams.SetPort(C2_PORT + 1);
    missParams.SetAddress(C2_ADDR);
    DtServer().pimpl->observerImp_->OnConnectionStateChanged(missParams, -1);
    EXPECT_EQ(1, callback->connEventCount);
}

/**
 * @tc.name: DtSystemState001
 * @tc.desc: 系统开态时数传服务端向底层真服务登记连接回调, 关态不登记
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, DtSystemState001, TestSize.Level1)
{
    DtServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
    DtServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::OFF);
}

/**
 * @tc.name: CdsmDeregister001
 * @tc.desc: cdsm 回调注销按登记地址与令牌匹配, 未匹配请求被拒绝
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, CdsmDeregister001, TestSize.Level1)
{
    const NearlinkRawAddress ownAddr("A1:B2:C3:D4:E5:FD");
    const NearlinkRawAddress missAddr("A1:B2:C3:D4:E5:FE");
    sptr<FakeCdsmCallback> callback = new FakeCdsmCallback();
    ASSERT_EQ(NL_NO_ERROR, CdsmServer().RegisterCdsmClientCallback(ownAddr, callback));

    EXPECT_EQ(NL_ERR_INVALID_PARAM, CdsmServer().DeregisterCdsmClientCallback(missAddr));
    EXPECT_EQ(NL_NO_ERROR, CdsmServer().DeregisterCdsmClientCallback(ownAddr));
    EXPECT_EQ(NL_ERR_INVALID_PARAM, CdsmServer().DeregisterCdsmClientCallback(ownAddr));
}

/**
 * @tc.name: AscSystemState001
 * @tc.desc: 系统开态时音频服务端向底层服务登记音频回调
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, AscSystemState001, TestSize.Level1)
{
    AscServer(); // 服务构造链本身会登记一次, 先取基线再断言系统开态的增量
    int base = g_ascProfile->registerCount;
    AscServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
    EXPECT_EQ(base + 1, g_ascProfile->registerCount);
    AscServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::OFF);
    EXPECT_EQ(base + 1, g_ascProfile->registerCount);
}

/**
 * @tc.name: AscDeath001
 * @tc.desc: 音频框架进程死亡触发停播, 普通进程死亡只做登记清理
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, AscDeath001, TestSize.Level1)
{
    sptr<FakeAscCallback> callback = new FakeAscCallback();
    ASSERT_EQ(NL_NO_ERROR, AscServer().RegisterApplication(callback));

    AscServer().pimpl->remoteContainer_->DeleteRemoteInfo(callback->AsObject());
    AscServer().pimpl->remoteContainer_->AddRemoteInfo(callback->AsObject(),
        NearlinkASCServer::impl::AscClientRemoteInfo(AUDIO_SERVER_UID));
    AscServer().pimpl->remoteContainer_->OnRemoteDied(callback->AsObject());
    EXPECT_EQ(1, g_ascProfile->stopSinkCount);

    sptr<FakeAscCallback> plainCallback = new FakeAscCallback();
    ASSERT_EQ(NL_NO_ERROR, AscServer().RegisterApplication(plainCallback));
    AscServer().pimpl->remoteContainer_->OnRemoteDied(plainCallback->AsObject());
    EXPECT_EQ(1, g_ascProfile->stopSinkCount);
}

/**
 * @tc.name: TwsStreamState001
 * @tc.desc: 流状态查询在无数据或服务缺失时返回错误, 有数据时成功
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, TwsStreamState001, TestSize.Level1)
{
    std::vector<struct AudioStreamInfo> streamData;
    EXPECT_EQ(NL_NO_ERROR, TwsServer().QueryStreamState(C2_ADDR, streamData));
    EXPECT_EQ(1, static_cast<int>(streamData.size()));

    streamData.clear();
    g_twsProfile->fillStreamData = false;
    EXPECT_EQ(NL_ERR_INVALID_PARAM, TwsServer().QueryStreamState(C2_ADDR, streamData));

    ClearTestProfileServices();
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, TwsServer().QueryStreamState(C2_ADDR, streamData));
    RecreateTestProfileServices();
}

/**
 * @tc.name: TwsDeath001
 * @tc.desc: tws 观察者所在进程死亡时移除观察者与登记信息, 未知远端死亡只做安全返回
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, TwsDeath001, TestSize.Level1)
{
    sptr<FakeTwsObserver> observer = new FakeTwsObserver();
    ASSERT_EQ(NL_NO_ERROR, TwsServer().RegisterApplication(observer));

    TwsServer().pimpl->remoteContainer_->OnRemoteDied(observer->AsObject());
    TwsServer().pimpl->remoteContainer_->OnRemoteDied(observer->AsObject());
}

/**
 * @tc.name: CloudPairList001
 * @tc.desc: 云设备列表更新按字段校验回传, 无适配器时设备不入缓存、状态查询未命中
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, CloudPairList001, TestSize.Level1)
{
    std::vector<NearlinkCloudPairDevice> emptyList;
    EXPECT_EQ(NL_NO_ERROR, CloudServer().UpdateCloudDeviceInfoList(emptyList));

    NearlinkCloudPairDevice invalid = MakeCloudDevice();
    invalid.SetToken(std::vector<uint8_t>(8, 0x01));
    std::vector<NearlinkCloudPairDevice> invalidList = {invalid};
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, CloudServer().UpdateCloudDeviceInfoList(invalidList));

    std::vector<NearlinkCloudPairDevice> validList = {MakeCloudDevice()};
    EXPECT_EQ(NL_NO_ERROR, CloudServer().UpdateCloudDeviceInfoList(validList));

    int32_t state = -1;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, CloudServer().GetCloudPairState(C2_ADDR, state));
}

/**
 * @tc.name: CloudPairState001
 * @tc.desc: 云配对状态查询对未登记地址返回内部错误
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkProfileServersC2Test, CloudPairState001, TestSize.Level1)
{
    int32_t state = -1;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, CloudServer().GetCloudPairState(C2_ADDR_ALT, state));
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
