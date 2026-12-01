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

#define LOG_TAG "nearlink_test"  // single definition (target defines clashes with product hibox .c)
#include <gtest/gtest.h>
#include <cstring>

extern "C" {
#include "hibox_audio.h"
#include "hibox_dts.h"
#include "hibox_hitws.h"
#include "hibox_local.h"
#include "hibox_pairconn.h"
#include "hibox_process.h"
#include "hibox_service.h"
}

using namespace testing::ext;

namespace {
constexpr int VECTOR_FRAME_HEAD_LEN = 3;
constexpr int VECTOR_FRAME_TAIL_LEN = 2;

// 解析出参背板：HiboxParseMsgInd 的 data 是零长数组，必须跟一块真实存储
struct ParseMsgBuf {
    HiboxParseMsgInd ind;
    uint8_t bytes[320];
};

void ClearMsg(ParseMsgBuf &buf)
{
    (void)memset_s(&buf, sizeof(buf), 0, sizeof(buf));
}

uint16_t MakeTlv(uint8_t *buf, uint8_t type, uint16_t len, const uint8_t *value)
{
    buf[0] = type;
    buf[1] = static_cast<uint8_t>(len & 0xFF);
    buf[2] = static_cast<uint8_t>(len >> 8);
    if (len > 0 && value != nullptr) {
        (void)memcpy_s(buf + HIBOX_TLV_HEADER_LEN, len, value, len);
    }
    return HIBOX_TLV_HEADER_LEN + len;
}

// 收帧侧桩：把上报给业务层的内容原样留底
struct RecvCapture {
    bool called;
    uint8_t echoType;
    HiboxParseMsgInd ind;
    uint8_t bytes[320];
    uint16_t len;
    uint8_t *args;
};

void ResetCapture(RecvCapture &cap)
{
    (void)memset_s(&cap, sizeof(cap), 0, sizeof(cap));
}

RecvCapture g_vectorIndCap;
RecvCapture g_vectorCfmCap;

void VectorIndStub(uint8_t echoType, uint8_t *data, uint16_t len, uint8_t *args)
{
    g_vectorIndCap.called = true;
    g_vectorIndCap.echoType = echoType;
    g_vectorIndCap.len = len;
    g_vectorIndCap.args = args;
    (void)memcpy_s(&g_vectorIndCap.ind, sizeof(HiboxParseMsgInd), data, sizeof(HiboxParseMsgInd));
    if (len > sizeof(HiboxParseMsgInd)) {
        (void)memcpy_s(g_vectorIndCap.bytes, sizeof(g_vectorIndCap.bytes), data + sizeof(HiboxParseMsgInd),
            len - sizeof(HiboxParseMsgInd));
    }
}

void VectorCfmStub(uint8_t echoType, uint8_t *data, uint16_t len, uint8_t *args)
{
    g_vectorCfmCap.called = true;
    g_vectorCfmCap.echoType = echoType;
    g_vectorCfmCap.len = len;
    g_vectorCfmCap.args = args;
    (void)memcpy_s(&g_vectorCfmCap.ind, sizeof(HiboxParseMsgInd), data, sizeof(HiboxParseMsgInd));
    if (len > sizeof(HiboxParseMsgInd)) {
        (void)memcpy_s(g_vectorCfmCap.bytes, sizeof(g_vectorCfmCap.bytes), data + sizeof(HiboxParseMsgInd),
            len - sizeof(HiboxParseMsgInd));
    }
}

// 发帧侧桩：把发往对端的整帧留底
struct SendCapture {
    bool called;
    uint8_t frame[TLV_BUF_LEN + VECTOR_FRAME_HEAD_LEN + VECTOR_FRAME_TAIL_LEN];
    uint16_t len;
    void *peer;
};

void ResetCapture(SendCapture &cap)
{
    (void)memset_s(&cap, sizeof(cap), 0, sizeof(cap));
}

SendCapture g_vectorReqCap;
SendCapture g_vectorRspCap;

void VectorSendReqStub(uint8_t *addr, uint8_t *reqData, uint16_t dataLen)
{
    g_vectorReqCap.called = true;
    g_vectorReqCap.len = dataLen;
    g_vectorReqCap.peer = addr;
    (void)memcpy_s(g_vectorReqCap.frame, sizeof(g_vectorReqCap.frame), reqData, dataLen);
}

void VectorSendRspStub(uint8_t *args, uint8_t *rspData, uint16_t dataLen)
{
    g_vectorRspCap.called = true;
    g_vectorRspCap.len = dataLen;
    g_vectorRspCap.peer = args;
    (void)memcpy_s(g_vectorRspCap.frame, sizeof(g_vectorRspCap.frame), rspData, dataLen);
}

bool VectorParseAccept(uint8_t type, uint16_t length, uint8_t *value, void *parseResult)
{
    (void)type;
    (void)length;
    (void)value;
    return parseResult != nullptr;
}

// 本文件的帧校验码全部为独立手算常量（线上字节低在前；如 14 C8 即 0xC814），不用产品函数现算
} // namespace

