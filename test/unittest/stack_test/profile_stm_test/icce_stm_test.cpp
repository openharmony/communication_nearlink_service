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

#include "nlstk_icce_def.h"
#include "icce_type.h"
#include "icce_init.h"
#include "icce_stm.h"
#include "icce_common.h"
#include "icce_client.h"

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

struct IcceStateRecord {
    NLSTK_IcceConnectState_E cur;
    NLSTK_IcceConnectState_E prev;
    NLSTK_Errcode_E err;
};
IcceStateRecord g_stateCbs[MAX_RECORD];
int g_stateCbCnt;

void ResetCapture()
{
    g_stateCbCnt = 0;
    (void)memset_s(g_stateCbs, sizeof(g_stateCbs), 0, sizeof(g_stateCbs));
}

void CaptureStateCbk(SLE_Addr_S *addr, NLSTK_IcceConnectState_E cur, NLSTK_IcceConnectState_E prev,
    NLSTK_Errcode_E err)
{
    if (g_stateCbCnt < MAX_RECORD) {
        g_stateCbs[g_stateCbCnt] = {cur, prev, err};
    }
    g_stateCbCnt++;
}

IcceDevice_S *NewIcceDev(uint8_t state, int32_t appId = -1)
{
    IcceDevice_S *dev = (IcceDevice_S *)SDF_MemZalloc(sizeof(IcceDevice_S));
    if (dev == nullptr) {
        return nullptr;
    }
    (void)memcpy_s(&dev->addr, sizeof(SLE_Addr_S), &g_addr, sizeof(SLE_Addr_S));
    dev->appId = appId;
    dev->state = state;
    if (!IcceAddDevice(dev)) {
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
} // namespace

class IcceStmTest : public TestWithParam<int> {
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
        IcceClientEnable();

        NLSTK_IcceClientCallBack_S cbk = {0};
        cbk.connectStateChangeCbk = CaptureStateCbk;
        IcceSetUserCbk(&cbk);
        ResetCapture();
    }

    void TearDown() override
    {
        IcceClientDisable();
        SSAP_DeInit();
        SSAP_LinkDeInit();
        TEST_StackScheduleDeInit();
        TEST_CM_DeInit();
    }

    void MakePostTaskFail()
    {
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(TEST_SchedulePostTaskStubFail);
    }

    IcceStmParam Ev(int what, void *extData = nullptr, int32_t reason = 0)
    {
        return {.what = what, .extData = extData, .reason = reason};
    }
};

TEST_F(IcceStmTest, UnregUserConnectReportsConnecting)
{
    // 未注册收到连接请求：发起注册并上报连接开始
    IcceDevice_S *dev = NewIcceDev(ICCE_APPID_UNREGISTERED);
    ASSERT_NE(dev, nullptr);

    IcceClientStmCall(dev, Ev(ICCE_ON_USER_CONNECT));

    EXPECT_EQ(dev->state, ICCE_APPID_REGISTERING);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, ICCE_CONNECTING);
    EXPECT_EQ(g_stateCbs[0].prev, ICCE_DISCONNECTED);
}

TEST_F(IcceStmTest, UnregUserConnectPostFailStaysUnregistered)
{
    // 注册请求投递失败：不上报也不迁移
    IcceDevice_S *dev = NewIcceDev(ICCE_APPID_UNREGISTERED);
    ASSERT_NE(dev, nullptr);
    MakePostTaskFail();

    IcceClientStmCall(dev, Ev(ICCE_ON_USER_CONNECT));

    EXPECT_EQ(dev->state, ICCE_APPID_UNREGISTERED);
    EXPECT_EQ(g_stateCbCnt, 0);
}

