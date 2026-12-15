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
#include "ClassCreator.h"
#include "mock_cdsm_control.h"

constexpr uint32_t CDSM_SERVICE_TEST_FIRST_GROUP_ID = 100;

namespace OHOS {
namespace Nearlink {
namespace {
// 测试目的：mock 组态存进程内静态表——CdsmService::GetService 为静态单例，
// 组态与其同生命周期；控制口经 CdsmTestMock 读写，用例可铺组/拆组/注错。
NearlinkSafeMap<uint32_t, std::shared_ptr<CdsmInfo>> &MockGroups()
{
    static NearlinkSafeMap<uint32_t, std::shared_ptr<CdsmInfo>> groups;
    return groups;
}

uint32_t NextGroupId()
{
    static uint32_t seed = CDSM_SERVICE_TEST_FIRST_GROUP_ID;
    return ++seed;
}

int32_t &GetAllMemberInfoError()
{
    static int32_t err = 0;
    return err;
}

bool &GetReportAddrFail()
{
    static bool fail = false;
    return fail;
}

bool IsGroupMember(const std::string &addr)
{
    bool isMember = false;
    MockGroups().Iterate([&addr, &isMember](const uint32_t grpId,
        std::shared_ptr<CdsmInfo> &cdsmData) -> void {
        if (cdsmData != nullptr && cdsmData->CdsmIsGroupMember(addr)) {
            isMember = true;
        }
    });
    return isMember;
}

bool FindGroupByMember(const std::string &addr, uint32_t &grpId, std::shared_ptr<CdsmInfo> &out)
{
    bool found = false;
    MockGroups().Iterate([&addr, &grpId, &out, &found](const uint32_t id,
        std::shared_ptr<CdsmInfo> &cdsmData) -> void {
        if (!found && cdsmData != nullptr && cdsmData->CdsmIsGroupMember(addr)) {
            found = true;
            grpId = id;
            out = cdsmData;
        }
    });
    return found;
}
} // namespace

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
        HILOGI("[CdsmService Mocker]:add member failed, invalid addr, cdsm group id:%{public}u", cdsmGrpId_);
        return;
    }
    memberList_.EnsureInsert(devAddr, devState);
    if (!membersProfileState_.FindIf(devAddr)) {
        membersProfileState_.EnsureInsert(devAddr, SleConnectState::DISCONNECTED);
    }
    HILOGI("[CdsmService Mocker]:insert member,addr:%{public}s", GetEncryptAddr(devAddr).c_str());
}

void CdsmInfo::CdsmDeleteMember(const std::string &devAddr)
{
    memberList_.Erase(devAddr);
    membersProfileState_.Erase(devAddr);
}

bool CdsmInfo::CdsmUpdateDevState(const std::string devAddr, uint8_t devState)
{
    auto fun = [devState](const std::string devAddr, uint8_t &state) -> void {
        state = devState;
    };
    return memberList_.GetValueAndOpt(devAddr, fun);
}

bool CdsmInfo::CdsmUpdateMemberProfileConnectState(const std::string &addr, SleConnectState profileState)
{
    auto fun = [profileState](const std::string &devAddr, SleConnectState &state) -> void {
        state = profileState;
    };
    return membersProfileState_.GetValueAndOpt(addr, fun);
}

bool CdsmInfo::CdsmIsGroupMember(const std::string &memberAddr)
{
    return memberList_.FindIf(memberAddr);
}

void CdsmInfo::CdsmGetAllMember(std::vector<std::string> &devList)
{
    memberList_.Iterate([&devList](const std::string devAddr, uint8_t &state) -> void {
        devList.push_back(devAddr);
    });
}

bool CdsmService::CdsmGetGroupId(uint32_t &groupId, std::string memberAddr)
{
    groupId = CDSM_SERVICE_INVALID_GROUP_ID;
    std::shared_ptr<CdsmInfo> cdsmData;
    if (!FindGroupByMember(memberAddr, groupId, cdsmData)) {
        return false;
    }
    return true;
}