class HiboxVectorTest : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}
    void SetUp()
    {
        ResetCapture(g_vectorIndCap);
        ResetCapture(g_vectorCfmCap);
        ResetCapture(g_vectorReqCap);
        ResetCapture(g_vectorRspCap);
        // 产品里由适配层注册四个回调；用例注册留底桩对齐同一启动序列，独立运行不依赖其他套件
        HiboxRegisterFunc func = { VectorSendReqStub, VectorSendRspStub, VectorIndStub, VectorCfmStub };
        HiboxRegisterProcess(&func);
    }
    void TearDown() {}
};

/**
 * @tc.name: HiboxVectorRecvIndTest001
 * @tc.desc: 校验四类请求消息的整帧收包处理：佩戴、耳机特性、角色切换、音频能力按预设整帧驱动，
 *           核对上报的消息类型、数据长度、字段落位与未填字段的残留值
 * @tc.type: FUNC
 */
HWTEST_F(HiboxVectorTest, HiboxVectorRecvIndTest001, TestSize.Level1)
{
    uint8_t args = 0;

    // 佩戴状态：右耳与自由佩戴字段未携带，保持无效值残留
    uint8_t wearFrame[9] = { 0x3F, 0x04, 0x02, 0x01, 0x01, 0x00, 0x01, 0x14, 0xC8 };
    ASSERT_TRUE(HiboxRecvIndMsg(wearFrame, sizeof(wearFrame), &args));
    ASSERT_TRUE(g_vectorIndCap.called);
    ASSERT_EQ(g_vectorIndCap.echoType, HIBOX_REQ);
    ASSERT_EQ(g_vectorIndCap.ind.msgType, WEAR_STATUS);
    ASSERT_EQ(g_vectorIndCap.ind.datalen, sizeof(DtsWearData));
    DtsWearData *wear = reinterpret_cast<DtsWearData *>(g_vectorIndCap.bytes);
    ASSERT_EQ(wear->leftWear, 0x01);
    ASSERT_EQ(wear->rightWear, 0xFF);
    ASSERT_EQ(wear->freemanWear, 0xFF);
    ASSERT_EQ(g_vectorIndCap.len, sizeof(HiboxParseMsgInd) + sizeof(DtsWearData));
    ASSERT_EQ(g_vectorIndCap.args, &args);

    // 耳机特性：单值落位
    ResetCapture(g_vectorIndCap);
    uint8_t natureFrame[9] = { 0x3F, 0x05, 0x08, 0x01, 0x01, 0x00, 0x01, 0x27, 0x33 };
    ASSERT_TRUE(HiboxRecvIndMsg(natureFrame, sizeof(natureFrame), &args));
    ASSERT_TRUE(g_vectorIndCap.called);
    ASSERT_EQ(g_vectorIndCap.ind.msgType, EARBUDS_NATRUE);
    ASSERT_EQ(g_vectorIndCap.ind.datalen, sizeof(EarbudsNature));
    EarbudsNature *nature = reinterpret_cast<EarbudsNature *>(g_vectorIndCap.bytes);
    ASSERT_EQ(nature->nature, 0x01);
    ASSERT_EQ(g_vectorIndCap.len, sizeof(HiboxParseMsgInd) + sizeof(EarbudsNature));

    // 角色切换：消息类型与角色值落位
    ResetCapture(g_vectorIndCap);
    uint8_t handoverFrame[9] = { 0x3F, 0x03, 0x02, 0x01, 0x01, 0x00, 0x02, 0x18, 0xA0 };
    ASSERT_TRUE(HiboxRecvIndMsg(handoverFrame, sizeof(handoverFrame), &args));
    ASSERT_TRUE(g_vectorIndCap.called);
    ASSERT_EQ(g_vectorIndCap.ind.msgType, HITWS_ISO_HANDOVER);
    ASSERT_EQ(g_vectorIndCap.ind.datalen, sizeof(HitwsIsoHandover));
    HitwsIsoHandover *handover = reinterpret_cast<HitwsIsoHandover *>(g_vectorIndCap.bytes);
    ASSERT_EQ(handover->type, HITWS_ISO_HANDOVER_TYPE);
    ASSERT_EQ(handover->role, 0x02);
    ASSERT_EQ(g_vectorIndCap.len, sizeof(HiboxParseMsgInd) + sizeof(HitwsIsoHandover));

    // 音频能力：能力位图落位，其余字段未携带保持无效值残留
    ResetCapture(g_vectorIndCap);
    uint8_t capFrame[12] = { 0x3F, 0x08, 0x0A, 0x01, 0x04, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x15, 0x1D };
    ASSERT_TRUE(HiboxRecvIndMsg(capFrame, sizeof(capFrame), &args));
    ASSERT_TRUE(g_vectorIndCap.called);
    ASSERT_EQ(g_vectorIndCap.ind.msgType, AUDIO_CAP_QUERY);
    ASSERT_EQ(g_vectorIndCap.ind.datalen, sizeof(DeviceAudioCapsInfo));
    DeviceAudioCapsInfo *caps = reinterpret_cast<DeviceAudioCapsInfo *>(g_vectorIndCap.bytes);
    ASSERT_EQ(caps->caps, 0x0F);
    for (size_t i = sizeof(caps->caps); i < sizeof(DeviceAudioCapsInfo); i++) {
        ASSERT_EQ(g_vectorIndCap.bytes[i], 0xFF);
    }
    ASSERT_EQ(g_vectorIndCap.len, sizeof(HiboxParseMsgInd) + sizeof(DeviceAudioCapsInfo));
}

