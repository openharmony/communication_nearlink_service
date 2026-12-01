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

// 目标: nearlink_host_server.cpp 的 worth 零覆盖分支（状态上报/开关命令/配对族二分/电量查询链）。
// 手法: 直接编入产品源（private=public）取得内部 observer 与容器触达; 底层适配器换入真适配器
// 派生的受控 Mock 使服务调用成败可控; 回调用记录型 Fake 注入。状态驱动值优先用切换中间态,
// 公共事件助手对中间态不发布, 避免测试进程对外广播。
#include <gtest/gtest.h>

#include <fcntl.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "nearlink_access_token_mock.h"
#include "nearlink_native_token_mock.h"
#include "SleAdapter.h"
#include "BasService.h"
#include "log.h"

#include "nearlink_host_server.cpp"
#include "SleServiceManager.cpp"
#include "server_test_profile_registry.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;

namespace {
const std::string C2_ADDR = "A1:B2:C3:D4:E5:F6";
const std::string C2_BT_ADDR = "00:11:22:33:44:55";
constexpr int32_t C2_WRONG_TRANSPORT = 0;
constexpr int32_t C2_SLE_TRANSPORT = static_cast<int32_t>(NlTransportType::NL_TRANSPORT_SLE);
constexpr int32_t C2_INVALID_STATE_ID = 99;
constexpr int32_t C2_BATTERY_LEVEL = 66;
constexpr uint64_t C2_ALIEN_TOKEN = 0xBADF0001;
} // namespace

// 受控 Mock 适配器: 继承真适配器保留全部真实实现, 仅覆写被测路径依赖的方法为
// 可编程返回 + 计数; 对象进程内常驻, 不随用例析构
class TestSleAdapter : public SleAdapter {
public:
    bool boolRet = true;
    int profileConnState = static_cast<int>(SleConnectState::CONNECTED);
    std::string addrOut = "01:02:03:04:05:06";
    mutable int setLocalName_ = 0;
    mutable int setAliasName_ = 0;
    mutable int startPair_ = 0;
    mutable int cancelPairing_ = 0;
    mutable int pairRequestReply_ = 0;
    mutable int setPassCode_ = 0;
    mutable int setPairConfirm_ = 0;
    mutable int removePair_ = 0;
    mutable int disconnectAll_ = 0;
    mutable int freqHopping_ = 0;
    mutable int updateVirtualDevice_ = 0;
    mutable int updateRefusePolicy_ = 0;
    mutable int featureSupported_ = 0;
    mutable int hasConnected_ = 0;
    mutable int getProfileConnState_ = 0;
    mutable int registerAdapterObserver_ = 0;
    mutable int deregisterAdapterObserver_ = 0;
    mutable int registerPeripheral_ = 0;
    mutable int deregisterPeripheral_ = 0;
    mutable int registerRssi_ = 0;
    mutable int deregisterRssi_ = 0;

    bool Tick(int &counter) const
    {
        counter++;
        return boolRet;
    }

    void ResetCounters()
    {
        setLocalName_ = 0;
        setAliasName_ = 0;
        startPair_ = 0;
        cancelPairing_ = 0;
        pairRequestReply_ = 0;
        setPassCode_ = 0;
        setPairConfirm_ = 0;
        removePair_ = 0;
        disconnectAll_ = 0;
        freqHopping_ = 0;
        updateVirtualDevice_ = 0;
        updateRefusePolicy_ = 0;
        featureSupported_ = 0;
        hasConnected_ = 0;
        getProfileConnState_ = 0;
        registerAdapterObserver_ = 0;
        deregisterAdapterObserver_ = 0;
        registerPeripheral_ = 0;
        deregisterPeripheral_ = 0;
        registerRssi_ = 0;
        deregisterRssi_ = 0;
    }

