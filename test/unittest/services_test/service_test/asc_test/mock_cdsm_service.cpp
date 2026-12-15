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

#include "CdsmService.h"

#define SLE_ADDR_LEN    6    /* nearlink address length */
#define CDSM_SERVICE_TEST_GROUP_ID    1
const std::string deviceStr = "AA:BB:CC:DD:EE:FF";
const std::string coDeviceStr = "11:22:33:44:55:66";
namespace OHOS {
namespace Nearlink {

CdsmService::CdsmService() : utility::Context(PROFILE_NAME_CDSM, "1.0.0")
{
    HILOGI("[CdsmService Mocker]:service instance create.");
}

CdsmService::~CdsmService()
{
    HILOGI("[CdsmService Mocker]:service instance destroy.");
}

utility::Context *CdsmService::GetContext()
{
    return this;
}

CdsmService *CdsmService::GetService()
{
    static CdsmService instance;
    return &instance;
}

void CdsmInfo::CdsmAddMemberInfo(const std::string& devAddr, uint8_t devState)
{
    if (devAddr.empty() || devAddr == INVALID_MAC_ADDRESS) {
        HILOGI("[Cdsm Service Mocker]:add member failed, invalid addr, cdsm group id:%{public}u", cdsmGrpId_);
        return;
    }
    memberList_.EnsureInsert(devAddr, devState);
    if (!membersProfileState_.FindIf(devAddr)) {
        HILOGI("cdsm add member in membersProfileState_, addr:%{public}s", GetEncryptAddr(devAddr).c_str());
        membersProfileState_.EnsureInsert(devAddr, SleConnectState::DISCONNECTED);
    }
    HILOGI("[Cdsm Service]:insert member,cdsm group id:%{public}u,mem num:%{public}u/%{public}u," \
        "report addr:%{public}s,member addr:%{public}s,state:%{public}u",
        cdsmGrpId_, memberList_.Size(), memberCnt_,
        GetEncryptAddr(reportAddr_).c_str(), GetEncryptAddr(devAddr).c_str(), devState);
}

void CdsmInfo::CdsmDeleteMember(const std::string &devAddr)
{
    HILOGI("cdsm delete device,addr:%{public}s", GetEncryptAddr(devAddr).c_str());
    memberList_.Erase(devAddr);
    membersProfileState_.Erase(devAddr);
}

bool CdsmInfo::CdsmUpdateDevState(const std::string devAddr, uint8_t devState)
{
    HILOGI("cdsm update device state,addr:%{public}s,state:%{public}u",
        GetEncryptAddr(devAddr).c_str(), devState);
    return memberList_.GetValueAndOpt(devAddr,
        [devState](const std::string devAddr, uint8_t &state) -> void {
            state = devState;
        });
}

bool CdsmInfo::CdsmUpdateMemberProfileConnectState(const std::string &addr, SleConnectState profileState)
{
    HILOGD("cdsm update member profile connect state,addr:%{public}s, state:%{public}d",
        GetEncryptAddr(addr).c_str(), static_cast<int>(profileState));
    auto fun = [profileState](const std::string &devAddr, SleConnectState &state) -> void {
        state = profileState;
    };
    return membersProfileState_.GetValueAndOpt(addr, fun);
}

bool CdsmInfo::CdsmIsGroupMember(const std::string &memberAddr)
{
    return memberList_.FindIf(memberAddr);
}

bool CdsmService::CdsmGetGroupId(uint32_t &groupId, std::string memberAddr)
{
    groupId = CDSM_SERVICE_INVALID_GROUP_ID;
    cdsmList_.Iterate([&groupId, &memberAddr](const uint32_t cdsmGrpId, std::shared_ptr<CdsmInfo> cdsmData) -> void {
        if (cdsmData->CdsmIsGroupMember(memberAddr)) {
            if (groupId != CDSM_SERVICE_INVALID_GROUP_ID) {
                HILOGW("cdsm member addr:%{public}s in multi group,id:%{public}u,report:%{public}s!!",
                    GetEncryptAddr(memberAddr).c_str(), groupId, GetEncryptAddr(cdsmData->reportAddr_).c_str());
                return;
            }
            groupId = cdsmGrpId;
        }
    });

    if (groupId == CDSM_SERVICE_INVALID_GROUP_ID) {
        return false;
    }

    return true;
}

uint32_t CdsmService::CdsmCreateGroup(const RawAddress &reportAddr, const std::vector<RawAddress> &devAddrList,
    bool isVendorTws)
{
    uint32_t cdsmGrpId = CDSM_SERVICE_INVALID_GROUP_ID;
    SLE_Addr_S peerAddr;
    reportAddr.ConvertToUint8(peerAddr.addr, SLE_ADDR_LEN);
    cdsmGrpId = CDSM_SERVICE_TEST_GROUP_ID;
    if (cdsmGrpId == CDSM_SERVICE_INVALID_GROUP_ID) {
        HILOGI("[CdsmService Mocker]:create cdsm group failed,addr:%{public}s",
            GetEncryptAddr(reportAddr.GetAddress()).c_str());
        return cdsmGrpId;
    }
    std::shared_ptr<CdsmInfo> cdsmDataPtr = std::make_shared<CdsmInfo>(cdsmGrpId, reportAddr.GetAddress());
    if (cdsmDataPtr == nullptr) {
        HILOGI("[CdsmService Mocker]:alloc new cdsm data failed");
        return cdsmGrpId;
    }
    cdsmDataPtr->memberCnt_ = devAddrList.size();
    cdsmDataPtr->isVendorTws_ = isVendorTws;
    std::vector<std::string> memberList;
    RawAddress dftReportAddr = reportAddr;
    for (auto memInfo : devAddrList) {
        cdsmDataPtr->CdsmAddMemberInfo(memInfo.GetAddress(), CDSM_STACK_CLIENT_DISCONNECTED);
        memberList.push_back(memInfo.GetAddress());
    }
    cdsmList_.EnsureInsert(cdsmGrpId, cdsmDataPtr);
    HILOGI("[CdsmService Mocker]create cdsm group,report:%{public}s", GetEncryptAddr(reportAddr.GetAddress()).c_str());
    return cdsmGrpId;
}

/* 获取member所在合作集其他地址，暂时只考虑两个设备场景 */
bool CdsmService::CdsmGetOtherAddr(const RawAddress &member, RawAddress &other)
{
    bool isExisted = false;
    uint32_t cdsmGrpId = CDSM_SERVICE_INVALID_GROUP_ID;
    if (!CdsmGetGroupId(cdsmGrpId, member.GetAddress())) {
        return isExisted;
    }

    auto findOther = [&other, &member, &isExisted](uint32_t grpId, std::shared_ptr<CdsmInfo> cdsmData) -> void {
        auto setOther = [&other, &member](const std::string devAddr, uint8_t &devState) -> bool {
            if (member.GetAddress() != devAddr) {
                other.SetAddress(devAddr);
                return true;
            }
            return false;
        };
        isExisted = cdsmData->memberList_.Find(setOther);
    };
    cdsmList_.GetValueAndOpt(cdsmGrpId, findOther);

    return isExisted;
}

bool CdsmService::CdsmGetReportAddr(const RawAddress &memberAddr, RawAddress &reportAddr)
{
    bool isGetReportAddr = false;
    cdsmList_.Find([&memberAddr, &reportAddr, &isGetReportAddr](const uint32_t cdsmGrpId,
        std::shared_ptr<CdsmInfo> cdsmData) -> bool {
            if (cdsmData->CdsmIsGroupMember(memberAddr.GetAddress())) {
                isGetReportAddr = true;
                reportAddr.SetAddress(cdsmData->reportAddr_);
                return true;
            }
            return false;
        });

    return isGetReportAddr;
}

int CdsmService::Connect(const RawAddress &device)
{
    return 0;
}

int CdsmService::Disconnect(const RawAddress &device)
{
    return 0;
}

void CdsmService::Enable()
{}

void CdsmService::Disable()
{}

void CdsmService::RegisterObserver(CdsmObserver &serviceObserver)
{}

void CdsmService::DeregisterObserver(CdsmObserver &serviceObserver)
{}

std::list<RawAddress> CdsmService::GetConnectDevices()
{
    std::list<RawAddress> devices;
    return devices;
}

NlErrCode CdsmService::RegisterCdsmClientCallback(const std::shared_ptr<InterfaceCdsmClientServiceCallback> &cbk)
{
    return NL_NO_ERROR;
}

NlErrCode CdsmService::DeregisterCdsmClientCallback()
{
    return NL_NO_ERROR;
}

namespace {
bool g_mockCoMemberEnabled = false;
uint32_t g_mockCdsmNotifyCount = 0;
CdsmService::CdsmCallStateQuery g_mockCallStateQuery = nullptr;
CdsmService::CdsmCallStateQueryHandle g_mockCallStateQueryHandle = 0;
CdsmService::CdsmCallStateQueryHandle g_mockNextCallStateQueryHandle = 0;
}

/* 供 asc_test 断言 ASCService::SetIsCallingFlag 是否通知 CDSM 重新查询通话状态。 */
void ResetMockCdsmNotifyState()
{
    g_mockCdsmNotifyCount = 0;
}

uint32_t GetMockCdsmNotifyCount()
{
    return g_mockCdsmNotifyCount;
}

/* 供 asc_test 断言 ASCService 启停时是否注册/注销通话状态查询函数。 */
void ResetMockCdsmCallStateQuery()
{
    g_mockCallStateQuery = nullptr;
    g_mockCallStateQueryHandle = 0;
    g_mockNextCallStateQueryHandle = 0;
}

CdsmService::CdsmCallStateQuery GetMockCdsmCallStateQuery()
{
    return g_mockCallStateQuery;
}

void SetMockCdsmCoMemberEnabled(bool enabled)
{
    HILOGI("[CdsmService Mocker]:co member visible = %{public}d", enabled);
    g_mockCoMemberEnabled = enabled;
}

NlErrCode CdsmService::CdsmGetAllMemberInfo(const RawAddress &memberAddr, std::vector<NearlinkCdsmInfo> &cdsmInfo)
{
    // 默认保持既有套件行为（只返回合作集对端）；需要双耳联动路径的用例显式打开开关
    if (!g_mockCoMemberEnabled) {
        NearlinkCdsmInfo tmpDevInfo2;
        tmpDevInfo2.addr_ = RawAddress(coDeviceStr);
        tmpDevInfo2.state_ = static_cast<uint8_t>(CdsmConnectState::CONNECTED);
        cdsmInfo.push_back(tmpDevInfo2);
        return NL_NO_ERROR;
    }
    NearlinkCdsmInfo tmpDevInfo;
    tmpDevInfo.addr_ = RawAddress(memberAddr);
    tmpDevInfo.state_ = static_cast<uint8_t>(CdsmConnectState::CONNECTED);
    cdsmInfo.push_back(tmpDevInfo);
    if (memberAddr.GetAddress() == coDeviceStr) {
        return NL_NO_ERROR;
    }
    NearlinkCdsmInfo tmpDevInfo2;
    tmpDevInfo2.addr_ = RawAddress(coDeviceStr);
    tmpDevInfo2.state_ = static_cast<uint8_t>(CdsmConnectState::CONNECTED);
    cdsmInfo.push_back(tmpDevInfo2);
    return NL_NO_ERROR;
}

bool CdsmService::CdsmCheckIsCooperationDevice(const RawAddress &devAddr)
{
    return true;
}

bool CdsmService::CdsmCheckIsCooperationMember(const RawAddress &devAddr)
{
    return true;
}

bool CdsmService::CdsmCheckIsCooperationReport(const RawAddress &devAddr)
{
    return true;
}

bool CdsmService::CdsmCheckIsSameCooperation(const std::vector<RawAddress> &devAddrList)
{
    return true;
}

void CdsmService::CdsmDeleteGroup(const RawAddress &devAddr)
{}

void CdsmService::NotifyCallStateChange()
{
    ++g_mockCdsmNotifyCount;
}

CdsmService::CdsmCallStateQueryHandle CdsmService::RegisterCallStateQuery(CdsmCallStateQuery query)
{
    g_mockCallStateQuery = query;
    g_mockCallStateQueryHandle = ++g_mockNextCallStateQueryHandle;
    return g_mockCallStateQueryHandle;
}

void CdsmService::DeregisterCallStateQuery(CdsmCallStateQueryHandle handle)
{
    if (handle != 0 && handle == g_mockCallStateQueryHandle) {
        g_mockCallStateQuery = nullptr;
        g_mockCallStateQueryHandle = 0;
    }
}

void CdsmService::CdsmStopInviteAdv(const RawAddress &devAddr)
{}

void CdsmService::CdsmRecoverFromConf()
{}

void CdsmService::HandleCdsmClientCallback(const RawAddress &device, std::optional<uint64_t> tokenId)
{}

void CdsmService::HandleCdsmClientCallbackTask(const RawAddress &device, std::optional<uint64_t> tokenId)
{}

int CdsmService::GetConnectState()
{
    return 0;
}


bool CdsmService::CdsmReplaceOldReportAddr(const RawAddress &oldReportAddr, const RawAddress &newReportAddr)
{
    return true;
}

void CdsmService::GetRealConnectAddress(const RawAddress &addr, RawAddress &realConnectAddr)
{
    realConnectAddr = addr;
}

void CdsmService::NotifyStateChanged(const RawAddress &device, CdsmClientState state, CdsmClientState preState)
{}


bool CdsmService::CdsmCheckIsVendorCooperationDevice(const RawAddress &devAddr)
{
    return false;
}

} // namespace Nearlink
} // namespace OHOS
