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

#ifndef SERVER_TEST_PROFILE_REGISTRY_H
#define SERVER_TEST_PROFILE_REGISTRY_H

#include <string>

#include "SleInterfaceProfile.h"

namespace OHOS {
namespace Nearlink {
namespace TEST {
// 将 profile 服务测试替身注册进产品注册表; 其余编译单元一律经本头文件访问, 产品注册表源文件只编译一次
void SetProfileService(const std::string &name, SleInterfaceProfile *profile);
// 清除指定 profile 注册条目, 不删除对象
void ClearProfileService(const std::string &name);
} // namespace TEST
} // namespace Nearlink
} // namespace OHOS

#endif // SERVER_TEST_PROFILE_REGISTRY_H
