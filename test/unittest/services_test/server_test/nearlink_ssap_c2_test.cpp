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

// 目标: services/server/src/nearlink_ssap_client_server.cpp 与
// nearlink_ssap_server_server.cpp 的 worth 零覆盖分支（应用注册/注销、远端死亡清理、
// 属性读与通知分发）。手法: 本编译单元直接编入两个产品源; profile 服务用受控 Mock
// 经注册表注入, 使 appId 分配与操作结果可编程; 回调用记录型空实现承接注册链。
#include <gtest/gtest.h>

#include <list>
#include <memory>
#include <vector>

#include "nearlink_access_token_mock.h"
#include "nearlink_native_token_mock.h"
#include "log.h"
#include "ssap_client_service.h"
#include "ssap_server_service.h"

#include "nearlink_ssap_client_server.cpp"
#include "nearlink_ssap_server_server.cpp"
#include "server_test_profile_registry.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;

namespace {
constexpr int32_t C2_APP_ID = 7;
constexpr int32_t C2_APP_ID_ALT = 8;
constexpr int32_t C2_ALIEN_PID = 987654;
constexpr uint16_t C2_HANDLE = 5;
constexpr uint8_t C2_TRANSPORT_SLE = static_cast<uint8_t>(SleTransport::ADAPTER_SLE);
} // namespace

// 受控 Mock: ssap 客户端 profile 服务, 继承真服务, 仅覆写被测链依赖的方法为可编程返回
class MockSsapClientProfile : public SsapClientService {
public:
    int registerAppIdRet = C2_APP_ID;
    int deregisterRet = SsapStatus::SSAP_SUCCESS;
    int opRet = SsapStatus::SSAP_SUCCESS;
    int registerCount = 0;
    int deregisterCount = 0;
    int readPropertyCount = 0;
    int readByUuidCount = 0;
    int setNotificationCount = 0;
    int setIndicationCount = 0;
    int disconnectCount = 0;

    void ResetCounters()
    {
        registerCount = 0;
        deregisterCount = 0;
        readPropertyCount = 0;
        readByUuidCount = 0;
        setNotificationCount = 0;
        setIndicationCount = 0;
        disconnectCount = 0;
    }

    int RegisterApplication(const std::shared_ptr<InterfaceSsapClientCallback> &callback, const RawAddress &addr,
        uint8_t transport, uint8_t secureReq) override
    {
        registerCount++;
        return registerAppIdRet;
    }

    int DeregisterApplication(int appId) override
    {
        deregisterCount++;
        return deregisterRet;
    }

    int ReadProperty(int appId, const Property &property) override
    {
        readPropertyCount++;
        return opRet;
    }

    int ReadPropertiesByUuid(int appId, const Uuid &uuid, uint16_t startHandle, uint16_t endHandle) override
    {
        readByUuidCount++;
        return opRet;
    }

    int SetPropertyNotification(int appId, const Property &property, bool enable) override
    {
        setNotificationCount++;
        return opRet;
    }

    int SetPropertyIndication(int appId, const Property &property, bool enable) override
    {
        setIndicationCount++;
        return opRet;
    }

    int Disconnect(int appId) override
    {
        disconnectCount++;
        return opRet;
    }
};

// 受控 Mock: ssap 服务端 profile 服务
class MockSsapServerProfile : public SsapServerService {
public:
    int registerAppIdRet = C2_APP_ID;
    int deregisterRet = SsapStatus::SSAP_SUCCESS;
    int registerCount = 0;
    int deregisterCount = 0;

    int RegisterApplication(const std::shared_ptr<InterfaceSsapServerCallback> &callback) override
    {
        registerCount++;
        return registerAppIdRet;
    }

    int DeregisterApplication(int appId) override
    {
        deregisterCount++;
        return deregisterRet;
    }

    void ResetCounters()
    {
        registerCount = 0;
        deregisterCount = 0;
    }
};

// 空实现客户端回调: 仅承接注册链, 不记录不转发
class FakeSsapClientCallback final : public IRemoteStub<INearlinkSsapClientCallback> {
public:
    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnConnectionStateChanged(int32_t state, int32_t newState) override { }

    void OnServiceChanged(uint16_t handle, const NearlinkUuidParcel &uuid) override { }

    void OnConnectionParameterChanged(int32_t interval, int32_t latency, int32_t timeout, int32_t status) override { }

    void OnPropertyChanged(const NearlinkSsapPropertyParcel &property) override
    {
    }

    void OnEventNotified(const NearlinkSsapEventParcel &event) override { }

