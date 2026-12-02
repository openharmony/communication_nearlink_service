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
 * 公共组件收尾测试：定时器周期重启与空回调、线程工具的任务投递/改名/移除、
 * 权限管理器真实现的本地令牌各判定、系统能力订阅回调门、公共事件发布分支、
 * 校验策略命中与默认表、参数提供者缺失回退、通用状态机迁移，以及加载器
 * 缺库保持卸载态与未知事件。
 */

#include <gtest/gtest.h>
#include <atomic>
#include <chrono>
#include <memory>
#include <set>
#include <string>
#include <thread>

#include "DynamicLibraryLoader.h"
#include "ThreadUtil.h"
#include "i_verification_strategy.h"
#include "message.h"
#include "nearlink_access_token_mock.h"
#include "nearlink_common_event_helper.h"
#include "SleDefs.h"
#include "nearlink_def_types.h"
#include "nearlink_errorcode.h"
#include "nearlink_permission_manager.h"
#include "nearlink_system_ability_subscriber.h"
#include "nearlink_timer.h"
#include "nearlink_verification_manager.h"
#include "parameter_manager.h"
#include "state_machine.h"
#include "verification_context.h"
#include "verification_type.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS::Nearlink;
using namespace OHOS::NearlinkHelper;

namespace {
constexpr int TEST_SA_ID = 401;
constexpr int OTHER_SA_ID = 402;

/* 计数桩状态：记录进入/退出/分发轨迹，供状态机迁移断言 */
class CountingState : public utility::StateMachine::State {
public:
    CountingState(const std::string &name, utility::StateMachine &sm, std::atomic<int> &entryCount)
        : State(name, sm), entryCount_(entryCount)
    {}

    CountingState(const std::string &name, utility::StateMachine &sm, State &parent, std::atomic<int> &entryCount)
        : State(name, sm, parent), entryCount_(entryCount)
    {}

    void Entry() override
    {
        entryCount_++;
    }

    void Exit() override {}

    bool Dispatch(const utility::Message &msg) override
    {
        (void)msg;
        return true;
    }

private:
    std::atomic<int> &entryCount_;
};

/* 固定返回值的校验策略桩 */
class FixedStrategy : public IVerificationStrategy {
public:
    FixedStrategy(VerificationType type, bool result) : type_(type), result_(result) {}

    bool Check(const VerificationContext &ctx) override
    {
        (void)ctx;
        return result_;
    }

    VerificationType GetType() override
    {
        return type_;
    }

private:
    VerificationType type_;
    bool result_;
};
} // namespace

/* 周期定时器按间隔反复触发，停止后不再触发 */
HWTEST(NearlinkTimerTailTest, PeriodicTimerFiresRepeatedlyTest_001, TestSize.Level1)
{
    std::atomic<int> count(0);
    NearlinkTimer timer([&count]() { count++; });
    ASSERT_TRUE(timer.Start(50, true));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    ASSERT_TRUE(timer.Stop());
    EXPECT_GE(count.load(), 2);
    int frozen = count.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    EXPECT_EQ(count.load(), frozen);
}

/* 空回调定时器启动与到期均不崩溃，停止安全 */
HWTEST(NearlinkTimerTailTest, NullCallbackTimerSafeTest_001, TestSize.Level1)
{
    NearlinkTimer timer(nullptr);
    EXPECT_TRUE(timer.Start(30));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_TRUE(timer.Stop());
}

/* 短周期叠加慢回调造成到期积压，定时器在积压场景下仍能继续安全运行 */
HWTEST(NearlinkTimerTailTest, ShortPeriodWithSlowCallbackTest_001, TestSize.Level1)
{
    std::atomic<int> count(0);
    NearlinkTimer timer([&count]() {
        count++;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    });
    ASSERT_TRUE(timer.Start(1, true));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    ASSERT_TRUE(timer.Stop());
    EXPECT_GE(count.load(), 1);
}

/* 首次投递建队列、再次投递命中队列；任务在目标线程执行完成 */
HWTEST(ThreadUtilTailTest, PostTaskQueueHitAndCreateTest_001, TestSize.Level1)
{
    std::atomic<int> done(0);
    auto &util = ThreadUtil::GetInstance();
    util.PostTask(THREAD_ID_LIS, [&done]() { done++; });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(done.load(), 1);
    util.PostTask(THREAD_ID_LIS, [&done]() { done++; });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(done.load(), 2);
}

