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
    CDSM_ADV_STM_RECONFIGURING,
    CDSM_ADV_STM_REMOVING,
    CDSM_ADV_STM_STATE_BUTT,
} CdsmAdvStmState_E;

typedef enum {
    CDSM_ADV_CMD_NONE = 0,
    CDSM_ADV_CMD_ENABLE,
    CDSM_ADV_CMD_DISABLE,
    CDSM_ADV_CMD_REMOVE,
} CdsmAdvCmd_E;

typedef enum {
    CDSM_ADV_STM_START_REQUEST = 0,
    CDSM_ADV_STM_STOP_REQUEST,
    CDSM_ADV_STM_CHANGE_REQUEST,
    CDSM_ADV_STM_ENABLE_RESULT,
    CDSM_ADV_STM_DISABLE_RESULT,
    CDSM_ADV_STM_REMOVE_RESULT,
    CDSM_ADV_STM_TERMINATED,
    CDSM_ADV_STM_TIMEOUT,
    CDSM_ADV_STM_CMD_TIMEOUT,
    CDSM_ADV_STM_EVENT_BUTT,
} CdsmAdvStmEvent_E;

/* 状态和目标模式只由CP线程修改；改频请求到达即进入RECONFIGURING。 */
typedef struct {
    CdsmAdvStmState_E state;
    NLSTK_CdsmAdvMode_E mode;       // 当前已提交的广播模式
    NLSTK_CdsmAdvMode_E targetMode; // 当前重配置或待启动新轮次使用的最新模式
    /*
     * 本轮邀请广播进行期间，是否已经决定结束并进入收尾。
     * 普通改频延续同一轮，不改变这个决定；一旦决定结束，后续改频不能撤销，收尾完成后清零。
     */
    bool isStartPending;            // STOPPING或REMOVING期间收到Start，当前轮次清理完成后开启新一轮
    CdsmAdvCmd_E pendingCmd;        // 在途命令类型，用于区分超时来源
    bool isTimerExpired;            // 本轮窗口定时器是否已到期
} CdsmAdvStmContext_S;

typedef struct {
    CdsmAdvStmEvent_E what;
    NLSTK_CdsmAdvMode_E mode;
    uint32_t result;
} CdsmAdvStmParam_S;

struct CdsmCoopSet;
/* 以下接口以及生命周期定时器回调均在CP线程执行；跨线程入口保留在cdsm_api.c。 */
/* 初始化未持有广播资源的上下文和默认模式。 */
void CdsmAdvStmInit(struct CdsmCoopSet *coopSet);

/* 事件收尾可能释放待删除的coopSet，返回后调用方不能假定该对象仍有效。 */
bool CdsmAdvStmCall(struct CdsmCoopSet *coopSet, CdsmAdvStmParam_S event);
/* 模块关闭时取消生命周期定时器；单个集合删除须先等待状态机完成停播和清理。 */
void CdsmAdvStmReset(struct CdsmCoopSet *coopSet);

bool CdsmStartAdv(SLE_Addr_S *addr, NLSTK_CdsmAdvMode_E mode);
bool CdsmStopAdv(struct CdsmCoopSet *coopSet);
void CdsmChangeAdvInterval(uint32_t gid, NLSTK_CdsmAdvMode_E mode);

void CdsmInviteAdvTimeoutCbk(void *arg);
void CdsmAdvCmdTimeoutCbk(void *arg);

#ifdef __cplusplus
}
#endif

#endif
