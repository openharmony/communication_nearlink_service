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

#include "securec.h"

#include "stack_schedule_mock.h"
#include "stack_schedule_stub.h"
#include "stack_cm_mock.h"
#include "stack_cm_stub.h"
#include "stack_dtap_mock.h"
#include "stack_dtap_stub.h"
#include "dli_callback.h"
#include "cp_worker.h"
#include "nlstk_ssap_app_link.h"

#include "sdf_mem.h"
#include "sdf_vector.h"
#include "ssap_link.h"
#include "ssap_manager.h"
#include "nlstk_ssap_app_client.h"
#include "nlstk_cfgdb.h"
#include "nlstk_cfgdb_api.h"

#include "bas_def.h"
#include "bas_type.h"
#include "bas_stm.h"
#include "bas_common.h"
#include "bas_client.h"
#include "nlstk_bas_client.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS;

namespace {
constexpr int MAX_RECORD = 8;

// DLI 投递钩子对齐产品运行形态（参照 ssap_client_find_api_test 既有配方）
void InitDliCallbacks()
{
    DLI_Callback dliCallback = {0};
    dliCallback.postOtherThread = CP_PostTask;
    dliCallback.postOtherBlockedThread = CP_PostTaskBlocked;
    dliCallback.recvAcbHandler = [](uint16_t lcid, SDF_Buff_S *buf) {}; // 必填钩子，缺省会被 DLI_SetCallback 整体拒绝
    DLI_SetCallback(&dliCallback);
}

SLE_Addr_S g_addr = {.type = PUBLIC_ADDRESS, .addr = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}};

struct StateCbkRecord {
    NLSTK_BasConnectState_E cur;
    NLSTK_BasConnectState_E prev;
    NLSTK_Errcode_E err;
};
StateCbkRecord g_stateCbs[MAX_RECORD];
int g_stateCbCnt;
int g_readCnt;
BasPropertyType_E g_readType;
NLSTK_Errcode_E g_readRet;
int g_notifyCnt;
BasPropertyType_E g_notifyType;
int g_freeSvcCnt;
int g_postCnt;

uint32_t CountingQueueStub(SDF_WorkCb cb, void *arg, SDF_FreeWorkArg freeCb)
{
    g_postCnt++;
    return TEST_SchedulePostTaskQueueStub(cb, arg, freeCb);
}

struct CfgdbGuard {
    bool on;
    explicit CfgdbGuard(bool enable) : on(enable) {}
    ~CfgdbGuard()
    {
        if (on) {
            CfgdbDeinit();
        }
    }
};

void ResetCapture()
{
    g_stateCbCnt = 0;
    g_readCnt = 0;
    g_notifyCnt = 0;
    g_freeSvcCnt = 0;
    g_postCnt = 0;
    (void)memset_s(g_stateCbs, sizeof(g_stateCbs), 0, sizeof(g_stateCbs));
}

void CaptureStateCbk(SLE_Addr_S *addr, NLSTK_BasConnectState_E cur, NLSTK_BasConnectState_E prev,
    NLSTK_Errcode_E err)
{
    if (g_stateCbCnt < MAX_RECORD) {
        g_stateCbs[g_stateCbCnt] = {cur, prev, err};
    }
    g_stateCbCnt++;
}

void CaptureReadCbk(SLE_Addr_S *addr, BasPropertyType_E type, void *value, NLSTK_Errcode_E ret)
{
    g_readCnt++;
    g_readType = type;
    g_readRet = ret;
}

void CaptureNotifyCbk(SLE_Addr_S *addr, BasPropertyType_E type, void *value)
{
    g_notifyCnt++;
    g_notifyType = type;
}

void CaptureFreeSvc(NLSTK_SsapServ_S *service, uint16_t serviceNum)
{
    g_freeSvcCnt++;
}

