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

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

#include "nearlink_access_token_mock.h"
#include "SleDliSnoop.h"
#include "log.h"
#include "parameters.h"

using namespace OHOS::Nearlink;
using namespace testing;
using namespace testing::ext;

namespace {
    constexpr int INVALID_FD = -1;
    constexpr size_t SNOOP_HEADER_LEN = 9; // SnoopHeader长度：timestamp(8)+isReceived(1)
    constexpr uint8_t DLI_SNOOPTYPE_CMD = 0xA1; // 发包CMD类型
    constexpr uint8_t DLI_SNOOPTYPE_EVENT = 0xA2; // 收包EVENT类型
    constexpr uint8_t DLI_SNOOPTYPE_ACB = 0xA3; // 异步连接业务数据
    constexpr uint8_t DLI_SNOOPTYPE_ICB = 0xA4; // 同步连接业务数据
    constexpr uint16_t DLI_STATUS_EVENT = 0x0001; // status事件
    constexpr uint16_t DLI_COMPLETE_EVENT = 0x0002; // complete事件
    constexpr uint16_t SENSITIVE_CMD_OPCODE = 0x1401; // CREATE_CONNECTION（黑名单内，含对端地址）
    constexpr uint16_t NORMAL_CMD_OPCODE = 0x0402; // 黑名单外指令
    constexpr uint16_t UNKNOWN_CMD_OPCODE = 0xFEED; // 模拟未来新增指令
    constexpr uint16_t SENSITIVE_EVENT_OPCODE = 0x0015; // CONNECTION_COMPLETE（黑名单内，含地址）
    const std::string DEVELOPER_MODE_KEY = "const.security.developermode.state"; // 开发者选项开关
    const std::string REMOTE_LOG_KEY = "hiviewdfx.logservice.remotelog.on"; // 远程诊断开关
    const std::string FANS_STATE_KEY = "const.product.dfx.fans.stage"; // 花粉版本标识
    std::unique_ptr<SleDliSnoop> g_dliSnoopPtr = nullptr;

    // 构造发包CMD buffer：snoop头(9)+type+opcode(2)+parLen(2)+参数
    std::vector<uint8_t> ConstructCmdBuffer(uint16_t opcode, const std::vector<uint8_t> &params)
    {
        std::vector<uint8_t> buffer(SNOOP_HEADER_LEN + 1, 0);
        buffer[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_CMD;
        buffer.push_back(static_cast<uint8_t>(opcode & 0xFF));
        buffer.push_back(static_cast<uint8_t>((opcode >> 8) & 0xFF));
        uint16_t parLen = static_cast<uint16_t>(params.size());
        buffer.push_back(static_cast<uint8_t>(parLen & 0xFF));
        buffer.push_back(static_cast<uint8_t>((parLen >> 8) & 0xFF));
        buffer.insert(buffer.end(), params.begin(), params.end());
        return buffer;
    }

    const std::string SNOOP_TEST_DIR = "/data/log/nearlink/";
    constexpr uint32_t SNOOP_SINGLE_FILE_LIMIT = 10 * 1024 * 1024;
    constexpr uint32_t VIRTUAL_FILE_SIZE = 40 * 1024 * 1024;
    constexpr size_t HEX_PAIR_LEN = 2;
    constexpr size_t DIRECTION_HEX_OFFSET = SNOOP_HEADER_LEN * HEX_PAIR_LEN - HEX_PAIR_LEN;
    constexpr size_t TYPE_HEX_OFFSET = SNOOP_HEADER_LEN * HEX_PAIR_LEN;

    void CreateFixtureFile(const std::string &path)
    {
        std::ofstream out(path);
        out << "fixture";
        out.close();
    }

    bool FileExistsOnDisk(const std::string &path)
    {
        std::ifstream in(path);
        return in.is_open();
    }

    void RemoveFixtureFile(const std::string &path)
    {
        (void)std::remove(path.c_str());
    }

    std::vector<std::string> ReadSnoopLines(const std::string &path)
    {
        std::ifstream in(path);
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(in, line)) {
            lines.push_back(line);
        }
        return lines;
    }

    std::string RemoveSpaces(std::string text)
    {
        text.erase(std::remove(text.begin(), text.end(), ' '), text.end());
        return text;
    }
}

namespace OHOS {
namespace Nearlink {
namespace TEST {
class SleDliSnoopTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};

void SleDliSnoopTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase SleDliSnoopTest.");
    NearlinkAccessTokenMock::SetNativeTokenInfo();
}

void SleDliSnoopTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase SleDliSnoopTest");
}

void SleDliSnoopTest::SetUp()
{
    g_dliSnoopPtr = std::make_unique<SleDliSnoop>();
    HILOGI("SetUp SleDliSnoopTest.");
}

void SleDliSnoopTest::TearDown()
{
    g_dliSnoopPtr->SnoopShutDown();
    sleep(1); // 等待snoop线程完成shutdown任务后再析构实例
    g_dliSnoopPtr = nullptr;
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "false"); // 恢复远程诊断开关
    HILOGI("TearDown SleDliSnoopTest.");
}

