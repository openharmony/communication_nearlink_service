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

#include "cm_api.h"
#include "cm_def.h"
#include "cm_dli_mocker.h"
#include "cm_errno.h"
#include "cm_icb_api.h"
#include "cm_icb_def.h"
#include "cm_icb_init.h"
#include "cm_icb_inner_api.h"
#include "cm_icb_mgr.h"
#include "cm_util_test.h"
#include "dli_errno.h"
#include "dli_event_struct.h"
#include "sdf_mem.h"

namespace {
struct IcbConnRecord {
    uint32_t state;
    uint32_t errorCode;
    uint8_t id;
    uint8_t channelCnt;
    uint16_t firstConnHandle;
};

std::vector<IcbConnRecord> g_connRecords;
int g_labelReportCount = 0;
uint32_t g_labelReportErrorCode = CM_ICB_SUCCESS;
int g_qualityCount = 0;
int g_connStatusCount = 0;
int g_freqBandCount = 0;
CM_FreqBandSwitchParam g_freqBandParam = {};

void IcbConnectionCbk(CM_ICBConnection *connection)
{
    if (connection == nullptr) {
        return;
    }
    IcbConnRecord record = {};
    record.state = connection->state;
    record.errorCode = connection->errorCode;
    record.id = connection->id;
    record.channelCnt = connection->channelCnt;
    if (connection->channel != nullptr && connection->channelCnt > 0) {
        record.firstConnHandle = connection->channel[0].connHandle;
    }
    g_connRecords.push_back(record);
}

void IcbLabelReportCbk(CM_ICBLabelReportParam *param)
{
    if (param == nullptr) {
        return;
    }
    g_labelReportCount++;
    g_labelReportErrorCode = param->errorCode;
}

void IcbQualityReportCbk(CM_ICBQuality *quality)
{
    if (quality == nullptr) {
        return;
    }
    g_qualityCount++;
}

void IcbConnStatusCbk(ICBConnectionType type, CM_TransChan_S *trans)
{
    (void)type;
    (void)trans;
    g_connStatusCount++;
}

void IcbFreqBandListener(CM_FreqBandSwitchParam *param)
{
    if (param == nullptr) {
        return;
    }
    g_freqBandCount++;
    g_freqBandParam = *param;
}

void ClearIcbRecords(void)
{
    g_connRecords.clear();
    g_labelReportCount = 0;
    g_labelReportErrorCode = CM_ICB_SUCCESS;
    g_qualityCount = 0;
    g_connStatusCount = 0;
    g_freqBandCount = 0;
    g_freqBandParam = {};
}

void FireIcbCbk(uint16_t opcode, void *context, uint16_t status, DLI_ExecuteCmdRetParam *cmdRes)
{
    const DLI_CbkLineStru *table = DLI_GetIcbCbk();
    ASSERT_NE(table, nullptr);
    for (uint8_t i = 0; i < DLI_GetIcbCbkSize(); i++) {
        if (table[i].opcode == opcode && table[i].func != nullptr) {
            table[i].func(context, status, cmdRes);
            return;
        }
    }
}

void FireIcbDisconnectCbk(void *context, uint16_t status, DLI_ExecuteCmdRetParam *cmdRes)
{
    const DLI_CbkLineStru *table = DLI_GetDisconectCbk();
    ASSERT_NE(table, nullptr);
    for (uint8_t i = 0; i < DLI_GetDisconnectCbkSize(); i++) {
        if (table[i].opcode == DLI_CBK_DISCONNECT && table[i].func != nullptr) {
            table[i].func(context, status, cmdRes);
            return;
        }
    }
}

DLI_SetIOGParamEvt *MakeSetIogParamEvt(uint8_t id, uint8_t paramCnt, const uint16_t *connHandles)
{
    uint32_t size = sizeof(DLI_SetIOGParamEvt) + paramCnt * sizeof(uint16_t);
    DLI_SetIOGParamEvt *evt = (DLI_SetIOGParamEvt *)SDF_MemZalloc(size);
    if (evt == nullptr) {
        return nullptr;
    }
    evt->id = id;
    evt->paramCnt = paramCnt;
    for (uint8_t i = 0; i < paramCnt; i++) {
        evt->connHandle[i] = connHandles[i];
    }
    return evt;
}

// 注入一次单播参数设置完成事件，创建id对应的一组同步通道
void FireSetIogParamSuccess(uint8_t id, uint16_t connHandle)
{
    DLI_ICGCbkParam context = {};
    context.type = CM_IOB;
    context.id = id;
    context.connHandleNum = 1;
    context.connHandle[0] = connHandle;
    DLI_SetIOGParamEvt *evt = MakeSetIogParamEvt(id, 1, &connHandle);
    ASSERT_NE(evt, nullptr);
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CBK_SET_IOG_PARAM;
    cmdRes.size = sizeof(DLI_SetIOGParamEvt) + sizeof(uint16_t);
    cmdRes.eventParameter = evt;
    FireIcbCbk(DLI_CBK_SET_IOG_PARAM, &context, DLI_SUCCESS, &cmdRes);
    SDF_MemFree(evt);
}

// 注入一次单播建链成功事件
void FireIobEstablishedSuccess(uint16_t connHandle)
{
    DLI_ICBEstablishedEvt evt = {};
    evt.connHandle = connHandle;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CBK_IOB_ESTABLISHED;
    cmdRes.size = sizeof(evt);
    cmdRes.eventParameter = &evt;
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, nullptr, DLI_SUCCESS, &cmdRes);
}
} // namespace

