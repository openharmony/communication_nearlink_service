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

#include <chrono>
#include <thread>

#include "nearlink_timer.h"
#include "log.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {
using namespace testing::ext;

static std::shared_ptr<NearlinkTimer> g_testTimer = nullptr;
static int g_testNum = 0;

class NearlinkTimerTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();
};

void NearlinkTimerTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase start");
}

void NearlinkTimerTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase start");
}

void NearlinkTimerTest::SetUp()
{
    HILOGI("SetUp start");
}

void NearlinkTimerTest::TearDown()
{
    HILOGI("TearDown start");
}

/**
 * @tc.number: NearlinkTimerTest001
 * @tc.name:
 * @tc.desc:
 */
HWTEST_F(NearlinkTimerTest, NearlinkTimerTest001, TestSize.Level1)
{
    HILOGI("NearlinkTimerTest001 start");
    auto timeoutFunc = []() -> void {
        g_testNum++;
    };
    g_testTimer = std::make_shared<NearlinkTimer>(timeoutFunc);
    ASSERT_EQ(g_testTimer->Start(300, false), true); // 300ms
    ASSERT_EQ(g_testTimer->Start(500, false), true); // 500ms
    ASSERT_EQ(g_testTimer->Start(700, false), true); // 700ms
    ASSERT_EQ(g_testTimer->Start(1000, false), true); // 1000ms
    ASSERT_EQ(g_testTimer->Start(5000, false), true); // 5000ms
    ASSERT_EQ(g_testTimer->Start(99999, false), true); // 99999ms
    ASSERT_EQ(g_testTimer->Stop(), true);

    ASSERT_EQ(g_testTimer->Start(99999, true), true); // 99999ms
    g_testTimer = nullptr;

    g_testTimer = std::make_shared<NearlinkTimer>(timeoutFunc);
    uint32_t uintMaxNum = 4294967295;
    ASSERT_EQ(g_testTimer->Start(static_cast<int>(uintMaxNum), false), false);  // 4294967295ms
    ASSERT_EQ(g_testTimer->Start(-1, false), false);  // -1ms
    ASSERT_EQ(g_testTimer->Start(2147483647, false), true);  // int的最大值
    ASSERT_EQ(g_testTimer->Start(0, false), false);  // 0ms
}

/**
 * @tc.number: NearlinkTimerTest002
 * @tc.name:
 * @tc.desc: 校验IsStarted在Start/Stop前后的状态变化
 */
HWTEST_F(NearlinkTimerTest, NearlinkTimerTest002, TestSize.Level1)
{
    HILOGI("NearlinkTimerTest002 start");
    auto timeoutFunc = []() -> void {
        g_testNum++;
    };
    auto timer = std::make_shared<NearlinkTimer>(timeoutFunc);
    ASSERT_EQ(timer->IsStarted(), false);

    ASSERT_EQ(timer->Start(99999, false), true); // 99999ms
    ASSERT_EQ(timer->IsStarted(), true);

    ASSERT_EQ(timer->Stop(), true);
    ASSERT_EQ(timer->IsStarted(), false);

    ASSERT_EQ(timer->Start(99999, true), true); // 99999ms
    ASSERT_EQ(timer->IsStarted(), true);
    ASSERT_EQ(timer->Stop(), true);
    ASSERT_EQ(timer->IsStarted(), false);
}

/**
 * @tc.number: NearlinkTimerTest003
 * @tc.name:
 * @tc.desc: 非法入参启动失败时IsStarted保持false
 */
HWTEST_F(NearlinkTimerTest, NearlinkTimerTest003, TestSize.Level1)
{
    HILOGI("NearlinkTimerTest003 start");
    auto timeoutFunc = []() -> void {
        g_testNum++;
    };
    auto timer = std::make_shared<NearlinkTimer>(timeoutFunc);
    ASSERT_EQ(timer->Start(0, false), false); // 0ms
    ASSERT_EQ(timer->IsStarted(), false);
    ASSERT_EQ(timer->Start(-1, false), false); // -1ms
    ASSERT_EQ(timer->IsStarted(), false);
}

/**
 * @tc.number: NearlinkTimerTest004
 * @tc.name:
 * @tc.desc: 一次性定时器超时回调后IsStarted自动复位为false
 */
HWTEST_F(NearlinkTimerTest, NearlinkTimerTest004, TestSize.Level1)
{
    HILOGI("NearlinkTimerTest004 start");
    g_testNum = 0;
    auto timeoutFunc = []() -> void {
        g_testNum++;
    };
    auto timer = std::make_shared<NearlinkTimer>(timeoutFunc);
    ASSERT_EQ(timer->Start(100, false), true); // 100ms
    ASSERT_EQ(timer->IsStarted(), true);

    for (int i = 0; i < 50 && g_testNum == 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ASSERT_EQ(g_testNum, 1);
    ASSERT_EQ(timer->IsStarted(), false);
}

/**
 * @tc.number: NearlinkTimerTest005
 * @tc.name:
 * @tc.desc: 周期性定时器超时回调后IsStarted保持true，Stop后复位为false
 */
HWTEST_F(NearlinkTimerTest, NearlinkTimerTest005, TestSize.Level1)
{
    HILOGI("NearlinkTimerTest005 start");
    g_testNum = 0;
    auto timeoutFunc = []() -> void {
        g_testNum++;
    };
    auto timer = std::make_shared<NearlinkTimer>(timeoutFunc);
    ASSERT_EQ(timer->Start(100, true), true); // 100ms
    ASSERT_EQ(timer->IsStarted(), true);

    for (int i = 0; i < 50 && g_testNum == 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    ASSERT_EQ(g_testNum > 0, true);
    ASSERT_EQ(timer->IsStarted(), true);

    ASSERT_EQ(timer->Stop(), true);
    ASSERT_EQ(timer->IsStarted(), false);
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS