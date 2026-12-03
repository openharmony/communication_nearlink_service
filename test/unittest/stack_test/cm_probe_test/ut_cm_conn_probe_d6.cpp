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

#include <vector>

#include "gtest/gtest.h"
#include "securec.h"

#include "cm.h"
#include "cm_api.h"
#include "cm_def.h"
#include "cm_dli_mocker.h"
#include "cm_errno.h"
#include "cm_inner_api.h"
#include "cm_logic_link_api.h"
#include "cm_trans_channel_api.h"
#include "cm_util_test.h"
#include "dli_errno.h"
#include "dli_event_struct.h"
#include "dli_opcode.h"
#include "sle_connect_param.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {

namespace {
const uint16_t PROBE_ACTIVE_HANDLE = 0x3042;
const uint16_t PROBE_PASSIVE_HANDLE = 0x3047;

struct LinkStateRecord {
    uint16_t lcid;
    uint8_t result;
};

std::vector<LinkStateRecord> g_linkRecords;
std::vector<uint8_t> g_channelStates;
std::vector<std::pair<uint16_t, uint8_t>> g_updateRecords;
int g_remoteReqCount = 0;
int g_featureVersionCount = 0;
uint16_t g_featureVersionCompanyId = 0;
int g_setRxDataFilterCount = 0;
CM_AcbSubrateCbParam_S g_acbSubrateRecord = {};

void ProbeLinkStateCbk(CM_LogicLinkState_S *state)
{
    if (state == nullptr) {
        return;
    }
    g_linkRecords.push_back({state->lcid, state->result});
}

void ProbeTransChannelCbk(CM_TransChannelStateList_S *state)
{
    if (state == nullptr || state->channelVector == nullptr) {
        return;
    }
    for (uint32_t i = 0; i < state->channelVector->size; i++) {
        CM_TransChan_S *chan = (CM_TransChan_S *)SDF_VectorElementAt(state->channelVector, i);
        if (chan == nullptr) {
            return;
        }
        g_channelStates.push_back(state->result);
    }
}

void ProbeConnUpdateCbk(CM_ConnectUpdateParamRsp_S *param)
{
    if (param == nullptr) {
        return;
    }
    g_updateRecords.push_back({param->lcid, param->result});
}

void ProbeRemoteReqCbk(CM_ConnectRemoteUpdateParamReq_S *param)
{
    if (param == nullptr) {
        return;
    }
    g_remoteReqCount++;
}

void ProbeFeatureVersionCbk(CM_ReadRemoteFeatureVersionRsp_S *param)
{
    if (param == nullptr) {
        return;
    }
    g_featureVersionCount++;
    g_featureVersionCompanyId = param->companyId;
}

void ProbeSetRxDataFilterCbk(CM_SetRxDataFilterRsp_S *param)
{
    if (param == nullptr) {
        return;
    }
    g_setRxDataFilterCount++;
}

void ProbeSetPhyCbk(CM_SetPhyRsp_S *param)
{
    if (param == nullptr) {
        return;
    }
}

void ProbeSetAcbSubrateCbk(CM_AcbSubrateCbParam_S *param)
{
    if (param == nullptr) {
        return;
    }
    g_acbSubrateRecord = *param;
}

void ProbeReqAcbSubrateCbk(CM_AcbSubrateCbParam_S *param)
{
    if (param == nullptr) {
        return;
    }
    g_acbSubrateRecord = *param;
}

void ClearProbeRecords(void)
{
    g_linkRecords.clear();
    g_channelStates.clear();
    g_updateRecords.clear();
    g_remoteReqCount = 0;
    g_featureVersionCount = 0;
    g_featureVersionCompanyId = 0;
    g_setRxDataFilterCount = 0;
    g_acbSubrateRecord = {};
    UT_CM_TestNormalReset();
}

template <typename T>
inline void ProbeCompleteEvt(uint16_t cbkCmdOpcode, T &eventParameter, uint8_t status = DLI_SUCCESS)
{
    DLI_ExecuteCmdRetParam cmdParam = {
        .cmdOpcode = cbkCmdOpcode,
        .size = sizeof(T),
        .eventParameter = &eventParameter,
    };
    UT_CM_MockDliCmdExecuteCbk(&cmdParam, status);
}

size_t StateCountWithResult(uint8_t result)
{
    size_t count = 0;
    for (const auto &record : g_linkRecords) {
        if (record.result == result) {
            count++;
        }
    }
    return count;
}

void RegisterProbeCbks(bool withSubrate)
{
    CM_ConnectCbks_S cbks = {};
    cbks.connRemoteUpdateParamReqCbk = ProbeRemoteReqCbk;
    cbks.connUpdateParamCbk = ProbeConnUpdateCbk;
    cbks.readRemoteFeatureVersionCbk = ProbeFeatureVersionCbk;
    cbks.setPhyCbk = ProbeSetPhyCbk;
    cbks.setRxDataFilterCbk = ProbeSetRxDataFilterCbk;
    if (withSubrate) {
        cbks.setAcbSubrateCbk = ProbeSetAcbSubrateCbk;
        cbks.reqAcbSubrateCbk = ProbeReqAcbSubrateCbk;
    }
    EXPECT_EQ(CM_RegConnectCbks(&cbks), CM_SUCCESS);

    CM_LogicLinkCbks_S linkCbks = {};
    linkCbks.moduleId = CM_MODULE_SSAP;
    linkCbks.logicLinkCbk = ProbeLinkStateCbk;
    EXPECT_EQ(CM_RegLogicLinkListener(&linkCbks), CM_SUCCESS);

    CM_LogicLinkCbks_S sentinelCbks = {};
    sentinelCbks.moduleId = CM_MODULE_ADPT;
    sentinelCbks.logicLinkCbk = UT_CM_ServiceConnectStateCbk;
    EXPECT_EQ(CM_RegLogicLinkListener(&sentinelCbks), CM_SUCCESS);
    EXPECT_EQ(CM_RegTransChannelListener(ProbeTransChannelCbk), CM_SUCCESS);
}

void ProbeSetNormalParam(CM_ConnectSetParamReq_S &setParam, bool enableFilterPolicy)
{
    setParam.enableFilterPolicy = enableFilterPolicy;
    setParam.scanInterval = SLE_SCAN_INTERVAL;
    setParam.scanWindow = SLE_SCAN_WINDOW;
    setParam.initiatingPhys = SLE_INITIATE_PHYS;
    setParam.gtNegotiate = SLE_NEGOTIATE;
    setParam.minInterval = SLE_CONNECTION_INTERVAL_MIN;
    setParam.maxInterval = SLE_CONNECTION_INTERVAL_MIN;
    setParam.timeout = SLE_SUPERVISION_TIMEOUT;
}

// 发起主动连接并注入连接完成事件，返回连接完成后的链路状态记录
void EstablishActiveConnection(uint16_t handle, uint8_t role)
{
    CM_ConnectSetParamReq_S setParam = { 0 };
    ProbeSetNormalParam(setParam, true);
    EXPECT_EQ(CM_ConnectSetParamReq(&setParam), CM_SUCCESS);

    SLE_Addr_S addr = { 0 };
    UT_CM_GenDifferentAddress(&addr, handle);
    CM_ConnectParamReq_S connParam = { 0 };
    connParam.localIndex = CM_CONNECT_LOCAL_INDEX_0;
    connParam.version = CM_CONNECT_VERSION_1_0;
    (void)memcpy_s(&connParam.addr, sizeof(SLE_Addr_S), &addr, sizeof(SLE_Addr_S));
    EXPECT_EQ(CM_ConnectEstablishReq(&connParam), CM_SUCCESS);

    UT_CM_SetNodeRole(role);
    UT_CM_SleConnectCompleteEvt(handle, DLI_SUCCESS, CM_CONN_COMPLETE_SCAN);
}
} // namespace

