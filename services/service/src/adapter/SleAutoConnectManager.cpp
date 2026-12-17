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
#include "SleAutoConnectManager.h"

#include <vector>

#include "ThreadUtil.h"
#include "log.h"
#include "log_util.h"
#include "SleInterfaceManager.h"
#include "SleInterfaceAdapterSub.h"
#include "SleReconnectManager.h"
#include "SleRemoteDeviceManager.h"

namespace OHOS {
namespace Nearlink {
namespace {
class AutoConnectPairStateObserver : public ISlePeripheralCallback {
public:
    void OnPairStatusChanged(const RawAddress &device, int preStatus, int status, int reason) override
    {
        if (status == static_cast<int>(SlePairState::SLE_PAIR_NONE)) {
            SleAutoConnectManager::GetInstance().OnDeviceUnpaired(device.GetAddress());
        }
    }
};
}

SleAutoConnectManager &SleAutoConnectManager::GetInstance()
{
    static SleAutoConnectManager instance;
    return instance;
}

void SleAutoConnectManager::Enable(const std::string &address, int32_t uid)
{
    DoInDeviceAdapterThread([this, address, uid]() -> void {
        HandleEnabled(address, uid);
    });
}

void SleAutoConnectManager::Disable(const std::string &address, int32_t uid)
{
    DoInDeviceAdapterThread([this, address, uid]() -> void {
        HandleDisabled(address, uid);
    });
}

void SleAutoConnectManager::OnAppStopped(int32_t uid)
{
    DoInDeviceAdapterThread([this, uid]() -> void {
        HandleAppStopped(uid);
    });
}

void SleAutoConnectManager::OnDeviceUnpaired(const std::string &address)
{
    DoInDeviceAdapterThread([this, address]() -> void {
        HandleUnpaired(address);
    });
}

bool SleAutoConnectManager::IsEnabled(const std::string &address)
{
    // 关闭授权先删 uid 再删空条目，中间空集合不能视为仍启用
    std::set<int32_t> uids;
    return enabled_.GetValue(address, uids) && !uids.empty();
}

void SleAutoConnectManager::InitPairStateObserver()
{
    auto *sleAdapter = static_cast<SleInterfaceAdapterSub *>(
        SleInterfaceManager::GetInstance()->GetAdapter(SleTransport::ADAPTER_SLE));
    if (sleAdapter == nullptr) {
        HILOGE("init auto connect pair state observer failed, sleAdapter is nullptr");
        return;
    }
    static AutoConnectPairStateObserver observer;
    sleAdapter->RegisterSlePeripheralCallback(observer);
    HILOGI("init auto connect pair state observer");
}

void SleAutoConnectManager::HandleEnabled(const std::string &address, int32_t uid)
{
    // 入口配对校验与异步写授权不在同一任务，解配可能插入，写前按本地配对态复核
    RawAddress rawAddr(address);
    if (SleRemoteDeviceManager::GetInstance()->GetPairState(rawAddr) !=
        static_cast<int>(SlePairState::SLE_PAIR_PAIRED)) {
        HILOGW("enable auto connect ignored, device not paired:%{public}s", GetEncryptAddr(address).c_str());
        return;
    }
    if (SleRemoteDeviceManager::GetInstance()->GetDeviceAppearance(rawAddr) !=
        static_cast<int>(DeviceClassForService::DEVICE_CLASS_VEHICLE_LOCK)) {
        HILOGW("enable auto connect ignored, not vehicle lock device:%{public}s", GetEncryptAddr(address).c_str());
        return;
    }
    if (enabled_.GetValueAndOpt(address, [uid](const std::string &, std::set<int32_t> &uids) {
        uids.insert(uid);
    })) {
        return;
    }
    enabled_.EnsureInsert(address, {uid});
    HILOGI("enable auto connect device:%{public}s, uid:%{public}d", GetEncryptAddr(address).c_str(), uid);
    NotifyAutoConnectAuthChanged(address);
}

void SleAutoConnectManager::HandleDisabled(const std::string &address, int32_t uid)
{
    bool stillEnabled = true;  // 地址不存在或仍有其他 uid 使能时直接返回
    enabled_.GetValueAndOpt(address, [uid, &stillEnabled](const std::string &, std::set<int32_t> &uids) {
        uids.erase(uid);
        stillEnabled = !uids.empty();
    });
    if (stillEnabled) {
        return;
    }
    enabled_.Erase(address);
    HILOGI("disable auto connect device:%{public}s, uid:%{public}d", GetEncryptAddr(address).c_str(), uid);
    NotifyAutoConnectAuthChanged(address);
}

void SleAutoConnectManager::HandleAppStopped(int32_t uid)
{
    std::vector<std::string> addressesToRemove;
    enabled_.Iterate([uid, &addressesToRemove](const std::string &address, std::set<int32_t> &uids) {
        uids.erase(uid);
        if (uids.empty()) {
            addressesToRemove.push_back(address);
        }
    });
    for (const auto &address : addressesToRemove) {
        HILOGI("app stopped, disable auto connect device:%{public}s, uid:%{public}d",
            GetEncryptAddr(address).c_str(), uid);
        enabled_.Erase(address);
        NotifyAutoConnectAuthChanged(address);
    }
}

void SleAutoConnectManager::HandleUnpaired(const std::string &address)
{
    if (!enabled_.FindIf(address)) {
        return;
    }
    enabled_.Erase(address);
    NotifyAutoConnectAuthChanged(address);
}

void SleAutoConnectManager::NotifyAutoConnectAuthChanged(const std::string &address)
{
    DoInAdapterThread([address]() -> void {
        SleReconnectManager::GetInstance().OnAppAutoConnectAuthChanged(address);
    });
}

void SleAutoConnectManager::OnAutoConnectBgApplied(const std::string &address)
{
    // 仅转发；ACL/profile 状态由 SleAdapter 在 ADAPTER 线程校验，避免跨线程读取
    auto *sleAdapter = static_cast<SleInterfaceAdapterSub *>(
        SleInterfaceManager::GetInstance()->GetAdapter(SleTransport::ADAPTER_SLE));
    NL_CHECK_RETURN(sleAdapter, "start auto connect profile failed, sleAdapter is nullptr");
    sleAdapter->StartAutoConnectProfileIfNeeded(RawAddress(address));
}

} // namespace Nearlink
} // namespace OHOS
