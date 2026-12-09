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

#include "nearlink_base_host.h"

#include <mutex>
#include "nearlink_base_sa_manager.h"
#include "nearlink_safe_weak_list.h"
#include "log_util.h"
#include "i_nearlink_host.h"
#include "nearlink_errorcode.h"
#include "nearlink_base_host_load_callback.h"
#include "nearlink_host_observer_stub.h"
#include "nearlink_sle_peripheral_observer_stub.h"
#include "nearlink_device_battery_observer_stub.h"
#include "nearlink_device_rssi_observer_stub.h"
#include "nearlink_base_switch_module.h"
#include "nearlink_utils.h"
#include "ffrt_inner.h"
#include "iservice_registry.h"
#include "system_ability_definition.h"
#include "parameters.h"
#ifdef NEARLINK_PLUGGABLE_SUPPORTED
#include "param_wrapper.h"
#endif
#ifdef NEARLINK_HOST_AVOID_SLEEP
#include "power_mgr_client.h"
#include "running_lock.h"
#endif

namespace OHOS {
namespace Nearlink {
namespace {
constexpr int32_t LOAD_NEARLINK_SA_TIMEOUT_MS = 30000;       // 默认加载超时时间，异步接口与缓存事件的下发使用 30s
constexpr int32_t LOAD_NEARLINK_SA_SYNC_TIMEOUT_MS = 5000;   // 同步接口加载超时时间，避免长时间阻塞调用线程

#ifdef NEARLINK_HOST_AVOID_SLEEP
    const uint16_t WAKE_TIME = 3000; //3s
#endif
    constexpr int32_t NEARLINK_UNKNOWN = -1;
    constexpr int32_t NEARLINK_NOT_SUPPORTED = 0;
    constexpr int32_t NEARLINK_SUPPORTED = 1;
    const char *NEARLINK_HOST = "NearlinkHost";
#ifdef NEARLINK_PLUGGABLE_SUPPORTED
    const char* NEARLINK_PLUGGABLE_STATE = "persist.bluetooth.pluggable.state";
    const char* NEARLINK_PLUGGABLE_STATE_EMPLACE = "1";
#endif
}

struct NearlinkBaseHost::impl : public std::enable_shared_from_this<impl> {
    impl();
    ~impl();

    void Init();
    void InitObservers();
    void InitSwitchModule();
    void RegisterSaManagerFunc();
    void OnServiceStarted(const sptr<IRemoteObject> &remote);
    void OnServiceStopped();
    bool LoadNearlinkHostService(int32_t loadSaTimeoutMs);
    void LoadSystemAbilitySuccess(const sptr<IRemoteObject> &remoteObject);
    void LoadSystemAbilityFail();

    // host observer,  registered to the service process.
    class NearlinkHostObserverImp;
    sptr<NearlinkHostObserverImp> hostObserverImp_ = nullptr;

    // remote observer,  registered to the service process.
    class NearlinkSlePeripheralCallbackImp;
    sptr<NearlinkSlePeripheralCallbackImp> remoteObserverImp_ = nullptr;

    // remote observer,  registered to the service process.
    class NearlinkDeviceBatteryObserverImp;
    sptr<NearlinkDeviceBatteryObserverImp> deviceBatteryObserverImp_ = nullptr;

    class NearlinkDeviceRssiObserverImp;
    sptr<NearlinkDeviceRssiObserverImp> deviceRssiObserverImp_ = nullptr;

    // Stores the observers registered by the application.
    NearlinkSafeWeakList<NearlinkBaseHostObserver> hostObserverList;

    // Stores the remote device observers registered by the application.
    NearlinkSafeWeakList<NearlinkBaseRemoteDeviceObserver> remoteObserverList;

    // Stores the remote device battery observers registered by the application.
    NearlinkSafeWeakList<NearlinkBaseRemoteDeviceBatteryObserver> remoteBatteryObserverList;

    // Stores the remote device rssi observers registered by the application.
    NearlinkSafeWeakList<NearlinkBaseRemoteDeviceRssiObserver> rssiObserverList;

    class NearlinkSwitchAction;
    std::shared_ptr<NearlinkBaseSwitchModule> switchModule_ { nullptr };
    // 异步开关操作执行队列，保证多次异步操作按调用顺序串行处理
    ffrt::queue switchQueue_ { "nl_switch_async" };

    void SyncRandomAddrToService(void);
#ifdef NEARLINK_HOST_AVOID_SLEEP
    std::shared_ptr<OHOS::PowerMgr::RunningLock> AcquireWakeLock(void);
#endif

    std::mutex loadServiceMutex_;
    std::mutex isNearlinkEnableMutex_;
    std::mutex isNearlinkAudioEnableMutex_;
    std::string stagingRealAddr_;
    std::string stagingRandomAddr_;
    int32_t profileRegisterId_{0};
    int isNearlinkEnable_ = NEARLINK_UNKNOWN;
    int32_t isNearlinkAudioEnable_ = NEARLINK_UNKNOWN;

private:
    std::condition_variable proxyConVar_;
    std::weak_ptr<NearlinkBaseHost::impl> slefHostImplWeak_;
};

class NearlinkBaseHost::impl::NearlinkHostObserverImp : public NearlinkHostObserverStub {
public:
    explicit NearlinkHostObserverImp(std::weak_ptr<NearlinkBaseHost::impl> hostImpl) : hostImpl_(hostImpl){};
    ~NearlinkHostObserverImp() override{};

    void OnStateChanged(int32_t transport, int32_t status) override
    {
        HILOGD("nearlink state, transport: %{public}s, status: %{public}s",
            GetTransportString(transport).c_str(), GetStateString(status).c_str());
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        if (status == SleStateID::STATE_TURN_ON) {
            hostImpl->SyncRandomAddrToService();
        }
        NearlinkBaseSaManager::GetInstance().OnStateChanged(transport, status);
        hostImpl->hostObserverList.IterateAsync([transport, status](
            std::shared_ptr<NearlinkBaseHostObserver> observer) -> void {
            observer->OnStateChanged(transport, status);
        });
    }

    void OnFullStateChanged(int32_t transport, int32_t status) override
    {
        HILOGD("nearlink state, transport: %{public}s, status: %{public}s",
            GetTransportString(transport).c_str(), GetStateString(status).c_str());
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        hostImpl->hostObserverList.IterateAsync([transport, status](
            std::shared_ptr<NearlinkBaseHostObserver> observer) -> void {
            observer->OnFullStateChanged(transport, status);
        });
    }

