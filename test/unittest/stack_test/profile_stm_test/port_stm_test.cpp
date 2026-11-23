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

#include "nlstk_port_def.h"
#include "port_type.h"
#include "port_client_init.h"
#include "port_server_init.h"
#include "port_stm.h"
#include "port_client.h"
#include "port_server.h"
#include "nlstk_port_client.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS;

extern "C" {
extern SDF_Vector_S *g_portPrivateList;
}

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

struct PortStateRecord {
    NLSTK_PortConnectState_E cur;
    NLSTK_PortConnectState_E prev;
    NLSTK_Errcode_E err;
};
PortStateRecord g_stateCbs[MAX_RECORD];
int g_stateCbCnt;

void ResetCapture()
{
    g_stateCbCnt = 0;
    (void)memset_s(g_stateCbs, sizeof(g_stateCbs), 0, sizeof(g_stateCbs));
}

void CaptureStateCbk(SLE_Addr_S *addr, NLSTK_PortConnectState_E cur, NLSTK_PortConnectState_E prev,
    NLSTK_Errcode_E ret)
{
    if (g_stateCbCnt < MAX_RECORD) {
        g_stateCbs[g_stateCbCnt] = {cur, prev, ret};
    }
    g_stateCbCnt++;
}

// 取已登记设备并把状态机摆到指定状态；建档期的回调不计入用例断言
PortInfoCache_S *GrabPortDev(uint8_t state, int32_t appId = -1)
{
    NLSTK_ConnAddrParam_S connAddr = {};
    connAddr.addr = g_addr;
    PortConnectInner(&connAddr);
    PortInfoCache_S *dev = PortFindInfoCacheByAddr(&g_addr);
    if (dev == nullptr) {
        return nullptr;
    }
    dev->appId = appId;
    dev->stmState = state;
    ResetCapture();
    return dev;
}
} // namespace

class PortStmTest : public TestWithParam<int> {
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
        PortClientEnable();

        NLSTK_PortClientCallBack_S cbk = {0};
        cbk.connectStateChangeCbk = CaptureStateCbk;
        PortClientRegCbkInner(&cbk);
        ResetCapture();
    }

    void TearDown() override
    {
        PortClientDisable();
        SSAP_DeInit();
        SSAP_LinkDeInit();
        TEST_StackScheduleDeInit();
        TEST_CM_DeInit();
    }

    void MakePostTaskFail()
    {
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(TEST_SchedulePostTaskStubFail);
    }

    PortStmParam_S Ev(int what, void *extData = nullptr)
    {
        return {.what = what, .extData = extData};
    }

    void AssertRemoved()
    {
        EXPECT_EQ(PortFindInfoCacheByAddr(&g_addr), nullptr);
        EXPECT_GE(g_stateCbCnt, 1);
    }
};

TEST_F(PortStmTest, IdleUserConnectEntersRegistering)
{
    // 空闲收到连接请求：进入注册态并上报连接开始
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_IDLE);
    ASSERT_NE(dev, nullptr);

    PortStateMachineCall(dev, Ev(PORT_ON_USER_CONNECT));

    EXPECT_EQ(dev->stmState, PORT_STATE_REGISTER_APP);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, PORT_CONNECTING);
    EXPECT_EQ(g_stateCbs[0].prev, PORT_DISCONNECTED);
}

TEST_F(PortStmTest, RegisterEntryPostFailCleansUp)
{
    // 注册请求投递失败：上报失败并清理缓存
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_REGISTER_APP);
    ASSERT_NE(dev, nullptr);
    MakePostTaskFail();

    PortStateMachineCall(dev, Ev(PORT_NEW_STATE_ENTRY));

    AssertRemoved();
    EXPECT_EQ(g_stateCbs[0].cur, PORT_DISCONNECTED);
    EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
}

