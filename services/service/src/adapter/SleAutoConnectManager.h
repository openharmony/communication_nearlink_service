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
#ifndef SLE_AUTO_CONNECT_MANAGER_H
#define SLE_AUTO_CONNECT_MANAGER_H

#include <cstdint>
#include <set>
#include <string>

#include "nearlink_safe_map.h"

namespace OHOS {
namespace Nearlink {

// 自动连接特性模块：只维护 uid 授权和事件分发。
// bg 白名单的加入/移除由 SleReconnectManager 统一决策和执行。
class SleAutoConnectManager {
public:
    static SleAutoConnectManager &GetInstance();

    void Enable(const std::string &address, int32_t uid);
    void Disable(const std::string &address, int32_t uid);
    void OnAppStopped(int32_t uid);
    void OnDeviceUnpaired(const std::string &address);
    bool IsEnabled(const std::string &address);
    void InitPairStateObserver();
    // ADAPTER 调用：enable 设备 bg 下发完成后触发一次 profile 补启动检查
    void OnAutoConnectBgApplied(const std::string &address);

private:
    SleAutoConnectManager() = default;
    ~SleAutoConnectManager() = default;

    void HandleEnabled(const std::string &address, int32_t uid);
    void HandleDisabled(const std::string &address, int32_t uid);
    void HandleAppStopped(int32_t uid);
    void HandleUnpaired(const std::string &address);
    void NotifyAutoConnectAuthChanged(const std::string &address);

    // 地址 -> 使能该地址自动连接的应用 uid 集合；集合为空即删除条目，
    // 因此“条目存在”等价于“至少有一个应用使能”
    NearlinkSafeMap<std::string, std::set<int32_t>> enabled_;
};

} // namespace Nearlink
} // namespace OHOS

#endif // SLE_AUTO_CONNECT_MANAGER_H
