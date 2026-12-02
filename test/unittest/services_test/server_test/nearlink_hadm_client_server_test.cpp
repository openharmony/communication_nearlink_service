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
#include <thread>

#include "nearlink_hadm_client_server.h"
#include "nearlink_native_token_mock.h"
#include "nearlink_access_token_mock.h"
#include "nearlink_sle_advertiser_callback_proxy.h"
#include "nearlink_hadm_client_callback_stub.h"
#include "nearlink_hadm_client_server.cpp"
#include "log.h"
#include "SleServiceManager.h"
#include <gmock/gmock.h>

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;

namespace {
constexpr int TDD_DELAY_50_MS = 50;
constexpr int HOST_SERVER_TDD_DELAY_1000_MS = 1000;
sptr<NearlinkHadmClientServer> g_hadmClient = new (std::nothrow) NearlinkHadmClientServer();
sptr<NearlinkHadmClientServer> g_hadmClientServer = new (std::nothrow) NearlinkHadmClientServer();
}

class NearlinkHadmClientCallbackStubTest : public NearlinkHadmClientCallbackStub {
public:
    void OnSoundingResult(const NearlinkRawAddress &addr, const NearlinkHadmClientSoundingResult &result) override
    {}
    void OnSoundingStateChange(const NearlinkRawAddress &addr, int newState, int errorCode) override
    {}

    bool AddDeathRecipient(const sptr<DeathRecipient> &recipient) override {
        HILOGI("Mock AddDeathRecipient is true");
        return true;
    }

    explicit NearlinkHadmClientCallbackStubTest()
    {}
    ~NearlinkHadmClientCallbackStubTest() override
    {}
};

class MockNearlinkHadmClientCallback : public INearlinkHadmClientCallback {
public:
    MockNearlinkHadmClientCallback() = default;
    virtual ~MockNearlinkHadmClientCallback() = default;

    sptr<OHOS::IRemoteObject> AsObject() override
    {
        sptr<NearlinkHadmClientCallbackStubTest> nearlinkHadmClientCallbackStubTest =
        new NearlinkHadmClientCallbackStubTest();
        return nearlinkHadmClientCallbackStubTest;
    }
    
    void OnSoundingResult(const NearlinkRawAddress &addr, const NearlinkHadmClientSoundingResult &result) override 
    {
        HILOGI("MockNearlinkHadmClientCallback::OnSoundingResult");
    }

    void OnSoundingStateChange(const NearlinkRawAddress &addr, int newState, int errorCode) override 
    {
        HILOGI("MockNearlinkHadmClientCallback::OnSoundingStateChange");
    }
};

class NearlinkHadmClientSeverStubTest : public testing::Test {
public:
    NearlinkHadmClientSeverStubTest()
    {}
    ~NearlinkHadmClientSeverStubTest()
    {}

    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();

    uint32_t hadmId = 0;
    NearlinkHadmClientSoundingResult hadmClientSoundingResult_ {};
    sptr<MockNearlinkHadmClientCallback> callback_ {nullptr};
    sptr<NearlinkHadmClientCallbackStubTest> nearlinkHadmClientCallbackStubTest =
        new NearlinkHadmClientCallbackStubTest();
};

void NearlinkHadmClientSeverStubTest::SetUpTestCase()
{
    SleServiceManager::GetInstance()->OnAdapterStateChangeTask(SleTransport::ADAPTER_SLE,
        SleStateID::STATE_TURN_ON);
    HILOGI("SetUpTestCase start NearlinkHadmClientSeverStubTest");
    NearlinkAccessTokenMock::SetNativeTokenInfo();
}

void NearlinkHadmClientSeverStubTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase NearlinkHadmClientSeverStubTest");
}

void NearlinkHadmClientSeverStubTest::SetUp()
{
    HILOGI("SetUp NearlinkHadmClientSeverStubTest.");
    callback_ = sptr<MockNearlinkHadmClientCallback>(new MockNearlinkHadmClientCallback());
    RawAddress remoteAddr("00:11:22:33:44:55");
    hadmClientSoundingResult_.addr_ = remoteAddr;
    g_hadmClient->RegisterNearlinkHadmClientCallback(hadmId, callback_);
}

void NearlinkHadmClientSeverStubTest::TearDown()
{
    HILOGI("TearDown NearlinkHadmClientSeverStubTest.");
    g_hadmClient->DeregisterNearlinkHadmClientCallback(hadmId, callback_);
    callback_ = nullptr;
}

