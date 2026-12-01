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

#include "hid_def.h"
#include "hid_client_init.h"
#include "hid_type.h"
#include "hid_stm.h"
#include "hid_common.h"
#include "hid_client.h"
#include "hid_utils.h"
#include "hid_client_api.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS;

extern "C" {
void HidFreeHidInformation(void *ptr);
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

struct HidStateRecord {
    HidConnectState_E cur;
    HidConnectState_E prev;
    NLSTK_Errcode_E err;
};
HidStateRecord g_stateCbs[MAX_RECORD];
int g_stateCbCnt;
int g_readCnt;
HidPropertyType_E g_readType;
int g_notifyCnt;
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

int32_t RegisterRealApp()
{
    int32_t appId = -1;
    NLSTK_SsapAppClientCb_S cbk = {0};
    if (NLSTK_SsapClientRegApp(&appId, &cbk, &g_addr) != NLSTK_ERRCODE_SUCCESS) {
        return -1;
    }
    return appId;
}

void ResetCapture()
{
    g_stateCbCnt = 0;
    g_readCnt = 0;
    g_notifyCnt = 0;
    g_postCnt = 0;
    (void)memset_s(g_stateCbs, sizeof(g_stateCbs), 0, sizeof(g_stateCbs));
}

void CaptureStateCbk(SLE_Addr_S *addr, HidConnectState_E cur, HidConnectState_E prev, NLSTK_Errcode_E err)
{
    if (g_stateCbCnt < MAX_RECORD) {
        g_stateCbs[g_stateCbCnt] = {cur, prev, err};
    }
    g_stateCbCnt++;
}

void CaptureReadCbk(SLE_Addr_S *addr, HidPropertyType_E type, void *value, NLSTK_Errcode_E ret)
{
    g_readCnt++;
    g_readType = type;
}

void CaptureWriteCbk(SLE_Addr_S *addr, HidPropertyType_E type, NLSTK_Errcode_E ret) {}

void CaptureNotifyCbk(SLE_Addr_S *addr, HidPropertyType_E type, void *value)
{
    g_notifyCnt++;
}

// 按给定状态造一台设备并登记；向量析构交给模块自身的释放函数
HidDevice_S *NewHidDev(uint8_t state)
{
    HidDevice_S *dev = (HidDevice_S *)SDF_MemZalloc(sizeof(HidDevice_S));
    if (dev == nullptr) {
        return nullptr;
    }
    (void)memcpy_s(&dev->addr, sizeof(SLE_Addr_S), &g_addr, sizeof(SLE_Addr_S));
    dev->appId = HID_INVALID_APPID;
    dev->state = state;
    SDF_Traits reportTraits = {.dtor = HidFreeReport};
    dev->report = SDF_CreateVector(reportTraits);
    SDF_Traits handleTraits = {.dtor = SDF_MemFree};
    dev->service.indexHandle = SDF_CreateVector(handleTraits);
    if (dev->report == nullptr || dev->service.indexHandle == nullptr || !HidAddDevice(dev)) {
        return nullptr;
    }
    return dev;
}

void AddReport(HidDevice_S *dev, uint8_t reportId, uint8_t reportType, uint16_t handle)
{
    HidReport_S *report = (HidReport_S *)SDF_MemZalloc(sizeof(HidReport_S));
    ASSERT_NE(report, nullptr);
    report->reportId = reportId;
    report->reportType = reportType;
    report->reportHandle = handle;
    ASSERT_TRUE(SDF_VectorEmplaceBack(dev->report, report));
}

void AddIndexHandle(HidDevice_S *dev, uint16_t handle)
{
    uint16_t *elem = (uint16_t *)SDF_MemZalloc(sizeof(uint16_t));
    ASSERT_NE(elem, nullptr);
    *elem = handle;
    ASSERT_TRUE(SDF_VectorEmplaceBack(dev->service.indexHandle, elem));
}

void EnableMultiRead()
{
    // 返回值受 DLI 注册层影响不作硬性门槛，多读位生效以写入为准
    EXPECT_EQ(CfgdbInit(), 0u);
    NLSTK_ManufacturerAbility_S ability = {};
    ability.ability[0] = 0x02;
    (void)NLSTK_CfgdbSetManufacturerAbility(&g_addr, &ability);
}
} // namespace

class HidStmTest : public TestWithParam<int> {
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
        HidEnable();

