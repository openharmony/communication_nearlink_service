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
#include <atomic>
#include <chrono>
#include <thread>

#include "interface_hadm_client_service.h"
#include "nearlink_raw_address.h"
#include "nearlink_hadm_client_server.cpp"
#include "nearlink_hadm_client_service.cpp"
#include "nearlink_hadm_stack_adapter.cpp"

#include "SleInterfaceAdapter.h"
#include "i_verification_strategy.h"
#include "log.h"
#include "mock_nlstk_hadm.h"

#include "SleServiceManager.h"


namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;

namespace {
constexpr int VCP_SERVICE_UT_DELAY_50_MS = 50;
constexpr int VCP_SERVICE_TDD_DELAY_1000_MS = 1000;
}

class MockInterfaceHadmClientServiceCallback : public InterfaceHadmClientServiceCallback {
public:
    MockInterfaceHadmClientServiceCallback() = default;
    virtual ~MockInterfaceHadmClientServiceCallback() = default;

    void OnSoundingResult(const RawAddress &addr, const NearlinkHadmSoundingResult &result, uint32_t hadmId)
    {
        HILOGI("MockInterfaceHadmClientServiceCallback::OnSoundingResult");
        resultReceived = true;
        lastResultAddr = addr.GetAddress();
        lastDutRssi = result.dutRssi_;
        lastResultHadmId = hadmId;
    }
    void OnSoundingStateChange(const RawAddress &addr, int newState, int errorCode, uint32_t hadmId)
    {
        HILOGI("MockInterfaceHadmClientServiceCallback::OnSoundingStateChange");
        stateChangeCount++;
        lastStateAddr = addr.GetAddress();
        lastState = newState;
        lastErrorCode = errorCode;
        lastHadmId = hadmId;
    }

    /* 标量字段跨线程读写（hadm ffrt 线程写、用例线程读），用 atomic 消除数据竞争 */
    std::atomic<int> stateChangeCount{0};
    std::string lastStateAddr = "";
    std::atomic<int> lastState{-1};
    std::atomic<int> lastErrorCode{-1};
    std::atomic<uint32_t> lastHadmId{SLE_HADM_INVALID_ID};
    std::atomic<bool> resultReceived{false};
    std::string lastResultAddr = "";
    std::atomic<int> lastDutRssi{0};
    std::atomic<uint32_t> lastResultHadmId{SLE_HADM_INVALID_ID};
};

// 测距全场景校验放行策略桩：按剧本返回验证结论
class HadmFullScenarioStubStrategy : public IVerificationStrategy {
public:
    explicit HadmFullScenarioStubStrategy(bool result) : result_(result) {}

    bool Check(const VerificationContext &ctx) override
    {
        return result_;
    }
    VerificationType GetType() override
    {
        return VerificationType::HADM_FULL_SCENARIO_CHECK;
    }

    bool result_ = false;
};

class NearlinkHadmClientServeiceTest : public testing::Test {
public:
    NearlinkHadmClientServeiceTest() = default;
    ~NearlinkHadmClientServeiceTest() = default;

    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};

void NearlinkHadmClientServeiceTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase NearlinkHadmClientServeiceTest.");
    SleInterfaceManager::GetInstance()->Start();
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::VCP_SERVICE_TDD_DELAY_1000_MS));
    /* 裸进程启动可能停在栈初始化，按控制器套件先例补建适配器对象，
     * 让异步回调里的适配器守卫放行，业务分支才真正执行 */
    SleServiceManager::GetInstance()->CreateAdapters();
    auto *adapter = SleInterfaceManager::GetInstance()->GetAdapter(SleTransport::ADAPTER_SLE);
    ASSERT_NE(nullptr, adapter);
}

void NearlinkHadmClientServeiceTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase NearlinkHadmClientServeiceTest");
}

void NearlinkHadmClientServeiceTest::SetUp()
{
    HILOGI("SetUp NearlinkHadmClientServeiceTest.");
}

void NearlinkHadmClientServeiceTest::TearDown()
{
    HILOGI("TearDown NearlinkHadmClientServeiceTest.");
}