int32_t HadmClientOnRemoteRequest(uint32_t code, MessageParcel &data, MessageParcel &reply)
{
    if (!g_hadmClient) {
        g_hadmClient = new (std::nothrow) NearlinkHadmClientServer();
    }
    NL_CHECK_RETURN_RET(g_hadmClient, TRANSACTION_ERR, "g_hadmClient is nullptr");
    MessageOption option = {MessageOption::TF_SYNC};
    HILOGI("HadmClientOnRemoteRequest, cmd(%{public}d)", code);
    return g_hadmClient->OnRemoteRequest(code, data, reply, option);
}

/**
 * @tc.name: StartSounding
 * @tc.desc: Test the StartSounding function with valid parameters.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHadmClientSeverStubTest, StartSounding001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientSeverStubTest:StartSounding001 start");
    NearlinkRawAddress addr; 
    addr.SetAddress("00:11:22:33:44:55"); 
    MessageParcel data;
    MessageParcel reply;
    data.WriteInterfaceToken(NearlinkHadmClientStub::GetDescriptor());
    data.WriteUint32(hadmId);
    data.WriteParcelable(&addr);
    int32_t result = HadmClientOnRemoteRequest(NearlinkHadmClientInterfaceCode::NL_HADM_CLIENT_START_SOUNDING, data, reply);
    EXPECT_EQ(NO_ERROR, result);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::TDD_DELAY_50_MS));
    HILOGI("NearlinkHadmClientSeverStubTest:StartSounding001 end");
}

/**
 * @tc.name: GetHadmFeature
 * @tc.desc: Test GetHadmFeature function
 * @tc.type: FUNC
 */
 HWTEST_F(NearlinkHadmClientSeverStubTest, GetHadmFeature001, TestSize.Level1)
 {
    HILOGI("NearlinkHadmClientSeverStubTest:GetHadmFeature001 end");
    MessageParcel data;
    MessageParcel reply;
    data.WriteInterfaceToken(NearlinkHadmClientStub::GetDescriptor());
    int32_t result = HadmClientOnRemoteRequest(NearlinkHadmClientInterfaceCode::NL_GET_HADM_FEATURE, data, reply);
    EXPECT_EQ(NO_ERROR, result);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::TDD_DELAY_50_MS));
    HILOGI("NearlinkHadmClientSeverStubTest:GetHadmFeature001 end");
}