class UT_CM_CONN_PROBE_D6 : public testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    virtual void SetUp()
    {
        EXPECT_EQ(CM_Init(), CM_SUCCESS);
        ClearProbeRecords();
        UT_CM_GetTestConnectListClear();
    }

    virtual void TearDown()
    {
        CM_UnRegTransChannelListener();
        CM_DeInit();
        ClearProbeRecords();
        UT_CM_GetTestConnectListClear();
    }
};

/*
 * @tc.desc: 主动扫描建链完整时序：发起连接后注入连接完成事件，G/T两种角色下
 *   链路进入已连接、三个固定传输通道激活；关闭过滤策略路径同样建链成功；
 *   本端广播被动建链路径收敛到同一连接完成处理
 */
TEST_F(UT_CM_CONN_PROBE_D6, ConnProbeEstablishScanAndAdv)
{
    RegisterProbeCbks(false);

    // G角色主动建链
    EstablishActiveConnection(PROBE_ACTIVE_HANDLE, CM_G_NODE);
    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 1U);
    CM_LogicLinkState_S link = UT_CM_GetLogicLinkState(PROBE_ACTIVE_HANDLE);
    EXPECT_EQ(link.lcid, PROBE_ACTIVE_HANDLE);
    EXPECT_EQ(link.result, CM_LINK_STATE_CONNECTED);
    EXPECT_TRUE(StateCountWithResult(CM_LINK_STATE_CONNECTED) >= 1);
    EXPECT_EQ(g_channelStates.size(), 3U);
    for (uint8_t state : g_channelStates) {
        EXPECT_EQ(state, CM_TRANS_CHANNEL_STATE_ACTIVATED);
    }
    CM_LogicLink_S logicLink = { 0 };
    EXPECT_EQ(CM_GetLogicLinkByLcid(PROBE_ACTIVE_HANDLE, &logicLink), CM_SUCCESS);
    EXPECT_EQ(logicLink.role, CM_G_NODE);

    // T角色主动建链
    const uint16_t secondHandle = PROBE_ACTIVE_HANDLE + 1;
    EstablishActiveConnection(secondHandle, CM_T_NODE);
    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 2U);
    EXPECT_EQ(UT_CM_GetLogicLinkState(secondHandle).result, CM_LINK_STATE_CONNECTED);
    EXPECT_EQ(CM_GetLogicLinkByLcid(secondHandle, &logicLink), CM_SUCCESS);
    EXPECT_EQ(logicLink.role, CM_T_NODE);

    // 关闭过滤策略后建链（地址直接携带在请求中）
    const uint16_t thirdHandle = PROBE_ACTIVE_HANDLE + 2;
    CM_ConnectSetParamReq_S setParam = { 0 };
    ProbeSetNormalParam(setParam, false);
    EXPECT_EQ(CM_ConnectSetParamReq(&setParam), CM_SUCCESS);
    SLE_Addr_S addr = { 0 };
    UT_CM_GenDifferentAddress(&addr, thirdHandle);
    CM_ConnectParamReq_S connParam = { 0 };
    connParam.localIndex = CM_CONNECT_LOCAL_INDEX_0;
    connParam.version = CM_CONNECT_VERSION_1_0;
    (void)memcpy_s(&connParam.addr, sizeof(SLE_Addr_S), &addr, sizeof(SLE_Addr_S));
    EXPECT_EQ(CM_ConnectEstablishReq(&connParam), CM_SUCCESS);
    UT_CM_SetNodeRole(CM_G_NODE);
    UT_CM_SleConnectCompleteEvt(thirdHandle, DLI_SUCCESS, CM_CONN_COMPLETE_SCAN);
    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 3U);

    // 被动广播建链
    UT_CM_SleConnectCompleteEvt(PROBE_PASSIVE_HANDLE, DLI_SUCCESS, CM_CONN_COMPLETE_ADV);
    CM_LogicLinkState_S passiveLink = UT_CM_GetLogicLinkState(PROBE_PASSIVE_HANDLE);
    EXPECT_EQ(passiveLink.lcid, PROBE_PASSIVE_HANDLE);
    EXPECT_EQ(passiveLink.connCompleteType, CM_CONN_COMPLETE_ADV);
}

