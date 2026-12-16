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

#ifndef MOCK_SLE_ADAPTER_RECORD_H
#define MOCK_SLE_ADAPTER_RECORD_H

#include <string>
#include <vector>

namespace OHOS {
namespace Nearlink {
namespace TEST {
// 记录 mock 的 SleAdapter::RemovePair 实际入参, 供用例断言删除目标地址
std::vector<std::string> GetMockRemovePairAddrList();
void ClearMockRemovePairAddrList();
// 设置 mock 的 SleAdapter::RemovePair 返回值, 供用例覆盖删除配对失败场景
void SetMockRemovePairResult(bool result);
void ResetMockRemovePairResult();
} // namespace TEST
} // namespace Nearlink
} // namespace OHOS

#endif // MOCK_SLE_ADAPTER_RECORD_H