uint32_t CdsmService::CdsmCreateGroup(const RawAddress &reportAddr, const std::vector<RawAddress> &devAddrList,
    bool isVendorTws)
{
    uint32_t cdsmGrpId = NextGroupId();
    std::shared_ptr<CdsmInfo> cdsmDataPtr = std::make_shared<CdsmInfo>(cdsmGrpId, reportAddr.GetAddress());
    if (cdsmDataPtr == nullptr) {
        return CDSM_SERVICE_INVALID_GROUP_ID;
    }
    cdsmDataPtr->memberCnt_ = devAddrList.size();
    cdsmDataPtr->isVendorTws_ = isVendorTws;
    for (auto memInfo : devAddrList) {
        cdsmDataPtr->CdsmAddMemberInfo(memInfo.GetAddress(), CDSM_STACK_CLIENT_DISCONNECTED);
    }
    MockGroups().EnsureInsert(cdsmGrpId, cdsmDataPtr);
    return cdsmGrpId;
}

bool CdsmService::CdsmGetOtherAddr(const RawAddress &member, RawAddress &other)
{
    bool isExisted = false;
    uint32_t cdsmGrpId = CDSM_SERVICE_INVALID_GROUP_ID;
    std::shared_ptr<CdsmInfo> cdsmData;
    if (!FindGroupByMember(member.GetAddress(), cdsmGrpId, cdsmData)) {
        return isExisted;
    }
    auto setOther = [&other, &member, &isExisted](const std::string devAddr, uint8_t &devState) -> bool {
        if (member.GetAddress() != devAddr) {
            other.SetAddress(devAddr);
            isExisted = true;
            return true;
        }
        return false;
    };
    isExisted = cdsmData->memberList_.Find(setOther);
    return isExisted;
}