class UT_CM_ICB_MGR_D6 : public testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    virtual void SetUp()
    {
        EXPECT_EQ(CM_Init(), CM_SUCCESS);
        EXPECT_EQ(CM_ICBEnable(), CM_SUCCESS);
        EXPECT_TRUE(CM_ICBIsInited());
        ClearIcbRecords();
        CM_ICBCallback cbk = {};
        cbk.connectionCbk = IcbConnectionCbk;
        cbk.labelReportCbk = IcbLabelReportCbk;
        cbk.qualityReportCbk = IcbQualityReportCbk;
        EXPECT_EQ(CM_ICBMgrRegisterCb(&cbk), CM_SUCCESS);
        EXPECT_EQ(CM_RegisterICBConnectionCbk(IcbConnStatusCbk), CM_SUCCESS);
        DLI_SetIcbStubRet(DLI_SUCCESS);
    }

    virtual void TearDown()
    {
        // 频段监听链表不随去初始化清理，必须对称反注册避免重复注册
        CM_ICBMgrUnlistenFreqBandSwitchEvent(IcbFreqBandListener);
        CM_UnregisterICBConnectionCbk();
        CM_ICBMgrUnregisterCb();
        CM_ICBDisable();
        CM_DeInit();
        DLI_SetIcbStubRet(DLI_SUCCESS);
    }
};

