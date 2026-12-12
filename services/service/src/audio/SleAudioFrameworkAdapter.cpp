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
#include "SleAudioFrameworkAdapter.h"

#include <cctype>
#include <chrono>
#include <set>
#include "audio_stream_client_policy.h"
#include "McpServerServiceManager.h"
#include "McpServerService.h"
#include "McpDefines.h"
#include "ThreadUtil.h"
#include "nearlink_dft_ue.h"
#include "nearlink_utils.h"
#include "SleRemoteDeviceAdapter.h"
#include "SleInterfaceProfileManager.h"
#include "ASCDefines.h"
#include "ASCMessage.h"
#include "SleUtils.h"

namespace OHOS {
namespace Nearlink {

namespace {
    constexpr int32_t SUCCESS = 0;
    constexpr int32_t MAX_STRING_LEN = 255;
}

void SleAudioFrameworkAdapter::RegisterAudioFrameworkAdapterListener()
{
    DoInAudioFwAdapterThread([this]() {
        this->RegisterOutputPipeChangeListener();
        this->RegisterRendererDataTransferListener();
    });
}

void SleAudioFrameworkAdapter::UnregisterAudioFrameworkAdapterListener()
{
    DoInAudioFwAdapterThread([this]() {
        this->UnregisterOutputPipeChangeListener();
        this->UnregisterRendererDataTransferListener();
        this->StopAllEmptyMuteScMcpPauseTimers();
    });
}

const std::vector<RouteFlagInfo> &SleAudioFrameworkAdapter::GetRouteFlagList() const
{
    return routeFlagList_;
}

void SleAudioFrameworkAdapter::AddMemberRouteFlagList(const RouteFlagInfo &newInfo)
{
    routeFlagList_.push_back(newInfo);
}

void SleAudioFrameworkAdapter::RemoveMemberRouteFlagList(const uint32_t &flag)
{
    routeFlagList_.erase(std::remove_if(routeFlagList_.begin(), routeFlagList_.end(),
                                        [flag](const RouteFlagInfo &item) { return item.routeFlag == flag; }),
                         routeFlagList_.end());
}

void SleAudioFrameworkAdapter::RemoveVanishedPipeMembers(const std::set<uint32_t> &presentFlags)
{
    routeFlagList_.erase(std::remove_if(routeFlagList_.begin(), routeFlagList_.end(),
        [&presentFlags](const RouteFlagInfo &item) {
            return presentFlags.find(item.routeFlag) == presentFlags.end();
        }),
        routeFlagList_.end());
}

std::string SleAudioFrameworkAdapter::GetBundleName(uint32_t streamId)
{
    for (const auto &it : GetRouteFlagList()) {
        if (it.streamId == streamId) {
            return it.bundleName;
        }
    }
    return "";
}

void SleAudioFrameworkAdapter::SetStreamMuted(uint32_t streamId, StreamMuteType type, bool muted)
{
    for (auto &it : routeFlagList_) {
        if (it.streamId == streamId) {
            if (type == StreamMuteType::DATA) {
                it.dataMuted = muted;
            } else {
                it.volumeMuted = muted;
            }
            return;
        }
    }
    HILOGD("[SleAudioFrameworkAdapter] streamId:%{public}d not in routeFlagList", streamId);
}

void SleAudioFrameworkAdapter::ClearRouteFlagList()
{
    HILOGD("[SleAudioFrameworkAdapter] enter");
    routeFlagList_.clear();
    routeFlagList_.shrink_to_fit();
}

/* 音频框架在应用release场景会回调通知,rendererStreams里面的数量会减一 */
void SleAudioFrameworkAdapter::UpdateRouteFlagList(
    uint32_t flag, const std::map<uint32_t, AudioStandard::RendererStreamInfo> &rendererStreams)
{
    HILOGD("[SleAudioFrameworkAdapter] enter");
    std::string bundleName = "";
    // 获取旧流列表中的muted
    std::vector<RouteFlagInfo> mutedSnapshot = routeFlagList_;
    RemoveMemberRouteFlagList(flag);
    // 遍历新增插入,所有pipe中的流加起来最多256条
    for (const auto &rendererStream : rendererStreams) {
        auto info = rendererStream.second;
        HILOGD("[SleAudioFrameworkAdapter] state=%{public}d, usage=%{public}d, streamId=%{public}d,"
            " silentMode_=%{public}d", info.state_, info.usage_, info.streamId_, info.silentMode_);
        if (GetRouteFlagList().size() > MAX_ROUTE_FLAG_LIST_SIZE) {
            HILOGE("[SleAudioFrameworkAdapter] err size up to limit");
            return;
        }
        bundleName = info.bundleName_;
        if (bundleName.length() > MAX_STRING_LEN) {
            bundleName = "";
        }
        bool dataMuted = false;
        bool volumeMuted = false;
        for (const auto &snap : mutedSnapshot) {
            if (snap.streamId == info.streamId_) {
                dataMuted = snap.dataMuted;
                volumeMuted = snap.volumeMuted;
                break;
            }
        }
        RouteFlagInfo newInfo = {
            .routeFlag = flag,
            .streamId = info.streamId_,
            .streamUsage = info.usage_,
            .status = info.state_,
            .bundleName = bundleName,
            .silentMode = info.silentMode_,
            .dataMuted = dataMuted,
            .volumeMuted = volumeMuted,
        };
        AddMemberRouteFlagList(newInfo);
    }
}

bool SleAudioFrameworkAdapter::isCallStreamType(uint32_t streamUsage)
{
    switch (streamUsage) {
        case OHOS::AudioStandard::STREAM_USAGE_VOICE_RINGTONE:
        case OHOS::AudioStandard::STREAM_USAGE_VOICE_ASSISTANT:
        case OHOS::AudioStandard::STREAM_USAGE_RINGTONE:
        case OHOS::AudioStandard::STREAM_USAGE_VOICE_MODEM_COMMUNICATION:
        case OHOS::AudioStandard::STREAM_USAGE_VOICE_CALL_ASSISTANT:
        case OHOS::AudioStandard::STREAM_USAGE_VOICE_COMMUNICATION:
        case OHOS::AudioStandard::STREAM_USAGE_VIDEO_COMMUNICATION:
            return true;
        default:
            break;
    }
    return false;
}

bool SleAudioFrameworkAdapter::IsBtOut()
{
    AudioStandard::DeviceType deviceType =
        AudioStandard::AudioDevicesClientManager::GetInstance().GetActiveOutputDevice();
    switch (deviceType) {
        case OHOS::AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_SCO:
        case OHOS::AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_A2DP:
        case OHOS::AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_A2DP_IN:
            return true;
        default:
            break;
    }
    return false;
}

bool SleAudioFrameworkAdapter::IsMusicActive()
{
    return OHOS::AudioStandard::AudioVolumeClientManager::GetInstance().IsStreamActive(
        OHOS::AudioStandard::AudioStreamType::STREAM_MUSIC);
}

bool SleAudioFrameworkAdapter::IsVoiceCallActive()
{
    return OHOS::AudioStandard::AudioVolumeClientManager::GetInstance().IsStreamActive(
        OHOS::AudioStandard::AudioStreamType::STREAM_VOICE_CALL) ||
        OHOS::AudioStandard::AudioVolumeClientManager::GetInstance().IsStreamActive(
            OHOS::AudioStandard::AudioStreamType::STREAM_VOICE_ASSISTANT);
}

bool SleAudioFrameworkAdapter::IsAudioServiceActivate()
{
    return IsMusicActive() || IsVoiceCallActive();
}

bool SleAudioFrameworkAdapter::IsNearlinkOut()
{
    OHOS::AudioStandard::DeviceType deviceType =
        OHOS::AudioStandard::AudioDevicesClientManager::GetInstance().GetActiveOutputDevice();
    return deviceType == OHOS::AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK;
}

void SleAudioFrameworkAdapter::JudgeEmptyStreamByRendererState(const RawAddress &device)
{
    HILOGD("[SleAudioFrameworkAdapter] enter");
    // 启动定时器要求 1.没有通话流, 2.没有流是running, 3.存在流stop或者pause的状态
    bool isStart = false;
    uint32_t streamId = 0;
    for (const auto &it : GetRouteFlagList()) {
        HILOGD("[SleAudioFrameworkAdapter] rendererState=%{public}d, streamUsage=%{public}d, streamId=%{public}d",
               it.status, it.streamUsage, it.streamId);
        if (isCallStreamType(it.streamUsage)) {
            StopAllEmptyMuteScMcpPauseTimers();
            return;
        }
        if (it.status == AudioStandard::RendererState::RENDERER_RUNNING) {
            StopAllEmptyMuteScMcpPauseTimers();
            return;
        }
        if (it.status == AudioStandard::RendererState::RENDERER_STOPPED ||
            it.status == AudioStandard::RendererState::RENDERER_PAUSED) {
            isStart = true;
            streamId = it.streamId;
        }
    }
    StartEmptyMuteScMcpPauseTimer(device, isStart, streamId, MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
}

bool SleAudioFrameworkAdapter::IsSlePipe(AudioStandard::HdiAdapterType adapterType)
{
    if (adapterType == AudioStandard::HDI_ADAPTER_TYPE_SLE || adapterType == AudioStandard::HDI_ADAPTER_TYPE_PRIMARY) {
        return true;
    }
    return false;
}

/* changeType注释: stream-pipe里流状态变化, device-pipe的设备变化，status-pipe自己的状态变化 */
void SleAudioFrameworkAdapter::SleAudioOutputPipeListener::OnOutputPipeChange(
    const AudioStandard::AudioPipeChangeType changeType,
    const std::shared_ptr<AudioStandard::AudioOutputPipeInfo> &changedPipeInfo)
{
    HILOGD("[SleAudioFrameworkAdapter] enter");
    DoInAudioFwAdapterThread([changeType, changedPipeInfo]() {
        SleAudioFrameworkAdapter::GetInstance().HandleAudioPipeStatusChangeInner(changeType, changedPipeInfo);
    });
}

void SleAudioFrameworkAdapter::HandleAudioPipeStatusChangeInner(const AudioStandard::AudioPipeChangeType changeType,
    const std::shared_ptr<AudioStandard::AudioOutputPipeInfo> &changedPipeInfo)
{
    NL_CHECK_RETURN(changedPipeInfo != nullptr, "[SleAudioFrameworkAdapter] changedPipeInfo is null!");
    ASCService *ascService = ASCService::GetService();
    NL_CHECK_RETURN(ascService != nullptr, "[SleAudioFrameworkAdapter] Get ascService error!");
    RawAddress device = ascService->GetActiveSinkDevice();
    NL_CHECK_RETURN(IsValidAddress(device.GetAddress()), "[SleAudioFrameworkAdapter] Invalid Address!");
    if (!SleRemoteDeviceAdapter::GetInstance()->IsVendorDevice(device)) {
        HILOGD("[SleAudioFrameworkAdapter] not VendorDevice device");
        return;
    }

    AudioStandard::HdiAdapterType adapterType = changedPipeInfo->GetAdapter();
    AudioStandard::AudioPipeStatus pipeStatus = changedPipeInfo->GetStatus();
    uint32_t routeFlag = changedPipeInfo->GetRouteFlag();
    auto rendererStreams = changedPipeInfo->GetStreams();

    if (!IsSlePipe(adapterType)) {
        HILOGD("[SleAudioFrameworkAdapter] not sle device");
        return;
    }

    if (changeType == AudioStandard::PIPE_CHANGE_TYPE_PIPE_STATUS &&
        pipeStatus == AudioStandard::PIPE_STATUS_CLOSE) {
        RemoveMemberRouteFlagList(routeFlag);
        NotifyMcpRendererStateChange();
        return;
    }
    UpdateRouteFlagList(routeFlag, rendererStreams);
    NotifyMcpRendererStateChange();
    JudgeEmptyStreamByRendererState(device);
}

void SleAudioFrameworkAdapter::NotifyMcpRendererStateChange()
{
    HILOGD("[SleAudioFrameworkAdapter] enter");
    /* 仅通知用户可感知的流 */
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> audioRendererChangeInfos;
    for (const auto &it : GetRouteFlagList()) {
        /* 静音维度流（特殊静音流/普通静音流）不感知，不参与MCP播放判定 */
        if (it.silentMode || it.dataMuted || it.volumeMuted) {
            HILOGI("[SleAudioFrameworkAdapter] streamId:%{public}d silentMode:%{public}d dataMuted:%{public}d,"
                " volumeMuted:%{public}d, skip notify", it.streamId, it.silentMode, it.dataMuted, it.volumeMuted);
            continue;
        }
        auto changeInfo = std::make_shared<AudioStandard::AudioRendererChangeInfo>();
        changeInfo->sessionId = it.streamId;
        changeInfo->rendererState = it.status;
        changeInfo->rendererInfo.streamUsage = static_cast<AudioStandard::StreamUsage>(it.streamUsage);
        audioRendererChangeInfos.push_back(changeInfo);
    }
    if (audioRendererChangeInfos.empty() && !GetRouteFlagList().empty()) {
        HILOGI("[SleAudioFrameworkAdapter] all streams muted, skip notify");
        return;
    }
    McpServerService *mcpService = McpServerService::GetService();
    NL_CHECK_RETURN(mcpService != nullptr, "[SleAudioFrameworkAdapter] mcpService is null!");
    mcpService->GetMediaLoader()->OnRendererStateChange(audioRendererChangeInfos);
}

SleAudioFrameworkAdapter &SleAudioFrameworkAdapter::GetInstance()
{
    static SleAudioFrameworkAdapter instance;
    return instance;
}

void SleAudioFrameworkAdapter::GetCurrentOutputPipeInfos()
{
    HILOGI("[SleAudioFrameworkAdapter] enter");
    DoInAudioFwAdapterThread([this]() {
        GetCurrentOutputPipeInfosInner();
    });
}

void SleAudioFrameworkAdapter::GetCurrentOutputPipeInfosInner()
{
    std::vector<std::shared_ptr<AudioOutputPipeInfo>> outputPipeInfos;
    auto ptr = DelayedSingleton<AudioStandard::AudioEngineClientManager>::GetInstance();
    NL_CHECK_RETURN(ptr != nullptr, "[SleAudioFrameworkAdapter] Get ptr nullptr!");
    ptr->GetCurrentOutputPipeChangeInfos(outputPipeInfos);
    for (const auto& pipeInfo : outputPipeInfos) {
        NL_CHECK_RETURN(pipeInfo != nullptr, "[SleAudioFrameworkAdapter] Get pipeInfo nullptr!");
        AudioStandard::HdiAdapterType adapterType = pipeInfo->GetAdapter();

        if (!IsSlePipe(adapterType)) {
            HILOGD("[SleAudioFrameworkAdapter] not sle device");
            continue;
        }
        uint32_t routeFlag = pipeInfo->GetRouteFlag();
        auto rendererStreams = pipeInfo->GetStreams();
        UpdateRouteFlagList(routeFlag, rendererStreams);
    }
}

// 地址归一化：去分隔符并转小写，消除两侧地址格式差异
static std::string NormalizeAddress(const std::string &addr)
{
    std::string out;
    out.reserve(addr.size());
    for (char c : addr) {
        if (c == ':' || c == '-') {
            continue;
        }
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

// 判断renderer的输出设备是否为目标星闪设备
static bool IsRendererOnDevice(const AudioStandard::AudioRendererChangeInfo &info,
    const std::string &normalizedDevAddr)
{
    // C++成员为outputDeviceInfo（单个AudioDeviceDescriptor，napi层映射为JS的deviceDescriptors）
    const AudioStandard::AudioDeviceDescriptor &device = info.outputDeviceInfo;
    if (device.deviceType_ != AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK) {
        return false;
    }
    return NormalizeAddress(device.macAddress_) == normalizedDevAddr;
}

// 本设备活跃流计数，仅用于诊断日志；流数可能多于去重后的 uid 数
struct TargetStreamStats {
    uint32_t activeCount = 0;
    uint32_t splitCount = 0;
};

// 从音频框架快照中提取指定星闪设备的播放信息（纯逻辑，便于单测直调）。
// 仅统计输出到该设备的活跃流(RUNNING/PAUSED)，排除STOPPED/RELEASED的陈旧renderer；
// 返回值表示本设备是否存在带音频框架分流标记(outputDeviceInfo.isSplitDevice_)的活跃流
static bool CollectDevicePlaybackInfo(
    const std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> &rendererInfos,
    const std::string &normalizedDevAddr, SleDevicePlaybackInfo &info, TargetStreamStats *stats = nullptr)
{
    std::set<int32_t> playingSet;
    std::set<int32_t> activeSet;
    uint32_t targetActiveCount = 0;
    uint32_t targetSplitCount = 0;
    bool isThisDeviceActive = false;
    bool isThisDeviceSplit = false;
    for (const auto &stream : rendererInfos) {
        if (stream == nullptr) {
            continue;
        }
        // 暂停中的分流流：佩戴恢复时用于旁路全局音乐活跃判断（对齐蓝牙 IsPausedSplitMediaOnDevice）
        if (stream->rendererState == AudioStandard::RendererState::RENDERER_PAUSED &&
            stream->outputDeviceInfo.isSplitDevice_ && IsRendererOnDevice(*stream, normalizedDevAddr)) {
            info.hasPausedSplitStream = true;
        }
        if (stream->clientUID < 0) {
            continue;
        }
        // 排除STOPPED/RELEASED，避免已停但未释放的陈旧renderer造成误判
        if (stream->rendererState != AudioStandard::RendererState::RENDERER_RUNNING &&
            stream->rendererState != AudioStandard::RendererState::RENDERER_PAUSED) {
            continue;
        }
        if (!IsRendererOnDevice(*stream, normalizedDevAddr)) {
            continue;
        }
        isThisDeviceActive = true;
        ++targetActiveCount;
        if (stream->outputDeviceInfo.isSplitDevice_) {
            ++targetSplitCount;
        }
        isThisDeviceSplit = isThisDeviceSplit || stream->outputDeviceInfo.isSplitDevice_;
        // 逐流明细只在 DEBUG 打开时输出，避免媒体键主链刷 INFO 日志
        HILOGD("[SleAudioFrameworkAdapter] target stream uid=%{public}d state=%{public}d split=%{public}d",
            stream->clientUID, static_cast<int32_t>(stream->rendererState),
            stream->outputDeviceInfo.isSplitDevice_ ? 1 : 0);
        activeSet.insert(stream->clientUID);
        if (stream->rendererState == AudioStandard::RendererState::RENDERER_RUNNING) {
            playingSet.insert(stream->clientUID);
        }
    }
    info.playingUids.assign(playingSet.begin(), playingSet.end());
    info.activeUids.assign(activeSet.begin(), activeSet.end());
    info.isSplitCastMode = isThisDeviceActive && isThisDeviceSplit;
    if (stats != nullptr) {
        stats->activeCount = targetActiveCount;
        stats->splitCount = targetSplitCount;
    }
    return isThisDeviceSplit;
}

// 分流判定：查询指定星闪设备的播放快照。
// 分流态 = 本设备有活跃流(RUNNING/PAUSED) 且 该流带音频框架下发的分流标记
// outputDeviceInfo.isSplitDevice_，由音频框架在分流路由上打标。
// 该标记的 IPC 序列化仅对蓝牙/系统权限调用方放行；本服务为 native SA，
// VerifySystemPermission 返回 true，可正常读取。
// 返回false仅表示音频框架查询失败；"查询成功但无活跃流"返回true+空列表
bool SleAudioFrameworkAdapter::GetDevicePlaybackInfo(const RawAddress &device, SleDevicePlaybackInfo &info)
{
    info = SleDevicePlaybackInfo{};
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> rendererInfos;
    auto queryStart = std::chrono::steady_clock::now();
    int32_t ret = AudioStandard::AudioStreamPolicyClient::GetInstance().GetCurrentRendererChangeInfos(rendererInfos);
    auto queryCostMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - queryStart).count();
    if (ret != SUCCESS) {
        HILOGW("[SleAudioFrameworkAdapter] GetCurrentRendererChangeInfos fail(%{public}d) cost=%{public}lldms",
            ret, static_cast<long long>(queryCostMs));
        return false;
    }
    TargetStreamStats stats;
    bool isSplitMarker = CollectDevicePlaybackInfo(rendererInfos, NormalizeAddress(device.GetAddress()), info, &stats);
    HILOGI("[SleAudioFrameworkAdapter] split=%{public}d splitMarker=%{public}d "
        "playing=%{public}zu active=%{public}zu targetStreams=%{public}u "
        "targetSplitStreams=%{public}u cost=%{public}lldms",
        info.isSplitCastMode ? 1 : 0, isSplitMarker ? 1 : 0, info.playingUids.size(), info.activeUids.size(),
        stats.activeCount, stats.splitCount, static_cast<long long>(queryCostMs));
    if (queryCostMs >= 20) {
        HILOGW("[SleAudioFrameworkAdapter] GetCurrentRendererChangeInfos slow, "
            "cost=%{public}lldms streams=%{public}zu", static_cast<long long>(queryCostMs), rendererInfos.size());
    }
    return true;
}

void SleAudioFrameworkAdapter::RegisterOutputPipeChangeListener()
{
    if (audioOutputPipeCallback_ != nullptr) {
        HILOGI("[SleAudioFrameworkAdapter] output pipe listener already registered, skip");
        return;
    }
    audioOutputPipeCallback_ = std::make_shared<SleAudioOutputPipeListener>();
    auto ptr = DelayedSingleton<AudioStandard::AudioEngineClientManager>::GetInstance();
    NL_CHECK_RETURN(ptr != nullptr, "[SleAudioFrameworkAdapter] Get ptr nullptr!");
    auto ret = ptr->RegisterOutputPipeChangeCallback(audioOutputPipeCallback_);
    if (ret != SUCCESS) {
        HILOGW("[SleAudioFrameworkAdapter] RegisterOutputPipeChangeCallback failed ret=%{public}d", ret);
        audioOutputPipeCallback_ = nullptr;
        return;
    }
    GetCurrentOutputPipeInfosInner();
    /* 注册后主动补报一次当前流状态 */
    NotifyMcpRendererStateChange();
    HILOGI("[SleAudioFrameworkAdapter] RegisterOutputPipeChangeListener ret=%{public}d", ret);
}

void SleAudioFrameworkAdapter::UnregisterOutputPipeChangeListener()
{
    if (!audioOutputPipeCallback_) {
        HILOGW("[SleAudioFrameworkAdapter] audioOutputPipeCallback_ is null, nothing to unregister");
        return;
    }
    auto ptr = DelayedSingleton<AudioStandard::AudioEngineClientManager>::GetInstance();
    NL_CHECK_RETURN(ptr != nullptr, "[SleAudioFrameworkAdapter] Get ptr nullptr!");
    auto ret = ptr->UnregisterOutputPipeChangeCallback(audioOutputPipeCallback_);
    audioOutputPipeCallback_ = nullptr;
    HILOGI("[SleAudioFrameworkAdapter] UnregisterOutputPipeChangeListener ret=%{public}d", ret);
}

void SleAudioFrameworkAdapter::JudgeDataMuteStreamByRendererState(
    const RawAddress &device, const uint32_t streamId, bool isStart)
{
    HILOGD("[SleAudioFrameworkAdapter] enter");
    if (!isStart) {
        StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
        McpServerService *mcpService = McpServerService::GetService();
        NL_CHECK_RETURN(mcpService != nullptr, "[SleAudioFrameworkAdapter] mcpService is null!");
        std::string appName = GetBundleName(streamId);
        NearlinkDftUe::GetInstance().WriteAudioMuteStreamUe(device, MUTE_STREAM, DATA_MUTE_RESUME,
            MCP_PLAYBACK_PAUSE_DEBOUNCE_TIMEOUT, appName);
        HILOGI("[SleAudioFrameworkAdapter] MCP_PLAYBACK_STATE_PLAY");
        mcpService->GetMediaLoader()->RendererStreamStateChange(MCP_PLAYBACK_STATE_PLAY);
        return;
    }
    /* silentMode为true的流是应用主动静音，上报比mute快，优先级高于mute */
    bool isSilentMode = false;
    for (const auto &it : GetRouteFlagList()) {
        if (isCallStreamType(it.streamUsage)) {
            StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
            return;
        }
        if (it.streamId == streamId && it.silentMode) {
            isSilentMode = true;
            continue;
        }
        /* 匹配静音流的streamid */
        if (it.streamId == streamId) {
            continue;
        }
        /* 跳过已记录的静音流 */
        if (it.silentMode || it.dataMuted || it.volumeMuted) {
            continue;
        }
        if (it.status == AudioStandard::RendererState::RENDERER_RUNNING) {
            isStart = false;
            return;
        }
    }
    if (isSilentMode) {
        HILOGI("[SleAudioFrameworkAdapter] streamId:%{public}d silentMode, not pause", streamId);
        return;
    }
    StartEmptyMuteScMcpPauseTimer(device, isStart, streamId, MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
}

void SleAudioFrameworkAdapter::HandleDataTransferStateInner(
    const AudioStandard::AudioRendererDataTransferStateChangeInfo &info)
{
    /* 数据静音记忆：静音上报置位、恢复上报清除，跨管道重建保留，与音量静音维度互不覆盖 */
    if (info.stateChangeType == AudioStandard::DataTransferStateChangeType::DATA_TRANS_STOP) {
        SetStreamMuted(info.sessionId, StreamMuteType::DATA, true);
    } else if (info.stateChangeType == AudioStandard::DataTransferStateChangeType::DATA_TRANS_RESUME) {
        SetStreamMuted(info.sessionId, StreamMuteType::DATA, false);
    }
    ASCService *ascService = ASCService::GetService();
    NL_CHECK_RETURN(ascService != nullptr, "[SleAudioFrameworkAdapter] Get ascService error!");
    RawAddress device = ascService->GetActiveSinkDevice();
    NL_CHECK_RETURN(IsValidAddress(device.GetAddress()), "[SleAudioFrameworkAdapter] Invalid Address!");
    if (!SleRemoteDeviceAdapter::GetInstance()->IsVendorDevice(device)) {
        HILOGD("[SleAudioFrameworkAdapter] not VendorDevice device");
        return;
    }
    /* audioMode: 0播放，1录音 */
    NL_CHECK_RETURN((info.audioMode != AudioStandard::AUDIO_MODE_RECORD), "[SleAudioFrameworkAdapter] record!");
    AudioStandard::DataTransferStateChangeType rendererState = info.stateChangeType;
    switch (rendererState) {
        case AudioStandard::DataTransferStateChangeType::AUDIO_STREAM_START:
        case AudioStandard::DataTransferStateChangeType::AUDIO_STREAM_STOP:
        case AudioStandard::DataTransferStateChangeType::AUDIO_STREAM_PAUSE:
            break;
        // 静音流恢复正常
        case AudioStandard::DataTransferStateChangeType::DATA_TRANS_RESUME:
            HILOGI("[SleAudioFrameworkAdapter] DATA_TRANS_RESUME");
            JudgeDataMuteStreamByRendererState(device, info.sessionId, false);
            break;
        // 静音流触发
        case AudioStandard::DataTransferStateChangeType::DATA_TRANS_STOP:
            HILOGI("[SleAudioFrameworkAdapter] DATA_TRANS_STOP");
            JudgeDataMuteStreamByRendererState(device, info.sessionId, true);
            break;
        default:
            return;
    }
}

/* 数据为0的静音流回调 */
void SleAudioFrameworkAdapter::SleAudioRendererDataTransferListener::OnDataTransferStateChange(
    const AudioStandard::AudioRendererDataTransferStateChangeInfo &info)
{
    HILOGI("[SleAudioFrameworkAdapter] enter");
    DoInAudioFwAdapterThread([info]() {
        SleAudioFrameworkAdapter::GetInstance().HandleDataTransferStateInner(info);
    });
}

void SleAudioFrameworkAdapter::JudgeVolumeMuteStreamByRendererState(
    const RawAddress &device, const uint32_t streamId, bool isStart)
{
    HILOGI("[SleAudioFrameworkAdapter] streamId:%{public}d isStart:%{public}d", streamId, isStart);
    if (!isStart) {
        StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);
        McpServerService *mcpService = McpServerService::GetService();
        NL_CHECK_RETURN(mcpService != nullptr, "[SleAudioFrameworkAdapter] mcpService is null!");
        std::string appName = GetBundleName(streamId);
        NearlinkDftUe::GetInstance().WriteAudioMuteStreamUe(device, MUTE_STREAM, VOLUME_ZERO_RESUME,
            MCP_PLAYBACK_PAUSE_DEBOUNCE_TIMEOUT, appName);
        HILOGI("[SleAudioFrameworkAdapter] MCP_PLAYBACK_STATE_PLAY");
        mcpService->GetMediaLoader()->RendererStreamStateChange(MCP_PLAYBACK_STATE_PLAY);
        return;
    }
    /* silentMode为true的流是应用主动静音，上报比mute快，优先级高于mute */
    bool isSilentMode = false;
    for (const auto &it : GetRouteFlagList()) {
        if (isCallStreamType(it.streamUsage)) {
            StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);
            return;
        }
        if (it.streamId == streamId && it.silentMode) {
            isSilentMode = true;
            continue;
        }
        /* 匹配静音流的streamid */
        if (it.streamId == streamId) {
            continue;
        }
        /* 跳过已记录的静音流 */
        if (it.silentMode || it.dataMuted || it.volumeMuted) {
            continue;
        }
        if (it.status == AudioStandard::RendererState::RENDERER_RUNNING) {
            isStart = false;
            return;
        }
    }
    if (isSilentMode) {
        HILOGI("[SleAudioFrameworkAdapter] streamId:%{public}d silentMode, not pause", streamId);
        return;
    }
    StartEmptyMuteScMcpPauseTimer(device, isStart, streamId, MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);
}

void SleAudioFrameworkAdapter::HandleVolumeMuteStateInner(const uint32_t streamId,
    const bool &isMuted)
{
    /* 音量静音记忆：静音上报置位、恢复上报清除，跨管道重建保留，与数据静音维度互不覆盖 */
    SetStreamMuted(streamId, StreamMuteType::VOLUME, isMuted);
    ASCService *ascService = ASCService::GetService();
    NL_CHECK_RETURN(ascService != nullptr, "[SleAudioFrameworkAdapter] Get ascService error!");
    RawAddress device = ascService->GetActiveSinkDevice();
    NL_CHECK_RETURN(IsValidAddress(device.GetAddress()), "[SleAudioFrameworkAdapter] Invalid Address!");
    if (!SleRemoteDeviceAdapter::GetInstance()->IsVendorDevice(device)) {
        HILOGD("[SleAudioFrameworkAdapter] not VendorDevice device");
        return;
    }
    JudgeVolumeMuteStreamByRendererState(device, streamId, isMuted);
}

/* 音量为0的静音流回调 */
void SleAudioFrameworkAdapter::SleAudioRendererDataTransferListener::OnMuteStateChange(const int32_t &uid,
    const uint32_t &streamId, const bool &isMuted)
{
    DoInAudioFwAdapterThread([isMuted, streamId]() {
        SleAudioFrameworkAdapter::GetInstance().HandleVolumeMuteStateInner(streamId, isMuted);
    });
}

std::shared_ptr<NearlinkTimer> SleAudioFrameworkAdapter::GetEmptyMuteCheckTimer(MCP_MUTE_CONTROL type)
{
    std::shared_ptr<NearlinkTimer> timer = nullptr;
    switch (type) {
        case MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM:
            timer = emptyCheckTimer_;
            break;
        case MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO:
            timer = dataMuteCheckTimer_;
            break;
        case MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO:
            timer = volumeMuteCheckTimer_;
            break;
        default:
            break;
    }
    return timer;
}

void SleAudioFrameworkAdapter::SetEmptyMuteCheckTimer(MCP_MUTE_CONTROL type, std::shared_ptr<NearlinkTimer> timer)
{
    switch (type) {
        case MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM:
            emptyCheckTimer_ = timer;
            break;
        case MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO:
            dataMuteCheckTimer_ = timer;
            break;
        case MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO:
            volumeMuteCheckTimer_ = timer;
            break;
        default:
            break;
    }
}

void SleAudioFrameworkAdapter::DftEmptyMuteCheck(const RawAddress &device, MCP_MUTE_CONTROL type, uint32_t streamId)
{
    int sceneCode = 0;
    int subSceneCode = 0;
    std::string appName = GetBundleName(streamId);
    switch (type) {
        case MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM:
            sceneCode = EMPTY_STREAM;
            subSceneCode = STREAM_NO_DATA;
            break;
        case MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO:
            sceneCode = MUTE_STREAM;
            subSceneCode = STREAM_DATA_MUTE;
            break;
        case MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO:
            sceneCode = MUTE_STREAM;
            subSceneCode = STREAM_VOLUME_ZERO;
            break;
        default:
            return;
    }
    NearlinkDftUe::GetInstance().WriteAudioMuteStreamUe(device, sceneCode, subSceneCode,
        MCP_PLAYBACK_PAUSE_DEBOUNCE_TIMEOUT, appName);
}

/* 开始空静音流控-stream control发送MCP pause防抖定时器 */
void SleAudioFrameworkAdapter::StartEmptyMuteScMcpPauseTimer(const RawAddress &device,
    bool isStart, uint32_t streamId, MCP_MUTE_CONTROL type)
{
    if (!isStart) {
        return;
    }
    McpServerService *mcpService = McpServerService::GetService();
    NL_CHECK_RETURN(mcpService != nullptr, "[SleAudioFrameworkAdapter] mcpService is null!");
    if (GetEmptyMuteCheckTimer(type) != nullptr) {
        HILOGD("[SleAudioFrameworkAdapter] type=%{public}d timer exists, skipping create", static_cast<int>(type));
        return;
    }

    auto timeoutFunc = [this, device, type, streamId]() {
        McpServerService *mcpService = McpServerService::GetService();
        NL_CHECK_RETURN(mcpService != nullptr, "[SleAudioFrameworkAdapter] mcpService is null!");
        // MCP无感知仍然在播放状态
        if (mcpService->GetMediaLoader()->GetMcpRealTimeRenderState() != McpRenderState::KPlaying) {
            HILOGD("[SleAudioFrameworkAdapter] mcp render state not play");
            return;
        }
        if (type != NL_SLE_MCP_EMPTY_STREAM) {
            mcpService->GetMediaLoader()->RendererStreamStateChange(MCP_PLAYBACK_STATE_PAUSE);
        }
        DoInAudioFwAdapterThread([this, device, type, streamId]() {
            HILOGI("[SleAudioFrameworkAdapter] type=%{public}d timeout mcp pause trigger", static_cast<int>(type));
            SetEmptyMuteCheckTimer(type, nullptr);
            DftEmptyMuteCheck(device, type, streamId);
        });
    };
    SetEmptyMuteCheckTimer(type, std::make_shared<NearlinkTimer>(timeoutFunc));
    int32_t time = MCP_PLAYBACK_PAUSE_DEBOUNCE_TIMEOUT;
    auto timer = GetEmptyMuteCheckTimer(type);
    NL_CHECK_RETURN(timer != nullptr, "[SleAudioFrameworkAdapter] timer is null!");
    timer->Start(time, false);
    HILOGI("[SleAudioFrameworkAdapter] type=%{public}d start check timer", static_cast<int>(type));
}

void SleAudioFrameworkAdapter::StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL type)
{
    if (GetEmptyMuteCheckTimer(type) != nullptr) {
        HILOGI("[SleAudioFrameworkAdapter] type=%{public}d stop timer", static_cast<int>(type));
        GetEmptyMuteCheckTimer(type)->Stop();
        SetEmptyMuteCheckTimer(type, nullptr);
    }
}

void SleAudioFrameworkAdapter::StopAllEmptyMuteScMcpPauseTimers()
{
    StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_EMPTY_STREAM);
    StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_DATA_ZERO);
    StopEmptyMuteScMcpPauseTimer(MCP_MUTE_CONTROL::NL_SLE_MCP_MUTE_STREAM_VOL_ZERO);
}

