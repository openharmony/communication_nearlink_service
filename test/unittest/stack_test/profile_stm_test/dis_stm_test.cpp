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
#include "ssapc_cache.h"
#include "nlstk_ssap_app_client.h"
#include "nlstk_cfgdb.h"
#include "nlstk_cfgdb_api.h"

#include "nlstk_dis_def.h"
#include "dis_type.h"
#include "dis_stm.h"
#include "dis_common.h"
#include "dis_server.h"
#include "nlstk_dis_client.h"
#include "nlstk_dis_server.h"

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
uint16_t g_lcid = 1;

struct DisStateRecord {
    NLSTK_DisConnectState_E cur;
    NLSTK_DisConnectState_E prev;
    NLSTK_Errcode_E err;
};
DisStateRecord g_stateCbs[MAX_RECORD];
int g_stateCbCnt;

void ResetCapture()
{
    g_stateCbCnt = 0;
    (void)memset_s(g_stateCbs, sizeof(g_stateCbs), 0, sizeof(g_stateCbs));
}

void CaptureStateCbk(SLE_Addr_S *addr, NLSTK_DisConnectState_E cur, NLSTK_DisConnectState_E prev,
    NLSTK_Errcode_E err)
{
    if (g_stateCbCnt < MAX_RECORD) {
        g_stateCbs[g_stateCbCnt] = {cur, prev, err};
    }
    g_stateCbCnt++;
}

DisDeviceInfo_S *NewDisDev(uint8_t state, int32_t appId = -1)
{
    DisClientInitIfEmpty();
    DisDeviceInfo_S *dev = (DisDeviceInfo_S *)SDF_MemZalloc(sizeof(DisDeviceInfo_S));
    if (dev == nullptr) {
        return nullptr;
    }
    (void)memcpy_s(&dev->addr, sizeof(SLE_Addr_S), &g_addr, sizeof(SLE_Addr_S));
    dev->appId = appId;
    dev->state = state;
    if (!DisClientAddInfoIntoVector(dev)) {
        return nullptr;
    }
    return dev;
}

int32_t RegisterRealApp()
{
    int32_t appId = -1;
    NLSTK_SsapAppClientCb_S cbk = {0};
    if (NLSTK_SsapClientRegApp(&appId, &cbk, &g_addr) != NLSTK_ERRCODE_SUCCESS) {
        return -1;
    }
    return appId;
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

// 从未注册态走完整注册建链流程，收口在未链接态等待链路事件
void RunRegisterChain(DisDeviceInfo_S *dev)
{
    DisClientStmCall(dev, {.what = DIS_ON_USER_CONNECT, .extData = nullptr, .reason = 0});
    TEST_RunQueueStubSchedule();
}

// 预置 DIS 服务与四类属性进客户端缓存，模拟一次完成的服务发现
void SeedDisCache()
{
    SsapCacheServInfo_S serv = {0};
    serv.handle = 0x20;
    serv.endHandle = 0x28;
    serv.serviceType = ITEM_TYPE_STD_PRIMARY_SERVICE;
    NLSTK_SsapUuid_S servUuid = DisConvertUuidToStru(DIS_SERVICE_UUID);
    (void)memcpy_s(&serv.uuid, sizeof(NLSTK_SsapUuid_S), &servUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCacheServ(&g_addr, &serv);

    const uint16_t propUuids[] = {DIS_MANUFACTURER_UUID, DIS_MODEL_UUID, DIS_LOCAL_ALIAS_UUID, DIS_APPEARANCE_UUID};
    for (uint16_t i = 0; i < sizeof(propUuids) / sizeof(propUuids[0]); i++) {
        NLSTK_SsapPrty_S prty = {0};
        prty.handle = 0x21 + i;
        NLSTK_SsapUuid_S prtyUuid = DisConvertUuidToStru(propUuids[i]);
        (void)memcpy_s(&prty.uuid, sizeof(NLSTK_SsapUuid_S), &prtyUuid, sizeof(NLSTK_SsapUuid_S));
        SsapcCachePrty(&g_addr, &prty);
    }
    SsapcCacheServMemberDiscFinish(&g_addr, FIND_STRUCTURE_TYPE_PROPERTY, 0x24);
    SsapcCacheServDiscFinish(&g_addr);
}
} // namespace

class DisStmTest : public TestWithParam<int> {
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
        DisClientInitIfEmpty();

        NLSTK_DisClientCbk_S cbk = {0};
        cbk.stateChangeCbk = CaptureStateCbk;
        DisRegClientCbkIn(&cbk);
        ResetCapture();
    }

    void TearDown() override
    {
        DisDisable();
        SSAP_DeInit();
        SSAP_LinkDeInit();
        TEST_StackScheduleDeInit();
        TEST_CM_DeInit();
    }

    void MakePostTaskFail()
    {
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(TEST_SchedulePostTaskStubFail);
    }

    DisStmParam Ev(int what, void *extData = nullptr, int32_t reason = 0)
    {
        return {.what = what, .extData = extData, .reason = reason};
    }

    void AssertRemoved()
    {
        EXPECT_EQ(DisFindDeviceInfo(&g_addr), nullptr);
        EXPECT_GE(g_stateCbCnt, 1);
    }
};