    bool SetLocalName(const std::string &name) const override { return Tick(setLocalName_); }
    bool SetAliasName(const RawAddress &device, const std::string &name) const override { return Tick(setAliasName_); }
    bool StartPair(const RawAddress &device) override { return Tick(startPair_); }
    bool StartCrediblePair(const RawAddress &device) override { return Tick(startPair_); }
    bool CancelPairing(const RawAddress &device) override { return Tick(cancelPairing_); }
    bool PairRequestReply(const RawAddress &device, bool accept) const override { return Tick(pairRequestReply_); }
    bool SetPairingConfirmation(const RawAddress &device) const override { return Tick(setPairConfirm_); }
    bool SetPairingPassCode(const RawAddress &device, const std::string &passCode) override
    {
        return Tick(setPassCode_);
    }
    bool RemovePair(const RawAddress &device) override { return Tick(removePair_); }
    bool DisconnectAllProfile(const RawAddress &device) override { return Tick(disconnectAll_); }
    bool SleFreqHopping(const std::vector<uint8_t> &freq) override { return Tick(freqHopping_); }
    bool UpdateSleVirtualDevice(int32_t cmd, const RawAddress &device) override
    {
        return Tick(updateVirtualDevice_);
    }
    bool UpdateRefusePolicy(const int32_t protocolType, const int32_t pid,
        const int64_t refuseTime) const override { return Tick(updateRefusePolicy_); }
    bool IsFeatureSupported(int32_t feature) const override { return Tick(featureSupported_); }
    bool HasConnectedDevice() override { return Tick(hasConnected_); }
    int GetProfileConnState(const RawAddress &device) override
    {
        getProfileConnState_++;
        return profileConnState;
    }
    bool GetSleAddrByBtAddr(const std::string &btAddr, std::string &sleAddr) const override
    {
        sleAddr = addrOut;
        return boolRet;
    }
    bool GetBtAddrBySleAddr(const std::string &sleAddr, std::string &btAddr) const override
    {
        btAddr = addrOut;
        return boolRet;
    }
    bool SetBtAddrBySleAddr(const std::string &sleAddr, const std::string &btAddr) const override
    {
        return boolRet;
    }
    bool RegisterSleAdapterObserver(IAdapterSleObserver &observer) const override
    {
        registerAdapterObserver_++;
        return true;
    }
    bool DeregisterSleAdapterObserver(IAdapterSleObserver &observer) const override
    {
        deregisterAdapterObserver_++;
        return true;
    }
    void RegisterSlePeripheralCallback(ISlePeripheralCallback &callback) const override
    {
        registerPeripheral_++;
    }
    void DeregisterSlePeripheralCallback(ISlePeripheralCallback &callback) const override
    {
        deregisterPeripheral_++;
    }
    void RegisterSleDeviceRssiCallback(ISleDeviceRssiCallback &callback) const override { registerRssi_++; }
    void DeregisterSleDeviceRssiCallback(ISleDeviceRssiCallback &callback) const override
    {
        deregisterRssi_++;
    }
};

// 记录型 Fake: 宿主观察者, 只记录到达的事件供断言, 不做任何转发
class FakeHostObserver final : public IRemoteStub<INearlinkHostObserver> {
public:
    int switchStateCount = 0;
    int fullStateCount = 0;
    int stateChangedCount = 0;
    int disableResponseCount = 0;
    int32_t lastSwitchState = 0;
    int32_t lastFullState = 0;
    int32_t lastStateChanged = 0;

    void ResetCounters()
    {
        switchStateCount = 0;
        fullStateCount = 0;
        stateChangedCount = 0;
        disableResponseCount = 0;
    }

    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnStateChanged(int32_t transport, int32_t status) override
    {
        stateChangedCount++;
        lastStateChanged = status;
    }

    void OnFullStateChanged(int32_t transport, int32_t status) override
    {
        fullStateCount++;
        lastFullState = status;
    }

    void OnSwitchStateChanged(int32_t status) override
    {
        switchStateCount++;
        lastSwitchState = status;
    }

    void OnDisableResponse(bool isHalfDisable) override
    {
        disableResponseCount++;
    }

    void OnPairConfirmed(const int32_t transport, const NearlinkRawAddress &device, int reqType, int number) override { }

    void OnDeviceNameChanged(const std::string &deviceName) override { }

    void OnDeviceAddrChanged(const std::string &address) override { }
};

// 记录型 Fake: 电量观察者
class FakeBatteryObserver final : public IRemoteStub<INearlinkDeviceBatteryObserver> {
public:
    int batteryEventCount = 0;
    int lastBatteryLevel = 0;

    void ResetCounters()
    {
        batteryEventCount = 0;
    }

    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnGetBatteryLevelEvent(const NearlinkRawAddress &device, int batteryLevel) override
    {
        batteryEventCount++;
        lastBatteryLevel = batteryLevel;
    }

    void OnBatteryLevelChanged(const NearlinkRawAddress &device, int batteryLevel) override
    {
    }
};

// 记录型 Fake: 外设状态观察者
class FakePeripheralObserver final : public IRemoteStub<INearlinkSlePeripheralObserver> {
public:
    int connStateCount = 0;
    int lastConnReason = 0;

    void ResetCounters()
    {
        connStateCount = 0;
    }

    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnReadRemoteRssiEvent(const NearlinkRawAddress &device, int rssi, int status) override { }

    void OnPairingRequest(const NearlinkRawAddress &device, const std::string &passkey, int type) override { }

    void OnPairStatusChanged(const NearlinkRawAddress &device, int preState, int state, int reason) override { }

    void OnAcbStateChanged(const NearlinkRawAddress &device, int state, int reason) override { }

    void OnConnectionStateChanged(const NearlinkRawAddress &device, int preState, int state, int reason) override
    {
        connStateCount++;
        lastConnReason = reason;
    }

    void OnLinkFreqBandChanged(const NearlinkRawAddress &device, int32_t freqBand) override { }
};

// 受控 Mock: 电量 profile 服务, 继承真服务, 仅覆写被测链依赖的方法为计数记录
class MockBasProfile : public BasService {
public:
    int getBatteryCount = 0;
    int registerDeviceObserverCount = 0;

    void RegisterDeviceObserver(IDeviceBatteryCallback &deviceBatteryObserver) override
    {
        registerDeviceObserverCount++;
    }

    void DeregisterDeviceObserver(IDeviceBatteryCallback &deviceBatteryObserver) override
    {
    }

