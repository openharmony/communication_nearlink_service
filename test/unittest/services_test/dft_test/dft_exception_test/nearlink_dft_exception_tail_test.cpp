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
#include "nearlink_dft_exception.h"
#include "nearlink_dft_exception_c.h"
#include "nearlink_dft_utils.h"
#include "raw_address.h"

// 调用计数访问口，定义在 nearlink_dft_manager_c_mocker.cpp
extern "C" void DftMockerRecordReset(void);
extern "C" int DftMockerCacheCalls(void);
extern "C" int DftMockerReportCalls(void);

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;

constexpr const char *ACCURATE_TASK_NAME = "findnetwork";

class NearlinkDftExceptionTailTest : public testing::Test {
public:
    NearlinkDftExceptionTailTest() = default;
    ~NearlinkDftExceptionTailTest() = default;

    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    void SetUp()
    {
        // 每例从零计数，隔离前序用例对计数器的污染
        DftMockerRecordReset();
    };
    void TearDown(){};
};

// 复位配对全局状态：先登记使链路可命中，再经加密失败事件的上报链抹除两张缓存表并复位配对标志位
static void ResetPairGlobalsByAddr(const std::string &addr)
{
    DftCachePairConnPath(addr, PAIR_CONN_PATH_ENCYP);
    DftDealEncryptFailEvent(addr, 0);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest001
 * @tc.desc: 国家码非空时开关事件上报照常发起：带完整字段与最小字段两种入参各上报一次
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, SwitchInfoWithCountryInfoTest_001, TestSize.Level1)
{
    DftReportSwitchInfo(SWITCH_SUCCESS, "switch ok", SWITCH_OPEN, SWITCH_OPER_SUCCESS, "com.example.app");
    EXPECT_EQ(DftMockerReportCalls(), 1);
    // 应用名空串与无效开关类型：按最小字段组合同样完成一次上报
    DftMockerRecordReset();
    DftReportSwitchInfo(SWITCH_SUCCESS, "minimal", INVALIDVALUE, SWITCH_OPER_SUCCESS, "");
    EXPECT_EQ(DftMockerReportCalls(), 1);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest002
 * @tc.desc: 国家码非空时断连事件经连接状态变化照常发起上报，同时补记断连完成时间缓存
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, DisconnWithCountryInfoTest_001, TestSize.Level1)
{
    const std::string addr = "11:22:33:44:55:81";
    // 断连状态值与产品侧连接状态枚举一致
    uint8_t disconnected = 2;
    DftConnStateChange(addr, disconnected, 7);
    EXPECT_EQ(DftMockerReportCalls(), 1);
    EXPECT_GE(DftMockerCacheCalls(), 1);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest003
 * @tc.desc: 非连接非断连的连接状态变化不产生任何上报与缓存副作用
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, ConnStateChangeIgnoresOtherStatesTest_001, TestSize.Level1)
{
    // 取既非连接也非断连的中间状态值
    uint8_t otherState = 1;
    DftConnStateChange("11:22:33:44:55:82", otherState, 0);
    EXPECT_EQ(DftMockerReportCalls(), 0);
    EXPECT_EQ(DftMockerCacheCalls(), 0);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest004
 * @tc.desc: 建链超时窗口生命周期：首个超时立即上报，窗口期内的后续超时只计数不再上报，
 *   发起方应用变更时先冲刷移交旧窗口再登记新发起方
 * @tc.type: FUNC
 */
/* 建链超时经公共入口触发：DftCacheAcbFinishConn 断连+无效LCID+超时原因直达窗口处理。
 * 每次公共入口额外附带一条多设备状态上报（DFT_MULTIDEVICE_CONN），配对路径表已被
 * 窗口上报链擦除，PairAcbFinish 段早退不再追加上报。 */
constexpr uint32_t TAIL_CONN_DISCONNECTED = 2;      // CM_STATE_DISCONNECTED
constexpr int32_t TAIL_CONN_TIMEOUT_REASON = 0x07;  // DFT_CONNECTION_TIMEOUT
constexpr uint32_t TAIL_CONN_COUNT = 0;
constexpr uint16_t TAIL_INVALID_LCID = 0xFFFF;      // DFT_INVALID_LCID

HWTEST_F(NearlinkDftExceptionTailTest, ConnTimeoutWindowLifecycleTest_001, TestSize.Level1)
{
    const std::string addr = "11:22:33:44:55:83";
    // 无主地址建档即认领
    DftCacheCallingName(addr, "com.first");
    // 首个超时：窗口立即上报一轮数据（1 条配对异常 + 1 条多设备状态），写三段缓存
    DftMockerRecordReset();
    DftCacheAcbFinishConn(addr, TAIL_CONN_DISCONNECTED, TAIL_CONN_TIMEOUT_REASON, TAIL_CONN_COUNT, TAIL_INVALID_LCID);
    EXPECT_EQ(DftMockerReportCalls(), 2);
    EXPECT_EQ(DftMockerCacheCalls(), 3);
    // 窗口期内的第二个超时：限频只计数，窗口不再上报（仅剩公共入口附带的多设备状态）
    DftMockerRecordReset();
    DftCacheAcbFinishConn(addr, TAIL_CONN_DISCONNECTED, TAIL_CONN_TIMEOUT_REASON, TAIL_CONN_COUNT, TAIL_INVALID_LCID);
    EXPECT_EQ(DftMockerReportCalls(), 1);
    // 发起方变更：先冲刷移交旧窗口（补一轮上报）再登记新发起方
    DftMockerRecordReset();
    DftCacheCallingName(addr, "com.second");
    EXPECT_EQ(DftMockerReportCalls(), 1);
    // 配对成功上报链自带窗口终结冲刷：快照后擦除窗口记录，避免静态表残留影响重复运行
    DftReportUnPairSuccessInfo(addr, 0, 0);
    ResetPairGlobalsByAddr(addr);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest005
 * @tc.desc: 精确查找连接信息受任务门控制：未登记任务的地址不写缓存，登记后写入
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, AccurateSearchConnInfoTaskGateTest_001, TestSize.Level1)
{
    // 未登记任务：门关闭，不产生任何缓存写入
    DftCacheAccurateSearchConnInfo("11:22:33:44:55:84", DFT_SCAN, DFT_CONN_SUCCESS);
    EXPECT_EQ(DftMockerCacheCalls(), 0);

    // 登记任务后：门打开，连接信息写入缓存
    DftDealAccurateSearchScanInfo(ACCURATE_TASK_NAME, DFT_SCAN);
    DftSetAccurateSearchTaskMap("11:22:33:44:55:85");
    DftMockerRecordReset();
    DftCacheAccurateSearchConnInfo("11:22:33:44:55:85", DFT_SCAN, DFT_CONN_SUCCESS);
    EXPECT_EQ(DftMockerCacheCalls(), 1);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest006
 * @tc.desc: 配对时长尾部路径的配对结果参数：配对连接带配对成功标记，非配对连接带连接成功标记，
 *   两种情形都落在尾部缓存路径完成两次写入
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, PairConnTimeTailPairFlagTest_001, TestSize.Level1)
{
    const std::string pairAddr = "11:22:33:44:55:86";
    const std::string noPairAddr = "11:22:33:44:55:87";
    // 非空档起止类型先查路径表：两地址都先登记 HID 路径才能进入尾部缓存路径
    DftCachePairConnPath(pairAddr, PAIR_CONN_PATH_HID);
    DftCachePairConnPath(noPairAddr, PAIR_CONN_PATH_HID);
    // 非配对连接类型置位配对标志
    DftCachePairConnType(pairAddr, NO_PAIR, BG_CONN);
    DftMockerRecordReset();
    DftCachePairConnTime(pairAddr, PAIR_CONN_PATH_HID, SLE_HID_FINISH_TIME);
    EXPECT_EQ(DftMockerCacheCalls(), 2);
    EXPECT_EQ(DftMockerReportCalls(), 0);

    // 未置位配对标志的地址走同一尾部路径，参数取连接成功标记
    DftMockerRecordReset();
    DftCachePairConnTime(noPairAddr, PAIR_CONN_PATH_HID, SLE_HID_FINISH_TIME);
    EXPECT_EQ(DftMockerCacheCalls(), 2);
    EXPECT_EQ(DftMockerReportCalls(), 0);
    ResetPairGlobalsByAddr(pairAddr);
    ResetPairGlobalsByAddr(noPairAddr);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest007
 * @tc.desc: 发现服务起止与收尾时长：起点与终点类型都走尾部缓存路径完成登记
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, DisStartAndFinishTimeTest_001, TestSize.Level1)
{
    const std::string addr = "11:22:33:44:55:88";
    // 先登记发现路径，保证起止时长记录能命中链路
    DftCachePairConnPath(addr, PAIR_CONN_PATH_DIS);
    DftMockerRecordReset();
    DftCacheDisStart(addr);
    EXPECT_EQ(DftMockerCacheCalls(), 2);
    DftCacheDisFinish(addr);
    EXPECT_EQ(DftMockerCacheCalls(), 4);
    ResetPairGlobalsByAddr(addr);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest008
 * @tc.desc: 断连芯片信息聚合登记：无论是否登记精确查找任务，链路信息与信号强度缓存照常写入
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, DisconChipInfoAggregatesTest_001, TestSize.Level1)
{
    DftCacheDisconChipInfo("11:22:33:44:55:89", -70, "low");
    EXPECT_GE(DftMockerCacheCalls(), 2);

    DftMockerRecordReset();
    DftDealAccurateSearchScanInfo(ACCURATE_TASK_NAME, DFT_SCAN);
    DftSetAccurateSearchTaskMap("11:22:33:44:55:8A");
    DftCacheDisconChipInfo("11:22:33:44:55:8A", -60, "mid");
    EXPECT_GE(DftMockerCacheCalls(), 2);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest009
 * @tc.desc: 音频卡顿异常主路径：真实对端与本机地址下完成统计字段组装与上报，不因零值字段中断
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, AudioExcepMainPathTest_001, TestSize.Level1)
{
    DftAudioExceptionData data = {};
    DftHandleAudioExcep(RawAddress("11:22:33:44:55:8B"), data, "11:22:33:44:55:8C");
    EXPECT_GE(DftMockerReportCalls(), 1);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest010
 * @tc.desc: 音频流重配置缓存的参数门：不带配置参数与带配置参数都完成一次写入
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, StreamConfigParamGateTest_001, TestSize.Level1)
{
    const std::string addr = "11:22:33:44:55:8D";
    DftCacheStreamConfig(addr, 1);
    EXPECT_EQ(DftMockerCacheCalls(), 1);
    DftCacheStreamConfig(addr, 2, "codec=lc3");
    EXPECT_EQ(DftMockerCacheCalls(), 2);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest011
 * @tc.desc: 音频流信息缓存的地址门：上报地址与起始缓冲为空或不为空都完成一次写入
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, StreamInfoAddrGatesTest_001, TestSize.Level1)
{
    DftAudioStreamInfo info = {};
    info.addr = "11:22:33:44:55:8E";
    DftCacheStreamInfo(info);
    EXPECT_EQ(DftMockerCacheCalls(), 1);

    info.reportaddr = "11:22:33:44:55:8F";
    info.startBuff = "le";
    DftCacheStreamInfo(info);
    EXPECT_EQ(DftMockerCacheCalls(), 2);
}

/**
 * @tc.name: NearlinkDftExceptionTailTest012
 * @tc.desc: QOSM 音频统计与卡顿上报：非空输入完成解码器与码率参数组装上报，空指针输入安全返回
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkDftExceptionTailTest, QosmStatsAndChoppyNonNullTest_001, TestSize.Level1)
{
    QOSM_DftAudioStats stats = {};
    stats.pcmWriteGtFtCnt = 1;
    DftReportAudioStats(&stats);
    EXPECT_GE(DftMockerReportCalls(), 1);

    QOSM_DftAudioChoppyExcep choppy = {};
    choppy.choppyCnt = 2;
    DftReportAudioChoppyExcep(&choppy);
    EXPECT_GE(DftMockerReportCalls(), 1);

    DftReportAudioStats(nullptr);
    DftReportAudioChoppyExcep(nullptr);
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
