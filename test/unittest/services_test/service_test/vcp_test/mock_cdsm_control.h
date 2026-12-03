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

#ifndef MOCK_CDSM_CONTROL_H
#define MOCK_CDSM_CONTROL_H

#include <cstdint>
#include <string>
#include <vector>

namespace OHOS {
namespace Nearlink {
namespace CdsmTestMock {
// 测试目的：合作集 mock 的组态与故障注入控制口——用例经此铺组/注入失败/复原，
// 使产品侧合作集分支（合作/非合作、成员下发、上报地址成败）可确定性驱动。
void Reset();
uint32_t CreateGroup(const std::string &reportAddr, const std::vector<std::string> &members);
void SetGetAllMemberInfoError(int32_t errCode);
void SetGetReportAddrFail(bool fail);
uint32_t GroupCount();
} // namespace CdsmTestMock
} // namespace Nearlink
} // namespace OHOS

#endif // MOCK_CDSM_CONTROL_H