TEST_P(PortStmTest, RegisterAppCbkMatrix)
{
    // 注册回调矩阵：非法 appId 清理、合法 appId 进入建链与未定义事件
    int variant = GetParam();
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_REGISTER_APP);
    ASSERT_NE(dev, nullptr);
    int32_t appId = -1;
    if (variant == 1) {
        NLSTK_SsapAppClientCb_S cbk = {0};
        ASSERT_EQ(NLSTK_SsapClientRegApp(&appId, &cbk, &g_addr), NLSTK_ERRCODE_SUCCESS);
    }

    if (variant == 0) {
        // 注册回调带回非法 appId：上报参数错误并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_REGISTER_APP, &appId));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_PARAM_ERR);
    } else if (variant == 1) {
        // 合法 appId：进入建链态
        PortStateMachineCall(dev, Ev(PORT_ON_REGISTER_APP, &appId));
        EXPECT_EQ(dev->stmState, PORT_STATE_CREATE_LINK);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else {
        // 未定义事件：不迁移不上报
        PortStateMachineCall(dev, Ev(PORT_ON_USER_CONNECT));
        EXPECT_EQ(dev->stmState, PORT_STATE_REGISTER_APP);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(RegisterAppCbk, PortStmTest, Values(0, 1, 2));

TEST_P(PortStmTest, GetServiceMatrix)
{
    // 取服务态矩阵：首次空服务转发现、二次失败清理、有效服务与断链
    int variant = GetParam();
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_GET_SERVICE);
    ASSERT_NE(dev, nullptr);
    PortConnStateMsg_S connMsg = {.state = SSAP_CONNECT_STATE_DISCONNECTED, .ret = NLSTK_ERRCODE_FAIL};
    PortGetServiceMsg_S svcMsg;

    if (variant == 0) {
        // 服务回调缺负载且是首次：转入主动发现
        PortStateMachineCall(dev, Ev(PORT_ON_GET_SERVICE));
        EXPECT_EQ(dev->stmState, PORT_STATE_FIND_SERVICE);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 1) {
        // 二次仍拿不到服务：断开并清理缓存
        dev->findFlag = true;
        PortStateMachineCall(dev, Ev(PORT_ON_GET_SERVICE));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].cur, PORT_DISCONNECTED);
    } else if (variant == 2) {
        // 服务回调带标准端口属性：进入读属性并发起读
        NLSTK_SsapPrty_S prty = {0};
        prty.handle = 0x31;
        prty.uuid = g_portPropertyStdUuid;
        NLSTK_SsapServ_S serv = {0};
        serv.propertyNum = 1;
        serv.properties = &prty;
        svcMsg = {.serviceNum = 1, .service = &serv, .func = nullptr};
        PortStateMachineCall(dev, Ev(PORT_ON_GET_SERVICE, &svcMsg));
        EXPECT_EQ(dev->stmState, PORT_STATE_READ_PROPERTY);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 3) {
        // 服务请求投递失败：断开并清理缓存
        MakePostTaskFail();
        PortStateMachineCall(dev, Ev(PORT_NEW_STATE_ENTRY));
        AssertRemoved();
    } else if (variant == 4) {
        // 底层断链：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_STATE_CHANGED, &connMsg));
        AssertRemoved();
    } else {
        // 主动断开：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_USER_DISCONNECT));
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(GetService, PortStmTest, Values(0, 1, 2, 3, 4, 5));

TEST_P(PortStmTest, FindServiceMatrix)
{
    // 发现服务态矩阵：发现成败、断链与主动断开
    int variant = GetParam();
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_FIND_SERVICE);
    ASSERT_NE(dev, nullptr);
    NLSTK_Errcode_E ret = NLSTK_ERRCODE_FAIL;
    PortConnStateMsg_S connMsg = {.state = SSAP_CONNECT_STATE_DISCONNECTED, .ret = NLSTK_ERRCODE_FAIL};

    if (variant == 0) {
        // 发现结果失败：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_FIND_SERVICE, &ret));
        AssertRemoved();
    } else if (variant == 1) {
        // 发现结果成功：回到取服务流程
        ret = NLSTK_ERRCODE_SUCCESS;
        PortStateMachineCall(dev, Ev(PORT_ON_FIND_SERVICE, &ret));
        EXPECT_EQ(dev->stmState, PORT_STATE_GET_SERVICE);
    } else if (variant == 2) {
        // 底层断链：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_STATE_CHANGED, &connMsg));
        AssertRemoved();
    } else {
        // 主动断开：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_USER_DISCONNECT));
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(FindService, PortStmTest, Values(0, 1, 2, 3));

TEST_P(PortStmTest, ReadPropertyMatrix)
{
    // 读属性态矩阵：缺负载、空端口清单、读失败、合法数据解析与断链
    int variant = GetParam();
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_READ_PROPERTY);
    ASSERT_NE(dev, nullptr);
    NLSTK_SsapClientReadPropertyInfo_S prop;
    PortReadPropertyMsg_S readMsg;
    PortConnStateMsg_S connMsg = {.state = SSAP_CONNECT_STATE_DISCONNECTED, .ret = NLSTK_ERRCODE_FAIL};
    uint8_t portBuf[22] = {0};

    if (variant == 0) {
        // 读回调缺负载：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_READ_PROPERTY, nullptr));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_POINTER_NULL);
        return;
    }
    if (variant == 1) {
        // 读回调缺属性：断开并清理缓存
        PortReadPropertyMsg_S nullProp = {.property = nullptr, .ret = NLSTK_ERRCODE_SUCCESS};
        PortStateMachineCall(dev, Ev(PORT_ON_READ_PROPERTY, &nullProp));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_POINTER_NULL);
        return;
    }
    (void)memset_s(&prop, sizeof(prop), 0, sizeof(prop));
    prop.handle = 0x31;
    readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};

    if (variant == 2) {
        // 空端口清单视为对端无私有端口：直接进入已连接
        prop.value.len = 0;
        PortStateMachineCall(dev, Ev(PORT_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(dev->stmState, PORT_STATE_CONNECTED);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, PORT_CONNECTED);
    } else if (variant == 3) {
        // 读失败或长度非法：断开并清理缓存（空长度且 errorCode 为成功时会先走空端口分支，须同时置错误码）
        readMsg.ret = NLSTK_ERRCODE_FAIL;
        prop.errorCode = NLSTK_ERRCODE_FAIL;
        PortStateMachineCall(dev, Ev(PORT_ON_READ_PROPERTY, &readMsg));
        AssertRemoved();
    } else if (variant == 4) {
        // 合法单端口数据：解析入列表并进入订阅通知
        portBuf[0] = 1;
        portBuf[2] = 0x0A;
        prop.value.data = portBuf;
        prop.value.len = sizeof(portBuf);
        PortStateMachineCall(dev, Ev(PORT_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(dev->stmState, PORT_STATE_SET_NET);
        EXPECT_EQ(dev->propertyHandle, 0x31);
        EXPECT_EQ(dev->portInfoList->size, 1);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 5) {
        // 底层断链：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_STATE_CHANGED, &connMsg));
        AssertRemoved();
    } else {
        // 主动断开：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_USER_DISCONNECT));
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(ReadProperty, PortStmTest, Values(0, 1, 2, 3, 4, 5, 6));

TEST_P(PortStmTest, SetNtfMatrix)
{
    // 订阅通知态矩阵：订阅失败清理、异常回调仍连与断链
    int variant = GetParam();
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_SET_NET);
    ASSERT_NE(dev, nullptr);
    dev->propertyHandle = 0x31;
    PortSetPropertyNtfMsg_S ntfMsg;
    PortConnStateMsg_S connMsg = {.state = SSAP_CONNECT_STATE_DISCONNECTED, .ret = NLSTK_ERRCODE_FAIL};

    if (variant == 0) {
        // 订阅请求投递失败：断开并清理缓存
        MakePostTaskFail();
        PortStateMachineCall(dev, Ev(PORT_NEW_STATE_ENTRY));
        AssertRemoved();
        return;
    }
    if (variant >= 1 && variant <= 2) {
        // 订阅结果异常仅记录不失败：仍进入已连接
        (void)memset_s(&ntfMsg, sizeof(ntfMsg), 0, sizeof(ntfMsg));
        if (variant == 1) {
            ntfMsg.handle = 0x31;
            ntfMsg.enable = true;
            ntfMsg.ret = NLSTK_ERRCODE_FAIL;
        }
        PortStateMachineCall(dev, Ev(PORT_ON_SET_NTF, &ntfMsg));
        EXPECT_EQ(dev->stmState, PORT_STATE_CONNECTED);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, PORT_CONNECTED);
        return;
    }
    if (variant == 3) {
        // 底层断链：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_STATE_CHANGED, &connMsg));
        AssertRemoved();
    } else {
        // 主动断开：断开并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_USER_DISCONNECT));
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(SetNtf, PortStmTest, Values(0, 1, 2, 3, 4));

TEST_P(PortStmTest, ConnectedMatrix)
{
    // 已连接态矩阵：重复连接、断开、断链与端口变化通知
    int variant = GetParam();
    PortInfoCache_S *dev = GrabPortDev(PORT_STATE_CONNECTED);
    ASSERT_NE(dev, nullptr);
    PortConnStateMsg_S connMsg = {.state = SSAP_CONNECT_STATE_DISCONNECTED, .ret = NLSTK_ERRCODE_FAIL};
    uint8_t portBuf[22] = {0};

    if (variant == 0) {
        // 已连接收到重复连接请求：再次上报已连接
        PortStateMachineCall(dev, Ev(PORT_ON_USER_CONNECT));
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, PORT_CONNECTED);
    } else if (variant == 1) {
        // 主动断开：上报并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_USER_DISCONNECT));
        AssertRemoved();
    } else if (variant == 2) {
        // 底层断链：上报并清理缓存
        PortStateMachineCall(dev, Ev(PORT_ON_STATE_CHANGED, &connMsg));
        AssertRemoved();
    } else if (variant == 3) {
        // 通知缺负载：忽略不上报
        PortStateMachineCall(dev, Ev(PORT_ON_PROPERTY_CHANGED, nullptr));
        EXPECT_EQ(dev->stmState, PORT_STATE_CONNECTED);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else {
        // 合法端口变化通知：刷新端口列表
        portBuf[0] = 1;
        portBuf[2] = 0x0B;
        NLSTK_SsapClientReadPropertyInfo_S prop;
        (void)memset_s(&prop, sizeof(prop), 0, sizeof(prop));
        prop.value.data = portBuf;
        prop.value.len = sizeof(portBuf);
        PortReadPropertyMsg_S readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
        PortStateMachineCall(dev, Ev(PORT_ON_PROPERTY_CHANGED, &readMsg));
        EXPECT_EQ(dev->portInfoList->size, 1);
    }
}

INSTANTIATE_TEST_SUITE_P(Connected, PortStmTest, Values(0, 1, 2, 3, 4));

TEST_F(PortStmTest, BlockedQueryTimeout)
{
    // 阻塞式查询超时：向上返回超时错误码
    int state = 0;
    int num = 0;
    uint16_t portId = 0;
    NLSTK_SsapUuid_S uuid = {0};

    EXPECT_CALL(scheduleMock, SchedulePostTaskBlocked).WillRepeatedly(Return(NLSTK_ERRCODE_TASK_TIMEOUT));
    EXPECT_EQ(NLSTK_PortGetConnectState(&g_addr, &state), NLSTK_ERRCODE_TASK_TIMEOUT);
    EXPECT_EQ(NLSTK_PortGetDevicePortIdByUuid(&g_addr, &uuid, &portId), NLSTK_ERRCODE_TASK_TIMEOUT);
    EXPECT_EQ(NLSTK_PortGetConnectDeviceNum(&g_addr, &num), NLSTK_ERRCODE_TASK_TIMEOUT);

    EXPECT_EQ(NLSTK_PortGetConnectState(nullptr, &state), NLSTK_ERRCODE_POINTER_NULL);
}

TEST_F(PortStmTest, ServerPortListAddDupDelete)
{
    // 服务端端口表：新端口入表，重复端口只换值，空指针入参被拒绝
    ASSERT_EQ(PortServerEnable(), NLSTK_ERRCODE_SUCCESS);
    ASSERT_NE(g_portPrivateList, nullptr);
    size_t empty = g_portPrivateList->size;

    PortAddByUuidInner(nullptr);
    PortDeleteByUuidInner(nullptr);
    EXPECT_EQ(g_portPrivateList->size, empty);

    PortPrivateInfo_S port = {0};
    port.portId = 1;
    port.manufactureId = 2;
    (void)memset_s(&port.uuid, sizeof(port.uuid), 0x33, sizeof(port.uuid));
    PortAddByUuidInner(&port);
    EXPECT_EQ(g_portPrivateList->size, empty + 1);

    port.portId = 9;
    PortAddByUuidInner(&port);
    EXPECT_EQ(g_portPrivateList->size, empty + 1);

    PortDeleteByUuidInner(&port.uuid);
    EXPECT_EQ(g_portPrivateList->size, empty);
    PortServerDisable();
}