/**
 * @tc.name: HiboxVectorRecvIndTest002
 * @tc.desc: 校验请求通道拒收族：管理类服务号整帧拒收、最短合法长度边界帧、超短输入、
 *           错帧头与错校验码一律不上报业务层
 * @tc.type: FUNC
 */
HWTEST_F(HiboxVectorTest, HiboxVectorRecvIndTest002, TestSize.Level1)
{
    uint8_t args = 0;

    // 服务号属于管理类、没有请求处理入口：整帧拒收
    uint8_t mgmtFrame[10] = { 0x3F, 0x01, 0x02, 0x01, 0x02, 0x00, 0x10, 0x01, 0xE6, 0x49 };
    ASSERT_FALSE(HiboxRecvIndMsg(mgmtFrame, sizeof(mgmtFrame), &args));

    // 恰好只剩帧头加校验码的 5 字节帧：长度下限之外
    uint8_t bareFrame[5] = { 0x3F, 0x04, 0x02, 0x00, 0x1B };
    ASSERT_FALSE(HiboxRecvIndMsg(bareFrame, sizeof(bareFrame), &args));
    ASSERT_FALSE(HiboxRecvIndMsg(bareFrame, 1, &args));
    ASSERT_FALSE(HiboxRecvIndMsg(bareFrame, 4, &args));

    // 帧头错一字节
    uint8_t wearFrame[9] = { 0x3F, 0x04, 0x02, 0x01, 0x01, 0x00, 0x01, 0x14, 0xC8 };
    uint8_t badHead[9];
    (void)memcpy_s(badHead, sizeof(badHead), wearFrame, sizeof(wearFrame));
    badHead[0] = 0x3E;
    ASSERT_FALSE(HiboxRecvIndMsg(badHead, sizeof(badHead), &args));

    // 校验码错一字节
    uint8_t badMic[9];
    (void)memcpy_s(badMic, sizeof(badMic), wearFrame, sizeof(wearFrame));
    badMic[8] ^= 0xFF;
    ASSERT_FALSE(HiboxRecvIndMsg(badMic, sizeof(badMic), &args));
    ASSERT_FALSE(g_vectorIndCap.called);
    ASSERT_FALSE(g_vectorCfmCap.called);
}

/**
 * @tc.name: HiboxVectorRecvCfmTest003
 * @tc.desc: 校验五类应答消息的整帧收包处理：厂商哈希、能力上报、出声路径、厂商能力、业务查询
 *           按预设整帧驱动，核对数据长度口径与字段落位
 * @tc.type: FUNC
 */
