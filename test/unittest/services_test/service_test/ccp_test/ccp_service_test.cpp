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
#include <algorithm>
#include <cstring>
#include <memory>
#include "ThreadUtil.h"
#include "ProfileServiceManager.cpp"
#include "CcpService.h"
#include "CcpSystemInterface.h"
#include "CcpDefines.h"
#include "mock_ccs_record.h"
#include "securec.h"
#include "log.h"

/* 测试桩 mock_nlstk_ccp_ccs_server.cpp 提供的上报记录查询 */
int MockCcpGetCallTerminationReportCount();
int MockCcpGetLastCallInOutFlag();
void MockCcpClearCallTerminationRecords();
void MockCcpClearCallInOutReports();

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;
using namespace OHOS::Telephony;

namespace {
/* 清场时遍历的蜂窝 callId 上界，用例内使用的 callId 均不得超过该值 */
constexpr int32_t CCP_SERVICE_UT_CALL_ID_CLEAR_MAX = 8;
/* 蜂窝路取值：不依赖 call_manager 里其它枚举项的具体数值，只保证不等于 TYPE_VOIP */
constexpr int32_t CCP_SERVICE_UT_CALL_TYPE_NOT_VOIP = static_cast<int32_t>(CallType::TYPE_VOIP) + 1;

Telephony::CallAttributeInfo MakeCallInfo(int32_t callId, Telephony::TelCallState state,
    Telephony::CallDirection direction = Telephony::CallDirection::CALL_DIRECTION_OUT,
    const std::string &number = "", const std::string &contactName = "")
{
    Telephony::CallAttributeInfo info{};
    info.callId = callId;
    info.callState = state;
    info.callDirection = direction;
    size_t copyLen = std::min(number.size(), sizeof(info.accountNumber) - 1);
    if (copyLen > 0 && strncpy_s(info.accountNumber, sizeof(info.accountNumber), number.c_str(), copyLen) != EOK) {
        HILOGE("copy number fail");
    }
    copyLen = std::min(contactName.size(), sizeof(info.contactName) - 1);
    if (copyLen > 0 && strncpy_s(info.contactName, sizeof(info.contactName), contactName.c_str(), copyLen) != EOK) {
        HILOGE("copy contactName fail");
    }
    return info;
}

/* 铺底：造出一路蜂窝通话映射（callId>0），使单路明细入口的挂断在表校验得以放行 */
void SetupPhoneCallMapping(CcpService *ccpService, int32_t callId)
{
    std::vector<Telephony::CallAttributeInfo> callInfoVec;
    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = callId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DIALING;
    callInfoVec.push_back(callAttributeInfo);
    ccpService->ProcessCallStateInfo(callInfoVec);
}

/* 清场：把上界以内的蜂窝 callId 逐条以 DISCONNECTED 归还映射，用例可直接断言回收结果 */
void ClearPhoneCallMappings(CcpService *ccpService)
{
    for (int32_t callId = 1; callId <= CCP_SERVICE_UT_CALL_ID_CLEAR_MAX; callId++) {
        CallAttributeInfo callAttributeInfo{};
        callAttributeInfo.callId = callId;
        callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
        ccpService->HandleCallDetailChange(callAttributeInfo.callId,
            static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    }
}
}

class CcpServiceTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();

private:
    std::unique_ptr<CcpService> service_;
};

void CcpServiceTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase CcpServiceTest start");
    // CCP service tests own their service; vendor stack startup is an integration dependency.
    HILOGI("SetUpTestCase CcpServiceTest end");
}

void CcpServiceTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase CcpServiceTest");
}

void CcpServiceTest::SetUp()
{
    HILOGI("SetUp CcpServiceTest.");
    // CCP tasks execute synchronously in the test thread; no sleep is needed after calls.
    ThreadUtil::GetInstance().threadStateMap_.EnsureInsert(
        THREAD_ID_CCP, ThreadUtil::ThreadState::NOT_SWITCH_THREAD);
    service_ = std::make_unique<CcpService>();
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_CCP, service_.get());
    ASSERT_EQ(service_.get(), CcpService::GetService());
}

void CcpServiceTest::TearDown()
{
    HILOGI("TearDown CcpServiceTest.");
    ProfileServiceManager::GetInstance().pimpl->startedProfiles_.SetProfile(
        SleTransport::ADAPTER_SLE, PROFILE_NAME_CCP, nullptr);
    service_.reset();
    ThreadUtil::GetInstance().InitThreadStateMap();
}

/**
 * @tc.number: GetService001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, GetService001, TestSize.Level1)
{
    HILOGI("GetService001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    HILOGI("GetService001 end");
}

/**
 * @tc.number: Disable001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, Disable001, TestSize.Level1)
{
    HILOGI("Disable001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    /* 预置一路蜂窝映射：Disable 必须把通话缓存清空 */
    SetupPhoneCallMapping(ccpService, 1);
    ASSERT_TRUE(ccpService->HasPhoneCallId());

    ccpService->Disable();
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());

    /* 重复 Disable 幂等 */
    ccpService->Disable();
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("Disable001 end");
}

/**
 * @tc.number: Enable001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, Enable001, TestSize.Level1)
{
    HILOGI("Enable001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    ccpService->Enable();
    /* Enable 只起协议栈实例，不得凭空产生通话映射 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());

    /* 重复 Enable 幂等 */
    ccpService->Enable();
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("Enable001 end");
}

