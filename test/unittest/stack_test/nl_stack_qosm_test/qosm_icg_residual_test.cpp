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

#include "nl_stack_qosm_test_mock.h"
#include "cm_errno.h"
#include "qosm_autorate_common.h"
#include "qosm_errno.h"
#include "qosm_icg_mgr.h"

class UT_QOSM_ICG_RESIDUAL_TEST : public testing::Test {
protected:
    void SetUp()
    {
        TestResetMock();
        TestApplyConfig(1, 0);
        TestParamNotifyCoexist(QOSM_MAX_BITRATE, QOS_DUTY_CYCLE_100P);
        QOSM_AutorateSetDspOn(true);
    }

    void TearDown()
    {
        QOSM_AutorateSetDspOn(false);
        g_useDelayParamTimer = false;
        QOSM_ICGMgrDisable();
        TestApplyConfig(1, 0);
        TestParamNotifyCoexist(QOSM_MAX_BITRATE, QOS_DUTY_CYCLE_100P);
    }

    static void SetUpTestCase()
    {
        QOSM_ICGMgrEnable();
        TestRegisterCallback();
    }

    static void TearDownTestCase()
    {
        TestUnregisterCallback();
        QOSM_ICGMgrDisable();
    }
};

static void ConfigureIcg(uint8_t qosId)
{
    TestSetAudioAutorateParam(qosId, QOS_LEVEL_3);
    TestAddParamCbk(qosId, CM_ICB_STATE_IOG_CREATED, CM_ICB_SUCCESS, 2);
}

static void ConnectToLabelStage(uint8_t qosId)
{
    ConfigureIcg(qosId);
    TestAddConnection(qosId);
}

static void SendConfigCbk(uint8_t qosId, uint32_t errorCode, uint8_t channelCnt)
{
    CM_ICBConnection icbConn = {};
    icbConn.state = CM_ICB_STATE_IOG_CREATED;
    icbConn.errorCode = static_cast<CM_ICBErrorCode>(errorCode);
    icbConn.id = qosId;
    icbConn.gHandle = 0xA2;
    icbConn.channelCnt = channelCnt;
    CM_ICBChannel channel[2] = {};
    channel[0].lcid = g_lcid1;
    channel[0].connHandle = g_connHandle1;
    channel[1].lcid = g_lcid2;
    channel[1].connHandle = g_connHandle2;
    icbConn.channel = channel;
    g_icbCbk.connectionCbk(&icbConn);
}

static void SendRemoveParamCbk(uint8_t qosId, uint32_t errorCode)
{
    CM_ICBConnection icbConn = {};
    icbConn.state = CM_ICB_STATE_IOG_REMOVED;
    icbConn.errorCode = static_cast<CM_ICBErrorCode>(errorCode);
    icbConn.id = qosId;
    g_icbCbk.connectionCbk(&icbConn);
}

static void SendLinkStateCbk(uint8_t qosId, CM_ICBConnectionState state, uint32_t errorCode, uint8_t channelCnt)
{
    CM_ICBConnection icbConn = {};
    icbConn.state = state;
    icbConn.errorCode = static_cast<CM_ICBErrorCode>(errorCode);
    icbConn.id = qosId;
    icbConn.gHandle = 0xA2;
    icbConn.channelCnt = channelCnt;
    CM_ICBChannel channel[2] = {};
    channel[0].lcid = g_lcid1;
    channel[0].connHandle = g_connHandle1;
    channel[0].direction = 1;
    channel[1].lcid = g_lcid2;
    channel[1].connHandle = g_connHandle2;
    channel[1].direction = 1;
    icbConn.channel = channel;
    g_icbCbk.connectionCbk(&icbConn);
}