bool CdsmService::CdsmGetReportAddr(const RawAddress &memberAddr, RawAddress &reportAddr)
{
    if (GetReportAddrFail()) {
        return false;
    }
    bool isGetReportAddr = false;
    MockGroups().Find([&memberAddr, &reportAddr, &isGetReportAddr](const uint32_t cdsmGrpId,
        std::shared_ptr<CdsmInfo> &cdsmData) -> bool {
            if (cdsmData != nullptr && cdsmData->CdsmIsGroupMember(memberAddr.GetAddress())) {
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
    return {};
}

NlErrCode CdsmService::RegisterCdsmClientCallback(const std::shared_ptr<InterfaceCdsmClientServiceCallback> &cbk)
{
    return NL_NO_ERROR;
}

NlErrCode CdsmService::DeregisterCdsmClientCallback()
{
    return NL_NO_ERROR;
}

NlErrCode CdsmService::CdsmGetAllMemberInfo(const RawAddress &memberAddr, std::vector<NearlinkCdsmInfo> &cdsmInfo)
{
    if (GetAllMemberInfoError() != 0) {
        return static_cast<NlErrCode>(GetAllMemberInfoError());
    }
    uint32_t grpId = CDSM_SERVICE_INVALID_GROUP_ID;
    std::shared_ptr<CdsmInfo> cdsmData;
    if (!FindGroupByMember(memberAddr.GetAddress(), grpId, cdsmData) || cdsmData == nullptr) {
        return NL_ERR_INTERNAL_ERROR;
    }
    std::string reportAddr = cdsmData->reportAddr_;
    cdsmData->memberList_.Iterate([&cdsmInfo, reportAddr](const std::string devAddr, uint8_t &state) -> void {
        NearlinkCdsmInfo tmpDevInfo;
        tmpDevInfo.addr_ = RawAddress(devAddr);
        tmpDevInfo.state_ = static_cast<uint8_t>(CdsmConnectState::CONNECTED);
        tmpDevInfo.isReportAddr_ = (devAddr == reportAddr);
        cdsmInfo.push_back(tmpDevInfo);
    });
    return NL_NO_ERROR;
}

bool CdsmService::CdsmCheckIsCooperationDevice(const RawAddress &devAddr)
{
    return IsGroupMember(devAddr.GetAddress());
}

bool CdsmService::CdsmCheckIsCooperationMember(const RawAddress &devAddr)
{
    return IsGroupMember(devAddr.GetAddress());
}

bool CdsmService::CdsmCheckIsCooperationReport(const RawAddress &devAddr)
{
    bool isReport = false;
    MockGroups().Iterate([&devAddr, &isReport](const uint32_t grpId,
        std::shared_ptr<CdsmInfo> &cdsmData) -> void {
        if (cdsmData != nullptr && cdsmData->reportAddr_ == devAddr.GetAddress()) {
            isReport = true;
        }
    });
    return isReport;
}

bool CdsmService::CdsmCheckIsSameCooperation(const std::vector<RawAddress> &devAddrList)
{
    // 测试目的：对齐产品集合相等语义——空列表拒绝；入参地址列表排序后须与首地址所在组的
    // 全体成员列表排序后完全一致（子集不算同组），保证用例结论可迁移到产品行为。
    if (devAddrList.empty()) {
        return false;
    }
    uint32_t grpId = CDSM_SERVICE_INVALID_GROUP_ID;
    std::shared_ptr<CdsmInfo> cdsmData;
    if (!FindGroupByMember(devAddrList[0].GetAddress(), grpId, cdsmData) || cdsmData == nullptr) {
        return false;
    }
    std::vector<std::string> inputAddrs;
    for (const auto &addr : devAddrList) {
        inputAddrs.push_back(addr.GetAddress());
    }
    std::vector<std::string> memberAddrs;
    cdsmData->CdsmGetAllMember(memberAddrs);
    std::sort(inputAddrs.begin(), inputAddrs.end());
    std::sort(memberAddrs.begin(), memberAddrs.end());
    return inputAddrs == memberAddrs;
}

void CdsmService::CdsmDeleteGroup(const RawAddress &devAddr)
{
    std::vector<uint32_t> grpIds;
    MockGroups().Iterate([&devAddr, &grpIds](const uint32_t grpId,
        std::shared_ptr<CdsmInfo> &cdsmData) -> void {
        if (cdsmData != nullptr && cdsmData->CdsmIsGroupMember(devAddr.GetAddress())) {
            grpIds.push_back(grpId);
        }
    });
    for (auto grpId : grpIds) {
        MockGroups().Erase(grpId);
    }
}

void CdsmService::CdsmStopInviteAdv(const RawAddress &devAddr)
{}

void CdsmService::NotifyCallStateChange()
{}

CdsmService::CdsmCallStateQueryHandle CdsmService::RegisterCallStateQuery(CdsmCallStateQuery query)
{
    return 0;
}

void CdsmService::DeregisterCallStateQuery(CdsmCallStateQueryHandle handle)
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
    bool replaced = false;
    MockGroups().Iterate([&oldReportAddr, &newReportAddr, &replaced](const uint32_t grpId,
        std::shared_ptr<CdsmInfo> &cdsmData) -> void {
        if (cdsmData != nullptr && cdsmData->reportAddr_ == oldReportAddr.GetAddress()) {
            cdsmData->reportAddr_ = newReportAddr.GetAddress();
            replaced = true;
        }
    });
    return replaced;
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

void CdsmService::UpdateCdsmMemberProfileConnectState(const RawAddress &device, SleConnectState profileState)
{}

void CdsmService::UpdateReportConnectState(const RawAddress &device, int profileState)
{}

void CdsmService::CdsmGetReportedState(const RawAddress &devAddr, int &reportConnectState)
{
    reportConnectState = static_cast<int>(SleConnectState::CONNECTED);
}

REGISTER_CLASS_CREATOR(CdsmService);

namespace CdsmTestMock {
void Reset()
{
    MockGroups().Clear();
    GetAllMemberInfoError() = 0;
    GetReportAddrFail() = false;
}

uint32_t CreateGroup(const std::string &reportAddr, const std::vector<std::string> &members)
{
    std::vector<RawAddress> addrList;
    for (const auto &member : members) {
        addrList.emplace_back(member);
    }
    return CdsmService::GetService()->CdsmCreateGroup(RawAddress(reportAddr), addrList);
}

void SetGetAllMemberInfoError(int32_t errCode)
{
    GetAllMemberInfoError() = errCode;
}

void SetGetReportAddrFail(bool fail)
{
    GetReportAddrFail() = fail;
}

uint32_t GroupCount()
{
    return MockGroups().Size();
}
} // namespace CdsmTestMock
} // namespace Nearlink
} // namespace OHOS