        HidClientCallBack_S cbk = {0};
        cbk.connectStateChangeCbk = CaptureStateCbk;
        cbk.readPropertyCbk = CaptureReadCbk;
        cbk.writePropertyCbk = CaptureWriteCbk;
        cbk.notifyPropertyCbk = CaptureNotifyCbk;
        HidSetUserCbk(&cbk);
        ResetCapture();
    }

    void TearDown() override
    {
        HidDisable();
        SSAP_DeInit();
        SSAP_LinkDeInit();
        TEST_StackScheduleDeInit();
        TEST_CM_DeInit();
    }

    void MakePostTaskFail()
    {
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(TEST_SchedulePostTaskStubFail);
    }

    HidStmParam_S Ev(int what, void *extData = nullptr)
    {
        return {.what = what, .extData = extData};
    }

    void AssertRemoved()
    {
        EXPECT_EQ(HidFindDeviceByAddr(&g_addr), nullptr);
        EXPECT_GE(g_stateCbCnt, 1);
    }
};

TEST_F(HidStmTest, UninitUserConnectEntersInit)
{
    // 未初始化收到连接请求：迁到初始化态并上报连接开始
    HidDevice_S *dev = NewHidDev(HID_STATE_UNINIT);
    ASSERT_NE(dev, nullptr);

    HidStateMachineCall(dev, Ev(HID_ON_USER_CONNECT));

    EXPECT_EQ(dev->state, HID_STATE_INIT);
    ASSERT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_stateCbs[0].cur, HID_CONNECTING);
    EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_SUCCESS);
}