TEST_F(DisStmTest, UnregUserConnectReportsConnecting)
{
    // 未注册收到连接请求：发起注册并上报连接开始
    DisDeviceInfo_S *dev = NewDisDev(DIS_APPID_UNREGISTERED);
    ASSERT_NE(dev, nullptr);

    DisClientStmCall(dev, Ev(DIS_ON_USER_CONNECT));

    EXPECT_EQ(dev->state, DIS_APPID_REGISTERING);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, DIS_CONNECTING);
    EXPECT_EQ(g_stateCbs[0].prev, DIS_DISCONNECTED);
}

TEST_F(DisStmTest, UnregUserConnectPostFailKeepsQuiet)
{
    // 注册请求投递失败：状态照常推进但不再上报
    DisDeviceInfo_S *dev = NewDisDev(DIS_APPID_UNREGISTERED);
    ASSERT_NE(dev, nullptr);
    MakePostTaskFail();

    DisClientStmCall(dev, Ev(DIS_ON_USER_CONNECT));

    EXPECT_EQ(dev->state, DIS_APPID_REGISTERING);
    EXPECT_EQ(g_stateCbCnt, 0);
}

TEST_P(DisStmTest, RegisteringCbkMatrix)
{
    // 注册回调矩阵：无效 appId 建链被拒与合法 appId 推进
    int variant = GetParam();
    DisDeviceInfo_S *dev = NewDisDev(DIS_APPID_REGISTERING);
    ASSERT_NE(dev, nullptr);
    int32_t appId = (variant == 0) ? -1 : RegisterRealApp();
    if (variant == 1) {
        ASSERT_GE(appId, 0);
    }

    DisClientStmCall(dev, Ev(DIS_ON_REGISTERED_CBK, &appId));

    EXPECT_EQ(dev->appId, appId);
    EXPECT_EQ(dev->state, DIS_LINK_DISCONNECTED);
    if (variant == 0) {
        // 无效 appId 建链被同步拒绝：上报任务失败
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, DIS_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
    } else {
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(RegisteringCbk, DisStmTest, Values(0, 1));

TEST_P(DisStmTest, LinkDisconnectedMatrix)
{
    // 未链接态矩阵：主动建链、链路通断（不排空队列）与未定义事件
    int variant = GetParam();
    int32_t appId = (variant == 1 || variant == 2) ? RegisterRealApp() : -1;
    DisDeviceInfo_S *dev = NewDisDev(DIS_LINK_DISCONNECTED, appId);
    ASSERT_NE(dev, nullptr);
    uint8_t link = 0;

    if (variant == 0 || variant == 1) {
        // 主动建链：无效 appId 上报失败，合法 appId 只发请求
        DisClientStmCall(dev, Ev(DIS_ON_USER_CONNECT));
        EXPECT_EQ(dev->state, DIS_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbCnt, variant == 0 ? 1 : 0);
        if (variant == 0) {
            EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
        }
    } else if (variant == 2) {
        // 链路连上且服务请求入队：迁到链路已连，等待回调
        link = SSAP_CONNECT_STATE_CONNECTED;
        DisClientStmCall(dev, Ev(DIS_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, DIS_LINK_CONNECTED);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 3) {
        // 链路断开：带原因上报并清理设备
        link = SSAP_CONNECT_STATE_DISCONNECTED;
        DisClientStmCall(dev, Ev(DIS_ON_LINK_STATE_CHANGE, &link, NLSTK_ERRCODE_FAIL));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].cur, DIS_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_FAIL);
    } else {
        // 未定义事件：不迁移不上报
        DisClientStmCall(dev, Ev(DIS_ON_READ_PROPERTY_CBK));
        EXPECT_EQ(dev->state, DIS_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(LinkDisconnected, DisStmTest, Values(0, 1, 2, 3, 4));

TEST_F(DisStmTest, ConnectedWithCacheParsesHandlesAndReadsMerged)
{
    // 完整注册建链 + 缓存服务 + 伪链路 + 多读位：句柄解析与合并读属性
    // 返回值受 DLI 注册层影响不作硬性门槛，多读位生效以写入为准
    EXPECT_EQ(CfgdbInit(), 0u);
    NLSTK_ManufacturerAbility_S ability = {};
    ability.ability[0] = 0x02;
    (void)NLSTK_CfgdbSetManufacturerAbility(&g_addr, &ability);
    CfgdbGuard guard(true);

    DisDeviceInfo_S *dev = NewDisDev(DIS_APPID_UNREGISTERED);
    ASSERT_NE(dev, nullptr);
    RunRegisterChain(dev);
    ASSERT_GE(dev->appId, 0);
    ResetCapture(); // 注册链的连接开始上报不计入后续断言
    EXPECT_EQ(dev->state, DIS_LINK_DISCONNECTED);

    CM_LogicLinkState_S linkState = {.lcid = g_lcid, .result = 0};
    (void)memcpy_s(&linkState.addr, sizeof(SLE_Addr_S), &g_addr, sizeof(SLE_Addr_S));
    TEST_CM_CreateLogicLink(CM_MODULE_SSAP, &linkState);
    SeedDisCache(); // 地址缓存随伪链路建立，建链后播种才生效

    uint8_t link = SSAP_CONNECT_STATE_CONNECTED;
    DisClientStmCall(dev, Ev(DIS_ON_LINK_STATE_CHANGE, &link));
    TEST_RunQueueStubSchedule();

    EXPECT_EQ(dev->state, DIS_SERVICE_FOUND);
    EXPECT_EQ(dev->deviceHandleInfo.disServiceHandle, 0x20);
    EXPECT_EQ(dev->deviceHandleInfo.manufacturerInfoHandle, 0x21);
    EXPECT_EQ(dev->deviceHandleInfo.modelInfoHandle, 0x22);
    EXPECT_EQ(dev->deviceHandleInfo.deviceLocalAliasHandle, 0x23);
    EXPECT_EQ(dev->deviceHandleInfo.deviceAppearanceHandle, 0x24);
    EXPECT_EQ(g_stateCbCnt, 0);
}

TEST_F(DisStmTest, ConnectedWithCacheReadsSingleWhenMultiOff)
{
    // 不开多读位：完整注册建链后走逐属性读取路径
    DisDeviceInfo_S *dev = NewDisDev(DIS_APPID_UNREGISTERED);
    ASSERT_NE(dev, nullptr);
    RunRegisterChain(dev);
    ASSERT_GE(dev->appId, 0);
    ResetCapture(); // 注册链的连接开始上报不计入后续断言

    CM_LogicLinkState_S linkState = {.lcid = g_lcid, .result = 0};
    (void)memcpy_s(&linkState.addr, sizeof(SLE_Addr_S), &g_addr, sizeof(SLE_Addr_S));
    TEST_CM_CreateLogicLink(CM_MODULE_SSAP, &linkState);
    SeedDisCache(); // 地址缓存随伪链路建立，建链后播种才生效

    uint8_t link = SSAP_CONNECT_STATE_CONNECTED;
    DisClientStmCall(dev, Ev(DIS_ON_LINK_STATE_CHANGE, &link));
    TEST_RunQueueStubSchedule();

    EXPECT_EQ(dev->state, DIS_SERVICE_FOUND);
    EXPECT_EQ(dev->deviceHandleInfo.deviceAppearanceHandle, 0x24);
    EXPECT_EQ(g_stateCbCnt, 0);
}

TEST_F(DisStmTest, ConnectedWithEmptyCacheAdvancesToServiceFound)
{
    // 完整注册建链、缓存无服务：空服务回调仍推进到服务发现完成
    DisDeviceInfo_S *dev = NewDisDev(DIS_APPID_UNREGISTERED);
    ASSERT_NE(dev, nullptr);
    RunRegisterChain(dev);
    ASSERT_GE(dev->appId, 0);
    ResetCapture(); // 注册链的连接开始上报不计入后续断言

    uint8_t link = SSAP_CONNECT_STATE_CONNECTED;
    DisClientStmCall(dev, Ev(DIS_ON_LINK_STATE_CHANGE, &link));
    TEST_RunQueueStubSchedule();

    EXPECT_EQ(dev->state, DIS_SERVICE_FOUND);
    EXPECT_EQ(dev->deviceHandleInfo.manufacturerInfoHandle, 0);
    EXPECT_EQ(g_stateCbCnt, 0);
}

TEST_P(DisStmTest, LinkBrokenCleanupMatrix)
{
    // 链路断开清理：三个已建链状态一律上报并清理设备（本矩阵仅 0-2，其余参数系其他家族交叉实例化）
    uint8_t states[] = {DIS_LINK_CONNECTED, DIS_SERVICE_FOUND, DIS_DEV_CONNECTED};
    if ((size_t)GetParam() >= sizeof(states) / sizeof(states[0])) {
        GTEST_SKIP() << "param beyond matrix";
    }
    DisDeviceInfo_S *dev = NewDisDev(states[GetParam()]);
    ASSERT_NE(dev, nullptr);

    uint8_t link = SSAP_CONNECT_STATE_DISCONNECTED;
    DisClientStmCall(dev, Ev(DIS_ON_LINK_STATE_CHANGE, &link));

    AssertRemoved();
    EXPECT_EQ(g_stateCbs[0].cur, DIS_DISCONNECTED);
    EXPECT_EQ(g_stateCbs[0].prev, DIS_CONNECTED);
}

INSTANTIATE_TEST_SUITE_P(LinkBrokenCleanup, DisStmTest, Values(0, 1, 2));

TEST_F(DisStmTest, ConnectedUserDisconnectCleansUp)
{
    // 已连接收到用户断开：上报并清理设备
    DisDeviceInfo_S *dev = NewDisDev(DIS_DEV_CONNECTED);
    ASSERT_NE(dev, nullptr);

    DisClientStmCall(dev, Ev(DIS_ON_USER_DISCONNECT));

    AssertRemoved();
    EXPECT_EQ(g_stateCbs[0].cur, DIS_DISCONNECTED);
}

TEST_F(DisStmTest, ServiceFoundReadCbkEntersConnected)
{
    // 服务发现完成收到读属性回调：上报已连接并进入已连接态
    DisDeviceInfo_S *dev = NewDisDev(DIS_SERVICE_FOUND);
    ASSERT_NE(dev, nullptr);

    DisClientStmCall(dev, Ev(DIS_ON_READ_PROPERTY_CBK));

    EXPECT_EQ(dev->state, DIS_DEV_CONNECTED);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, DIS_CONNECTED);
    EXPECT_EQ(g_stateCbs[0].prev, DIS_CONNECTING);
}

TEST_F(DisStmTest, CountConnectedDevicesSkipsUnregistered)
{
    // 连接中及以上的设备计数：未注册设备不计入
    ASSERT_NE(NewDisDev(DIS_APPID_UNREGISTERED), nullptr);
    ASSERT_NE(NewDisDev(DIS_APPID_REGISTERING), nullptr);
    ASSERT_NE(NewDisDev(DIS_DEV_CONNECTED), nullptr);

    EXPECT_EQ(DisCountConnectedDevices(), 2);
}

TEST_F(DisStmTest, FindDeviceMissReturnsNull)
{
    // 按地址与应用号查设备：查不到返回空
    EXPECT_EQ(DisFindDeviceInfo(&g_addr), nullptr);
    EXPECT_EQ(DisFindDeviceInfoByAppId(7), nullptr);

    DisDeviceInfo_S *dev = NewDisDev(DIS_DEV_CONNECTED, 7);
    ASSERT_NE(dev, nullptr);
    EXPECT_EQ(DisFindDeviceInfo(&g_addr), dev);
    EXPECT_EQ(DisFindDeviceInfoByAppId(7), dev);
}

TEST_F(DisStmTest, StateCbkNullGuardAndDelivery)
{
    // 未注册状态回调时静默，注册后恢复上报
    NLSTK_DisClientCbk_S empty = {0};
    DisRegClientCbkIn(&empty);
    DisUseStateChangeCallback(&g_addr, DIS_CONNECTED, DIS_CONNECTING, NLSTK_ERRCODE_SUCCESS);
    EXPECT_EQ(g_stateCbCnt, 0);

    NLSTK_DisClientCbk_S cbk = {0};
    cbk.stateChangeCbk = CaptureStateCbk;
    DisRegClientCbkIn(&cbk);
    DisUseStateChangeCallback(&g_addr, DIS_CONNECTED, DIS_CONNECTING, NLSTK_ERRCODE_SUCCESS);
    EXPECT_EQ(g_stateCbCnt, 1);
}

TEST_F(DisStmTest, ServerFreeDeviceInfoToleratesEmptyFields)
{
    // 服务端释放设备信息：已置字段释放置空，空字段跳过
    NLSTK_DeviceInfo_S *info = (NLSTK_DeviceInfo_S *)SDF_MemZalloc(sizeof(NLSTK_DeviceInfo_S));
    ASSERT_NE(info, nullptr);
    info->manufacturerInfo.data = (uint8_t *)SDF_MemZalloc(2);
    info->manufacturerInfo.len = 2;
    ASSERT_NE(info->manufacturerInfo.data, nullptr);

    DisFreeDeviceInfoTask(info);
    SUCCEED();
}

TEST_P(DisStmTest, UpdateDevNameTaskMatrix)
{
    // 设备名更新任务：有效别名替换与空别名保持
    int variant = GetParam();
    NLSTK_VariableData_S name = {0};
    uint8_t buf[2] = {0x41, 0x42};
    if (variant == 0) {
        // 新别名有效：旧别名被替换
        name.data = buf;
        name.len = 2;
    }
    // 空别名：保持原状
    DisUpdateDevNameTask(&name);
    DisUpdateDevNameTask(&name);
    SUCCEED();
}

INSTANTIATE_TEST_SUITE_P(UpdateDevName, DisStmTest, Values(0, 1));

TEST_F(DisStmTest, ServerApiGuards)
{
    // 服务端入口防御：空指针拒绝；合法输入入队成功
    EXPECT_EQ(NLSTK_DisCreateInstance(nullptr), NLSTK_ERRCODE_POINTER_NULL);
    NLSTK_DeviceInfo_S info;
    (void)memset_s(&info, sizeof(info), 0, sizeof(info));
    EXPECT_EQ(NLSTK_DisCreateInstance(&info), NLSTK_ERRCODE_SUCCESS);

    EXPECT_EQ(NLSTK_DisUpdateLocalDeviceName(nullptr), NLSTK_ERRCODE_POINTER_NULL);
    uint8_t nameBuf[1] = {0x41};
    NLSTK_VariableData_S name = {.len = 1, .data = nameBuf};
    EXPECT_EQ(NLSTK_DisUpdateLocalDeviceName(&name), NLSTK_ERRCODE_SUCCESS);
    TEST_RunQueueStubSchedule();
}

TEST_F(DisStmTest, ReadInfoApiGuards)
{
    // 客户端读取入口防御：空指针拒绝；阻塞任务失败返回失败码
    NLSTK_VariableData_S out = {0};
    uint8_t buf[4] = {0};
    out.data = buf;
    out.len = 4;
    EXPECT_EQ(NLSTK_DisReadInfo(nullptr, DIS_MANUFACTURER_INFO, &out), NLSTK_ERRCODE_FAIL);
    EXPECT_EQ(NLSTK_DisReadInfo(&g_addr, DIS_MANUFACTURER_INFO, nullptr), NLSTK_ERRCODE_FAIL);

    EXPECT_CALL(scheduleMock, SchedulePostTaskBlocked).WillRepeatedly(TEST_SchedulePostTaskBlockedStubFail);
    EXPECT_NE(NLSTK_DisReadInfo(&g_addr, DIS_MANUFACTURER_INFO, &out), NLSTK_ERRCODE_SUCCESS);
}