void SleAudioFrameworkAdapter::RegisterRendererDataTransferListener()
{
    if (audioRendererDataCallback_!= nullptr) {
        HILOGI("[SleAudioFrameworkAdapter] renderer data listener already registered, skip");
        return;
    }
    AudioStandard::DataTransferMonitorParam param;
    param.clientUID = ALL_UID;
    param.badDataTransferTypeBitMap = MUTE_MAP;
    param.timeInterval = CHECK_TIME_INTERVAL;  // 检视时间
    param.badFramesRatio = BAD_FRAMES_RATIO;   // 检测异常占比
    audioRendererDataCallback_ = std::make_shared<SleAudioRendererDataTransferListener>();
    auto ret = OHOS::AudioStandard::AudioStreamClientManager::GetInstance().RegisterRendererDataTransferCallback(
        param, audioRendererDataCallback_);
    if (ret != SUCCESS) {
        HILOGW("[SleAudioFrameworkAdapter] RegisterRendererDataTransferCallback failed ret=%{public}d", ret);
        audioRendererDataCallback_ = nullptr;
        return;
    }
    HILOGI("[SleAudioFrameworkAdapter] RegisterRendererDataTransferListener ret=%{public}d", ret);
}

void SleAudioFrameworkAdapter::UnregisterRendererDataTransferListener()
{
    if (!audioRendererDataCallback_) {
        HILOGW("[SleAudioFrameworkAdapter] audioRendererDataCallback_ is null, nothing to unregister");
        return;
    }
    auto ret = OHOS::AudioStandard::AudioStreamClientManager::GetInstance().UnregisterRendererDataTransferCallback(
        audioRendererDataCallback_);
    audioRendererDataCallback_ = nullptr;

    HILOGI("[SleAudioFrameworkAdapter] UnregisterRendererDataTransferListener ret=%{public}d", ret);
}
void SleAudioFrameworkAdapter::RegisterCollaborativeAudioListener()
{
    collaborativeAudioModeCallback_ = std::make_shared<SleColAudioEnableListener>();
    AudioStandard::AudioCollaborativeManager::GetInstance()->
        RegisterCollaborationEnabledForCurrentDeviceEventListener(collaborativeAudioModeCallback_);
    HILOGI("[SleAudioFrameworkAdapter] RegisterCollaborativeAudioListener done");
}