HWTEST_F(NearlinkHadmClientServeiceTest, RegisterNearlinkHadmClientCallbackTest001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:RegisterNearlinkHadmClientCallbackTest001 start");
    std::shared_ptr<MockInterfaceHadmClientServiceCallback> callback = std::make_shared<MockInterfaceHadmClientServiceCallback>();
    InterfaceHadmClientService::GetInstance().RegisterNearlinkHadmClientCallback(callback);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:RegisterNearlinkHadmClientCallbackTest001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, DeregisterNearlinkHadmClientCallback, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:DeregisterNearlinkHadmClientCallback start");
    InterfaceHadmClientService::GetInstance().DeregisterNearlinkHadmClientCallback();
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:DeregisterNearlinkHadmClientCallback end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, StartSoundingTest001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:StartSoundingTest001 start");
    uint32_t hadmId = 1;
    NearlinkRawAddress addr;
    addr.SetAddress("00:11:22:33:44:55");
    InterfaceHadmClientService::GetInstance().StartSounding(hadmId, addr, 0);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:StartSoundingTest001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, StopSoundingTest001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:StopSoundingTest001 start");
    uint32_t hadmId = 1;
    NearlinkRawAddress addr;
    addr.SetAddress("00:11:22:33:44:55");
    InterfaceHadmClientService::GetInstance().StopSounding(hadmId, addr);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:StopSoundingTest001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, StopSoundingByIdTest001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:StopSoundingByIdTest001 start");
    uint32_t hadmId = 1;
    InterfaceHadmClientService::GetInstance().StopSoundingById(hadmId);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:StopSoundingByIdTest001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, OnSoundingStateChange001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:onSetSoundingEnableDisable001 start");
    NearlinkHadmClientServer hadmClientServer;

    HadmClientService::impl hadmClientServiceImpl;
    HadmClientService::impl::StackAdapterCallback stackAdapterCallback(hadmClientServiceImpl);
    NearlinkHadmStackAdapter nearlinkHadmStackAdapterTest(stackAdapterCallback);

    SLE_Addr_S addrTest;
    addrTest.type = 1;
    addrTest.addr[0] = 0x01;
    addrTest.addr[1] = 0x02;
    addrTest.addr[2] = 0x03;
    addrTest.addr[3] = 0x04;
    addrTest.addr[4] = 0x05;
    addrTest.addr[5] = 0x06;

    NLSTK_Errcode_E errorCode = static_cast<NLSTK_Errcode_E>(HADM_SUCCESS);
    HadmUserOperate_E ctrlTypeTest = static_cast<HadmUserOperate_E>(HADM_SOUNDING_USER_START);
    nearlinkHadmStackAdapterTest.onSetSoundingEnableDisable(&addrTest, ctrlTypeTest, errorCode);
    sleep(2);

    ctrlTypeTest = static_cast<HadmUserOperate_E>(HADM_SOUNDING_USER_STOP);
    hadmClientServiceImpl.restartFlag_ = true;
    nearlinkHadmStackAdapterTest.onSetSoundingEnableDisable(&addrTest, ctrlTypeTest, errorCode);
    sleep(2);

    errorCode = static_cast<NLSTK_Errcode_E>(HADM_FAILURE);
    ctrlTypeTest = static_cast<HadmUserOperate_E>(HADM_SOUNDING_USER_START);
    nearlinkHadmStackAdapterTest.onSetSoundingEnableDisable(&addrTest, ctrlTypeTest, errorCode);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:onSetSoundingEnableDisable001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, onSoundingMeasureStateChange001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:onSoundingMeasureStateChange001 start");
    NearlinkHadmClientServer hadmClientServer;

    HadmClientService::impl hadmClientServiceImpl;
    HadmClientService::impl::StackAdapterCallback stackAdapterCallback(hadmClientServiceImpl);
    NearlinkHadmStackAdapter nearlinkHadmStackAdapterTest(stackAdapterCallback);

    HadmSoundingStateInfo_S stateInfoTest = {0, 0, 1};
    nearlinkHadmStackAdapterTest.onSoundingMeasureStateChange(&stateInfoTest);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:onSoundingMeasureStateChange001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, onReportSoundingIQResult001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:onReportSoundingIQResult001 start");
    NearlinkHadmClientServer hadmClientServer;

    HadmClientService::impl hadmClientServiceImpl;
    HadmClientService::impl::StackAdapterCallback stackAdapterCallback(hadmClientServiceImpl);
    NearlinkHadmStackAdapter nearlinkHadmStackAdapterTest(stackAdapterCallback);

    SLE_Addr_S addrTest;
    addrTest.type = 1;
    addrTest.addr[0] = 0x01;
    addrTest.addr[1] = 0x02;
    addrTest.addr[2] = 0x03;
    addrTest.addr[3] = 0x04;
    addrTest.addr[4] = 0x05;
    addrTest.addr[5] = 0x06;

    HadmReportIqData_S iqDataTest = {111, 222, 333, 444};
    HadmSoundingIqData_S soundingData;
    soundingData.dutRssi = 203;
    soundingData.rtdRssi = 201;
    soundingData.dutTof = 1266;
    soundingData.rtdTof = 1491;
    soundingData.timeStampSn = 390720;
    soundingData.iqChnlNum = 79;
    soundingData.iqData = &iqDataTest;

    nearlinkHadmStackAdapterTest.onReportSoundingIQResult(&addrTest, &soundingData);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:onReportSoundingIQResult001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, OnAcbStateChanged001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:OnAcbStateChanged001 start");
    HadmClientService::impl hadmClientServiceImpl;
    HadmClientService::impl::SleConnectionCallback sleConnectionCallback(hadmClientServiceImpl);
    RawAddress device("00:11:22:33:44:55");
    int state = static_cast<int>(SleConnState::SLE_CONNECTION_STATE_DISCONNECTED);
    int reason = 0x01;
    sleConnectionCallback.OnAcbStateChanged(device, state, reason);
    sleep(2);

    state = static_cast<int>(SleConnState::SLE_CONNECTION_STATE_CONNECTED);
    SleConfig::GetInstance().SetPeerAppearance(device.GetAddress(), DEVICE_CLASS_VEHICLE_LOCK);
    sleConnectionCallback.OnAcbStateChanged(device, state, reason);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:OnAcbStateChanged001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, OnConnectionUpdate001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:OnConnectionUpdate001 start");
    HadmClientService::impl hadmClientServiceImpl;
    HadmClientService::impl::SleConnectionUpdateCallback sleConnectionUpdateCallback(hadmClientServiceImpl);

    uint16_t connHandle = 0x01;
    uint16_t minInterval = 0x0032;
    uint16_t maxInterval = 0x0064;
    uint16_t maxLatency = 0;
    sleConnectionUpdateCallback.OnConnectionUpdate(connHandle, minInterval, maxInterval, maxLatency);
    sleep(2);

    minInterval = 0x321;
    sleConnectionUpdateCallback.OnConnectionUpdate(connHandle, minInterval, maxInterval, maxLatency);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:OnConnectionUpdate001 end");
}

