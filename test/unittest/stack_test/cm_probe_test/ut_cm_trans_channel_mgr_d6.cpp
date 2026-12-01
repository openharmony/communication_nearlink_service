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

#include "cm_errno.h"
#include "cm_trans_channel_mgr.h"
#include "sdf_mem.h"
#include "sdf_vector.h"
#include "sle_logic_link_mgr.h"

namespace {
struct TransChannelRecord {
    uint8_t result;
    std::vector<std::pair<uint16_t, uint16_t>> tcidPairs; // 每个元素为 <本端tcid, 对端tcid>
};

std::vector<TransChannelRecord> g_channelRecords;

void TransChannelRecordCbk(CM_TransChannelStateList_S *state)
{
    if (state == nullptr || state->channelVector == nullptr) {
        return;
    }
    TransChannelRecord record = {};
    record.result = state->result;
    for (uint32_t i = 0; i < state->channelVector->size; i++) {
        CM_TransChan_S *chan = (CM_TransChan_S *)SDF_VectorElementAt(state->channelVector, i);
        if (chan == nullptr) {
            continue;
        }
        record.tcidPairs.push_back({chan->srcTcid, chan->dstTcid});
    }
    g_channelRecords.push_back(record);
}

void ClearChannelRecords(void)
{
    g_channelRecords.clear();
}

bool HasChannelRecord(uint8_t result)
{
    for (const auto &record : g_channelRecords) {
        if (record.result == result) {
            return true;
        }
    }
    return false;
}

size_t RecordSizeWithResult(uint8_t result)
{
    size_t count = 0;
    for (const auto &record : g_channelRecords) {
        if (record.result == result) {
            count = record.tcidPairs.size();
        }
    }
    return count;
}

SleLogicLink_S *PrepareLogicLink(uint16_t lcid)
{
    SLE_Addr_S addr = {};
    addr.addr[0] = static_cast<uint16_t>(lcid + 1);
    SleLogicLink_S *node = SleLogicLinkAdd(&addr);
    if (node != nullptr) {
        node->lcid = lcid;
    }
    return node;
}
} // namespace

class UT_CM_TRANS_CHANNEL_MGR_D6 : public testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    virtual void SetUp()
    {
        SleLogicLinkInit();
        CM_TransChannelMgrInit();
        ClearChannelRecords();
        EXPECT_EQ(CM_RegTransChannelCbk(TransChannelRecordCbk), CM_SUCCESS);
    }

    virtual void TearDown()
    {
        CM_UnRegTransChannelCbk();
        CM_TransChannelMgrDeInit();
        SleLogicLinkDeInit();
    }
};

/*
 * @tc.desc: 固定传输通道全生命周期：激活一条逻辑链路的三个固定通道后查询可见、
 *   回调收到激活通知；重复激活被拒绝；释放后通道不可见且收到释放通知，释放不存在的链路无副作用
 */
TEST_F(UT_CM_TRANS_CHANNEL_MGR_D6, FixedTransChannelLifecycle)
{
    // 未激活前查询不存在
    EXPECT_FALSE(CM_IsExistFixedTransChannelByLcid(CM_INVALID_LCID));
    const uint16_t lcid = 0x0100;
    SleLogicLink_S *link = PrepareLogicLink(lcid);
    EXPECT_NE(link, nullptr);

    // 激活成功：三个固定通道入表并回调激活通知
    SleTransLcidParam_S params = {};
    params.transModeConfig.transMode = CM_TRANS_MODE_BASIC;
    EXPECT_EQ(CM_ActivateFixedTransChannel(lcid, &params), CM_SUCCESS);
    EXPECT_TRUE(CM_IsExistFixedTransChannelByLcid(lcid));
    EXPECT_FALSE(CM_IsExistDynamicTransChannelByLcid(lcid));
    EXPECT_TRUE(HasChannelRecord(CM_TRANS_CHANNEL_STATE_ACTIVATED));
    EXPECT_EQ(RecordSizeWithResult(CM_TRANS_CHANNEL_STATE_ACTIVATED), 3U);

    // 同一链路重复激活被拒绝，且不重复产生通知
    ClearChannelRecords();
    EXPECT_NE(CM_ActivateFixedTransChannel(lcid, &params), CM_SUCCESS);
    EXPECT_TRUE(g_channelRecords.empty());

    // 按lcid查到三个固定通道；未激活的链路查询返回未找到
    SDF_Traits traits = {.dtor = nullptr};
    SDF_Vector_S *vector = SDF_CreateVector(traits);
    EXPECT_NE(vector, nullptr);
    EXPECT_EQ(CM_FindFixedTransChannelByLcid(lcid, vector), CM_SUCCESS);
    EXPECT_EQ(vector->size, 3U);
    SDF_DestroyVector(vector);
    vector = SDF_CreateVector(traits);
    EXPECT_NE(vector, nullptr);
    EXPECT_EQ(CM_FindFixedTransChannelByLcid(lcid + 1, vector), CM_NOT_FOUND);
    EXPECT_EQ(vector->size, 0U);
    SDF_DestroyVector(vector);

    // 释放后通道全部回收并回调释放通知
    CM_ReleaseFixedTransChannel(lcid);
    EXPECT_FALSE(CM_IsExistFixedTransChannelByLcid(lcid));
    EXPECT_TRUE(HasChannelRecord(CM_TRANS_CHANNEL_STATE_RELEASED));
    EXPECT_EQ(RecordSizeWithResult(CM_TRANS_CHANNEL_STATE_RELEASED), 3U);

    // 再次释放不存在的链路：无崩溃、无多余通知
    ClearChannelRecords();
    CM_ReleaseFixedTransChannel(lcid);
    EXPECT_TRUE(g_channelRecords.empty());
}