// 按给定状态与句柄清单造一台设备并登记进设备表；appId 缺省 -1 表示未注册
BasDeviceInfo_S *NewBasDev(uint8_t state, std::initializer_list<uint16_t> handles, int32_t appId = -1)
{
    BasClientInitIfEmpty();
    BasDeviceInfo_S *dev = (BasDeviceInfo_S *)SDF_MemZalloc(sizeof(BasDeviceInfo_S));
    if (dev == nullptr) {
        return nullptr;
    }
    (void)memcpy_s(&dev->addr, sizeof(SLE_Addr_S), &g_addr, sizeof(SLE_Addr_S));
    dev->appId = appId;
    dev->state = state;
    SDF_Traits traits = {.dtor = SDF_MemFree};
    dev->indexHandle = SDF_CreateVector(traits);
    if (dev->indexHandle == nullptr) {
        SDF_MemFree(dev);
        return nullptr;
    }
    for (uint16_t handle : handles) {
        uint16_t *elem = (uint16_t *)SDF_MemZalloc(sizeof(uint16_t));
        if (elem == nullptr || !SDF_VectorEmplaceBack(dev->indexHandle, elem)) {
            SDF_MemFree(elem);
            return nullptr;
        }
        *elem = handle;
    }
    if (!BasClientAddInfoIntoVector(dev)) {
        return nullptr;
    }
    return dev;
}

// 摆好五类电池属性的句柄映射，供读属性回调匹配
void SetBatteryHandles(BasDeviceInfo_S *dev)
{
    dev->devHandleInfo.remainBatPctHdl = 0x11;
    dev->devHandleInfo.remainBatHdl = 0x12;
    dev->devHandleInfo.batCapacityHdl = 0x13;
    dev->devHandleInfo.batRateCapacityHdl = 0x14;
    dev->devHandleInfo.remainWorkingTimeHdl = 0x15;
}

// 造一个含五类电池属性的服务描述；uuid 用产品换算保证与识别逻辑一致
void FillBatteryService(NLSTK_SsapServ_S *serv, NLSTK_SsapPrty_S *props, uint16_t propNum)
{
    const uint16_t uuids[] = {BAS_REMAIN_BATTERY_PERCENTAGE_UUID, BAS_REMAIN_BATTERY_UUID,
        BAS_BATTERY_CAPACITY_UUID, BAS_BATTERY_RATED_CAPACITY_UUID, BAS_REMAINING_WORKING_TIME_UUID};
    (void)memset_s(serv, sizeof(NLSTK_SsapServ_S), 0, sizeof(NLSTK_SsapServ_S));
    serv->uuid = BasConvertUuidToStru(BAS_SERVICE_UUID);
    serv->handle = 0x10;
    serv->endHandle = 0x15;
    serv->propertyNum = propNum;
    serv->properties = props;
    for (uint16_t i = 0; i < propNum; i++) {
        (void)memset_s(&props[i], sizeof(NLSTK_SsapPrty_S), 0, sizeof(NLSTK_SsapPrty_S));
        props[i].handle = 0x11 + i;
        props[i].uuid = BasConvertUuidToStru(uuids[i]);
    }
}
} // namespace

class BasStmTest : public TestWithParam<int> {
public:
    NiceMock<ScheduleMock> scheduleMock;
    NiceMock<CmMock> cmMock;
    NiceMock<DtapMock> dtapMock;

protected:
    void SetUp() override
    {
        TEST_ScheduleInit();
        InitDliCallbacks();
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(TEST_SchedulePostTaskQueueStub);
        EXPECT_CALL(scheduleMock, SchedulePostTaskBlocked).WillRepeatedly(TEST_SchedulePostTaskBlockedStub);
        EXPECT_CALL(scheduleMock, ScheduleTimerAdd).WillRepeatedly(TEST_ScheduleTimerAddStub);
        EXPECT_CALL(scheduleMock, ScheduleTimerDel).WillRepeatedly(TEST_ScheduleTimerDelStub);

        TEST_CM_Init();
        EXPECT_CALL(cmMock, CM_RegLogicLinkListener).WillRepeatedly(TEST_CM_RegLogicLinkListener);
        EXPECT_CALL(cmMock, CM_UnRegLogicLinkListener).WillRepeatedly(TEST_CM_UnRegLogicLinkListener);
        EXPECT_CALL(dtapMock, DTAP_RegisterDataRecvCb).WillRepeatedly(TEST_DTAP_RegisterDataRecvCb);
        EXPECT_CALL(dtapMock, DTAP_UnregisterDataRecvCb).WillRepeatedly(TEST_DTAP_UnregisterDataRecvCb);
        EXPECT_CALL(dtapMock, DTAP_DataSend).WillRepeatedly(TEST_DTAP_DataSend);

        SSAP_LinkInit();
        SSAP_Init();
        BasEnable();

        BasClientCallBack_S cbk = {0};
        cbk.connectStateChangeCbk = CaptureStateCbk;
        cbk.readPropertyCbk = CaptureReadCbk;
        cbk.propertyChangedCbk = CaptureNotifyCbk;
        ASSERT_EQ(NLSTK_BasRegisterCallBack(&cbk), NLSTK_ERRCODE_SUCCESS);
        // 注册是投递任务，需排空队列让回调真正挂上
        TEST_RunQueueStubSchedule();
        ResetCapture();
    }