    void OnReadProperty(int32_t ret, const NearlinkSsapPropertyParcel &property) override
    {
    }

    void OnCallMethod(int32_t ret, const NearlinkSsapMethodParcel &method) override { }

    void OnReadPropertiesByUuid(int32_t ret, const std::vector<NearlinkSsapPropertyParcel> &properties) override
    {
    }

    void OnWriteProperty(int32_t ret, const NearlinkSsapPropertyParcel &property) override { }

    void OnSetPropertyNotification(int32_t ret, bool enable, const NearlinkSsapPropertyParcel &property) override { }

    void OnSetPropertyIndication(int32_t ret, bool enable, const NearlinkSsapPropertyParcel &property) override { }

    void OnReadDescriptor(int32_t ret, const NearlinkSsapDescriptorParcel &descriptor) override { }

    void OnWriteDescriptor(int32_t ret, const NearlinkSsapDescriptorParcel &descriptor) override { }

    void OnMtuChanged(int32_t state, uint16_t mtu) override { }

    void OnServicesDiscovered(int32_t status) override { }

    void OnServicesDiscoveredByUuid(int32_t status, const Uuid &uuid) override { }

    void OnServicesRediscovered(const std::vector<NearlinkSsapServiceParcel> &services) override { }
};

// 空实现服务端回调
class FakeSsapServerCallback final : public IRemoteStub<INearlinkSsapServerCallback> {
public:
    int OnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        (void)code;
        (void)data;
        (void)reply;
        (void)option;
        return 0;
    }

    void OnMtuChanged(const NearlinkSsapDevice &device, uint16_t mtu) override { }

    void OnAddService(const NearlinkSsapServiceParcel &service, int ret) override { }

    void OnPropertyReadRequest(const NearlinkSsapDevice &device, const NearlinkSsapPropertyParcel &property,
        int ret) override
    {
    }

    void OnDescriptorReadRequest(const NearlinkSsapDevice &device, const NearlinkSsapDescriptorParcel &descriptor,
        int ret) override
    {
    }

    void OnPropertyWriteRequest(const NearlinkSsapDevice &device, const NearlinkSsapPropertyParcel &property,
        int ret) override
    {
    }

    void OnDescriptorWriteRequest(const NearlinkSsapDevice &device, const NearlinkSsapDescriptorParcel &descriptor,
        int ret) override
    {
    }

    void OnNotifyPropertyChanged(const NearlinkSsapDevice &device, const Uuid &uuid, uint16_t handle, int ret) override
    {
    }

    void OnNotifyEventChanged(const NearlinkSsapDevice &device, const Uuid &uuid, uint16_t handle, int ret) override
    {
    }

    void OnConnectionStateChanged(const NearlinkSsapDevice &device, uint8_t state, int reason) override { }
};

namespace {
MockSsapClientProfile *g_clientLatest = nullptr;
MockSsapClientProfile *g_clientProfile = nullptr;
MockSsapServerProfile *g_serverLatest = nullptr;
MockSsapServerProfile *g_serverProfile = nullptr;

void *CreateC2SsapClientProfile()
{
    g_clientLatest = new MockSsapClientProfile();
    return g_clientLatest;
}

void *CreateC2SsapServerProfile()
{
    g_serverLatest = new MockSsapServerProfile();
    return g_serverLatest;
}

// 服务实例由夹具显式创建与释放: 不放函数内静态对象, 避免进程退出阶段
// 静态析构调用已析构的管理器单例
NearlinkSsapClientServer *g_ssapClientServer = nullptr;
NearlinkSsapServerServer *g_ssapServerServer = nullptr;

NearlinkSsapClientServer &ClientServer()
{
    return *g_ssapClientServer;
}

NearlinkSsapServerServer &ServerServer()
{
    return *g_ssapServerServer;
}
} // namespace

class NearlinkSsapC2Test : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};

void NearlinkSsapC2Test::SetUpTestCase()
{
    NearlinkAccessTokenMock::SetNativeTokenInfo();
    SetTestProfileCreator(PROFILE_NAME_SSAP_CLIENT, CreateC2SsapClientProfile);
    SetTestProfileCreator(PROFILE_NAME_SSAP_SERVER, CreateC2SsapServerProfile);
    SetTestSleState(static_cast<int32_t>(SleStateID::STATE_TURN_ON));
    RecreateTestProfileServices();
    g_clientProfile = g_clientLatest;
    g_serverProfile = g_serverLatest;
    g_ssapClientServer = new NearlinkSsapClientServer();
    g_ssapServerServer = new NearlinkSsapServerServer();
}