/*
 * @tc.desc: 激活固定通道时逻辑链路不存在则失败，且回滚已创建的通道节点不留残余
 */
TEST_F(UT_CM_TRANS_CHANNEL_MGR_D6, FixedTransChannelActivateWithoutLogicLink)
{
    // 无对应逻辑链路时激活失败
    const uint16_t unknownLcid = 0x0200;
    SleTransLcidParam_S params = {};
    EXPECT_NE(CM_ActivateFixedTransChannel(unknownLcid, &params), CM_SUCCESS);
    EXPECT_FALSE(CM_IsExistFixedTransChannelByLcid(unknownLcid));
    EXPECT_TRUE(g_channelRecords.empty());
}

/*
 * @tc.desc: 按本端/对端传输通道标识查找：固定通道本端与对端标识相同均可命中；
 *   动态标识不会误查固定通道表；不存在的标识返回空
 */
TEST_F(UT_CM_TRANS_CHANNEL_MGR_D6, FindTransChannelByTcid)
{
    const uint16_t lcid = 0x0300;
    SleLogicLink_S *link = PrepareLogicLink(lcid);
    EXPECT_NE(link, nullptr);
    SleTransLcidParam_S params = {};
    EXPECT_EQ(CM_ActivateFixedTransChannel(lcid, &params), CM_SUCCESS);

    // 固定通道：本端与对端标识一致，两种方式均能找到
    EXPECT_NE(CM_FindTransChannelByLocalTcid(lcid, CM_TCID_SLE_CMTC), nullptr);
    EXPECT_NE(CM_FindTransChannelByRemoteTcid(lcid, CM_TCID_SLE_SMTC), nullptr);
    // 未激活的固定标识找不到
    EXPECT_EQ(CM_FindTransChannelByLocalTcid(lcid, CM_TCID_SLB_CMTC), nullptr);
    EXPECT_EQ(CM_FindTransChannelByRemoteTcid(lcid + 1, CM_TCID_SLE_CUTC), nullptr);
    // 动态范围标识在固定通道链路上找不到
    EXPECT_EQ(CM_FindTransChannelByLocalTcid(lcid, CM_TCID_UC_BEGIN), nullptr);
}

/*
 * @tc.desc: 动态传输通道全生命周期：激活进入建链中状态不通知；对端标识确定后通知激活成功；
 *   按本端/对端标识均可定位；释放后通知释放且节点回收；非法本端标识与空节点输入被拒绝
 */