    void OnSwitchStateChanged(int32_t status) override
    {
        HILOGD("nearlink status: %{public}s", GetStateString(status).c_str());
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        if (status == SleStateID::STATE_TURN_ON) {
            hostImpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::NEARLINK_ON);
        }
        if (status == SleStateID::STATE_TURN_OFF) {
            hostImpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::NEARLINK_OFF);
        }
        if (status == SleStateID::STATE_TURN_HALF) {
            hostImpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::NEARLINK_HALF);
        }
    }

    void OnDisableResponse(bool isHalfDisable) override
    {
        HILOGI("isHalfDisable: %{public}d", isHalfDisable);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        if (isHalfDisable) {
            hostImpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::DISABLE_TO_HALF_RESPONSE);
        } else {
            hostImpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::DISABLE_TO_OFF_RESPONSE);
        }
    }

    void OnPairConfirmed(const int32_t transport, const NearlinkRawAddress &device, int reqType, int number) override
    {
        HILOGI("enter, transport: %{public}d, device: %{public}s, reqType: %{public}d, number: %{public}d",
            transport, GetEncryptAddr((device).GetAddress()).c_str(), reqType, number);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), transport);
        hostImpl->hostObserverList.IterateAsync(
            [remoteDevice, reqType, number](std::shared_ptr<NearlinkBaseHostObserver> observer) -> void {
            observer->OnPairConfirmed(remoteDevice, reqType, number);
        });
    }

    void OnDeviceNameChanged(const std::string &deviceName) override
    {
        HILOGI("enter, deviceName length: %{public}lu", deviceName.length());
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        hostImpl->hostObserverList.IterateAsync([deviceName](
            std::shared_ptr<NearlinkBaseHostObserver> observer) -> void {
            observer->OnDeviceNameChanged(deviceName);
        });
    }

    void OnDeviceAddrChanged(const std::string &address) override
    {
        HILOGD("enter");
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        hostImpl->hostObserverList.IterateAsync([address](std::shared_ptr<NearlinkBaseHostObserver> observer) -> void {
            observer->OnDeviceAddrChanged(address);
        });
    }

private:
    std::weak_ptr<NearlinkBaseHost::impl> hostImpl_;
    NEARLINK_DISALLOW_COPY_AND_ASSIGN(NearlinkHostObserverImp);
};

class NearlinkBaseHost::impl::NearlinkSlePeripheralCallbackImp : public NearlinkSlePeripheralObserverStub {
public:
    explicit NearlinkSlePeripheralCallbackImp(std::weak_ptr<NearlinkBaseHost::impl> hostImpl) : hostImpl_(hostImpl){};
    ~NearlinkSlePeripheralCallbackImp() override = default;

    void OnAcbStateChanged(const NearlinkRawAddress &device, int state, int reason) override
    {
        HILOGD("enter, device=%{public}s, state=%{public}d, reason=%{public}u",
            GetEncryptAddr((device).GetAddress()).c_str(), state, reason);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        hostImpl->remoteObserverList.IterateAsync(
            [remoteDevice, state, reason](std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer) -> void {
                observer->OnAcbStateChanged(remoteDevice, state, reason);
        });
    }

    void OnPairingRequest(const NearlinkRawAddress &device, const std::string &passkey, int type) override
    {
        HILOG_COMM_INFO("[%{public}s:%{public}d]enter, device=%{public}s, type=%{public}d",
            __FUNCTION__, __LINE__, GetEncryptAddr((device).GetAddress()).c_str(), type);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        hostImpl->remoteObserverList.IterateAsync(
            [remoteDevice, passkey, type](std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer) -> void {
            observer->OnPairingRequest(remoteDevice, passkey, type);
        });
    }

    void OnConnectionStateChanged(const NearlinkRawAddress &device, int preState, int state, int reason) override
    {
        HILOGD("enter, device=%{public}s, state=%{public}d, reason=%{public}u",
            GetEncryptAddr((device).GetAddress()).c_str(), state, reason);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        hostImpl->remoteObserverList.IterateAsync([remoteDevice, preState, state, reason](
            std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer) -> void {
            observer->OnConnectionStateChanged(remoteDevice, preState, state, reason);
        });
    }

    void OnPairStatusChanged(const NearlinkRawAddress &device, int preState, int state, int reason) override
    {
        HILOGI("enter, device=%{public}s, state=%{public}d, reason=%{public}u",
            GetEncryptAddr((device).GetAddress()).c_str(), state, reason);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        hostImpl->remoteObserverList.IterateAsync([remoteDevice, preState, state, reason](
            std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer) -> void {
            observer->OnPairStatusChanged(remoteDevice, preState, state, reason);
        });
    }

    void OnReadRemoteRssiEvent(const NearlinkRawAddress &device, int rssi, int status) override
    {
        HILOGI("enter, device=%{public}s, rssi=%{public}d, status=%{public}d",
            GetEncryptAddr((device).GetAddress()).c_str(), rssi, status);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        hostImpl->remoteObserverList.IterateAsync(
            [remoteDevice, rssi, status](std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer) -> void {
                observer->OnReadRemoteRssiEvent(remoteDevice, rssi, status);
        });
    }

    void OnLinkFreqBandChanged(const NearlinkRawAddress &device, int32_t freqBand) override
    {
        HILOGI("enter, device: %{public}s, reqType: %{public}d", GET_ENCRYPT_ADDR(device), freqBand);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        hostImpl->remoteObserverList.IterateAsync(
            [remoteDevice, freqBand](std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer) -> void {
                observer->OnLinkFreqBandChanged(remoteDevice, freqBand);
        });
    }

private:
    std::weak_ptr<NearlinkBaseHost::impl> hostImpl_;
    NEARLINK_DISALLOW_COPY_AND_ASSIGN(NearlinkSlePeripheralCallbackImp);
};

class NearlinkBaseHost::impl::NearlinkDeviceBatteryObserverImp : public NearlinkDeviceBatteryObserverStub {
public:
    explicit NearlinkDeviceBatteryObserverImp(std::weak_ptr<NearlinkBaseHost::impl> hostImpl) : hostImpl_(hostImpl){};
    ~NearlinkDeviceBatteryObserverImp() override{};