    void TearDown() override
    {
        BasDisable();
        SSAP_DeInit();
        SSAP_LinkDeInit();
        TEST_StackScheduleDeInit();
        TEST_CM_DeInit();
    }

    // 用例内把投递任务改成同步失败，驱动依赖调用失败的分支
    void MakePostTaskFail()
    {
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(TEST_SchedulePostTaskStubFail);
    }

    BasStmParam_S Ev(int what, void *extData = nullptr, int32_t reason = 0)
    {
        return {.what = what, .extData = extData, .reason = reason};
    }

    // 错误路径设备对象会被模块回收，只能用回调与查表断言
    void AssertRemoved()
    {
        EXPECT_EQ(BasFindDeviceInfo(&g_addr), nullptr);
        EXPECT_GE(g_stateCbCnt, 1);
    }
};

TEST_P(BasStmTest, IgnoredEventKeepsState)
{
    // 各状态下投递未定义事件：状态不动、不上报
    uint8_t state = GetParam();
    BasDeviceInfo_S *dev = NewBasDev(state, {});
    ASSERT_NE(dev, nullptr);

    BasClientStmCall(dev, Ev(BAS_ON_NOTIFY_PROPERTY));

    EXPECT_EQ(dev->state, state);
    EXPECT_EQ(g_stateCbCnt, 0);
}

INSTANTIATE_TEST_SUITE_P(DefaultEvent, BasStmTest,
    Values(BAS_APPID_UNREGISTERED, BAS_APPID_REGISTERING, BAS_LINK_DISCONNECTED, BAS_LINK_CONNECTING,
        BAS_SERVICE_FOUND, BAS_READ_PROPERTY, BAS_SET_NOTIFICATION, BAS_DEVICE_CONNECTED,
        BAS_DEVICE_DISCONNECTED));

TEST_F(BasStmTest, UnregUserConnectEntersRegistering)
{
    // 未注册状态收到连接请求：登记注册中并上报连接开始，注册动作入队待跑
    BasDeviceInfo_S *dev = NewBasDev(BAS_APPID_UNREGISTERED, {});
    ASSERT_NE(dev, nullptr);

    BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECT));

    EXPECT_EQ(dev->state, BAS_APPID_REGISTERING);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, BAS_CONNECTING);
    EXPECT_EQ(g_stateCbs[0].prev, BAS_DISCONNECTED);
    EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_SUCCESS);
}

TEST_F(BasStmTest, RegisteringConnectFailWhenPostFail)
{
    // 注册中投递失败：退回已断开并带任务失败码上报
    BasDeviceInfo_S *dev = NewBasDev(BAS_APPID_REGISTERING, {});
    ASSERT_NE(dev, nullptr);
    MakePostTaskFail();

    BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECT));

    EXPECT_EQ(dev->state, BAS_DEVICE_DISCONNECTED);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, BAS_DISCONNECTED);
    EXPECT_EQ(g_stateCbs[0].prev, BAS_CONNECTING);
    EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
}

TEST_F(BasStmTest, RegisteringCbkWithNegAppIdFallsBack)
{
    // 注册回调带回非法 appId：退回已断开并带参数错误上报
    BasDeviceInfo_S *dev = NewBasDev(BAS_APPID_REGISTERING, {});
    ASSERT_NE(dev, nullptr);
    int32_t appId = -1;

    BasClientStmCall(dev, Ev(BAS_ON_REGISTERED_CBK, &appId));

    EXPECT_EQ(dev->state, BAS_DEVICE_DISCONNECTED);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, BAS_DISCONNECTED);
    EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_PARAM_ERR);
}