/**
 * @tc.name: Dli_Snoop_test_001
 * @tc.desc: non-commercial version, SnoopStartUp enables full logging chain
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_001, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_001 enter");
    g_dliSnoopPtr->SnoopStartUp();
    sleep(1); // 等待启动任务完成
    // UT环境版本参数缺省按商用评估，此处显式切非商用后重新评估（完整落盘链路）
    g_dliSnoopPtr->isCommercialVersion_.store(false);
    g_dliSnoopPtr->UpdateLogging();
    g_dliSnoopPtr->CreateSnoopFile(true);
    sleep(1); // sleep 1s

    EXPECT_EQ(true, g_dliSnoopPtr->isLogging_);
    EXPECT_EQ(true, g_dliSnoopPtr->isModuleStarted_);
    EXPECT_EQ(false, g_dliSnoopPtr->files_.empty());
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);

    HILOGI("Dli_Snoop_test_001 end");
}

/**
 * @tc.name: Dli_Snoop_test_002
 * @tc.desc: SnoopShutDown test
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_002, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_002 enter");
    g_dliSnoopPtr->SnoopShutDown();

    EXPECT_EQ(false, g_dliSnoopPtr->isLogging_);
    EXPECT_EQ(false,  g_dliSnoopPtr->isModuleStarted_);
    EXPECT_EQ(INVALID_FD, g_dliSnoopPtr->logFileFd_);

    HILOGI("Dli_Snoop_test_002 end");
}

/**
 * @tc.name: Dli_Snoop_test_003
 * @tc.desc: commercial version, CMD in blacklist anonymized to opcode only
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_003, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_003 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    std::vector<uint8_t> params = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}; // 对端地址
    std::vector<uint8_t> buffer = ConstructCmdBuffer(SENSITIVE_CMD_OPCODE, params);
    g_dliSnoopPtr->AnonymizeSnoopData(buffer);
    EXPECT_EQ(SNOOP_HEADER_LEN + 1 + sizeof(uint16_t), buffer.size()); // 仅保留头+type+opcode
    HILOGI("Dli_Snoop_test_003 end");
}

/**
 * @tc.name: Dli_Snoop_test_004
 * @tc.desc: commercial version, CMD not in blacklist kept complete
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_004, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_004 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    std::vector<uint8_t> params = {0x01, 0x02, 0x03};
    std::vector<uint8_t> buffer = ConstructCmdBuffer(NORMAL_CMD_OPCODE, params);
    size_t originalSize = buffer.size();
    g_dliSnoopPtr->AnonymizeSnoopData(buffer);
    EXPECT_EQ(originalSize, buffer.size()); // 未命中黑名单完整保留
    HILOGI("Dli_Snoop_test_004 end");
}

/**
 * @tc.name: Dli_Snoop_test_005
 * @tc.desc: commercial version, unknown new CMD kept complete (default policy)
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_005, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_005 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    std::vector<uint8_t> params = {0xAA, 0xBB};
    std::vector<uint8_t> buffer = ConstructCmdBuffer(UNKNOWN_CMD_OPCODE, params);
    size_t originalSize = buffer.size();
    g_dliSnoopPtr->AnonymizeSnoopData(buffer);
    EXPECT_EQ(originalSize, buffer.size()); // 新增指令默认完整落盘，由评审保证无敏感信息
    HILOGI("Dli_Snoop_test_005 end");
}

/**
 * @tc.name: Dli_Snoop_test_006
 * @tc.desc: commercial version, status/complete event judged by carried cmdOpcode
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_006, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_006 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    // status事件携带黑名单内cmdOpcode(0x1401) → 截断到16字节（含被响应指令opcode）
    std::vector<uint8_t> bufferSensitive(SNOOP_HEADER_LEN + 1 + 2 + 2 + 2 + 2, 0);
    bufferSensitive[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_EVENT;
    bufferSensitive[SNOOP_HEADER_LEN + 1] = static_cast<uint8_t>(DLI_STATUS_EVENT & 0xFF);
    bufferSensitive[SNOOP_HEADER_LEN + 2] = static_cast<uint8_t>((DLI_STATUS_EVENT >> 8) & 0xFF);
    bufferSensitive[SNOOP_HEADER_LEN + 3] = 0x04; // len
    bufferSensitive[SNOOP_HEADER_LEN + 4] = 0x00;
    bufferSensitive[SNOOP_HEADER_LEN + 5] = static_cast<uint8_t>(SENSITIVE_CMD_OPCODE & 0xFF);
    bufferSensitive[SNOOP_HEADER_LEN + 6] = static_cast<uint8_t>((SENSITIVE_CMD_OPCODE >> 8) & 0xFF);
    g_dliSnoopPtr->AnonymizeSnoopData(bufferSensitive);
    EXPECT_EQ(SNOOP_HEADER_LEN + 1 + 2 + 2 + 2, bufferSensitive.size());
    // complete事件携带黑名单外cmdOpcode(0x0402) → 完整保留
    std::vector<uint8_t> bufferNormal(SNOOP_HEADER_LEN + 1 + 2 + 2 + 2 + 2, 0);
    bufferNormal[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_EVENT;
    bufferNormal[SNOOP_HEADER_LEN + 1] = static_cast<uint8_t>(DLI_COMPLETE_EVENT & 0xFF);
    bufferNormal[SNOOP_HEADER_LEN + 2] = static_cast<uint8_t>((DLI_COMPLETE_EVENT >> 8) & 0xFF);
    bufferNormal[SNOOP_HEADER_LEN + 3] = 0x04; // len
    bufferNormal[SNOOP_HEADER_LEN + 4] = 0x00;
    bufferNormal[SNOOP_HEADER_LEN + 5] = static_cast<uint8_t>(NORMAL_CMD_OPCODE & 0xFF);
    bufferNormal[SNOOP_HEADER_LEN + 6] = static_cast<uint8_t>((NORMAL_CMD_OPCODE >> 8) & 0xFF);
    size_t normalSize = bufferNormal.size();
    g_dliSnoopPtr->AnonymizeSnoopData(bufferNormal);
    EXPECT_EQ(normalSize, bufferNormal.size());
    HILOGI("Dli_Snoop_test_006 end");
}

/**
 * @tc.name: Dli_Snoop_test_007
 * @tc.desc: commercial version, EVENT in blacklist truncated to event+len
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_007, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_007 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    std::vector<uint8_t> buffer(SNOOP_HEADER_LEN + 1 + 2 + 2 + 2, 0);
    buffer[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_EVENT;
    buffer[SNOOP_HEADER_LEN + 1] = static_cast<uint8_t>(SENSITIVE_EVENT_OPCODE & 0xFF);
    buffer[SNOOP_HEADER_LEN + 2] = static_cast<uint8_t>((SENSITIVE_EVENT_OPCODE >> 8) & 0xFF);
    buffer[SNOOP_HEADER_LEN + 3] = 0x02; // len
    buffer[SNOOP_HEADER_LEN + 4] = 0x00;
    buffer[SNOOP_HEADER_LEN + 5] = 0x11; // 广播标识/地址数据
    buffer[SNOOP_HEADER_LEN + 6] = 0x22;
    g_dliSnoopPtr->AnonymizeSnoopData(buffer);
    EXPECT_EQ(SNOOP_HEADER_LEN + 1 + 2 + 2, buffer.size()); // 仅保留event+len
    HILOGI("Dli_Snoop_test_007 end");
}

/**
 * @tc.name: Dli_Snoop_test_008
 * @tc.desc: commercial version, ACB/ICB business data truncated to header only
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_008, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_008 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    for (uint8_t snoopType : {DLI_SNOOPTYPE_ACB, DLI_SNOOPTYPE_ICB}) {
        std::vector<uint8_t> buffer(SNOOP_HEADER_LEN + 1 + 4 + 8, 0); // 头+type+ACB头+业务数据
        buffer[SNOOP_HEADER_LEN] = snoopType;
        buffer[SNOOP_HEADER_LEN + 1] = 0x01; // lcid/handle低字节
        buffer[SNOOP_HEADER_LEN + 2] = 0x00; // lcid/handle高字节
        buffer[SNOOP_HEADER_LEN + 3] = 0x08; // len
        buffer[SNOOP_HEADER_LEN + 4] = 0x00;
        for (size_t i = 0; i < 8; ++i) {
            buffer[SNOOP_HEADER_LEN + 5 + i] = static_cast<uint8_t>(0xA0 + i); // 业务数据
        }
        g_dliSnoopPtr->AnonymizeSnoopData(buffer);
        EXPECT_EQ(SNOOP_HEADER_LEN + 1 + 4, buffer.size()); // 仅保留包头
    }
    HILOGI("Dli_Snoop_test_008 end");
}

/**
 * @tc.name: Dli_Snoop_test_009
 * @tc.desc: commercial version, EVENT not in blacklist kept complete
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_009, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_009 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    std::vector<uint8_t> buffer(SNOOP_HEADER_LEN + 1 + 2 + 2 + 2, 0);
    buffer[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_EVENT;
    buffer[SNOOP_HEADER_LEN + 1] = 0x64; // 0x0064 链路质量上报（黑名单外）
    buffer[SNOOP_HEADER_LEN + 2] = 0x00;
    buffer[SNOOP_HEADER_LEN + 3] = 0x02; // len
    buffer[SNOOP_HEADER_LEN + 4] = 0x00;
    buffer[SNOOP_HEADER_LEN + 5] = 0x11;
    buffer[SNOOP_HEADER_LEN + 6] = 0x22;
    size_t originalSize = buffer.size();
    g_dliSnoopPtr->AnonymizeSnoopData(buffer);
    EXPECT_EQ(originalSize, buffer.size());
    HILOGI("Dli_Snoop_test_009 end");
}

/**
 * @tc.name: Dli_Snoop_test_010
 * @tc.desc: commercial version, full capture chain writes anonymized data to file
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_010, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_010 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    g_dliSnoopPtr->isLogging_.store(true); // 落盘使能态（直调任务绕过捕获入口）
    g_dliSnoopPtr->CreateSnoopFileTask(true);
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);

    std::vector<uint8_t> params = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}; // 对端地址
    std::vector<uint8_t> buffer = ConstructCmdBuffer(SENSITIVE_CMD_OPCODE, params);
    g_dliSnoopPtr->DliSnoopCaptureTask(buffer, true);

    std::ifstream inFile(g_dliSnoopPtr->snoopLogfilePath_);
    std::string line;
    std::getline(inFile, line);
    inFile.close();
    line.erase(std::remove(line.begin(), line.end(), ' '), line.end());
    EXPECT_EQ((SNOOP_HEADER_LEN + 1 + sizeof(uint16_t)) * 2, line.length()); // 12字节hex
    EXPECT_EQ(std::string::npos, line.find("010203040506")); // 不含对端地址
    HILOGI("Dli_Snoop_test_010 end");
}

/**
 * @tc.name: Dli_Snoop_test_011
 * @tc.desc: non-commercial version keeps complete data (regression)
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_011, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_011 enter");
    g_dliSnoopPtr->isCommercialVersion_.store(false);
    g_dliSnoopPtr->isLogging_.store(true); // 落盘使能态（直调任务绕过捕获入口）
    g_dliSnoopPtr->CreateSnoopFileTask(true);
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);

    std::vector<uint8_t> params = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}; // 对端地址
    std::vector<uint8_t> buffer = ConstructCmdBuffer(SENSITIVE_CMD_OPCODE, params);
    g_dliSnoopPtr->DliSnoopCaptureTask(buffer, true);

    std::ifstream inFile(g_dliSnoopPtr->snoopLogfilePath_);
    std::string line;
    std::getline(inFile, line);
    inFile.close();
    line.erase(std::remove(line.begin(), line.end(), ' '), line.end());
    EXPECT_EQ(buffer.size() * 2, line.length()); // 完整落盘
    EXPECT_NE(std::string::npos, line.find("010203040506")); // 含对端地址
    HILOGI("Dli_Snoop_test_011 end");
}

/**
 * @tc.name: Dli_Snoop_test_012
 * @tc.desc: customization decision: remote on forces customization, remote off follows dev/fans
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_012, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_012 enter");
    // 匿名化判定即版本标志（商用恒匿名化/非商用完整落盘），已由010/011的落盘内容断言直接覆盖，此处不重复
    g_dliSnoopPtr->isCommercialVersion_.store(true); // 后续定制化判定基于商用上下文
    // 定制化判定：remote关时取决于dev/fans环境参数（只读不可置位），remote开时必为定制化
    bool devOrFans = OHOS::system::GetBoolParameter(DEVELOPER_MODE_KEY, false) ||
        OHOS::system::GetIntParameter(FANS_STATE_KEY, 0) == 1;
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "false");
    EXPECT_EQ(devOrFans, g_dliSnoopPtr->IsSnoopCustomizationEnabled());
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "true");
    EXPECT_TRUE(g_dliSnoopPtr->IsSnoopCustomizationEnabled()); // remote开，定制化必开
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "false");
    HILOGI("Dli_Snoop_test_012 end");
}

/**
 * @tc.name: Dli_Snoop_test_013
 * @tc.desc: commercial disabled by default; customization enabled logs anonymized data, revoke stops and cleans
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_013, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_013 enter");
    bool devOrFans = OHOS::system::GetBoolParameter(DEVELOPER_MODE_KEY, false) ||
        OHOS::system::GetIntParameter(FANS_STATE_KEY, 0) == 1;
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    g_dliSnoopPtr->isModuleStarted_ = true;
    // 商用版本+无定制化：默认不落盘（dev/fans环境参数开启时定制化本就存在，跳过该段断言）
    if (!devOrFans) {
        (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "false");
        g_dliSnoopPtr->UpdateLogging();
        EXPECT_FALSE(g_dliSnoopPtr->isLogging_.load()); // 商用默认不落盘
        EXPECT_TRUE(g_dliSnoopPtr->files_.empty());
        EXPECT_EQ(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    }

    // 商用版本+定制化开启（远程诊断）：匿名化落盘
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "true");
    g_dliSnoopPtr->UpdateLogging();
    EXPECT_TRUE(g_dliSnoopPtr->isLogging_.load()); // remote开，定制化必开；匿名化由版本保证，文件内容断言见下

    g_dliSnoopPtr->WatchRemoteLogChange();
    EXPECT_TRUE(g_dliSnoopPtr->isRemoteLogWatched_.load());

    // 写入一条敏感数据：定制化场景文件内容为匿名化数据（不含对端地址）
    g_dliSnoopPtr->CreateSnoopFileTask(true);
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    std::vector<uint8_t> params = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06}; // 对端地址
    std::vector<uint8_t> buffer = ConstructCmdBuffer(SENSITIVE_CMD_OPCODE, params);
    g_dliSnoopPtr->DliSnoopCaptureTask(buffer, true);
    EXPECT_FALSE(g_dliSnoopPtr->files_.empty());
    std::ifstream inFile(g_dliSnoopPtr->snoopLogfilePath_);
    std::string line;
    std::getline(inFile, line);
    inFile.close();
    line.erase(std::remove(line.begin(), line.end(), ' '), line.end());
    EXPECT_EQ((SNOOP_HEADER_LEN + 1 + sizeof(uint16_t)) * 2, line.length()); // 匿名化：仅保留opcode
    EXPECT_EQ(std::string::npos, line.find("010203040506")); // 定制化场景不含完整敏感数据

    // 远程诊断关：watch回调在snoop线程重估，停止落盘并删除已落盘文件
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "false");
    sleep(1); // 等待watch回调触发重估
    if (devOrFans) {
        EXPECT_TRUE(g_dliSnoopPtr->isLogging_.load()); // dev/fans维持定制化，remote关不停止落盘
        HILOGI("dev/fans enabled in environment, customization remains on after remote off");
    } else {
        EXPECT_FALSE(g_dliSnoopPtr->isLogging_.load());
        EXPECT_TRUE(g_dliSnoopPtr->files_.empty()); // 文件已删除
        EXPECT_EQ(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    }

    // 重新打开远程诊断开关：动态恢复匿名化落盘（文件由写路径懒建）
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "true");
    sleep(1);
    EXPECT_TRUE(g_dliSnoopPtr->isLogging_.load());
    HILOGI("Dli_Snoop_test_013 end");
}

/**
 * @tc.name: Dli_Snoop_test_014
 * @tc.desc: restart simulation: customization-period anonymized files cleaned at next no-customization evaluation
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_014, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_014 enter");
    bool devOrFans = OHOS::system::GetBoolParameter(DEVELOPER_MODE_KEY, false) ||
        OHOS::system::GetIntParameter(FANS_STATE_KEY, 0) == 1;
    // 上一会话：商用版本+定制化开启（远程诊断）：匿名化落盘
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    g_dliSnoopPtr->isModuleStarted_ = true;
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "true");
    g_dliSnoopPtr->UpdateLogging();
    EXPECT_TRUE(g_dliSnoopPtr->isLogging_.load());

    g_dliSnoopPtr->CreateSnoopFileTask(true);
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    std::string previousFilePath = g_dliSnoopPtr->snoopLogfilePath_;
    std::vector<uint8_t> fullBuffer = ConstructCmdBuffer(SENSITIVE_CMD_OPCODE,
        {0x01, 0x02, 0x03, 0x04, 0x05, 0x06});
    g_dliSnoopPtr->DliSnoopCaptureTask(fullBuffer, true);
    std::ifstream previousInFile(previousFilePath);
    std::string previousLine;
    std::getline(previousInFile, previousLine);
    previousInFile.close();
    previousLine.erase(std::remove(previousLine.begin(), previousLine.end(), ' '), previousLine.end());
    EXPECT_EQ((SNOOP_HEADER_LEN + 1 + sizeof(uint16_t)) * 2, previousLine.length()); // 匿名化落盘
    EXPECT_EQ(std::string::npos, previousLine.find("010203040506")); // 上一会话文件不含完整敏感数据

    // 模拟重启：旧实例关闭后重建新实例（初态：isLogging_为false, files为空）
    g_dliSnoopPtr->SnoopShutDown();
    sleep(1);
    g_dliSnoopPtr = std::make_unique<SleDliSnoop>();

    // 新会话：商用版本+定制化开关关：启动评估停止落盘并清理上会话遗留文件
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    g_dliSnoopPtr->isModuleStarted_ = true;
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "false");
    g_dliSnoopPtr->UpdateLogging();
    if (!devOrFans) {
        EXPECT_FALSE(g_dliSnoopPtr->isLogging_.load()); // 无定制化不落盘
        std::ifstream removeInFile(previousFilePath);
        EXPECT_FALSE(removeInFile.is_open()); // 遗留的匿名化文件已删除
        EXPECT_TRUE(g_dliSnoopPtr->files_.empty());
    }
    HILOGI("Dli_Snoop_test_014 end");
}

/**
 * @tc.name: Dli_Snoop_test_015
 * @tc.desc: commercial no-customization: disabled by default, public CreateSnoopFile skipped
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_015, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_015 enter");
    bool devOrFans = OHOS::system::GetBoolParameter(DEVELOPER_MODE_KEY, false) ||
        OHOS::system::GetIntParameter(FANS_STATE_KEY, 0) == 1;
    g_dliSnoopPtr->isCommercialVersion_.store(true);
    g_dliSnoopPtr->isModuleStarted_ = true;
    (void)OHOS::system::SetParameter(REMOTE_LOG_KEY, "false");
    if (devOrFans) {
        HILOGI("dev/fans enabled in environment, skip customization-off assertions");
    } else {
        g_dliSnoopPtr->UpdateLogging();
        EXPECT_FALSE(g_dliSnoopPtr->isLogging_.load()); // 商用默认不落盘
        g_dliSnoopPtr->CreateSnoopFile(true);
        // 建文件判定在snoop队列内复查（空任务异步执行不影响files_），无需等待
        EXPECT_TRUE(g_dliSnoopPtr->files_.empty()); // 未创建空文件
        EXPECT_EQ(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    }
    HILOGI("Dli_Snoop_test_015 end");
}
/**
 * @tc.name: Dli_Snoop_test_016
 * @tc.desc: 文件队列扫描只收录常规抓包日志文件并按修改时间排序（目录/异名/隐藏项排除）
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_016, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_016 enter");
    std::string firstFile = SNOOP_TEST_DIR + "nearlink_dli_c6x_a.log";
    std::string secondFile = SNOOP_TEST_DIR + "nearlink_dli_c6x_b.log";
    std::string dirEntry = SNOOP_TEST_DIR + "nearlink_dli_c6x_dir.log";
    std::string plainFile = SNOOP_TEST_DIR + "c6x_plain.txt";
    std::string hiddenFile = SNOOP_TEST_DIR + ".c6x_hidden.log";
    CreateFixtureFile(firstFile);
    sleep(2);
    CreateFixtureFile(secondFile);
    mkdir(dirEntry.c_str(), 0755);
    CreateFixtureFile(plainFile);
    CreateFixtureFile(hiddenFile);

    g_dliSnoopPtr->UpdateFilesQueue();
    size_t matched = 0;
    size_t firstIndex = g_dliSnoopPtr->files_.size();
    size_t secondIndex = g_dliSnoopPtr->files_.size();
    for (size_t i = 0; i < g_dliSnoopPtr->files_.size(); i++) {
        const std::string &path = g_dliSnoopPtr->files_[i].path;
        if (path == firstFile) {
            matched++;
            firstIndex = i;
        } else if (path == secondFile) {
            matched++;
            secondIndex = i;
        }
    }
    EXPECT_EQ(static_cast<size_t>(2), matched);
    EXPECT_LT(firstIndex, secondIndex);

    RemoveFixtureFile(firstFile);
    RemoveFixtureFile(secondFile);
    RemoveFixtureFile(plainFile);
    RemoveFixtureFile(hiddenFile);
    rmdir(dirEntry.c_str());
    HILOGI("Dli_Snoop_test_016 end");
}

/**
 * @tc.name: Dli_Snoop_test_017
 * @tc.desc: 删除旧文件的三种分支：零个数不删、已不存在的条目出队、存在文件真实删除（仅删除自建文件）
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_017, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_017 enter");
    std::string realFile = SNOOP_TEST_DIR + "nearlink_dli_c6x_r.log";
    CreateFixtureFile(realFile);
    g_dliSnoopPtr->files_.clear();
    g_dliSnoopPtr->totalFilesSize_ = 0;

    g_dliSnoopPtr->files_.push_back(SnoopFileInfo { realFile, 0, 100 });
    g_dliSnoopPtr->totalFilesSize_ = 100;
    g_dliSnoopPtr->RemoveSnoopFiles(0);
    EXPECT_EQ(static_cast<size_t>(1), g_dliSnoopPtr->files_.size());
    EXPECT_EQ(static_cast<uint64_t>(100), g_dliSnoopPtr->totalFilesSize_);

    g_dliSnoopPtr->files_.insert(g_dliSnoopPtr->files_.begin(),
        SnoopFileInfo { SNOOP_TEST_DIR + "nearlink_dli_c6x_missing.log", 0, 50 });
    g_dliSnoopPtr->totalFilesSize_ = 150;
    g_dliSnoopPtr->RemoveSnoopFiles(2);
    EXPECT_TRUE(g_dliSnoopPtr->files_.empty());
    EXPECT_EQ(static_cast<uint64_t>(0), g_dliSnoopPtr->totalFilesSize_);
    EXPECT_FALSE(FileExistsOnDisk(realFile));

    RemoveFixtureFile(realFile);
    HILOGI("Dli_Snoop_test_017 end");
}

/**
 * @tc.name: Dli_Snoop_test_018
 * @tc.desc: 总量超限按序淘汰最旧文件直到限额内，队列为空时停止（仅操作自建文件）
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_018, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_018 enter");
    std::string oldestFile = SNOOP_TEST_DIR + "nearlink_dli_c6x_o.log";
    std::string middleFile = SNOOP_TEST_DIR + "nearlink_dli_c6x_m.log";
    std::string newestFile = SNOOP_TEST_DIR + "nearlink_dli_c6x_n.log";
    CreateFixtureFile(oldestFile);
    CreateFixtureFile(middleFile);
    CreateFixtureFile(newestFile);
    g_dliSnoopPtr->isCommercialVersion_ = false;
    g_dliSnoopPtr->files_.clear();
    g_dliSnoopPtr->files_.push_back(SnoopFileInfo { oldestFile, 1, VIRTUAL_FILE_SIZE });
    g_dliSnoopPtr->files_.push_back(SnoopFileInfo { middleFile, 2, VIRTUAL_FILE_SIZE });
    g_dliSnoopPtr->files_.push_back(SnoopFileInfo { newestFile, 3, VIRTUAL_FILE_SIZE });
    g_dliSnoopPtr->totalFilesSize_ = 3 * static_cast<uint64_t>(VIRTUAL_FILE_SIZE);

    g_dliSnoopPtr->CheckAndRemoveFiles();
    EXPECT_EQ(static_cast<size_t>(2), g_dliSnoopPtr->files_.size());
    EXPECT_EQ(2 * static_cast<uint64_t>(VIRTUAL_FILE_SIZE), g_dliSnoopPtr->totalFilesSize_);
    EXPECT_FALSE(FileExistsOnDisk(oldestFile));
    EXPECT_TRUE(FileExistsOnDisk(middleFile));
    EXPECT_TRUE(FileExistsOnDisk(newestFile));

    g_dliSnoopPtr->files_.clear();
    g_dliSnoopPtr->totalFilesSize_ = 91 * 1024 * 1024;
    g_dliSnoopPtr->CheckAndRemoveFiles();
    EXPECT_TRUE(g_dliSnoopPtr->files_.empty());

    RemoveFixtureFile(middleFile);
    RemoveFixtureFile(newestFile);
    HILOGI("Dli_Snoop_test_018 end");
}

/**
 * @tc.name: Dli_Snoop_test_019
 * @tc.desc: 抓包入口未使能丢弃、空数据丢弃，发包不补类型、收包补类型且方向标志正确
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_019, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_019 enter");
    g_dliSnoopPtr->isCommercialVersion_ = false;
    g_dliSnoopPtr->isLogging_ = false;
    std::vector<uint8_t> cmdData = { DLI_SNOOPTYPE_CMD, 0x01, 0x04, 0xAA, 0xBB };
    g_dliSnoopPtr->DliSnoopCapture(DLI_SNOOPTYPE_CMD, cmdData, false);
    sleep(1);
    EXPECT_TRUE(g_dliSnoopPtr->files_.empty());
    EXPECT_EQ(INVALID_FD, g_dliSnoopPtr->logFileFd_);

    g_dliSnoopPtr->isLogging_ = true;
    g_dliSnoopPtr->CreateSnoopFileTask(true);
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    g_dliSnoopPtr->DliSnoopCapture(DLI_SNOOPTYPE_CMD, cmdData, false);
    sleep(1);
    std::vector<std::string> lines = ReadSnoopLines(g_dliSnoopPtr->snoopLogfilePath_);
    EXPECT_EQ(static_cast<size_t>(1), lines.size());
    std::string sendLine = RemoveSpaces(lines[0]);
    EXPECT_EQ((SNOOP_HEADER_LEN + cmdData.size()) * 2, sendLine.length());
    EXPECT_EQ("00", sendLine.substr(DIRECTION_HEX_OFFSET, HEX_PAIR_LEN));
    EXPECT_EQ("a1", sendLine.substr(TYPE_HEX_OFFSET, HEX_PAIR_LEN));

    std::vector<uint8_t> emptyData;
    g_dliSnoopPtr->DliSnoopCapture(DLI_SNOOPTYPE_EVENT, emptyData, true);
    sleep(1);
    lines = ReadSnoopLines(g_dliSnoopPtr->snoopLogfilePath_);
    EXPECT_EQ(static_cast<size_t>(1), lines.size());

    std::vector<uint8_t> evtData = { 0x01, 0x00, 0xAA };
    g_dliSnoopPtr->DliSnoopCapture(DLI_SNOOPTYPE_EVENT, evtData, true);
    sleep(1);
    lines = ReadSnoopLines(g_dliSnoopPtr->snoopLogfilePath_);
    EXPECT_EQ(static_cast<size_t>(2), lines.size());
    std::string recvLine = RemoveSpaces(lines[1]);
    EXPECT_EQ((SNOOP_HEADER_LEN + 1 + evtData.size()) * 2, recvLine.length());
    EXPECT_EQ("01", recvLine.substr(DIRECTION_HEX_OFFSET, HEX_PAIR_LEN));
    EXPECT_EQ("a2", recvLine.substr(TYPE_HEX_OFFSET, HEX_PAIR_LEN));

    RemoveFixtureFile(g_dliSnoopPtr->snoopLogfilePath_);
    HILOGI("Dli_Snoop_test_019 end");
}

/**
 * @tc.name: Dli_Snoop_test_020
 * @tc.desc: 未知报文类型在商用版本保持完整落盘（默认策略）
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_020, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_020 enter");
    g_dliSnoopPtr->isCommercialVersion_ = true;
    std::vector<uint8_t> buffer(SNOOP_HEADER_LEN + 1 + 2, 0);
    buffer[SNOOP_HEADER_LEN] = 0xFF;
    size_t originalSize = buffer.size();
    g_dliSnoopPtr->AnonymizeSnoopData(buffer);
    EXPECT_EQ(originalSize, buffer.size());
    HILOGI("Dli_Snoop_test_020 end");
}

/**
 * @tc.name: Dli_Snoop_test_021
 * @tc.desc: 匿名化对长度不足的报文直接保留原样（指令/事件/携带指令/业务数据四类守卫）
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_021, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_021 enter");
    g_dliSnoopPtr->isCommercialVersion_ = true;
    std::vector<uint8_t> shortCmd(SNOOP_HEADER_LEN + 2, 0);
    shortCmd[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_CMD;
    g_dliSnoopPtr->AnonymizeSnoopData(shortCmd);
    EXPECT_EQ(static_cast<size_t>(SNOOP_HEADER_LEN + 2), shortCmd.size());

    std::vector<uint8_t> shortEvt(SNOOP_HEADER_LEN + 2, 0);
    shortEvt[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_EVENT;
    g_dliSnoopPtr->AnonymizeSnoopData(shortEvt);
    EXPECT_EQ(static_cast<size_t>(SNOOP_HEADER_LEN + 2), shortEvt.size());

    std::vector<uint8_t> shortCarried(SNOOP_HEADER_LEN + 6, 0);
    shortCarried[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_EVENT;
    shortCarried[SNOOP_HEADER_LEN + 1] = static_cast<uint8_t>(DLI_STATUS_EVENT & 0xFF);
    shortCarried[SNOOP_HEADER_LEN + 2] = static_cast<uint8_t>((DLI_STATUS_EVENT >> 8) & 0xFF);
    g_dliSnoopPtr->AnonymizeSnoopData(shortCarried);
    EXPECT_EQ(static_cast<size_t>(SNOOP_HEADER_LEN + 6), shortCarried.size());

    std::vector<uint8_t> shortAcb(SNOOP_HEADER_LEN + 4, 0);
    shortAcb[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_ACB;
    g_dliSnoopPtr->AnonymizeSnoopData(shortAcb);
    EXPECT_EQ(static_cast<size_t>(SNOOP_HEADER_LEN + 4), shortAcb.size());
    HILOGI("Dli_Snoop_test_021 end");
}

/**
 * @tc.name: Dli_Snoop_test_022
 * @tc.desc: 超长日志行截断到上限并追加省略后缀，超限前一行正常落盘
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_022, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_022 enter");
    g_dliSnoopPtr->isCommercialVersion_ = false;
    g_dliSnoopPtr->isLogging_ = true;
    g_dliSnoopPtr->fileNameEnableTimeStr_ = "20200101-000000";
    g_dliSnoopPtr->CreateSnoopFileTask(true);
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);

    std::vector<uint8_t> longPacket(250, 0x41);
    g_dliSnoopPtr->DliSnoopCaptureTask(longPacket, false);
    std::vector<std::string> lines = ReadSnoopLines(g_dliSnoopPtr->snoopLogfilePath_);
    EXPECT_EQ(static_cast<size_t>(1), lines.size());
    EXPECT_EQ(static_cast<size_t>(400), lines[0].length());
    EXPECT_EQ("...", lines[0].substr(lines[0].length() - 3));

    g_dliSnoopPtr->currentFileSize_ = SNOOP_SINGLE_FILE_LIMIT;
    sleep(1);
    std::vector<uint8_t> smallPacket(10, 0x42);
    g_dliSnoopPtr->DliSnoopCaptureTask(smallPacket, false);
    size_t entryCountAfterRoll = g_dliSnoopPtr->files_.size();
    std::string rolledPath = g_dliSnoopPtr->snoopLogfilePath_;
    EXPECT_EQ(static_cast<size_t>(2), entryCountAfterRoll);
    if (entryCountAfterRoll >= 2) {
        EXPECT_NE(g_dliSnoopPtr->files_[0].path, g_dliSnoopPtr->files_[1].path);
        EXPECT_EQ(rolledPath, g_dliSnoopPtr->files_[1].path);
    }
    EXPECT_NE(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    std::vector<std::string> newLines = ReadSnoopLines(rolledPath);
    EXPECT_EQ(static_cast<size_t>(1), newLines.size());

    uint64_t previousEntrySize = g_dliSnoopPtr->files_.empty() ? 0 : g_dliSnoopPtr->files_[0].fileSize;
    if (!g_dliSnoopPtr->files_.empty()) {
        g_dliSnoopPtr->files_.pop_back();
        g_dliSnoopPtr->DliSnoopCaptureTask(smallPacket, false);
        EXPECT_EQ(previousEntrySize, g_dliSnoopPtr->files_.back().fileSize);
    }

    for (const auto &entry : g_dliSnoopPtr->files_) {
        RemoveFixtureFile(entry.path);
    }
    RemoveFixtureFile(rolledPath);
    HILOGI("Dli_Snoop_test_022 end");
}

/**
 * @tc.name: Dli_Snoop_test_023
 * @tc.desc: 建文件名的使能时间段按入参与既有值组合生成，组合间不产生重名文件
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_023, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_023 enter");
    g_dliSnoopPtr->isCommercialVersion_ = false;
    g_dliSnoopPtr->isLogging_ = true;
    g_dliSnoopPtr->fileNameEnableTimeStr_ = "";

    g_dliSnoopPtr->CreateSnoopFileTask(true);
    EXPECT_EQ(static_cast<size_t>(1), g_dliSnoopPtr->files_.size());
    std::string firstPath = g_dliSnoopPtr->snoopLogfilePath_;
    EXPECT_NE(std::string::npos, firstPath.find(g_dliSnoopPtr->fileNameEnableTimeStr_));

    g_dliSnoopPtr->fileNameEnableTimeStr_ = "20200101-000000";
    sleep(1);
    g_dliSnoopPtr->CreateSnoopFileTask(false);
    EXPECT_EQ(static_cast<size_t>(2), g_dliSnoopPtr->files_.size());
    std::string secondPath = g_dliSnoopPtr->snoopLogfilePath_;
    EXPECT_NE(std::string::npos, secondPath.find("20200101-000000"));
    EXPECT_NE(firstPath, secondPath);

    g_dliSnoopPtr->fileNameEnableTimeStr_ = "";
    sleep(1);
    g_dliSnoopPtr->CreateSnoopFileTask(false);
    EXPECT_EQ(static_cast<size_t>(3), g_dliSnoopPtr->files_.size());
    std::string thirdPath = g_dliSnoopPtr->snoopLogfilePath_;
    EXPECT_NE(firstPath, thirdPath);
    EXPECT_NE(secondPath, thirdPath);
    EXPECT_FALSE(g_dliSnoopPtr->fileNameEnableTimeStr_.empty());

    for (const auto &entry : g_dliSnoopPtr->files_) {
        RemoveFixtureFile(entry.path);
    }
    HILOGI("Dli_Snoop_test_023 end");
}

/**
 * @tc.name: Dli_Snoop_test_024
 * @tc.desc: 远程诊断开关监听的守卫：非商用不注册、重复注册不叠加、未注册时注销空跑
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_024, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_024 enter");
    g_dliSnoopPtr->isCommercialVersion_ = false;
    g_dliSnoopPtr->WatchRemoteLogChange();
    EXPECT_FALSE(g_dliSnoopPtr->isRemoteLogWatched_.load());

    g_dliSnoopPtr->isCommercialVersion_ = true;
    g_dliSnoopPtr->WatchRemoteLogChange();
    EXPECT_TRUE(g_dliSnoopPtr->isRemoteLogWatched_.load());
    g_dliSnoopPtr->WatchRemoteLogChange();
    EXPECT_TRUE(g_dliSnoopPtr->isRemoteLogWatched_.load());

    g_dliSnoopPtr->UnWatchRemoteLogChange();
    EXPECT_FALSE(g_dliSnoopPtr->isRemoteLogWatched_.load());
    g_dliSnoopPtr->UnWatchRemoteLogChange();
    EXPECT_FALSE(g_dliSnoopPtr->isRemoteLogWatched_.load());
    HILOGI("Dli_Snoop_test_024 end");
}

/**
 * @tc.name: Dli_Snoop_test_025
 * @tc.desc: 外部注册的敏感指令全量替换：新集生效截断，旧集条目恢复完整落盘
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_025, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_025 enter");
    g_dliSnoopPtr->isCommercialVersion_ = true;
    uint16_t cmdOpcodes[1] = { 0x1234 };
    g_dliSnoopPtr->RegisterSensitiveOpcodes(cmdOpcodes, 1, nullptr, 0);
    g_dliSnoopPtr->RegisterSensitiveOpcodes(nullptr, 1, nullptr, 0);
    sleep(1);
    std::vector<uint8_t> registered = ConstructCmdBuffer(0x1234, { 0xAA, 0xBB });
    g_dliSnoopPtr->AnonymizeSnoopData(registered);
    EXPECT_EQ(SNOOP_HEADER_LEN + 1 + sizeof(uint16_t), registered.size());

    std::vector<uint16_t> emptyCmd;
    std::vector<uint16_t> evtOpcodes = { 0x0099 };
    g_dliSnoopPtr->RegisterSensitiveOpcodesTask(emptyCmd, evtOpcodes);
    std::vector<uint8_t> replaced = ConstructCmdBuffer(0x1234, { 0xAA, 0xBB });
    g_dliSnoopPtr->AnonymizeSnoopData(replaced);
    EXPECT_EQ(static_cast<size_t>(SNOOP_HEADER_LEN + 1 + 2 + 2 + 2), replaced.size());

    std::vector<uint8_t> evtBuffer(SNOOP_HEADER_LEN + 1 + 2 + 2 + 2, 0);
    evtBuffer[SNOOP_HEADER_LEN] = DLI_SNOOPTYPE_EVENT;
    evtBuffer[SNOOP_HEADER_LEN + 1] = 0x99;
    evtBuffer[SNOOP_HEADER_LEN + 2] = 0x00;
    g_dliSnoopPtr->AnonymizeSnoopData(evtBuffer);
    EXPECT_EQ(static_cast<size_t>(SNOOP_HEADER_LEN + 1 + 2 + 2), evtBuffer.size());

    g_dliSnoopPtr->RegisterSensitiveOpcodesTask(emptyCmd, emptyCmd);
    HILOGI("Dli_Snoop_test_025 end");
}

/**
 * @tc.name: Dli_Snoop_test_026
 * @tc.desc: 过短日志行直接丢弃，不触发建文件与写盘
 * @tc.type: FUNC
 */
HWTEST_F(SleDliSnoopTest, Dli_Snoop_test_026, TestSize.Level1)
{
    HILOGI("Dli_Snoop_test_026 enter");
    std::string shortPacket = "abcd";
    g_dliSnoopPtr->SnoopWritePacket(shortPacket);
    EXPECT_EQ(INVALID_FD, g_dliSnoopPtr->logFileFd_);
    EXPECT_TRUE(g_dliSnoopPtr->files_.empty());
    HILOGI("Dli_Snoop_test_026 end");
}

}  // namespace TEST
}  // namespace Nearlink
}  // namespace OHOS