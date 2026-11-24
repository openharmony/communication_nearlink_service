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
#ifndef CDSM_ADV_STM_H
#define CDSM_ADV_STM_H

#include <stdbool.h>
#include <stdint.h>
#include "cdsm_event.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CDSM_ADV_STM_IDLE = 0,
    CDSM_ADV_STM_STARTING,
    CDSM_ADV_STM_RUNNING,
    CDSM_ADV_STM_STOPPING,
    CDSM_ADV_STM_REMOVING,
    CDSM_ADV_STM_STATE_BUTT,
} CdsmAdvStmState_E;

typedef enum {
    CDSM_ADV_STM_START_REQUEST = 0,
    CDSM_ADV_STM_STOP_REQUEST,
    CDSM_ADV_STM_CHANGE_REQUEST,
    CDSM_ADV_STM_ENABLE_RESULT,
    CDSM_ADV_STM_DISABLE_RESULT,
    CDSM_ADV_STM_REMOVE_RESULT,
    CDSM_ADV_STM_TERMINATED,
    CDSM_ADV_STM_TIMEOUT,
    CDSM_ADV_STM_REQUEST_TIMEOUT,
    CDSM_ADV_STM_EVENT_BUTT,
} CdsmAdvStmEvent_E;

#define CDSM_ADV_STM_RETRY_MAX 2

/* 状态和目标模式只由CP线程上的邀请广播状态机修改。 */
typedef struct {
    CdsmAdvStmState_E state;
    NLSTK_CdsmAdvMode_E mode;       // 当前提交的广播模式
    NLSTK_CdsmAdvMode_E targetMode; // 通话变化时合并为最新目标模式
    bool wantRunning;              // Stop/90秒到期后保持false，直到本轮结束
    uint8_t retryCount;           // 快速恢复次数，超过上限后饱和并使用低频恢复
    bool removeFailed;            // 已收到移除失败结果，可以重试遗留BUSY标记的节点
    uint64_t deadlineMs;           // 本轮邀请的固定截止时间，改周期不延长
} CdsmAdvStmContext_S;

typedef struct {
    CdsmAdvStmEvent_E what;
    NLSTK_CdsmAdvMode_E mode;
    uint32_t result;
} CdsmAdvStmParam_S;

struct CdsmCoopSet;
/* 以下接口以及定时器回调均在CP线程执行；跨线程入口保留在cdsm_api.c。 */
/* 仅初始化尚未持有广播资源的上下文，不取消定时器、不上报状态。 */
void CdsmAdvStmInit(struct CdsmCoopSet *coopSet);

bool CdsmAdvStmCall(struct CdsmCoopSet *coopSet, CdsmAdvStmParam_S event);
/* 模块关闭时取消定时器；单个集合删除须先等待状态机完成停播和清理。 */
void CdsmAdvStmReset(struct CdsmCoopSet *coopSet);

bool CdsmStartAdv(SLE_Addr_S *addr, NLSTK_CdsmAdvMode_E mode);
bool CdsmStopAdv(struct CdsmCoopSet *coopSet);
void CdsmChangeAdvInterval(uint32_t gid, NLSTK_CdsmAdvMode_E mode);

bool CdsmStartInviteAdvTimer(struct CdsmCoopSet *coopSet);
void CdsmDelInviteAdvTimer(struct CdsmCoopSet *coopSet);
void CdsmInviteAdvTimeoutCbk(void *arg);
void CdsmAdvRequestTimeoutCbk(void *arg);

#ifdef __cplusplus
}
#endif

#endif