/*
 * @tc.desc: 同步链路管理接口三层拒绝路径：入参不完整被接口校验层拒绝；参数合法但未建参数组时
 *   被管理模块拒绝；建组后走通；底层命令失败时各接口返回失败；参数组重复设置被拒绝
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbMgrGuardBranches)
{
    const uint8_t icgId = 0x10;
    const uint16_t connHandle = 0x0101;

    // 入参不完整：接口校验层直接拒绝
    CM_ICGLabelParam emptyLabel = {};
    emptyLabel.type = CM_IOB;
    emptyLabel.id = icgId;
    EXPECT_NE(CM_ICGSetLabel(&emptyLabel, false, false), CM_SUCCESS);
    CM_ICBDataPath emptyPath = {};
    emptyPath.connHandle = connHandle;
    EXPECT_NE(CM_ICBSetupDataPath(&emptyPath), CM_SUCCESS);

    // 参数完整但参数组未创建：管理模块按错误码拒绝
    CM_ICBChannel labelCh[1] = {};
    labelCh[0].connHandle = connHandle;
    CM_ICGLabelParam labelParam = {};
    labelParam.type = CM_IOB;
    labelParam.id = icgId;
    labelParam.icbCnt = 1;
    labelParam.icb = labelCh;
    EXPECT_NE(CM_ICGSetLabel(&labelParam, false, false), CM_SUCCESS);

    CM_ICBChannel connCh[1] = {};
    connCh[0].connHandle = connHandle;
    CM_ICBConnectionParam connParam = {};
    connParam.type = CM_IOB;
    connParam.id = icgId;
    connParam.channelCnt = 1;
    connParam.channel = connCh;
    EXPECT_NE(CM_ICBAddConnection(&connParam, false), CM_SUCCESS);
    EXPECT_NE(CM_ICBDelConnection(&connParam), CM_SUCCESS);

    uint16_t updHandles[1] = { connHandle };
    CM_ICGUpdatedParam updateParam = {};
    updateParam.type = CM_IOB;
    updateParam.id = icgId;
    updateParam.icbCnt = 1;
    updateParam.connHandle = updHandles;
    EXPECT_NE(CM_ICGUpdateParam(&updateParam), CM_SUCCESS);

    uint8_t codecCfg[1] = { 0 };
    CM_ICBDataPath dataPath = {};
    dataPath.connHandle = connHandle;
    dataPath.codecConfigData = codecCfg;
    dataPath.codecConfigLen = 1;
    EXPECT_NE(CM_ICBSetupDataPath(&dataPath), CM_SUCCESS);
    CM_ICBRemovedDataPath removedPath = {};
    removedPath.connHandle = connHandle;
    EXPECT_NE(CM_ICBRemoveDataPath(&removedPath), CM_SUCCESS);

    // 参数组创建后：设置接口走通（普通接口由桩返回成功，扩展接口未注册时默认成功）
    FireSetIogParamSuccess(icgId, connHandle);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOG_CREATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connRecords[0].channelCnt, 1U);

    CM_ICBAutorateParam autorateItems[1] = {};
    CM_ICGAutorateParam autorateParam = {};
    autorateParam.type = CM_IOB;
    autorateParam.id = icgId;
    autorateParam.icbCnt = 1;
    autorateParam.icbParam = autorateItems;
    EXPECT_EQ(CM_ICGSetAutorateParam(&autorateParam, true), CM_SUCCESS);
    EXPECT_EQ(CM_ICGSetAutorateParam(&autorateParam, false), CM_SUCCESS);

    CM_ICBParam::CM_ICB icbItems[1] = {};
    CM_ICBParam setItems[1] = {};
    setItems[0].param = icbItems;
    CM_ICGParam icgParam = {};
    icgParam.type = CM_IOB;
    icgParam.id = icgId;
    icgParam.icbCnt = 1;
    icgParam.paramCnt = 1;
    icgParam.icbParam = setItems;
    // 参数组已存在，重复设置被拒绝
    EXPECT_NE(CM_ICGSetParam(&icgParam), CM_SUCCESS);

    // 建链与数据路径走通
    EXPECT_EQ(CM_ICBAddConnection(&connParam, false), CM_SUCCESS);
    EXPECT_EQ(CM_ICBAddConnection(&connParam, true), CM_SUCCESS);
    EXPECT_EQ(CM_ICBSetupDataPath(&dataPath), CM_SUCCESS);
    EXPECT_EQ(CM_ICBRemoveDataPath(&removedPath), CM_SUCCESS);
    EXPECT_EQ(CM_ICBDelConnection(&connParam), CM_SUCCESS);

    // 底层命令失败时各接口返回失败
    DLI_SetIcbStubRet(DLI_UNSPECIFIED_ERROR);
    CM_ICGRemovedParam removedParam = {};
    removedParam.type = CM_IOB;
    removedParam.id = icgId;
    EXPECT_NE(CM_ICGRemoveParam(&removedParam), CM_SUCCESS);
    EXPECT_NE(CM_ICGSetAutorateParam(&autorateParam, false), CM_SUCCESS);
    EXPECT_NE(CM_ICBAddConnection(&connParam, false), CM_SUCCESS);
    EXPECT_NE(CM_ICBDelConnection(&connParam), CM_SUCCESS);
    EXPECT_NE(CM_ICBSetupDataPath(&dataPath), CM_SUCCESS);
    EXPECT_NE(CM_ICBRemoveDataPath(&removedPath), CM_SUCCESS);
    EXPECT_NE(CM_ICGSetParam(&icgParam), CM_SUCCESS);
}

/*
 * @tc.desc: 参数设置完成事件的异常输入分支：空上下文、失败状态、空事件、标识不匹配、
 *   通道数越界均上报失败且不建节点；合法事件建组并通知成功；重复事件按已存在处理
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbSetParamEvtAbnormalInputs)
{
    const uint8_t icgId = 0x20;
    const uint16_t connHandle = 0x0202;
    DLI_ICGCbkParam context = {};
    context.type = CM_IOB;
    context.id = icgId;

    // 空上下文：直接返回不上报
    FireIcbCbk(DLI_CBK_SET_IOG_PARAM, nullptr, DLI_SUCCESS, nullptr);
    EXPECT_TRUE(g_connRecords.empty());

    // 失败状态：上报失败
    DLI_SetIOGParamEvt *evt = MakeSetIogParamEvt(icgId, 1, &connHandle);
    ASSERT_NE(evt, nullptr);
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CBK_SET_IOG_PARAM;
    cmdRes.size = sizeof(DLI_SetIOGParamEvt) + sizeof(uint16_t);
    cmdRes.eventParameter = evt;
    FireIcbCbk(DLI_CBK_SET_IOG_PARAM, &context, DLI_UNSPECIFIED_ERROR, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOG_CREATED);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 空事件体：上报失败
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_SET_IOG_PARAM, &context, DLI_SUCCESS, nullptr);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 标识不匹配与通道数越界：上报失败
    evt->id = icgId + 1;
    evt->paramCnt = 0;
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_SET_IOG_PARAM, &context, DLI_SUCCESS, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    evt->id = icgId;
    evt->paramCnt = CM_MAX_CHANNEL_COUNT + 1;
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_SET_IOG_PARAM, &context, DLI_SUCCESS, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
    SDF_MemFree(evt);

    // 合法事件：建组成功
    ClearIcbRecords();
    FireSetIogParamSuccess(icgId, connHandle);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
    EXPECT_EQ(g_connRecords[0].firstConnHandle, connHandle);

    // 重复事件：节点已存在，按已存在通知
    ClearIcbRecords();
    FireSetIogParamSuccess(icgId, connHandle + 1);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
}

/*
 * @tc.desc: 组播参数设置完成事件创建IMG组并携带组播组句柄；删除参数事件按类型上报删除状态，
 *   标识不匹配或节点不存在时上报失败
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbImgSetAndRemoveParamEvt)
{
    const uint8_t imgId = 0x30;
    const uint16_t gHandle = 0x0303;
    const uint16_t connHandle = 0x0304;

    DLI_ICGCbkParam context = {};
    context.type = CM_IMB;
    context.id = imgId;
    uint32_t evtSize = sizeof(DLI_SetIMGParamEvt) + sizeof(uint16_t);
    DLI_SetIMGParamEvt *evt = (DLI_SetIMGParamEvt *)SDF_MemZalloc(evtSize);
    ASSERT_NE(evt, nullptr);
    evt->id = imgId;
    evt->gHandle = gHandle;
    evt->paramCnt = 1;
    evt->connHandle[0] = connHandle;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CBK_SET_IMG_PARAM;
    cmdRes.size = evtSize;
    cmdRes.eventParameter = evt;

    // 合法事件：创建IMG组成功
    FireIcbCbk(DLI_CBK_SET_IMG_PARAM, &context, DLI_SUCCESS, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IMG_CREATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 重复事件：节点已存在
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_SET_IMG_PARAM, &context, DLI_SUCCESS, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
    SDF_MemFree(evt);

    // 删除事件：标识不匹配上报失败（失败上报会追加一条记录，先清空）
    ClearIcbRecords();
    DLI_ICGCbkParam rmContext = {};
    rmContext.type = CM_IMB;
    rmContext.id = imgId;
    DLI_RemoveICGParamEvt rmEvt = {};
    rmEvt.id = imgId + 1;
    DLI_ExecuteCmdRetParam rmCmdRes = {};
    rmCmdRes.cmdOpcode = DLI_CBK_REMOVE_ICG_PARAM;
    rmCmdRes.size = sizeof(rmEvt);
    rmCmdRes.eventParameter = &rmEvt;
    FireIcbCbk(DLI_CBK_REMOVE_ICG_PARAM, &rmContext, DLI_SUCCESS, &rmCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 删除事件：失败状态上报失败
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_REMOVE_ICG_PARAM, &rmContext, DLI_UNSPECIFIED_ERROR, &rmCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 删除事件：匹配删除成功并通知IMG已删除
    rmEvt.id = imgId;
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_REMOVE_ICG_PARAM, &rmContext, DLI_SUCCESS, &rmCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IMG_REMOVED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 节点已删除，再次删除上报失败
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_REMOVE_ICG_PARAM, &rmContext, DLI_SUCCESS, &rmCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
}

/*
 * @tc.desc: 删除参数事件按类型精确匹配：同id存在IOB节点时按IMG类型删除不得误删，需上报失败；
 *   按IOB类型删除才成功
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbRemoveSameIdDifferentTypeEvt)
{
    const uint8_t sameId = 0x38;
    const uint16_t connHandle = 0x0808;
    FireSetIogParamSuccess(sameId, connHandle);
    ClearIcbRecords();

    DLI_ICGCbkParam rmContext = {};
    rmContext.id = sameId;
    DLI_RemoveICGParamEvt rmEvt = {};
    rmEvt.id = sameId;
    DLI_ExecuteCmdRetParam rmCmdRes = {};
    rmCmdRes.cmdOpcode = DLI_CBK_REMOVE_ICG_PARAM;
    rmCmdRes.size = sizeof(rmEvt);
    rmCmdRes.eventParameter = &rmEvt;

    // 按IMG类型删除同id节点：链表仅有IOB节点，类型不匹配不得误删，上报失败
    rmContext.type = CM_IMB;
    FireIcbCbk(DLI_CBK_REMOVE_ICG_PARAM, &rmContext, DLI_SUCCESS, &rmCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 按IOB类型删除同id节点：节点仍在，删除成功
    rmContext.type = CM_IOB;
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_REMOVE_ICG_PARAM, &rmContext, DLI_SUCCESS, &rmCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOG_REMOVED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
}

/*
 * @tc.desc: 同步链路建立完成事件：句柄匹配且成功时通知建链成功并触发连接状态回调，
 *   未建链时失败事件按上下文句柄定位节点上报失败，建链成功后迟到的失败事件忽略；
 *   断链事件按被动/主动连接区别处理节点回收
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbEstablishedAndDisconnectEvt)
{
    const uint8_t icgId = 0x40;
    const uint16_t connHandle = 0x0404;
    const uint16_t lcid = 0x0405;
    FireSetIogParamSuccess(icgId, connHandle);
    ClearIcbRecords();

    DLI_ICBEstablishedEvt evt = {};
    evt.connHandle = connHandle;
    evt.lcid = lcid;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CBK_IOB_ESTABLISHED;
    cmdRes.size = sizeof(evt);
    cmdRes.eventParameter = &evt;

    // 空事件体：直接返回
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, nullptr, DLI_SUCCESS, nullptr);
    EXPECT_TRUE(g_connRecords.empty());

    // 句柄不匹配：找不到节点不上报
    evt.connHandle = connHandle + 1;
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, nullptr, DLI_SUCCESS, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());

    // 未建链时失败事件：按上下文中的句柄定位节点上报建链失败
    DLI_ICGCbkParam context = {};
    context.type = CM_IOB;
    context.id = icgId;
    context.connHandleNum = 1;
    context.connHandle[0] = connHandle;
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &context, DLI_UNSPECIFIED_ERROR, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOB_CREATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_FAILED);
    EXPECT_EQ(g_connRecords[0].firstConnHandle, connHandle);

    // 成功事件：建链成功通知 + 连接状态回调
    evt.connHandle = connHandle;
    ClearIcbRecords();
    int statusBefore = g_connStatusCount;
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, nullptr, DLI_SUCCESS, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOB_CREATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
    EXPECT_GT(g_connStatusCount, statusBefore);

    // 建链成功后收到迟到失败事件：已建链句柄忽略，不回退成失败
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &context, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());

    // 断链事件：主动建链的节点通知单通道删除后保留
    ClearIcbRecords();
    UT_CM_SleDisconnectEvt(connHandle, 0);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_ICB_DELETED);

    // 被动建链的节点断链后整组回收
    DLI_ICBConnectReqEvt reqEvt = {};
    reqEvt.connHandle = connHandle + 1;
    reqEvt.lcid = lcid + 1;
    reqEvt.icgId = icgId + 1;
    DLI_ExecuteCmdRetParam reqCmdRes = {};
    reqCmdRes.cmdOpcode = DLI_CBK_IOB_CONNECT_REQ;
    reqCmdRes.size = sizeof(reqEvt);
    reqCmdRes.eventParameter = &reqEvt;
    FireIcbCbk(DLI_CBK_IOB_CONNECT_REQ, nullptr, DLI_SUCCESS, &reqCmdRes);
    ClearIcbRecords();
    UT_CM_SleDisconnectEvt(connHandle + 1, 0);
    ASSERT_EQ(g_connRecords.size(), 2U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_ICB_DELETED);
}

/*
 * @tc.desc: 建链命令错误事件（DLI_CMD_ERROR_EVT）：未建链句柄按上下文上报建链失败且不触发连接状态回调，
 *   已建链句柄忽略迟到错误；空上下文不上报；扩展create命令按DLI_ICGCbkParam上报失败；
 *   accept命令按上下文句柄定位被动节点，上报拒绝并回收节点
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbEstablishedCmdErrorEvt)
{
    const uint8_t icgId = 0x41;
    const uint16_t connHandle = 0x0410;
    FireSetIogParamSuccess(icgId, connHandle);
    ClearIcbRecords();

    DLI_ICGCbkParam context = {};
    context.type = CM_IOB;
    context.id = icgId;
    context.connHandleNum = 1;
    context.connHandle[0] = connHandle;
    DLI_CommandErrorStru errorEvt = {};
    errorEvt.cmd = DLI_CREATE_IOB;
    errorEvt.status = DLI_COMMAND_TIMEOUT;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CMD_ERROR_EVT;
    cmdRes.size = sizeof(errorEvt);
    cmdRes.eventParameter = &errorEvt;

    // 未建链句柄收到create命令错误：上报建链失败，不触发连接状态回调
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &context, DLI_UNSPECIFIED_ERROR, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOB_CREATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_FAILED);
    EXPECT_EQ(g_connRecords[0].firstConnHandle, connHandle);
    EXPECT_EQ(g_connStatusCount, 0);

    // 建链成功后收到迟到错误：直接忽略，不回退成失败
    ClearIcbRecords();
    FireIobEstablishedSuccess(connHandle);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &context, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());

    // 空上下文：直接忽略不上报
    errorEvt.cmd = DLI_ACCEPT_IOB_REQ;
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, nullptr, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());

    // autorate扩展create命令（0x2816）按DLI_ICGCbkParam上下文上报建链失败
    const uint8_t extIcgId = 0x43;
    const uint16_t extConnHandle = 0x0411;
    FireSetIogParamSuccess(extIcgId, extConnHandle);
    ClearIcbRecords();
    DLI_ICGCbkParam extContext = {};
    extContext.type = CM_IOB;
    extContext.id = extIcgId;
    extContext.connHandleNum = 1;
    extContext.connHandle[0] = extConnHandle;
    errorEvt.cmd = 0x2816;
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &extContext, DLI_UNSPECIFIED_ERROR, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOB_CREATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_FAILED);
    EXPECT_EQ(g_connRecords[0].firstConnHandle, extConnHandle);
    ClearIcbRecords();

    // accept命令错误：按上下文句柄定位被动节点，上报拒绝并回收节点
    const uint8_t passiveIcgId = 0x44;
    const uint16_t passiveConnHandle = 0x0412;
    const uint16_t passiveLcid = 0x0413;
    DLI_ICBConnectReqEvt reqEvt = {};
    reqEvt.connHandle = passiveConnHandle;
    reqEvt.lcid = passiveLcid;
    reqEvt.icgId = passiveIcgId;
    DLI_ExecuteCmdRetParam reqCmdRes = {};
    reqCmdRes.cmdOpcode = DLI_CBK_IOB_CONNECT_REQ;
    reqCmdRes.size = sizeof(reqEvt);
    reqCmdRes.eventParameter = &reqEvt;
    FireIcbCbk(DLI_CBK_IOB_CONNECT_REQ, nullptr, DLI_SUCCESS, &reqCmdRes);
    ClearIcbRecords();
    DLI_ICGCbkParam acceptContext = {};
    acceptContext.type = CM_IOB;
    acceptContext.connHandleNum = 1;
    acceptContext.connHandle[0] = passiveConnHandle;
    errorEvt.cmd = DLI_ACCEPT_IOB_REQ;
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &acceptContext, DLI_UNSPECIFIED_ERROR, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOB_REJECTED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_IOB_FAILED);
    EXPECT_EQ(g_connRecords[0].id, passiveIcgId);
    EXPECT_EQ(g_connRecords[0].firstConnHandle, passiveConnHandle);

    // 被动节点已回收，再次收到同一accept错误不再上报
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &acceptContext, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());
}

/*
 * @tc.desc: 被动建链失败事件：按accept上下文句柄定位被动节点，上报拒绝并回收节点且不触发连接状态回调；
 *   被动节点已回收后再次收到失败事件不再上报
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbAcceptEstablishedFailEvt)
{
    const uint8_t passiveIcgId = 0x45;
    const uint16_t passiveConnHandle = 0x0414;
    const uint16_t passiveLcid = 0x0415;

    DLI_ICBConnectReqEvt reqEvt = {};
    reqEvt.connHandle = passiveConnHandle;
    reqEvt.lcid = passiveLcid;
    reqEvt.icgId = passiveIcgId;
    DLI_ExecuteCmdRetParam reqCmdRes = {};
    reqCmdRes.cmdOpcode = DLI_CBK_IOB_CONNECT_REQ;
    reqCmdRes.size = sizeof(reqEvt);
    reqCmdRes.eventParameter = &reqEvt;
    FireIcbCbk(DLI_CBK_IOB_CONNECT_REQ, nullptr, DLI_SUCCESS, &reqCmdRes);
    ClearIcbRecords();

    DLI_ICBEstablishedEvt evt = {};
    evt.connHandle = passiveConnHandle;
    evt.lcid = passiveLcid;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_IOB_ESTABLISHED_EVT;
    cmdRes.size = sizeof(evt);
    cmdRes.eventParameter = &evt;
    DLI_ICGCbkParam acceptContext = {};
    acceptContext.type = CM_IOB;
    acceptContext.connHandleNum = 1;
    acceptContext.connHandle[0] = passiveConnHandle;

    // 被动建链失败事件：按上下文句柄命中被动节点，上报拒绝并回收节点
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &acceptContext, DLI_UNSPECIFIED_ERROR, &cmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOB_REJECTED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_IOB_FAILED);
    EXPECT_EQ(g_connRecords[0].id, passiveIcgId);
    EXPECT_EQ(g_connRecords[0].channelCnt, 1U);
    EXPECT_EQ(g_connRecords[0].firstConnHandle, passiveConnHandle);
    EXPECT_EQ(g_connStatusCount, 0);

    // 被动节点已回收，再次收到同一失败事件不再上报
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_IOB_ESTABLISHED, &acceptContext, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());
}

/*
 * @tc.desc: 断链命令错误事件（DLI_CMD_ERROR_EVT）：按DLI_CommandErrorStru解析后直接返回，
 *   不能误当断链事件匹配并清除已建链通道；错误事件长度不足时同样忽略
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbDisconnectCmdErrorEvt)
{
    const uint8_t icgId = 0x42;
    const uint16_t connHandle = static_cast<uint16_t>(((DLI_DISCONNECT & 0xFF) << 8) | 0x20);
    FireSetIogParamSuccess(icgId, connHandle);
    ClearIcbRecords();
    FireIobEstablishedSuccess(connHandle);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);
    ClearIcbRecords();

    // DLI_DisconnectEvt的connHandle位于偏移1~2字节，对应status高字节和cmd低字节，
    // 构造该两字节与已建链connHandle一致，确保旧误解析逻辑会命中节点
    DLI_CommandErrorStru errorEvt = {};
    errorEvt.status = static_cast<uint16_t>(((connHandle & 0xFF) << 8) | DLI_COMMAND_TIMEOUT);
    errorEvt.cmd = static_cast<uint16_t>(DLI_DISCONNECT);
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CMD_ERROR_EVT;
    cmdRes.size = sizeof(errorEvt);
    cmdRes.eventParameter = &errorEvt;
    FireIcbDisconnectCbk(nullptr, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());
    EXPECT_EQ(g_connStatusCount, 0);

    // 错误事件长度不足：直接忽略，不产生断链回调
    cmdRes.size = sizeof(errorEvt) - 1;
    FireIcbDisconnectCbk(nullptr, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_TRUE(g_connRecords.empty());
}

/*
 * @tc.desc: 质量报告与参数更新事件：单播报告转换后上报一次；组播报告跳过无效句柄通道；
 *   参数更新成功/失败/命令错误三分支按预期上报
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbQualityAndParamUpdateEvt)
{
    const uint8_t icgId = 0x50;
    const uint16_t connHandle = 0x0505;
    const uint16_t lcid = 0x0506;
    FireSetIogParamSuccess(icgId, connHandle);
    ClearIcbRecords();

    // 单播质量报告：转换后上报
    DLI_IOBQualityReportEvt qualityEvt = {};
    qualityEvt.connHandle = connHandle;
    qualityEvt.rssi = -60;
    DLI_ExecuteCmdRetParam qualityCmdRes = {};
    qualityCmdRes.cmdOpcode = DLI_CBK_IOB_REPORT_PARAM;
    qualityCmdRes.size = sizeof(qualityEvt);
    qualityCmdRes.eventParameter = &qualityEvt;
    FireIcbCbk(DLI_CBK_IOB_REPORT_PARAM, nullptr, DLI_SUCCESS, &qualityCmdRes);
    EXPECT_EQ(g_qualityCount, 1);

    // 组播质量报告：无效句柄通道跳过，有效通道上报
    uint32_t imbSize = sizeof(DLI_IMBQualityReportEvt) + 2 * sizeof(DLI_nodeChannelInfo);
    DLI_IMBQualityReportEvt *imbEvt = (DLI_IMBQualityReportEvt *)SDF_MemZalloc(imbSize);
    ASSERT_NE(imbEvt, nullptr);
    imbEvt->txCount = 2;
    imbEvt->channelInfo[0].channelConnHandle = 0;
    imbEvt->channelInfo[1].channelConnHandle = 1;
    DLI_ExecuteCmdRetParam imbCmdRes = {};
    imbCmdRes.cmdOpcode = DLI_CBK_IMB_REPORT_PARAM;
    imbCmdRes.size = imbSize;
    imbCmdRes.eventParameter = imbEvt;
    FireIcbCbk(DLI_CBK_IMB_REPORT_PARAM, nullptr, DLI_SUCCESS, &imbCmdRes);
    EXPECT_EQ(g_qualityCount, 2);
    SDF_MemFree(imbEvt);

    // 参数更新：成功分支
    DLI_ICBParamUpdateEvt updateEvt = {};
    updateEvt.connHandle = connHandle;
    updateEvt.lcid = lcid;
    DLI_ExecuteCmdRetParam updateCmdRes = {};
    updateCmdRes.cmdOpcode = DLI_CBK_IOG_PARAM_UPDATE;
    updateCmdRes.size = sizeof(updateEvt);
    updateCmdRes.eventParameter = &updateEvt;
    FireIcbCbk(DLI_CBK_IOG_PARAM_UPDATE, nullptr, DLI_SUCCESS, &updateCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOG_UPDATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 参数更新：失败分支
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_IOG_PARAM_UPDATE, nullptr, DLI_UNSPECIFIED_ERROR, &updateCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_NE(g_connRecords[0].errorCode, CM_ICB_SUCCESS);

    // 参数更新：命令错误事件分支
    DLI_CommandErrorStru errorEvt = {};
    errorEvt.cmd = DLI_SETUP_ICB_DATA_PATH;
    errorEvt.status = DLI_UNSPECIFIED_ERROR;
    DLI_ExecuteCmdRetParam errorCmdRes = {};
    errorCmdRes.cmdOpcode = DLI_CMD_ERROR_EVT;
    errorCmdRes.size = sizeof(errorEvt);
    errorCmdRes.eventParameter = &errorEvt;
    DLI_ICGCbkParam context = {};
    context.type = CM_IOB;
    context.id = icgId;
    ClearIcbRecords();
    FireIcbCbk(DLI_CBK_IOG_PARAM_UPDATE, &context, DLI_UNSPECIFIED_ERROR, &errorCmdRes);
    ASSERT_EQ(g_connRecords.size(), 1U);
    EXPECT_EQ(g_connRecords[0].state, CM_ICB_STATE_IOG_UPDATED);
    EXPECT_EQ(g_connRecords[0].errorCode, CM_ICB_STATUS_EVENT_FAILED);

    // 参数更新：句柄不匹配时不上报
    ClearIcbRecords();
    updateEvt.connHandle = connHandle + 0x10;
    FireIcbCbk(DLI_CBK_IOG_PARAM_UPDATE, nullptr, DLI_SUCCESS, &updateCmdRes);
    EXPECT_TRUE(g_connRecords.empty());
}

/*
 * @tc.desc: 标签设置与上报：设置label后节点通道回填链路标识；标签上报成功事件携带标签信息，
 *   失败状态按上下文句柄逐个上报失败；换频通知携带回填后的链路标识
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbLabelReportEvt)
{
    const uint8_t icgId = 0x70;
    const uint16_t connHandle = 0x0707;
    const uint16_t lcid = 0x0708;
    FireSetIogParamSuccess(icgId, connHandle);

    // 设置label成功后节点通道回填lcid
    CM_ICBChannel labelCh[1] = {};
    labelCh[0].connHandle = connHandle;
    labelCh[0].lcid = lcid;
    CM_ICGLabelParam labelParam = {};
    labelParam.type = CM_IOB;
    labelParam.id = icgId;
    labelParam.icbCnt = 1;
    labelParam.icb = labelCh;
    EXPECT_EQ(CM_ICGSetLabel(&labelParam, false, false), CM_SUCCESS);

    // 标签上报成功事件：上报一份标签信息
    uint32_t evtSize = sizeof(DLI_ICGLabelReportEvt) + sizeof(DLI_ICGLabel);
    DLI_ICGLabelReportEvt *evt = (DLI_ICGLabelReportEvt *)SDF_MemZalloc(evtSize);
    ASSERT_NE(evt, nullptr);
    evt->connHandle = connHandle;
    evt->lcid = lcid;
    evt->icgId = icgId;
    evt->labelCnt = 1;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CBK_IOG_LABEL_REPORT;
    cmdRes.size = evtSize;
    cmdRes.eventParameter = evt;
    FireIcbCbk(DLI_CBK_IOG_LABEL_REPORT, nullptr, DLI_SUCCESS, &cmdRes);
    EXPECT_EQ(g_labelReportCount, 1);
    EXPECT_EQ(g_labelReportErrorCode, CM_ICB_SUCCESS);

    // 失败状态且带上下文：按上下文句柄逐个上报失败
    DLI_ICGCbkParam context = {};
    context.type = CM_IOB;
    context.id = icgId;
    context.connHandleNum = 1;
    context.connHandle[0] = connHandle;
    FireIcbCbk(DLI_CBK_IOG_LABEL_REPORT, &context, DLI_UNSPECIFIED_ERROR, &cmdRes);
    EXPECT_EQ(g_labelReportCount, 2);
    EXPECT_NE(g_labelReportErrorCode, CM_ICB_SUCCESS);
    SDF_MemFree(evt);

    // 换频通知携带回填后的链路标识
    EXPECT_EQ(CM_ListenFreqBandSwitchEvent(IcbFreqBandListener), CM_SUCCESS);
    DLI_FreqBandSwitchEvt freqEvt = {};
    freqEvt.connHandle = connHandle;
    freqEvt.oldFreqBand = 0;
    freqEvt.newFreqBand = 1;
    DLI_ExecuteCmdRetParam freqCmdRes = {};
    freqCmdRes.cmdOpcode = DLI_CBK_SWITCH_FREQ_BAND;
    freqCmdRes.size = sizeof(freqEvt);
    freqCmdRes.eventParameter = &freqEvt;
    FireIcbCbk(DLI_CBK_SWITCH_FREQ_BAND, nullptr, DLI_SUCCESS, &freqCmdRes);
    EXPECT_EQ(g_freqBandCount, 1);
    EXPECT_EQ(g_freqBandParam.lcid, lcid);
    EXPECT_EQ(CM_UnlistenFreqBandSwitchEvent(IcbFreqBandListener), CM_SUCCESS);
}

/*
 * @tc.desc: 频段切换事件：无监听或空事件时不崩溃；重复监听与重复取消均为幂等成功
 */
