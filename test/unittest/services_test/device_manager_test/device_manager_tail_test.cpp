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

/*
 * 设备管理域收尾测试：定长字符缓冲读取的防御分支、特殊字符写入、
 * 根级无段属性节点的子段枚举、恢复流程无需回写、共存阈值计数、
 * 密钥资源清理两条路径与连接状态查询命中侧。
 */

#include <gtest/gtest.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "AdapterDeviceConfig.h"
#include "SleCoexistManager.h"
#include "SleConfig.h"
#include "SleHuksTool.h"
#include "SleRemoteDeviceManager.h"
#include "nearlink_device_manager.h"
#include "securec.h"
#include "xml_parse.h"

namespace {
/* 五类需要转义的字符一次喂齐，非特殊字符走 default 分支 */
const std::string SPECIAL_TEXT = "a&b<c>d\"e'f-;";

/* 构造一条指定地址与参数的连接信息 */
CoexistConnInfo MakeConnInfo(uint16_t lcid, uint16_t interval, uint16_t latency, uint16_t timeout, uint8_t addrByte)
{
    CoexistConnInfo info;
    info.lcid = lcid;
    info.interval = interval;
    info.latency = latency;
    info.timeout = timeout;
    info.addr.type = 0;
    (void)memset_s(info.addr.addr, SLE_ADDR_LEN, addrByte, SLE_ADDR_LEN);
    return info;
}
} // namespace

using namespace OHOS::Nearlink;
using namespace utility;

class XmlParseTailTest : public ::testing::Test {
protected:
    /* 临时文件位置一次探测：优先标准临时目录，不可写时退回当前目录 */
    static void SetUpTestCase()
    {
        const char *candidates[] = {"/data/local/tmp", "."};
        for (auto dir : candidates) {
            testFile_ = std::string(dir) + "/nl_dm_xml_tail_test.xml";
            XmlParse probe;
            if (probe.Create(testFile_)) {
                (void)remove(testFile_.c_str());
                return;
            }
        }
        testFile_ = "/data/local/tmp/nl_dm_xml_tail_test.xml";
    }

    static void TearDownTestCase() {}

    /* 每个用例从全新文件和空文档开始，避免用例间文档状态串扰 */
    void SetUp() override
    {
        (void)remove(testFile_.c_str());
        parse_ = std::make_unique<XmlParse>();
        ASSERT_TRUE(parse_->Create(testFile_));
    }

    void TearDown() override
    {
        parse_.reset();
        (void)remove(testFile_.c_str());
    }

    /* 把手工构造的 XML 原文写入临时文件，用于制造公共 API 造不出的文档形态 */
    void WriteRawFile(const std::string &content)
    {
        std::ofstream out(testFile_, std::ios::trunc);
        out << content;
    }

    std::unique_ptr<XmlParse> parse_;
    static std::string testFile_;
};

std::string XmlParseTailTest::testFile_;

/* 定长字符缓冲读取：空指针、缺属性、空节点与长度不符一律失败，长度相符读回内容 */
TEST_F(XmlParseTailTest, CharBufferGetValueGuards)
{
    /* 写入 8 字符内容并落盘重载 */
    ASSERT_TRUE(parse_->SetValue("host", "adapter", "addr", std::string("AABBCCDD")));
    ASSERT_TRUE(parse_->Save());
    XmlParse reloaded;
    ASSERT_TRUE(reloaded.Load(testFile_));

    char buffer[16] = {0};
    /* 输出缓冲为空指针 */
    EXPECT_FALSE(reloaded.GetValue("host", "adapter", "addr", nullptr, sizeof(buffer)));
    /* 属性不存在 */
    EXPECT_FALSE(reloaded.GetValue("host", "adapter", "absent", buffer, sizeof(buffer)));
    /* 请求长度与内容长度不一致 */
    EXPECT_FALSE(reloaded.GetValue("host", "adapter", "addr", buffer, 6));
    /* 长度相符：读回原内容 */
    (void)memset_s(buffer, sizeof(buffer), 0, sizeof(buffer));
    ASSERT_TRUE(reloaded.GetValue("host", "adapter", "addr", buffer, 8));
    EXPECT_STREQ(buffer, "AABBCCDD");

    /* 空节点没有任何文本内容 */
    WriteRawFile("<?xml version=\"1.0\"?><config><T1 section=\"host\">"
        "<T1 property=\"blank\"/></T1></config>");
    ASSERT_TRUE(reloaded.Load(testFile_));
    EXPECT_FALSE(reloaded.GetValue("host", "blank", buffer, sizeof(buffer)));
}

/* 十六进制整数带尾随垃圾字符：换算成功但未消费完整内容，按失败处理 */
TEST_F(XmlParseTailTest, IntValueTrailingGarbageRejected)
{
    WriteRawFile("<?xml version=\"1.0\"?><config><T1 section=\"host\">"
        "<T1 property=\"noisy\">0x12GG</T1></T1></config>");
    ASSERT_TRUE(parse_->Load(testFile_));
    int value = 0;
    EXPECT_FALSE(parse_->GetValue("host", "noisy", value));
}