    void OnGetBatteryLevelEvent(const NearlinkRawAddress &device, int32_t batteryLevel) override
    {
        HILOGI("enter, device: %{public}s, batterylevel: %{public}d", GET_ENCRYPT_ADDR(device), batteryLevel);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        auto func = [remoteDevice, batteryLevel](std::shared_ptr<NearlinkBaseRemoteDeviceBatteryObserver> observer) {
            observer->OnGetBatteryLevelEvent(remoteDevice, batteryLevel);
        };
        hostImpl->remoteBatteryObserverList.IterateAsync(func);
    }

    void OnBatteryLevelChanged(const NearlinkRawAddress &device, int32_t batteryLevel) override
    {
        HILOGI("enter, device: %{public}s, batterylevel: %{public}d", GET_ENCRYPT_ADDR(device), batteryLevel);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        hostImpl->remoteBatteryObserverList.IterateAsync(
            [remoteDevice, batteryLevel](std::shared_ptr<NearlinkBaseRemoteDeviceBatteryObserver> observer) {
                observer->OnBatteryLevelChanged(remoteDevice, batteryLevel);
            });
    }

private:
    std::weak_ptr<NearlinkBaseHost::impl> hostImpl_;
    NEARLINK_DISALLOW_COPY_AND_ASSIGN(NearlinkDeviceBatteryObserverImp);
};

class NearlinkBaseHost::impl::NearlinkDeviceRssiObserverImp : public NearlinkDeviceRssiObserverStub {
public:
    explicit NearlinkDeviceRssiObserverImp(std::weak_ptr<NearlinkBaseHost::impl> hostImpl) : hostImpl_(hostImpl){};
    ~NearlinkDeviceRssiObserverImp() override{};

    void OnReadRemoteRssiEvent(const NearlinkRawAddress &device, int rssi, int status) override
    {
        HILOGI("frameworkenter, device: %{public}s, rssi: %{public}d", GET_ENCRYPT_ADDR(device), rssi);
        auto hostImpl = hostImpl_.lock();
        NL_CHECK_RETURN(hostImpl, "hostImpl has been destroyed");
        NearlinkBaseRemoteDevice remoteDevice(device.GetAddress(), static_cast<int>(NlTransportType::NL_TRANSPORT_SLE));
        auto func = [remoteDevice, rssi, status](std::shared_ptr<NearlinkBaseRemoteDeviceRssiObserver> observer) {
            observer->OnReadRemoteRssiEvent(remoteDevice, rssi, status);
        };
        hostImpl->rssiObserverList.IterateAsync(func);
    }

private:
    std::weak_ptr<NearlinkBaseHost::impl> hostImpl_;
    NEARLINK_DISALLOW_COPY_AND_ASSIGN(NearlinkDeviceRssiObserverImp);
};

class NearlinkBaseHost::impl::NearlinkSwitchAction : public INearlinkSwitchAction {
public:
    NearlinkSwitchAction() = default;
    ~NearlinkSwitchAction() override = default;

    NlErrCode EnableNearlink(SleAutoConnectPolicy autoConnPolicy, int32_t loadSaTimeoutMs,
        const NearlinkSwitchActionValidChecker &actionValidChecker) override
    {
        NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().pimpl->LoadNearlinkHostService(loadSaTimeoutMs),
            NL_ERR_INTERNAL_ERROR, "load nearlink service failed.");
        sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
        NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
        // 下发命令前确认该动作是否仍然有效：SA 加载期间可能已超时或被新动作取代，
        // 此时不再下发命令，避免失效的动作仍然去开关设备（校验器由开关模块注入，判空为防御性代码）
        bool isActionOutdated = actionValidChecker != nullptr && !actionValidChecker();
        if (isActionOutdated) {
            HILOGW("enable nearlink action is outdated, skip EnableSle");
            return NL_ERR_INVALID_SWITCH_OPERATION;
        }
        return proxy->EnableSle(autoConnPolicy);
    }

    NlErrCode DisableNearlink() override
    {
        sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
        NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
        return proxy->DisableSle();
    }

    NlErrCode DisableNearlinkToOff() override
    {
        sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
        NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
        return proxy->DisableSleToOff();
    }

    NlErrCode EnableNearlinkToHalf(int32_t loadSaTimeoutMs,
        const NearlinkSwitchActionValidChecker &actionValidChecker) override
    {
        NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().pimpl->LoadNearlinkHostService(loadSaTimeoutMs),
            NL_ERR_INTERNAL_ERROR, "load nearlink service failed.");
        sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
        NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
        // 下发命令前确认该动作是否仍然有效：SA 加载期间可能已超时或被新动作取代，
        // 此时不再下发命令，避免失效的动作仍然去开关设备（校验器由开关模块注入，判空为防御性代码）
        bool isActionOutdated = actionValidChecker != nullptr && !actionValidChecker();
        if (isActionOutdated) {
            HILOGW("enable nearlink to half action is outdated, skip EnableSleToHalf");
            return NL_ERR_INVALID_SWITCH_OPERATION;
        }
        return proxy->EnableSleToHalf();
    }
};

NearlinkBaseHost::impl::impl()
{
    HILOGI("start");
}

NearlinkBaseHost::impl::~impl()
{
    HILOGI("starts");
    NearlinkBaseSaManager::GetInstance().DeregisterFunc(profileRegisterId_);
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN(proxy, "proxy is nullptr");
    NL_CHECK_RETURN(hostObserverImp_, "hostObserverImp_ is nullptr");
    proxy->DeregisterSleAdapterObserver(hostObserverImp_);
    NL_CHECK_RETURN(remoteObserverImp_, "remoteObserverImp_ is nullptr");
    proxy->DeregisterSlePeripheralCallback(remoteObserverImp_);
    NL_CHECK_RETURN(deviceBatteryObserverImp_, "deviceBatteryObserverImp_ is nullptr");
    proxy->DeregisterDeviceBatteryObserver(deviceBatteryObserverImp_);
    NL_CHECK_RETURN(deviceRssiObserverImp_, "deviceRssiObserverImp_ is nullptr");
    proxy->DeregisterDeviceRssiObserver(deviceRssiObserverImp_);
}

void NearlinkBaseHost::impl::Init()
{
    HILOGI("starts");
    slefHostImplWeak_ = shared_from_this();
    InitObservers();
    InitSwitchModule();
    RegisterSaManagerFunc();
}

