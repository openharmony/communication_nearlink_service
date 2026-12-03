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

#include "qosm_table_mgr.h"
#include "cm_icb_def.h"
#include "dli_layer_config.h"
#include "parameter_wrapper.h"
#include "qosm_log.h"
#include "qosm_errno.h"

#ifdef __cplusplus
extern "C" {
#endif

uint16_t DLI_DataNumGet(DLI_DataType type)
{
    return 0;
}

int32_t PropertyGetInt32(const char* key, int32_t default_value)
{
    return default_value;
}

#ifdef __cplusplus
}
#endif

class UT_QOSM_TABLE_MGR_TEST : public testing::Test {
protected:
    void SetUp()
    {
    }

    virtual void TearDown()
    {
    }

    static void SetUpTestCase()
    {
    }

    static void TearDownTestCase()
    {
    }
};

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseIsAutoratEnabled)
{
    bool ret = QOSM_IsAutorateEnabled();
    EXPECT_EQ(ret, true);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetStartParamByIndex_Normal)
{
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_100P);
    QOSM_StartParam *param = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_AUDIO, 160, 2, false);
    EXPECT_NE(param, nullptr);
    EXPECT_EQ(param->startLevel, QOS_LEVEL_3);
    EXPECT_EQ(param->levelCnt, 8);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetStartParamByIndex_IllegalBitrate)
{
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_100P);
    // pass illegal bitrate, will return default start param
    QOSM_StartParam *param = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_AUDIO, 100, 2, false);
    EXPECT_NE(param, nullptr);
    EXPECT_EQ(param->startLevel, QOS_LEVEL_2);
    EXPECT_EQ(param->levelCnt, 8);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetStartParamByIndex_IllegalIndex)
{
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_100P);
    // pass illegal qosIndex, will return nullptr
    QOSM_StartParam *param = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_MAX, 100, 2, false);
    EXPECT_EQ(param, nullptr);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetQosParamByIndex)
{
    // QOSM_QOSINDEX_AUDIO, 0
    // {
    //     QOS_DUTY_CYCLE_ANY /* dutyCycle */, QOS_LEVEL_7 /* qosLevel */, QOS_LEVEL_7 /* upQosLevel */,
    //     QOS_LEVEL_4 /* downQosLevel */, 4600 /* downwardBitrate */, 0 /* upwardBitrate */,
    //     10000 /* sduIntervalG2T */, 10000 /* sduIntervalT2G */, 0 /* sca */, 1 /* packing */, 0 /* framing */,
    //     300 /* maxLatencyG2T */, 20 /* maxLatencyT2G */, 80 /* icbInterval */, 15 /* ftG2T */, 1 /* ftT2G */,
    //     43 /* rtnG2T */, 1 /* rtnT2G */, QOS_MAKE_SDU_LEN(2876) /* maxSduG2T */, 0 /* maxSduT2G */,
    //     QOS_MAKE_SDU_LEN(2876) /* maxPduG2T */, 0 /* maxPduT2G */,
    //     3 /* nse */, 2 /* bnG2T */, 0 /* bnT2G */, 2 /* phyG2T */, 0 /* phyT2G */,
    //     16 /* mcsG2T */, 0 /* mcsT2G */, 2 /* pilotG2T */, 3 /* pilotT2G */, 1 /* frameG2T */, 0 /* frameT2G */
    // }
    QOSM_LinkParam *param = QOSM_GetQosParamByIndex(QOSM_QOSINDEX_AUDIO, 0, false);
    EXPECT_NE(param, nullptr);
    EXPECT_EQ(param->dutyCycle, QOS_DUTY_CYCLE_ANY);
    EXPECT_EQ(param->qosLevel, QOS_LEVEL_7);
    EXPECT_EQ(param->upQosLevel, QOS_LEVEL_7);
    EXPECT_EQ(param->downQosLevel, QOS_LEVEL_4);
    EXPECT_EQ(param->downwardBitrate, 4600);

    // pass illegal qosLevelIndex, will return nullptr
    param = QOSM_GetQosParamByIndex(QOSM_QOSINDEX_AUDIO, 8, false);
    EXPECT_EQ(param, nullptr);

    // pass illegal qosIndex, will return nullptr
    param = QOSM_GetQosParamByIndex(QOSM_QOSINDEX_MAX, 0, false);
    EXPECT_EQ(param, nullptr);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetICBTypeByIndex)
{
    CM_ICBType type = QOSM_GetICBTypeByIndex(QOSM_QOSINDEX_CALL);
    EXPECT_EQ(type, CM_IMB);

    type = QOSM_GetICBTypeByIndex(QOSM_QOSINDEX_AUDIO);
    EXPECT_EQ(type, CM_IOB);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetICBG2TParamByIndex)
{
    QOSM_ICBParam param = {};
    uint32_t ret = QOSM_GetICBG2TParamByIndex(QOSM_QOSINDEX_AUDIO, &param, false);
    EXPECT_EQ(ret, QOSM_SUCCESS);
    EXPECT_EQ(param.sduInterval, 10000);
    EXPECT_EQ(param.sca, 0);
    EXPECT_EQ(param.packing, 1);
    EXPECT_EQ(param.framing, 0);
    EXPECT_EQ(param.maxLatency, 300);
    EXPECT_EQ(param.icbInterval, 80);
    EXPECT_EQ(param.ft, 15);
    EXPECT_EQ(param.rtn, 43);
    EXPECT_EQ(param.nse, 3);
    EXPECT_EQ(param.bn, 2);
    EXPECT_EQ(param.phy, 2);
    EXPECT_EQ(param.mcs, 16);
    EXPECT_EQ(param.pilot, 2);
    EXPECT_EQ(param.frame, 1);
    
    // illegal qos index
    ret = QOSM_GetICBG2TParamByIndex(QOSM_QOSINDEX_MAX, &param, false);
    EXPECT_NE(ret, QOSM_SUCCESS);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetICBT2GParamByIndex)
{
    QOSM_ICBParam param = {};
    uint32_t ret = QOSM_GetICBT2GParamByIndex(QOSM_QOSINDEX_AUDIO, &param, false);
    EXPECT_EQ(ret, QOSM_SUCCESS);
    EXPECT_EQ(param.sduInterval, 10000);
    EXPECT_EQ(param.sca, 0);
    EXPECT_EQ(param.packing, 1);
    EXPECT_EQ(param.framing, 0);
    EXPECT_EQ(param.maxLatency, 20);
    EXPECT_EQ(param.icbInterval, 80);
    EXPECT_EQ(param.ft, 1);
    EXPECT_EQ(param.rtn, 1);
    EXPECT_EQ(param.nse, 3);
    EXPECT_EQ(param.bn, 0);
    EXPECT_EQ(param.phy, 0);
    EXPECT_EQ(param.mcs, 0);
    EXPECT_EQ(param.pilot, 3);
    EXPECT_EQ(param.frame, 0);
    
    // illegal qos index
    ret = QOSM_GetICBT2GParamByIndex(QOSM_QOSINDEX_MAX, &param, false);
    EXPECT_NE(ret, QOSM_SUCCESS);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, TestCaseGetAutorateThreshold)
{
    /* bitrate, up ackrate, down ackrate, up diff max, up rssi */
    // { 320, 85, 60, 255, -128 },
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_100P);
    const struct QOSM_AutoRateThreshold *threshold = QOSM_GetAutorateThreshold(QOSM_QOSINDEX_AUDIO, 320);
    EXPECT_NE(threshold, nullptr);
    EXPECT_EQ(threshold->bitrate, 320);
    EXPECT_EQ(threshold->upAckRate, 85);
    EXPECT_EQ(threshold->downAckRate, 60);
    EXPECT_EQ(threshold->upDiffMax, 255);
    EXPECT_EQ(threshold->upRssi, -128);
    
    /* bitrate, up ackrate, down ackrate, up diff max, up rssi */
    // { 320, 85, 60, 255, -128 },
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_50P);
    threshold = QOSM_GetAutorateThreshold(QOSM_QOSINDEX_AUDIO, 320);
    EXPECT_NE(threshold, nullptr);
    EXPECT_EQ(threshold->bitrate, 320);
    EXPECT_EQ(threshold->upAckRate, 85);
    EXPECT_EQ(threshold->downAckRate, 60);
    EXPECT_EQ(threshold->upDiffMax, 255);
    EXPECT_EQ(threshold->upRssi, -128);

    // illegal qos index
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_100P);
    threshold = QOSM_GetAutorateThreshold(QOSM_QOSINDEX_MAX, 320);
    EXPECT_EQ(threshold, nullptr);
    threshold = QOSM_GetAutorateThreshold(0, 320);
    EXPECT_EQ(threshold, nullptr);

    // illegal bitrate
    threshold = QOSM_GetAutorateThreshold(QOSM_QOSINDEX_AUDIO, 100);
    EXPECT_EQ(threshold, nullptr);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, GetStartParamByIndexDoubleChannel)
{
    // 单声道：750 * 2 链路 = 1500，即单声道1500档位
    QOSM_StartParam *single = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_AUDIO, 750, 2, false);
    // 双声道：1500为流码率，单链路承载，即双声道1500档位
    QOSM_StartParam *stereo = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_AUDIO, 1500, 1, true);
    ASSERT_NE(single, nullptr);
    ASSERT_NE(stereo, nullptr);
    EXPECT_EQ(single->startLevel, stereo->startLevel);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, GetQosParamByIndexDoubleChannelSdu)
{
    QOSM_LinkParam *param = QOSM_GetQosParamByIndex(QOSM_QOSINDEX_AUDIO, 0, true);
    ASSERT_NE(param, nullptr);
    EXPECT_EQ(param->downwardBitrate, 4600);
    // 双声道下行链路的SDU = 流码率 * 10ms(单声道同值域的2倍)，即5750
    // 表内该档取值已含1字节帧头，经QOS_MAKE_SDU_LEN再补1字节，实际下发5752
    EXPECT_EQ(param->maxSduG2T, 4600 * 10 / 8 + 2);
}

