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

#ifndef MOCK_NLSTK_HADM_H
#define MOCK_NLSTK_HADM_H

#include <cstdint>

// 测距启动结果注入：true 走成功回报，false 走失败回报
void MockNlstkHadmSetSoundingStartResult(bool success);

// 测距停止结果注入
void MockNlstkHadmSetSoundingStopResult(bool success);

// 测距状态查询结果注入：查询是否成功与状态值
void MockNlstkHadmSetSoundingStateResult(bool success, uint8_t state);

// 正在测距的地址数量注入：大于零时首个地址槽填入固定地址
void MockNlstkHadmSetSoundingAddrCount(uint32_t count);

// 启动/停止接口被调用次数
uint32_t MockNlstkHadmGetStartCalls();
uint32_t MockNlstkHadmGetStopCalls();

// 恢复默认注入并清零计数
void MockNlstkHadmResetInjection();

#endif // MOCK_NLSTK_HADM_H
