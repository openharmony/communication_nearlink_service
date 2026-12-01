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

#include "cm_api.h"
#include "cm_def.h"
#include "cm_dyn_trans_channel_api.h"
#include "cm_dyn_tcid.h"
#include "cm_dyn_trans_chan_state_mgr.h"
#include "cm_errno.h"
#include "cm_signaling_struct.h"
#include "cm_trans_channel_mgr.h"
#include "sle_logic_link_mgr.h"

namespace {
const uint16_t DYN_PROBE_LCID = 0x4050;

int g_establishRspCount = 0;
uint8_t g_establishRspResult = 0xFF;
int g_releaseRspCount = 0;
uint8_t g_releaseRspResult = 0xFF;
uint8_t g_localTcidOfNode = 0;

void DynEstablishRspCbk(const CM_DynTransChanEstablishParamRsp_S *rsp)
{
    if (rsp == nullptr) {
        return;
    }
    g_establishRspCount++;
    g_establishRspResult = rsp->result;
}

void DynReleaseRspCbk(const CM_DynTransChanReleaseParamRsp_S *rsp)
{
    if (rsp == nullptr) {
        return;
    }
    g_releaseRspCount++;
    g_releaseRspResult = rsp->result;
}

void DynStatusIndicationCbk(const CM_DynTransChanStatusIndicationRsp_S *rsp)
{
    (void)rsp;
}

void ClearDynRecords(void)
{
    g_establishRspCount = 0;
    g_establishRspResult = 0xFF;
    g_releaseRspCount = 0;
    g_releaseRspResult = 0xFF;
    g_localTcidOfNode = 0;
}

SleLogicLink_S *PrepareDynLogicLink(void)
{
    SLE_Addr_S addr = {};
    addr.addr[0] = (uint8_t)DYN_PROBE_LCID;
    SleLogicLink_S *node = SleLogicLinkAdd(&addr);
    if (node != nullptr) {
        node->lcid = DYN_PROBE_LCID;
    }
    return node;
}

// 找到该链路下已创建的动态通道并记录其本端标识
SleTransLcid_S *FindDynNode(void)
{
    SDF_Traits traits = {.dtor = nullptr};
    SDF_Vector_S *vector = SDF_CreateVector(traits);
    if (vector == nullptr) {
        return nullptr;
    }
    SleTransLcid_S *node = nullptr;
    if (CM_FindDynTransChannelByLcid(DYN_PROBE_LCID, vector) == CM_SUCCESS && vector->size > 0) {
        node = (SleTransLcid_S *)SDF_VectorElementAt(vector, 0);
        g_localTcidOfNode = node->lastTransid[CM_TRANS_LOCAL];
    }
    SDF_DestroyVector(vector);
    return node;
}

CM_DynTransChanParam_S MakeEstablishReqParam(void)
{
    CM_DynTransChanParam_S param = {};
    param.lcid = DYN_PROBE_LCID;
    param.expectedTransportMode = CM_ACCESS_TRANS_MODE_UNICAST;
    param.transModeConfig.transMode = CM_TRANS_MODE_BASIC;
    param.srcPort = 0x11;
    param.dstPort = 0x22;
    param.aid = 1;
    param.slqi = 1;
    return param;
}
} // namespace

class UT_CM_DYNTRANS_D6 : public testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    virtual void SetUp()
    {
        EXPECT_EQ(CM_Init(), CM_SUCCESS);
        ClearDynRecords();
        SleLogicLinkInit();
        CM_TransChannelMgrInit();
        PrepareDynLogicLink();
        CM_DynTransChannelCbks_S cbks = {};
        cbks.establishRspCbk = DynEstablishRspCbk;
        cbks.releaseRspCbk = DynReleaseRspCbk;
        cbks.statusIndicationCbk = DynStatusIndicationCbk;
        EXPECT_EQ(CM_RegDynTransChannelCbks(&cbks), CM_SUCCESS);
        // 产品在链路 CONNECTED 回调中激活动态 tcid 池；直插链路无通知，这里显式激活
        EXPECT_EQ(CM_DynTcidActivatePool(DYN_PROBE_LCID), CM_SUCCESS);
    }

    virtual void TearDown()
    {
        CM_UnRegDynTransChannelCbks();
        CM_DynTcidDestroyPool(DYN_PROBE_LCID);
        CM_TransChannelMgrDeInit();
        SleLogicLinkDeInit();
        CM_DeInit();
        ClearDynRecords();
    }
};