HWTEST_F(NearlinkHadmClientServeiceTest, SaveDutDataAndSaveRtdData001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:SaveDutDataAndSaveRtdData001 start");
    NearlinkHadmSoundingResult nearlinkHadmSoundingResult;
    nearlinkHadmSoundingResult.addr_ = RawAddress("01:02:03:04:05:06");
    nearlinkHadmSoundingResult.dutRssi_ = 203;
    nearlinkHadmSoundingResult.rtdRssi_ = 201;
    nearlinkHadmSoundingResult.dutTof_ = 1266;
    nearlinkHadmSoundingResult.rtdTof_ = 1491;
    nearlinkHadmSoundingResult.localNvOffset_ = 373;
    nearlinkHadmSoundingResult.remoteNvOffset_ = 373;
    nearlinkHadmSoundingResult.timeStampSn_ = 390720;
    nearlinkHadmSoundingResult.localTofOffset_ = 692;
    nearlinkHadmSoundingResult.remoteTofOffset_ = 688;
    nearlinkHadmSoundingResult.dutIData_ = {
        157, 103, 2019, 66, 49, 2030, 6, 45, 85, 1977, 85, 166, 1979, 1940, 2047, 112, 1978, 1854, 177, 28, 254, 275, 2037, 1715, 257, 1934, 1722, 1950, 111, 166, 0, 13, 1922, 119, 29, 1938, 84, 6, 20, 2046, 1980, 106, 2007, 1930, 1962, 2044, 0, 1921, 2009, 85, 161, 1977, 90, 1901, 123, 62, 1822, 83, 116, 162, 1984, 112, 2047, 12, 1965, 109, 63, 1965, 1940, 2036, 27, 1966, 1969, 67, 124, 6, 88, 1983, 0
    };
    nearlinkHadmSoundingResult.rtdIData_ = {
        1913, 1940, 1993, 14, 2025, 40, 28, 4, 2006, 94, 127, 122, 1945, 54, 0, 89, 135, 146, 1920, 70, 2030, 1952, 1852, 1772, 307, 273, 183, 128, 2038, 1985, 0, 113, 1971, 23, 2010, 1972, 72, 46, 2032, 2029, 1989, 76, 59, 15, 2007, 1965, 0, 82, 39, 2025, 1968, 117, 122, 1962, 35, 26, 1962, 118, 1916, 1930, 70, 40, 0, 1989, 1974, 74, 62, 45, 17, 2028, 2004, 60, 61, 46, 24, 2041, 29, 1998, 0
    };
    nearlinkHadmSoundingResult.dutQData_ = {
        61, 1955, 1955, 29, 2006, 43, 48, 41, 1, 106, 131, 2025, 165, 1917, 2047, 1901, 1868, 1995, 1903, 252, 152, 1891, 1712, 1888, 1779, 1707, 2044, 244, 180, 8, 0, 145, 1991, 1996, 1919, 1968, 1991, 1987, 31, 2024, 1988, 1968, 1912, 2030, 68, 115, 2047, 39, 129, 116, 2034, 154, 132, 4, 1925, 196, 2041, 1851, 142, 2032, 151, 135, 0, 1910, 1974, 2039, 1937, 1943, 39, 82, 52, 2018, 87, 111, 2016, 1932, 37, 49, 0
    };
    nearlinkHadmSoundingResult.rtdQData_ = {
        2014, 1997, 1982, 62, 44, 2035, 25, 50, 53, 2007, 2038, 35, 1961, 116, 0, 1942, 1995, 33, 1931, 178, 217, 222, 172, 94, 30, 81, 179, 178, 160, 118, 0, 27, 1970, 99, 97, 75, 2011, 6, 2021, 2, 2008, 71, 90, 91, 72, 38, 0, 59, 93, 106, 92, 1998, 0, 1981, 129, 1890, 155, 1942, 36, 2014, 101, 121, 0, 83, 30, 24, 67, 80, 79, 62, 17, 30, 66, 88, 92, 87, 1982, 37, 0
    };
    HadmClientService::GetInstance().SaveDutData(nearlinkHadmSoundingResult);
    HadmClientService::GetInstance().SaveRtdData(nearlinkHadmSoundingResult);
    sleep(2);
    HILOGI("NearlinkHadmClientServeiceTest:SaveDutDataAndSaveRtdData001 end");
}