/*
 * @tc.desc: 连接参数更新时序：本端发起更新由底层命令完成事件回流驱动回调；
 *   对端发起更新请求触发请求回调并自动回复
 */
TEST_F(UT_CM_CONN_PROBE_D6, ConnProbeUpdateParamSequence)
{
    RegisterProbeCbks(false);
    EstablishActiveConnection(PROBE_ACTIVE_HANDLE, CM_G_NODE);
    ClearProbeRecords();

    // 本端发起参数更新：底层命令完成后回调收到结果
    CM_ConnectUpdateParamReq_S param = { 0 };
    SLE_Addr_S addr = { 0 };
    UT_CM_GenDifferentAddress(&addr, PROBE_ACTIVE_HANDLE);
    param.version = CM_CONNECT_VERSION_1_0;
    param.localIndex = CM_CONNECT_LOCAL_INDEX_0;
    (void)memcpy_s(&param.addr, sizeof(SLE_Addr_S), &addr, sizeof(SLE_Addr_S));
    param.intervalMin = UT_CM_CONN_INTERAL;
    param.intervalMax = UT_CM_CONN_INTERAL;
    param.txRxInterval = UT_CM_CONN_EVENT_IFS;
    param.eventInterval = UT_CM_CONN_EVENT_IFS;
    param.maxLatency = UT_CM_CONN_MAX_LATENCY;
    param.supervisionTimeout = UT_CM_CONN_SUPERVISION_TIMEOUT;
    param.systemTimeUnit = UT_CM_CONN_TIME_UNIT;
    param.txRxFlag = 1;
    EXPECT_EQ(CM_ConnectUpdateParamReq(&param), CM_SUCCESS);
    ASSERT_EQ(g_updateRecords.size(), 1U);
    EXPECT_EQ(g_updateRecords[0].first, PROBE_ACTIVE_HANDLE);
    EXPECT_EQ(UT_CM_GetLogicLinkState(PROBE_ACTIVE_HANDLE).result, CM_LINK_STATE_CONNECTED);

    // 对端发起参数更新请求：收到请求回调且回复完成事件无异常
    DLI_RemoteConnParamReqEvt reqEvt = { 0 };
    reqEvt.connHandle = PROBE_ACTIVE_HANDLE;
    reqEvt.connIntervalMin = UT_CM_CONN_INTERAL;
    reqEvt.connIntervalMax = UT_CM_CONN_INTERAL;
    reqEvt.maxLatency = UT_CM_CONN_MAX_LATENCY;
    reqEvt.supervisionTimeout = UT_CM_CONN_SUPERVISION_TIMEOUT;
    ProbeCompleteEvt(DLI_CBK_REMOTE_CONNECT_PARAM_REQ, reqEvt);
    EXPECT_EQ(g_remoteReqCount, 1);

    CM_TestDLI_UndefinedEvt replyEvt = { 0 };
    ProbeCompleteEvt(DLI_CBK_REMOTE_CONNECT_PARAM_REQ_REPLY, replyEvt);
    EXPECT_EQ(UT_CM_GetLogicLinkState(PROBE_ACTIVE_HANDLE).result, CM_LINK_STATE_CONNECTED);
}