/*
 * @tc.desc: 动态通道状态机主动建立全流程：建链请求分配本端标识并创建通道节点，
 *   建立成功响应回填对端标识并通知建立成功；建立超时响应通知超时并回收节点与本端标识
 */
TEST_F(UT_CM_DYNTRANS_D6, DynTransProbeEstablishSuccessAndTimeout)
{
    // 主动建立请求：节点创建成功
    CM_DynTransChanParam_S param = MakeEstablishReqParam();
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_ESTABLISHING_REQ, &param),
        CM_SUCCESS);
    SleTransLcid_S *node = FindDynNode();
    ASSERT_NE(node, nullptr);

    // 建立成功响应：对端标识回填，通知建立成功
    param.localTcid = g_localTcidOfNode;
    param.remoteTcid = g_localTcidOfNode + 1;
    param.result = CM_RESULT_ESTABLISH_SUCCESS;
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_ESTABLISHED_RSP, &param),
        CM_SUCCESS);
    EXPECT_EQ(g_establishRspCount, 1);
    EXPECT_EQ(g_establishRspResult, CM_DYN_TRANS_CHAN_ESTABLISH_SUCCESS);

    // 释放请求与释放成功响应：通知释放成功并回收节点
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_RELEASING_REQ, &param),
        CM_SUCCESS);
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_RELEASED_RSP, &param),
        CM_SUCCESS);
    EXPECT_EQ(g_releaseRspCount, 1);
    EXPECT_EQ(g_releaseRspResult, CM_DYN_TRANS_CHAN_RELEASE_SUCCESS);
    EXPECT_EQ(FindDynNode(), nullptr);

    // 重建后走释放超时响应：通知释放超时并回收节点
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_ESTABLISHING_REQ, &param),
        CM_SUCCESS);
    ASSERT_NE(FindDynNode(), nullptr);
    param.localTcid = g_localTcidOfNode;
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_RELEASING_REQ, &param),
        CM_SUCCESS);
    param.result = CM_RESULT_RELEASE_TIMEOUT;
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_RELEASING_FAIL_RSP, &param),
        CM_SUCCESS);
    EXPECT_EQ(g_releaseRspCount, 2);
    EXPECT_EQ(g_releaseRspResult, CM_DYN_TRANS_CHAN_RELEASE_TIMEOUT);
    EXPECT_EQ(FindDynNode(), nullptr);
}

/*
 * @tc.desc: 动态通道状态机异常分支：建立成功响应带失败结果或未知本端标识被拒绝；
 *   建立超时响应回收节点；无节点时释放请求失败
 */
TEST_F(UT_CM_DYNTRANS_D6, DynTransProbeEstablishFailAndReleaseNotFound)
{
    // 主动建立请求后走建立超时响应：通知超时并回收节点
    CM_DynTransChanParam_S param = MakeEstablishReqParam();
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_ESTABLISHING_REQ, &param),
        CM_SUCCESS);
    ASSERT_NE(FindDynNode(), nullptr);

    // 建立成功响应带失败结果：状态机拒绝
    param.localTcid = g_localTcidOfNode;
    param.result = CM_RESULT_ESTABLISH_TIMEOUT;
    EXPECT_NE(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_ESTABLISHED_RSP, &param),
        CM_SUCCESS);

    // 建立超时响应：通知超时并回收节点与本端标识
    EXPECT_EQ(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_ESTABLISHING_FAIL_RSP, &param),
        CM_SUCCESS);
    EXPECT_EQ(g_establishRspCount, 1);
    EXPECT_EQ(g_establishRspResult, CM_DYN_TRANS_CHAN_ESTABLISH_TIMEOUT);
    EXPECT_EQ(FindDynNode(), nullptr);

    // 无节点时释放请求：失败
    EXPECT_NE(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_RELEASING_REQ, &param),
        CM_SUCCESS);
    // 未知本端标识的建立成功响应：失败
    param.result = CM_RESULT_ESTABLISH_SUCCESS;
    param.localTcid = CM_TRANS_INVALID_TCID;
    EXPECT_NE(CM_DynTransChanPostEventAndHandler(CM_DYN_TRANS_CHAN_EVENT_ACTIVE_ESTABLISHED_RSP, &param),
        CM_SUCCESS);
}