void NearlinkBaseHost::impl::InitObservers()
{
    hostObserverImp_ = new (std::nothrow) NearlinkHostObserverImp(slefHostImplWeak_);
    remoteObserverImp_ = new (std::nothrow) NearlinkSlePeripheralCallbackImp(slefHostImplWeak_);
    deviceBatteryObserverImp_ = new (std::nothrow) NearlinkDeviceBatteryObserverImp(slefHostImplWeak_);
    deviceRssiObserverImp_ = new (std::nothrow) NearlinkDeviceRssiObserverImp(slefHostImplWeak_);
}

void NearlinkBaseHost::impl::InitSwitchModule()
{
    auto switchActionPtr = std::make_unique<NearlinkSwitchAction>();
    switchModule_ = std::make_shared<NearlinkBaseSwitchModule>(std::move(switchActionPtr));
}

void NearlinkBaseHost::impl::RegisterSaManagerFunc()
{
    std::shared_ptr<NearlinkRegisterInfo> info = std::make_shared<NearlinkRegisterInfo>(NEARLINK_HOST);
    std::weak_ptr<impl> wp = shared_from_this();
    info->serviceStartedFunc_ = [wp](sptr<IRemoteObject> remote) -> void {
        auto implSptr = wp.lock();
        NL_CHECK_RETURN(implSptr, "implSptr is nullptr.");
        implSptr->OnServiceStarted(remote);
    };

    info->serviceStoppedFunc_ = [wp]() -> void {
        auto implSptr = wp.lock();
        NL_CHECK_RETURN(implSptr, "implSptr is nullptr.");
        implSptr->OnServiceStopped();
    };

    profileRegisterId_ = NearlinkBaseSaManager::GetInstance().RegisterFunc(info);
    if (profileRegisterId_ == INVALID_PROFILE_ID) {
        HILOGE("profileRegisterId_ is invalid");
    }
}

void NearlinkBaseHost::impl::OnServiceStarted(const sptr<IRemoteObject> &remote)
{
    // SA 已真实启动，唤醒等待加载完成的调用方：
    // 若 OnLoadSystemAbilityFail 已回调（加载请求超时），不会再收到 OnLoadSystemAbilitySuccess，
    // 需由服务启动事件解除等待，避免空等到 LoadSystemAbility 超时。
    // 唤醒先于下方观察者注册执行：等待方仅以代理可用为完成条件，注册前的状态变化由
    // 函数末尾的 isSleEnabled 补发兜底；若移至注册之后，注册失败路径（提前 return）会丢失本次唤醒。
    proxyConVar_.notify_all();
    sptr<INearlinkHost> proxy = iface_cast<INearlinkHost>(remote);
    NL_CHECK_RETURN(proxy, "proxy is nullptr");
    NL_CHECK_RETURN(hostObserverImp_, "hostObserverImp_ is nullptr");
    proxy->RegisterSleAdapterObserver(hostObserverImp_);
    NL_CHECK_RETURN(remoteObserverImp_, "remoteObserverImp_ is nullptr");
    proxy->RegisterSlePeripheralCallback(remoteObserverImp_);
    NL_CHECK_RETURN(deviceBatteryObserverImp_, "deviceBatteryObserverImp_ is nullptr");
    proxy->RegisterDeviceBatteryObserver(deviceBatteryObserverImp_);
    NL_CHECK_RETURN(deviceRssiObserverImp_, "deviceRssiObserverImp_ is nullptr");
    proxy->RegisterDeviceRssiObserver(deviceRssiObserverImp_);
    bool isSleEnabled = false;
    NlErrCode ret = proxy->IsSleEnabled(isSleEnabled);
    NL_CHECK_RETURN(ret == NL_NO_ERROR, "IsSleEnabled failed, error code: %{public}d", ret);
    if (isSleEnabled) {
        HILOGW("execute OnServiceStarted, sle is enabled, maybe app is freezed before.");
        hostObserverList.IterateAsync([](std::shared_ptr<NearlinkBaseHostObserver> observer) -> void {
            observer->OnStateChanged(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURN_ON);
            observer->OnFullStateChanged(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURN_ON);
        });
    }
}

void NearlinkBaseHost::impl::OnServiceStopped()
{
    hostObserverList.IterateAsync([](std::shared_ptr<NearlinkBaseHostObserver> observer) -> void {
        observer->OnStateChanged(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURN_OFF);
        observer->OnFullStateChanged(SleTransport::ADAPTER_SLE, SleStateID::STATE_TURN_OFF);
    });

    NL_CHECK_RETURN(switchModule_ != nullptr, "switchModule is nullptr");
    switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::NEARLINK_OFF);
}

bool NearlinkBaseHost::impl::LoadNearlinkHostService(int32_t loadSaTimeoutMs)
{
    int32_t timeoutMs = loadSaTimeoutMs > 0 ? loadSaTimeoutMs : LOAD_NEARLINK_SA_TIMEOUT_MS;
    std::unique_lock<std::mutex> lock(loadServiceMutex_);
    auto samgrProxy = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    NL_CHECK_RETURN_RET(samgrProxy, false, "samgrProxy is nullptr");

    sptr<IRemoteObject> hostRemote = NearlinkBaseSaManager::GetInstance().GetRemoteProfile(NEARLINK_HOST);
    if (hostRemote != nullptr) {
        return true;
    }

    sptr<NearlinkBaseHostLoadCallBack> loadCallback = new (std::nothrow) NearlinkBaseHostLoadCallBack();
    if (loadCallback == nullptr) {
        HILOGE("loadCallback is nullptr.");
        return false;
    }
    int32_t ret = samgrProxy->LoadSystemAbility(NEARLINK_HOST_SYS_ABILITY_ID, loadCallback);
    if (ret != ERR_OK) {
        HILOGE("Failed to load nearlink systemAbility");
        return false;
    }
    // 等待 SA 加载完成，超时时长由调用方指定（同步接口短超时、异步接口长超时）。唤醒源有三类：
    // 1. OnLoadSystemAbilitySuccess：SA 在超时时间内启动完成；
    // 2. OnLoadSystemAbilityFail：加载请求超时，但 SA 仍可能在后台继续启动，此处仅唤醒重查；
    // 3. 服务启动事件（serviceStartedFunc_）：SA 真实启动成功，解除等待避免空等超时。
    auto waitStatus = proxyConVar_.wait_for(
        lock, std::chrono::milliseconds(timeoutMs), []() -> bool {
            sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
            return proxy != nullptr;
        });
    if (!waitStatus) {
        HILOGE("load nearlink systemAbility timeout(%{public}d ms)", timeoutMs);
        return false;
    }
    return true;
}