    void GetDeviceBatteryLevel(const RawAddress &device) override
    {
        getBatteryCount++;
    }
};

namespace {
std::shared_ptr<TestSleAdapter> g_adapter = nullptr;
MockBasProfile *g_basLatest = nullptr;
MockBasProfile *g_basProfile = nullptr;

void *CreateC2BasProfile()
{
    g_basLatest = new MockBasProfile();
    return g_basLatest;
}
sptr<FakeHostObserver> g_hostObserver = nullptr;
sptr<FakeBatteryObserver> g_batteryObserver = nullptr;
sptr<FakePeripheralObserver> g_peripheralObserver = nullptr;

SleServiceManager::impl *MgrImpl()
{
    return SleServiceManager::GetInstance()->pimpl.get();
}

NearlinkHostServer::impl *HostImpl()
{
    return NearlinkHostServer::GetInstance()->pimpl.get();
}

void SwapAdapter(const std::shared_ptr<SleInterfaceAdapter> &adapter)
{
    std::lock_guard<std::mutex> lock(MgrImpl()->instanceMutex_);
    MgrImpl()->instance_ = adapter;
}

void SetSleState(SleStateID state)
{
    MgrImpl()->state_.store(state);
}

// 状态上报观察者有去重记忆, 每个用例从出厂中间态起步保证断言独立
void ResetStateReport()
{
    HostImpl()->observerImp_->lastReportState_ = SleStateID::STATE_TURN_HALF;
    HostImpl()->batteryReqAddrs_.clear();
}
} // namespace

class NearlinkHostServerC2Test : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();

protected:
    TestSleAdapter &Mock()
    {
        return *g_adapter;
    }
};

void NearlinkHostServerC2Test::SetUpTestCase()
{
    NearlinkAccessTokenMock::SetNativeTokenInfo();
    g_adapter = std::make_shared<TestSleAdapter>();
    SetTestProfileCreator(PROFILE_NAME_BAS, CreateC2BasProfile);
    RecreateTestProfileServices();
    g_basProfile = g_basLatest;
    g_hostObserver = new FakeHostObserver();
    g_batteryObserver = new FakeBatteryObserver();
    g_peripheralObserver = new FakePeripheralObserver();
    NearlinkHostServer::GetInstance()->RegisterSleAdapterObserver(g_hostObserver);
    NearlinkHostServer::GetInstance()->RegisterDeviceBatteryObserver(g_batteryObserver);
    NearlinkHostServer::GetInstance()->RegisterSlePeripheralCallback(g_peripheralObserver);
}

void NearlinkHostServerC2Test::TearDownTestCase()
{
    NearlinkHostServer *server = NearlinkHostServer::GetInstance();
    server->DeregisterSleAdapterObserver(g_hostObserver);
    server->DeregisterDeviceBatteryObserver(g_batteryObserver);
    server->DeregisterSlePeripheralCallback(g_peripheralObserver);
    g_hostObserver = nullptr;
    g_batteryObserver = nullptr;
    g_peripheralObserver = nullptr;
    SleInterfaceManager::GetInstance()->DeregisterSystemStateObserver(*HostImpl()->systemStateObserver_);
    SleInterfaceManager::GetInstance()->DeregisterStateObserver(*HostImpl()->observerImp_);
    // 启动用例在查询表里 new 了十多个子 server, 其析构会回调管理器单例;
    // 在一切存活时显式析构, 避免退出阶段调用已析构的单例
    HostImpl()->sleServers_.clear();
    HostImpl()->servers_.clear();
    SwapAdapter(nullptr);
    g_adapter.reset();
    ClearTestProfileServices();
}

void NearlinkHostServerC2Test::SetUp()
{
    g_basProfile = g_basLatest;
    g_basProfile->getBatteryCount = 0;
    g_basProfile->registerDeviceObserverCount = 0;
    g_adapter->ResetCounters();
    g_adapter->boolRet = true;
    g_adapter->profileConnState = static_cast<int>(SleConnectState::CONNECTED);
    g_hostObserver->ResetCounters();
    g_batteryObserver->ResetCounters();
    g_peripheralObserver->ResetCounters();
    SwapAdapter(g_adapter);
    // 前置门禁直读管理器状态而非弱符号接口, 正常路径统一从开态进入; 关态腿由用例显式切换
    SetSleState(SleStateID::STATE_TURN_ON);
    ResetStateReport();
}

// 经注册表头文件导出: 无管理器内部结构访问的编译单元据此对齐门禁状态前提
void SetTestSleState(int32_t state)
{
    MgrImpl()->state_.store(static_cast<SleStateID>(state));
}

void NearlinkHostServerC2Test::TearDown()
{
    SwapAdapter(nullptr);
    SetSleState(SleStateID::STATE_TURN_OFF);
    HostImpl()->isReloadSaNeeded_.store(false);
    ResetStateReport();
}