/**
 * @tc.number: HandleAnswer001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, HandleAnswer001, TestSize.Level1)
{
    HILOGI("HandleAnswer001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int32_t instanceId = 0;
    uint32_t requestId = 0;
    uint8_t callId = 0;

    MockCcsResetRecord();
    ccpService->HandleAnswer(*device, instanceId, requestId, callId);
    /* 无论电话服务是否可用，入口都必须向协议栈回送处理结果 */
    EXPECT_EQ(MockCcsGetRecord().callControlResultCount, static_cast<uint32_t>(1));
    HILOGI("HandleAnswer001 end");
}

/**
 * @tc.number: HandleHangUp001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, HandleHangUp001, TestSize.Level1)
{
    HILOGI("HandleHangUp001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int32_t instanceId = 0;
    uint32_t requestId = 0;
    uint8_t callId = 0;

    ccpService->HandleHangUp(*device, instanceId, requestId, callId);

    instanceId = 1;
    requestId = 1;
    callId = 1;
    ccpService->HandleHangUp(*device, instanceId, requestId, callId);
    /* 空表时挂断入口被在表守卫拦截，不得凭空建映射 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("HandleHangUp001 end");
}

/**
 * @tc.number: HandleAuthorize001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, HandleAuthorize001, TestSize.Level1)
{
    HILOGI("HandleAuthorize001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    int32_t instanceId = 0;
    uint32_t requestId = 0;
    int32_t property = 0;
    MockCcsResetRecord();
    ccpService->HandleAuthorize(instanceId, requestId, property);
    /* 默认授权：必须向协议栈回送授权结果 */
    EXPECT_EQ(MockCcsGetRecord().authorizeResultCount, static_cast<uint32_t>(1));
    HILOGI("HandleAuthorize001 end");
}

/**
 * @tc.number: HandlePhoneStateChange001
 * @tc.name:
 * @tc.desc: -1/IDLE 全量刷新：入口回查 GetCurrentCallList 空列表也同步给对端，且不得新建 callId 映射（不污染 VoIP 判定）
 */