NlErrCode NearlinkBaseHost::GetSleMaxAdvertisingDataLength(uint32_t &maxAdvDataLen) const
{
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->GetSleMaxAdvertisingDataLength(maxAdvDataLen);
}

void NearlinkBaseHost::impl::LoadSystemAbilitySuccess(const sptr<IRemoteObject> &remoteObject)
{
    HILOGI("LoadSystemAbilitySuccess FinishStart SA");
    proxyConVar_.notify_one();
}

void NearlinkBaseHost::impl::LoadSystemAbilityFail()
{
    // 加载请求超时仅代表未在超时时间内收到成功回调，SA 仍可能启动成功，
    // 此时继续等待服务启动事件（serviceStartedFunc_）唤醒。
    HILOGI("LoadSystemAbilityFail FinishStart SA");
    proxyConVar_.notify_one();
}

#ifdef NEARLINK_HOST_AVOID_SLEEP
std::shared_ptr<OHOS::PowerMgr::RunningLock> NearlinkBaseHost::impl::AcquireWakeLock(void)
{
    auto runningLock = PowerMgr::PowerMgrClient::GetInstance().CreateRunningLock(
        "NearlinkEnableWakeLock", PowerMgr::RunningLockType::RUNNINGLOCK_BACKGROUND_TASK);
    if (runningLock != nullptr) {
        runningLock->Lock(WAKE_TIME);
        HILOGI("AcquireWakeLock sle timeOutMs: %{public}d", WAKE_TIME);
    } else {
        HILOGE("AcquireWakeLock sle Create runningLock failed.");
    }
    return runningLock;
}
#endif

void NearlinkBaseHost::impl::SyncRandomAddrToService(void)
{
    HILOGD("SyncRandomAddrToService.");
    if (!IsValidAddress(stagingRealAddr_)) {
        HILOGE("stagingRealAddr_ is invalid.");
        return;
    }
    if (!IsValidAddress(stagingRandomAddr_)) {
        HILOGE("stagingRandomAddr_ is invalid.");
        return;
    }
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN(proxy, "proxy is nullptr");
    stagingRealAddr_ = "";
    stagingRandomAddr_ = "";
}

NearlinkBaseHost::NearlinkBaseHost()
{
    pimpl = std::make_shared<impl>();
    pimpl->Init();
}

NearlinkBaseHost::~NearlinkBaseHost() {}

NearlinkBaseHost &NearlinkBaseHost::GetInstance()
{
    // C++11 static local variable initialization is thread-safe.
    static NearlinkBaseHost host;
    return host;
}

NlErrCode NearlinkBaseHost::RegisterObserver(std::shared_ptr<NearlinkBaseHostObserver> observer)
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_IMPL_ERROR, "piml is nullptr");
    pimpl->hostObserverList.Insert(observer);
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::DeregisterObserver(std::shared_ptr<NearlinkBaseHostObserver> observer)
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_IMPL_ERROR, "piml is nullptr");
    pimpl->hostObserverList.Erase(observer);
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::LoadNearlinkSa()
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_INTERNAL_ERROR, "pimpl is nullptr.");
    NL_CHECK_RETURN_RET(pimpl->LoadNearlinkHostService(LOAD_NEARLINK_SA_SYNC_TIMEOUT_MS), NL_ERR_INTERNAL_ERROR,
        "load nearlink service failed.");
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::EnableNl(const SleAutoConnectPolicy autoConnPolicy)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_INTERNAL_ERROR, "pimpl is nullptr.");
    NL_CHECK_RETURN_RET(pimpl->switchModule_, NL_ERR_INTERNAL_ERROR, "switchModule is nullptr");
#ifdef NEARLINK_HOST_AVOID_SLEEP
    auto runningLock = pimpl->AcquireWakeLock();
#endif
    // 同步接口短超时，避免长时间阻塞调用线程
    return pimpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::ENABLE_NEARLINK,
        autoConnPolicy, LOAD_NEARLINK_SA_SYNC_TIMEOUT_MS);
}

NlErrCode NearlinkBaseHost::EnableNlAsync(const SleAutoConnectPolicy autoConnPolicy)
{
    // 异步接口调用与异步执行时机可能相隔较长，入口日志使用 info 级别便于定位调用时刻
    HILOGI("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_INTERNAL_ERROR, "pimpl is nullptr.");
    NL_CHECK_RETURN_RET(pimpl->switchModule_, NL_ERR_INTERNAL_ERROR, "switchModule is nullptr");
    std::weak_ptr<NearlinkBaseHost::impl> hostImplWptr = pimpl;
    pimpl->switchQueue_.submit([hostImplWptr, autoConnPolicy]() -> void {
        auto hostImplSptr = hostImplWptr.lock();
        NL_CHECK_RETURN(hostImplSptr, "hostImplSptr is nullptr");
        NL_CHECK_RETURN(hostImplSptr->switchModule_, "switchModule is nullptr");
#ifdef NEARLINK_HOST_AVOID_SLEEP
        auto runningLock = hostImplSptr->AcquireWakeLock();
#endif
        // 异步接口在 ffrt 队列线程执行，使用长超时等待 SA 加载，提高慢启动场景一次成功率
        NlErrCode ret = hostImplSptr->switchModule_->ProcessNearlinkSwitchEvent(
            NearlinkSwitchEvent::ENABLE_NEARLINK, autoConnPolicy, LOAD_NEARLINK_SA_TIMEOUT_MS);
        if (ret != NL_NO_ERROR) {
            HILOGE("enable nearlink asynchronously failed, error code: %{public}d", ret);
        }
    });
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::DisableNl()
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_INTERNAL_ERROR, "pimpl is nullptr.");
    NL_CHECK_RETURN_RET(pimpl->switchModule_, NL_ERR_INTERNAL_ERROR, "switchModule is nullptr");
    return pimpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::DISABLE_NEARLINK);
}

NlErrCode NearlinkBaseHost::DisableNlToOff()
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_INTERNAL_ERROR, "pimpl is nullptr.");
    NL_CHECK_RETURN_RET(pimpl->switchModule_, NL_ERR_INTERNAL_ERROR, "switchModule is nullptr");
    return pimpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::DISABLE_NEARLINK_TO_OFF);
}