TEST_F(BasStmTest, RegisteringCbkWithValidAppIdAdvancesToLinkConnecting)
{
    // 注册回调带回合法 appId：走完未链接→连接中迁移链
    int32_t appId = -1;
    NLSTK_SsapAppClientCb_S cbk = {0};
    ASSERT_EQ(NLSTK_SsapClientRegApp(&appId, &cbk, &g_addr), NLSTK_ERRCODE_SUCCESS);
    BasDeviceInfo_S *dev = NewBasDev(BAS_APPID_REGISTERING, {}, appId);
    ASSERT_NE(dev, nullptr);
    ResetCapture();

    BasClientStmCall(dev, Ev(BAS_ON_REGISTERED_CBK, &appId));

    EXPECT_EQ(dev->appId, appId);
    EXPECT_EQ(dev->state, BAS_LINK_CONNECTING);
    ASSERT_EQ(g_stateCbCnt, 2);
    EXPECT_EQ(g_stateCbs[0].cur, BAS_CONNECTING);
    EXPECT_EQ(g_stateCbs[1].cur, BAS_CONNECTING);
    EXPECT_NE(BasFindDeviceInfo(&g_addr), nullptr);
}

TEST_F(BasStmTest, LinkDisconnectedUserConnectingMovesQuietly)
{
    // 已注册未链接时重复连接推进：只迁状态不再补上报
    int32_t appId = -1;
    NLSTK_SsapAppClientCb_S cbk = {0};
    ASSERT_EQ(NLSTK_SsapClientRegApp(&appId, &cbk, &g_addr), NLSTK_ERRCODE_SUCCESS);
    BasDeviceInfo_S *dev = NewBasDev(BAS_LINK_DISCONNECTED, {}, appId);
    ASSERT_NE(dev, nullptr);

    BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING));

    EXPECT_EQ(dev->state, BAS_LINK_CONNECTING);
    EXPECT_EQ(g_stateCbCnt, 0);
}

