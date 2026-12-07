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
#ifndef CDSM_API_H
#define CDSM_API_H

#include <stdbool.h>
#include <stdint.h>
#include "cdsm_event.h"
#include "sdf_vector.h"
#include "sdf_addr.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 同地址旧组清理未完成时返回0xFFFFFFFF；不等待清理、不自动创建，调用方可稍后重试。 */
uint32_t NLSTK_CdsmCreateSet(SLE_Addr_S *addr);

void NLSTK_CdsmRemoveSet(uint32_t gid);

void NLSTK_CdsmRecoverMeb(uint32_t gid, uint8_t num, SLE_Addr_S *addr);

/* Service选择本轮初始模式，Stack只执行明确模式。 */
void NLSTK_CdsmStartAdv(SLE_Addr_S *addr, NLSTK_CdsmAdvMode_E mode);

void NLSTK_CdsmStopAdv(SLE_Addr_S *addr);

uint32_t NLSTK_CdsmConnect(SLE_Addr_S *addr);

uint32_t NLSTK_CdsmDisconnect(SLE_Addr_S *addr);

uint32_t NLSTK_CdsmFindGidByAddr(SLE_Addr_S *addr);

SDF_Vector_S *NLSTK_CdsmFindAllAddrByGid(uint32_t gid);

/* 异步注册前复制结构体；eventCbk置NULL可注销Profile回调。 */
void NLSTK_CdsmRegisterCallbacks(const NLSTK_CdsmCallbacks_S *callbacks);

/* 仅调整指定合作集的邀请广播；不缓存通话状态、不遍历其他集合。 */
void NLSTK_CdsmChangeInviteAdvInterval(uint32_t gid, NLSTK_CdsmAdvMode_E mode);

#ifdef __cplusplus
}
#endif

#endif