/**
 * @tc.name: AdapterStateReport001
 * @tc.desc: 三态上报观察器对完整状态全量分发且同状态去重, 切换中间态只走完整状态与去重后上报
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, AdapterStateReport001, TestSize.Level1)
{
    HostImpl()->observerImp_->OnStateChange(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURNING_ON);
    EXPECT_EQ(1, g_hostObserver->fullStateCount);
    EXPECT_EQ(0, g_hostObserver->switchStateCount);
    EXPECT_EQ(1, g_hostObserver->stateChangedCount);
    EXPECT_EQ(static_cast<int32_t>(SleStateID::STATE_TURNING_ON), g_hostObserver->lastStateChanged);

    HostImpl()->observerImp_->OnStateChange(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURNING_ON);
    EXPECT_EQ(2, g_hostObserver->fullStateCount);
    EXPECT_EQ(1, g_hostObserver->stateChangedCount);

    // 非法状态不进入上报通道
    HostImpl()->observerImp_->OnStateChange(SleTransport::ADAPTER_SLE,
        static_cast<SleStateID>(C2_INVALID_STATE_ID));
    EXPECT_EQ(3, g_hostObserver->fullStateCount);
    EXPECT_EQ(1, g_hostObserver->stateChangedCount);
}

/**
 * @tc.name: AdapterStateReport003
 * @tc.desc: 开态与半开态额外触发开关状态上报
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, AdapterStateReport003, TestSize.Level1)
{
    HostImpl()->observerImp_->OnStateChange(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURN_ON);
    EXPECT_EQ(1, g_hostObserver->switchStateCount);
    EXPECT_EQ(static_cast<int32_t>(SleStateID::STATE_TURN_ON), g_hostObserver->lastSwitchState);
    EXPECT_EQ(1, g_hostObserver->stateChangedCount);
}

/**
 * @tc.name: AdapterStateReport004
 * @tc.desc: 关态上报被观察器吞掉, 不产生任何客户端事件
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, AdapterStateReport004, TestSize.Level1)
{
    HostImpl()->observerImp_->OnStateChange(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURN_OFF);
    EXPECT_EQ(0, g_hostObserver->fullStateCount);
    EXPECT_EQ(0, g_hostObserver->stateChangedCount);
}

/**
 * @tc.name: SimplifiedState001
 * @tc.desc: 状态归一函数把七种合法状态映射为可上报值, 非法状态拒绝上报
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, SimplifiedState001, TestSize.Level1)
{
    SleStateID state = SleStateID::STATE_TURNING_ON;
    EXPECT_TRUE(GetSimplifiedState(state));

    state = SleStateID::STATE_TURN_ON;
    EXPECT_TRUE(GetSimplifiedState(state));

    state = SleStateID::STATE_TURNING_OFF;
    EXPECT_TRUE(GetSimplifiedState(state));

    state = SleStateID::STATE_TURN_OFF;
    EXPECT_TRUE(GetSimplifiedState(state));

    state = SleStateID::STATE_TURNING_HALF_TO_ON;
    EXPECT_TRUE(GetSimplifiedState(state));
    EXPECT_EQ(SleStateID::STATE_TURNING_ON, state);

    state = SleStateID::STATE_TURNING_ON_TO_HALF;
    EXPECT_TRUE(GetSimplifiedState(state));
    EXPECT_EQ(SleStateID::STATE_TURNING_OFF, state);

    state = SleStateID::STATE_TURN_HALF;
    EXPECT_TRUE(GetSimplifiedState(state));
    EXPECT_EQ(SleStateID::STATE_TURN_OFF, state);

    state = static_cast<SleStateID>(C2_INVALID_STATE_ID);
    EXPECT_FALSE(GetSimplifiedState(state));
}

/**
 * @tc.name: SystemStateReport001
 * @tc.desc: 系统开关两态驱动适配器回调注册注销, 半关应答只发发起禁用的调用者
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, SystemStateReport001, TestSize.Level1)
{
    HostImpl()->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
    EXPECT_EQ(1, Mock().registerAdapterObserver_);
    EXPECT_EQ(1, Mock().registerPeripheral_);
    EXPECT_EQ(1, Mock().registerRssi_);

    HostImpl()->systemStateObserver_->OnSystemStateChange(SleSystemState::OFF);
    EXPECT_EQ(1, Mock().deregisterAdapterObserver_);
    EXPECT_EQ(1, Mock().deregisterPeripheral_);
    EXPECT_EQ(1, Mock().deregisterRssi_);

    // 适配器缺失时开关两态都安全跳过注册族
    SwapAdapter(nullptr);
    HostImpl()->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
    HostImpl()->systemStateObserver_->OnSystemStateChange(SleSystemState::OFF);
    EXPECT_EQ(1, Mock().registerAdapterObserver_);
    EXPECT_EQ(1, Mock().deregisterAdapterObserver_);

    // 半关应答只发给发起禁用的调用者, 其他调用者收不到
    SwitchCallerInfo selfCaller;
    selfCaller.fullTokenId = IPCSkeleton::GetCallingFullTokenID();
    selfCaller.callerUid = IPCSkeleton::GetCallingUid();
    HostImpl()->observerImp_->OnDisableResponse(true, selfCaller);
    EXPECT_EQ(1, g_hostObserver->disableResponseCount);

    SwitchCallerInfo alienCaller;
    alienCaller.fullTokenId = C2_ALIEN_TOKEN;
    alienCaller.callerUid = IPCSkeleton::GetCallingUid();
    HostImpl()->observerImp_->OnDisableResponse(true, alienCaller);
    EXPECT_EQ(1, g_hostObserver->disableResponseCount);
}

/**
 * @tc.name: SystemStateReport002
 * @tc.desc: 系统状态回调持有空实现指针时安全返回不崩溃
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, SystemStateReport002, TestSize.Level1)
{
    NearlinkHostServer::impl::SystemStateObserver observer(nullptr);
    observer.OnSystemStateChange(SleSystemState::ON);
    EXPECT_EQ(0, Mock().registerAdapterObserver_);
}

/**
 * @tc.name: PairingOps001
 * @tc.desc: 本机名修改与发起配对按底层结果与传输类型回传
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, PairingOps001, TestSize.Level1)
{
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->StartPair(C2_SLE_TRANSPORT, C2_ADDR));
    EXPECT_EQ(1, Mock().startPair_);

    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->StartCrediblePair(C2_SLE_TRANSPORT, C2_ADDR));
    EXPECT_EQ(2, Mock().startPair_);

    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->StartPair(C2_SLE_TRANSPORT, C2_ADDR));

    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->StartPair(C2_WRONG_TRANSPORT, C2_ADDR));
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->CancelPairing(C2_WRONG_TRANSPORT, C2_ADDR));
    EXPECT_EQ(NL_ERR_INVALID_STATE, NearlinkHostServer::GetInstance()->SetPairingPassCode(C2_WRONG_TRANSPORT,
        C2_ADDR, "654321"));
    EXPECT_EQ(NL_ERR_INVALID_STATE, NearlinkHostServer::GetInstance()->SetPairingConfirmation(C2_WRONG_TRANSPORT,
        C2_ADDR, true));

    SwapAdapter(g_adapter);
    Mock().boolRet = true;
        EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->SetLocalName("c2-name"));
        EXPECT_EQ(1, Mock().setLocalName_);
    
        Mock().boolRet = false;
        EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->SetLocalName("c2-name"));
    
        SwapAdapter(nullptr);
        EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->SetLocalName("c2-name"));
}

/**
 * @tc.name: PairingOps002
 * @tc.desc: 取消配对、移除配对与断开全部 Profile 按底层结果与参数合法性回传
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, PairingOps002, TestSize.Level1)
{
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->CancelPairing(C2_SLE_TRANSPORT, C2_ADDR));
    EXPECT_EQ(1, Mock().cancelPairing_);

    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->CancelPairing(C2_SLE_TRANSPORT, C2_ADDR));

    SwapAdapter(nullptr);
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->CancelPairing(C2_SLE_TRANSPORT, C2_ADDR));

    SwapAdapter(g_adapter);
    Mock().boolRet = true;
    sptr<NearlinkRawAddress> device = new NearlinkRawAddress(C2_ADDR);
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->RemovePair(nullptr));
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->RemovePair(device));
    EXPECT_EQ(1, Mock().removePair_);

    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->DisconnectAllowedProfiles(C2_ADDR));
    EXPECT_EQ(1, Mock().disconnectAll_);
}

/**
 * @tc.name: PairingOps003
 * @tc.desc: 配对确认在拒绝分支走取消配对, 在接受分支走确认, 口令设置按底层结果回传
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, PairingOps003, TestSize.Level1)
{
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->SetPairingConfirmation(C2_SLE_TRANSPORT, C2_ADDR, false));
    EXPECT_EQ(1, Mock().cancelPairing_);
    EXPECT_EQ(0, Mock().setPairConfirm_);

    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->SetPairingConfirmation(C2_SLE_TRANSPORT, C2_ADDR, true));
    EXPECT_EQ(1, Mock().setPairConfirm_);

    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->SetPairingPassCode(C2_SLE_TRANSPORT, C2_ADDR,
        "654321"));
    EXPECT_EQ(1, Mock().setPassCode_);
}

/**
 * @tc.name: DeviceAlias001
 * @tc.desc: 设备注名与设备名读取修改按底层结果与传输类型回传, 服务缺失返回内部错误
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, DeviceAlias001, TestSize.Level1)
{
    std::string alias = "";
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetDeviceAlias(C2_SLE_TRANSPORT, C2_ADDR, alias));

    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->SetDeviceAlias(C2_SLE_TRANSPORT, C2_ADDR, "c2-alias"));
    EXPECT_EQ(1, Mock().setAliasName_);

    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->SetDeviceAlias(C2_SLE_TRANSPORT, C2_ADDR,
        "c2-alias"));

    EXPECT_EQ(NL_ERR_INVALID_STATE, NearlinkHostServer::GetInstance()->SetDeviceAlias(C2_WRONG_TRANSPORT, C2_ADDR,
        "c2-alias"));
    EXPECT_EQ(NL_ERR_INVALID_STATE, NearlinkHostServer::GetInstance()->GetDeviceAlias(C2_WRONG_TRANSPORT, C2_ADDR,
        alias));

    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->GetDeviceName(C2_WRONG_TRANSPORT, C2_ADDR,
        alias));
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetDeviceName(C2_SLE_TRANSPORT, C2_ADDR, alias));
    SwapAdapter(nullptr);
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->GetDeviceName(C2_SLE_TRANSPORT, C2_ADDR,
        alias));
}

/**
 * @tc.name: TransportGuard001
 * @tc.desc: 查询族对非星闪传输类型统一拒绝, 星闪蓝牙地址互查按底层结果回传
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, TransportGuard001, TestSize.Level1)
{
    int32_t pairState = 0;
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->GetPairState(C2_WRONG_TRANSPORT, C2_ADDR,
        pairState));
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->StartCrediblePair(C2_WRONG_TRANSPORT,
        C2_ADDR));
    bool flag = false;
    std::vector<std::string> uuids;
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->IsBondedFromLocal(C2_WRONG_TRANSPORT,
        C2_ADDR, flag));
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->IsAcbConnected(C2_WRONG_TRANSPORT, C2_ADDR,
        flag));
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->IsAcbEncrypted(C2_WRONG_TRANSPORT, C2_ADDR,
        flag));
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->GetDeviceUuids(C2_WRONG_TRANSPORT, C2_ADDR,
        uuids));

        std::string outAddr = "";
        EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetSleAddrByBtAddr(C2_BT_ADDR, outAddr));
        EXPECT_EQ(Mock().addrOut, outAddr);
    
        EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetBtAddrBySleAddr(C2_ADDR, outAddr));
        EXPECT_EQ(Mock().addrOut, outAddr);
    
        Mock().boolRet = false;
        EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->GetSleAddrByBtAddr(C2_BT_ADDR, outAddr));
        EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->GetBtAddrBySleAddr(C2_ADDR, outAddr));
}

/**
 * @tc.name: LinkControl001
 * @tc.desc: 跳频、虚拟设备更新与拒绝策略按参数合法性和底层结果回传
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, LinkControl001, TestSize.Level1)
{
    std::vector<uint8_t> shortFreq = {0x01, 0x02};
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->SetFreqHopping(shortFreq));

    std::vector<uint8_t> freq(SLE_FREQ_HOPPING_LEN, 0x01);
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->SetFreqHopping(freq));
    EXPECT_EQ(1, Mock().freqHopping_);

    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->SetFreqHopping(freq));

    Mock().boolRet = true;
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->UpdateSleVirtualDevice(1, C2_ADDR));
    EXPECT_EQ(1, Mock().updateVirtualDevice_);

    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->UpdateSleVirtualDevice(1, C2_ADDR));

    Mock().boolRet = true;
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->UpdateRefusePolicy(1, 100, 0));
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->UpdateRefusePolicy(1, 100, 1000));
    EXPECT_EQ(1, Mock().updateRefusePolicy_);
    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_PROFILE_PROHIBITED_BY_EDM, NearlinkHostServer::GetInstance()->UpdateRefusePolicy(1, 100, 1000));
}

/**
 * @tc.name: FeatureQuery001
 * @tc.desc: 特性支持、连接存在性与开关三态查询按底层返回值与全局状态填充结果
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, FeatureQuery001, TestSize.Level1)
{
    bool isSupported = false;
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsFeatureSupported(1, isSupported));
    EXPECT_TRUE(isSupported);
    EXPECT_EQ(1, Mock().featureSupported_);

    bool isConnectionExist = false;
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsConnectionExist(isConnectionExist));
    EXPECT_TRUE(isConnectionExist);
    EXPECT_EQ(1, Mock().hasConnected_);

    Mock().boolRet = false;
    isSupported = false;
    isConnectionExist = false;
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsFeatureSupported(1, isSupported));
    EXPECT_FALSE(isSupported);
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsConnectionExist(isConnectionExist));
    EXPECT_FALSE(isConnectionExist);

        SetSleState(SleStateID::STATE_TURN_HALF);
        bool isHalfDisabled = false;
        bool isDisabled = false;
        EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsSleHalfDisabled(isHalfDisabled));
        EXPECT_TRUE(isHalfDisabled);
        EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsSleDisabled(isDisabled));
        EXPECT_FALSE(isDisabled);
    
        SetSleState(SleStateID::STATE_TURN_OFF);
        EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsSleHalfDisabled(isHalfDisabled));
        EXPECT_FALSE(isHalfDisabled);
        EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->IsSleDisabled(isDisabled));
        EXPECT_TRUE(isDisabled);
}

/**
 * @tc.name: FactoryDisable001
 * @tc.desc: 恢复出厂禁用在已处于关态时按无效开关操作收敛为成功
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, FactoryDisable001, TestSize.Level1)
{
    SetSleState(SleStateID::STATE_TURN_OFF);
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->DisableSleForFactoryReset());
}

/**
 * @tc.name: BatteryLevel001
 * @tc.desc: 电量查询先验证观察者注册与调用者身份, 未建连被连接前置条件拦截
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, BatteryLevel001, TestSize.Level1)
{
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));

    NearlinkHostServer::impl::NearlinkBasRemoteInfo alienInfo(C2_ALIEN_TOKEN, false, false, IPCSkeleton::GetCallingUid());
    HostImpl()->remoteBatteryContainer_->DeleteRemoteInfo(g_batteryObserver->AsObject());
    HostImpl()->remoteBatteryContainer_->AddRemoteInfo(g_batteryObserver->AsObject(), alienInfo);
    EXPECT_EQ(NL_ERR_PERMISSION_FAILED, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));

    NearlinkHostServer::impl::NearlinkBasRemoteInfo selfInfo(IPCSkeleton::GetCallingFullTokenID(), false, false,
        IPCSkeleton::GetCallingUid());
    HostImpl()->remoteBatteryContainer_->DeleteRemoteInfo(g_batteryObserver->AsObject());
    HostImpl()->remoteBatteryContainer_->AddRemoteInfo(g_batteryObserver->AsObject(), selfInfo);
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));

        Mock().profileConnState = static_cast<int>(SleConnectState::INVALID_STATE);
        EXPECT_EQ(NL_ERR_CONNECTION_NOT_ESTABLISHED, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));
        // 本用例共三次通过权限门的查询, 各触发一次连接态查询
        EXPECT_EQ(3, Mock().getProfileConnState_);
}

/**
 * @tc.name: BatteryLevel003
 * @tc.desc: 电量查询在途地址去重, 事件到达清除在途后再次查询恢复下发
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, BatteryLevel003, TestSize.Level1)
{
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));
    EXPECT_EQ(1, g_basProfile->getBatteryCount);

    // 地址仍在途时再次查询不重复下发
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));
    EXPECT_EQ(1, g_basProfile->getBatteryCount);

    HostImpl()->deviceBatteryObserverImp_->OnGetBatteryLevelEvent(RawAddress(C2_ADDR), C2_BATTERY_LEVEL);
    EXPECT_EQ(1, g_batteryObserver->batteryEventCount);
    EXPECT_EQ(C2_BATTERY_LEVEL, g_batteryObserver->lastBatteryLevel);
    EXPECT_TRUE(HostImpl()->batteryReqAddrs_.empty());

    // 未处于查询在途标记的观察者不收到电量事件
    NearlinkHostServer::impl::NearlinkBasRemoteInfo idleInfo(IPCSkeleton::GetCallingFullTokenID(), false, false,
        IPCSkeleton::GetCallingUid());
    HostImpl()->remoteBatteryContainer_->DeleteRemoteInfo(g_batteryObserver->AsObject());
    HostImpl()->remoteBatteryContainer_->AddRemoteInfo(g_batteryObserver->AsObject(), idleInfo);
    HostImpl()->deviceBatteryObserverImp_->OnGetBatteryLevelEvent(RawAddress(C2_ADDR), C2_BATTERY_LEVEL);
    EXPECT_EQ(1, g_batteryObserver->batteryEventCount);

    NearlinkHostServer::impl::NearlinkBasRemoteInfo selfInfo(IPCSkeleton::GetCallingFullTokenID(), false, false,
        IPCSkeleton::GetCallingUid());
    HostImpl()->remoteBatteryContainer_->DeleteRemoteInfo(g_batteryObserver->AsObject());
    HostImpl()->remoteBatteryContainer_->AddRemoteInfo(g_batteryObserver->AsObject(), selfInfo);
    // 事件已清除在途地址, 再次查询恢复下发
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));
    EXPECT_EQ(2, g_basProfile->getBatteryCount);
}

/**
 * @tc.name: SvcCmd001
 * @tc.desc: 空参数、未知命令与参数个数不符返回失败, help 与已关态 disable 返回成功
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, SvcCmd001, TestSize.Level1)
{
    int fd = open("/dev/null", O_WRONLY);
    ASSERT_GE(fd, 0);
    std::vector<std::u16string> emptyArgs;
    EXPECT_NE(0, NearlinkHostServer::GetInstance()->OnSvcCmd(fd, emptyArgs));

    std::vector<std::u16string> helpArgs = {Str8ToStr16("help")};
    EXPECT_EQ(0, NearlinkHostServer::GetInstance()->OnSvcCmd(fd, helpArgs));

    std::vector<std::u16string> unknownArgs = {Str8ToStr16("c2-unknown")};
    EXPECT_NE(0, NearlinkHostServer::GetInstance()->OnSvcCmd(fd, unknownArgs));

    std::vector<std::u16string> badEnable = {Str8ToStr16("enable"), Str8ToStr16("extra")};
    EXPECT_NE(0, NearlinkHostServer::GetInstance()->OnSvcCmd(fd, badEnable));
    std::vector<std::u16string> badDisable = {Str8ToStr16("disable"), Str8ToStr16("extra")};
    EXPECT_NE(0, NearlinkHostServer::GetInstance()->OnSvcCmd(fd, badDisable));
    SetSleState(SleStateID::STATE_TURN_OFF);
    std::vector<std::u16string> disableArgs = {Str8ToStr16("disable")};
    EXPECT_EQ(0, NearlinkHostServer::GetInstance()->OnSvcCmd(fd, disableArgs));
    close(fd);
}

/**
 * @tc.name: SleStateGate001
 * @tc.desc: 全关态下前置门禁统一拒绝, 半开态对本机调用方放行可用性类门、仍拦开关类门
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, SleStateGate001, TestSize.Level1)
{
    std::string name = "";
    bool supported = false;
    bool connected = false;
    SetSleState(SleStateID::STATE_TURN_OFF);
    EXPECT_EQ(NL_ERR_SLE_OFF, NearlinkHostServer::GetInstance()->GetDeviceName(C2_SLE_TRANSPORT, C2_ADDR,
        name));
    EXPECT_EQ(NL_ERR_SLE_OFF, NearlinkHostServer::GetInstance()->GetDeviceAlias(C2_SLE_TRANSPORT, C2_ADDR,
        name));
    EXPECT_EQ(NL_ERR_SLE_OFF, NearlinkHostServer::GetInstance()->UpdateSleVirtualDevice(1, C2_ADDR));
    EXPECT_EQ(NL_ERR_SLE_OFF, NearlinkHostServer::GetInstance()->IsFeatureSupported(1, supported));
    EXPECT_EQ(NL_ERR_SLE_OFF, NearlinkHostServer::GetInstance()->GetBatteryLevel(C2_ADDR));
    EXPECT_EQ(NL_ERR_SLE_OFF, NearlinkHostServer::GetInstance()->IsConnectionExist(connected));

    SetSleState(SleStateID::STATE_TURN_HALF);
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetDeviceName(C2_SLE_TRANSPORT, C2_ADDR, name));
    EXPECT_EQ(NL_ERR_SLE_OFF, NearlinkHostServer::GetInstance()->UpdateSleVirtualDevice(1, C2_ADDR));
}

/**
 * @tc.name: ProfileLookup001
 * @tc.desc: 子服务查询命中时返回对应远端对象, 未命中时保持空
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, ProfileLookup001, TestSize.Level1)
{
    sptr<IRemoteObject> remote = nullptr;
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->GetProfile("C2AbsentServer", remote));
    EXPECT_EQ(nullptr, remote.GetRefPtr());
}

/**
 * @tc.name: PeripheralEvent001
 * @tc.desc: 断连原因为空时统一改写为断连失败后上报给外设观察者
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, PeripheralEvent001, TestSize.Level1)
{
    HostImpl()->sleRemoteObserverImp_->OnConnectionStateChanged(RawAddress(C2_ADDR),
        static_cast<int32_t>(SleConnectState::CONNECTED), static_cast<int32_t>(SleConnectState::DISCONNECTED),
        static_cast<int32_t>(SleConnectReason::CONNECT_NONE));
    EXPECT_EQ(1, g_peripheralObserver->connStateCount);
    EXPECT_EQ(static_cast<int32_t>(SleConnectReason::CONNECT_FAIL), g_peripheralObserver->lastConnReason);

    HostImpl()->sleRemoteObserverImp_->OnConnectionStateChanged(RawAddress(C2_ADDR),
        static_cast<int32_t>(SleConnectState::CONNECTED), static_cast<int32_t>(SleConnectState::DISCONNECTED),
        static_cast<int32_t>(SleConnectReason::CONNECT_FAIL));
    EXPECT_EQ(2, g_peripheralObserver->connStateCount);
}

/**
 * @tc.name: PairingReply001
 * @tc.desc: 配对请求应答按传输类型与底层结果回传
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, PairingReply001, TestSize.Level1)
{
    EXPECT_EQ(NL_ERR_INVALID_PARAM, NearlinkHostServer::GetInstance()->PairRequestReply(C2_WRONG_TRANSPORT, C2_ADDR,
        true));
    EXPECT_EQ(NL_NO_ERROR, NearlinkHostServer::GetInstance()->PairRequestReply(C2_SLE_TRANSPORT, C2_ADDR, true));
    EXPECT_EQ(1, Mock().pairRequestReply_);
    Mock().boolRet = false;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, NearlinkHostServer::GetInstance()->PairRequestReply(C2_SLE_TRANSPORT, C2_ADDR,
        false));
}

/**
 * @tc.name: HostServerStart001
 * @tc.desc: 无适配器时启动跳过适配器回调注册, 有适配器时全量注册且重复启动直接返回,
 *           启动后子服务可查询
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHostServerC2Test, HostServerStart001, TestSize.Level1)
{
    NearlinkHostServer *server = NearlinkHostServer::GetInstance();
    server->state_ = ServiceRunningState::STATE_IDLE;
    SwapAdapter(nullptr);
    server->OnStart();
    EXPECT_EQ(0, Mock().registerAdapterObserver_);
    EXPECT_EQ(1, g_basProfile->registerDeviceObserverCount);

    server->state_ = ServiceRunningState::STATE_IDLE;
    SwapAdapter(g_adapter);
    server->OnStart();
    EXPECT_EQ(1, Mock().registerAdapterObserver_);
    EXPECT_EQ(2, g_basProfile->registerDeviceObserverCount);

    server->OnStart();
    EXPECT_EQ(1, Mock().registerAdapterObserver_);
    EXPECT_EQ(2, g_basProfile->registerDeviceObserverCount);

    sptr<IRemoteObject> remote = nullptr;
    EXPECT_EQ(NL_NO_ERROR, server->GetProfile(SLE_ADVERTISER_SERVER, remote));
    EXPECT_NE(nullptr, remote.GetRefPtr());
}
} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