HWTEST_F(CcpServiceTest, HandlePhoneStateChange001, TestSize.Level1)
{
    HILOGI("HandlePhoneStateChange001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    ASSERT_FALSE(ccpService->HasVoipCallId());

    /* 无特定通话时传 INVALID_CCP_VOIP_ID/IDLE：入口内部回查 GetCurrentCallList 做全量同步，空列表也要同步给对端 */
    ccpService->HandlePhoneStateChange(
        INVALID_CCP_VOIP_ID, static_cast<int32_t>(Telephony::TelCallState::CALL_STATUS_IDLE), "");
    /* 全量刷新不做 callId 入表，绝不能新增 VoIP 映射 */
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("HandlePhoneStateChange001 end");
}

/**
 * @tc.number: HandlePhoneStateChange002
 * @tc.name:
 * @tc.desc: 状态回调携带有效 callId + DISCONNECTED：列表反查不到该路也经事件兜底完成挂断，映射被清理
 */
HWTEST_F(CcpServiceTest, HandlePhoneStateChange002, TestSize.Level1)
{
    HILOGI("HandlePhoneStateChange002 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 6;
    ClearPhoneCallMappings(ccpService);
    ASSERT_FALSE(ccpService->HasPhoneCallId());
    SetupPhoneCallMapping(ccpService, callId);
    ASSERT_TRUE(ccpService->HasPhoneCallId());

    /* 铺底路径不产生挂断上报，清空桩记录后本轮断言才有意义 */
    MockCcpClearCallTerminationRecords();
    EXPECT_EQ(0, MockCcpGetCallTerminationReportCount());

    /* 挂断瞬间全量列表已不含该路（单测环境 GetCurrentCallList 为空），入口必须用事件携带字段兜底完成挂断 */
    ccpService->HandlePhoneStateChange(
        callId, static_cast<int32_t>(Telephony::TelCallState::CALL_STATUS_DISCONNECTED), "10086");
    /* 挂断生效：该路 callId 映射被清理 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    /* 终止事件已上报且只上报一次（桩记录的是协议栈侧通话标识，不与蜂窝 callId 同值） */
    EXPECT_EQ(1, MockCcpGetCallTerminationReportCount());
    HILOGI("HandlePhoneStateChange002 end");
}

/**
 * @tc.number: OnCallStateChangeDisconnectingIgnored001
 * @tc.name:
 * @tc.desc: 状态回调携带 DISCONNECTING：挂断中间态在入口拦截，不下发全量状态、不入表、不上报终止
 */
HWTEST_F(CcpServiceTest, OnCallStateChangeDisconnectingIgnored001, TestSize.Level1)
{
    HILOGI("OnCallStateChangeDisconnectingIgnored001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    ASSERT_FALSE(ccpService->HasPhoneCallId());
    MockCcsResetRecord();

    CcpSystemInterface::CallManagerCallbackImpl callback;
    int32_t ret = callback.OnCallStateChange(1, 0, 0,
        static_cast<int32_t>(Telephony::TelCallState::CALL_STATUS_DISCONNECTING), "10086");
    EXPECT_EQ(static_cast<int32_t>(NL_NO_ERROR), ret);

    /* 拦截生效：既不下发通话状态，也不产生终止事件，更不会把该路写入映射 */
    EXPECT_EQ(static_cast<uint32_t>(0), MockCcsGetRecord().callStateUpdateCount);
    EXPECT_EQ(static_cast<uint32_t>(0), MockCcsGetRecord().terminateUpdateCount);
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("OnCallStateChangeDisconnectingIgnored001 end");
}

/**
 * @tc.number: OnCallStateChangeDisconnectedProcessed001
 * @tc.name:
 * @tc.desc: 拦截 DISCONNECTING 不得误伤 DISCONNECTED：6 仍清空状态、上报终止并回收映射
 */
HWTEST_F(CcpServiceTest, OnCallStateChangeDisconnectedProcessed001, TestSize.Level1)
{
    HILOGI("OnCallStateChangeDisconnectedProcessed001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 7;
    ClearPhoneCallMappings(ccpService);
    ASSERT_FALSE(ccpService->HasPhoneCallId());
    SetupPhoneCallMapping(ccpService, callId);
    ASSERT_TRUE(ccpService->HasPhoneCallId());
    MockCcsResetRecord();

    CcpSystemInterface::CallManagerCallbackImpl callback;
    int32_t ret = callback.OnCallStateChange(callId, 0, 0,
        static_cast<int32_t>(Telephony::TelCallState::CALL_STATUS_DISCONNECTED), "10086");
    EXPECT_EQ(static_cast<int32_t>(NL_NO_ERROR), ret);

    /* 6 正常生效：全量状态下发 callCount=0，终止事件只上报一次，映射被回收 */
    EXPECT_EQ(static_cast<uint32_t>(1), MockCcsGetRecord().callStateUpdateCount);
    EXPECT_EQ(static_cast<uint32_t>(0), MockCcsGetRecord().lastCallCount);
    EXPECT_EQ(static_cast<uint32_t>(1), MockCcsGetRecord().terminateUpdateCount);
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("OnCallStateChangeDisconnectedProcessed001 end");
}

/**
 * @tc.number: HandleCallDetailChange001
 * @tc.name:
 * @tc.desc: 单路明细入口按状态分流：非挂断只更新明细保留映射，DISCONNECTED 回收映射，UNKNOWN 走默认分支
 */
HWTEST_F(CcpServiceTest, HandleCallDetailChange001, TestSize.Level1)
{
    HILOGI("HandleCallDetailChange001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 1;
    /* 每个用例独占服务实例，喂入前必须是干净态 */
    ASSERT_FALSE(ccpService->HasPhoneCallId());
    ASSERT_FALSE(ccpService->HasVoipCallId());
    /* 非挂断首报不要求在表，但挂断依赖在表记录：先用全量入口铺底 */
    SetupPhoneCallMapping(ccpService, callId);
    ASSERT_TRUE(ccpService->HasPhoneCallId());

    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = callId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DIALING;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    callAttributeInfo.callState = TelCallState::CALL_STATUS_INCOMING;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    callAttributeInfo.callState = TelCallState::CALL_STATUS_WAITING;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* 非挂断状态只更新明细，映射不得误清 */
    EXPECT_TRUE(ccpService->HasPhoneCallId());
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* 挂断明细生效：该路映射被回收 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    callAttributeInfo.callState = TelCallState::CALL_STATUS_UNKNOWN;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* UNKNOWN 走默认分支，不得新建任何映射 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("HandleCallDetailChange001 end");
}

/**
 * @tc.number: HandleCallDetailChange002
 * @tc.name:
 * @tc.desc: 单路明细入口 callId 为 -1（no specific call）时由入口守卫拦截：DIALING 不得分配 index 入表，DISCONNECTED 不得污染映射
 */
HWTEST_F(CcpServiceTest, HandleCallDetailChange002, TestSize.Level1)
{
    HILOGI("HandleCallDetailChange002 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    /* 每个用例独占服务实例，喂入前必须是干净态 */
    ASSERT_FALSE(ccpService->HasPhoneCallId());
    ASSERT_FALSE(ccpService->HasVoipCallId());
    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = INVALID_CCP_VOIP_ID;
    callAttributeInfo.callType = static_cast<CallType>(CCP_SERVICE_UT_CALL_TYPE_NOT_VOIP);
    /* 旧实现会经 GetIndexForCall 给 -1 分配 index 入表，造成 VoIP 判定假阳性 */
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DIALING;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());
    /* 挂断冗余保护同样不得新增映射 */
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("HandleCallDetailChange002 end");
}

/**
 * @tc.number: HandleCallDetailChange003
 * @tc.name:
 * @tc.desc: 守卫放行后 callId 为 -1（no specific call）仍被拦截，不得污染映射
 */
HWTEST_F(CcpServiceTest, HandleCallDetailChange003, TestSize.Level1)
{
    HILOGI("HandleCallDetailChange003 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 3;
    ClearPhoneCallMappings(ccpService);
    SetupPhoneCallMapping(ccpService, callId);
    ASSERT_TRUE(ccpService->HasPhoneCallId());

    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = INVALID_CCP_VOIP_ID;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    callAttributeInfo.callType = static_cast<CallType>(CCP_SERVICE_UT_CALL_TYPE_NOT_VOIP);
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* -1 仅表示无特定通话：既不能清掉在册的蜂窝映射，也不能自己入表 */
    EXPECT_TRUE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());

    ClearPhoneCallMappings(ccpService);
    HILOGI("HandleCallDetailChange003 end");
}

/**
 * @tc.number: FilterCallAttributeInfo001
 * @tc.name:
 * @tc.desc: 列表反查不到该路但事件携带号码：走回填 accountNumber 兜底分支，DIALING 推断为主叫上报并正常建映射
 */
HWTEST_F(CcpServiceTest, FilterCallAttributeInfo001, TestSize.Level1)
{
    HILOGI("FilterCallAttributeInfo001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 6;
    ClearPhoneCallMappings(ccpService);
    ASSERT_FALSE(ccpService->HasPhoneCallId());

    /* 列表为空（反查不到该路），事件携带号码：走"反查不到时用事件号码兜底"分支 */
    MockCcsResetRecord();
    MockCcpClearCallInOutReports();
    ccpService->HandleCallDetailChange(callId,
        static_cast<int32_t>(TelCallState::CALL_STATUS_DIALING), "10086", {});
    /* 兜底后 callId/状态完整下发到呼入呼出链路，按 callId 建映射 */
    EXPECT_TRUE(ccpService->HasPhoneCallId());
    /* 兜底号码拼入用户信息（tel:前缀+号码），且本路只产生一次呼入呼出上报 */
    EXPECT_EQ(MockCcsGetRecord().inOutUpdateCount, static_cast<uint32_t>(1));
    EXPECT_EQ(MockCcsGetRecord().lastInOutUserInfoLen, static_cast<uint32_t>(strlen("tel:10086")));
    /* 方向推断：反查不到时 DIALING 必须按主叫（呼出）上报，callFlag bit0 置 1 */
    int32_t callInOutFlag = MockCcpGetLastCallInOutFlag();
    ASSERT_NE(-1, callInOutFlag);
    EXPECT_EQ(1, callInOutFlag & 0x01);

    /* 收尾：挂断该路并回收映射 */
    ccpService->HandleCallDetailChange(callId,
        static_cast<int32_t>(TelCallState::CALL_STATUS_DISCONNECTED), "", {});
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("FilterCallAttributeInfo001 end");
}

/**
 * @tc.number: FilterCallAttributeInfo002
 * @tc.name:
 * @tc.desc: 列表反查不到该路且号码为空：走提前返回分支，INCOMING 推断为呼入上报且不影响呼入呼出链路
 */
HWTEST_F(CcpServiceTest, FilterCallAttributeInfo002, TestSize.Level1)
{
    HILOGI("FilterCallAttributeInfo002 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 6;
    ClearPhoneCallMappings(ccpService);
    ASSERT_FALSE(ccpService->HasPhoneCallId());

    /* 列表为空且号码为空：matched=false 且 number.empty()，直接返回仅含 callId/状态的兜底对象 */
    MockCcpClearCallInOutReports();
    ccpService->HandleCallDetailChange(callId,
        static_cast<int32_t>(TelCallState::CALL_STATUS_INCOMING), "", {});
    /* 缺省明细不影响 callId 下发，呼入呼出链路照常建映射 */
    EXPECT_TRUE(ccpService->HasPhoneCallId());
    /* 方向推断：反查不到时 INCOMING 必须按呼入上报，callFlag bit0 保持 0 */
    int32_t callInOutFlag = MockCcpGetLastCallInOutFlag();
    ASSERT_NE(-1, callInOutFlag);
    EXPECT_EQ(0, callInOutFlag & 0x01);

    /* 收尾：挂断该路并回收映射 */
    ccpService->HandleCallDetailChange(callId,
        static_cast<int32_t>(TelCallState::CALL_STATUS_DISCONNECTED), "", {});
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("FilterCallAttributeInfo002 end");
}

/**
 * @tc.number: ProcessCallInOutInfo001
 * @tc.name:
 * @tc.desc: 非 DISCONNECTED 状态只更新明细，映射不得误清；结尾自行清场
 */
HWTEST_F(CcpServiceTest, ProcessCallInOutInfo001, TestSize.Level1)
{
    HILOGI("ProcessCallInOutInfo001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 2;
    ClearPhoneCallMappings(ccpService);
    SetupPhoneCallMapping(ccpService, callId);
    ASSERT_TRUE(ccpService->HasPhoneCallId());

    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = callId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_INCOMING;
    callAttributeInfo.callType = static_cast<CallType>(CCP_SERVICE_UT_CALL_TYPE_NOT_VOIP);
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* 非挂断状态只更新明细，不得提前清映射 */
    EXPECT_TRUE(ccpService->HasPhoneCallId());

    /* 挂断明细生效：该路映射必须被回收 */
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("ProcessCallInOutInfo001 end");
}

/**
 * @tc.number: ProcessCallTerminateInfo001
 * @tc.name:
 * @tc.desc: 存在蜂窝映射时挂断分支放行，DISCONNECTED 清理该 callId 映射
 */
HWTEST_F(CcpServiceTest, ProcessCallTerminateInfo001, TestSize.Level1)
{
    HILOGI("ProcessCallTerminateInfo001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 1;
    ClearPhoneCallMappings(ccpService);
    ASSERT_FALSE(ccpService->HasPhoneCallId());
    SetupPhoneCallMapping(ccpService, callId);
    ASSERT_TRUE(ccpService->HasPhoneCallId());

    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = callId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    callAttributeInfo.callType = static_cast<CallType>(CCP_SERVICE_UT_CALL_TYPE_NOT_VOIP);
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* 挂断明细生效：该路 callId 映射被清理 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("ProcessCallTerminateInfo001 end");
}

/**
 * @tc.number: ProcessCallTerminateInfo002
 * @tc.name:
 * @tc.desc: 在表的 VoIP callId（自造 VoIP，voipId=-2）挂断经单路明细入口清理
 */
HWTEST_F(CcpServiceTest, ProcessCallTerminateInfo002, TestSize.Level1)
{
    HILOGI("ProcessCallTerminateInfo002 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);

    constexpr int32_t voipId = NEARLINK_CCP_VOIP_MAX - 1;
    ClearPhoneCallMappings(ccpService);
    /* CCP 任务在测试线程内联执行，HandleVoipStart 返回即可取基线 */
    ccpService->HandleVoipStart(*device);
    ASSERT_TRUE(ccpService->HasVoipCallId());
    ASSERT_FALSE(ccpService->HasPhoneCallId());

    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = voipId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    callAttributeInfo.callType = CallType::TYPE_VOIP;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* 在表的 VoIP callId 同样经受在表守卫，挂断后映射被清理 */
    EXPECT_FALSE(ccpService->HasVoipCallId());

    /* 收尾：显式停止自造 VoIP，验证 stop 入口能把映射清干净 */
    ccpService->HandleVoipStop(*device);
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("ProcessCallTerminateInfo002 end");
}

/**
 * @tc.number: ProcessCallTerminateInfo003
 * @tc.name:
 * @tc.desc: callType 不参与挂断判定：TYPE_VOIP 挂断与 ProcessCallTerminateInfo001 同行为，映射被清理
 */
HWTEST_F(CcpServiceTest, ProcessCallTerminateInfo003, TestSize.Level1)
{
    HILOGI("ProcessCallTerminateInfo003 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 7;
    ClearPhoneCallMappings(ccpService);
    SetupPhoneCallMapping(ccpService, callId);
    ASSERT_TRUE(ccpService->HasPhoneCallId());

    /* 002 的对照组：状态、callId 均相同，只把 callType 换成 TYPE_VOIP */
    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = callId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    callAttributeInfo.callType = CallType::TYPE_VOIP;
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* callType 不参与挂断判定，映射与 002 一样被清理 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());

    /* 把剩余 callId 一并归还，确认清场后回到空表 */
    ClearPhoneCallMappings(ccpService);
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("ProcessCallTerminateInfo003 end");
}

/**
 * @tc.number: ProcessCallTerminateInfo004
 * @tc.name:
 * @tc.desc: 无蜂窝映射时守卫拦截，任何状态都不得新建映射（ccp 自造场景排除）
 */
HWTEST_F(CcpServiceTest, ProcessCallTerminateInfo004, TestSize.Level1)
{
    HILOGI("ProcessCallTerminateInfo004 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 5;
    ClearPhoneCallMappings(ccpService);
    ASSERT_FALSE(ccpService->HasPhoneCallId());

    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = callId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_DISCONNECTED;
    callAttributeInfo.callType = static_cast<CallType>(CCP_SERVICE_UT_CALL_TYPE_NOT_VOIP);
    ccpService->HandleCallDetailChange(callAttributeInfo.callId,
        static_cast<int32_t>(callAttributeInfo.callState), "", { callAttributeInfo });
    /* 无在表蜂窝通话时直接返回：不得反手分配 index 并写入映射 */
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("ProcessCallTerminateInfo004 end");
}

/**
 * @tc.number: HasPhoneCallId001
 * @tc.name:
 * @tc.desc: 蜂窝标识判定：空表为 false，存在 callId>0 映射为 true，清场后回到 false
 */
HWTEST_F(CcpServiceTest, HasPhoneCallId001, TestSize.Level1)
{
    HILOGI("HasPhoneCallId001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);

    constexpr int32_t callId = 4;
    ClearPhoneCallMappings(ccpService);
    EXPECT_FALSE(ccpService->HasPhoneCallId());

    SetupPhoneCallMapping(ccpService, callId);
    EXPECT_TRUE(ccpService->HasPhoneCallId());

    ClearPhoneCallMappings(ccpService);
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    /* 仅负数 key（自造 VoIP）不算蜂窝路，该分支由 ProcessCallTerminateInfo002 覆盖 */
    HILOGI("HasPhoneCallId001 end");
}

/**
 * @tc.number: HandleVoipStart001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, HandleVoipStart001, TestSize.Level1)
{
    HILOGI("HandleVoipStart001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);

    ccpService->HandleVoipStart(*device);
    EXPECT_TRUE(ccpService->HasVoipCallId());

    /* 重复启动幂等：仍只登记同一路自造 VoIP */
    ccpService->HandleVoipStart(*device);
    EXPECT_TRUE(ccpService->HasVoipCallId());
    /* 收尾：显式停止，验证 stop 入口能把映射清干净 */
    ccpService->HandleVoipStop(*device);
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("HandleVoipStart001 end");
}

/**
 * @tc.number: HandleVoipStop001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, HandleVoipStop001, TestSize.Level1)
{
    HILOGI("HandleVoipStop001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);

    /* 先起一路自造 VoIP：否则 currentVoipCallId_ 为无效值，stop 入口首句即返回、清理分支零覆盖 */
    ccpService->HandleVoipStart(*device);
    ASSERT_TRUE(ccpService->HasVoipCallId());

    ccpService->HandleVoipStop(*device);
    EXPECT_FALSE(ccpService->HasVoipCallId());

    /* 重复停止必须幂等：无在途 VoIP 时再停一次不得产生新映射 */
    ccpService->HandleVoipStop(*device);
    EXPECT_FALSE(ccpService->HasVoipCallId());
    HILOGI("HandleVoipStop001 end");
}

/**
 * @tc.number: TryResumeCurrentCalls001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, TryResumeCurrentCalls001, TestSize.Level1)
{
    HILOGI("TryResumeCurrentCalls001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    ccpService->TryResumeCurrentCalls();
    HILOGI("TryResumeCurrentCalls001 end");
}

/**
 * @tc.number: NotifyAudioDeviceAction001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, NotifyAudioDeviceAction001, TestSize.Level1)
{
    HILOGI("NotifyAudioDeviceAction001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    std::string addr = "00:11:22:33:44:55";
    std::shared_ptr<RawAddress> device = std::make_shared<RawAddress>(addr);
    int action = 0;
    ccpService->NotifyAudioDeviceAction(*device, action);
    HILOGI("NotifyAudioDeviceAction001 end");
}

/**
 * @tc.number: ProcessCallStateInfo001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(CcpServiceTest, ProcessCallStateInfo001, TestSize.Level1)
{
    HILOGI("ProcessCallStateInfo001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    /* 蜂窝 callId 必须为正：喂 0 会在映射表留下 HasPhoneCallId/HasVoipCallId 都清不到的 key=0 条目 */
    constexpr int32_t callId = 1;
    std::vector<Telephony::CallAttributeInfo> callInfoVec;
    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callId = callId;
    callAttributeInfo.callState = TelCallState::CALL_STATUS_INCOMING;
    callInfoVec.push_back(callAttributeInfo);

    ccpService->ProcessCallStateInfo(callInfoVec);
    EXPECT_TRUE(ccpService->HasPhoneCallId());

    /* 挂断后映射必须回收：结尾清场同时作为回收断言 */
    ClearPhoneCallMappings(ccpService);
    EXPECT_FALSE(ccpService->HasPhoneCallId());
    HILOGI("ProcessCallStateInfo001 end");
}

/**
 * @tc.number: ProcessAccountInfo001
 * @tc.name:
 * @tc.desc: 号码为空时仍写入协议前缀，别名保持为空，返回成功
 */
HWTEST_F(CcpServiceTest, ProcessAccountInfo001, TestSize.Level1)
{
    HILOGI("ProcessAccountInfo001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    std::shared_ptr<CallInOutInfoProp> prop = std::make_shared<CallInOutInfoProp>();
    prop->callId = 1;
    prop->callFlag = 0;
    CallAttributeInfo callAttributeInfo{};
    callAttributeInfo.callState = TelCallState::CALL_STATUS_INCOMING;
    EXPECT_TRUE(ccpService->ProcessAccountInfo(prop, callAttributeInfo));
    /* 号码为空：userInfo 只保留协议前缀，userAlias 不写入 */
    EXPECT_STREQ(CCP_SUPPORT_PROTOCOLS, prop->userInfo);
    EXPECT_STREQ("", prop->userAlias);
    HILOGI("ProcessAccountInfo001 end");
}

/**
 * @tc.number: NotifyAudioDeviceActionViaProfileAsc_001
 * @tc.name: NotifyAudioDeviceAction via ProfileASC interface
 * @tc.desc: Test NotifyAudioDeviceAction uses ProfileASC from profile manager, should not crash
 */
HWTEST_F(CcpServiceTest, NotifyAudioDeviceActionViaProfileAsc_001, TestSize.Level1)
{
    HILOGI("NotifyAudioDeviceActionViaProfileAsc_001 start");
    CcpService* ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    RawAddress devAddr("11:22:33:44:55:66");
    ccpService->NotifyAudioDeviceAction(devAddr, 1);
    HILOGI("NotifyAudioDeviceActionViaProfileAsc_001 end");
}

/**
 * @tc.number: CcpCallIdAllocation001
 * @tc.name: Test call id allocation and reuse.
 * @tc.desc: FUNC
 */
HWTEST_F(CcpServiceTest, CcpCallIdAllocation001, TestSize.Level1)
{
    // 同一蜂窝通话反复上报复用同一本地标识；新通话分配下一个标识
    CcpService *ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    MockCcsResetRecord();

    std::vector<Telephony::CallAttributeInfo> vec1 = { MakeCallInfo(2, TelCallState::CALL_STATUS_DIALING) };
    ccpService->HandleCallDetailChange(2, static_cast<int32_t>(TelCallState::CALL_STATUS_DIALING), "", vec1);
    uint8_t firstId = MockCcsGetRecord().lastInOutCallId;
    EXPECT_GE(firstId, NEARLINK_CCP_ID_MIN);
    EXPECT_EQ(MockCcsGetRecord().inOutUpdateCount, static_cast<uint32_t>(1));

    std::vector<Telephony::CallAttributeInfo> vecIncoming = {
        MakeCallInfo(2, TelCallState::CALL_STATUS_INCOMING, Telephony::CallDirection::CALL_DIRECTION_IN)
    };
    ccpService->HandleCallDetailChange(2, static_cast<int32_t>(TelCallState::CALL_STATUS_INCOMING),
        "", vecIncoming);
    EXPECT_EQ(MockCcsGetRecord().inOutUpdateCount, static_cast<uint32_t>(2));
    EXPECT_EQ(MockCcsGetRecord().lastInOutCallId, firstId);

    std::vector<Telephony::CallAttributeInfo> vec2 = { MakeCallInfo(3, TelCallState::CALL_STATUS_DIALING) };
    ccpService->HandleCallDetailChange(3, static_cast<int32_t>(TelCallState::CALL_STATUS_DIALING), "", vec2);
    EXPECT_EQ(MockCcsGetRecord().inOutUpdateCount, static_cast<uint32_t>(3));
    EXPECT_NE(MockCcsGetRecord().lastInOutCallId, firstId);

    ClearPhoneCallMappings(ccpService);
}

/**
 * @tc.number: CcpCallFlagDirectionAndPrivacy001
 * @tc.name: Test call flag bits by direction and number privacy.
 * @tc.desc: FUNC
 */
HWTEST_F(CcpServiceTest, CcpCallFlagDirectionAndPrivacy001, TestSize.Level1)
{
    // 呼出置方向位；呼入无号码置网络隐藏位且不携带用户信息；呼入带号码带全量信息
    CcpService *ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    MockCcsResetRecord();

    std::vector<Telephony::CallAttributeInfo> outVec = {
        MakeCallInfo(2, TelCallState::CALL_STATUS_DIALING, Telephony::CallDirection::CALL_DIRECTION_OUT,
            "10086", "ContactA")
    };
    ccpService->HandleCallDetailChange(2, static_cast<int32_t>(TelCallState::CALL_STATUS_DIALING), "", outVec);
    MockCcsRecord record = MockCcsGetRecord();
    EXPECT_NE(record.lastInOutCallFlag & 0x01, 0);
    EXPECT_EQ(record.lastInOutUserInfoLen, static_cast<uint32_t>(strlen("tel:10086")));
    EXPECT_EQ(record.lastInOutUserAliasLen, static_cast<uint32_t>(strlen("ContactA")));

    std::vector<Telephony::CallAttributeInfo> hiddenVec = {
        MakeCallInfo(3, TelCallState::CALL_STATUS_INCOMING, Telephony::CallDirection::CALL_DIRECTION_IN)
    };
    ccpService->HandleCallDetailChange(3, static_cast<int32_t>(TelCallState::CALL_STATUS_INCOMING), "", hiddenVec);
    record = MockCcsGetRecord();
    EXPECT_EQ(record.lastInOutCallFlag & 0x01, 0);
    EXPECT_NE(record.lastInOutCallFlag & 0x02, 0);
    EXPECT_EQ(record.lastInOutUserInfoLen, static_cast<uint32_t>(0));

    std::vector<Telephony::CallAttributeInfo> shownVec = {
        MakeCallInfo(4, TelCallState::CALL_STATUS_INCOMING, Telephony::CallDirection::CALL_DIRECTION_IN,
            "10010", "ContactB")
    };
    ccpService->HandleCallDetailChange(4, static_cast<int32_t>(TelCallState::CALL_STATUS_INCOMING), "", shownVec);
    record = MockCcsGetRecord();
    EXPECT_EQ(record.lastInOutCallFlag & 0x02, 0);
    EXPECT_EQ(record.lastInOutUserInfoLen, static_cast<uint32_t>(strlen("tel:10010")));

    ClearPhoneCallMappings(ccpService);
}

/**
 * @tc.number: CcpProcessCallStateSkipAndVoipGuard001
 * @tc.name: Test state list skips unsupported state and voip guard.
 * @tc.desc: FUNC
 */
HWTEST_F(CcpServiceTest, CcpProcessCallStateSkipAndVoipGuard001, TestSize.Level1)
{
    // 挂断态不在映射表内被跳过；VoIP 通话中空列表不更新通话状态
    CcpService *ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    MockCcsResetRecord();

    std::vector<Telephony::CallAttributeInfo> mixedVec = {
        MakeCallInfo(5, TelCallState::CALL_STATUS_DISCONNECTED),
        MakeCallInfo(6, TelCallState::CALL_STATUS_DIALING)
    };
    ccpService->ProcessCallStateInfo(mixedVec);
    MockCcsRecord record = MockCcsGetRecord();
    EXPECT_EQ(record.callStateUpdateCount, static_cast<uint32_t>(1));
    EXPECT_EQ(record.lastCallCount, static_cast<uint32_t>(1));
    ClearPhoneCallMappings(ccpService);

    MockCcsResetRecord();
    RawAddress devAddr("00:11:22:33:44:55");
    ccpService->HandleVoipStart(devAddr);
    uint32_t updatesDuringVoip = MockCcsGetRecord().callStateUpdateCount;
    ccpService->ProcessCallStateInfo({});
    EXPECT_EQ(MockCcsGetRecord().callStateUpdateCount, updatesDuringVoip);
    ccpService->HandleVoipStop(devAddr);
}

/**
 * @tc.number: CcpTerminateInfoKnownAndUnknown001
 * @tc.name: Test terminate detail by known and unknown call id.
 * @tc.desc: FUNC
 */
HWTEST_F(CcpServiceTest, CcpTerminateInfoKnownAndUnknown001, TestSize.Level1)
{
    // 未登记过的通话挂断明细被忽略；已登记的通话挂断上报终止信息
    CcpService *ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    MockCcsResetRecord();

    std::vector<Telephony::CallAttributeInfo> hangupVec = {
        MakeCallInfo(77, TelCallState::CALL_STATUS_DISCONNECTED)
    };
    ccpService->HandleCallDetailChange(77, static_cast<int32_t>(TelCallState::CALL_STATUS_DISCONNECTED),
        "", hangupVec);
    EXPECT_EQ(MockCcsGetRecord().terminateUpdateCount, static_cast<uint32_t>(0));

    SetupPhoneCallMapping(ccpService, 4);
    std::vector<Telephony::CallAttributeInfo> knownHangupVec = {
        MakeCallInfo(4, TelCallState::CALL_STATUS_DISCONNECTED)
    };
    ccpService->HandleCallDetailChange(4, static_cast<int32_t>(TelCallState::CALL_STATUS_DISCONNECTED),
        "", knownHangupVec);
    EXPECT_EQ(MockCcsGetRecord().terminateUpdateCount, static_cast<uint32_t>(1));

    ClearPhoneCallMappings(ccpService);
}

/**
 * @tc.number: CcpVoipRestoreAfterPhoneHangUp001
 * @tc.name: Test voip state restored after phone call ends.
 * @tc.desc: FUNC
 */
HWTEST_F(CcpServiceTest, CcpVoipRestoreAfterPhoneHangUp001, TestSize.Level1)
{
    // 蜂窝通话期间登记的 VoIP 在蜂窝挂断后补建通话状态
    CcpService *ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    MockCcsResetRecord();

    SetupPhoneCallMapping(ccpService, 2);
    RawAddress devAddr("00:11:22:33:44:55");
    ccpService->HandleVoipStart(devAddr);
    /* 蜂窝通话在表时 HandleVoipStart 被守卫拦截，不得立即自造 VoIP 状态 */
    EXPECT_FALSE(ccpService->HasVoipCallId());
    uint32_t inOutBeforeHangUp = MockCcsGetRecord().inOutUpdateCount;

    std::vector<Telephony::CallAttributeInfo> hangupVec = {
        MakeCallInfo(2, TelCallState::CALL_STATUS_DISCONNECTED)
    };
    ccpService->HandleCallDetailChange(2, static_cast<int32_t>(TelCallState::CALL_STATUS_DISCONNECTED),
        "", hangupVec);
    EXPECT_GT(MockCcsGetRecord().inOutUpdateCount, inOutBeforeHangUp);

    ccpService->HandleVoipStop(devAddr);
    ClearPhoneCallMappings(ccpService);
}

/**
 * @tc.number: CcpHandleHangUpRejectAndHangUp001
 * @tc.name: Test hang up splits reject and hang up by ringing state.
 * @tc.desc: FUNC
 */
HWTEST_F(CcpServiceTest, CcpHandleHangUpRejectAndHangUp001, TestSize.Level1)
{
    // 振铃中挂断走拒接；非振铃走挂断；未知标识直接忽略
    CcpService *ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    MockCcsResetRecord();
    RawAddress devAddr("00:11:22:33:44:55");

    std::vector<Telephony::CallAttributeInfo> incomingVec = {
        MakeCallInfo(6, TelCallState::CALL_STATUS_INCOMING, Telephony::CallDirection::CALL_DIRECTION_IN)
    };
    ccpService->HandleCallDetailChange(6, static_cast<int32_t>(TelCallState::CALL_STATUS_INCOMING),
        "", incomingVec);
    ccpService->HandleHangUp(devAddr, 1, 55, 1);
    EXPECT_EQ(MockCcsGetRecord().callControlResultCount, static_cast<uint32_t>(1));
    EXPECT_EQ(MockCcsGetRecord().lastCallControlRequestId, static_cast<uint32_t>(55));

    ccpService->HandleHangUp(devAddr, 1, 56, 99);
    EXPECT_EQ(MockCcsGetRecord().callControlResultCount, static_cast<uint32_t>(1));

    std::vector<Telephony::CallAttributeInfo> activeVec = {
        MakeCallInfo(6, TelCallState::CALL_STATUS_ACTIVE, Telephony::CallDirection::CALL_DIRECTION_IN)
    };
    ccpService->ProcessCallStateInfo(activeVec);
    ccpService->HandleHangUp(devAddr, 1, 57, 1);
    EXPECT_EQ(MockCcsGetRecord().callControlResultCount, static_cast<uint32_t>(2));
    EXPECT_EQ(MockCcsGetRecord().lastCallControlRequestId, static_cast<uint32_t>(57));

    ClearPhoneCallMappings(ccpService);
}

/**
 * @tc.number: CcpEnableDisableRepeat001
 * @tc.name: Test repeated enable and disable are idempotent.
 * @tc.desc: FUNC
 */
HWTEST_F(CcpServiceTest, CcpEnableDisableRepeat001, TestSize.Level1)
{
    // 重复使能不重复建栈实例；重复去使能不重复销毁
    CcpService *ccpService = CcpService::GetService();
    ASSERT_NE(nullptr, ccpService);
    ccpService->Disable();
    MockCcsResetRecord();

    ccpService->Enable();
    ccpService->Enable();
    EXPECT_EQ(MockCcsGetRecord().createInstanceCount, static_cast<uint32_t>(1));

    ccpService->Disable();
    ccpService->Disable();
    EXPECT_EQ(MockCcsGetRecord().deleteInstanceCount, static_cast<uint32_t>(1));
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