/*
 * @tc.desc: 断链完整时序：发起断连后底层断链事件回流，链路移除、
 *   三个固定通道释放并通知已断开
 */
TEST_F(UT_CM_CONN_PROBE_D6, ConnProbeDisconnectSequence)
{
    RegisterProbeCbks(false);
    EstablishActiveConnection(PROBE_ACTIVE_HANDLE, CM_G_NODE);
    ClearProbeRecords();

    SLE_Addr_S addr = { 0 };
    UT_CM_GenDifferentAddress(&addr, PROBE_ACTIVE_HANDLE);
    CM_DisconnectParamReq_S disParam = {};
    (void)memcpy_s(&disParam.addr, sizeof(SLE_Addr_S), &addr, sizeof(SLE_Addr_S));
    disParam.discReason = CM_DISC_REASON_REMOTE_USER_TERMINATED;
    EXPECT_EQ(CM_ConnectReleaseReq(&disParam), CM_SUCCESS);

    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 0U);
    EXPECT_TRUE(StateCountWithResult(CM_LINK_STATE_DISCONNECTED) >= 1);
    EXPECT_EQ(g_channelStates.size(), 3U);
    for (uint8_t state : g_channelStates) {
        EXPECT_EQ(state, CM_TRANS_CHANNEL_STATE_RELEASED);
    }
}

