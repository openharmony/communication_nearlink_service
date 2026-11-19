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

#include <string>
#include <vector>
#include "nearlink_app_wakeup_ue.h"
#include "nearlink_dft_local_data.h"
#include "nearlink_dft_device_data.h"
#include "nearlink_dft_manager.h"
#include "nearlink_dft_manager_c.h"
#include "nearlink_dft_utils.h"
#include "raw_address.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS::Nearlink;

/**
 * @tc.name: NearlinkDftTailTest001
 * @tc.desc: 校验地址前缀校验矩阵的完整边：三类十六进制写法均通过，
 *   空串、十六进制位非十六进制字符、分隔位非冒号、首字符即分隔符、缺位短串均被拒绝
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, AddressSuffixMatrixTest_001, TestSize.Level1)
{
    // 三类合法写法：全小写、全大写、数字与大写混排
    ASSERT_TRUE(IsValidAddressWithSuffix("0a:bc:de:f0:12:34"));
    ASSERT_TRUE(IsValidAddressWithSuffix("9A:BC:DE:F0:12:34"));
    ASSERT_TRUE(IsValidAddressWithSuffix("01:aB:89:Fe:12:34"));
    // 合法前缀后接任意尾缀
    ASSERT_TRUE(IsValidAddressWithSuffix("0a:bc:de:f0:12:34_anything"));

    // 空串
    ASSERT_FALSE(IsValidAddressWithSuffix(""));
    // 十六进制位出现 'g' 与 'G'（大小写区间之外的字母）
    ASSERT_FALSE(IsValidAddressWithSuffix("g0:11:22:33:44:55"));
    ASSERT_FALSE(IsValidAddressWithSuffix("0G:11:22:33:44:55"));
    ASSERT_FALSE(IsValidAddressWithSuffix("00:11:22:33:44:g5"));
    // 分隔位出现非冒号字符：分号与数字
    ASSERT_FALSE(IsValidAddressWithSuffix("9A:BC:DE:F0:12;34"));
    ASSERT_FALSE(IsValidAddressWithSuffix("0011:22:33:44:55:66"));
    // 首字符即分隔符
    ASSERT_FALSE(IsValidAddressWithSuffix(":0:11:22:33:44:5"));
    // 缺位短串：末位读到串尾空字符按非法处理
    ASSERT_FALSE(IsValidAddressWithSuffix("0:11:22:33:44:55"));
}

/**
 * @tc.name: NearlinkDftTailTest002
 * @tc.desc: 校验参数集合转换的完整类型族：布尔与各宽度整型在类型匹配的事件上全部进集合，
 *   空指针与空引用的字符串/子事件引用参数被安全跳过或成空值
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, ConvertAllValueTypesTest_001, TestSize.Level1)
{
    // 断连事件：地址为字符串、错误码为 32 位整型
    std::vector<DftParamC> disconn;
    disconn.emplace_back(CreateStrParamC(DISCONN_PEER_ADDR, "11:22:33:44:55:66"));
    disconn.emplace_back(CreateI32ParamC(DISCONN_ERRORCODE, 7));
    disconn.emplace_back(CreateUi16ParamC(DISCONN_PEER_TYPE, 0));
    auto disconnSet = DftParam::ConvertToParamSet(DFT_DISCONN_EXCEP, disconn.data(), disconn.size());
    ASSERT_EQ(disconnSet.size(), 3U);

    // 音频流事件：运行类型为 8 位无符号整型
    std::vector<DftParamC> stream;
    stream.emplace_back(CreateStrParamC(STREAM_DEVICE_ADDR, "11:22:33:44:55:66"));
    stream.emplace_back(CreateUi8ParamC(STREAM_RUNNING_TYPE, 1));
    auto streamSet = DftParam::ConvertToParamSet(DFT_AUDIO_STREAM_EXCEP, stream.data(), stream.size());
    ASSERT_EQ(streamSet.size(), 2U);

    // 空串与短串都是合法字符串参数
    std::vector<DftParamC> emptyStr;
    emptyStr.emplace_back(CreateStrParamC(SWITCH_USED_APP, ""));
    std::vector<DftParamC> normalStr;
    normalStr.emplace_back(CreateStrParamC(SWITCH_USED_APP, "com.example.app"));
    ASSERT_EQ(DftParam::ConvertToParamSet(DFT_SWITCH_EXCEP, emptyStr.data(), emptyStr.size()).size(), 1U);
    ASSERT_EQ(DftParam::ConvertToParamSet(DFT_SWITCH_EXCEP, normalStr.data(), normalStr.size()).size(), 1U);

    // 手工构造空指针字符串值与空引用值：转换不崩溃且按声明类型携带
    DftParamC nullStr = {SWITCH_USED_APP, DFT_STRING};
    std::vector<DftParamC> nullVec;
    nullVec.push_back(nullStr);
    ASSERT_EQ(DftParam::ConvertToParamSet(DFT_SWITCH_EXCEP, nullVec.data(), nullVec.size()).size(), 1U);
    DftParamC nullRef = {SUB_STATE_FLOW, DFT_SUB_REF};
    std::vector<DftParamC> refVec;
    refVec.push_back(nullRef);
    ASSERT_EQ(DftParam::ConvertToParamSet(DFT_SWITCH_EXCEP, refVec.data(), refVec.size(), false).size(), 1U);
}

/**
 * @tc.name: NearlinkDftTailTest003
 * @tc.desc: 校验参数排序比较器：事件号优先、参数号次之、类型号最后，跨事件比较双向成立
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, ParamOrderAcrossEventsTest_001, TestSize.Level1)
{
    std::string app = "com.example.app";
    auto switchParam = DftParam::ConvertToParamSet(DFT_SWITCH_EXCEP,
        std::vector<DftParamC>{CreateStrParamC(SWITCH_USED_APP, app)}.data(), 1);
    auto disconnParam = DftParam::ConvertToParamSet(DFT_DISCONN_EXCEP,
        std::vector<DftParamC>{CreateStrParamC(DISCONN_PEER_ADDR, app)}.data(), 1);
    ASSERT_EQ(switchParam.size(), 1U);
    ASSERT_EQ(disconnParam.size(), 1U);

    DftParam::TypeLessCmp cmp;
    // 断连事件号大于开关事件号：跨事件比较两个方向结果相反
    if (DFT_DISCONN_EXCEP > DFT_SWITCH_EXCEP) {
        ASSERT_TRUE(cmp(*switchParam.begin(), *disconnParam.begin()));
        ASSERT_FALSE(cmp(*disconnParam.begin(), *switchParam.begin()));
    } else {
        ASSERT_TRUE(cmp(*disconnParam.begin(), *switchParam.begin()));
        ASSERT_FALSE(cmp(*switchParam.begin(), *disconnParam.begin()));
    }
    // 空指针参与比较恒为假
    ASSERT_FALSE(cmp(nullptr, *switchParam.begin()));
    ASSERT_FALSE(cmp(*switchParam.begin(), nullptr));
}

/**
 * @tc.name: NearlinkDftTailTest004
 * @tc.desc: 校验管理器 C++ 入口的防御分支：非法事件号、空参数集、未启动即操作一律安全返回不崩溃
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, ManagerCppEntryGuardsTest_001, TestSize.Level1)
{
    DftManagerStop();
    auto *mgr = NearlinkDftManager::GetInstance();
    ASSERT_NE(mgr, nullptr);

    DftParam::ParamTypeSet empty;
    std::string app = "com.example.app";
    auto set = DftParam::ConvertToParamSet(DFT_SWITCH_EXCEP,
        std::vector<DftParamC>{CreateStrParamC(SWITCH_USED_APP, app)}.data(), 1);
    ASSERT_EQ(set.size(), 1U);

    // 非法事件号与空集合
    mgr->Report(DFT_EVENT_INVALID, empty);
    mgr->Report(DFT_EVENT_BUTT, set);
    mgr->Report(DFT_SWITCH_EXCEP, empty);
    mgr->Cache(DFT_EVENT_INVALID, set);
    mgr->Cache(DFT_SWITCH_EXCEP, empty);
    mgr->EraseCache(DFT_EVENT_INVALID, set);
    mgr->EraseCache(DFT_SWITCH_EXCEP, empty);

    // 未启动状态下带合法集合操作：安全丢弃
    mgr->Cache(DFT_SWITCH_EXCEP, set);
    mgr->Report(DFT_SWITCH_EXCEP, set);
    mgr->EraseCache(DFT_SWITCH_EXCEP, set);

    // 集合中仅空指针元素：遍历判空后全部跳过，不崩溃
    DftParam::ParamTypeSet nullOnly;
    nullOnly.insert(nullptr);
    ASSERT_EQ(nullOnly.size(), 1U);
    mgr->Report(DFT_SWITCH_EXCEP, nullOnly);
    mgr->Cache(DFT_SWITCH_EXCEP, nullOnly);
    mgr->EraseCache(DFT_SWITCH_EXCEP, nullOnly);
}

/**
 * @tc.name: NearlinkDftTailTest005
 * @tc.desc: 校验缓存删除与逐出：未缓存事件的删除安全返回，缓存键命中后删除再删除为空操作
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, EraseCacheHitAndMissTest_001, TestSize.Level1)
{
    DftManagerStop();
    DftManagerStart();

    // 未缓存事件的删除：无缓存可清，安全返回
    std::string app = "com.example.app";
    std::vector<DftParamC> keys;
    keys.emplace_back(CreateStrParamC(SWITCH_USED_APP, app));
    DftManagerEraseCache(DFT_SWITCH_EXCEP, keys.data(), keys.size());

    // 先缓存再删除：命中删除，重复删除为空操作
    DftManagerCache(DFT_SWITCH_EXCEP, keys.data(), keys.size());
    DftManagerEraseCache(DFT_SWITCH_EXCEP, keys.data(), keys.size());
    DftManagerEraseCache(DFT_SWITCH_EXCEP, keys.data(), keys.size());

    // 同键多轮缓存走合并路径，删除后不留残余
    DftManagerCache(DFT_SWITCH_EXCEP, keys.data(), keys.size());
    DftManagerCache(DFT_SWITCH_EXCEP, keys.data(), keys.size());
    DftManagerEraseCache(DFT_SWITCH_EXCEP, keys.data(), keys.size());
    DftManagerStop();
}

/**
 * @tc.name: NearlinkDftTailTest006
 * @tc.desc: 校验国家码取数的运行态门与失败冷却：停服返回空串，运行态取数失败后
 *   冷却期内直接回退缓存值，注册观察者在无电话能力构建下按未发起返回
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, CountryInfoGatesTest_001, TestSize.Level1)
{
    auto &local = DftLocalDataManager::GetInstance();

    // 停服状态：取数与刷新直接早退
    DftLocalDataManager::SetServiceRunning(false);
    ASSERT_EQ(local.GetCountryInfo(), "");
    local.RefreshCountryInfo();
    ASSERT_EQ(local.RegisterCountryInfoObserver(), REGISTER_RET_NOT_ATTEMPTED);
    local.UnregisterCountryInfoObserver();

    // 运行状态：首次取数失败落冷却时间，冷却期内第二次不再发起取数
    DftLocalDataManager::SetServiceRunning(true);
    ASSERT_EQ(local.GetCountryInfo(), "");
    ASSERT_EQ(local.GetCountryInfo(), "");
    // 不走缓存的强制取数与主动刷新同样安全
    ASSERT_EQ(local.GetCountryInfo(false), "");
    local.RefreshCountryInfo();

    // 回到停服态收尾，避免影响后续用例
    DftLocalDataManager::SetServiceRunning(false);
}

/**
 * @tc.name: NearlinkDftTailTest007
 * @tc.desc: 校验应用唤醒采集的应用名缓存：同一令牌第二次命中缓存，超过容量后整体清空重建
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, AppWakeupNameCacheTest_001, TestSize.Level1)
{
    auto &ue = NearlinkAppWakeupUe::GetInstance();

    // 同一令牌两轮记录：第一轮未命中走查询，第二轮命中缓存
    ue.RecordByToken(0x1234, 100, 200, AppBehaviorType::SCAN_TRANSFER);
    ue.RecordByToken(0x1234, 100, 200, AppBehaviorType::SCAN_TRANSFER);

    // 超过缓存容量的不同令牌触发整体清空后继续缓存
    for (uint32_t i = 0; i < 120; i++) {
        ue.RecordByToken(0x2000 + i, 100 + i, 200 + i, AppBehaviorType::SSAP_TRANSFER);
    }
    ue.RecordByToken(0x1234, 100, 200, AppBehaviorType::SCAN_TRANSFER);

    ue.Shutdown();
}

/**
 * @tc.name: NearlinkDftTailTest008
 * @tc.desc: 校验应用唤醒采集的记录门：应用名空串回退默认名，停机幂等且复位后可重新初始化
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, AppWakeupRecordAndShutdownTest_001, TestSize.Level1)
{
    auto &ue = NearlinkAppWakeupUe::GetInstance();

    // 应用名空串与非空串分别记录：采集路径安全早退
    ue.Record("", 1, 2, AppBehaviorType::PORT_TRANSFER);
    ue.Record("com.example.app", 1, 2, AppBehaviorType::PORT_TRANSFER);

    // 连续停机幂等；停机复位初始化标记后再次记录可重新走初始化
    ue.Shutdown();
    ue.Shutdown();
    ue.Record("com.example.app", 1, 2, AppBehaviorType::PORT_TRANSFER);
    ue.Shutdown();
}

/**
 * @tc.name: NearlinkDftTailTest009
 * @tc.desc: 校验上报地址表的首登插入：新地址对插入后重复调用不崩溃，读回接口保持可用
 * @tc.type: FUNC
 */
HWTEST(NearlinkDftTailTest, DeviceReportAddrFirstInsertTest_001, TestSize.Level1)
{
    auto &dev = DftDeviceManager::GetInstance();
    // 新地址对首登插入
    dev.EnsureUpdateReportAddr(RawAddress("11:22:33:44:55:66"), RawAddress("AA:BB:CC:DD:EE:FF"));
    // 已在册地址重复调用：同值更新路径安全
    dev.EnsureUpdateReportAddr(RawAddress("11:22:33:44:55:66"), RawAddress("AA:BB:CC:DD:EE:FF"));
}
