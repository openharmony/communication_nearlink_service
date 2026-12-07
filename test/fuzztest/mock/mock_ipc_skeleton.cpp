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

#include "ipc_skeleton.h"

#include "log.h"

namespace OHOS {
constexpr int32_t MOCK_UID_RESOURCE_MANAGER = 7680;
constexpr uint32_t MOCK_TOKEN_ID = 0;
constexpr uint64_t MOCK_FULL_TOKEN_ID = 0;

int32_t IPCSkeleton::GetCallingAppUid()
{
    HILOGI("Enter");
    return MOCK_UID_RESOURCE_MANAGER;
}

uint32_t IPCSkeleton::GetCallingTokenID()
{
    HILOGI("Enter");
    return MOCK_TOKEN_ID;
}

uint64_t IPCSkeleton::GetCallingFullTokenID()
{
    HILOGI("Enter");
    return MOCK_FULL_TOKEN_ID;
}

}  // namespace OHOS
