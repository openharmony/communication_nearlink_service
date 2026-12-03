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

#ifndef MOCK_NLSTK_HID_H
#define MOCK_NLSTK_HID_H

#include <cstddef>
#include <cstdint>

// HID 信息查询注入：成功时按参数构造描述符，可挂释放回调；默认失败返回空指针
void MockNlstkHidSetInformationResult(bool success, uint8_t descType, uint16_t descLen, bool attachFreeFunc);

// HID 已连接设备查询注入：成功时按数量构造地址数组，可挂释放回调；默认失败返回空指针
void MockNlstkHidSetConnectedDevicesResult(bool success, size_t deviceNum, bool attachFreeFunc);

// 两类查询的释放回调被调用次数
int MockNlstkHidGetInformationFreeCalls();
int MockNlstkHidGetConnectedFreeCalls();

// 恢复默认失败结果并清零计数
void MockNlstkHidResetInjection();

#endif // MOCK_NLSTK_HID_H