TEST_F(UT_QOSM_TABLE_MGR_TEST, GetOriginalBitrateDoubleChannel)
{
    // 双声道不需要除链路数
    EXPECT_EQ(QOSM_GetOriginalBitrate(CM_IOB, 4600, 2, true), 4600);
    // 单声道仍然按照链路数换算
    EXPECT_EQ(QOSM_GetOriginalBitrate(CM_IOB, 4600, 2, false), 2300);
    // IMB业务不按链路数换算，直接透传原码率
    EXPECT_EQ(QOSM_GetOriginalBitrate(CM_IMB, 64, 2, false), 64);
    EXPECT_EQ(QOSM_GetOriginalBitrate(CM_IMB, 32, 2, true), 32);
}

// 各业务双声道表按(isDoubleChannel=true)独立寻址，档位个数不受单声道表影响
TEST_F(UT_QOSM_TABLE_MGR_TEST, GetQosParamByIndexStereoTables)
{
    struct StereoTableExpect {
        QOSM_QosIndex qosIndex;
        uint8_t levelCnt;
        uint16_t topBitrate;
        uint16_t bottomBitrate;
    } expects[] = {
        { QOSM_QOSINDEX_AUDIO, 8, 4600, 96},
        { QOSM_QOSINDEX_LOW_LATENCY, 5, 320, 96},
        { QOSM_QOSINDEX_SPATIAL_AUDIO, 7, 640, 96},
        { QOSM_QOSINDEX_OTHERS, 8, 1500, 96},
        { QOSM_QOSINDEX_KARAOKE, 5, 320, 96},
        { QOSM_QOSINDEX_HD_RECORDING, 2, 192, 96},
    };
    for (size_t i = 0; i < sizeof(expects) / sizeof(expects[0]); i++) {
        // 最高档存在且码率为流码率
        QOSM_LinkParam *top = QOSM_GetQosParamByIndex(expects[i].qosIndex, 0, true);
        ASSERT_NE(top, nullptr);
        EXPECT_EQ(top->downwardBitrate, expects[i].topBitrate);
        // 最低档存在
        QOSM_LinkParam *bottom = QOSM_GetQosParamByIndex(expects[i].qosIndex, expects[i].levelCnt - 1, true);
        ASSERT_NE(bottom, nullptr);
        EXPECT_EQ(bottom->downwardBitrate, expects[i].bottomBitrate);
        // 越界档位返回空
        EXPECT_EQ(QOSM_GetQosParamByIndex(expects[i].qosIndex, expects[i].levelCnt, true), nullptr);
    }

    // 通话/语音助手业务无双声道表，双声道取表返回空
    EXPECT_EQ(QOSM_GetQosParamByIndex(QOSM_QOSINDEX_CALL, 0, true), nullptr);
    EXPECT_EQ(QOSM_GetQosParamByIndex(QOSM_QOSINDEX_VOICE_ASSISTANT, 0, true), nullptr);
}

