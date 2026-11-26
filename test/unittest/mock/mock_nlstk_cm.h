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

#ifndef MOCK_NLSTK_CM_H
#define MOCK_NLSTK_CM_H

#include <cstdint>

// 连接参数更新请求结果注入：true 返回成功，false 返回失败，默认失败对齐无芯片环境
void MockNlstkCmSetUpdateParamResult(bool success);

// 连接参数更新请求被调用次数
uint32_t MockNlstkCmGetUpdateParamCalls();

// 恢复默认结果并清零计数
void MockNlstkCmResetInjection();

#endif // MOCK_NLSTK_CM_H
