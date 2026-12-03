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
#include "qosm_autorate_notify.h"
#include "qosm_autorate_report.h"
#include "qosm_errno.h"
#include "qosm_icg_mgr.h"

class UT_QOSM_AUTORATE_RESIDUAL_TEST : public testing::Test {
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

static void RequestUpgrade(uint8_t qosId)
{
    (void)qosId;
    for (int i = 0; i < 8; i++) {
        TestQualityCbk(g_connHandle1, 90, -40, 0, 0);
        TestQualityCbk(g_connHandle2, 90, -40, 0, 0);
    }
    TestQualityCbk(g_connHandle1, 90, -40, 0, 0);
}

static void CompleteUpdate(uint8_t qosId, uint8_t labelId)
{
    TestUpdateParamCbk(qosId, g_lcid1, g_connHandle1, labelId, CM_ICB_SUCCESS);
    TestUpdateParamCbk(qosId, g_lcid2, g_connHandle2, labelId, CM_ICB_SUCCESS);
}

static void SendUpdateStateCbk(uint8_t qosId, uint32_t errorCode, uint8_t channelCnt)
{
    CM_ICBConnection icbConn = {};
    icbConn.state = CM_ICB_STATE_IMG_UPDATED;
    icbConn.errorCode = static_cast<CM_ICBErrorCode>(errorCode);
    icbConn.id = qosId;
    icbConn.gHandle = 0xA2;
    icbConn.channelCnt = channelCnt;
    CM_ICBChannel channel = {};
    channel.connHandle = g_connHandle1;
    channel.lcid = g_lcid1;
    channel.labelId = 4;
    icbConn.channel = &channel;
    g_icbCbk.connectionCbk(&icbConn);
}

static void ConnectCallIcg(uint8_t qosId)
{
    TestSetCallParam(qosId);
    TestAddParamCbk(qosId, CM_ICB_STATE_IMG_CREATED, CM_ICB_SUCCESS, 2);
    QOSM_AutorateSetDspOn(true);
    QOSM_AutoRateRecvMsgParam ability = {};
    ability.qosId = qosId;
    ability.qosIndex = QOSM_QOSINDEX_CALL;
    ability.msgType = NTF_VOICE_CALL_AUTORATE_ABILITY;
    QOSM_RecvAutoRateMsg(&ability);
    TestAddConnection(qosId);
    TestLabelReportCbk(qosId, g_lcid1, g_connHandle1, true, true);
    TestLabelReportCbk(qosId, g_lcid2, g_connHandle2, true, true);
    TestEstablishedCbk(qosId, g_lcid1, g_connHandle1, true);
    TestEstablishedCbk(qosId, g_lcid2, g_connHandle2, true);
    g_bitrateCbkCnt = 0;
    g_sendMsgCbkCnt = 0;
}

/*
 * @tc.desc: DSP重新上线时，参数更新在途的ICG不做码率约束补发
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, DspStatusSkipsBusyIcg)
{
    TestConnectIcg(g_qosId);
    TestQualityCbk(g_connHandle1, 10, -40, 0, 0);
    ASSERT_EQ(g_bitrateCbkCnt, 1);

    QOSM_DspStatusCbk(true);
    EXPECT_EQ(g_bitrateCbkCnt, 1);
}

/*
 * @tc.desc: DSP重新上线时，远端不支持自动调参的ICG不做码率约束补发
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, DspStatusSkipsRemoteWithoutAutorate)
{
    g_supportAutorate = false;
    TestConnectIcg(g_qosId);

    QOSM_DspStatusCbk(true);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
}

/*
 * @tc.desc: DSP重新上线时，组内还有链路在建链的ICG不做码率约束补发
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, DspStatusSkipsConnectingIcg)
{
    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    TestAddParamCbk(g_qosId, CM_ICB_STATE_IOG_CREATED, CM_ICB_SUCCESS, 2);
    TestAddConnection(g_qosId);
    ASSERT_EQ(g_labelParam.icbCnt, 2);
    g_bitrateCbkCnt = 0;

    QOSM_DspStatusCbk(true);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
}

/*
 * @tc.desc: 质量上报入口防御：空参数、码率回调未注册、未知句柄、非法档位数均不产生决策
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, QualityReportEntryGuards)
{
    QOSM_ICBQualityReport(nullptr);

    CM_ICBQuality quality = {};
    quality.icbType = CM_IOB;
    quality.connHandle = g_connHandle1;
    quality.ackRate = 10;
    quality.rssi = -40;
    TestUnregisterCallback();
    QOSM_ICBQualityReport(&quality);
    TestRegisterCallback();

    TestConnectIcg(g_qosId);
    quality.connHandle = 0xB9;
    QOSM_ICBQualityReport(&quality);
    EXPECT_EQ(g_bitrateCbkCnt, 0);

    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    icgInfo->levelCnt = 0;
    quality.connHandle = g_connHandle1;
    QOSM_ICBQualityReport(&quality);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
}

/*
 * @tc.desc: 降码率目标档不可用时沿档位链继续下探，选择更低且可用的档位
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, DowngradeSkipsUnavailableLevel)
{
    QOSM_ICGMgrParam param = {};
    param.autorateParam.qosId = g_qosId;
    param.autorateParam.qosIndex = QOSM_QOSINDEX_AUDIO;
    param.autorateParam.supportedBitrate[0] = 96;
    param.autorateParam.supportedBitrate[1] = 320;
    param.autorateParam.supportedBitrateCnt = 2;
    param.autorateParam.bitrate = 640;
    param.autorateParam.linkCnt = 2;
    param.autorateParam.lcidCnt = 2;
    param.autorateParam.lcid[0] = g_lcid1;
    param.autorateParam.lcid[1] = g_lcid2;
    param.startParam.startLevel = QOS_LEVEL_4;
    param.startParam.startBand = QOS_BAND_2D4;
    param.startParam.startDutyCycle = QOS_DUTY_CYCLE_100P;
    param.startParam.levelCnt = 8;
    g_levelCnt = 8;
    QOSM_ICGMgrSetAutorateParam(&param);
    TestAddParamCbk(g_qosId, CM_ICB_STATE_IOG_CREATED, CM_ICB_SUCCESS, 2);
    TestAddConnection(g_qosId);
    TestLabelReportCbk(g_qosId, g_lcid1, g_connHandle1, true, false);
    TestLabelReportCbk(g_qosId, g_lcid2, g_connHandle2, true, false);
    TestEstablishedCbk(g_qosId, g_lcid1, g_connHandle1, true);
    TestEstablishedCbk(g_qosId, g_lcid2, g_connHandle2, true);
    QOSM_AutorateSetDspOn(true);
    g_bitrateCbkCnt = 0;

    TestQualityCbk(g_connHandle1, 10, -40, 0, 0);
    ASSERT_EQ(g_bitrateCbkCnt, 1);
    EXPECT_EQ(g_bitrateCbk[0].direction, LEVEL_DOWN);
    EXPECT_EQ(g_bitrateCbk[0].qosLevel, QOS_LEVEL_1);
    EXPECT_EQ(g_bitrateCbk[0].downwardBitrate, 96);
    EXPECT_EQ(g_bitrateCbk[0].labelId, 1);
}

/*
 * @tc.desc: 当前档位为任意占空比时，升码率选择最低的可升级档位
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpgradePicksLowestHigherLevel)
{
    TestConnectIcgAtLevel(g_qosId, QOS_LEVEL_1);
    RequestUpgrade(g_qosId);

    EXPECT_EQ(g_updateParam.labelId, 4);
    EXPECT_EQ(g_updateParam.icbCnt, 2);
    CompleteUpdate(g_qosId, 4);
    ASSERT_NE(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);

    TestFireTimer(QOSM_TEST_UPGRADE_LABEL_TIMER);
    ASSERT_GE(g_bitrateCbkCnt, 1);
    EXPECT_EQ(g_bitrateCbk[0].direction, LEVEL_UP);
    EXPECT_EQ(g_bitrateCbk[0].downwardBitrate, 160);
}

/*
 * @tc.desc: 升码率时高于当前档的档位都不可用，则本轮不升档
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpgradeSkippedWhenNoHigherLevelAvailable)
{
    TestConnectIcgAtLevel(g_qosId, QOS_LEVEL_1);
    const uint16_t onlyCurrent[1] = { 96 };
    TestParamNotifyEarphone(onlyCurrent, 1);
    g_bitrateCbkCnt = 0;

    RequestUpgrade(g_qosId);
    EXPECT_EQ(g_updateParam.labelId, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 0);
    EXPECT_EQ(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);
}

/*
 * @tc.desc: 升码率要求ICG下所有链路都连续优秀，单条链路优秀不触发升档
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpgradeRequiresAllLinksExcellent)
{
    TestConnectIcg(g_qosId);
    for (int i = 0; i < 8; i++) {
        TestQualityCbk(g_connHandle1, 90, -40, 0, 0);
    }
    TestQualityCbk(g_connHandle1, 90, -40, 0, 0);
    EXPECT_EQ(g_updateParam.labelId, 0);

    for (int i = 0; i < 8; i++) {
        TestQualityCbk(g_connHandle2, 90, -40, 0, 0);
    }
    EXPECT_EQ(g_updateParam.labelId, 3);
}

/*
 * @tc.desc: 升码率等待窗口内收到降码率请求：结束升码率等待并转为芯片降档
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, ExecuteDecisionTerminatesUpLevelWindow)
{
    TestConnectIcg(g_qosId);
    RequestUpgrade(g_qosId);
    CompleteUpdate(g_qosId, 3);
    ASSERT_NE(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);

    EXPECT_TRUE(QOSM_ExecuteBitrateChangeDecision(g_connHandle1, QOSM_QOSINDEX_AUDIO, LEVEL_DOWN, QOS_LEVEL_1));
    EXPECT_EQ(g_bitrateCbk[g_bitrateCbkCnt - 1].direction, LEVEL_DOWN);
    EXPECT_EQ(g_bitrateCbk[g_bitrateCbkCnt - 1].downwardBitrate, 96);
    EXPECT_EQ(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);
    EXPECT_EQ(g_timerParam[QOSM_TEST_DOWNGRADE_LABEL_TIMER].args, (void *)(uintptr_t)g_qosId);
}

/*
 * @tc.desc: 外部码率变更请求防御：未知目标档位或DSP关闭时拒绝执行；
 *           同档位请求受理但不切档
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, ExecuteDecisionRejectsUnknownLevel)
{
    TestConnectIcg(g_qosId);
    EXPECT_FALSE(QOSM_ExecuteBitrateChangeDecision(g_connHandle1, QOSM_QOSINDEX_AUDIO, LEVEL_DOWN,
        static_cast<uint16_t>(QOS_LEVEL_7 + 8)));
    EXPECT_EQ(g_updateParam.labelId, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 0);

    QOSM_AutorateSetDspOn(false);
    EXPECT_FALSE(QOSM_ExecuteBitrateChangeDecision(g_connHandle1, QOSM_QOSINDEX_AUDIO, LEVEL_UP, QOS_LEVEL_4));
    QOSM_AutorateSetDspOn(true);

    EXPECT_TRUE(QOSM_ExecuteBitrateChangeDecision(g_connHandle1, QOSM_QOSINDEX_AUDIO, LEVEL_DOWN, QOS_LEVEL_3));
    EXPECT_EQ(g_timerParam[QOSM_TEST_DOWNGRADE_LABEL_TIMER].callback, nullptr);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 0);
}

/*
 * @tc.desc: 更新完成事件携带的档位与当前档位不一致时按方向纠正：低于当前档位则回滚
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpdateEventCorrectsUnexpectedLabel)
{
    TestConnectIcg(g_qosId);
    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 4, CM_ICB_SUCCESS);
    EXPECT_EQ(g_updateParam.labelId, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 0);

    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 2, CM_ICB_SUCCESS);
    EXPECT_EQ(g_updateParam.labelId, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 0);

    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 6, CM_ICB_SUCCESS);
    EXPECT_EQ(g_updateParam.labelId, 4);
    EXPECT_EQ(g_updateParam.icbCnt, 2);
    EXPECT_NE(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);
}

/*
 * @tc.desc: 升码率等待窗口内收到芯片失败事件被忽略，窗口定时器保持
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpdateFailInUpLevelWindowIgnored)
{
    TestConnectIcg(g_qosId);
    RequestUpgrade(g_qosId);
    CompleteUpdate(g_qosId, 3);
    ASSERT_NE(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);

    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 0, CM_ICB_STATUS_EVENT_FAILED);
    EXPECT_NE(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_EQ(icgInfo->reportedDirection, LEVEL_UP);
}

/*
 * @tc.desc: 升码率过程中收到芯片失败事件：清理升码率状态，不回滚
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpdateFailDuringUpLevelResetsReport)
{
    TestConnectIcg(g_qosId);
    RequestUpgrade(g_qosId);

    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 0, CM_ICB_STATUS_EVENT_FAILED);
    EXPECT_EQ(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_EQ(icgInfo->reportedDirection, LEVEL_NONE);
}

/*
 * @tc.desc: 调用方触发的降码率失败：清理更新状态并回滚到当前档位
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpdateFailOnCallDowngradeRollsBack)
{
    TestConnectIcg(g_qosId);
    TestParamNotifyCoexist(200, QOS_DUTY_CYCLE_100P);
    ASSERT_EQ(g_bitrateCbk[0].direction, LEVEL_DOWN);

    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 6, CM_ICB_STATUS_EVENT_FAILED);
    EXPECT_EQ(g_updateParam.labelId, 4);
    EXPECT_EQ(g_bitrateCbkCnt, 1);
}

/*
 * @tc.desc: 更新事件防御：非法链路数或非状态失败错误码不触发处理
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpdateEventGuards)
{
    TestConnectIcg(g_qosId);
    SendUpdateStateCbk(g_qosId, CM_ICB_SUCCESS, 0);
    SendUpdateStateCbk(g_qosId, CM_ICB_FAILED, 1);
    EXPECT_EQ(g_updateParam.labelId, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 0);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
}

/*
 * @tc.desc: 参数变更通知时ICG还未建链，则不做码率约束处理
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, ParamNotifySkipsUnconnectedIcg)
{
    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    TestAddParamCbk(g_qosId, CM_ICB_STATE_IOG_CREATED, CM_ICB_SUCCESS, 2);
    g_bitrateCbkCnt = 0;

    const uint16_t lowOnly[1] = { 96 };
    TestParamNotifyEarphone(lowOnly, 1);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
    EXPECT_FALSE(QOSM_ExecuteBitrateChangeDecision(g_connHandle1, QOSM_QOSINDEX_AUDIO, LEVEL_DOWN, QOS_LEVEL_1));
}

/*
 * @tc.desc: 占空比被固定时，共存建议不触发降码率
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, ParamNotifySkipsFixedDutyCycle)
{
    TestApplyConfig(1, 2);
    TestConnectIcg(g_qosId);

    TestParamNotifyCoexist(200, QOS_DUTY_CYCLE_100P);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
}

/*
 * @tc.desc: 自动调参关闭时参数变更通知整体忽略
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, ParamNotifyIgnoredWhenAutorateDisabled)
{
    TestConnectIcg(g_qosId);
    TestApplyConfig(0, 0);

    TestParamNotifyCoexist(200, QOS_DUTY_CYCLE_100P);
    EXPECT_EQ(g_bitrateCbkCnt, 0);

    CM_ICBQuality quality = {};
    quality.icbType = CM_IOB;
    quality.connHandle = g_connHandle1;
    quality.ackRate = 10;
    quality.rssi = -40;
    QOSM_ICBQualityReport(&quality);
    EXPECT_EQ(g_bitrateCbkCnt, 0);
}

/*
 * @tc.desc: 可用码率都高于当前档位时，补发一次当前码率约束通知且不切档
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, ParamNotifyFallbackNotifiesCurrentBitrate)
{
    TestConnectIcg(g_qosId);
    const uint16_t highOnly[1] = { 2300 };
    TestParamNotifyEarphone(highOnly, 1);
    ASSERT_EQ(g_bitrateCbkCnt, 1);
    EXPECT_EQ(g_bitrateCbk[0].direction, LEVEL_NONE);
    EXPECT_EQ(g_bitrateCbk[0].downwardBitrate, 160);

    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_FALSE(QOSM_HandleDownwardBitrateConstraint(icgInfo));
    EXPECT_EQ(g_bitrateCbkCnt, 2);
}

/*
 * @tc.desc: 档位可用性判断：自动调参关闭时只认可起始档；空指针与空码率表安全返回
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, LevelSupportedBranches)
{
    EXPECT_FALSE(QOSM_IsLevelSupported(nullptr, nullptr, QOS_LEVEL_0));
    QOSM_CopySupportedBitrate(nullptr, nullptr, 0);

    TestConnectIcg(g_qosId);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_TRUE(QOSM_IsLevelSupported(icgInfo, &icgInfo->level[0], QOS_LEVEL_1));
    QOSM_SetLevelSupported(nullptr, nullptr, 0, nullptr, QOS_LEVEL_0);

    TestApplyConfig(0, 0);
    EXPECT_FALSE(QOSM_IsLevelSupported(icgInfo, &icgInfo->level[0], QOS_LEVEL_1));
    EXPECT_TRUE(QOSM_IsLevelSupported(icgInfo, &icgInfo->level[0], QOS_LEVEL_7));
}

/*
 * @tc.desc: 公共函数空指针防御
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, CommonNullGuards)
{
    QOSM_SendLabelChangeFailMsg(nullptr, LEVEL_UP, 0);
    QOSM_LevelDownProc(nullptr, true);
    EXPECT_FALSE(QOSM_LevelUpProc(nullptr));
    EXPECT_NE(QOSM_UpdateLabelId(nullptr), QOSM_SUCCESS);
    QOSM_ResetReportParam(nullptr);
    QOSM_ICBQualityReportCheck(nullptr);
    EXPECT_FALSE(QOSM_IsAutorateSupported(nullptr));
    QOSM_ResetUpdateParam(nullptr);
    EXPECT_FALSE(QOSM_RollbackWhenDownLevel(nullptr));
    QOSM_ResetAllICBAckRateOverCnt(nullptr);
    EXPECT_FALSE(QOSM_HandleDownwardBitrateConstraint(nullptr));
    QOSM_HandleFrameTypeChanged(nullptr, QOSM_SUCCESS, true);
    QOSM_HandlePeerBitrateChanged(nullptr, 0, QOSM_SUCCESS, true);
    QOSM_SetVoiceCallAutorateAbility(nullptr);
    QOSM_ProcAutoRateMsg(nullptr);
    QOSM_ICBQualityReport(nullptr);

    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    QOSM_LevelDownProc(icgInfo, false);
    EXPECT_FALSE(QOSM_LevelUpProc(icgInfo));
}

/*
 * @tc.desc: 发码率通知前校验连接数：未建链或连接数越界时不通知芯片
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, UpdateLabelIdGuards)
{
    TestSetAudioAutorateParam(g_qosId, QOS_LEVEL_3);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_NE(QOSM_UpdateLabelId(icgInfo), QOSM_SUCCESS);

    icgInfo->connectedCnt = QOSM_AUTORATE_MAX_LINK_CNT + 1;
    EXPECT_NE(QOSM_UpdateLabelId(icgInfo), QOSM_SUCCESS);
}

/*
 * @tc.desc: 升码率上报状态被重置后不再残留方向与目标参数
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, ResetReportParamClearsState)
{
    TestConnectIcg(g_qosId);
    RequestUpgrade(g_qosId);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_EQ(icgInfo->reportedDirection, LEVEL_UP);
    EXPECT_NE(icgInfo->reportedQosParam, nullptr);

    QOSM_ResetReportParam(icgInfo);
    EXPECT_EQ(icgInfo->reportedDirection, LEVEL_NONE);
    EXPECT_EQ(icgInfo->reportedQosParam, nullptr);
}

/*
 * @tc.desc: 占空比匹配规则：任意占空比始终匹配，自动调参关闭时不校验
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, DutyCycleMatchBranches)
{
    EXPECT_TRUE(QOSM_ICGMgrIsDutyCycleMatch(QOS_DUTY_CYCLE_ANY));
    EXPECT_TRUE(QOSM_ICGMgrIsDutyCycleMatch(QOS_DUTY_CYCLE_100P));
    EXPECT_FALSE(QOSM_ICGMgrIsDutyCycleMatch(QOS_DUTY_CYCLE_50P));

    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_50P);
    EXPECT_TRUE(QOSM_ICGMgrIsDutyCycleMatch(QOS_DUTY_CYCLE_50P));
    EXPECT_FALSE(QOSM_ICGMgrIsDutyCycleMatch(QOS_DUTY_CYCLE_100P));
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_100P);

    TestApplyConfig(0, 0);
    EXPECT_TRUE(QOSM_ICGMgrIsDutyCycleMatch(QOS_DUTY_CYCLE_50P));
}

/*
 * @tc.desc: 自动调参支持判定：DSP开关、远端能力、QOS索引与通话帧格式
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, IsAutorateSupportedBranches)
{
    TestConnectIcg(g_qosId);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    EXPECT_TRUE(QOSM_IsAutorateSupported(icgInfo));

    QOSM_AutorateSetDspOn(false);
    EXPECT_FALSE(QOSM_IsAutorateSupported(icgInfo));
    QOSM_AutorateSetDspOn(true);

    icgInfo->supportAutorate = false;
    EXPECT_FALSE(QOSM_IsAutorateSupported(icgInfo));
    icgInfo->supportAutorate = true;

    icgInfo->qosIndex = QOSM_QOSINDEX_CALL;
    EXPECT_FALSE(QOSM_IsAutorateSupported(icgInfo));
    icgInfo->isSupportFrame4 = true;
    EXPECT_TRUE(QOSM_IsAutorateSupported(icgInfo));

    icgInfo->qosIndex = QOSM_QOSINDEX_MAX;
    EXPECT_FALSE(QOSM_IsAutorateSupported(icgInfo));
}

/*
 * @tc.desc: 通话降码率失败：上报切码率失败应答后回滚，并通知调用方切回帧格式
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, CallDowngradeFailRollsBackToFrameType)
{
    ConnectCallIcg(g_qosId);
    TestQualityCbkEx(g_connHandle1, 90, -50, 0, 0, CM_IMB, 0);
    EXPECT_EQ(g_bitrateCbkCnt, 0);

    TestQualityCbkEx(g_connHandle1, 90, -85, 0, 0, CM_IMB, 20);
    ASSERT_EQ(g_sendMsgCbkCnt, 1);
    EXPECT_EQ(g_sendMsgCbk[0].msgType, CHANGE_PEER_BITRATE_REQ);

    TestUpdateParamCbk(g_qosId, g_lcid1, g_connHandle1, 1, CM_ICB_STATUS_EVENT_FAILED);
    ASSERT_EQ(g_sendMsgCbkCnt, 3);
    EXPECT_EQ(g_sendMsgCbk[1].msgType, CHANGE_LABEL_ID_RSP);
    EXPECT_EQ(g_sendMsgCbk[1].direction, LEVEL_DOWN);
    EXPECT_EQ(g_sendMsgCbk[1].result, QOSM_FAIL);
    EXPECT_EQ(g_sendMsgCbk[2].msgType, CHANGE_FRAME_TYPE_REQ);
    EXPECT_EQ(g_sendMsgCbk[2].direction, LEVEL_UP);
    EXPECT_EQ(g_sendMsgCbk[2].result, QOSM_SUCCESS);

    QOSM_AutoRateRecvMsgParam frameRsp = {};
    frameRsp.qosId = g_qosId;
    frameRsp.qosIndex = QOSM_QOSINDEX_CALL;
    frameRsp.labelId = 0;
    frameRsp.msgType = CHANGE_FRAME_TYPE_RSP;
    frameRsp.result = QOSM_SUCCESS;
    QOSM_RecvAutoRateMsg(&frameRsp);
    EXPECT_EQ(g_updateParam.labelId, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 2);
    EXPECT_NE(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);

    frameRsp.labelId = 9;
    QOSM_RecvAutoRateMsg(&frameRsp);
    EXPECT_EQ(g_updateParam.labelId, 0);
}

/*
 * @tc.desc: 通话自动调参消息分发：未知ICG、非组播ICG、未知消息类型均被忽略
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, AutoRateMsgDispatchGuards)
{
    QOSM_AutoRateRecvMsgParam msg = {};
    msg.qosId = 9;
    msg.qosIndex = QOSM_QOSINDEX_CALL;
    msg.msgType = CHANGE_FRAME_TYPE_RSP;
    QOSM_RecvAutoRateMsg(&msg);

    TestConnectIcg(g_qosId);
    msg.qosId = g_qosId;
    msg.qosIndex = QOSM_QOSINDEX_AUDIO;
    msg.msgType = NTF_VOICE_CALL_AUTORATE_ABILITY;
    QOSM_RecvAutoRateMsg(&msg);
    QOSM_ProcAutoRateMsg(&msg);

    QOSM_ICGMgrDisable();
    ConnectCallIcg(g_qosId);
    msg.qosId = g_qosId;
    msg.qosIndex = QOSM_QOSINDEX_CALL;
    msg.labelId = 0;
    msg.msgType = CHANGE_FRAME_TYPE_RSP;
    QOSM_RecvAutoRateMsg(&msg);

    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);
    icgInfo->reportedDirection = LEVEL_UP;
    msg.msgType = 0x7F;
    QOSM_RecvAutoRateMsg(&msg);
    EXPECT_EQ(g_updateParam.labelId, 0);
    EXPECT_EQ(g_updateParam.icbCnt, 0);
}

/*
 * @tc.desc: 帧格式切换成功的处理：升档继续切链路档位，降档不处理
 */
TEST_F(UT_QOSM_AUTORATE_RESIDUAL_TEST, FrameTypeChangedBranches)
{
    TestConnectIcg(g_qosId);
    RequestUpgrade(g_qosId);
    QOSM_ICGInfo *icgInfo = QOSM_FindQosIcbInfoByQosId(g_qosId);
    ASSERT_NE(icgInfo, nullptr);

    QOSM_HandleFrameTypeChanged(icgInfo, QOSM_SUCCESS, false);
    EXPECT_EQ(icgInfo->reportedDirection, LEVEL_UP);

    QOSM_HandleFrameTypeChanged(icgInfo, QOSM_SUCCESS, true);
    EXPECT_EQ(g_updateParam.labelId, 3);
    EXPECT_NE(g_timerParam[QOSM_TEST_UPGRADE_LABEL_TIMER].callback, nullptr);

    QOSM_HandlePeerBitrateChanged(icgInfo, icgInfo->reportedLabelId, QOSM_SUCCESS, true);
    EXPECT_EQ(icgInfo->reportedDirection, LEVEL_NONE);

    QOSM_HandleFrameTypeChanged(icgInfo, static_cast<uint8_t>(QOSM_FAIL), true);
    QOSM_HandleFrameTypeChanged(icgInfo, static_cast<uint8_t>(QOSM_FAIL), false);
    QOSM_HandlePeerBitrateChanged(icgInfo, 0, static_cast<uint8_t>(QOSM_FAIL), true);
    QOSM_HandlePeerBitrateChanged(icgInfo, 0, static_cast<uint8_t>(QOSM_FAIL), false);
}