/* 带子段字符串写入：五类特殊字符经转义落盘后能原样读回 */
TEST_F(XmlParseTailTest, SubSectionStringWithSpecialCharactersRoundTrip)
{
    ASSERT_TRUE(parse_->SetValue("host", "adapter", "memo", SPECIAL_TEXT));
    ASSERT_TRUE(parse_->Save());

    XmlParse reloaded;
    ASSERT_TRUE(reloaded.Load(testFile_));
    std::string value;
    ASSERT_TRUE(reloaded.GetValue("host", "adapter", "memo", value));
    EXPECT_EQ(value, SPECIAL_TEXT);
}

/* 同一实例连续创建文档：旧文档被释放，第二次创建仍然成功 */
TEST_F(XmlParseTailTest, SecondCreateReleasesOldDocument)
{
    ASSERT_TRUE(parse_->SetValue("host", "name", std::string("first")));
    EXPECT_TRUE(parse_->Create(testFile_));
    std::string value;
    EXPECT_FALSE(parse_->GetValue("host", "name", value));
}

/* 未加载文档的实例：带子段的段判定直接失败 */
TEST_F(XmlParseTailTest, TwoArgHasSectionWithoutDocumentFails)
{
    XmlParse noDoc;
    EXPECT_FALSE(noDoc.HasSection("host", "adapter"));
}

/* 根下挂着不带段属性的节点：子段枚举跳过它们，只收集真正的子段 */
TEST_F(XmlParseTailTest, GetSubSectionsSkipsRootLevelPropertyNodes)
{
    WriteRawFile("<?xml version=\"1.0\"?><config><T1 property=\"rootProp\">v</T1>"
        "<T1 section=\"paired\"><T1 property=\"size\">2</T1>"
        "<T1 section=\"deviceA\"><T1 property=\"name\">earbuds</T1></T1>"
        "<T1 section=\"deviceB\"><T1 property=\"name\">watch</T1></T1></T1></config>");
    ASSERT_TRUE(parse_->Load(testFile_));

    std::vector<std::string> subs;
    EXPECT_TRUE(parse_->GetSubSections("paired", subs));
    ASSERT_EQ(subs.size(), 2U);
    EXPECT_NE(std::find(subs.begin(), subs.end(), "deviceA"), subs.end());
    EXPECT_NE(std::find(subs.begin(), subs.end(), "deviceB"), subs.end());
}

namespace {
constexpr const char *REAL_A = "11:11:11:11:11:11";
constexpr const char *REAL_B = "22:22:22:22:22:22";
} // namespace

class NearlinkDeviceManagerTailTest : public ::testing::Test {
protected:
    /* 配置单例首次使用前必须加载文档，否则所有写配置操作静默失败 */
    static void SetUpTestCase()
    {
        SleConfig::GetInstance().LoadConfigInfo();
    }

    static void TearDownTestCase() {}

    void SetUp() override
    {
        manager_ = NearlinkDeviceManager::GetInstance();
    }

    void TearDown() override
    {
        /* 清空内存映射并停掉清理定时器；配置文件中本用例写入的设备段落一并移除 */
        manager_->ClearDevicesInfo();
        if (manager_->nearlinkDeviceManagerTimer_ != nullptr) {
            manager_->nearlinkDeviceManagerTimer_->Stop();
        }
        (void)SleConfig::GetInstance().RemovePairedDevice(REAL_A);
        (void)SleConfig::GetInstance().RemovePairedDevice(REAL_B);
        (void)SleConfig::GetInstance().Save();
    }

    NearlinkDeviceManager *manager_ = nullptr;
};

/* 配对设备都已有随机地址时：恢复流程不再触发配置回写，设备全部回到映射 */
TEST_F(NearlinkDeviceManagerTailTest, RecoverRetainedWithoutMissingRandomAddr)
{
    /* 配对落盘时随机地址一并写入，构造无需迁移的常态数据 */
    manager_->UpdateRandomAddressMap(RawAddress(REAL_A), static_cast<int>(SlePairState::SLE_PAIR_PAIRED));
    manager_->UpdateRandomAddressMap(RawAddress(REAL_B), static_cast<int>(SlePairState::SLE_PAIR_PAIRED));

    manager_->ClearDevicesInfo();
    manager_->RecoverRetainedDeviceInfo();

    RawAddress random;
    ASSERT_EQ(manager_->GetDeviceRandomAddr(RawAddress(REAL_A), random), RET_SUCCESS);
    EXPECT_FALSE(random.GetAddress().empty());
    ASSERT_EQ(manager_->GetDeviceRandomAddr(RawAddress(REAL_B), random), RET_SUCCESS);
    EXPECT_FALSE(random.GetAddress().empty());
}

class SleCoexistTailTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        manager_ = SleCoexistManager::GetInstance();
    }

    void TearDown() override
    {
        manager_->ClearAll();
    }

    SleCoexistManager *manager_ = nullptr;
};