/* 同名延迟任务重复投递只保留最后一个，移除后不再执行，移除不存在的任务安全 */
HWTEST(ThreadUtilTailTest, DelayTaskReplaceAndRemoveTest_001, TestSize.Level1)
{
    std::atomic<int> first(0);
    std::atomic<int> second(0);
    auto &util = ThreadUtil::GetInstance();
    util.PostTask(THREAD_ID_ICCE, [&first]() { first++; }, 80, "replace-task");
    util.PostTask(THREAD_ID_ICCE, [&second]() { second++; }, 80, "replace-task");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(first.load(), 0);
    EXPECT_EQ(second.load(), 1);

    std::atomic<int> pending(0);
    util.PostTask(THREAD_ID_ICCE, [&pending]() { pending++; }, 200, "remove-task");
    util.RemoveTask(THREAD_ID_ICCE, "remove-task");
    util.RemoveTask(THREAD_ID_ICCE, "absent-task");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    EXPECT_EQ(pending.load(), 0);
}

/* 延迟任务到期后在目标线程执行，立即投递的任务不经延迟队列 */
HWTEST(ThreadUtilTailTest, DelayTaskFiresOnTimeTest_001, TestSize.Level1)
{
    std::atomic<int> delayed(0);
    std::atomic<int> immediate(0);
    auto &util = ThreadUtil::GetInstance();
    util.PostTask(THREAD_ID_PORT, [&delayed]() { delayed++; }, 30, "delay-fire");
    util.PostTask(THREAD_ID_PORT, [&immediate]() { immediate++; });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    EXPECT_EQ(delayed.load(), 1);
    EXPECT_EQ(immediate.load(), 1);
}

/* 权限判定基于本进程原生令牌：原生调用者通过系统权限校验，伪造令牌与非原生令牌被拒 */
HWTEST(NearlinkPermissionRealTailTest, NativeCallerPermissionTest_001, TestSize.Level1)
{
    NearlinkAccessTokenMock::SetNativeTokenInfo();
    EXPECT_TRUE(NearLinkPermissionManager::IsNativeCaller());
    EXPECT_FALSE(NearLinkPermissionManager::IsHapCaller());
    EXPECT_TRUE(NearLinkPermissionManager::CheckSystemPermission());

    // 零号令牌不属于任何合法令牌类型：各判定按失败处理
    EXPECT_FALSE(NearLinkPermissionManager::CheckSystemPermission(0));
    EXPECT_FALSE(NearLinkPermissionManager::IsHapCaller(0));
    EXPECT_FALSE(NearLinkPermissionManager::IsNativeCaller(0));

    // 非法令牌查不到 HAP 应用信息，返回空串
    EXPECT_EQ(NearLinkPermissionManager::GetHapBundleName(0), "");
    EXPECT_EQ(NearLinkPermissionManager::GetHapAppId(0), "");
}

/* 多权限校验入参为空指针时按无错误返回 */
HWTEST(NearlinkPermissionRealTailTest, VerifyMultiPermissionsNullptrTest_001, TestSize.Level1)
{
    EXPECT_EQ(NearLinkPermissionManager::VerifyMultiPermissions(nullptr), NL_NO_ERROR);
}

/* 系统能力订阅回调门：注册号命中才回调，未注册号与空回调安全静默 */
HWTEST(SaSubscriberTailTest, CallbackGatedBySaIdTest_001, TestSize.Level1)
{
    std::atomic<int> added(0);
    std::atomic<int> removed(0);
    NearlinkSystemAbilitySubscriber subscriber({TEST_SA_ID},
        [&added](int32_t saId) { added++; }, [&removed](int32_t saId) { removed++; });

    subscriber.OnAddSystemAbility(TEST_SA_ID, "device");
    EXPECT_EQ(added.load(), 1);
    subscriber.OnAddSystemAbility(OTHER_SA_ID, "device");
    EXPECT_EQ(added.load(), 1);
    subscriber.OnRemoveSystemAbility(TEST_SA_ID, "device");
    EXPECT_EQ(removed.load(), 1);
    subscriber.OnRemoveSystemAbility(OTHER_SA_ID, "device");
    EXPECT_EQ(removed.load(), 1);
}