TEST_P(IcceStmTest, RegisteringCbkMatrix)
{
    // 注册回调矩阵：无效 appId 退回未注册与合法 appId 推进
    int variant = GetParam();
    IcceDevice_S *dev = NewIcceDev(ICCE_APPID_REGISTERING);
    ASSERT_NE(dev, nullptr);
    int32_t appId = (variant == 0) ? -1 : RegisterRealApp();
    if (variant == 1) {
        ASSERT_GE(appId, 0);
    }

    IcceClientStmCall(dev, Ev(ICCE_ON_REGISTERED_CBK, &appId));

    EXPECT_EQ(dev->appId, appId);
    if (variant == 0) {
        // 无效 appId 建链被拒：上报失败并退回未注册
        EXPECT_EQ(dev->state, ICCE_APPID_UNREGISTERED);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, ICCE_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
    } else {
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(RegisteringCbk, IcceStmTest, Values(0, 1));

TEST_P(IcceStmTest, LinkDisconnectedMatrix)
{
    // 未链接态矩阵：建链、链路通断、投递失败与断开原因
    int variant = GetParam();
    int32_t appId = (variant == 1 || variant == 2 || variant == 3) ? RegisterRealApp() : -1;
    IcceDevice_S *dev = NewIcceDev(ICCE_LINK_DISCONNECTED, appId);
    ASSERT_NE(dev, nullptr);
    uint8_t link = 0;

    if (variant == 0 || variant == 1) {
        // 主动建链：无效 appId 上报失败，合法 appId 只发请求
        IcceClientStmCall(dev, Ev(ICCE_ON_USER_CONNECT));
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbCnt, variant == 0 ? 1 : 0);
        if (variant == 0) {
            EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
        }
    } else if (variant == 2) {
        // 链路连上且服务请求发出：进入链路已连
        link = SSAP_CONNECT_STATE_CONNECTED;
        IcceClientStmCall(dev, Ev(ICCE_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, ICCE_LINK_CONNECTED);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 3) {
        // 链路连上但服务请求投递失败：不迁移
        MakePostTaskFail();
        link = SSAP_CONNECT_STATE_CONNECTED;
        IcceClientStmCall(dev, Ev(ICCE_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else {
        // 链路断开：带原因上报并保持未链接
        link = SSAP_CONNECT_STATE_DISCONNECTED;
        IcceClientStmCall(dev, Ev(ICCE_ON_LINK_STATE_CHANGE, &link, NLSTK_ERRCODE_FAIL));
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_FAIL);
    }
}

INSTANTIATE_TEST_SUITE_P(LinkDisconnected, IcceStmTest, Values(0, 1, 2, 3, 4));

TEST_P(IcceStmTest, LinkConnectedMatrix)
{
    // 链路已连态矩阵：服务回调读端口成败、断链与未定义事件
    int variant = GetParam();
    IcceDevice_S *dev = NewIcceDev(ICCE_LINK_CONNECTED);
    ASSERT_NE(dev, nullptr);
    uint8_t link = SSAP_CONNECT_STATE_DISCONNECTED;

    if (variant == 0 || variant == 1) {
        // 服务回调到达：读端口属性，读失败时上报任务失败
        if (variant == 1) {
            MakePostTaskFail();
        }
        IcceClientStmCall(dev, Ev(ICCE_ON_GET_SERVICE_CBK));
        EXPECT_EQ(dev->state, ICCE_SERVICE_FOUND);
        EXPECT_EQ(g_stateCbCnt, variant == 1 ? 1 : 0);
        if (variant == 1) {
            EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
        }
    } else if (variant == 2) {
        // 底层断链：退回未链接并上报
        IcceClientStmCall(dev, Ev(ICCE_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].cur, ICCE_DISCONNECTED);
    } else {
        // 未定义事件：不迁移不上报
        IcceClientStmCall(dev, Ev(ICCE_ON_USER_CONNECT));
        EXPECT_EQ(dev->state, ICCE_LINK_CONNECTED);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(LinkConnected, IcceStmTest, Values(0, 1, 2, 3));

TEST_P(IcceStmTest, ServiceFoundAndConnectedMatrix)
{
    // 服务发现与已连接态矩阵：读回调推进、断链与用户断开
    int variant = GetParam();
    IcceDevice_S *dev = NewIcceDev((variant <= 1) ? ICCE_SERVICE_FOUND : ICCE_DEV_CONNECTED);
    ASSERT_NE(dev, nullptr);
    uint8_t link = SSAP_CONNECT_STATE_DISCONNECTED;

    if (variant == 0) {
        // 端口属性读回调到达：上报已连接
        IcceClientStmCall(dev, Ev(ICCE_ON_READ_PROPERTY_CBK));
        EXPECT_EQ(dev->state, ICCE_DEV_CONNECTED);
        ASSERT_EQ(g_stateCbCnt, 1);
        EXPECT_EQ(g_stateCbs[0].cur, ICCE_CONNECTED);
    } else if (variant == 1) {
        // 服务发现期断链：退回未链接并上报
        IcceClientStmCall(dev, Ev(ICCE_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].prev, ICCE_CONNECTING);
    } else if (variant == 2) {
        // 已连接收到用户断开：退回未链接并上报
        IcceClientStmCall(dev, Ev(ICCE_ON_USER_DISCONNECT));
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].prev, ICCE_CONNECTED);
    } else {
        // 已连接收到底层断链：退回未链接并上报
        IcceClientStmCall(dev, Ev(ICCE_ON_LINK_STATE_CHANGE, &link));
        EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].prev, ICCE_CONNECTED);
    }
}

INSTANTIATE_TEST_SUITE_P(ServiceFoundConnected, IcceStmTest, Values(0, 1, 2, 3));

TEST_F(IcceStmTest, StateCbkNullGuardKeepsTransition)
{
    // 未注册状态回调时各迁移只改状态不崩溃，注册后恢复上报
    NLSTK_IcceClientCallBack_S empty = {0};
    IcceSetUserCbk(&empty);

    IcceDevice_S *dev = NewIcceDev(ICCE_SERVICE_FOUND);
    ASSERT_NE(dev, nullptr);
    IcceClientStmCall(dev, Ev(ICCE_ON_READ_PROPERTY_CBK));
    EXPECT_EQ(dev->state, ICCE_DEV_CONNECTED);
    EXPECT_EQ(g_stateCbCnt, 0);

    NLSTK_IcceClientCallBack_S cbk = {0};
    cbk.connectStateChangeCbk = CaptureStateCbk;
    IcceSetUserCbk(&cbk);
    IcceClientStmCall(dev, Ev(ICCE_ON_USER_DISCONNECT));
    EXPECT_EQ(dev->state, ICCE_LINK_DISCONNECTED);
    EXPECT_EQ(g_stateCbCnt, 1);
}

TEST_F(IcceStmTest, ConnectedDeviceNumCountsFourStates)
{
    // 连接中及以上四态计入已连接设备数
    uint8_t states[] = {ICCE_DEV_CONNECTED, ICCE_SERVICE_FOUND, ICCE_LINK_CONNECTED, ICCE_APPID_REGISTERING,
        ICCE_APPID_UNREGISTERED, ICCE_LINK_DISCONNECTED};
    for (uint8_t state : states) {
        ASSERT_NE(NewIcceDev(state), nullptr);
    }
    EXPECT_EQ(IcceGetConnectedDeviceNum(), 4);
}

TEST_F(IcceStmTest, ConnectTaskGuardsAndCreate)
{
    // 连接内层任务：空指针拒绝；陌生地址建档并触发注册流程
    IcceConnectTask(nullptr);
    EXPECT_EQ(IcceFindDeviceByAddr(&g_addr), nullptr);

    IcceConnectTask(&g_addr);
    IcceDevice_S *dev = IcceFindDeviceByAddr(&g_addr);
    ASSERT_NE(dev, nullptr);
    EXPECT_EQ(dev->state, ICCE_APPID_REGISTERING);
    EXPECT_EQ(g_stateCbCnt, 1);
}