/**
 * @tc.number: AllocHadmIdAndRemoveHadmId001
 * @tc.name: 测距号码池分配与回收
 * @tc.desc: 校验号码池按序分配、耗尽后返回非法值、回收后可复用
 */
HWTEST_F(NearlinkHadmClientServeiceTest, AllocHadmIdAndRemoveHadmId001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:AllocHadmIdAndRemoveHadmId001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    service.hadmIds_.clear();
    for (uint32_t expectId = 1; expectId <= SLE_HADM_REGISTER_MAX_NUM; expectId++) {
        EXPECT_EQ(expectId, service.AllocHadmId());
    }
    EXPECT_EQ(SLE_HADM_INVALID_ID, service.AllocHadmId());
    service.RemoveHadmId(SLE_HADM_REGISTER_MAX_NUM);
    EXPECT_EQ(SLE_HADM_REGISTER_MAX_NUM, service.AllocHadmId());
    service.hadmIds_.clear();
    HILOGI("NearlinkHadmClientServeiceTest:AllocHadmIdAndRemoveHadmId001 end");
}

/**
 * @tc.number: GetUserPriority001
 * @tc.name: 测距调用方优先级白名单查询
 * @tc.desc: 白名单内调用方获得高优先级，白名单外调用方无优先级
 */
HWTEST_F(NearlinkHadmClientServeiceTest, GetUserPriority001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:GetUserPriority001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    std::pair<bool, bool> priority = service.GetUserPriority(
        std::make_pair(CALLER_NAME_FINDNETWORK, CALLER_UID_FINDNETWORK));
    EXPECT_TRUE(priority.first);
    EXPECT_TRUE(priority.second);
    priority = service.GetUserPriority(std::make_pair("native_process", 0));
    EXPECT_FALSE(priority.first);
    EXPECT_FALSE(priority.second);
    HILOGI("NearlinkHadmClientServeiceTest:GetUserPriority001 end");
}

/**
 * @tc.number: CheckLowLatencyConnection001
 * @tc.name: 低时延连接存在性判定
 * @tc.desc: 连接间隔表为空时无低时延业务，写入后判定为存在
 */