TEST_P(HidStmTest, InitStateMatrix)
{
    // 初始化态矩阵：注册投递失败、非法与合法 appId 回调
    int variant = GetParam();
    HidDevice_S *dev = NewHidDev(HID_STATE_INIT);
    ASSERT_NE(dev, nullptr);
    int32_t appId = -1;

    if (variant == 0) {
        // 注册请求投递失败：上报断开并清理设备
        MakePostTaskFail();
        HidStateMachineCall(dev, Ev(HID_ON_USER_CONNECTING));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].cur, HID_DISCONNECTED);
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_TASK_FAIL);
    } else if (variant == 1) {
        // 注册回调带回非法 appId：上报断开并清理设备
        HidStateMachineCall(dev, Ev(HID_ON_REGISTER_APP, &appId));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_PARAM_ERR);
    } else {
        // 注册回调带回合法 appId：迁到建链态继续推进
        appId = RegisterRealApp();
        ASSERT_GE(appId, 0);
        HidStateMachineCall(dev, Ev(HID_ON_REGISTER_APP, &appId));
        EXPECT_EQ(dev->appId, appId);
        EXPECT_EQ(dev->state, HID_STATE_CREATE_LINK);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(InitState, HidStmTest, Values(0, 1, 2));

TEST_P(HidStmTest, CreateLinkStateMatrix)
{
    // 建链态矩阵：建链拒绝、链路通断、缺负载与主动断开
    int variant = GetParam();
    HidDevice_S *dev = NewHidDev(HID_STATE_CREATE_LINK);
    ASSERT_NE(dev, nullptr);
    uint8_t link = 0;

    if (variant == 0) {
        // appId 无效时建链同步拒绝：上报断开并清理设备
        HidStateMachineCall(dev, Ev(HID_ON_USER_CONNECTING));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].err, NLSTK_ERRCODE_PARAM_ERR);
    } else if (variant == 1) {
        // 链路事件缺负载：原状态不动
        HidStateMachineCall(dev, Ev(HID_ON_STATE_CHANGED));
        EXPECT_EQ(dev->state, HID_STATE_CREATE_LINK);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 2) {
        // 链路连上：进入服务发现
        link = SSAP_CONNECT_STATE_CONNECTED;
        HidStateMachineCall(dev, Ev(HID_ON_STATE_CHANGED, &link));
        EXPECT_EQ(dev->state, HID_STATE_GET_SERVICE);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 3) {
        // 链路断开：上报断开并清理设备
        link = SSAP_CONNECT_STATE_DISCONNECTED;
        HidStateMachineCall(dev, Ev(HID_ON_STATE_CHANGED, &link));
        AssertRemoved();
        EXPECT_EQ(g_stateCbs[0].cur, HID_DISCONNECTED);
    } else {
        // 未注册 appId 的主动断开：只记日志，状态不动
        HidStateMachineCall(dev, Ev(HID_ON_USER_DISCONNECT));
        EXPECT_EQ(dev->state, HID_STATE_CREATE_LINK);
        EXPECT_EQ(g_stateCbCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(CreateLink, HidStmTest, Values(0, 1, 2, 3, 4));

TEST_P(HidStmTest, DescAndIndexReadMatrix)
{
    // 描述符与索引读选择：多读开关、句柄构成与失败收口（本矩阵仅 0-4，其余参数系其他家族交叉实例化）
    int variant = GetParam();
    if (variant > 4) {
        GTEST_SKIP() << "param beyond matrix";
    }
    EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(CountingQueueStub);
    bool multiOn = (variant != 3);
    if (multiOn) {
        EnableMultiRead();
    }
    CfgdbGuard guard(multiOn);
    HidDevice_S *dev = NewHidDev(HID_STATE_READ_PROPERTY);
    ASSERT_NE(dev, nullptr);

    if (variant == 0 || variant == 3 || variant == 4) {
        // 描述符句柄存在且索引多于一个
        dev->service.descHandle = 0x20;
        AddIndexHandle(dev, 0x21);
        AddIndexHandle(dev, 0x22);
    } else if (variant == 1) {
        // 无描述符句柄，仅索引属性
        AddIndexHandle(dev, 0x21);
        AddIndexHandle(dev, 0x22);
    } else {
        // 只有描述符句柄：合并数量不足回退逐个读
        dev->service.descHandle = 0x20;
    }
    if (variant == 4) {
        MakePostTaskFail();
    }

    g_postCnt = 0;
    HidStateMachineCall(dev, Ev(HID_ON_USER_CONNECTING));

    if (variant == 0) {
        // 合并读一次投递，收口句柄取末位索引
        EXPECT_EQ(dev->lastReadHandle, 0x22);
        EXPECT_EQ(g_postCnt, 1);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 1) {
        EXPECT_EQ(dev->lastReadHandle, 0x22);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 2) {
        // 逐个读描述符不更新收口句柄
        EXPECT_EQ(dev->lastReadHandle, 0);
        EXPECT_EQ(g_postCnt, 1);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 3) {
        // 多读开关关：描述符与索引逐个读共三次投递
        EXPECT_EQ(dev->lastReadHandle, 0x22);
        EXPECT_EQ(g_postCnt, 3);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else {
        // 依赖调用失败：上报断开并清理设备
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(DescIndexRead, HidStmTest, Values(0, 1, 2, 3, 4));

// 构造一条报告索引属性回调负载：报告标识/类型/句柄/端口共八字节
void FillReportIndexProp(NLSTK_SsapClientReadPropertyInfo_S *prop, uint8_t *data, uint16_t handle)
{
    (void)memset_s(prop, sizeof(*prop), 0, sizeof(*prop));
    (void)memset_s(data, 8, 0, 8);
    prop->uuid = HidConvertUuidToStru(HID_REPORT_INDEX_UUID);
    prop->handle = handle;
    prop->value.len = 8;
    prop->value.data = data;
    data[0] = 0x01;
    data[1] = HID_INPUT_REPORT_TYPE;
    data[2] = (uint8_t)handle;               // HID_PARSE_TO_UINT16 小端序
    data[3] = (uint8_t)(handle >> 0x08);
}

TEST_P(HidStmTest, ReportInfoReadMatrix)
{
    // 报告信息读矩阵：报告数量、合并上限截断与解析失败
    int variant = GetParam();
    EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(CountingQueueStub); // 统计用例内投递数（variant 4 的失败桩在后面覆盖）
    bool multiOn = (variant != 2);
    if (multiOn) {
        EnableMultiRead();
    }
    CfgdbGuard guard(multiOn);
    HidDevice_S *dev = NewHidDev(HID_STATE_READ_PROPERTY);
    ASSERT_NE(dev, nullptr);
    dev->lastReadHandle = 0x50;

    // 预摆既有报告；新报告由本次索引回调解析追加
    if (variant == 1 || variant == 2) {
        AddReport(dev, 0x02, HID_INPUT_REPORT_TYPE, 0x51);
    } else if (variant == 3) {
        for (uint16_t handle = 0x51; handle <= 0x60; handle++) {
            AddReport(dev, 0x02, HID_INPUT_REPORT_TYPE, handle);
        }
    }
    uint8_t data[8];
    NLSTK_SsapClientReadPropertyInfo_S prop;
    FillReportIndexProp(&prop, data, 0x50);
    HidReadPropertyMsg_S readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};
    if (variant == 4) {
        MakePostTaskFail();
    } else if (variant == 5) {
        prop.value.len = 4;
    }

    g_postCnt = 0;
    HidStateMachineCall(dev, Ev(HID_ON_READ_PROPERTY, &readMsg));

    if (variant == 0) {
        // 仅一个报告：逐个读一次投递
        EXPECT_EQ(dev->lastReadHandle, 0x50);
        EXPECT_EQ(g_postCnt, 1);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 1 || variant == 2) {
        EXPECT_EQ(dev->lastReadHandle, 0x50);
        if (variant == 2) {
            EXPECT_EQ(g_postCnt, 2);
        }
        EXPECT_EQ(g_stateCbCnt, 0);
    } else if (variant == 3) {
        // 报告数量超出合并上限：截到上限，收口取第十六个报告句柄
        EXPECT_EQ(dev->lastReadHandle, 0x60);
        EXPECT_EQ(g_stateCbCnt, 0);
    } else {
        // 解析或依赖调用失败：上报断开并清理设备
        AssertRemoved();
    }
}

INSTANTIATE_TEST_SUITE_P(ReportInfoRead, HidStmTest, Values(0, 1, 2, 3, 4, 5));

TEST_P(HidStmTest, ConnectedReadCbkMatrix)
{
    // 已连接态读回调：报告、描述符、工作状态与未知属性
    int variant = GetParam();
    HidDevice_S *dev = NewHidDev(HID_STATE_CONNECTED);
    ASSERT_NE(dev, nullptr);
    AddReport(dev, 0x01, HID_INPUT_REPORT_TYPE, 0x31);
    uint8_t data[4] = {0x22, 0x01, 0x02, 0x03};
    NLSTK_SsapClientReadPropertyInfo_S prop;
    (void)memset_s(&prop, sizeof(prop), 0, sizeof(prop));
    prop.value.data = data;
    prop.value.len = 4;
    prop.handle = 0x31;
    HidReadPropertyMsg_S readMsg = {.property = &prop, .ret = NLSTK_ERRCODE_SUCCESS};

    if (variant == 0) {
        // 输入报告：更新报告值并上报读取结果
        prop.uuid = HidConvertUuidToStru(HID_INPUT_REPORT_UUID);
        HidStateMachineCall(dev, Ev(HID_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(g_readCnt, 1);
        EXPECT_EQ(g_readType, HID_INPUT_REPORT_INFO);
    } else if (variant == 1) {
        // 描述符：上报类型与格式描述
        prop.uuid = HidConvertUuidToStru(HID_REPORT_MAP_UUID);
        HidStateMachineCall(dev, Ev(HID_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(g_readCnt, 1);
        EXPECT_EQ(g_readType, HID_TYPE_AND_FORMAT_DESC);
    } else if (variant == 2) {
        // 工作状态：上报状态字节
        prop.uuid = HidConvertUuidToStru(HID_WORK_STATE_UUID);
        HidStateMachineCall(dev, Ev(HID_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(g_readCnt, 1);
        EXPECT_EQ(g_readType, HID_WORK_STATUS_INDICATION);
    } else {
        // 未知属性：不上报
        prop.uuid = HidConvertUuidToStru(0xFFFF);
        HidStateMachineCall(dev, Ev(HID_ON_READ_PROPERTY, &readMsg));
        EXPECT_EQ(g_readCnt, 0);
    }
}

INSTANTIATE_TEST_SUITE_P(ConnectedReadCbk, HidStmTest, Values(0, 1, 2, 3));

TEST_F(HidStmTest, FreeHidInformationToleratesNull)
{
    // 空指针直接释放不崩溃
    HidFreeHidInformation(nullptr);
    HidFreeWriteParam(nullptr);
    HidFreeReport(nullptr);

    HidInformation_S *info = (HidInformation_S *)SDF_MemZalloc(sizeof(HidInformation_S));
    ASSERT_NE(info, nullptr);
    info->reportInfo = (HidReportInfo_S *)SDF_MemZalloc(sizeof(HidReportInfo_S));
    ASSERT_NE(info->reportInfo, nullptr);
    HidFreeHidInformation(info);
    SUCCEED();
}

TEST_F(HidStmTest, ReadPropertyApiGuards)
{
    // 读属性入口防御：空地址、越界类型、报告类属性缺标识均被拒绝
    HidReportIdAndType_S idAndType = {.reportId = 1, .reportType = HID_INPUT_REPORT_TYPE};
    EXPECT_EQ(HidReadProperty(nullptr, HID_INPUT_REPORT_INFO, &idAndType), NLSTK_ERRCODE_POINTER_NULL);
    EXPECT_EQ(HidReadProperty(&g_addr, HID_PROPERTY_TYPE_BUFF, nullptr), NLSTK_ERRCODE_PARAM_ERR);
    EXPECT_EQ(HidReadProperty(&g_addr, HID_INPUT_REPORT_INFO, nullptr), NLSTK_ERRCODE_POINTER_NULL);
    EXPECT_EQ(HidReadProperty(&g_addr, HID_WORK_STATUS_INDICATION, nullptr), NLSTK_ERRCODE_SUCCESS);
}

TEST_F(HidStmTest, BlockedApiTimeoutAndFail)
{
    // 阻塞式接口超时与失败：向上返回对应错误码
    HidInformation_S *info = nullptr;
    HidFreeFunc freeFunc = nullptr;
    SLE_Addr_S *addrs = nullptr;
    size_t num = 0;

    EXPECT_CALL(scheduleMock, SchedulePostTaskBlocked).WillRepeatedly(Return(NLSTK_ERRCODE_TASK_TIMEOUT));
    EXPECT_EQ(HidGetInformation(&g_addr, &info, &freeFunc), NLSTK_ERRCODE_TASK_TIMEOUT);
    EXPECT_EQ(HidGetConnectedDevice(&addrs, &num, &freeFunc), NLSTK_ERRCODE_TASK_TIMEOUT);

    EXPECT_EQ(HidGetInformation(nullptr, &info, &freeFunc), NLSTK_ERRCODE_POINTER_NULL);
    EXPECT_EQ(HidGetInformation(&g_addr, nullptr, &freeFunc), NLSTK_ERRCODE_POINTER_NULL);
    EXPECT_EQ(HidGetConnectedDevice(nullptr, &num, &freeFunc), NLSTK_ERRCODE_POINTER_NULL);

    EXPECT_CALL(scheduleMock, SchedulePostTaskBlocked).WillRepeatedly(TEST_SchedulePostTaskBlockedStubFail);
    EXPECT_EQ(HidGetInformation(&g_addr, &info, &freeFunc), NLSTK_ERRCODE_TASK_FAIL);
    TEST_RunQueueStubSchedule();
}

TEST_F(HidStmTest, ConnectStateInnerMapping)
{
    // 连接状态查询：未建档/未初始化按断开报，已连接按连接报，其余按连接中报
    HidGetConnStateParam_S param;
    (void)memset_s(&param, sizeof(param), 0, sizeof(param));
    (void)memcpy_s(&param.addr, sizeof(SLE_Addr_S), &g_addr, sizeof(SLE_Addr_S));

    HidGetConnectStateInner(&param);
    EXPECT_EQ(param.state, HID_DISCONNECTED);

    uint8_t states[] = {HID_STATE_UNINIT, HID_STATE_CONNECTED, HID_STATE_CREATE_LINK};
    uint8_t expect[] = {HID_DISCONNECTED, HID_CONNECTED, HID_CONNECTING};
    for (size_t i = 0; i < sizeof(states); i++) {
        HidDevice_S *dev = NewHidDev(states[i]);
        ASSERT_NE(dev, nullptr);
        HidGetConnectStateInner(&param);
        EXPECT_EQ(param.state, expect[i]);
        HidRemoveDevice(&g_addr);
    }
}

TEST_F(HidStmTest, CbkNullGuardsAndDelivery)
{
    // 回调未注册时模块内部上报全部静默，注册后恢复上报
    HidClientCallBack_S empty = {0};
    HidSetUserCbk(&empty);
    HidReadCbk(&g_addr, HID_INPUT_REPORT_INFO, nullptr, NLSTK_ERRCODE_SUCCESS);
    HidWriteCbk(&g_addr, HID_INPUT_REPORT_INFO, NLSTK_ERRCODE_SUCCESS);
    HidNotifyCbk(&g_addr, HID_INPUT_REPORT_INFO, nullptr);
    HidStateChangeCbk(&g_addr, HID_CONNECTED, HID_CONNECTING, NLSTK_ERRCODE_SUCCESS);
    EXPECT_EQ(g_stateCbCnt, 0);

    HidClientCallBack_S cbk = {0};
    cbk.connectStateChangeCbk = CaptureStateCbk;
    cbk.readPropertyCbk = CaptureReadCbk;
    cbk.notifyPropertyCbk = CaptureNotifyCbk;
    HidSetUserCbk(&cbk);
    HidStateChangeCbk(&g_addr, HID_CONNECTED, HID_CONNECTING, NLSTK_ERRCODE_SUCCESS);
    HidReadCbk(&g_addr, HID_INPUT_REPORT_INFO, nullptr, NLSTK_ERRCODE_SUCCESS);
    EXPECT_EQ(g_stateCbCnt, 1);
    EXPECT_EQ(g_readCnt, 1);
}

TEST_F(HidStmTest, DeviceNumAndListByState)
{
    // 按连接状态统计与罗列设备：只取匹配状态，目标容量不足时截断
    HidDevice_S *devs[3];
    uint8_t states[] = {HID_STATE_CONNECTED, HID_STATE_CONNECTED, HID_STATE_INIT};
    for (size_t i = 0; i < sizeof(states); i++) {
        devs[i] = NewHidDev(states[i]);
        ASSERT_NE(devs[i], nullptr);
    }

    EXPECT_EQ(HidGetDeviceNum(HID_STATE_CONNECTED), 2);
    EXPECT_EQ(HidGetDeviceNum(HID_STATE_INIT), 1);

    EXPECT_FALSE(HidGetDevices(HID_STATE_CONNECTED, nullptr, 2));
    SLE_Addr_S addrs[1];
    EXPECT_TRUE(HidGetDevices(HID_STATE_CONNECTED, addrs, 1));
    EXPECT_EQ(memcmp(&addrs[0], &g_addr, sizeof(SLE_Addr_S)), 0);
}

TEST_F(HidStmTest, ConnectInnerCreatesAndReuses)
{
    // 连接内层任务：陌生地址建档，重复调用不重复建档
    SLE_Addr_S strange = {.type = PUBLIC_ADDRESS, .addr = {0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F}};
    HidConnectInner(&strange);
    HidDevice_S *dev = HidFindDeviceByAddr(&strange);
    ASSERT_NE(dev, nullptr);
    EXPECT_EQ(dev->state, HID_STATE_INIT);

    HidConnectInner(&strange);
    EXPECT_EQ(HidGetDeviceNum(HID_STATE_INIT), 1);
}

TEST_F(HidStmTest, PropertyTypeUuidTable)
{
    // 属性类型查表：标准与小端序表项命中各自类型，未知名落空
    EXPECT_EQ(HidGetPropertyTypeByUuid(HID_REPORT_MAP_UUID), HID_TYPE_AND_FORMAT_DESC);
    EXPECT_EQ(HidGetPropertyTypeByUuid(HID_WORK_STATE_UUID), HID_WORK_STATUS_INDICATION);
    EXPECT_EQ(HidGetPropertyTypeByUuid(HID_REPORT_INDEX_UUID), HID_REPORT_INDEX_INFO);
    EXPECT_EQ(HidGetPropertyTypeByUuid(HID_INPUT_REPORT_UUID), HID_INPUT_REPORT_INFO);
    EXPECT_EQ(HidGetPropertyTypeByUuid(HID_OUTPUT_REPORT_UUID_PEN), HID_OUTPUT_REPORT_INFO);
    EXPECT_EQ(HidGetPropertyTypeByUuid(HID_FEATURE_REPORT_UUID), HID_FEATURE_REPORT_INFO);
    EXPECT_EQ(HidGetPropertyTypeByUuid(0xFFFF), HID_PROPERTY_TYPE_BUFF);
}

TEST_F(HidStmTest, ValueConvertMatrix)
{
    // 值转换：工作状态取单字节；报告值拷贝数据；空值与未知类型返回空
    uint8_t workStatus = 0x64;
    NLSTK_VariableData_S *val = HidValueConvert(HID_WORK_STATUS_INDICATION, &workStatus);
    ASSERT_NE(val, nullptr);
    EXPECT_EQ(val->len, 1);
    EXPECT_EQ(val->data[0], 0x64);
    SDF_MemFree(val->data);
    SDF_MemFree(val);

    HidReportInfo_S report = {};
    report.reportInfoValue.len = 0;
    EXPECT_EQ(HidValueConvert(HID_OUTPUT_REPORT_INFO, &report), nullptr);

    uint8_t buf[2] = {0x01, 0x02};
    report.reportInfoValue.len = 2;
    report.reportInfoValue.data = buf;
    val = HidValueConvert(HID_FEATURE_REPORT_INFO, &report);
    ASSERT_NE(val, nullptr);
    EXPECT_EQ(val->len, 2);
    SDF_MemFree(val->data);
    SDF_MemFree(val);

    EXPECT_EQ(HidValueConvert(HID_REPORT_INDEX_INFO, nullptr), nullptr);
}