/*
 * @tc.desc: 建链失败路径：命令超时经完成事件回流驱动链路回到断开状态；
 *   参数非法作为完成事件携带的失败状态同样驱动断开
 */
TEST_F(UT_CM_CONN_PROBE_D6, ConnProbeConnectFailPaths)
{
    RegisterProbeCbks(false);

    const uint16_t failHandle = PROBE_ACTIVE_HANDLE + 0x10;
    CM_ConnectSetParamReq_S setParam = { 0 };
    // 白名单模式预置全0空地址链路，产品对空地址失败不通知；改用直连模式走真实地址通知
    ProbeSetNormalParam(setParam, false);
    EXPECT_EQ(CM_ConnectSetParamReq(&setParam), CM_SUCCESS);
    SLE_Addr_S addr = { 0 };
    UT_CM_GenDifferentAddress(&addr, failHandle);
    CM_ConnectParamReq_S connParam = { 0 };
    connParam.localIndex = CM_CONNECT_LOCAL_INDEX_0;
    connParam.version = CM_CONNECT_VERSION_1_0;
    (void)memcpy_s(&connParam.addr, sizeof(SLE_Addr_S), &addr, sizeof(SLE_Addr_S));
    EXPECT_EQ(CM_ConnectEstablishReq(&connParam), CM_SUCCESS);

    // 命令超时：断链错误码回流
    UT_CM_TestNormalReset();
    UT_CM_SleConnectCompleteCommandErrorEvt(failHandle, DLI_COMMAND_TIMEOUT);
    EXPECT_TRUE(StateCountWithResult(CM_LINK_STATE_DISCONNECTED) >= 1);
    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 0U);

    // 完成事件携带失败状态：链路回到断开状态
    const uint16_t failHandle2 = PROBE_ACTIVE_HANDLE + 0x11;
    UT_CM_GenDifferentAddress(&addr, failHandle2);
    (void)memcpy_s(&connParam.addr, sizeof(SLE_Addr_S), &addr, sizeof(SLE_Addr_S));
    EXPECT_EQ(CM_ConnectEstablishReq(&connParam), CM_SUCCESS);
    DLI_ConnectionCompleteEvt failEvt = { 0 };
    failEvt.connHandle = failHandle2;
    failEvt.status = DLI_INVALID_PARAMETERS;
    DLI_ExecuteCmdRetParam cmdParam = {
        .cmdOpcode = DLI_CBK_CONNECT,
        .size = sizeof(failEvt),
        .eventParameter = &failEvt,
    };
    UT_CM_MockDliCmdExecuteCbk(&cmdParam, DLI_SUCCESS);
    EXPECT_TRUE(StateCountWithResult(CM_LINK_STATE_DISCONNECTED) >= 1);
    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 0U);
}

/*
 * @tc.desc: 并发连接公开接口：背景连接增删清与直接连接增删在同步调度下返回成功，
 *   背景地址注入连接完成后进入已连接
 */