/* 空回调订阅与空注册号集合：事件到来不产生任何回调也不崩溃 */
HWTEST(SaSubscriberTailTest, NullCallbackAndEmptySetTest_001, TestSize.Level1)
{
    NearlinkSystemAbilitySubscriber nullCb({TEST_SA_ID}, nullptr, nullptr);
    nullCb.OnAddSystemAbility(TEST_SA_ID, "device");
    nullCb.OnRemoveSystemAbility(TEST_SA_ID, "device");

    std::atomic<int> added(0);
    NearlinkSystemAbilitySubscriber emptySet(std::set<int>{},
        [&added](int32_t saId) { added++; }, nullptr);
    emptySet.OnAddSystemAbility(TEST_SA_ID, "device");
    EXPECT_EQ(added.load(), 0);
}

/* 状态变化事件发布：星闪通道的公开状态发布、半开状态发布与不支持的通道均安全 */
HWTEST(CommonEventHelperTailTest, PublishStateChangeBranchesTest_001, TestSize.Level1)
{
    NearlinkCommonEventHelper::PublishStateChangeEvent(ADAPTER_SLE, STATE_TURN_ON);
    NearlinkCommonEventHelper::PublishStateChangeEvent(ADAPTER_SLE, STATE_TURN_OFF);
    NearlinkCommonEventHelper::PublishStateChangeEvent(ADAPTER_SLE, STATE_TURNING_ON);
    NearlinkCommonEventHelper::PublishStateChangeEvent(ADAPTER_SLB, STATE_TURN_ON);
    SUCCEED();
}

/* 全量状态与扫描公共事件发布：各公开状态码与中间态码均安全 */
HWTEST(CommonEventHelperTailTest, PublishFullStateAndScanBranchesTest_001, TestSize.Level1)
{
    NearlinkCommonEventHelper::PublishFullStateChangeEvent(ADAPTER_SLE, STATE_TURN_ON);
    NearlinkCommonEventHelper::PublishFullStateChangeEvent(ADAPTER_SLE, STATE_TURN_HALF);
    NearlinkCommonEventHelper::PublishFullStateChangeEvent(ADAPTER_SLE, STATE_TURNING_OFF);
    NearlinkCommonEventHelper::PublishFullStateChangeEvent(ADAPTER_SLB, STATE_TURN_ON);
    NearlinkCommonEventHelper::PublishScanStartedEvent(SCAN_STARTED);
    NearlinkCommonEventHelper::PublishScanStartedEvent(SCAN_STOPED);
    NearlinkCommonEventHelper::PublishScanFinishedEvent(SCAN_STOPED);
    NearlinkCommonEventHelper::PublishScanFinishedEvent(SCAN_STARTED);
    SUCCEED();
}

/* 校验策略命中返回策略结果，清空策略后回退默认表，空策略注册被忽略 */
HWTEST(VerificationManagerTailTest, StrategyHitAndDefaultTest_001, TestSize.Level1)
{
    auto &mgr = NearlinkVerificationManager::GetInstance();
    VerificationContext ctx;

    auto allow = std::make_shared<FixedStrategy>(VerificationType::SCAN_RESULT_FILTER, true);
    mgr.RegisterStrategy(allow);
    EXPECT_TRUE(mgr.CheckVerification(VerificationType::SCAN_RESULT_FILTER, ctx));

    mgr.ClearStrategies();
    EXPECT_FALSE(mgr.CheckVerification(VerificationType::SCAN_RESULT_FILTER, ctx));
    EXPECT_TRUE(mgr.CheckVerification(VerificationType::CLOUD_PAIR_CHECK, ctx));

    // 空策略不插入，注册后判定不受影响
    mgr.RegisterStrategy(nullptr);
    EXPECT_FALSE(mgr.CheckVerification(VerificationType::SCAN_RESULT_FILTER, ctx));
}

/* 策略库缺失时加载走失败路径，已注册策略不受影响 */
HWTEST(VerificationManagerTailTest, LoadStrategiesWithoutLibraryTest_001, TestSize.Level1)
{
    auto &mgr = NearlinkVerificationManager::GetInstance();
    auto deny = std::make_shared<FixedStrategy>(VerificationType::SWITCH_CONTROL, false);
    mgr.RegisterStrategy(deny);
    mgr.LoadStrategies();
    VerificationContext ctx;
    EXPECT_FALSE(mgr.CheckVerification(VerificationType::SWITCH_CONTROL, ctx));
    mgr.ClearStrategies();
}