HWTEST_F(NearlinkHadmClientServeiceTest, CheckLowLatencyConnection001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:CheckLowLatencyConnection001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    service.pimpl->connectionInterval_.Clear();
    EXPECT_TRUE(service.CheckLowLatencyConnection());
    service.pimpl->connectionInterval_.EnsureInsert("00:11:22:33:44:55", 0x0032);
    EXPECT_FALSE(service.CheckLowLatencyConnection());
    service.pimpl->connectionInterval_.Clear();
    HILOGI("NearlinkHadmClientServeiceTest:CheckLowLatencyConnection001 end");
}

/**
 * @tc.number: CheckCarkeyState001
 * @tc.name: 车钥匙在连检查
 * @tc.desc: 单测环境适配器未注册，守卫路径直接返回无车钥匙占用
 */
HWTEST_F(NearlinkHadmClientServeiceTest, CheckCarkeyState001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:CheckCarkeyState001 start");
    EXPECT_TRUE(HadmClientService::GetInstance().CheckCarkeyState());
    HILOGI("NearlinkHadmClientServeiceTest:CheckCarkeyState001 end");
}

/**
 * @tc.number: StartSoundingVerificationRejected001
 * @tc.name: 未注册校验策略时启动测距被拒
 * @tc.desc: 全场景校验未配置时启动测距被拒绝，上层收到不支持全场景的原因码
 */
HWTEST_F(NearlinkHadmClientServeiceTest, StartSoundingVerificationRejected001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:StartSoundingVerificationRejected001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    auto callback = std::make_shared<MockInterfaceHadmClientServiceCallback>();
    service.RegisterNearlinkHadmClientCallback(callback);
    NearlinkVerificationManager::GetInstance().ClearStrategies();
    service.pimpl->connectionInterval_.Clear();
    NearlinkRawAddress addr;
    addr.SetAddress("00:11:22:33:44:55");
    service.StartSounding(1, addr, 0);
    sleep(2);
    EXPECT_EQ(1, callback->stateChangeCount);
    EXPECT_EQ(static_cast<int>(HadmStateChangeReason::FULL_SCENARIO_UNSUPPORTED), callback->lastErrorCode);
    EXPECT_EQ(1U, callback->lastHadmId);
    EXPECT_STREQ("00:11:22:33:44:55", callback->lastStateAddr.c_str());
    service.pimpl->connectionInterval_.Clear();
    HILOGI("NearlinkHadmClientServeiceTest:StartSoundingVerificationRejected001 end");
}

/**
 * @tc.number: StartSoundingLowLatencyRejected001
 * @tc.name: 低时延业务存在时启动测距被拒
 * @tc.desc: 校验放行且存在低时延连接、调用方无优先级时，启动测距被拒并上报高占空比原因码
 */
HWTEST_F(NearlinkHadmClientServeiceTest, StartSoundingLowLatencyRejected001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:StartSoundingLowLatencyRejected001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    auto callback = std::make_shared<MockInterfaceHadmClientServiceCallback>();
    service.RegisterNearlinkHadmClientCallback(callback);
    auto strategy = std::make_shared<HadmFullScenarioStubStrategy>(true);
    NearlinkVerificationManager::GetInstance().RegisterStrategy(strategy);
    service.pimpl->connectionInterval_.EnsureInsert("00:11:22:33:44:55", 0x0032);
    NearlinkRawAddress addr;
    addr.SetAddress("00:11:22:33:44:55");
    service.StartSounding(2, addr, 0);
    sleep(2);
    EXPECT_EQ(1, callback->stateChangeCount);
    EXPECT_EQ(static_cast<int>(HadmStateChangeReason::HIGH_DUTY_CYCLE), callback->lastErrorCode);
    EXPECT_EQ(2U, callback->lastHadmId);
    NearlinkVerificationManager::GetInstance().ClearStrategies();
    service.pimpl->connectionInterval_.Clear();
    HILOGI("NearlinkHadmClientServeiceTest:StartSoundingLowLatencyRejected001 end");
}

/**
 * @tc.number: StopSoundingByIdMatchAndMismatch001
 * @tc.name: 按号码停止测距的匹配分支
 * @tc.desc: 号码与当前任务匹配时下发停止，不匹配时不动作（分支覆盖）
 */