HWTEST_F(HiboxVectorTest, HiboxVectorRecvCfmTest003, TestSize.Level1)
{
    uint8_t args = 0;

    // 厂商哈希：通用结果取回应答码
    uint8_t vendorFrame[9] = { 0xF3, 0x05, 0x0D, 0x7F, 0x01, 0x00, 0x07, 0x7F, 0xEA };
    ASSERT_TRUE(HiboxRecvCfmMsg(vendorFrame, sizeof(vendorFrame), &args));
    ASSERT_TRUE(g_vectorCfmCap.called);
    ASSERT_EQ(g_vectorCfmCap.echoType, HIBOX_RSP);
    ASSERT_EQ(g_vectorCfmCap.ind.msgType, VENDOR_ACCOUNT_HASH);
    ASSERT_EQ(g_vectorCfmCap.ind.datalen, sizeof(HiboxRspCommonResult));
    HiboxRspCommonResult *vendor = reinterpret_cast<HiboxRspCommonResult *>(g_vectorCfmCap.bytes);
    ASSERT_EQ(vendor->rspResult, 0x07);
    ASSERT_EQ(g_vectorCfmCap.len, sizeof(HiboxParseMsgInd) + sizeof(HiboxRspCommonResult));
    ASSERT_EQ(g_vectorCfmCap.args, &args);

    // 能力上报：数据长度按实际收到的值长度填写，未携带的能力字节为清零背景
    ResetCapture(g_vectorCfmCap);
    uint8_t dtsCapFrame[10] = { 0xF3, 0x04, 0x01, 0x01, 0x02, 0x00, 0x01, 0x03, 0x39, 0xE0 };
    ASSERT_TRUE(HiboxRecvCfmMsg(dtsCapFrame, sizeof(dtsCapFrame), &args));
    ASSERT_TRUE(g_vectorCfmCap.called);
    ASSERT_EQ(g_vectorCfmCap.ind.msgType, DTS_CAP);
    ASSERT_EQ(g_vectorCfmCap.ind.datalen, 2);
    DtsCapData *dtsCap = reinterpret_cast<DtsCapData *>(g_vectorCfmCap.bytes);
    ASSERT_EQ(dtsCap->dtsCap[0], 0x01);
    ASSERT_EQ(dtsCap->dtsCap[1], 0x03);
    for (size_t i = 2; i < DTS_MAX_CAP_LEN; i++) {
        ASSERT_EQ(dtsCap->dtsCap[i], 0x00) << "cap byte " << i;
    }
    ASSERT_EQ(g_vectorCfmCap.len, sizeof(HiboxParseMsgInd) + sizeof(DtsCapData));

    // 出声路径：借通用结果取回应答码
    ResetCapture(g_vectorCfmCap);
    uint8_t pathFrame[9] = { 0xF3, 0x08, 0x0C, 0x7F, 0x01, 0x00, 0x00, 0x19, 0xB2 };
    ASSERT_TRUE(HiboxRecvCfmMsg(pathFrame, sizeof(pathFrame), &args));
    ASSERT_TRUE(g_vectorCfmCap.called);
    ASSERT_EQ(g_vectorCfmCap.ind.msgType, NEARLINK_AUDIO_DATAPATH);
    ASSERT_EQ(g_vectorCfmCap.ind.datalen, sizeof(HiboxRspCommonResult));
    HiboxRspCommonResult *path = reinterpret_cast<HiboxRspCommonResult *>(g_vectorCfmCap.bytes);
    ASSERT_EQ(path->rspResult, 0x00);
    ASSERT_EQ(g_vectorCfmCap.len, sizeof(HiboxParseMsgInd) + sizeof(HiboxHdapCommonRsp));

    // 厂商能力：数据长度按实际值长度填写，未携带字段保持无效值残留
    ResetCapture(g_vectorCfmCap);
    uint8_t abilityFrame[10] = { 0xF3, 0x01, 0x02, 0x01, 0x02, 0x00, 0x10, 0x01, 0x66, 0x8B };
    ASSERT_TRUE(HiboxRecvCfmMsg(abilityFrame, sizeof(abilityFrame), &args));
    ASSERT_TRUE(g_vectorCfmCap.called);
    ASSERT_EQ(g_vectorCfmCap.ind.msgType, DEVICE_MANUFACTURE_ABILITY);
    ASSERT_EQ(g_vectorCfmCap.ind.datalen, 2);
    ManufacturerAbilityInfo *ability = reinterpret_cast<ManufacturerAbilityInfo *>(g_vectorCfmCap.bytes);
    ASSERT_EQ(ability->protocolType[0], 0x10);
    ASSERT_EQ(ability->protocolType[1], 0x01);
    for (size_t i = DEVICE_PROTOCOL_LEN; i < sizeof(ManufacturerAbilityInfo); i++) {
        ASSERT_EQ(g_vectorCfmCap.bytes[i], 0xFF);
    }
    ASSERT_EQ(g_vectorCfmCap.len, sizeof(HiboxParseMsgInd) + sizeof(ManufacturerAbilityInfo));

    // 业务查询：结果区首字节是结果类型、次字节是结果值
    ResetCapture(g_vectorCfmCap);
    uint8_t queryFrame[9] = { 0xF3, 0x05, 0x0A, 0x02, 0x01, 0x00, 0x00, 0x11, 0xCF };
    ASSERT_TRUE(HiboxRecvCfmMsg(queryFrame, sizeof(queryFrame), &args));
    ASSERT_TRUE(g_vectorCfmCap.called);
    ASSERT_EQ(g_vectorCfmCap.ind.msgType, QUERY_BUSINESS);
    ASSERT_EQ(g_vectorCfmCap.ind.datalen, sizeof(QueryPairConnCfmResult));
    QueryPairConnCfmResult *query = reinterpret_cast<QueryPairConnCfmResult *>(g_vectorCfmCap.bytes);
    ASSERT_EQ(query->msgType, QUERY_CONN_RSP_TYPE);
    ASSERT_EQ(query->typeValue, 0x00);
    ASSERT_EQ(g_vectorCfmCap.len, sizeof(HiboxParseMsgInd) + sizeof(QueryPairConnCfmResult));
}