TEST_F(UT_CM_TRANS_CHANNEL_MGR_D6, DynamicTransChannelLifecycle)
{
    const uint16_t lcid = 0x0400;
    SleLogicLink_S *link = PrepareLogicLink(lcid);
    EXPECT_NE(link, nullptr);

    // 本端标识非法（0）时激活失败
    CM_DynTransChanParam_S invalidParam = {};
    EXPECT_EQ(CM_ActivateDynamicTransChannel(lcid, &invalidParam), nullptr);

    // 激活进入建链中：节点创建成功但不发激活通知
    CM_DynTransChanParam_S param = {};
    param.localTcid = CM_TCID_UC_BEGIN;
    param.remoteTcid = CM_TRANS_INVALID_TCID;
    param.state = CM_TRANS_CHANNEL_STATE_ACTIVATING;
    param.transModeConfig.transMode = CM_TRANS_MODE_BASIC;
    SleTransLcid_S *node = CM_ActivateDynamicTransChannel(lcid, &param);
    EXPECT_NE(node, nullptr);
    EXPECT_TRUE(CM_IsExistDynamicTransChannelByLcid(lcid));
    EXPECT_FALSE(CM_IsExistFixedTransChannelByLcid(lcid));
    EXPECT_TRUE(g_channelRecords.empty());

    // 对端标识协商完成后状态迁到已激活并通知一次
    const uint8_t remoteTcid = CM_TCID_UC_BEGIN + 1;
    CM_DynamicTransChannelSetTcidAndChangeCbk(node, remoteTcid, CM_TRANS_CHANNEL_STATE_ACTIVATED);
    EXPECT_TRUE(HasChannelRecord(CM_TRANS_CHANNEL_STATE_ACTIVATED));
    EXPECT_EQ(RecordSizeWithResult(CM_TRANS_CHANNEL_STATE_ACTIVATED), 1U);
    // 状态不是激活完成时只更新标识不通知
    ClearChannelRecords();
    CM_DynamicTransChannelSetTcidAndChangeCbk(node, remoteTcid + 1, CM_TRANS_CHANNEL_STATE_RELEASING);
    EXPECT_TRUE(g_channelRecords.empty());
    // 空节点输入直接忽略
    CM_DynamicTransChannelSetTcidAndChangeCbk(nullptr, remoteTcid, CM_TRANS_CHANNEL_STATE_ACTIVATED);
    EXPECT_TRUE(g_channelRecords.empty());

    // 按本端/对端标识均可定位动态通道
    EXPECT_EQ(CM_FindTransChannelByLocalTcid(lcid, param.localTcid), node);
    EXPECT_EQ(CM_FindTransChannelByRemoteTcid(lcid, remoteTcid + 1), node);

    // 按对端标识释放：收到释放通知且节点回收
    ClearChannelRecords();
    CM_ReleaseDynamicTransChannelByRemoteTcid(node);
    EXPECT_TRUE(HasChannelRecord(CM_TRANS_CHANNEL_STATE_RELEASED));
    EXPECT_FALSE(CM_IsExistDynamicTransChannelByLcid(lcid));
    // 空节点释放无副作用
    CM_ReleaseDynamicTransChannelByLocalTcid(nullptr);
    CM_ReleaseDynamicTransChannelByRemoteTcid(nullptr);
}

/*
 * @tc.desc: 动态通道按lcid批量查询与按本端标识释放路径
 */
TEST_F(UT_CM_TRANS_CHANNEL_MGR_D6, DynamicTransChannelFindAndReleaseByLocal)
{
    const uint16_t lcid = 0x0500;
    SleLogicLink_S *link = PrepareLogicLink(lcid);
    EXPECT_NE(link, nullptr);

    CM_DynTransChanParam_S param = {};
    param.localTcid = CM_TCID_MC_BEGIN;
    param.remoteTcid = CM_TCID_MC_BEGIN + 1;
    param.state = CM_TRANS_CHANNEL_STATE_ACTIVATED;
    SleTransLcid_S *node = CM_ActivateDynamicTransChannel(lcid, &param);
    EXPECT_NE(node, nullptr);

    // 按lcid查动态通道可命中，未建链路查询未找到
    SDF_Traits traits = {.dtor = nullptr};
    SDF_Vector_S *vector = SDF_CreateVector(traits);
    EXPECT_NE(vector, nullptr);
    EXPECT_EQ(CM_FindDynTransChannelByLcid(lcid, vector), CM_SUCCESS);
    EXPECT_EQ(vector->size, 1U);
    SDF_DestroyVector(vector);
    vector = SDF_CreateVector(traits);
    EXPECT_NE(vector, nullptr);
    EXPECT_EQ(CM_FindDynTransChannelByLcid(lcid + 1, vector), CM_NOT_FOUND);
    SDF_DestroyVector(vector);

    // 按本端标识释放后节点回收
    CM_ReleaseDynamicTransChannelByLocalTcid(node);
    EXPECT_FALSE(CM_IsExistDynamicTransChannelByLcid(lcid));
}