/*
 * @tc.desc: 删参在途时再次设置参数只暂存新参数，等删参事件返回后静默替换
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetParamWhileRemovingDefersNewParam)
{
    TestConnectIcg(g_qosId);
    QOSM_ICGMgrRemoveParam((void *)(uintptr_t)g_qosId);
    EXPECT_EQ(g_removedParam.id, g_qosId);

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_4);
    EXPECT_EQ(g_paramCbk[1].state, 0);
    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_4);

    SendRemoveParamCbk(g_qosId, CM_ICB_SUCCESS);
    EXPECT_EQ(g_paramCbk[1].state, QOSM_PARAM_REMOVED);
    EXPECT_EQ(g_paramCbk[1].result, 0);
    EXPECT_EQ(g_settedAutorateParam.id, g_qosId);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_EQ(icgInfo->qosParam->qosLevel, QOS_LEVEL_4);
}

/*
 * @tc.desc: 已设参但未建链的ICG换参数：先删旧参数，删参完成后下发新参数且不回调调用方
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetParamWithoutCreatedLinkSwapsParam)
{
    ConfigureIcg(g_qosId);
    ASSERT_EQ(g_paramCbk[0].result, 0);

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    EXPECT_EQ(g_removedParam.id, g_qosId);
    SendRemoveParamCbk(g_qosId, CM_ICB_SUCCESS);
    EXPECT_EQ(g_settedAutorateParam.id, g_qosId);
    EXPECT_EQ(g_paramCbk[1].state, 0);
    EXPECT_NE(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 媒体流换参数时芯片删参失败，直接销毁旧ICG并下发新参数
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetMediaParamRemoveFailSwapsImmediately)
{
    TestSetOtherParam(g_qosId, QOSM_QOSINDEX_OTHERS, 8, false);
    TestAddParamCbk(g_qosId, CM_ICB_STATE_IOG_CREATED, CM_ICB_SUCCESS, 2);
    g_removeParamRet = CM_FAIL;

    TestSetOtherParam(g_qosId, QOSM_QOSINDEX_OTHERS, 8, false);
    EXPECT_EQ(g_paramCbk[1].state, 0);
    EXPECT_NE(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 换参数时芯片删参失败，直接销毁旧ICG并下发新参数，不回调删参结果
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetParamRemoveFailSwapsImmediately)
{
    ConfigureIcg(g_qosId);
    g_removeParamRet = CM_FAIL;

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    EXPECT_EQ(g_paramCbk[1].state, 0);
    EXPECT_NE(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 删参事件防御：没有删参请求时的删除事件被忽略，未知QOS的删除事件按失败回调
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, RemoveParamEventGuards)
{
    TestConnectIcg(g_qosId);
    SendRemoveParamCbk(g_qosId, CM_ICB_SUCCESS);
    EXPECT_EQ(g_paramCbk[1].state, 0);

    SendRemoveParamCbk(9, CM_ICB_SUCCESS);
    EXPECT_EQ(g_paramCbk[1].qosId, 9);
    EXPECT_NE(g_paramCbk[1].result, 0);
}

/*
 * @tc.desc: 芯片删参失败时按失败回调调用方，并清理ICG
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, RemoveParamEventFailReported)
{
    TestConnectIcg(g_qosId);
    QOSM_ICGMgrRemoveParam((void *)(uintptr_t)g_qosId);

    SendRemoveParamCbk(g_qosId, CM_ICB_FAILED);
    EXPECT_EQ(g_paramCbk[1].state, QOSM_PARAM_REMOVED);
    EXPECT_NE(g_paramCbk[1].result, 0);
    EXPECT_EQ(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: label下发阶段直接换参数：复位在途建链但不发断链命令，删参完成后下发新参数
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetParamDuringLabelPhaseRestarts)
{
    ConnectToLabelStage(g_qosId);
    ASSERT_EQ(g_labelParam.icbCnt, 2);

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    EXPECT_EQ(g_removedParam.id, g_qosId);
    EXPECT_EQ(g_disconnectParam.channelCnt, 0);
    EXPECT_EQ(g_timerParam[QOSM_TEST_DELAY_PARAM_TIMER].callback, nullptr);

    SendRemoveParamCbk(g_qosId, CM_ICB_SUCCESS);
    EXPECT_NE(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 链路已建链时换参数：起延时删参定时器并逐条断开既有链路
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetParamWhileConnectingDelaysAndDisconnects)
{
    ConnectToLabelStage(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, true, false);
    g_useDelayParamTimer = true;

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    EXPECT_EQ(g_timerParam[QOSM_TEST_DELAY_PARAM_TIMER].args, (void *)(uintptr_t)g_qosId);
    EXPECT_EQ(g_disconnectParam.channelCnt, 1);
    EXPECT_EQ(g_disconnectChannel[0].connHandle, g_connHandle2);

    TestFireTimer(QOSM_TEST_DELAY_PARAM_TIMER);
    EXPECT_EQ(g_removedParam.id, g_qosId);
    SendRemoveParamCbk(g_qosId, CM_ICB_SUCCESS);
    EXPECT_EQ(g_paramCbk[1].result, 0);
}

/*
 * @tc.desc: 延时删参在途时重复设置参数，以最后一次下发的参数为准完成换参
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetParamRepeatedWhileDelayedUsesLatestParam)
{
    ConnectToLabelStage(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, true, false);
    g_useDelayParamTimer = true;

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    ASSERT_NE(g_timerParam[QOSM_TEST_DELAY_PARAM_TIMER].callback, nullptr);

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_4);
    TestFireTimer(QOSM_TEST_DELAY_PARAM_TIMER);
    EXPECT_EQ(g_removedParam.id, g_qosId);
    SendRemoveParamCbk(g_qosId, CM_ICB_SUCCESS);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_EQ(icgInfo->qosParam->qosLevel, QOS_LEVEL_4);
}

/*
 * @tc.desc: 换参数时丢弃暂存的建链任务，并按失败回调该批链路
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetParamDropsPendingConnection)
{
    TestConnectIcg(g_qosId);
    TestQualityCbk(g_connHandle1, 10, -40, 0, 0);
    TestAddConnection(g_qosId);
    ASSERT_EQ(g_timerParam[QOSM_TEST_DELAY_CONN_TIMER].args, (void *)(uintptr_t)g_qosId);

    g_useDelayParamTimer = true;
    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
}

/*
 * @tc.desc: 全部链路断开后删参失败：直接销毁ICG，避免残留
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, AllLinksGoneRemoveFailDestroysIcg)
{
    TestConnectIcg(g_qosId);
    g_removeParamRet = CM_FAIL;

    TestDisconnectCbk(g_qosId, g_lcid1, g_connHandle1, CM_LINK_ICB, CM_ICB_SUCCESS);
    TestDisconnectCbk(g_qosId, g_lcid2, g_connHandle2, CM_LINK_ICB, CM_ICB_SUCCESS);
    EXPECT_EQ(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 组内建链超时按整组失败处理：复位全部链路、发起删参并回调失败
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, AddConnectionTimeoutFailsGroup)
{
    ConnectToLabelStage(g_qosId);
    ASSERT_NE(g_timerParam[QOSM_TEST_ADD_CONN_TIMER].callback, nullptr);

    TestFireTimer(QOSM_TEST_ADD_CONN_TIMER);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
    EXPECT_EQ(g_removedParam.id, g_qosId);
}

/*
 * @tc.desc: 组建链期间一条链路被异步断开：先按单链路失败回调，不发起删参；
 *           剩余链路label成功后下发芯片建链，命令失败则整组按失败回调并发起删参
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, AcbDisconnectThenChipAddFailFailsGroup)
{
    g_addConnectionRet = CM_FAIL;
    ConnectToLabelStage(g_qosId);

    TestDisconnectCbk(g_qosId, g_lcid1, g_connHandle1, CM_LINK_ACB, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 1);
    EXPECT_EQ(g_removedParam.id, 0);

    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, true, false);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
    EXPECT_EQ(g_removedParam.id, g_qosId);
}

/*
 * @tc.desc: label下发阶段上报失败触发重试，重试时重新下发单条链路的label
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, LabelSettingRetryResendsLabel)
{
    ConnectToLabelStage(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, false, false);
    ASSERT_NE(g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].callback, nullptr);

    TestFireTimer(QOSM_TEST_RETRY_CONN_TIMER);
    EXPECT_EQ(g_labelParam.icbCnt, 1);
    EXPECT_EQ(g_labelIcb[0].connHandle, g_connHandle1);
    EXPECT_NE(g_timerParam[QOSM_TEST_ADD_CONN_TIMER].callback, nullptr);
}

/*
 * @tc.desc: 重试定时器携带过期参数时直接返回：未知QOS或链路序号越界不重下发；
 *           同批链路超过重试上限后不再重新起定时器
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, RetryTimerStaleArgsAndGiveUp)
{
    ConnectToLabelStage(g_qosId);

    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, false, false);
    ASSERT_NE(g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].callback, nullptr);
    g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].args = (void *)(uintptr_t)((9 << QOSM_QOSID_OFFSET) | 0);
    TestFireTimer(QOSM_TEST_RETRY_CONN_TIMER);

    TestDisconnectCbk(g_qosId, g_lcid1, g_connHandle1, CM_LINK_ACB, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 1);

    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, false, false);
    ASSERT_NE(g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].callback, nullptr);
    g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].args = (void *)(uintptr_t)((g_qosId << QOSM_QOSID_OFFSET) | 7);
    TestFireTimer(QOSM_TEST_RETRY_CONN_TIMER);

    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, false, false);
    EXPECT_EQ(g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].callback, nullptr);
}

/*
 * @tc.desc: 组内链路连续建链失败：先为失败链路起重试定时器，
 *           另一条也在重试中时不重复起定时器，全部超过上限后整组失败
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, RetryChainFailsGroupAfterAllLinksExhausted)
{
    ConnectToLabelStage(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, true, false);

    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, false, false);
    ASSERT_NE(g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].callback, nullptr);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, false, false);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, false, false);
    EXPECT_NE(g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].callback, nullptr);

    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, false, false);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
}

/*
 * @tc.desc: 组建链期间收到同步链路断链事件：先记录，等整组建链完成后再补一条删除回调
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, IcbdDisconnectEventReportedAfterGroupSuccess)
{
    ConnectToLabelStage(g_qosId);
    TestDisconnectCbk(g_qosId, g_lcid1, g_connHandle1, CM_LINK_ICB, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connCbk[0].state, 0);

    TestEstablishedCbk(g_qosId, g_lcid1, g_connHandle1, true);
    TestEstablishedCbk(g_qosId, g_lcid2, g_connHandle2, true);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_EQ(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
    EXPECT_EQ(g_connCbkLink[0].connHandle, g_connHandle1);
    EXPECT_EQ(g_connCbk[1].state, QOSM_CONNECTION_DELETED);
    EXPECT_EQ(g_connCbk[1].result, 0);
    EXPECT_EQ(g_connCbkLink[2].connHandle, g_connHandle1);
}

/*
 * @tc.desc: 组内只剩当前链路在组建链时收到异步断链：先收敛建链流程，再按失败回调该链路
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, AcbDisconnectOnlyCurrentCompletesGroup)
{
    ConnectToLabelStage(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, true, false);
    TestEstablishedCbk(g_qosId, g_lcid1, g_connHandle1, true);

    TestDisconnectCbk(g_qosId, g_lcid2, g_connHandle2, CM_LINK_ACB, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 1);
    EXPECT_EQ(g_connCbkLink[0].connHandle, g_connHandle2);
}

/*
 * @tc.desc: 自动调参多次回调中任意一次失败则整次设参失败并清理ICG
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, ConfigCallbackAccumulatesFailure)
{
    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    for (uint8_t i = 0; i < 6; i++) {
        SendConfigCbk(g_qosId, CM_ICB_SUCCESS, 2);
    }
    EXPECT_EQ(g_paramCbk[0].state, 0);

    SendConfigCbk(g_qosId, CM_ICB_FAILED, 2);
    EXPECT_EQ(g_paramCbk[0].state, QOSM_PARAM_SETTED);
    EXPECT_NE(g_paramCbk[0].result, 0);
    EXPECT_EQ(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 设参回调携带的链路数与请求不一致时按失败处理
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, ConfigChannelCountMismatch)
{
    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    for (uint8_t i = 0; i < 7; i++) {
        SendConfigCbk(g_qosId, CM_ICB_SUCCESS, 0);
    }
    EXPECT_EQ(g_paramCbk[0].state, QOSM_PARAM_SETTED);
    EXPECT_NE(g_paramCbk[0].result, 0);
    EXPECT_EQ(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 设参回调对应的ICG不存在时按失败回调该QOS
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, ConfigUnknownIcgNotifiesFail)
{
    SendConfigCbk(9, CM_ICB_SUCCESS, 2);
    EXPECT_EQ(g_paramCbk[0].qosId, 9);
    EXPECT_NE(g_paramCbk[0].result, 0);
}

/*
 * @tc.desc: 建链事件防御：未知ICG、非法链路数、链路未发起建链、建链失败
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, SetupIcbPaths)
{
    ConfigureIcg(g_qosId);
    SendLinkStateCbk(g_qosId, CM_ICB_STATE_IOB_CREATED, CM_ICB_SUCCESS, 0);
    EXPECT_EQ(g_connCbk[0].state, 0);

    SendLinkStateCbk(g_qosId, CM_ICB_STATE_IOB_CREATED, CM_ICB_SUCCESS, 1);
    EXPECT_EQ(g_connCbk[0].state, 0);

    SendLinkStateCbk(9, CM_ICB_STATE_IOB_CREATED, CM_ICB_SUCCESS, 1);
    EXPECT_EQ(g_connCbk[0].qosId, 9);
    EXPECT_NE(g_connCbk[0].result, 0);

    TestAddConnection(g_qosId);
    SendLinkStateCbk(g_qosId, CM_ICB_STATE_IOB_CREATED, CM_ICB_FAILED, 1);
    EXPECT_NE(g_timerParam[QOSM_TEST_RETRY_CONN_TIMER].callback, nullptr);
}

/*
 * @tc.desc: 数据通路事件：未知ICG或芯片失败按失败回调，成功时逐条链路回调
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, DataPathEventPaths)
{
    SendLinkStateCbk(9, CM_ICB_STATE_ICB_DATA_PATH_SETUP, CM_ICB_SUCCESS, 1);
    EXPECT_NE(g_dataPathCbk[0].result, 0);

    ConfigureIcg(g_qosId);
    SendLinkStateCbk(g_qosId, CM_ICB_STATE_ICB_DATA_PATH_SETUP, CM_ICB_FAILED, 1);
    EXPECT_NE(g_dataPathCbk[0].result, 0);

    SendLinkStateCbk(g_qosId, CM_ICB_STATE_ICB_DATA_PATH_SETUP, CM_ICB_SUCCESS, 2);
    EXPECT_EQ(g_dataPathCbk[0].state, QOSM_DATAPATH_ADDED);
    EXPECT_EQ(g_dataPathCbk[0].result, 0);
    EXPECT_EQ(g_dataPathCbk[0].connHandle, g_connHandle2);

    SendLinkStateCbk(9, CM_ICB_STATE_ICB_DATA_PATH_REMOVED, CM_ICB_SUCCESS, 1);
    EXPECT_NE(g_dataPathCbk[1].result, 0);

    SendLinkStateCbk(g_qosId, CM_ICB_STATE_ICB_DATA_PATH_REMOVED, CM_ICB_FAILED, 1);
    EXPECT_NE(g_dataPathCbk[1].result, 0);
}

/*
 * @tc.desc: 组播建链成功后上报组成员ACB信息：无成员标识时跳过，
 *           扩展通道未注册时上报失败但不影响建链结果
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, ImgAcbInfoReportPaths)
{
    g_levelCnt = 2;
    QOSM_ICGMgrParam param = {};
    param.autorateParam.qosId = g_qosId;
    param.autorateParam.qosIndex = QOSM_QOSINDEX_CALL;
    param.autorateParam.supportedBitrate[0] = 64;
    param.autorateParam.supportedBitrate[1] = 32;
    param.autorateParam.supportedBitrateCnt = 2;
    param.autorateParam.bitrate = 64;
    param.autorateParam.linkCnt = 2;
    param.autorateParam.lcidCnt = 0;
    param.startParam.startLevel = QOS_LEVEL_1;
    param.startParam.startBand = QOS_BAND_2D4;
    param.startParam.startDutyCycle = QOS_DUTY_CYCLE_100P;
    param.startParam.levelCnt = 2;
    QOSM_ICGMgrSetAutorateParam(&param);
    TestAddParamCbk(g_qosId, CM_ICB_STATE_IMG_CREATED, CM_ICB_SUCCESS, 2);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_EQ(g_paramCbk[0].result, 0);
    EXPECT_FALSE(icgInfo->isImgAcbInfoReported);

    QOSM_ICGMgrDisable();
    TestSetCallParam(g_qosId);
    TestAddParamCbk(g_qosId, CM_ICB_STATE_IMG_CREATED, CM_ICB_SUCCESS, 2);
    icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_EQ(g_paramCbk[0].result, 0);
    EXPECT_FALSE(icgInfo->isImgAcbInfoReported);
}

/*
 * @tc.desc: 链路都已建链时重复建链请求按成功回调
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, AddConnectionForConnectedIcgReturnsSuccess)
{
    TestConnectIcg(g_qosId);
    TestAddConnection(g_qosId);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_EQ(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
    EXPECT_EQ(g_connCbk[0].bitrate, 160);
}

/*
 * @tc.desc: 组内链路仍在建链中时重复建链请求被忽略
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, AddConnectionDuringGroupConnectIgnored)
{
    ConnectToLabelStage(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    TestAddConnection(g_qosId);
    EXPECT_EQ(g_connCbk[0].state, 0);
}

/*
 * @tc.desc: 删除一条链路后重新建链：新批次只包含待重连链路，
 *           建链完成判定按批次序号隔离已成功链路
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, ReconnectDeletedLinkUsesNewConnectSeq)
{
    TestConnectIcg(g_qosId);
    TestDisconnectCbk(g_qosId, g_lcid1, g_connHandle1, CM_LINK_ICB, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connCbk[1].result, 0);

    TestAddConnection(g_qosId);
    EXPECT_EQ(g_labelParam.icbCnt, 1);
    EXPECT_EQ(g_labelIcb[0].connHandle, g_connHandle1);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    EXPECT_EQ(g_createParam.channelCnt, 1);
    EXPECT_EQ(g_createChannel[0].connHandle, g_connHandle1);

    TestEstablishedCbk(g_qosId, g_lcid1, g_connHandle1, true);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_EQ(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 1);
}

/*
 * @tc.desc: 延时删参超时后芯片删参失败：跳过等待事件，直接换参数重建ICG
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, DelayedParamTimeoutRemoveFailRebuilds)
{
    ConnectToLabelStage(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, true, false);
    g_useDelayParamTimer = true;
    g_removeParamRet = CM_FAIL;

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    ASSERT_NE(g_timerParam[QOSM_TEST_DELAY_PARAM_TIMER].callback, nullptr);
    TestFireTimer(QOSM_TEST_DELAY_PARAM_TIMER);
    EXPECT_EQ(g_paramCbk[1].state, 0);
    EXPECT_NE(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 删参在途时拒绝建链请求并按失败回调
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, AddConnectionWhileRemovingRejected)
{
    TestConnectIcg(g_qosId);
    QOSM_ICGMgrRemoveParam((void *)(uintptr_t)g_qosId);

    TestAddConnection(g_qosId);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
}

/*
 * @tc.desc: 删链防御：未知QOS和未建链的链路均按失败回调
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, DeleteConnectionInvalidPaths)
{
    TestDeleteConnection(9, g_connHandle1);
    EXPECT_EQ(g_connCbk[1].qosId, 9);
    EXPECT_NE(g_connCbk[1].result, 0);

    ConfigureIcg(g_qosId);
    TestDeleteConnection(g_qosId, g_connHandle1);
    EXPECT_EQ(g_connCbk[1].result != 0, true);
}

/*
 * @tc.desc: 删除暂存建链中的链路：按成功回调并整批清理暂存任务
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, DeletePendingConnectionClearsTask)
{
    TestConnectIcg(g_qosId);
    TestQualityCbk(g_connHandle1, 10, -40, 0, 0);
    TestAddConnection(g_qosId);

    TestDeleteConnection(g_qosId, g_connHandle1);
    EXPECT_EQ(g_connCbk[1].state, QOSM_CONNECTION_DELETED);
    EXPECT_EQ(g_connCbk[1].result, 0);
}

/*
 * @tc.desc: 频段切换事件按同步链路标识或异步链路标识匹配成员，
 *           收紧5G码率上限后补发一次码率约束通知
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, FreqBandMatchByLcidAndConnHandle)
{
    TestConnectIcg(g_qosId);
    CM_FreqBandSwitchParam bandParam = {};
    bandParam.connHandle = g_lcid2;
    bandParam.newFreqBand = QOS_BAND_5D8;
    g_freqBandListener(&bandParam);
    EXPECT_EQ(g_dfxBand, QOS_BAND_5D8);
    ASSERT_GT(g_bitrateCbkCnt, 0);
    EXPECT_EQ(g_bitrateCbk[0].direction, LEVEL_NONE);

    bandParam.connHandle = g_connHandle1;
    g_freqBandListener(&bandParam);
    EXPECT_EQ(g_dfxBand, QOS_BAND_5D8);
}

/*
 * @tc.desc: 远端不支持自动调参时下发label后直接建链，不再等待label上报
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, RemoteWithoutAutorateConnectsAfterLabel)
{
    g_supportAutorate = false;
    ConnectToLabelStage(g_qosId);

    EXPECT_EQ(g_labelParam.icbCnt, 2);
    EXPECT_EQ(g_createParam.channelCnt, 2);
    EXPECT_EQ(g_createChannel[0].connHandle, g_connHandle1);
    EXPECT_EQ(g_createChannel[1].connHandle, g_connHandle2);
}

/*
 * @tc.desc: 回调注册失败：频段监听注册失败或芯片回调注册失败均返回注册错误
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, RegisterCallbackFailures)
{
    QOSM_AutoRateCallback callback = {};
    g_listenFreqBandRet = CM_FAIL;
    EXPECT_EQ(QOSM_ICGMgrRegisterCallback(&callback), QOSM_REGISTER_CBK_ERR);

    g_listenFreqBandRet = CM_SUCCESS;
    g_registerCbkRet = CM_FAIL;
    EXPECT_EQ(QOSM_ICGMgrRegisterCallback(&callback), QOSM_REGISTER_CBK_ERR);

    g_registerCbkRet = CM_SUCCESS;
    TestRegisterCallback();
}

/*
 * @tc.desc: 模块去使能时清理未执行的暂存建链并回调失败
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, DisableReleasesPendingConnection)
{
    TestConnectIcg(g_qosId);
    TestQualityCbk(g_connHandle1, 10, -40, 0, 0);
    TestAddConnection(g_qosId);

    QOSM_ICGMgrDisable();
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_NE(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
    EXPECT_EQ(QOSM_FindQosIcbInfoByQosId(g_qosId), nullptr);
}

/*
 * @tc.desc: 降码率完成后执行暂存的建链任务：链路都已建链时直接按成功回调
 */
TEST_F(UT_QOSM_ICG_RESIDUAL_TEST, UpdateCompleteFlushesPendingConnection)
{
    TestConnectIcg(g_qosId);
    TestQualityCbk(g_connHandle1, 10, -40, 0, 0);
    ASSERT_EQ(g_bitrateCbkCnt, 1);
    TestAddConnection(g_qosId);
    ASSERT_EQ(g_timerParam[QOSM_TEST_DELAY_CONN_TIMER].args, (void *)(uintptr_t)g_qosId);

    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 6, CM_ICB_SUCCESS);
    TestUpdateParamCbk(g_qosId, g_lcid2, g_connHandle2, 6, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connCbk[0].state, QOSM_CONNECTION_ADDED);
    EXPECT_EQ(g_connCbk[0].result, 0);
    EXPECT_EQ(g_connCbk[0].linkCnt, 2);
    EXPECT_EQ(g_connCbk[0].bitrate, 96);
    EXPECT_EQ(g_bitrateCbk[g_bitrateCbkCnt - 1].direction, LEVEL_NONE);
}