/**
 * @tc.name: HiboxVectorRecvCfmTest004
 * @tc.desc: 校验应答通道拒收族：只剩帧头加校验码的边界帧即使校验码正确也因无数据拒收、
 *           超短输入、错帧头与错校验码一律不上报业务层
 * @tc.type: FUNC
 */
HWTEST_F(HiboxVectorTest, HiboxVectorRecvCfmTest004, TestSize.Level1)
{
    uint8_t args = 0;

    // 5 字节帧校验码正确：数据区为零长度，仍整帧拒收
    uint8_t bareFrame[5] = { 0xF3, 0x05, 0x0D, 0xD1, 0x92 };
    ASSERT_FALSE(HiboxRecvCfmMsg(bareFrame, sizeof(bareFrame), &args));
    ASSERT_FALSE(HiboxRecvCfmMsg(bareFrame, 1, &args));
    ASSERT_FALSE(HiboxRecvCfmMsg(bareFrame, 4, &args));

    uint8_t vendorFrame[9] = { 0xF3, 0x05, 0x0D, 0x7F, 0x01, 0x00, 0x07, 0x7F, 0xEA };
    uint8_t badHead[9];
    (void)memcpy_s(badHead, sizeof(badHead), vendorFrame, sizeof(vendorFrame));
    badHead[0] = 0xF2;
    ASSERT_FALSE(HiboxRecvCfmMsg(badHead, sizeof(badHead), &args));

    uint8_t badMic[9];
    (void)memcpy_s(badMic, sizeof(badMic), vendorFrame, sizeof(vendorFrame));
    badMic[8] ^= 0xFF;
    ASSERT_FALSE(HiboxRecvCfmMsg(badMic, sizeof(badMic), &args));
    ASSERT_FALSE(g_vectorCfmCap.called);
    ASSERT_FALSE(g_vectorIndCap.called);
}

/**
 * @tc.name: HiboxVectorCombReqTest005
 * @tc.desc: 校验请求组包整帧：厂商能力与业务查询两类消息组出的完整帧逐字节与预设向量一致，
 *           校验码为独立手算常量
 * @tc.type: FUNC
 */