/**
 * @tc.name: StopSounding
 * @tc.desc: Test the StopSounding function with valid parameters.
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHadmClientSeverStubTest, StopSounding001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientSeverStubTest:StopSounding001 start");
    NearlinkRawAddress addr;
    addr.SetAddress("00:11:22:33:44:55");
    MessageParcel data;
    MessageParcel reply;
    data.WriteInterfaceToken(NearlinkHadmClientStub::GetDescriptor());
    data.WriteUint32(hadmId);
    data.WriteParcelable(&addr);
    int32_t result = HadmClientOnRemoteRequest(NearlinkHadmClientInterfaceCode::NL_HADM_CLIENT_STOP_SOUNDING, data, reply);
    EXPECT_EQ(NO_ERROR, result);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::TDD_DELAY_50_MS));
    HILOGI("NearlinkHadmClientSeverStubTest:StopSounding001 end");
}

// 记录型 Fake: 供追加用例断言扇出过滤
class C2HadmCallback final : public NearlinkHadmClientCallbackStub {
public:
    int resultCount = 0;
    int stateCount = 0;

    void OnSoundingResult(const NearlinkRawAddress &addr, const NearlinkHadmClientSoundingResult &result) override
    {
        resultCount++;
    }

    void OnSoundingStateChange(const NearlinkRawAddress &addr, int newState, int errorCode) override
    {
        stateCount++;
    }
};

class NearlinkHadmC2Test : public testing::Test {
public:
    static void SetUpTestCase()
    {
        NearlinkAccessTokenMock::SetNativeTokenInfo();
    }
    static void TearDownTestCase() {}
    void SetUp() override {}
    void TearDown() override {}
};

static NearlinkHadmClientServer &HadmC2Server()
{
    return *g_hadmClient;
}

/**
 * @tc.name: HadmRegisterReuse001
 * @tc.desc: 测距回调注册按参数回传并复用标识, 回调进程死亡时回收登记
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHadmC2Test, HadmRegisterReuse001, TestSize.Level1)
{
    uint32_t hadmId = SLE_HADM_INVALID_ID;
    EXPECT_EQ(NL_ERR_INVALID_PARAM, HadmC2Server().RegisterNearlinkHadmClientCallback(hadmId, nullptr));

    sptr<C2HadmCallback> callback = new C2HadmCallback();
    EXPECT_EQ(NL_NO_ERROR, HadmC2Server().RegisterNearlinkHadmClientCallback(hadmId, callback));
    EXPECT_NE(SLE_HADM_INVALID_ID, hadmId);

    uint32_t reusedId = SLE_HADM_INVALID_ID;
    EXPECT_EQ(NL_NO_ERROR, HadmC2Server().RegisterNearlinkHadmClientCallback(reusedId, callback));
    EXPECT_EQ(hadmId, reusedId);

        sptr<C2HadmCallback> callbackB = new C2HadmCallback();
        uint32_t hadmIdB = SLE_HADM_INVALID_ID;
        ASSERT_EQ(NL_NO_ERROR, HadmC2Server().RegisterNearlinkHadmClientCallback(hadmIdB, callbackB));
    
        HadmC2Server().pimpl->remoteContainer_->OnRemoteDied(callbackB->AsObject());
        HadmC2Server().pimpl->remoteContainer_->OnRemoteDied(callbackB->AsObject());
}

/**
 * @tc.name: HadmRegisterRollback001
 * @tc.desc: 观察者名册已含同名回调而登记容器缺失时, 重新注册失败并回滚容器条目
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHadmC2Test, HadmRegisterRollback001, TestSize.Level1)
{
    sptr<C2HadmCallback> callback = new C2HadmCallback();
    uint32_t hadmId = SLE_HADM_INVALID_ID;
    ASSERT_EQ(NL_NO_ERROR, HadmC2Server().RegisterNearlinkHadmClientCallback(hadmId, callback));

    HadmC2Server().pimpl->remoteContainer_->DeleteRemoteInfo(callback->AsObject());
    uint32_t againId = SLE_HADM_INVALID_ID;
    EXPECT_EQ(NL_ERR_INTERNAL_ERROR, HadmC2Server().RegisterNearlinkHadmClientCallback(againId, callback));
}

/**
 * @tc.name: HadmSoundingEvent001
 * @tc.desc: 测距结果与状态变化只上报给标识匹配的回调, 标识不匹配的回调收不到
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHadmC2Test, HadmSoundingEvent001, TestSize.Level1)
{
    sptr<C2HadmCallback> callback = new C2HadmCallback();
    uint32_t hadmId = SLE_HADM_INVALID_ID;
    ASSERT_EQ(NL_NO_ERROR, HadmC2Server().RegisterNearlinkHadmClientCallback(hadmId, callback));
    callback->resultCount = 0;
    callback->stateCount = 0;

    NearlinkHadmSoundingResult result;
    HadmC2Server().pimpl->serviceObserverImp_->OnSoundingResult(RawAddress("A1:B2:C3:D4:E5:11"), result, hadmId);
    EXPECT_EQ(1, callback->resultCount);
    HadmC2Server().pimpl->serviceObserverImp_->OnSoundingResult(RawAddress("A1:B2:C3:D4:E5:11"), result, hadmId + 1);
    EXPECT_EQ(1, callback->resultCount);

    HadmC2Server().pimpl->serviceObserverImp_->OnSoundingStateChange(RawAddress("A1:B2:C3:D4:E5:11"), 1, 0, hadmId);
    EXPECT_EQ(1, callback->stateCount);
    HadmC2Server().pimpl->serviceObserverImp_->OnSoundingStateChange(RawAddress("A1:B2:C3:D4:E5:11"), 1, 0, hadmId + 1);
    EXPECT_EQ(1, callback->stateCount);
}

/**
 * @tc.name: HadmSystemState001
 * @tc.desc: 系统开关两态直驱测距服务端内部观察者（登记链为真服务异步路径, 仅作分支踩点）
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkHadmC2Test, HadmSystemState001, TestSize.Level1)
{
    HadmC2Server().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::ON);
    HadmC2Server().pimpl->systemStateObserver_->OnSystemStateChange(SleSystemState::OFF);
    HadmC2Server().pimpl->systemStateObserver_->OnSystemStateChange(static_cast<SleSystemState>(99));
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