/* 阈值计数只统计连接间隔不大于阈值的连接：边界值计入，超阈不计，空表为零 */
TEST_F(SleCoexistTailTest, CountCoexistAdjustDevicesByThreshold)
{
    EXPECT_EQ(manager_->CountCoexistAdjustDevices(0), 0);

    manager_->UpdateConnectionInfo(MakeConnInfo(0x0102, 40, 6, 100, 0x11));
    manager_->UpdateConnectionInfo(MakeConnInfo(0x0103, 24, 4, 80, 0x22));
    manager_->UpdateConnectionInfo(MakeConnInfo(0x0104, 32, 2, 60, 0x33));

    EXPECT_EQ(manager_->CountCoexistAdjustDevices(24), 1);
    EXPECT_EQ(manager_->CountCoexistAdjustDevices(30), 1);
    EXPECT_EQ(manager_->CountCoexistAdjustDevices(40), 3);
    EXPECT_EQ(manager_->CountCoexistAdjustDevices(0), 0);
}

class SleHksToolTailTest : public ::testing::Test {
protected:
    /* 构造一个已完成构建的参数集，空参数集走不到清理分支 */
    HksParamSet *BuildParamSet()
    {
        struct HksParam params[] = {
            { .tag = HKS_TAG_PURPOSE, .uint32Param = HKS_KEY_PURPOSE_ENCRYPT },
        };
        HksParamSet *paramSet = nullptr;
        EXPECT_EQ(HksInitParamSet(&paramSet, params, sizeof(params) / sizeof(params[0])), HKS_SUCCESS);
        EXPECT_EQ(HksAddParams(paramSet, params, sizeof(params) / sizeof(params[0])), HKS_SUCCESS);
        EXPECT_EQ(HksBuildParamSet(&paramSet), HKS_SUCCESS);
        return paramSet;
    }
};

/* 清理资源：成功路径直接释放两组参数集；失败路径先删密钥再释放，两种入参都安全返回 */
TEST_F(SleHksToolTailTest, CleanUpResourcesOnSuccessAndFailure)
{
    HksParamSet *genSet = BuildParamSet();
    HksParamSet *encSet = BuildParamSet();
    ASSERT_NE(genSet, nullptr);
    ASSERT_NE(encSet, nullptr);

    EXPECT_EQ(SleHksTool::GetInstance().CleanUpResources(genSet, encSet, HKS_SUCCESS), HKS_SUCCESS);
    EXPECT_EQ(genSet, nullptr);
    EXPECT_EQ(encSet, nullptr);

    HksParamSet *failGen = BuildParamSet();
    HksParamSet *failEnc = BuildParamSet();
    ASSERT_NE(failGen, nullptr);
    ASSERT_NE(failEnc, nullptr);
    /* 密钥别名不存在时删除失败不影响清理：资源仍被释放并透传错误码 */
    EXPECT_NE(SleHksTool::GetInstance().CleanUpResources(failGen, failEnc, HKS_FAILURE), HKS_SUCCESS);
    EXPECT_EQ(failGen, nullptr);
    EXPECT_EQ(failEnc, nullptr);
}

namespace {
constexpr const char *ADDR_A = "11:11:11:11:11:11";
} // namespace

class SleRemoteTailTest : public ::testing::Test {
protected:
    /* 配置单例首次使用前必须加载文档，别名/型号/地址映射的落盘才生效 */
    static void SetUpTestCase()
    {
        SleConfig::GetInstance().LoadConfigInfo();
    }

    static void TearDownTestCase() {}

    void SetUp() override
    {
        manager_ = SleRemoteDeviceManager::GetInstance();
    }

    void TearDown() override
    {
        /* 清空注入的设备并移除落盘的设备段落，单例不留跨用例状态 */
        manager_->RemoveAllPeripheralDevices();
        (void)SleConfig::GetInstance().RemovePairedDevice(ADDR_A);
        (void)SleConfig::GetInstance().Save();
    }

    SleRemoteDeviceManager *manager_ = nullptr;
};

/* 连接状态查询：设备在册返回所设状态，设备不在册保持断连默认值 */
TEST_F(SleRemoteTailTest, GetAcbStateHitReturnsDeviceState)
{
    auto device = std::make_shared<SlePeripheralDevice>();
    device->SetAddress(RawAddress(ADDR_A));
    manager_->AddPeripheralDevice(ADDR_A, device);

    EXPECT_TRUE(manager_->SetAcbState(ADDR_A, static_cast<int>(SleConnState::SLE_CONNECTION_STATE_CONNECTED)));
    EXPECT_EQ(manager_->GetAcbState(ADDR_A), static_cast<int>(SleConnState::SLE_CONNECTION_STATE_CONNECTED));

    /* 对不在册设备设置失败，查询保持默认断连态 */
    EXPECT_FALSE(manager_->SetAcbState("55:55:55:55:55:55", static_cast<int>(SleConnState::SLE_CONNECTION_STATE_CONNECTED)));
    EXPECT_EQ(manager_->GetAcbState("55:55:55:55:55:55"),
        static_cast<int>(SleConnState::SLE_CONNECTION_STATE_DISCONNECTED));
}