HWTEST_F(HiboxVectorTest, HiboxVectorCombReqTest005, TestSize.Level1)
{
    uint8_t addr = 0;
    ParseMsgBuf source;
    ClearMsg(source);

    // 厂商能力：协议版本、系统版本、能力位图各设首字节，其余保持清零
    source.ind.msgType = DEVICE_MANUFACTURE_ABILITY;
    source.ind.datalen = sizeof(ManufacturerAbilityInfo);
    ManufacturerAbilityInfo *info = reinterpret_cast<ManufacturerAbilityInfo *>(source.bytes);
    info->protocolType[0] = 0x10;
    info->deviceOsType[0] = 0x0C;
    info->manufacturerAbility[0] = 0x01;
    ASSERT_TRUE(HiboxCombReqMsg(&addr, reinterpret_cast<uint8_t *>(&source),
        sizeof(HiboxParseMsgInd) + sizeof(ManufacturerAbilityInfo)));
    ASSERT_TRUE(g_vectorReqCap.called);
    ASSERT_EQ(g_vectorReqCap.peer, &addr);
    ASSERT_EQ(g_vectorReqCap.len, 34);
    // 整帧逐字节：帧头加三段条目加校验码，校验码线上字节 C0 19（数值 0x19C0）
    const uint8_t expectAbility[34] = { 0x3F, 0x01, 0x02,
        0x01, 0x02, 0x00, 0x10, 0x00,
        0x02, 0x02, 0x00, 0x0C, 0x00,
        0x03, 0x10, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0xC0, 0x19 };
    ASSERT_EQ(memcmp(g_vectorReqCap.frame, expectAbility, sizeof(expectAbility)), 0);

    // 业务查询：连接类型、32 字节账号哈希、业务类型三段条目
    ResetCapture(g_vectorReqCap);
    ClearMsg(source);
    source.ind.msgType = QUERY_BUSINESS;
    source.ind.datalen = sizeof(QueryPairConn);
    QueryPairConn *pair = reinterpret_cast<QueryPairConn *>(source.bytes);
    pair->connType = PAIR_CONN_ABNORMAL;
    (void)memset_s(pair->accountHash, sizeof(pair->accountHash), 0xAB, sizeof(pair->accountHash));
    pair->mobileBusinessType = 0x02;
    ASSERT_TRUE(HiboxCombReqMsg(&addr, reinterpret_cast<uint8_t *>(&source),
        sizeof(HiboxParseMsgInd) + sizeof(QueryPairConn)));
    ASSERT_TRUE(g_vectorReqCap.called);
    ASSERT_EQ(g_vectorReqCap.len, 48);
    // 校验码线上字节 A4 90（数值 0x90A4）
    const uint8_t expectQuery[48] = { 0x3F, 0x05, 0x0A,
        0x01, 0x01, 0x00, 0x01,
        0x02, 0x20, 0x00,
        0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB,
        0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB,
        0x03, 0x01, 0x00, 0x02,
        0xA4, 0x90 };
    ASSERT_EQ(memcmp(g_vectorReqCap.frame, expectQuery, sizeof(expectQuery)), 0);
}

/**
 * @tc.name: HiboxVectorCombRspTest006
 * @tc.desc: 校验应答组包整帧：能力上报消息组出的完整帧逐字节与预设向量一致，校验码为独立手算常量
 * @tc.type: FUNC
 */
HWTEST_F(HiboxVectorTest, HiboxVectorCombRspTest006, TestSize.Level1)
{
    uint8_t args = 0;
    ParseMsgBuf source;
    ClearMsg(source);
    source.ind.msgType = DTS_CAP;
    source.ind.datalen = sizeof(DtsCapData);
    source.bytes[0] = 0x01;
    source.bytes[1] = 0x03;
    ASSERT_TRUE(HiboxCombRspMsg(&args, reinterpret_cast<uint8_t *>(&source),
        sizeof(HiboxParseMsgInd) + sizeof(DtsCapData)));
    ASSERT_TRUE(g_vectorRspCap.called);
    ASSERT_EQ(g_vectorRspCap.peer, &args);
    ASSERT_EQ(g_vectorRspCap.len, 18);
    // 整帧逐字节：应答帧头加能力条目加校验码，校验码线上字节 08 3B（数值 0x3B08）
    const uint8_t expectDtsCap[18] = { 0xF3, 0x04, 0x01,
        0x01, 0x0A, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x08, 0x3B };
    ASSERT_EQ(memcmp(g_vectorRspCap.frame, expectDtsCap, sizeof(expectDtsCap)), 0);
}

