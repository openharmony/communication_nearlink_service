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

#include <string>

#include "nearlink_dft_local_data.h"

namespace OHOS {
namespace Nearlink {

// 国家码受控桩：本测试二进制内的上报代码取到固定国家码，
// 用于驱动国家码门控的非空分支；库内其余调用方不受影响。
DftLocalDataManager &DftLocalDataManager::GetInstance()
{
    static DftLocalDataManager instance;
    return instance;
}

std::string DftLocalDataManager::GetCountryInfo(bool useCache)
{
    (void)useCache;
    return "CN_460_00";
}
} // namespace Nearlink
} // namespace OHOS
