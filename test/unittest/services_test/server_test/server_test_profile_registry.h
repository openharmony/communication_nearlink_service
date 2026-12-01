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

namespace OHOS {
namespace Nearlink {
namespace TEST {
// 在产品类工厂登记 profile 测试替身的创建函数（同名后写胜出，随产品公开创建流程生效），
// 本目录不编入任何产品源文件；其余编译单元一律经本头文件访问
void SetTestProfileCreator(const std::string &name, void *(*creator)());
// 经产品公开创建流程创建全部 profile（被覆盖的名字产出测试替身），供用例SetUp重建干净实例
void RecreateTestProfileServices();
// 清空 profile 注册表（产品公开接口），供服务缺失腿构造查询落空
void ClearTestProfileServices();
// 设置管理器全局开关状态（实现在编入管理器源的测试编译单元），门禁前置后供各套对齐状态前提
void SetTestSleState(int32_t state);
} // namespace TEST
} // namespace Nearlink
} // namespace OHOS

#endif // SERVER_TEST_PROFILE_REGISTRY_H