TEST_P(BasStmTest, LinkConnectingEventMatrix)
{
    // 连接中状态的事件矩阵：建链成败、链路通断、缺负载与主动断开各归其位
    int variant = GetParam();
    BasDeviceInfo_S *dev = NewBasDev(BAS_LINK_CONNECTING, {});
    ASSERT_NE(dev, nullptr);
    uint8_t link = 0;

    if (variant == 0) {
        // appId 无效时建链同步拒绝：退回已断开并上报任务失败
        BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING));
        EXPECT_EQ(dev->state, BAS_DEVICE_DISCONNECTED);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, BAS_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
    } else if (variant == 1) {
        // 合法 appId 建链请求入队：停在连接中等待链路回调
        int32_t appId = -1;
        NLSTK_SsapAppClientCb_S cbk = {0};
        ASSERT_EQ(NLSTK_SsapClientRegApp(&appId, &cbk, &g_addr), NLSTK_ERRCODE_SUCCESS);
        dev->appId = appId;
        ResetCapture();
        BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING));
        EXPECT_EQ(dev->state, BAS_LINK_CONNECTING);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 2) {
        // 链路连上：进入服务发现
        link = SSAP_CONNECT_STATE_CONNECTED;
        BasClientStmCall(dev, Ev(BAS_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, BAS_SERVICE_FOUND);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 3) {
        // 链路断开：退回已断开并上报成功断开
        link = SSAP_CONNECT_STATE_DISCONNECTED;
        BasClientStmCall(dev, Ev(BAS_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, BAS_DEVICE_DISCONNECTED);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, BAS_DISCONNECTED);
    } else if (variant == 4) {
        // 链路事件缺负载：原状态不动
        BasClientStmCall(dev, Ev(BAS_ON_LINK_STATE_CHANGE));
        EXPECT_EQ(dev->state, BAS_LINK_CONNECTING);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else {
        // 未注册 appId 的主动断开：只记日志，状态不动
        BasClientStmCall(dev, Ev(BAS_ON_USER_DISCONNECT));
        EXPECT_EQ(dev->state, BAS_LINK_CONNECTING);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(LinkConnect, BasStmTest, Values(0, 1, 2, 3, 4, 5));

TEST_P(BasStmTest, ServiceFoundEventMatrix)
{
    // 服务发现态的事件矩阵：请求失败、回调缺负载、服务无效、建档成功与主动断开
    int variant = GetParam();
    NLSTK_SsapPrty_S props[5];
    NLSTK_SsapServ_S serv;
    BasServiceMsg_S svcMsg;
    BasDeviceInfo_S *dev = nullptr;

    if (variant == 0) {
        // 服务发现请求投递失败：断开并清理设备
        dev = NewBasDev(BAS_SERVICE_FOUND, {});
        ASSERT_NE(dev, nullptr);
        MakePostTaskFail();
        BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING, nullptr, NLSTK_ERRCODE_FAIL));
        AssertRemoved();
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, BAS_DISCONNECTED);
        return;
    }
    dev = NewBasDev(BAS_SERVICE_FOUND, {});
    ASSERT_NE(dev, nullptr);
    if (variant == 1) {
        // 服务回调缺负载：断开并清理设备
        BasClientStmCall(dev, Ev(BAS_ON_GET_SERVICE_CBK));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_POINTER_NULL);
    } else if (variant == 2) {
        // 服务条目为空：断开并清理设备
        svcMsg = {.serviceNum = 1, .service = nullptr, .func = nullptr};
        BasClientStmCall(dev, Ev(BAS_ON_GET_SERVICE_CBK, &svcMsg));
        AssertRemoved();
    } else if (variant == 3) {
        // 服务数量为零：断开并清理设备
        FillBatteryService(&serv, props, 5);
        svcMsg = {.serviceNum = 0, .service = &serv, .func = nullptr};
        BasClientStmCall(dev, Ev(BAS_ON_GET_SERVICE_CBK, &svcMsg));
        AssertRemoved();
    } else if (variant == 4) {
        // 服务 uuid 与电池服务不符：构建失败断开并清理设备
        (void)memset_s(&serv, sizeof(serv), 0, sizeof(serv));
        serv.uuid = BasConvertUuidToStru(0xFFFF);
        serv.propertyNum = 0;
        svcMsg = {.serviceNum = 1, .service = &serv, .func = nullptr};
        BasClientStmCall(dev, Ev(BAS_ON_GET_SERVICE_CBK, &svcMsg));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_MALLOC_FAIL);
    } else if (variant == 5) {
        // 电池服务构建成功：解析五类句柄、进入读属性、逐个发起读并回调释放函数
        FillBatteryService(&serv, props, 5);
        svcMsg = {.serviceNum = 1, .service = &serv, .func = CaptureFreeSvc};
        BasClientStmCall(dev, Ev(BAS_ON_GET_SERVICE_CBK, &svcMsg));
        EXPECT_EQ(dev->state, BAS_READ_PROPERTY);
        EXPECT_EQ(dev->devHandleInfo.remainBatPctHdl, 0x11);
        EXPECT_EQ(dev->devHandleInfo.remainWorkingTimeHdl, 0x15);
        EXPECT_EQ(dev->indexHandle->size, 5);
        EXPECT_EQ(dev->lastReadHandle, 0x15);
        EXPECT_EQ(g_freeSvcCnt, 1);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else {
        // 主动断开：只记日志，状态不动
        BasClientStmCall(dev, Ev(BAS_ON_USER_DISCONNECT));
        EXPECT_EQ(dev->state, BAS_SERVICE_FOUND);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(ServiceFound, BasStmTest, Values(0, 1, 2, 3, 4, 5, 6));

TEST_P(BasStmTest, ReadPropertyMultiReadMatrix)
{
    // 读属性态的合并/逐个读选择：多读开关、句柄数量、上限与失败收口
    int variant = GetParam();
    EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(CountingQueueStub);
    bool multiOn = (variant != 2 && variant != 6);
    if (multiOn) {
        // 返回值受 DLI 注册层影响不作硬性门槛（既有套件同款容错），多读位生效以写入为准
        EXPECT_EQ(CfgdbInit(), 0u);
        NLSTK_ManufacturerAbility_S ability = {};
        ability.ability[0] = 0x02;
        (void)NLSTK_CfgdbSetManufacturerAbility(&g_addr, &ability);
    }
    CfgdbGuard guard(multiOn);
    std::initializer_list<uint16_t> two = {0x21, 0x22};
    std::initializer_list<uint16_t> three = {0x31, 0x32, 0x33};
    std::initializer_list<uint16_t> many = {0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39};
    BasDeviceInfo_S *dev = nullptr;

    if (variant == 0 || variant == 4) {
        // 多读开关开且句柄多于一个：合并读，收口句柄取末位
        dev = NewBasDev(BAS_READ_PROPERTY, two);
    } else if (variant == 1 || variant == 5) {
        // 句柄只有一个：回退逐个读
        dev = NewBasDev(BAS_READ_PROPERTY, {0x21});
    } else if (variant == 2) {
        // 多读开关关：逐个读全部句柄
        dev = NewBasDev(BAS_READ_PROPERTY, three);
    } else {
        // 超出合并上限：回退逐个读
        dev = NewBasDev(BAS_READ_PROPERTY, many);
    }
    ASSERT_NE(dev, nullptr);
    if (variant >= 4) {
        MakePostTaskFail();
    }
    g_postCnt = 0;

    BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING));

    if (variant <= 3) {
        uint16_t expectLast = (variant == 0) ? 0x22 : ((variant == 1) ? 0x21 : ((variant == 2) ? 0x33 : 0x39));
        int expectPosts = (variant == 0) ? 1 : ((variant == 1) ? 1 : ((variant == 2) ? 3 : 9));
        EXPECT_EQ(dev->lastReadHandle, expectLast);
        EXPECT_EQ(dev->state, BAS_READ_PROPERTY);
        EXPECT_EQ(g_stateCbCnt, 0);
        EXPECT_EQ(g_postCnt, expectPosts);
    } else {
        // 依赖调用失败：断开并清理设备
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(ReadPropertyMulti, BasStmTest, Values(0, 1, 2, 3, 4, 5, 6));

TEST_P(BasStmTest, ReadPropertyCbkMatrix)
{
    // 读属性回调矩阵：缺负载、五类句柄命中、超长拒绝、收口推进与未命中
    int variant = GetParam();
    BasDeviceInfo_S *dev = NewBasDev(BAS_READ_PROPERTY, {});
    ASSERT_NE(dev, nullptr);
    SetBatteryHandles(dev);
    uint8_t data[4] = {0x64, 0x00, 0x00, 0x00};
    NLSTK_SsapClientReadPropertyInfo_S prop;
    BasReadPropertyMsg_S readMsg;

    if (variant == 0) {
        // 读回调缺负载：断开并清理设备
        BasClientStmCall(dev, Ev(BAS_ON_READ_PROPERTY));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_POINTER_NULL);
        return;
    }
    (void)memset_s(&prop, sizeof(prop), 0, sizeof(prop));
    prop.value.data = data;
    if (variant >= 1 && variant <= 5) {
        // 命中五类句柄映射：对应字段的值被刷新
        prop.handle = 0x11 + variant - 1;
        prop.value.len = (variant == 1) ? 1 : 2;
        readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
        BasClientStmCall(dev, Ev(BAS_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(g_stateCbCnt, 0);
        EXPECT_EQ(dev->state, BAS_READ_PROPERTY);
        NLSTK_VariableData_S *fields[5] = {&dev->devDeviceInfo.remainBatPctInfo, &dev->devDeviceInfo.remainBatInfo,
            &dev->devDeviceInfo.batCapacityInfo, &dev->devDeviceInfo.batRateCapacityInfo,
            &dev->devDeviceInfo.remainWorkingTime};
        uint16_t expectLen = (variant == 1) ? 1 : 2;
        EXPECT_EQ(fields[variant - 1]->len, expectLen);
        return;
    }
    if (variant == 6) {
        // 超长属性值被拒绝，字段保持空
        prop.handle = 0x12;
        prop.value.len = 5;
        readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
        BasClientStmCall(dev, Ev(BAS_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(dev->devDeviceInfo.remainBatInfo.len, 0);
        EXPECT_EQ(dev->state, BAS_READ_PROPERTY);
        return;
    }
    if (variant == 7) {
        // 读到末位收口句柄：连上并推进到订阅通知
        prop.handle = 0x15;
        prop.value.len = 1;
        dev->lastReadHandle = 0x15;
        readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
        BasClientStmCall(dev, Ev(BAS_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(dev->state, BAS_SET_NOTIFICATION);
        EXPECT_EQ(dev->lastSetNtfHandle, 0x11);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, BAS_CONNECTED);
        return;
    }
    // 句柄未命中映射：状态不动
    prop.handle = 0x99;
    prop.value.len = 1;
    readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
    BasClientStmCall(dev, Ev(BAS_ON_READ_PROPERTY, &readMsg));
    EXPECT_EQ(dev->state, BAS_READ_PROPERTY);
    EXPECT_EQ(g_stateCbCnt, 0);
}

INSTANTIATE_TEST_SUITE_P(ReadPropertyCbk, BasStmTest, Values(0, 1, 2, 3, 4, 5, 6, 7, 8));

TEST_P(BasStmTest, SetNotificationMatrix)
{
    // 订阅通知态矩阵：订阅成败、回调异常、属性通知与断链清理
    int variant = GetParam();
    BasDeviceInfo_S *dev = NewBasDev(BAS_SET_NOTIFICATION, {});
    ASSERT_NE(dev, nullptr);
    SetBatteryHandles(dev);
    uint8_t data[1] = {0x64};
    NLSTK_SsapClientReadPropertyInfo_S prop;
    BasSetPropertyNtfMsg_S ntfMsg;

    if (variant == 0) {
        // 订阅请求投递失败：断开并清理设备
        MakePostTaskFail();
        BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING));
        AssertRemoved();
        return;
    }
    if (variant == 1) {
        // 订阅请求入队：记录收口句柄等回调
        BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING));
        EXPECT_EQ(dev->lastSetNtfHandle, 0x11);
        EXPECT_EQ(dev->state, BAS_SET_NOTIFICATION);
        EXPECT_EQ(g_stateCbCnt, 0);
        return;
    }
    if (variant >= 2 && variant <= 4) {
        // 订阅回调异常（缺负载/失败/未使能）：静默容忍不停机
        (void)memset_s(&ntfMsg, sizeof(ntfMsg), 0, sizeof(ntfMsg));
        if (variant == 3) {
            ntfMsg.enable = true;
            ntfMsg.ret = NLSTK_ERRCODE_FAIL;
        } else if (variant == 4) {
            ntfMsg.enable = false;
            ntfMsg.ret = NLSTK_ERRCODE_SUCCESS;
        }
        BasClientStmCall(dev, Ev(BAS_ON_SET_NOTIFICATION, &ntfMsg));
        EXPECT_EQ(dev->state, BAS_SET_NOTIFICATION);
        EXPECT_EQ(g_stateCbCnt, 0);
        return;
    }
    (void)memset_s(&prop, sizeof(prop), 0, sizeof(prop));
    prop.value.data = data;
    prop.value.len = 1;
    if (variant == 5) {
        // 属性通知命中电量占比：上报属性变化
        prop.handle = 0x11;
        BasClientStmCall(dev, Ev(BAS_ON_NOTIFY_PROPERTY, &prop));
        EXPECT_EQ(g_notifyCnt, 1);
        EXPECT_EQ(g_notifyType, BAS_BATTERY_PERCENTAGE);
    } else if (variant == 6) {
        // 通知长度非法：丢弃不上报
        prop.handle = 0x11;
        prop.value.len = 3;
        BasClientStmCall(dev, Ev(BAS_ON_NOTIFY_PROPERTY, &prop));
        EXPECT_EQ(g_notifyCnt, 0);
    } else if (variant == 7) {
        // 通知句柄未命中：丢弃不上报
        prop.handle = 0x99;
        BasClientStmCall(dev, Ev(BAS_ON_NOTIFY_PROPERTY, &prop));
        EXPECT_EQ(g_notifyCnt, 0);
    } else if (variant == 8) {
        // 已连接态读回调命中电量占比：上报读取结果
        prop.handle = 0x11;
        BasReadPropertyMsg_S readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
        BasClientStmCall(dev, Ev(BAS_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(g_readCnt, 1);
        EXPECT_EQ(g_readType, BAS_BATTERY_PERCENTAGE);
        EXPECT_EQ(g_readRet, NLSTK_ERRCODE_SUCCESS);
    } else if (variant == 9) {
        // 已连接态读回调句柄未命中：上报不支持属性
        prop.handle = 0x99;
        BasReadPropertyMsg_S readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
        BasClientStmCall(dev, Ev(BAS_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(g_readCnt, 1);
        EXPECT_EQ(g_readType, BAS_UNSUPPORTED_PROPERTY);
        EXPECT_EQ(g_readRet, NLSTK_ERRCODE_FAIL);
    } else {
        // 底层断链：断开并清理设备
        uint8_t link = SSAP_CONNECT_STATE_DISCONNECTED;
        BasClientStmCall(dev, Ev(BAS_ON_LINK_STATE_CHANGE, &link));
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(SetNotification, BasStmTest, Values(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10));

TEST_P(BasStmTest, ConnectedAndDisconnectedMatrix)
{
    // 已连接与已断开态矩阵：推进、断链、用户断开与非断链事件
    int variant = GetParam();
    uint8_t link = SSAP_CONNECT_STATE_DISCONNECTED;
    BasDeviceInfo_S *dev = NewBasDev((variant <= 1) ? BAS_DEVICE_CONNECTED : BAS_DEVICE_DISCONNECTED, {});
    ASSERT_NE(dev, nullptr);

    if (variant == 0) {
        // 已连接收到推进事件：上报已连接并进入订阅通知
        BasClientStmCall(dev, Ev(BAS_ON_USER_CONNECTING));
        EXPECT_EQ(dev->state, BAS_SET_NOTIFICATION);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, BAS_CONNECTED);
    } else if (variant == 1) {
        // 已连接收到底层断链：上报断开并清理设备
        BasClientStmCall(dev, Ev(BAS_ON_LINK_STATE_CHANGE, &link));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].cur, BAS_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].prev, BAS_CONNECTED);
    } else if (variant == 2) {
        // 已断开收到底层断链：上报断开并清理设备
        BasClientStmCall(dev, Ev(BAS_ON_LINK_STATE_CHANGE, &link));
        AssertRemoved();
    } else if (variant == 3) {
        // 已断开收到用户断开：上报断开并清理设备
        BasClientStmCall(dev, Ev(BAS_ON_USER_DISCONNECT));
        AssertRemoved();
    } else {
        // 链路状态非断开：不迁移不清理
        link = SSAP_CONNECT_STATE_CONNECTED;
        BasClientStmCall(dev, Ev(BAS_ON_LINK_STATE_CHANGE, &link));
        EXPECT_NE(BasFindDeviceInfo(&g_addr), nullptr);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(ConnectedDisconnected, BasStmTest, Values(0, 1, 2, 3, 4));

TEST_F(BasStmTest, ConnectedDeviceNumTimeout)
{
    // 查询连接设备数时任务被阻塞超时：向上返回超时错误码
    EXPECT_CALL(scheduleMock, SchedulePostTaskBlocked).WillRepeatedly(Return(NLSTK_ERRCODE_TASK_TIMEOUT));
    uint8_t num = 0;
    EXPECT_EQ(NLSTK_GetConnectedBasDeviceNum(&num), NLSTK_ERRCODE_TASK_TIMEOUT);
}

TEST_F(BasStmTest, ConnectTaskGuardsAndCreate)
{
    // 连接入口：空指针拒绝；陌生地址建档并触发注册流程
    BasConnectTask(nullptr);
    SLE_Addr_S strange = {.type = PUBLIC_ADDRESS, .addr = {0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F}};
    BasConnectTask(&strange);
    BasDeviceInfo_S *dev = BasFindDeviceInfo(&strange);
    ASSERT_NE(dev, nullptr);
    EXPECT_EQ(dev->state, BAS_APPID_REGISTERING);
}

TEST_F(BasStmTest, DisconnectTaskGuards)
{
    // 断开入口：空指针与陌生地址拒绝；未连接设备只记日志，已连接设备走断开迁移
    BasDisconnectTask(nullptr);
    SLE_Addr_S strange = {.type = PUBLIC_ADDRESS, .addr = {0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F}};
    BasDisconnectTask(&strange);
    EXPECT_EQ(g_stateCbCnt, 0);

    BasDeviceInfo_S *idle = NewBasDev(BAS_LINK_CONNECTING, {});
    ASSERT_NE(idle, nullptr);
    BasDisconnectTask(&g_addr);
    EXPECT_EQ(idle->state, BAS_LINK_CONNECTING);
    EXPECT_EQ(g_stateCbCnt, 0);
    BasRemoveDeviceInfo(&g_addr);

    BasDeviceInfo_S *online = NewBasDev(BAS_DEVICE_CONNECTED, {});
    ASSERT_NE(online, nullptr);
    ResetCapture();
    BasDisconnectTask(&g_addr);
    AssertRemoved();
    EXPECT_EQ(g_stateCbs[0].cur, BAS_DISCONNECTED);
    EXPECT_EQ(g_stateCbs[0].prev, BAS_CONNECTED);
}
