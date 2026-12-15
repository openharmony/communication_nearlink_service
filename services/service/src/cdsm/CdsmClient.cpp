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
#include <memory>

#include "CdsmClient.h"
#include "SleServiceFfrtLog.h"
#include "nlstk_public_define.h"
#include "CdsmService.h"
#include "cdsm_api.h"
#include "nearlink_system_config.h"

namespace OHOS {
namespace Nearlink {
std::shared_ptr<CdsmClient> CdsmClient::CreateCdsmClient(const std::string &address)
{
    bool isAudioSupported = NearlinkSystemConfig::IsAudioSupported();
    if (!isAudioSupported) {
        HILOGW("[Cdsm Client]not support sle audio.");
        return nullptr;
    }

    std::shared_ptr<CdsmClient> cdsmClient = std::make_shared<CdsmClient>(address);
    return cdsmClient;
}

/* 调用底层接口开始连接合作集服务 */
bool CdsmClient::CdsmClientStartConnect()
{
    SLE_Addr_S peerAddr = {};
    RawAddress CdsmAddr(address_);
    CdsmAddr.ConvertToUint8(peerAddr.addr, SLE_ADDR_LEN);
    uint32_t ret = NLSTK_CdsmConnect(&peerAddr);
    return ret == NLSTK_ERRCODE_SUCCESS;
}

bool CdsmClient::CdsmClientStartDisconnect()
{
    SLE_Addr_S peerAddr = {};
    RawAddress CdsmAddr(address_);
    CdsmAddr.ConvertToUint8(peerAddr.addr, SLE_ADDR_LEN);
    uint32_t ret = NLSTK_CdsmDisconnect(&peerAddr);
    return ret == NLSTK_ERRCODE_SUCCESS;
}

void CdsmClient::CdsmClientUpdateState(CdsmClientState toState)
{
    HILOGI("[Cdsm Client]Cdsm client state change,addr:%{public}s,state:%{public}u --> %{public}u",
        GetEncryptAddr(address_).c_str(), CdsmClientGetState(), toState);

    if (CdsmClientGetState() == toState) {
        return;
    }

    /* 调用服务接口上报每个设备的状态 */
    RawAddress device(address_);
    CdsmService *cdsmService = CdsmService::GetService();
    NL_CHECK_RETURN(cdsmService, "[Cdsm Client]cdsmService is nullptr");

    cdsmService->NotifyStateChanged(device, toState, CdsmClientGetState());
    CdsmClientSetState(toState);
}

void CdsmClient::CdsmStartInviteAdv(NLSTK_CdsmAdvMode_E mode)
{
    HILOGI("[Cdsm Client]start invitation adv, addr:%{public}s, mode:%{public}d",
        GetEncryptAddr(address_).c_str(), mode);
    RawAddress device(address_);
    SLE_Addr_S memberAddr = {};
    device.ConvertToUint8(memberAddr.addr, SLE_ADDR_LEN);
    NLSTK_CdsmStartAdv(&memberAddr, mode);
}

void CdsmClient::CdsmStopInviteAdv()
{
    HILOGI("[Cdsm Client]stop invitation adv, addr:%{public}s", GetEncryptAddr(address_).c_str());
    RawAddress device(address_);
    SLE_Addr_S memberAddr = {};
    device.ConvertToUint8(memberAddr.addr, SLE_ADDR_LEN);
    NLSTK_CdsmStopAdv(&memberAddr);
}

void CdsmClient::CdsmClientSetState(CdsmClientState newState)
{
    cdsmClientState_.store(newState);
}

CdsmClientState CdsmClient::CdsmClientGetState(void)
{
    return cdsmClientState_.load();
}

} // namespace Sle
} // namespace OHOS