/**
 * @tc.name: HiboxVectorGapTest007
 * @tc.desc: 校验残余边界：睡眠间隔长度错作废、配对组包长度不符返回空、厂商能力单段超限作废、
 *           注册入口传空不影响既有回调、组包入口空出参返回空、解析器缓冲不足返回空
 * @tc.type: FUNC
 */
HWTEST_F(HiboxVectorTest, HiboxVectorGapTest007, TestSize.Level1)
{
    uint8_t buf[96] = { 0 };
    ParseMsgBuf msg;
    ParseMsgBuf arg;
    int sink = 0;

    // 睡眠间隔条目长度差一字节：整条作废，数据长度归零
    ClearMsg(msg);
    const uint8_t sle[AUDIO_SLE_INTERVAL_LEN - 1] = { 0 };
    uint16_t off = MakeTlv(buf, AUDIO_SLE_INTERVAL_TYPE, sizeof(sle), sle);
    ASSERT_TRUE(HiboxAudioMgmtReqParse(CMDID_AUDIO_CAP, buf, off, reinterpret_cast<uint8_t *>(&msg)));
    ASSERT_EQ(msg.ind.datalen, 0);

    // 业务查询组包：数据长度与结构体不符，组不出任何内容
    ClearMsg(arg);
    arg.ind.msgType = QUERY_BUSINESS;
    arg.ind.datalen = sizeof(QueryPairConn) + 1;
    ASSERT_EQ(HiboxPairConnMgmtReqComb(buf, sizeof(buf), &arg.ind), 0);

    // 账号哈希组包：同样按长度不符作废
    arg.ind.msgType = VENDOR_ACCOUNT_HASH;
    arg.ind.datalen = sizeof(VendorAccountHash) + 1;
    ASSERT_EQ(HiboxPairConnMgmtReqComb(buf, sizeof(buf), &arg.ind), 0);

    // 厂商能力：系统版本段超上限，数据长度归零
    ClearMsg(msg);
    const uint8_t overOs[DEVICE_OS_LEN + 1] = { 0 };
    off = MakeTlv(buf, OS_TYPE, sizeof(overOs), overOs);
    ASSERT_TRUE(HiboxServiceManagerRspParse(CMDID_DEVICE_ABILITY, buf, off,
        reinterpret_cast<uint8_t *>(&msg)));
    ASSERT_EQ(msg.ind.datalen, 0);

    // 厂商能力：能力位图段超上限，数据长度归零
    ClearMsg(msg);
    const uint8_t overMap[DEVICE_MANUFACTURER_ABILITY_LEN + 1] = { 0 };
    off = MakeTlv(buf, MANUFACTURER_ABILITY_BIT_MAP, sizeof(overMap), overMap);
    ASSERT_TRUE(HiboxServiceManagerRspParse(CMDID_DEVICE_ABILITY, buf, off,
        reinterpret_cast<uint8_t *>(&msg)));
    ASSERT_EQ(msg.ind.datalen, 0);

    // 注册入口传空：既有回调不受影响，好帧仍正常上报
    HiboxRegisterProcess(nullptr);
    uint8_t wearFrame[9] = { 0x3F, 0x04, 0x02, 0x01, 0x01, 0x00, 0x01, 0x14, 0xC8 };
    uint8_t args = 0;
    ASSERT_TRUE(HiboxRecvIndMsg(wearFrame, sizeof(wearFrame), &args));
    ASSERT_TRUE(g_vectorIndCap.called);
    ASSERT_EQ(g_vectorIndCap.ind.msgType, WEAR_STATUS);

    // 五个组包入口出参为空：一律返回空长度
    ASSERT_EQ(HiboxCommonResultComb(buf, sizeof(buf), nullptr), 0);
    ASSERT_EQ(HiboxDtsMgmtReqComb(buf, sizeof(buf), nullptr), 0);
    ASSERT_EQ(HiboxDtsMgmtRspComb(buf, sizeof(buf), nullptr), 0);
    ASSERT_EQ(HiboxAudioMgmtReqComb(buf, sizeof(buf), nullptr), 0);
    ASSERT_EQ(HiboxAudioMgmtRspComb(buf, sizeof(buf), nullptr), 0);

    // 解析器缓冲不足一个条目头：零返回
    ASSERT_EQ(HiboxTlvParseHandler(buf, 1, VectorParseAccept, &sink), 0);
    ASSERT_EQ(HiboxTlvParseHandler(buf, 2, VectorParseAccept, &sink), 0);
}