TEST_F(UT_CM_CONN_PROBE_D6, ConnProbeBackgroundAndDirectApi)
{
    RegisterProbeCbks(false);

    const uint16_t bgHandle = PROBE_ACTIVE_HANDLE + 0x20;
    SLE_Addr_S bgAddr = { 0 };
    UT_CM_GenDifferentAddress(&bgAddr, bgHandle);
    CM_BgConnAddrParam_S bgParam = {};
    bgParam.addr = bgAddr;
    bgParam.isBypass = false;
    EXPECT_EQ(CM_BackgroundConnectAdd(CM_MODULE_ADPT, 1, &bgParam), CM_SUCCESS);
    UT_CM_SetNodeRole(CM_G_NODE);
    UT_CM_SleConnectCompleteEvt(bgHandle, DLI_SUCCESS, CM_CONN_COMPLETE_SCAN);
    EXPECT_TRUE(StateCountWithResult(CM_LINK_STATE_CONNECTED) >= 1);
    EXPECT_EQ(CM_BackgroundConnectRemove(CM_MODULE_ADPT, &bgAddr), CM_SUCCESS);
    EXPECT_EQ(CM_BackgroundConnectClear(CM_MODULE_ADPT), CM_SUCCESS);

    const uint16_t directHandle = PROBE_ACTIVE_HANDLE + 0x21;
    SLE_Addr_S directAddr = { 0 };
    UT_CM_GenDifferentAddress(&directAddr, directHandle);
    CM_DirectConnAddrParam_S directParam = {};
    directParam.addr = directAddr;
    directParam.frameType = 0;
    EXPECT_EQ(CM_DirectConnectAdd(CM_MODULE_SSAP, &directParam), CM_SUCCESS);
    UT_CM_SleConnectCompleteEvt(directHandle, DLI_SUCCESS, CM_CONN_COMPLETE_SCAN);
    EXPECT_EQ(CM_DirectConnectRemove(CM_MODULE_SSAP, &directAddr, CM_DISC_REASON_REMOTE_USER_TERMINATED),
        CM_SUCCESS);
    // 背景地址从列表移除不拆除已建链路（产品语义），sentinel 侧仍保留该链路
    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 1U);
    CM_DisconnectParamReq_S bgDisc = {};
    (void)memcpy_s(&bgDisc.addr, sizeof(SLE_Addr_S), &bgAddr, sizeof(SLE_Addr_S));
    bgDisc.discReason = CM_DISC_REASON_REMOTE_USER_TERMINATED;
    EXPECT_EQ(CM_ConnectReleaseReq(&bgDisc), CM_SUCCESS);
    EXPECT_EQ(UT_CM_GetTestConnectListSize(), 0U);
}

/*
 * @tc.desc: 接入层回调族：读远端版本/特性注入后上层收到结果，读特性联动数据长度变更；
 *   设置接收过滤与子速率事件按链路命中上报
 */
TEST_F(UT_CM_CONN_PROBE_D6, ConnProbeAccessDliCallbackFamily)
{
    RegisterProbeCbks(true);
    EstablishActiveConnection(PROBE_ACTIVE_HANDLE, CM_G_NODE);
    ClearProbeRecords();

    // 读远端版本：回调收到厂商编号
    UT_CM_SleConnectReadRemoteVersion(PROBE_ACTIVE_HANDLE);
    EXPECT_EQ(g_featureVersionCount, 1);
    EXPECT_EQ(g_featureVersionCompanyId, UT_CM_COMPANY_ID);

    // 读远端特性：特性回调后联动设置数据长度与本端特性读取
    UT_CM_SleConnectReadFeatures(PROBE_ACTIVE_HANDLE);
    EXPECT_EQ(g_featureVersionCount, 2);

    // 设置接收过滤完成事件：回调收到结果
    DLI_SetRxDataFilterEvt filterEvt = { 0 };
    filterEvt.connHandle = PROBE_ACTIVE_HANDLE;
    ProbeCompleteEvt(DLI_CBK_SET_RX_DATA_FILTER, filterEvt);
    EXPECT_EQ(g_setRxDataFilterCount, 1);

    // 子速率设置完成事件：链路命中时回调携带子速率参数
    CM_SetACBSubrateParam subrateParam = {};
    subrateParam.addr = { 0 };
    UT_CM_GenDifferentAddress(&subrateParam.addr, PROBE_ACTIVE_HANDLE);
    subrateParam.subrate = 3;
    subrateParam.subrateMax = 4;
    subrateParam.maxLatency = 1;
    subrateParam.continuationNum = 1;
    subrateParam.supervisionTimeout = 100;
    UT_CM_SleSetAcbSubrateCbkEvt(PROBE_ACTIVE_HANDLE, &subrateParam);
    EXPECT_EQ(g_acbSubrateRecord.subrate, subrateParam.subrate);

    // 子速率请求事件：回调携带请求参数
    g_acbSubrateRecord = {};
    UT_CM_SleReqAcbSubrateCbkEvt(PROBE_ACTIVE_HANDLE, &subrateParam);
    EXPECT_EQ(g_acbSubrateRecord.subrate, subrateParam.subrate);

    // 数据长度变更事件：链路仍保持连接
    UT_CM_SleConnectSetDataLen(PROBE_ACTIVE_HANDLE);
    EXPECT_EQ(UT_CM_GetLogicLinkState(PROBE_ACTIVE_HANDLE).result, CM_LINK_STATE_CONNECTED);
}
} // namespace
} // namespace
} // namespace