/* 参数提供者库缺失时加载回退默认提供者，取用接口始终可用 */
HWTEST(ParameterManagerTailTest, LoadProviderFallsBackToDefaultTest_001, TestSize.Level1)
{
    ParameterManager::LoadProvider();
    EXPECT_NE(ParameterManager::GetProvider(), nullptr);
}

/* 状态机初始化：注册名生效并触发进入，未注册名不改变当前状态 */
HWTEST(CommonStateMachineTailTest, InitStateKnownAndUnknownTest_001, TestSize.Level1)
{
    utility::StateMachine sm;
    std::atomic<int> entries(0);
    std::unique_ptr<utility::StateMachine::State> idle = std::make_unique<CountingState>("idle", sm, entries);
    sm.Move(idle);

    sm.InitState("idle");
    EXPECT_EQ(sm.GetState()->Name(), std::string("idle"));
    EXPECT_EQ(entries.load(), 1);

    // 未注册名：无迁移无进入，当前状态保持
    sm.InitState("absent");
    EXPECT_EQ(sm.GetState()->Name(), std::string("idle"));
    EXPECT_EQ(entries.load(), 1);
}

/* 未初始化的状态机不处理消息；初始化后消息由当前状态分发 */
HWTEST(CommonStateMachineTailTest, ProcessMessageRequiresInitTest_001, TestSize.Level1)
{
    utility::StateMachine sm;
    std::atomic<int> entries(0);
    std::unique_ptr<utility::StateMachine::State> idle = std::make_unique<CountingState>("idle", sm, entries);
    sm.Move(idle);

    utility::Message msg(1);
    EXPECT_FALSE(sm.ProcessMessage(msg));

    sm.InitState("idle");
    EXPECT_TRUE(sm.ProcessMessage(msg));
}

/* 兄弟子状态间迁移：公共父状态不重复进入，目标子状态完成进入 */
HWTEST(CommonStateMachineTailTest, SiblingTransitionKeepsParentTest_001, TestSize.Level1)
{
    utility::StateMachine sm;
    std::atomic<int> parentEntries(0);
    std::atomic<int> firstEntries(0);
    std::atomic<int> secondEntries(0);

    auto parentMade = std::make_unique<CountingState>("busy", sm, parentEntries);
    CountingState *parentRaw = parentMade.get();
    std::unique_ptr<utility::StateMachine::State> parent = std::move(parentMade);
    sm.Move(parent);

    std::unique_ptr<utility::StateMachine::State> first =
        std::make_unique<CountingState>("first", sm, *parentRaw, firstEntries);
    std::unique_ptr<utility::StateMachine::State> second =
        std::make_unique<CountingState>("second", sm, *parentRaw, secondEntries);
    sm.Move(first);
    sm.Move(second);

    sm.InitState("first");
    EXPECT_EQ(parentEntries.load(), 1);
    EXPECT_EQ(firstEntries.load(), 1);

    sm.Transition("second");
    EXPECT_EQ(sm.GetState()->Name(), std::string("second"));
    // 父状态保持在场不重复进入，仅目标子状态进入一次
    EXPECT_EQ(parentEntries.load(), 1);
    EXPECT_EQ(secondEntries.load(), 1);
}

/* 加载不存在的库：保持在卸载态且符号不可用，重复打开仍失败 */
HWTEST(DllLoaderTailTest, OpenMissingLibraryKeepsUnloadTest_001, TestSize.Level1)
{
    DynamicLibraryLoader loader("lib_not_exist_tail.z.so");
    loader.OpenLib();
    loader.OpenLib();
    EXPECT_FALSE(loader.IsLibraryLoaded());
    EXPECT_EQ(loader.GetState()->Name(), std::string(DLL_UNLOAD_STATE));
    EXPECT_EQ(loader.GetSymbol("any"), nullptr);
}

/* 未加载状态下送入未知事件：状态机按未知事件处理，不产生迁移不崩溃 */
HWTEST(DllLoaderTailTest, UnknownEventInUnloadStateTest_001, TestSize.Level1)
{
    DynamicLibraryLoader loader("lib_not_exist_tail.z.so");
    loader.ProcessMessage(utility::Message(999));
    EXPECT_EQ(loader.GetState()->Name(), std::string(DLL_UNLOAD_STATE));
}