NlErrCode NearlinkBaseHost::EnableNlToHalf()
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_INTERNAL_ERROR, "pimpl is nullptr.");
    NL_CHECK_RETURN_RET(pimpl->switchModule_, NL_ERR_INTERNAL_ERROR, "switchModule is nullptr");
    return pimpl->switchModule_->ProcessNearlinkSwitchEvent(NearlinkSwitchEvent::ENABLE_NEARLINK_TO_HALF,
        SleAutoConnectPolicy::AUTO_CONN_GENERAL, LOAD_NEARLINK_SA_SYNC_TIMEOUT_MS);
}

NlErrCode NearlinkBaseHost::EnableNlToHalfAsync()
{
    // 异步接口调用与异步执行时机可能相隔较长，入口日志使用 info 级别便于定位调用时刻
    HILOGI("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl != nullptr, NL_ERR_INTERNAL_ERROR, "pimpl is nullptr.");
    NL_CHECK_RETURN_RET(pimpl->switchModule_, NL_ERR_INTERNAL_ERROR, "switchModule is nullptr");
    std::weak_ptr<NearlinkBaseHost::impl> hostImplWptr = pimpl;
    pimpl->switchQueue_.submit([hostImplWptr]() -> void {
        auto hostImplSptr = hostImplWptr.lock();
        NL_CHECK_RETURN(hostImplSptr, "hostImplSptr is nullptr");
        NL_CHECK_RETURN(hostImplSptr->switchModule_, "switchModule is nullptr");
#ifdef NEARLINK_HOST_AVOID_SLEEP
        auto runningLock = hostImplSptr->AcquireWakeLock();
#endif
        NlErrCode ret = hostImplSptr->switchModule_->ProcessNearlinkSwitchEvent(
            NearlinkSwitchEvent::ENABLE_NEARLINK_TO_HALF, SleAutoConnectPolicy::AUTO_CONN_GENERAL,
            LOAD_NEARLINK_SA_TIMEOUT_MS);
        if (ret != NL_NO_ERROR) {
            HILOGE("enable nearlink to half asynchronously failed, error code: %{public}d", ret);
        }
    });
    return NL_NO_ERROR;
}

SleStateID NearlinkBaseHost::GetSleFullState()
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), SleStateID::STATE_TURN_OFF, "nearlink is not support.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, SleStateID::STATE_TURN_OFF, "proxy is nullptr");
    int sleCurrentState = static_cast<int>(SleStateID::STATE_TURN_OFF);
    NlErrCode ret = proxy->GetSleFullState(sleCurrentState);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, SleStateID::STATE_TURN_OFF,
        "GetSleFullState failed, error code: %{public}d", ret);
    return static_cast<SleStateID>(sleCurrentState);
}

bool NearlinkBaseHost::IsSleEnabled() const
{
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, false, "proxy is nullptr");
    bool isSleEnabled = false;
    NlErrCode ret = proxy->IsSleEnabled(isSleEnabled);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, false, "IsSleEnabled failed, error code: %{public}d", ret);
    return isSleEnabled;
}

bool NearlinkBaseHost::IsSleHalfDisabled() const
{
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, false, "proxy is nullptr");
    bool isSleHalfDisabled = false;
    NlErrCode ret = proxy->IsSleHalfDisabled(isSleHalfDisabled);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, false, "IsSleHalfDisabled failed, error code: %{public}d", ret);
    return isSleHalfDisabled;
}

bool NearlinkBaseHost::IsSleDisabled() const
{
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, true, "proxy is nullptr");
    bool isSleDisabled = true;
    NlErrCode ret = proxy->IsSleDisabled(isSleDisabled);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, true, "IsSleDisabled failed, error code: %{public}d", ret);
    return isSleDisabled;
}

bool NearlinkBaseHost::IsSleAvailableToCaller() const
{
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, false, "proxy is nullptr");
    bool isSleAvailable = false;
    NlErrCode ret = proxy->IsSleAvailableToCaller(isSleAvailable);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, false, "IsSleAvailableToCaller failed, error code: %{public}d", ret);
    return isSleAvailable;
}

bool NearlinkBaseHost::IsNearlinkSupport() const
{
    NL_CHECK_RETURN_RET(pimpl != nullptr, false, "piml is nullptr");
    std::unique_lock<std::mutex> lock(pimpl->isNearlinkEnableMutex_);
    if (pimpl->isNearlinkEnable_ == NEARLINK_UNKNOWN) {
        pimpl->isNearlinkEnable_ = OHOS::system::GetBoolParameter("const.nearlink.enable", false) ?
            NEARLINK_SUPPORTED : NEARLINK_NOT_SUPPORTED;
    }
    NL_CHECK_RETURN_RET(pimpl->isNearlinkEnable_ == NEARLINK_SUPPORTED, false,
                        "IsNearlinkSupport not enable");
    bool isSupported = true;
#ifdef NEARLINK_PLUGGABLE_SUPPORTED
    std::string state = NEARLINK_PLUGGABLE_STATE_EMPLACE;
    OHOS::system::GetStringParameter(NEARLINK_PLUGGABLE_STATE, state, NEARLINK_PLUGGABLE_STATE_EMPLACE);
    isSupported = state == NEARLINK_PLUGGABLE_STATE_EMPLACE;
#endif
    return isSupported;
}

bool NearlinkBaseHost::IsNearlinkAudioSupport() const
{
    NL_CHECK_RETURN_RET(pimpl != nullptr, false, "piml is nullptr");
    std::unique_lock<std::mutex> lock(pimpl->isNearlinkAudioEnableMutex_);
    if (pimpl->isNearlinkAudioEnable_ == NEARLINK_UNKNOWN) {
        pimpl->isNearlinkAudioEnable_ = OHOS::system::GetIntParameter("const.nearlink.audio", 0) ?
            NEARLINK_SUPPORTED : NEARLINK_NOT_SUPPORTED;
    }
    return pimpl->isNearlinkAudioEnable_ == NEARLINK_SUPPORTED;
}

NlErrCode NearlinkBaseHost::GetAdapterConnectState(int32_t &state) const
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsSleAvailableToCaller(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->GetAdapterConnectState(state);
}