void SleAudioFrameworkAdapter::SleColAudioEnableListener::OnCollaborationEnabledChangeForCurrentDevice(
    const bool &enabled)
{
    HILOGI("[SleAudioFrameworkAdapter] enter");
    DoInAudioFwAdapterThread([enabled]() {
        SleAudioFrameworkAdapter::GetInstance().HandleColAudioEnabledChangeInner(enabled);
    });
}

void SleAudioFrameworkAdapter::HandleColAudioEnabledChangeInner(const bool enabled)
{
    ProfileASC *ascProfileService = static_cast<ProfileASC *>(
        SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    NL_CHECK_RETURN(ascProfileService, "cant find ASC service");
    RawAddress device = ascProfileService->GetActiveSinkDevice();
    HILOGI("[SleAudioFrameworkAdapter], device=%{public}s, enable=%{public}d",
        GetEncryptAddr(device.GetAddress()).c_str(), enabled);
    ASCService *ascService = static_cast<ASCService *>(ascProfileService);
    NL_CHECK_RETURN(ascService, "ASC service null");
    ASCMessage event(ASC_COL_AUDIO_SWITCH_CHANGE_EVT);
    event.dev_ = device.GetAddress();
    event.result_ = enabled;
    ascService->PostEvent(event);
}

}
}