// 双声道起始档按流码率匹配档位，levelCnt取双声道表长度
TEST_F(UT_QOSM_TABLE_MGR_TEST, GetStartParamByIndexStereoTables)
{
    QOSM_UpdateDutyCycle(QOS_DUTY_CYCLE_100P);
    QOSM_StartParam *param = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_AUDIO, 4600, 1, true);
    ASSERT_NE(param, nullptr);
    EXPECT_EQ(param->startLevel, QOS_LEVEL_7);
    EXPECT_EQ(param->levelCnt, 8);

    param = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_AUDIO, 1500, 1, true);
    ASSERT_NE(param, nullptr);
    EXPECT_EQ(param->levelCnt, 8);

    // 通话业务无双声道起始参数
    param = QOSM_GetStartParamByIndex(QOSM_QOSINDEX_CALL, 64, 1, true);
    EXPECT_EQ(param, nullptr);
}

// 双声道ICB参数取双声道表首行，OTHERS业务sduInterval为20ms
TEST_F(UT_QOSM_TABLE_MGR_TEST, GetICBParamByIndexStereo)
{
    QOSM_ICBParam param = {};
    uint32_t ret = QOSM_GetICBG2TParamByIndex(QOSM_QOSINDEX_OTHERS, &param, true);
    EXPECT_EQ(ret, QOSM_SUCCESS);
    EXPECT_EQ(param.sduInterval, 20000);
    EXPECT_EQ(param.maxLatency, 220);

    ret = QOSM_GetICBG2TParamByIndex(QOSM_QOSINDEX_AUDIO, &param, true);
    EXPECT_EQ(ret, QOSM_SUCCESS);
    EXPECT_EQ(param.sduInterval, 10000);

    ret = QOSM_GetICBT2GParamByIndex(QOSM_QOSINDEX_OTHERS, &param, true);
    EXPECT_EQ(ret, QOSM_SUCCESS);
    EXPECT_EQ(param.sduInterval, 20000);

    // 通话业务无双声道表，取ICB参数失败
    ret = QOSM_GetICBG2TParamByIndex(QOSM_QOSINDEX_CALL, &param, true);
    EXPECT_NE(ret, QOSM_SUCCESS);
    ret = QOSM_GetICBT2GParamByIndex(QOSM_QOSINDEX_VOICE_ASSISTANT, &param, true);
    EXPECT_NE(ret, QOSM_SUCCESS);
}