NlErrCode NearlinkBaseHost::GetProfileConnState(const std::string &remoteAddr, int32_t &state) const
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsSleAvailableToCaller(), NL_ERR_SLE_OFF, "nearlink is off.");
    NL_CHECK_RETURN_RET(IsValidAddress(remoteAddr), NL_ERR_INTERNAL_ERROR, "Invalid sle remote device");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->GetProfileConnState(remoteAddr, state);
}

NlErrCode NearlinkBaseHost::GetLocalName(std::string &localDeviceName) const
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsSleAvailableToCaller(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->GetLocalName(localDeviceName);
}

NlErrCode NearlinkBaseHost::SetLocalName(const std::string &name)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsSleAvailableToCaller(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->SetLocalName(name);
}

NlErrCode NearlinkBaseHost::GetLocalAddress(std::string &localDeviceAddres) const
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsSleAvailableToCaller(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");

    return proxy->GetLocalAddress(localDeviceAddres);
}

NlErrCode NearlinkBaseHost::GetPairedDevices(int transport, std::vector<NearlinkBaseRemoteDevice> &pairedDevices) const
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    std::vector<NearlinkRawAddress> pairedAddr;
    NlErrCode ret = proxy->GetPairedDevices(pairedAddr);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, ret, "get paired device failed, ret=%{public}d", ret);

    for (auto it = pairedAddr.begin(); it != pairedAddr.end(); it++) {
        NearlinkBaseRemoteDevice device((*it).GetAddress(), transport);
        pairedDevices.emplace_back(device);
    }
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::SetConnectionMode(int32_t connectionMode, int32_t duration)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    NL_CHECK_RETURN_RET(connectionMode >= static_cast<int>(SLEConnectionMode::CONNECTION_MODE_UNCONNECTABLE) &&
                        connectionMode <= static_cast<int>(SLEConnectionMode::CONNECTION_MODE_CONNECTABLE),
                        NL_ERR_INVALID_PARAM, "connection mode is invalid");
    NL_CHECK_RETURN_RET(duration >= 0, NL_ERR_INVALID_PARAM, "duration is invalid");
    return proxy->SetConnectionMode(connectionMode, duration);
}

NlErrCode NearlinkBaseHost::RemovePair(const NearlinkBaseRemoteDevice &device)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(device.IsValidNearlinkRemoteDevice(), NL_ERR_INVALID_STATE, "Invalid remote device.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");

    sptr<NearlinkRawAddress> rawAddr = new (std::nothrow) NearlinkRawAddress(device.GetDeviceAddr());
    NL_CHECK_RETURN_RET(rawAddr, NL_ERR_INVALID_STATE, "rawAddr is nullptr");

    return proxy->RemovePair(rawAddr);
}

NlErrCode NearlinkBaseHost::RemoveAllPairs()
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->RemoveAllPairs();
}

NlErrCode NearlinkBaseHost::GetLinkRole(const NearlinkBaseRemoteDevice &device, uint8_t &role) const
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(device.IsValidNearlinkRemoteDevice(), NL_ERR_INVALID_PARAM, "Invalid remote device");
    NL_CHECK_RETURN_RET(IsSleAvailableToCaller(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->GetLinkRole(device.GetTransportType(), device.GetDeviceAddr(), role);
}

NlErrCode NearlinkBaseHost::RegisterRemoteDeviceObserver(std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl, NL_ERR_IMPL_ERROR, "pimpl is nullptr");
    pimpl->remoteObserverList.Insert(observer);
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::DeregisterRemoteDeviceObserver(std::shared_ptr<NearlinkBaseRemoteDeviceObserver> observer)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl, NL_ERR_IMPL_ERROR, "pimpl is nullptr");
    pimpl->remoteObserverList.Erase(observer);
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::RegisterBatteryObserver(std::shared_ptr<NearlinkBaseRemoteDeviceBatteryObserver> observer)
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");

    NL_CHECK_RETURN_RET(IsBasSupported(), NL_ERR_FEATURE_NOT_SUPPORT, "Battery service is not supported.");
    NL_CHECK_RETURN_RET(pimpl, NL_ERR_IMPL_ERROR, "pimpl is nullptr");
    pimpl->remoteBatteryObserverList.Insert(observer);
    
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::DeregisterBatteryObserver(std::shared_ptr<NearlinkBaseRemoteDeviceBatteryObserver> observer)
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsBasSupported(), NL_ERR_FEATURE_NOT_SUPPORT, "Battery service is not supported.");
    NL_CHECK_RETURN_RET(pimpl, NL_ERR_IMPL_ERROR, "pimpl is nullptr");
    pimpl->remoteBatteryObserverList.Erase(observer);
    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::RegisterRssiObserver(std::shared_ptr<NearlinkBaseRemoteDeviceRssiObserver> observer)
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl, NL_ERR_IMPL_ERROR, "pimpl is nullptr");
    pimpl->rssiObserverList.Insert(observer);

    return NL_NO_ERROR;
}

NlErrCode NearlinkBaseHost::DeregisterRssiObserver(std::shared_ptr<NearlinkBaseRemoteDeviceRssiObserver> observer)
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(pimpl, NL_ERR_IMPL_ERROR, "pimpl is nullptr");
    pimpl->rssiObserverList.Erase(observer);
    return NL_NO_ERROR;
}

void NearlinkBaseHost::LoadSystemAbilitySuccess(const sptr<IRemoteObject> &remoteObject)
{
    NL_CHECK_RETURN(pimpl, "pimpl is nullptr");
    pimpl->LoadSystemAbilitySuccess(remoteObject);
}

void NearlinkBaseHost::LoadSystemAbilityFail()
{
    NL_CHECK_RETURN(pimpl, "pimpl is nullptr");
    pimpl->LoadSystemAbilityFail();
}

NlErrCode NearlinkBaseHost::ConnectAllowedProfiles(const std::string &remoteAddr) const
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    NL_CHECK_RETURN_RET(IsValidAddress(remoteAddr), NL_ERR_INTERNAL_ERROR, "Invalid sle remote device addr");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->ConnectAllowedProfiles(remoteAddr);
}

NlErrCode NearlinkBaseHost::DisconnectAllowedProfiles(const std::string &remoteAddr) const
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    NL_CHECK_RETURN_RET(IsValidAddress(remoteAddr), NL_ERR_INTERNAL_ERROR, "Invalid sle remote device addr");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->DisconnectAllowedProfiles(remoteAddr);
}