HWTEST_F(NearlinkHadmClientServeiceTest, StopSoundingByIdMatchAndMismatch001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:StopSoundingByIdMatchAndMismatch001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    service.pimpl->currentTask_ = std::make_pair(7, RawAddress("00:11:22:33:44:55"));
    service.StopSoundingById(7);
    service.StopSoundingById(8);
    sleep(2);
    service.pimpl->currentTask_ =
        std::make_pair(SLE_HADM_INVALID_ID, RawAddress(INVALID_MAC_ADDRESS));
    HILOGI("NearlinkHadmClientServeiceTest:StopSoundingByIdMatchAndMismatch001 end");
}

/**
 * @tc.number: ReportHadmSoundingState001
 * @tc.name: 测距状态上报分发
 * @tc.desc: 注册回调后状态逐字段送达上层；回调失效后上报安全空跑
 */
HWTEST_F(NearlinkHadmClientServeiceTest, ReportHadmSoundingState001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:ReportHadmSoundingState001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    {
        auto callback = std::make_shared<MockInterfaceHadmClientServiceCallback>();
        service.RegisterNearlinkHadmClientCallback(callback);
        sleep(2);
        RawAddress addr("00:11:22:33:44:55");
        service.ReportHadmSoundingState(addr, 3, 42, 9);
        EXPECT_EQ(1, callback->stateChangeCount);
        EXPECT_EQ(3, callback->lastState);
        EXPECT_EQ(42, callback->lastErrorCode);
        EXPECT_EQ(9U, callback->lastHadmId);
        EXPECT_STREQ("00:11:22:33:44:55", callback->lastStateAddr.c_str());
    }
    sleep(2);
    RawAddress addr("00:11:22:33:44:55");
    service.ReportHadmSoundingState(addr, 3, 42, 9);
    HILOGI("NearlinkHadmClientServeiceTest:ReportHadmSoundingState001 end");
}

/**
 * @tc.number: ReportSoundingIQResult001
 * @tc.name: 测距结果上报分发
 * @tc.desc: 注册回调后测量结果携带当前任务号码逐字段送达上层
 */
HWTEST_F(NearlinkHadmClientServeiceTest, ReportSoundingIQResult001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:ReportSoundingIQResult001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    auto callback = std::make_shared<MockInterfaceHadmClientServiceCallback>();
    service.RegisterNearlinkHadmClientCallback(callback);
    sleep(2);
    service.pimpl->currentTask_ = std::make_pair(5, RawAddress("00:11:22:33:44:55"));
    NearlinkHadmSoundingResult result;
    result.addr_ = RawAddress("00:11:22:33:44:55");
    result.dutRssi_ = 100;
    result.rtdRssi_ = 90;
    service.ReportSoundingIQResult(result.addr_, result);
    EXPECT_TRUE(callback->resultReceived);
    EXPECT_EQ(5U, callback->lastResultHadmId);
    EXPECT_EQ(100, callback->lastDutRssi);
    EXPECT_STREQ("00:11:22:33:44:55", callback->lastResultAddr.c_str());
    service.pimpl->currentTask_ =
        std::make_pair(SLE_HADM_INVALID_ID, RawAddress(INVALID_MAC_ADDRESS));
    HILOGI("NearlinkHadmClientServeiceTest:ReportSoundingIQResult001 end");
}

/**
 * @tc.number: GetHadmFeature001
 * @tc.name: 测距能力上报与本端特性联动
 * @tc.desc: 本端特性写入测距位后上报支持发起测距，特性清零后上报不支持
 */
HWTEST_F(NearlinkHadmClientServeiceTest, GetHadmFeature001, TestSize.Level1)
{
    HILOGI("NearlinkHadmClientServeiceTest:GetHadmFeature001 start");
    HadmClientService &service = HadmClientService::GetInstance();
    NLSTK_CfgdbLocalFeatures_S feature = { 0, { 0 } };
    feature.feats[NEARLINK_FEATURE_INDEX_8] |= NEARLINK_FEATURE_RANGE;
    SleFeature::GetInstance().SetLocalFeature(&feature);
    EXPECT_EQ(static_cast<uint8_t>(HadmSupportCapability::SUPPORT_G_INITIATOR), service.GetHadmFeature());
    NLSTK_CfgdbLocalFeatures_S reset = { 0, { 0 } };
    SleFeature::GetInstance().SetLocalFeature(&reset);
    EXPECT_EQ(static_cast<uint8_t>(HadmSupportCapability::NOT_SUPPORT), service.GetHadmFeature());
    HILOGI("NearlinkHadmClientServeiceTest:GetHadmFeature001 end");
}


