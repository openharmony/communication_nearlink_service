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

#ifndef MOCK_NLSTK_SSAP_H
#define MOCK_NLSTK_SSAP_H

#include <cstdint>
#include <vector>

#include "nlstk_ssap_app_server.h"

// 适配层 AddService 传入参数的镜像记录，供用例校验服务/属性 type 与 uuid 的转换结果
struct MockNlstkSsapAddedService {
    NLSTK_SsapUuid_S serviceUuid {};
    NLSTK_SsapItemType_E serviceType {};
    std::vector<NLSTK_SsapUuid_S> propertyUuids;
    std::vector<NLSTK_SsapItemType_E> propertyTypes;
};

// 返回该 appId 最近一次 AddService 的记录，无记录返回 nullptr
const MockNlstkSsapAddedService *MockNlstkSsapGetLastAddedService(int32_t appId);

// 注入取服务列表接口的返回：数组、数量与释放回调，默认关闭保持空结果
void MockNlstkSsapSetClientServicesResult(bool success, bool attachFreeFunc, uint16_t serviceNum);

// 取服务列表注入的释放回调被调用次数
int MockNlstkSsapGetClientFreeCallCount();

// 关闭注入并清零释放回调计数
void MockNlstkSsapResetClientServicesResult();

#endif // MOCK_NLSTK_SSAP_H