NlErrCode NearlinkBaseHost::EnableAutoConnect(const std::string &remoteAddr) const
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    NL_CHECK_RETURN_RET(IsValidAddress(remoteAddr), NL_ERR_INVALID_ADDRESS, "Invalid sle remote device addr");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->EnableAutoConnect(remoteAddr);
}

NlErrCode NearlinkBaseHost::DisableAutoConnect(const std::string &remoteAddr) const
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    NL_CHECK_RETURN_RET(IsValidAddress(remoteAddr), NL_ERR_INVALID_ADDRESS, "Invalid sle remote device addr");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->DisableAutoConnect(remoteAddr);
}

NlErrCode NearlinkBaseHost::NearlinkFactoryReset()
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    if (!NearlinkBaseHost::GetInstance().IsSleEnabled() && !IsSleHalfDisabled()) {
        NL_CHECK_RETURN_RET(pimpl && pimpl->LoadNearlinkHostService(LOAD_NEARLINK_SA_SYNC_TIMEOUT_MS),
            NL_ERR_INTERNAL_ERROR, "pimpl is null or load nearlink service failed.");
    }
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->FactoryReset();
}

NlErrCode NearlinkBaseHost::SetFreqHopping(const std::vector<uint8_t> &freq)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    if (freq.size() != SLE_FREQ_HOPPING_LEN) {
        HILOGE("Param_Freq len is invalid!");
        return NL_ERR_INVALID_PARAM;
    }
    NL_CHECK_RETURN_RET(IsSleAvailableToCaller(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->SetFreqHopping(freq);
}

NlErrCode NearlinkBaseHost::UpdateSleVirtualDevice(int32_t cmd, const std::string &address)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    NL_CHECK_RETURN_RET(IsValidAddress(address), NL_ERR_INTERNAL_ERROR, "Invalid sle virtual device");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->UpdateSleVirtualDevice(cmd, address);
}

NlErrCode NearlinkBaseHost::UpdateRefusePolicy(const int32_t protocolType, const int32_t pid, const int64_t refuseTime)
{
    NlErrCode result = NL_ERR_API_NOT_SUPPORT;
#ifdef NEARLINK_KIA_ENABLE
    HILOGI("enter, protocolType:%{public}d, pid:%{public}d, refuseTime:%{public}ld", protocolType, pid, refuseTime);
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    result = proxy->UpdateRefusePolicy(protocolType, pid, refuseTime);
#endif
    return result;
}

NlErrCode NearlinkBaseHost::CheckPermissionForNapi(const std::string &permission, bool &isGranted)
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->CheckPermissionForNapi(permission, isGranted);
}

NlErrCode NearlinkBaseHost::GetSleAddrByBtAddr(const std::string &btAddr, std::string &sleAddr)
{
	NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsValidAddress(btAddr), NL_ERR_INTERNAL_ERROR, "Invalid bt remote device");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    NlErrCode ret = proxy->GetSleAddrByBtAddr(btAddr, sleAddr);
    HILOGD("btAddr=%{public}s, sleAddr=%{public}s", GetEncryptAddr(btAddr).c_str(), GetEncryptAddr(sleAddr).c_str());
    return ret;
}

NlErrCode NearlinkBaseHost::GetBtAddrBySleAddr(const std::string &sleAddr, std::string &btAddr)
{
	NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(IsValidAddress(sleAddr), NL_ERR_INTERNAL_ERROR, "Invalid sle remote device");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    NlErrCode ret = proxy->GetBtAddrBySleAddr(sleAddr, btAddr);
    HILOGD("btAddr=%{public}s, sleAddr=%{public}s", GetEncryptAddr(btAddr).c_str(), GetEncryptAddr(sleAddr).c_str());
    return ret;
}

NlErrCode NearlinkBaseHost::SetBtAddrBySleAddr(const std::string &sleAddr, const std::string &btAddr)
{
    HILOGD("btAddr=%{public}s, sleAddr=%{public}s", GetEncryptAddr(btAddr).c_str(), GetEncryptAddr(sleAddr).c_str());
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), NL_ERR_API_NOT_SUPPORT, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), NL_ERR_SLE_OFF, "nearlink is off.");
    NL_CHECK_RETURN_RET(IsValidAddress(sleAddr), NL_ERR_INTERNAL_ERROR, "Invalid sle remote device");
    NL_CHECK_RETURN_RET(IsValidAddress(btAddr), NL_ERR_INTERNAL_ERROR, "Invalid bt remote device");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, NL_ERR_UNAVAILABLE_PROXY, "proxy is nullptr");
    return proxy->SetBtAddrBySleAddr(sleAddr, btAddr);
}

bool NearlinkBaseHost::IsNearlinkSupportFrame4() const
{
    HILOGD("enter");
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), false, "nearlink is not support.");
    return OHOS::system::GetBoolParameter("const.nearlink.support_frame4", false);
}

bool NearlinkBaseHost::IsFeatureSupported(SleFeatureSupported feature)
{
    HILOGD("enter");
    if (feature == SleFeatureSupported::SLE_RADIO_FRAME_TYPE_4) {
        return IsNearlinkSupportFrame4();
    }
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), false, "nearlink is not support.");
    NL_CHECK_RETURN_RET(NearlinkBaseHost::GetInstance().IsSleEnabled(), false, "nearlink is off.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, false, "proxy is nullptr");
    bool isSupported = false;
    NlErrCode ret = proxy->IsFeatureSupported(static_cast<int32_t>(feature), isSupported);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, false, "get isFeatureSupported failed, error code: %{public}d", ret);
    return isSupported;
}

bool NearlinkBaseHost::IsConnectionExist()
{
    NL_CHECK_RETURN_RET(IsNearlinkSupport(), false, "nearlink is not support.");
    sptr<INearlinkHost> proxy = GetProxy<INearlinkHost>(NEARLINK_HOST);
    NL_CHECK_RETURN_RET(proxy, false, "proxy is nullptr");
    bool isConnectionExist = true;
    NlErrCode ret = proxy->IsConnectionExist(isConnectionExist);
    NL_CHECK_RETURN_RET(ret == NL_NO_ERROR, true, "get isConnectionExist failed, error code: %{public}d", ret);
    return isConnectionExist;
}

bool NearlinkBaseHost::IsBasSupported()
{
#ifdef NEARLINK_BAS_ENABLE
    return IsNearlinkSupport();
#endif
    return false;
}
} // namespace Nearlink
} // namespace OHOS
