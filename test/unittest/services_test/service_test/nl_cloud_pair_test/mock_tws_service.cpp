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
#include "TwsService.h"

#include <atomic>

namespace OHOS {
namespace Nearlink {
namespace {
// 测试目的：TWS mock 调用计数——供 MCP 播放联动用例断言 ProcPauseRecordMap 是否触发。
std::atomic<int> &PauseRecordMapCount()
{
    static std::atomic<int> count {0};
    return count;
}
} // namespace

void TwsTestMockRecordPauseRecordMap()
{
    PauseRecordMapCount().fetch_add(1);
}

void TwsTestMockResetPauseRecordCount()
{
    PauseRecordMapCount().store(0);
}

int TwsTestMockPauseRecordCount()
{
    return PauseRecordMapCount().load();
}


TwsService::TwsService() : utility::Context(PROFILE_NAME_TWS, "1.0.0")
{
    HILOGI("%{public}s: service Create", PROFILE_NAME_TWS.c_str());
}

TwsService::~TwsService()
{
    HILOGI("%{public}s: service Destroy", PROFILE_NAME_TWS.c_str());
}

utility::Context *TwsService::GetContext()
{
    return this;
}

void TwsService::Enable()
{}

void TwsService::Disable()
{}

int TwsService::RegisterApplication(const std::shared_ptr<InterfaceTwsClientObserver> &callback)
{
    return NL_NO_ERROR;
}

int TwsService::DeregisterApplication()
{
    return NL_NO_ERROR;
}

void TwsService::RegisterObserver(TwsObserver &serviceObserver)
{}

void TwsService::DeregisterObserver(TwsObserver &serviceObserver)
{}

int TwsService::Connect(const RawAddress &device)
{
    return NL_NO_ERROR;
}

int TwsService::Disconnect(const RawAddress &device)
{
    return NL_NO_ERROR;
}

int TwsService::GetConnectState()
{
    return 0;
}

std::list<RawAddress> TwsService::GetConnectDevices()
{
    std::list<RawAddress> devices;
    return devices;
}

TwsService *TwsService::GetService()
{
    static TwsService instance;
    return &instance;
}

void TwsService::UpdateClientData(uint8_t dataType, TwsClientData &clientData)
{
    HILOGI("[TwsService Mocker] Call UpdateClientData");
}

void TwsService::TwsGetDeviceRole(const RawAddress &devAddr, uint8_t &devRole)
{}

uint8_t TwsService::TwsGetDeviceNature(const RawAddress &devAddr)
{
    return 0;
}

uint8_t TwsService::TwsGetDeviceAudioMusicType(const RawAddress &devAddr)
{
    return 0;
}

void TwsService::GetTwsAudioDelay(const RawAddress &devAddr, uint32_t &audioDelay)
{}

bool TwsService::TwsIsSupportWearDetect(const RawAddress &devAddr)
{
    return true;
}

void TwsService::TwsGetDeviceWearStatus(const RawAddress &devAddr, TwsDevWearStatus &wearStatus)
{}

void TwsService::TwsEnableWearDetection(const RawAddress &devAddr)
{}

void TwsService::TwsDisableWearDetection(const RawAddress &devAddr)
{}

void TwsService::TwsClearSingleWearLearn(const RawAddress &devAddr)
{}

bool TwsService::TwsIsDeviceWearing(const RawAddress &devAddr)
{
    return true;
}

bool TwsService::TwsIsSingleEarMode(const RawAddress &devAddr)
{
    return false;
}

int TwsService::TwsGetWearDetectionState(const RawAddress &devAddr)
{
    return 0;
}

void TwsService::TwsUpdateDeviceDefaultRole(const RawAddress &devAddr, const uint8_t roleType)
{}

void TwsService::TwsSendUserSelection(const RawAddress &device,
    const std::vector<struct AudioStreamInfo> &streamInfo)
{}

bool TwsService::TwsIsSupportVirtualAutoConnect(const RawAddress &devAddr)
{
    return true;
}

void TwsService::SetVirtualAutoConnectType(const RawAddress &devAddr, int32_t connType, int32_t businessType)
{}

void TwsService::QueryStreamState(const RawAddress &devAddr, std::vector<struct AudioStreamInfo> &streamData)
{}

void TwsService::ProcPauseRecordMap()
{
    // 测试目的：记录调用供用例断言——播放状态变为 PLAY 时 MCP 会触发暂停记录清理，
    // 用例经 TwsTestMockPauseRecordCount 观测该联动是否发生。
    OHOS::Nearlink::TwsTestMockRecordPauseRecordMap();
}

void TwsService::UpdateHangUpTimeStamp(RawAddress &devAddr)
{}

void TwsService::SendProfileConnected(const RawAddress &devAddr)
{}

void TwsService::SetDeviceManufacturerAbility(
    const RawAddress &device, const std::array<uint8_t, SLE_MANU_ABILITY_LEN> &manuAbility)  const
{}

RawAddress TwsService::GetReportAddr(const RawAddress &device)
{
    return device;
}


// Supplement mocks for methods referenced by other impl archive members,
// so the real TwsService.o is never pulled in at static link time.
void TwsService::NotifyStateChanged(const RawAddress &device, TwsClientState preState, TwsClientState toState)
{}

void TwsService::PostEvent(const TwsMessage &event)
{}

void TwsService::ResetVirtualAutoSwitch(const RawAddress &devAddr)
{}

uint8_t TwsService::GetVirtualAutoSwitch(const RawAddress &devAddr)
{
    return 0;
}
 
void TwsService::SetVirtualAutoSwitch(const RawAddress &devAddr, uint8_t switchValue)
{}

void TwsService::UpdateVirtualAutoSwitch(const RawAddress &devAddr, uint8_t switchValue)
{}

void TwsService::RecoverDataFromConf(const RawAddress &devAddr)
{}

RawAddress TwsService::GetPrimaryAddr(const RawAddress &device)
{
    return device;
}

void TwsService::TwsServiceSendReqInner(const TwsMessage &event)
{}

void TwsService::ProcessEvent(const TwsMessage &event)
{}

} // namespace Nearlink
} // namespace OHOS