namespace {
/* 轮询等待测距线程闭包落地，避免固定睡眠带来的慢与随机 */
template <typename Pred>
bool WaitForHadmBranch(Pred pred)
{
    for (int waited = 0; waited < 200; waited++) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

/* 让当前测试调用方进入白名单，模拟可抢占的查找网络业务 */
void GrantCurrentCallerPriority()
{
    HadmClientService::GetInstance().pimpl->allowList_.EnsureInsert(
        std::make_pair(NearLinkPermissionManager::GetCallingName(), IPCSkeleton::GetCallingAppUid()), {true, true});
}

void RevokeCurrentCallerPriority()
{
    HadmClientService::GetInstance().pimpl->allowList_.Erase(
        std::make_pair(NearLinkPermissionManager::GetCallingName(), IPCSkeleton::GetCallingAppUid()));
}
} // namespace

HWTEST_F(NearlinkHadmClientServeiceTest, OnAcbStateChangedMutationTest_001, TestSize.Level1)
{
    HadmClientService &service = HadmClientService::GetInstance();
    HadmClientService::impl::SleConnectionCallback callback(*service.pimpl);
    RawAddress device("11:22:33:44:55:66");
    service.pimpl->connectionInterval_.Clear();
    service.pimpl->connectionInterval_.EnsureInsert(device.GetAddress(), 0x0032);
    callback.OnAcbStateChanged(device, static_cast<int>(SleConnState::SLE_CONNECTION_STATE_DISCONNECTED), 0);
    EXPECT_TRUE(WaitForHadmBranch([&service]() {
        return service.pimpl->connectionInterval_.Size() == 0;
    }));

    /* 已连接且外观为车钥匙：走车钥匙打断上报；其它外观不进该分支 */
    SleConfig::GetInstance().SetPeerAppearance(device.GetAddress(), DEVICE_CLASS_VEHICLE_LOCK);
    callback.OnAcbStateChanged(device, static_cast<int>(SleConnState::SLE_CONNECTION_STATE_CONNECTED), 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    SleConfig::GetInstance().SetPeerAppearance(device.GetAddress(), 0);
    callback.OnAcbStateChanged(device, static_cast<int>(SleConnState::SLE_CONNECTION_STATE_CONNECTED), 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    SUCCEED();
}

HWTEST_F(NearlinkHadmClientServeiceTest, OnConnectionUpdateMutationTest_001, TestSize.Level1)
{
    HadmClientService &service = HadmClientService::GetInstance();
    HadmClientService::impl::SleConnectionUpdateCallback callback(*service.pimpl);
    service.pimpl->connectionInterval_.Clear();

    /* 低占空比：登记连接间隔 */
    callback.OnConnectionUpdate(0x0102, 0x0010, 0x0020, 0);
    EXPECT_TRUE(WaitForHadmBranch([&service]() {
        return service.pimpl->connectionInterval_.Size() == 1;
    }));

    /* 高占空比且已登记：删除记录 */
    callback.OnConnectionUpdate(0x0102, 0x0320, 0x0400, 0);
    EXPECT_TRUE(WaitForHadmBranch([&service]() {
        return service.pimpl->connectionInterval_.Size() == 0;
    }));

    /* 高占空比但未登记：删除分支的未命中臂 */
    callback.OnConnectionUpdate(0x0103, 0x0500, 0x0600, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(service.pimpl->connectionInterval_.Size(), 0);
}

HWTEST_F(NearlinkHadmClientServeiceTest, StartSoundingOccupancyMatrixTest_001, TestSize.Level1)
{
    HadmClientService &service = HadmClientService::GetInstance();
    auto callback = std::make_shared<MockInterfaceHadmClientServiceCallback>();
    service.callback_ = callback;
    service.pimpl->currentTask_ = std::make_pair(SLE_HADM_INVALID_ID, RawAddress(INVALID_MAC_ADDRESS));
    service.pimpl->connectionInterval_.Clear();
    MockNlstkHadmResetInjection();
    auto strategy = std::make_shared<HadmFullScenarioStubStrategy>(true);
    NearlinkVerificationManager::GetInstance().RegisterStrategy(strategy);
    RawAddress device("11:22:33:44:55:66");

    /* 低时延连接占用：拒绝并上报高占空比原因 */
    service.pimpl->connectionInterval_.EnsureInsert(device.GetAddress(), 0x0010);
    service.StartSounding(11, device, 0);
    EXPECT_TRUE(WaitForHadmBranch([&callback]() {
        return callback->stateChangeCount == 1;
    }));
    EXPECT_EQ(callback->lastErrorCode, static_cast<int>(HadmStateChangeReason::HIGH_DUTY_CYCLE));
    service.pimpl->connectionInterval_.Clear();

    /* 低时延连接占用但调用方有抢占优先级：不拒高占空比，直接下发启动 */
    service.pimpl->connectionInterval_.EnsureInsert(device.GetAddress(), 0x0010);
    GrantCurrentCallerPriority();
    MockNlstkHadmSetSoundingAddrCount(0);
    uint32_t granted = MockNlstkHadmGetStartCalls();
    service.StartSounding(12, device, 0);
    EXPECT_TRUE(WaitForHadmBranch([granted]() {
        return MockNlstkHadmGetStartCalls() == granted + 1;
    }));
    EXPECT_EQ(callback->stateChangeCount.load(), 1);
    EXPECT_EQ(service.pimpl->currentTask_.first, 12U);
    service.pimpl->currentTask_ = std::make_pair(SLE_HADM_INVALID_ID, RawAddress(INVALID_MAC_ADDRESS));
    RevokeCurrentCallerPriority();
    service.pimpl->connectionInterval_.Clear();

    /* 其它任务占用测距且无抢占优先级：任务忙 */
    MockNlstkHadmSetSoundingAddrCount(1);
    service.StartSounding(13, device, 0);
    EXPECT_TRUE(WaitForHadmBranch([&callback]() {
        return callback->stateChangeCount.load() == 2;
    }));
    EXPECT_EQ(callback->lastErrorCode, static_cast<int>(HadmStateChangeReason::TASK_BUSY));

    /* 有抢占优先级：停当前任务并登记重启任务 */
    GrantCurrentCallerPriority();
    service.StartSounding(14, device, 0);
    EXPECT_TRUE(WaitForHadmBranch([&service]() {
        return service.pimpl->restartFlag_ && service.pimpl->restartTask_.first == 14U;
    }));
    EXPECT_TRUE(service.pimpl->restartFlag_);
    EXPECT_EQ(service.pimpl->restartTask_.first, 14U);
    RevokeCurrentCallerPriority();
    service.pimpl->restartFlag_ = false;
    service.pimpl->restartTask_ = std::make_pair(SLE_HADM_INVALID_ID, RawAddress(INVALID_MAC_ADDRESS));

    /* 无占用：正常下发启动 */
    MockNlstkHadmSetSoundingAddrCount(0);
    uint32_t before = MockNlstkHadmGetStartCalls();
    service.StartSounding(15, device, 0);
    EXPECT_TRUE(WaitForHadmBranch([before]() {
        return MockNlstkHadmGetStartCalls() == before + 1;
    }));
    EXPECT_EQ(service.pimpl->currentTask_.first, 15U);
    NearlinkVerificationManager::GetInstance().ClearStrategies();
    service.callback_.reset();
    service.pimpl->currentTask_ = std::make_pair(SLE_HADM_INVALID_ID, RawAddress(INVALID_MAC_ADDRESS));
    MockNlstkHadmResetInjection();
}

HWTEST_F(NearlinkHadmClientServeiceTest, StackAdapterSoundingResultMatrixTest_001, TestSize.Level1)
{
    HadmClientService &service = HadmClientService::GetInstance();
    NearlinkHadmStackAdapter &adapter = service.pimpl->stackAdapter_;
    RawAddress device("11:22:33:44:55:66");
    MockNlstkHadmResetInjection();

    EXPECT_EQ(adapter.StartSounding(device, "test", 0), HADM_SUCCESS);
    EXPECT_EQ(MockNlstkHadmGetStartCalls(), 1U);
    MockNlstkHadmSetSoundingStartResult(false);
    EXPECT_EQ(adapter.StartSounding(device, "test", 0), HADM_FAILURE);

    EXPECT_EQ(adapter.StopSounding(device, "test"), HADM_SUCCESS);
    EXPECT_EQ(MockNlstkHadmGetStopCalls(), 1U);
    MockNlstkHadmSetSoundingStopResult(false);
    EXPECT_EQ(adapter.StopSounding(device, "test"), HADM_FAILURE);
    MockNlstkHadmResetInjection();
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