TEST_F(UT_CM_ICB_MGR_D6, IcbFreqBandSwitchEvt)
{
    // 监听注册：重复注册幂等
    EXPECT_EQ(CM_ListenFreqBandSwitchEvent(IcbFreqBandListener), CM_SUCCESS);
    EXPECT_EQ(CM_ListenFreqBandSwitchEvent(IcbFreqBandListener), CM_SUCCESS);

    DLI_FreqBandSwitchEvt evt = {};
    evt.connHandle = 0x0606;
    evt.oldFreqBand = 0;
    evt.newFreqBand = 1;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.cmdOpcode = DLI_CBK_SWITCH_FREQ_BAND;
    cmdRes.size = sizeof(evt);
    cmdRes.eventParameter = &evt;

    // 空事件体：不崩溃不上报
    FireIcbCbk(DLI_CBK_SWITCH_FREQ_BAND, nullptr, DLI_SUCCESS, nullptr);
    EXPECT_EQ(g_freqBandCount, 0);

    // 取消监听：重复取消幂等
    EXPECT_EQ(CM_UnlistenFreqBandSwitchEvent(IcbFreqBandListener), CM_SUCCESS);
    EXPECT_EQ(CM_UnlistenFreqBandSwitchEvent(IcbFreqBandListener), CM_SUCCESS);

    // 已取消监听后合法事件不再上报
    FireIcbCbk(DLI_CBK_SWITCH_FREQ_BAND, nullptr, DLI_SUCCESS, &cmdRes);
    EXPECT_EQ(g_freqBandCount, 0);
}
