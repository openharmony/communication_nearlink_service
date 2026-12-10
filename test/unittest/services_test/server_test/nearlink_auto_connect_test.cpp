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

#include "SleAutoConnectManager.h"
#include "SleReconnectManager.h"
#include "ThreadUtil.h"
#include "log.h"

namespace OHOS {
namespace Nearlink {

extern bool IsMockAutoConnEnabled(const std::string &addr);
extern int GetMockAutoConnAddCount();
extern int GetMockAutoConnRemoveCount();
extern void ClearMockAutoConnState();

namespace TEST {
using namespace testing::ext;

void AddReconnectDevice(const std::string &device)
{
    SleReconnectManager::GetInstance().AddDeviceToPairedQueue(
        ReconnectDeviceInfo(device, {device}, 1));
}

class NearlinkAutoConnectTest : public testing::Test {
public:
    static void SetUpTestCase()
    {
        ThreadUtil::GetInstance().threadStateMap_.EnsureInsert(
            THREAD_ID_DEVICE_ADAPTER, ThreadUtil::ThreadState::NOT_SWITCH_THREAD);
        ThreadUtil::GetInstance().threadStateMap_.EnsureInsert(
            THREAD_ID_ADAPTER, ThreadUtil::ThreadState::NOT_SWITCH_THREAD);
    }
    static void TearDownTestCase()
    {
        ThreadUtil::GetInstance().InitThreadStateMap();
    }
    void SetUp() override {}
    void TearDown() override {}
};

/**
 * @tc.name: AutoConnectManagerEnableDisable
 * @tc.desc: 验证使能/取消/重复调用的幂等性
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerEnableDisable001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerEnableDisable001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string device = "00:11:22:33:44:66";
    constexpr int32_t uid = 10001;
    AddReconnectDevice(device);

    manager.Enable(device, uid);
    EXPECT_TRUE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnAddCount(), 1);
    manager.Enable(device, uid);
    EXPECT_EQ(GetMockAutoConnAddCount(), 1);
    manager.Disable(device, uid);
    EXPECT_FALSE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 1);
    manager.Disable(device, uid);
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 1);
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerEnableDisable001 end");
}

/**
 * @tc.name: AutoConnectManagerMultiApp
 * @tc.desc: 验证多应用共同使能，单个应用取消不影响其他应用
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerMultiApp001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerMultiApp001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string device = "00:11:22:33:44:67";
    constexpr int32_t uidA = 10001;
    constexpr int32_t uidB = 10002;
    AddReconnectDevice(device);

    manager.Enable(device, uidA);
    manager.Enable(device, uidB);
    EXPECT_TRUE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnAddCount(), 1);
    manager.Disable(device, uidA);
    EXPECT_TRUE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 0);
    manager.Disable(device, uidB);
    EXPECT_FALSE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 1);
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerMultiApp001 end");
}

/**
 * @tc.name: AutoConnectManagerDisableUnknown
 * @tc.desc: 验证未使能地址或未授权 uid 调用 disable 无背景连接动作
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerDisableUnknown001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerDisableUnknown001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string device = "00:11:22:33:44:6B";
    constexpr int32_t uidA = 10001;
    constexpr int32_t uidB = 10002;
    AddReconnectDevice(device);

    manager.Disable(device, uidA);
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 0);
    manager.Enable(device, uidB);
    manager.Disable(device, uidA);
    EXPECT_TRUE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 0);
    manager.Disable(device, uidB);
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 1);
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerDisableUnknown001 end");
}

/**
 * @tc.name: AutoConnectManagerOnAppStopped
 * @tc.desc: 验证应用退出按 uid 清理其使能的全部地址
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerOnAppStopped001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerOnAppStopped001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string deviceA = "00:11:22:33:44:6D";
    const std::string deviceB = "00:11:22:33:44:6E";
    constexpr int32_t uidA = 10001;
    constexpr int32_t uidB = 10002;
    AddReconnectDevice(deviceA);
    AddReconnectDevice(deviceB);

    manager.Enable(deviceA, uidA);
    manager.Enable(deviceB, uidB);
    manager.OnAppStopped(uidA);
    EXPECT_FALSE(IsMockAutoConnEnabled(deviceA));
    EXPECT_TRUE(IsMockAutoConnEnabled(deviceB));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 1);
    manager.OnAppStopped(uidB);
    EXPECT_FALSE(IsMockAutoConnEnabled(deviceB));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 2);
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerOnAppStopped001 end");
}

/**
 * @tc.name: AutoConnectManagerIsEnabled
 * @tc.desc: 验证授权状态查询与 enable/disable 一致
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerIsEnabled001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerIsEnabled001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string device = "00:11:22:33:44:68";
    constexpr int32_t uid = 10001;

    EXPECT_FALSE(manager.IsEnabled(device));
    manager.Enable(device, uid);
    EXPECT_TRUE(manager.IsEnabled(device));
    manager.Disable(device, uid);
    EXPECT_FALSE(manager.IsEnabled(device));
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerIsEnabled001 end");
}

/**
 * @tc.name: AutoConnectManagerOnDeviceUnpaired
 * @tc.desc: 验证取消配对清理授权和背景连接
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerOnDeviceUnpaired001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerOnDeviceUnpaired001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string device = "00:11:22:33:44:6C";
    constexpr int32_t uid = 10001;
    AddReconnectDevice(device);

    manager.Enable(device, uid);
    EXPECT_TRUE(manager.IsEnabled(device));
    EXPECT_TRUE(IsMockAutoConnEnabled(device));
    manager.OnDeviceUnpaired(device);
    EXPECT_FALSE(manager.IsEnabled(device));
    EXPECT_FALSE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 1);
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerOnDeviceUnpaired001 end");
}

/**
 * @tc.name: AutoConnectManagerAppStoppedKeepsOtherUid
 * @tc.desc: 验证应用退出只清理自己的 uid，其他 uid 的使能保留
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerAppStoppedKeepsOtherUid001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerAppStoppedKeepsOtherUid001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string device = "00:11:22:33:44:6A";
    constexpr int32_t uidA = 10001;
    constexpr int32_t uidB = 10002;
    AddReconnectDevice(device);

    manager.Enable(device, uidA);
    manager.Enable(device, uidB);
    manager.OnAppStopped(uidA);
    EXPECT_TRUE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 0);
    manager.OnAppStopped(uidB);
    EXPECT_FALSE(IsMockAutoConnEnabled(device));
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 1);
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerAppStoppedKeepsOtherUid001 end");
}

/**
 * @tc.name: AutoConnectManagerUnpairWithoutAuth
 * @tc.desc: 验证未使能设备解配对不触发 bg 清理
 * @tc.type: FUNC
 */
HWTEST_F(NearlinkAutoConnectTest, AutoConnectManagerUnpairWithoutAuth001, TestSize.Level1)
{
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerUnpairWithoutAuth001 start");
    auto &manager = SleAutoConnectManager::GetInstance();
    ClearMockAutoConnState();
    const std::string device = "00:11:22:33:44:70";

    manager.OnDeviceUnpaired(device);
    EXPECT_EQ(GetMockAutoConnRemoveCount(), 0);
    HILOGI("NearlinkAutoConnectTest:AutoConnectManagerUnpairWithoutAuth001 end");
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