void NearlinkSsapC2Test::TearDownTestCase()
{
    delete g_ssapClientServer;
    g_ssapClientServer = nullptr;
    delete g_ssapServerServer;
    g_ssapServerServer = nullptr;
    ClearTestProfileServices();
}

void NearlinkSsapC2Test::SetUp()
{
    g_clientProfile = g_clientLatest;
    g_serverProfile = g_serverLatest;
    g_clientProfile->registerAppIdRet = C2_APP_ID;
    g_clientProfile->deregisterRet = SsapStatus::SSAP_SUCCESS;
    g_clientProfile->opRet = SsapStatus::SSAP_SUCCESS;
    g_clientProfile->ResetCounters();
    g_serverProfile->registerAppIdRet = C2_APP_ID;
    g_serverProfile->deregisterRet = SsapStatus::SSAP_SUCCESS;
    g_serverProfile->ResetCounters();
}

void NearlinkSsapC2Test::TearDown()
{
}

/**
 * @tc.name: SsapClientRegister001
 * @tc.desc: 客户端应用注册按服务与分配结果回传, 同一回调重复注册清理过期注册
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapClientRegister001, TestSize.Level1)
{
    sptr<FakeSsapClientCallback> callback = new FakeSsapClientCallback();
    NearlinkRawAddress addr("A1:B2:C3:D4:E5:F6");
    int32_t appId = -1;

    ClearTestProfileServices();
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE,
        appId));
    RecreateTestProfileServices();
    g_clientProfile = g_clientLatest;
    g_serverProfile = g_serverLatest;

    g_clientProfile->registerAppIdRet = -1;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE,
        appId));

    g_clientProfile->registerAppIdRet = C2_APP_ID;
    EXPECT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE, appId));
    EXPECT_EQ(C2_APP_ID, appId);

        sptr<FakeSsapClientCallback> callbackB = new FakeSsapClientCallback();
        NearlinkRawAddress addrB("A1:B2:C3:D4:E5:F7");
        int32_t appIdB = -1;
        EXPECT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callbackB, 0, addrB, C2_TRANSPORT_SLE, appIdB));
    
        g_clientProfile->registerAppIdRet = C2_APP_ID_ALT;
        g_clientProfile->deregisterRet = SsapStatus::SSAP_FAILURE;
        EXPECT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callbackB, 0, addrB, C2_TRANSPORT_SLE, appIdB));
        EXPECT_EQ(C2_APP_ID_ALT, appIdB);
        EXPECT_GE(g_clientProfile->deregisterCount, 1);

    // 新注册分到他人残留的 appId 时先清理过期容器条目
    ClientServer().pimpl->remoteContainer_->DeleteRemoteInfo(callbackB->AsObject());
    sptr<FakeSsapClientCallback> staleHolder = new FakeSsapClientCallback();
    NearlinkRawAddress staleAddr("A1:B2:C3:D4:E5:FC");
    int32_t staleAppId = -1;
    ASSERT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(staleHolder, 0, staleAddr, C2_TRANSPORT_SLE,
        staleAppId));
    int32_t probeAppId = 0;
    EXPECT_TRUE(ClientServer().pimpl->remoteContainer_->GetRegisteredAppId(staleHolder->AsObject(), probeAppId));
    g_clientProfile->registerAppIdRet = staleAppId;
    int32_t reusedAppId = -1;
    EXPECT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE, reusedAppId));
    EXPECT_EQ(staleAppId, reusedAppId);
    EXPECT_FALSE(ClientServer().pimpl->remoteContainer_->GetRegisteredAppId(staleHolder->AsObject(), probeAppId));
}

/**
 * @tc.name: SsapClientDeregister001
 * @tc.desc: 客户端应用注销对未知标识拒绝, 对非本人登记的标识拒绝, 正常注销反注册协议栈
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapClientDeregister001, TestSize.Level1)
{
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ClientServer().DeregisterApplication(C2_APP_ID_ALT + 100));

    sptr<FakeSsapClientCallback> callback = new FakeSsapClientCallback();
    NearlinkRawAddress addr("A1:B2:C3:D4:E5:F8");
    int32_t appId = -1;
    EXPECT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE, appId));

    ClientServer().pimpl->remoteContainer_->DeleteRemoteInfo(callback->AsObject());
    ClientServer().pimpl->remoteContainer_->AddRemoteInfo(callback->AsObject(),
        NearlinkSsapClientServer::impl::SsapClientServerRemoteInfo(C2_ALIEN_PID,
        IPCSkeleton::GetCallingAppUid(), appId));
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ClientServer().DeregisterApplication(appId));

    ClientServer().pimpl->remoteContainer_->DeleteRemoteInfo(callback->AsObject());
    ClientServer().pimpl->remoteContainer_->AddRemoteInfo(callback->AsObject(),
        NearlinkSsapClientServer::impl::SsapClientServerRemoteInfo(IPCSkeleton::GetCallingPid(),
        IPCSkeleton::GetCallingAppUid(), appId));
    EXPECT_EQ(NL_NO_ERROR, ClientServer().DeregisterApplication(appId));
    EXPECT_EQ(1, g_clientProfile->deregisterCount);
}

/**
 * @tc.name: SsapClientDeath001
 * @tc.desc: 客户端回调所在进程死亡时移除登记并反注册协议栈应用
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapClientDeath001, TestSize.Level1)
{
    sptr<FakeSsapClientCallback> callback = new FakeSsapClientCallback();
    NearlinkRawAddress addr("A1:B2:C3:D4:E5:F9");
    int32_t appId = -1;
    EXPECT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE, appId));

    ClientServer().pimpl->remoteContainer_->OnRemoteDied(callback->AsObject());
    EXPECT_EQ(1, g_clientProfile->disconnectCount);
    EXPECT_EQ(1, g_clientProfile->deregisterCount);
}

/**
 * @tc.name: SsapClientRead001
 * @tc.desc: 属性读按句柄有效性分发到单句柄读或按 UUID 批量读
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapClientRead001, TestSize.Level1)
{
    sptr<FakeSsapClientCallback> callback = new FakeSsapClientCallback();
    NearlinkRawAddress addr("A1:B2:C3:D4:E5:FA");
    int32_t appId = -1;
    ASSERT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE, appId));

    NearlinkSsapPropertyParcel property;
    property.handle_ = C2_HANDLE;
    EXPECT_EQ(NL_NO_ERROR, ClientServer().ReadProperty(appId, property));
    EXPECT_EQ(1, g_clientProfile->readPropertyCount);
    EXPECT_EQ(0, g_clientProfile->readByUuidCount);

    NearlinkSsapPropertyParcel uuidProperty;
    uuidProperty.handle_ = static_cast<uint16_t>(INVALID_ENTRY_HANDLE);
    EXPECT_EQ(NL_NO_ERROR, ClientServer().ReadProperty(appId, uuidProperty));
    EXPECT_EQ(1, g_clientProfile->readByUuidCount);

    // 前置门禁在全关态统一拒绝
    SetTestSleState(static_cast<int32_t>(SleStateID::STATE_TURN_OFF));
    EXPECT_EQ(NL_ERR_SLE_OFF, ClientServer().ReadProperty(appId, property));
    SetTestSleState(static_cast<int32_t>(SleStateID::STATE_TURN_ON));
}

/**
 * @tc.name: SsapClientNotify001
 * @tc.desc: 属性通知请求按通知选项分发到通知或指示通道, 失败时返回内部错误
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapClientNotify001, TestSize.Level1)
{
    sptr<FakeSsapClientCallback> callback = new FakeSsapClientCallback();
    NearlinkRawAddress addr("A1:B2:C3:D4:E5:FB");
    int32_t appId = -1;
    ASSERT_EQ(NL_NO_ERROR, ClientServer().RegisterApplication(callback, 0, addr, C2_TRANSPORT_SLE, appId));

    EXPECT_EQ(NL_NO_ERROR, ClientServer().RequestPropertyNotification(appId, C2_HANDLE, true,
        static_cast<uint8_t>(NotifyOption::SSAP_SET_NOTIFY)));
    EXPECT_EQ(1, g_clientProfile->setNotificationCount);

    EXPECT_EQ(NL_NO_ERROR, ClientServer().RequestPropertyNotification(appId, C2_HANDLE, true,
        static_cast<uint8_t>(NotifyOption::SSAP_SET_INDICATE)));
    EXPECT_EQ(1, g_clientProfile->setIndicationCount);

    g_clientProfile->opRet = SsapStatus::SSAP_FAILURE;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ClientServer().RequestPropertyNotification(appId, C2_HANDLE, true,
        static_cast<uint8_t>(NotifyOption::SSAP_SET_NOTIFY)));
}

/**
 * @tc.name: SsapSystemState001
 * @tc.desc: 客户端与服务端的系统状态观察者在实现指针为空时安全返回
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapSystemState001, TestSize.Level1)
{
    NearlinkSsapClientServer::impl::SystemStateObserver clientObserver(nullptr);
    clientObserver.OnSystemStateChange(SleSystemState::ON);
    NearlinkSsapServerServer::impl::SystemStateObserver serverObserver(nullptr);
    serverObserver.OnSystemStateChange(SleSystemState::ON);

    ClientServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
    ServerServer().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
}

/**
 * @tc.name: SsapServerRegister001
 * @tc.desc: 服务端应用注册按分配结果回传并清理过期登记, 注销按登记与协议栈结果回传
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapServerRegister001, TestSize.Level1)
{
    sptr<FakeSsapServerCallback> callback = new FakeSsapServerCallback();
    int32_t appId = -1;

    ClearTestProfileServices();
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ServerServer().RegisterApplication(callback, appId));
    RecreateTestProfileServices();
    g_clientProfile = g_clientLatest;
    g_serverProfile = g_serverLatest;

    g_serverProfile->registerAppIdRet = -1;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ServerServer().RegisterApplication(callback, appId));

    g_serverProfile->registerAppIdRet = C2_APP_ID;
    EXPECT_EQ(NL_NO_ERROR, ServerServer().RegisterApplication(callback, appId));
    EXPECT_EQ(C2_APP_ID, appId);
    g_serverProfile->registerAppIdRet = C2_APP_ID_ALT;
    EXPECT_EQ(NL_NO_ERROR, ServerServer().RegisterApplication(callback, appId));
    EXPECT_EQ(C2_APP_ID_ALT, appId);
    EXPECT_GE(g_serverProfile->deregisterCount, 1);

    EXPECT_EQ(NL_NO_ERROR, ServerServer().DeregisterApplication(C2_APP_ID_ALT + 100));

    sptr<FakeSsapServerCallback> callbackB = new FakeSsapServerCallback();
    int32_t appIdB = -1;
    ASSERT_EQ(NL_NO_ERROR, ServerServer().RegisterApplication(callbackB, appIdB));
    EXPECT_EQ(NL_NO_ERROR, ServerServer().DeregisterApplication(appIdB));

    sptr<FakeSsapServerCallback> callbackC = new FakeSsapServerCallback();
    int32_t appIdC = -1;
    ASSERT_EQ(NL_NO_ERROR, ServerServer().RegisterApplication(callbackC, appIdC));
    g_serverProfile->deregisterRet = SsapStatus::SSAP_FAILURE;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, ServerServer().DeregisterApplication(appIdC));

    // 同一回调复注册: 先清残留 appId 条目, 再对旧 appId 反注册, 失败仅记日志不影响结果
    g_serverProfile->deregisterRet = SsapStatus::SSAP_SUCCESS;
    g_serverProfile->registerAppIdRet = C2_APP_ID;
    sptr<FakeSsapServerCallback> occupier = new FakeSsapServerCallback();
    int32_t occupiedAppId = -1;
    ASSERT_EQ(NL_NO_ERROR, ServerServer().RegisterApplication(occupier, occupiedAppId));
    int deregBase = g_serverProfile->deregisterCount;
    g_serverProfile->registerAppIdRet = C2_APP_ID_ALT;
    g_serverProfile->deregisterRet = SsapStatus::SSAP_FAILURE;
    int32_t reusedAppIdS = -1;
    EXPECT_EQ(NL_NO_ERROR, ServerServer().RegisterApplication(occupier, reusedAppIdS));
    EXPECT_EQ(C2_APP_ID_ALT, reusedAppIdS);
    EXPECT_EQ(deregBase + 1, g_serverProfile->deregisterCount);
    int32_t probeS = 0;
    EXPECT_TRUE(ServerServer().pimpl->remoteContainer_->GetRegisteredAppId(occupier->AsObject(), probeS));
    EXPECT_EQ(C2_APP_ID_ALT, probeS);
}

/**
 * @tc.name: SsapServerDeath001
 * @tc.desc: 服务端回调所在进程死亡时移除登记并反注册协议栈应用
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkSsapC2Test, SsapServerDeath001, TestSize.Level1)
{
    sptr<FakeSsapServerCallback> callback = new FakeSsapServerCallback();
    int32_t appId = -1;
    ASSERT_EQ(NL_NO_ERROR, ServerServer().RegisterApplication(callback, appId));

    ServerServer().pimpl->remoteContainer_->OnRemoteDied(callback->AsObject());
    EXPECT_EQ(1, g_serverProfile->deregisterCount);
}
} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
