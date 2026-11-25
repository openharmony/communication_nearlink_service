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

#include "server_test_profile_registry.h"

#include "ClassCreator.h"
#include "ProfileServiceManager.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {
void SetTestProfileCreator(const std::string &name, void *(*creator)())
{
    ClassFactory::RegisterClass(name, creator);
}

void RecreateTestProfileServices()
{
    // 先释放上一轮实例再重建, 避免重复叠实例
    ProfileServiceManager::GetInstance().Stop();
    ProfileServiceManager::GetInstance().CreateSleProfileServices();
}

void ClearTestProfileServices()
{
    ProfileServiceManager::GetInstance().Stop();
}
} // namespace TEST
} // namespace Nearlink
} // namespace OHOS
