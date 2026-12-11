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

#include <cstring>
#include <stdlib.h>
#include <deque>
#include <map>
#include <set>
#include <vector>
#include "securec.h"
#include "gtest/gtest.h"
#include "sdf_mem.h"
#include "cpfwk_log.h"
#include "nlstk_public_define.h"
#include "nlstk_cfgdb.h"

#include "stack_schedule_mock.h"
#include "stack_schedule_stub.h"
#include "stack_cm_mock.h"
#include "stack_cm_stub.h"
#include "stack_dtap_mock.h"
#include "stack_dtap_stub.h"

#include "dtap_tcid.h"
#include "ssap_link.h"
#include "ssap_manager.h"
#include "ssaps_service.h"
#include "ssapc_cache.h"
#include "devd_local.h"
#include "devd_tbl.h"

#include "cm_logic_link_api.h"

#include "cdsm_api.h"
#include "cdsm_encp.h"
#include "cdsm.h"
#include "cdsm_tbl.h"
#include "cdsm_adv_stm.h"
#include "cdsm_adv_adapter.h"
#include "devd_adv.h"
#include "devd_cbk.h"
#include "dli_cmd.h"
#include "sm_algos.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS;

static uint16_t g_lcid = 0;

static SLE_Addr_S g_addr1 = {.type = PUBLIC_ADDRESS, .addr = {0x01, 0x01, 0x02, 0x02, 0x03, 0x03}};
static SLE_Addr_S g_addr2 = {.type = PUBLIC_ADDRESS, .addr = {0x03, 0x03, 0x04, 0x04, 0x05, 0x05}};
static uint8_t g_addrConnState = CDSM_EVENT_DISCONNECT;
static NLSTK_SsapUuid_S g_cdsmUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x06, 0x00};
static NLSTK_SsapUuid_S g_keyInfoUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00};
static NLSTK_SsapUuid_S g_memNumUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x10, 0x01};
static NLSTK_SsapUuid_S g_coopsetRoleUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x10, 0x02};
static NLSTK_SsapUuid_S g_discoverModUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x10, 0x03};
static NLSTK_SsapUuid_S g_serviceTableUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x10, 0x04};
static NLSTK_SsapUuid_S g_memberAddrUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x10, 0x7A};
static NLSTK_SsapUuid_S g_keyUuid = {0x37, 0xBE, 0xA8, 0x80, 0xFC, 0x70, 0x11, 0xEA,
    0xB7, 0x20, 0x00, 0x00, 0x00, 0x00, 0x10, 0x79};

static void Stub_CdsmEventCbk(NLSTK_CdsmEvent_S *event)
{
    for (int i = 0; i < event->num; i++) {
        if (memcmp(&event->memInfo[i].addr, &g_addr1, sizeof(SLE_Addr_S)) == 0) {
            g_addrConnState = event->memInfo[i].state;
        }
    }
}

class CDSM_TEST : public testing::Test {
public:
    NiceMock<ScheduleMock> scheduleMock;
    NiceMock<CmMock> cmMock;
    NiceMock<DtapMock> dtapMock;
protected:
    void SetUp() override
    {
        // 步骤1：初始化桩函数
        TEST_ScheduleInit();
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(TEST_SchedulePostTaskStub);
        EXPECT_CALL(scheduleMock, SchedulePostTaskBlocked).WillRepeatedly(TEST_SchedulePostTaskBlockedStub);
        EXPECT_CALL(scheduleMock, ScheduleTimerAdd).WillRepeatedly(TEST_ScheduleTimerAddStub);
        EXPECT_CALL(scheduleMock, ScheduleTimerDel).WillRepeatedly(TEST_ScheduleTimerDelStub);

        TEST_CM_Init();
        EXPECT_CALL(cmMock, CM_RegLogicLinkListener).WillRepeatedly(TEST_CM_RegLogicLinkListener);
        EXPECT_CALL(cmMock, CM_UnRegLogicLinkListener).WillRepeatedly(TEST_CM_UnRegLogicLinkListener);

        EXPECT_CALL(dtapMock, DTAP_RegisterDataRecvCb).WillRepeatedly(TEST_DTAP_RegisterDataRecvCb);
        EXPECT_CALL(dtapMock, DTAP_UnregisterDataRecvCb).WillRepeatedly(TEST_DTAP_UnregisterDataRecvCb);
        EXPECT_CALL(dtapMock, DTAP_DataSend).WillRepeatedly(TEST_DTAP_DataSend);


        // 步骤2：初始化SSAP模块
        SSAP_Init();
        
        // 步骤3：使能cdsm模块
        g_addrConnState = CDSM_EVENT_DISCONNECT;
        CdsmInit();
        DevdLocalDeviceInit();
        NLSTK_CdsmCallbacks_S callbacks = {Stub_CdsmEventCbk};
        NLSTK_CdsmRegisterCallbacks(&callbacks);
    }

    void TearDown() override
    {
        // 步骤4：去使能cdsm模块
        DevdLocalDeviceDeInit();
        CdsmDeInit();

        // 步骤5：去初始化SSAP模块
        SSAP_DeInit();

        // 步骤6：清理桩函数
        TEST_StackScheduleDeInit();
        TEST_CM_DeInit();
    }
};

/**
 * @test CDSM_CREATE_001
 * @brief 此测试用例用于验证创建合作集与添加设备。
 *
 * @details
 * 此用例将按照如下步骤进行：
 * 1. 创建合作集
 * 2. 合作集添加设备
 * 3. 删除合作集
 *
 * @pre
 * - SSAP模块已初始化。
 * - CDSM子模块已初始化。
 *
 * @post
 * - 预期结果：合作集设备成员数量查询正确。
 */
TEST_F(CDSM_TEST, CDSM_CREATE_001)
{
    uint32_t gid = NLSTK_CdsmCreateSet(&g_addr1);
    EXPECT_TRUE(gid != 0xFFFFFFFF);

    SDF_Vector_S *vector = NLSTK_CdsmFindAllAddrByGid(gid);
    ASSERT_TRUE(vector != NULL);
    EXPECT_EQ(vector->size, 1);
    SDF_DestroyVector(vector);

    NLSTK_CdsmRecoverMeb(gid, 1, &g_addr2);
    vector = NLSTK_CdsmFindAllAddrByGid(gid);
    EXPECT_EQ(vector->size, 2);
    SDF_DestroyVector(vector);

    uint32_t findGid = NLSTK_CdsmFindGidByAddr(&g_addr1);
    EXPECT_EQ(findGid, gid);

    NLSTK_CdsmRemoveSet(gid);
    vector = NLSTK_CdsmFindAllAddrByGid(gid);
    EXPECT_EQ(vector->size, 0);
    SDF_DestroyVector(vector);
}

static void STUB_CacheCdsmService()
{
    SsapCacheServInfo_S serv = {0};
    serv.handle = 0x10;
    serv.endHandle = 0x17;
    serv.serviceType = ITEM_TYPE_STD_PRIMARY_SERVICE;
    memcpy_s(&serv.uuid, sizeof(NLSTK_SsapUuid_S), &g_cdsmUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCacheServ(&g_addr1, &serv);

    NLSTK_SsapPrty_S keyInfoProp = {0};
    keyInfoProp.handle = 0x11;
    memcpy_s(&keyInfoProp.uuid, sizeof(NLSTK_SsapUuid_S), &g_keyInfoUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCachePrty(&g_addr1, &keyInfoProp);

    NLSTK_SsapPrty_S memNumProp = {0};
    memNumProp.handle = 0x12;
    memcpy_s(&memNumProp.uuid, sizeof(NLSTK_SsapUuid_S), &g_memNumUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCachePrty(&g_addr1, &memNumProp);

    NLSTK_SsapPrty_S coopsetRoleProp = {0};
    coopsetRoleProp.handle = 0x13;
    memcpy_s(&coopsetRoleProp.uuid, sizeof(NLSTK_SsapUuid_S), &g_coopsetRoleUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCachePrty(&g_addr1, &coopsetRoleProp);

    NLSTK_SsapPrty_S discoverModProp = {0};
    discoverModProp.handle = 0x14;
    memcpy_s(&discoverModProp.uuid, sizeof(NLSTK_SsapUuid_S), &g_discoverModUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCachePrty(&g_addr1, &discoverModProp);

    NLSTK_SsapPrty_S serviceTableProp = {0};
    serviceTableProp.handle = 0x15;
    memcpy_s(&serviceTableProp.uuid, sizeof(NLSTK_SsapUuid_S), &g_serviceTableUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCachePrty(&g_addr1, &serviceTableProp);

    NLSTK_SsapPrty_S memberAddrProp = {0};
    memberAddrProp.handle = 0x16;
    memcpy_s(&memberAddrProp.uuid, sizeof(NLSTK_SsapUuid_S), &g_memberAddrUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCachePrty(&g_addr1, &memberAddrProp);

    NLSTK_SsapPrty_S keyProp = {0};
    keyProp.handle = 0x17;
    memcpy_s(&keyProp.uuid, sizeof(NLSTK_SsapUuid_S), &g_keyUuid, sizeof(NLSTK_SsapUuid_S));
    SsapcCachePrty(&g_addr1, &keyProp);

    SsapcCacheServMemberDiscFinish(&g_addr1, FIND_STRUCTURE_TYPE_PROPERTY, 0x17);
    SsapcCacheServDiscFinish(&g_addr1);
}

static uint8_t g_readKeyInfoRsp[] = {0x09, 0x03, 0x01, 0x02};
static uint8_t g_readMemNumRsp[] = {0x09, 0x03, 0x02};
static uint8_t g_readAddrRsp[] = {0x09, 0x03, 0x01, 0x00, 0x7C, 0x50, 0x22, 0x19, 0x01, 0x00};
static uint8_t g_readKeyRsp[] = {0x09, 0x03, 0xA3, 0xD8, 0x21, 0x9E, 0xD8, 0x5C, 0xAA, 0xAA,
    0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};

/**
 * @test CDSM_CONNECT_001
 * @brief 此测试用例用于验证创建合作集与添加设备。
 *
 * @details
 * 此用例将按照如下步骤进行：
 * 1. 创建合作集
 * 2. 合作集添加设备
 * 3. 删除合作集
 *
 * @pre
 * - SSAP模块已初始化。
 * - CDSM子模块已初始化。
 *
 * @post
 * - 预期结果：合作集设备成员数量查询正确。
 */
TEST_F(CDSM_TEST, CDSM_CONNECT_001)
{
    // 完成建链
    CM_LogicLinkState_S linkState = {.lcid = 0, .result = 0,};
    (void)memcpy_s(&linkState.addr, sizeof(SLE_Addr_S), &g_addr1, sizeof(SLE_Addr_S));
    TEST_CM_CreateLogicLink(CM_MODULE_SSAP, &linkState);

    uint32_t gid = NLSTK_CdsmCreateSet(&g_addr1);
    NLSTK_CdsmRecoverMeb(gid, 1, &g_addr2);
    STUB_CacheCdsmService();

    NLSTK_CdsmConnect(&g_addr1);

    // 模拟收到init初始报文
    TEST_DTAP_SSAP_RevcInitPkt(0);
    TEST_DTAP_RecDataWithPkt(0, TCID_SLE_SMTC, g_readKeyInfoRsp, sizeof(g_readKeyInfoRsp));
    TEST_DTAP_RecDataWithPkt(0, TCID_SLE_SMTC, g_readMemNumRsp, sizeof(g_readMemNumRsp));
    TEST_DTAP_RecDataWithPkt(0, TCID_SLE_SMTC, g_readAddrRsp, sizeof(g_readAddrRsp));
    TEST_DTAP_RecDataWithPkt(0, TCID_SLE_SMTC, g_readKeyRsp, sizeof(g_readKeyRsp));
    EXPECT_EQ(g_addrConnState, CDSM_EVENT_CONNECT);

    NLSTK_CdsmDisconnect(&g_addr1);
    CM_LogicLinkState_S linkState2 = {.lcid = 0, .result = 2,};
    (void)memcpy_s(&linkState2.addr, sizeof(SLE_Addr_S), &g_addr1, sizeof(SLE_Addr_S));
    TEST_CM_CreateLogicLink(CM_MODULE_SSAP, &linkState2);
    EXPECT_EQ(g_addrConnState, CDSM_EVENT_DISCONNECT);
}

class CDSM_INVITE_ADV_TEST : public CDSM_TEST {
protected:
    struct PendingTask {
        SDF_WorkCb cb;
        void *arg;
        SDF_FreeWorkArg freeCb;
    };
    NLSTK_SmCryptoAlgoFuncs_S previousCryptoFuncs = {};
    std::deque<PendingTask> tasks;
    std::map<int, SDF_TimerParam> timers;
    std::vector<int> deletedTimers;
    std::set<uint8_t> handles;
    int nextTimer = 100;
    int startRequests = 0;
    int stopRequests = 0;
    int removeRequests = 0;
    uint32_t lastInterval = 0;
    std::vector<uint8_t> lastAdvPayload;
    std::vector<uint8_t> lastScanRspPayload;
    bool failStart = false;
    uint32_t startFailureResult = NLSTK_ERRCODE_FAIL;
    bool failStop = false;
    bool failRemove = false;
    bool failLifetimeTimer = false;

    void SetUp() override
    {
        CDSM_TEST::SetUp();
        previousCryptoFuncs = *SmGetAlgoFuncs();
        SmGetAlgoFuncs()->randNumFunc = [](uint8_t *out, uint8_t len) -> bool {
            return memset_s(out, len, 0x12, len) == EOK;
        };
        SmGetAlgoFuncs()->derivedKeyFunc = [](NLSTK_SmDerivedMac_S *, uint8_t *out, uint8_t len) -> bool {
            return memset_s(out, len, 0x34, len) == EOK;
        };
        EXPECT_CALL(scheduleMock, ScheduleTimerAdd).WillRepeatedly([this](int *handle, SDF_TimerParam *param) {
            if (param->callback == CdsmInviteAdvTimeoutCbk && failLifetimeTimer) {
                return static_cast<uint32_t>(NLSTK_ERRCODE_FAIL);
            }
            *handle = nextTimer++;
            timers[*handle] = *param;
            return static_cast<uint32_t>(SDF_OK);
        });
        EXPECT_CALL(scheduleMock, ScheduleTimerDel).WillRepeatedly([this](int handle) {
            deletedTimers.push_back(handle);
            timers.erase(handle);
        });

        // Keep API tasks queued; command submission and Controller completion are independent.
        EXPECT_CALL(scheduleMock, SchedulePostTask).WillRepeatedly(
            [this](SDF_WorkCb cb, void *arg, SDF_FreeWorkArg freeCb) -> uint32_t {
                uint32_t ret = NLSTK_ERRCODE_SUCCESS;
                if (cb == DevdSetAdvParam) {
                    ++startRequests;
                    auto params = static_cast<DevdSetAdvParams_S *>(arg);
                    lastInterval = params->param.basic.advMinInterval;
                    if (params->data.advData != nullptr && params->data.scanRspData != nullptr) {
                        lastAdvPayload.assign(params->data.advData, params->data.advData + params->data.advDataLen);
                        lastScanRspPayload.assign(params->data.scanRspData,
                            params->data.scanRspData + params->data.scanRspDataLen);
                    }
                    handles.insert(params->param.handle);
                    ret = failStart ? startFailureResult : NLSTK_ERRCODE_SUCCESS;
                    if (!failStart) {
                        auto node = DevdGetAdvNode(params->param.handle, DEVD_ADV_LIST);
                        if (node != nullptr) {
                            node->status = DEVD_SLE_STATUS_ENABLE_ADV;
                        }
                    }
                } else if (cb == DevdEnableAdv) {
                    ++stopRequests;
                    ret = failStop ? NLSTK_ERRCODE_FAIL : NLSTK_ERRCODE_SUCCESS;
                    if (!failStop) {
                        auto enable = static_cast<NLSTK_DevdSetAdvEnable_S *>(arg);
                        auto node = DevdGetAdvNode(enable->advHandle, DEVD_ADV_LIST);
                        if (node != nullptr) {
                            EXPECT_EQ(node->status, DEVD_SLE_STATUS_IDLE);
                            node->status = DEVD_SLE_STATUS_DISABLE_ADV;
                        }
                    }
                } else if (cb == DevdRemoveAdv) {
                    ++removeRequests;
                    ret = failRemove ? NLSTK_ERRCODE_FAIL : NLSTK_ERRCODE_SUCCESS;
                    if (!failRemove) {
                        auto handle = static_cast<uint8_t *>(arg);
                        auto node = DevdGetAdvNode(*handle, DEVD_ADV_LIST);
                        if (node != nullptr) {
                            node->status = DEVD_SLE_STATUS_REMOVE_ADV;
                        }
                    }
                } else {
                    tasks.push_back({cb, arg, freeCb});
                    return NLSTK_ERRCODE_SUCCESS;
                }
                if (freeCb != nullptr) {
                    freeCb(arg);
                }
                return ret;
            });
        NLSTK_CdsmCallbacks_S callbacks = {Stub_CdsmEventCbk};
        NLSTK_CdsmRegisterCallbacks(&callbacks);
    }

    void DrainTasks()
    {
        size_t count = 0;
        while (!tasks.empty() && count++ < 1000) {
            auto task = tasks.front();
            tasks.pop_front();
            if (task.cb != nullptr) {
                task.cb(task.arg);
            }
            if (task.freeCb != nullptr) {
                task.freeCb(task.arg);
            }
        }
        EXPECT_TRUE(tasks.empty());
    }

    void EmitEvent(uint8_t handle, uint8_t event, uint8_t result = NLSTK_ERRCODE_SUCCESS)
    {
        auto node = DevdGetAdvNode(handle, DEVD_ADV_LIST);
        ASSERT_NE(node, nullptr);
        ASSERT_NE(node->cbk, nullptr);
        DLI_AdvCbkContext context = {};
        context.advHandle = handle;
        if (event == DEVD_CBK_EVENT_ENABLE_ADV || event == DEVD_CBK_EVENT_DISABLE_ADV) {
            node->status = event == DEVD_CBK_EVENT_ENABLE_ADV ?
                DEVD_SLE_STATUS_ENABLE_ADV : DEVD_SLE_STATUS_DISABLE_ADV;
            DevdEnableAdvCbk(&context, result, nullptr);
            DrainTasks();
            return;
        }
        if (event == DEVD_CBK_EVENT_REMOVE_ADV) {
            DevdRemoveAdvCbk(&context, result, nullptr);
            DrainTasks();
            return;
        }
        if (event == DEVD_CBK_EVENT_TERMINATED_ADV) {
            DevdAdvTerminatedEvent_S terminated = {};
            terminated.status = result;
            terminated.advHandle = handle;
            DLI_ExecuteCmdRetParam cmdRes = {};
            cmdRes.size = sizeof(terminated);
            cmdRes.eventParameter = &terminated;
            // DLI把事件status原样传给DEVD；使用真实入口，保留DEVD的成功校验和状态更新。
            DevdAdvTerminatedCbk(nullptr, result, &cmdRes);
            DrainTasks();
            return;
        }
        NLSTK_DevdAdvCbkParam_S param = {};
        param.advHandle = handle;
        param.event = event;
        param.result = result;
        node->cbk(&param);

        DrainTasks();
    }

    void FireTimer(int handle)
    {
        auto iter = timers.find(handle);
        ASSERT_NE(iter, timers.end());
        auto param = iter->second;
        timers.erase(iter);
        param.callback(param.args);
        DrainTasks();
    }

    CdsmCoopSet_S *CreateGroup()
    {
        uint32_t gid = NLSTK_CdsmCreateSet(&g_addr1);
        NLSTK_CdsmRecoverMeb(gid, 1, &g_addr2);
        DrainTasks();
        auto set = CdsmFindCoopSetById(gid);
        if (set != nullptr) {
            set->algoId = CDSM_AES_CMAC;
        }
        return set;
    }

    void StartGroup(CdsmCoopSet_S *set, bool complete = true,
        NLSTK_CdsmAdvMode_E mode = CDSM_ADV_MODE_DEFAULT)
    {
        NLSTK_CdsmStartAdv(&g_addr1, mode);
        DrainTasks();
        ASSERT_NE(set->advHandle, INVALID_ADV_HANDLE);
        if (complete) {
            EmitEvent(set->advHandle, DEVD_CBK_EVENT_ENABLE_ADV);
        }
    }

    void ChangeMode(NLSTK_CdsmAdvMode_E mode)
    {
        auto set = CdsmFindCoopSetByAddr(&g_addr1);
        ASSERT_NE(set, nullptr);
        NLSTK_CdsmChangeInviteAdvInterval(mode);
        DrainTasks();
    }

    void StopGroup()
    {
        NLSTK_CdsmStopAdv(&g_addr2);
        DrainTasks();
    }

    // 释放所有残留广播节点：包括未走到参数下发、因此不在handles里的句柄。
    void DrainAdvNodes()
    {
        DevdAdvNode_S *node = nullptr;
        DevdAdvNode_S *nextNode = nullptr;
        SDF_DListElmSafeForeach(node, nextNode, DEVD_ADV_LIST, entry) {
            EmitEvent(node->handle, DEVD_CBK_EVENT_REMOVE_ADV);
        }
    }

    void TearDown() override
    {
        failStart = failStop = failRemove = failLifetimeTimer = false;
        DrainTasks();
        CdsmClearSet();
        DrainTasks();
        for (uint8_t handle : handles) {
            auto node = DevdGetAdvNode(handle, DEVD_ADV_LIST);
            if (node == nullptr) {
                continue;
            }
            if (node->advStatus == ADV_ENABLED || node->advStatus == DEVD_CBK_EVENT_ENABLE_ADV) {
                EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
            }
            EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
        }
        DrainAdvNodes();
        // 广播实例数有默认上限，残留节点会让后续用例拿不到句柄，这里同时作为泄漏检查。
        EXPECT_EQ(SDF_DListCount(DEVD_ADV_LIST), 0u);
        *SmGetAlgoFuncs() = previousCryptoFuncs;
        CDSM_TEST::TearDown();
        EXPECT_TRUE(timers.empty());
        EXPECT_TRUE(tasks.empty());
    }
};

TEST_F(CDSM_INVITE_ADV_TEST, LifecycleUsesControllerResults)
{
    CP_LOG_INFO("[UT_CDSM] start: LifecycleUsesControllerResults");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(startRequests, 0);
    DrainTasks();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    StopGroup();
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: LifecycleUsesControllerResults");
}

TEST_F(CDSM_INVITE_ADV_TEST, DuplicateStartPreservesLifetime)
{
    CP_LOG_INFO("[UT_CDSM] start: DuplicateStartPreservesLifetime");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto timer = set->timer;
    const auto handle = set->advHandle;
    NLSTK_CdsmStartAdv(&g_addr2, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(set->timer, timer);
    CP_LOG_INFO("[UT_CDSM] end: DuplicateStartPreservesLifetime");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopBeforeStartTaskAndCallbackIsRetained)
{
    CP_LOG_INFO("[UT_CDSM] start: StopBeforeStartTaskAndCallbackIsRetained");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    NLSTK_CdsmStopAdv(&g_addr2);
    DrainTasks();
    EXPECT_EQ(stopRequests, 0);
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: StopBeforeStartTaskAndCallbackIsRetained");
}

TEST_F(CDSM_INVITE_ADV_TEST, ModeChangeKeepsLifetime)
{
    CP_LOG_INFO("[UT_CDSM] start: ModeChangeKeepsLifetime");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto timer = set->timer;
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(lastInterval, 0x320u);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(set->timer, timer);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    EXPECT_EQ(set->timer, timer);
    CP_LOG_INFO("[UT_CDSM] end: ModeChangeKeepsLifetime");
}

TEST_F(CDSM_INVITE_ADV_TEST, ModeChangeDuringStartUsesLatestTarget)
{
    CP_LOG_INFO("[UT_CDSM] start: ModeChangeDuringStartUsesLatestTarget");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(stopRequests, 0);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    EXPECT_EQ(startRequests, 2);
    CP_LOG_INFO("[UT_CDSM] end: ModeChangeDuringStartUsesLatestTarget");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopPreventsModeChangeRestart)
{
    CP_LOG_INFO("[UT_CDSM] start: StopPreventsModeChangeRestart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(CDSM_ADV_MODE_LONG);
    StopGroup();
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: StopPreventsModeChangeRestart");
}

TEST_F(CDSM_INVITE_ADV_TEST, NewStartDuringReconfigureStopWaitsForCleanup)
{
    CP_LOG_INFO("[UT_CDSM] start: NewStartDuringReconfigureStopWaitsForCleanup");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    StopGroup();
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_TRUE(set->advStm.isStartPending);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 2);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 2);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 3);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(startRequests, 3);
    CP_LOG_INFO("[UT_CDSM] end: NewStartDuringReconfigureStopWaitsForCleanup");
}

TEST_F(CDSM_INVITE_ADV_TEST, LifetimeDuringReconfigureWaitsForEnableThenStops)
{
    CP_LOG_INFO("[UT_CDSM] start: LifetimeDuringReconfigureWaitsForEnableThenStops");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    FireTimer(set->timer);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 2);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 2);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: LifetimeDuringReconfigureWaitsForEnableThenStops");
}

TEST_F(CDSM_INVITE_ADV_TEST, ModeChangeDuringReconfigureKeepsInvitationActive)
{
    CP_LOG_INFO("[UT_CDSM] start: ModeChangeDuringReconfigureKeepsInvitationActive");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    const auto timer = set->timer;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advStm.mode, CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 3);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(set->timer, timer);
    CP_LOG_INFO("[UT_CDSM] end: ModeChangeDuringReconfigureKeepsInvitationActive");
}

TEST_F(CDSM_INVITE_ADV_TEST, LifetimeDuringStartStillDisablesLateEnable)
{
    CP_LOG_INFO("[UT_CDSM] start: LifetimeDuringStartStillDisablesLateEnable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    FireTimer(set->timer);
    EXPECT_EQ(stopRequests, 0);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: LifetimeDuringStartStillDisablesLateEnable");
}

TEST_F(CDSM_INVITE_ADV_TEST, LifetimeDuringModeChangePreventsRestart)
{
    CP_LOG_INFO("[UT_CDSM] start: LifetimeDuringModeChangePreventsRestart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(CDSM_ADV_MODE_LONG);
    FireTimer(set->timer);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: LifetimeDuringModeChangePreventsRestart");
}

TEST_F(CDSM_INVITE_ADV_TEST, ReconfigurePastTimeoutWaitsForTimeoutEventToCloseRound)
{
    CP_LOG_INFO("[UT_CDSM] start: ReconfigurePastTimeoutWaitsForTimeoutEventToCloseRound");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    const auto timer = set->timer;
    ChangeMode(CDSM_ADV_MODE_LONG);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    // 到期只由TIMEOUT事件结束本轮：旧广播关闭成功后仍按最新模式重开。
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EXPECT_EQ(startRequests, 2);
    FireTimer(timer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(stopRequests, 2);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ReconfigurePastTimeoutWaitsForTimeoutEventToCloseRound");
}

TEST_F(CDSM_INVITE_ADV_TEST, EnableResultBeforeTimeoutKeepsRoundUntilTimeoutCloses)
{
    CP_LOG_INFO("[UT_CDSM] start: EnableResultBeforeTimeoutKeepsRoundUntilTimeoutCloses");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    // 本轮没有本地截止时间，开启结果先到则进入RUNNING，随后由TIMEOUT事件结束。
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    const auto timer = set->timer;
    ASSERT_NE(timer, CDSM_TIMER_NO_USED_HANDLE);
    FireTimer(timer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(startRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: EnableResultBeforeTimeoutKeepsRoundUntilTimeoutCloses");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopAfterAnotherModeChangeCancelsRestart)
{
    CP_LOG_INFO("[UT_CDSM] start: StopAfterAnotherModeChangeCancelsRestart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(startRequests, 2);
    CP_LOG_INFO("[UT_CDSM] end: StopAfterAnotherModeChangeCancelsRestart");
}

TEST_F(CDSM_INVITE_ADV_TEST, NewStartDuringStoppingWaitsForOldHandle)
{
    CP_LOG_INFO("[UT_CDSM] start: NewStartDuringStoppingWaitsForOldHandle");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    const auto oldTimer = set->timer;
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(set->advHandle, oldHandle);
    EXPECT_EQ(set->timer, oldTimer);
    EXPECT_EQ(stopRequests, 1);
    EXPECT_EQ(startRequests, 1);
    FireTimer(oldTimer); // 旧轮次到期不能取消已收到的新Start。
    EXPECT_TRUE(set->advStm.isStartPending);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_TRUE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(lastInterval, 0x320u);
    EXPECT_NE(set->timer, oldTimer);
    CP_LOG_INFO("[UT_CDSM] end: NewStartDuringStoppingWaitsForOldHandle");
}

TEST_F(CDSM_INVITE_ADV_TEST, NewStartDuringStoppingWaitsForInitialEnable)
{
    CP_LOG_INFO("[UT_CDSM] start: NewStartDuringStoppingWaitsForInitialEnable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto oldHandle = set->advHandle;
    StopGroup();
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    EXPECT_TRUE(set->advStm.isStartPending);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(startRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_EQ(lastInterval, 0x320u);
    CP_LOG_INFO("[UT_CDSM] end: NewStartDuringStoppingWaitsForInitialEnable");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopDuringStoppingCancelsNewStart)
{
    CP_LOG_INFO("[UT_CDSM] start: StopDuringStoppingCancelsNewStart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    StopGroup();
    EXPECT_FALSE(set->advStm.isStartPending);
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: StopDuringStoppingCancelsNewStart");
}

TEST_F(CDSM_INVITE_ADV_TEST, GroupDeletionDuringStoppingCancelsNewStart)
{
    CP_LOG_INFO("[UT_CDSM] start: GroupDeletionDuringStoppingCancelsNewStart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    const auto gid = set->gid;
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    NLSTK_CdsmRemoveSet(gid);
    DrainTasks();
    EXPECT_TRUE(set->deletePending);
    EXPECT_FALSE(set->advStm.isStartPending);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_FALSE(set->advStm.isStartPending);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(CdsmFindCoopSetById(gid), nullptr);
    EXPECT_EQ(startRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: GroupDeletionDuringStoppingCancelsNewStart");
}

TEST_F(CDSM_INVITE_ADV_TEST, NewStartDuringRemovalWaitsForOldHandle)
{
    CP_LOG_INFO("[UT_CDSM] start: NewStartDuringRemovalWaitsForOldHandle");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);

    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    EXPECT_TRUE(set->advStm.isStartPending);
    EXPECT_EQ(set->advHandle, oldHandle);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(removeRequests, 1);
    // 移除在途，只剩命令超时定时器；本轮窗口已在进入移除时取消。
    EXPECT_EQ(timers.size(), 1u);
    // 重复Start只保留最新模式，不增加命令或定时器。
    NLSTK_CdsmStartAdv(&g_addr2, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_EQ(startRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    // 新一轮已建窗口，开启在途时再加命令超时定时器。
    EXPECT_EQ(timers.size(), 2u);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    CP_LOG_INFO("[UT_CDSM] end: NewStartDuringRemovalWaitsForOldHandle");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopDuringRemovalCancelsNewStart)
{
    CP_LOG_INFO("[UT_CDSM] start: StopDuringRemovalCancelsNewStart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    StopGroup();
    EXPECT_FALSE(set->advStm.isStartPending);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(startRequests, 1);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: StopDuringRemovalCancelsNewStart");
}

TEST_F(CDSM_INVITE_ADV_TEST, GroupDeletionDuringRemovalCancelsNewStart)
{
    CP_LOG_INFO("[UT_CDSM] start: GroupDeletionDuringRemovalCancelsNewStart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    const auto gid = set->gid;
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    NLSTK_CdsmRemoveSet(gid);
    DrainTasks();
    EXPECT_TRUE(set->deletePending);
    EXPECT_FALSE(set->advStm.isStartPending);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_FALSE(set->advStm.isStartPending);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(CdsmFindCoopSetById(gid), nullptr);
    EXPECT_EQ(startRequests, 1);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: GroupDeletionDuringRemovalCancelsNewStart");
}

TEST_F(CDSM_INVITE_ADV_TEST, RemoveFailureDropsPendingStartAndEndsRound)
{
    CP_LOG_INFO("[UT_CDSM] start: RemoveFailureDropsPendingStartAndEndsRound");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: RemoveFailureDropsPendingStartAndEndsRound");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopIgnoresLaterModeChanges)
{
    CP_LOG_INFO("[UT_CDSM] start: StopIgnoresLaterModeChanges");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    StopGroup();
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(startRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: StopIgnoresLaterModeChanges");
}

TEST_F(CDSM_INVITE_ADV_TEST, PendingStartModeChangesDuringStoppingUseLatestMode)
{
    CP_LOG_INFO("[UT_CDSM] start: PendingStartModeChangesDuringStoppingUseLatestMode");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    const auto oldTimer = set->timer;
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    ChangeMode(CDSM_ADV_MODE_LONG);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.mode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advHandle, oldHandle);
    EXPECT_EQ(set->timer, oldTimer);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(lastInterval, 0x320u);
    CP_LOG_INFO("[UT_CDSM] end: PendingStartModeChangesDuringStoppingUseLatestMode");
}

TEST_F(CDSM_INVITE_ADV_TEST, PendingStartModeChangesDuringRemovalUseLatestMode)
{
    CP_LOG_INFO("[UT_CDSM] start: PendingStartModeChangesDuringRemovalUseLatestMode");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto oldHandle = set->advHandle;
    StopGroup();
    EmitEvent(oldHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    const auto oldTimer = set->timer;
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    ChangeMode(CDSM_ADV_MODE_LONG);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.mode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advHandle, oldHandle);
    EXPECT_EQ(set->timer, oldTimer);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(oldHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(lastInterval, 0x320u);
    CP_LOG_INFO("[UT_CDSM] end: PendingStartModeChangesDuringRemovalUseLatestMode");
}

TEST_F(CDSM_INVITE_ADV_TEST, ModeChangesWhileIdleDoNotStartInvitation)
{
    CP_LOG_INFO("[UT_CDSM] start: ModeChangesWhileIdleDoNotStartInvitation");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    ChangeMode(CDSM_ADV_MODE_LONG);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    StopGroup();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 0);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ModeChangesWhileIdleDoNotStartInvitation");
}

TEST_F(CDSM_INVITE_ADV_TEST, ModeChangeAfterTimeoutDoesNotRestartInvitation)
{
    CP_LOG_INFO("[UT_CDSM] start: ModeChangeAfterTimeoutDoesNotRestartInvitation");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    FireTimer(set->timer);
    ChangeMode(CDSM_ADV_MODE_LONG);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(stopRequests, 1);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ModeChangeAfterTimeoutDoesNotRestartInvitation");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminalCleanupWorksWithoutProfileCallback)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminalCleanupWorksWithoutProfileCallback");
    NLSTK_CdsmCallbacks_S callbacks = {};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    DrainTasks();
    ASSERT_EQ(CdsmGetEventCbk(), nullptr);
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    StopGroup();
    StopGroup();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(stopRequests, 0);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: TerminalCleanupWorksWithoutProfileCallback");
}

TEST_F(CDSM_INVITE_ADV_TEST, RequestedModeSelectsInitialInterval)
{
    CP_LOG_INFO("[UT_CDSM] start: RequestedModeSelectsInitialInterval");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, true, CDSM_ADV_MODE_LONG);
    EXPECT_EQ(lastInterval, 0x320u);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    StartGroup(set);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    EXPECT_EQ(stopRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: RequestedModeSelectsInitialInterval");
}

TEST_F(CDSM_INVITE_ADV_TEST, SameModeDoesNotSubmitCommands)
{
    CP_LOG_INFO("[UT_CDSM] start: SameModeDoesNotSubmitCommands");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    ChangeMode(CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(stopRequests, 0);
    CP_LOG_INFO("[UT_CDSM] end: SameModeDoesNotSubmitCommands");
}

TEST_F(CDSM_INVITE_ADV_TEST, TimerCreationFailurePreventsStarting)
{
    CP_LOG_INFO("[UT_CDSM] start: TimerCreationFailurePreventsStarting");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    failLifetimeTimer = true;
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    failLifetimeTimer = false;
    CP_LOG_INFO("[UT_CDSM] end: TimerCreationFailurePreventsStarting");
}

TEST_F(CDSM_INVITE_ADV_TEST, StartSubmissionAndCryptoFailureCleanUp)
{
    CP_LOG_INFO("[UT_CDSM] start: StartSubmissionAndCryptoFailureCleanUp");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    failStart = true;
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    // 开启提交失败：转入移除收尾，由移除结果释放句柄。
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_NE(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(timers.size(), 1u);
    // 释放失败路径留下的广播节点，否则第二次启动会在创建句柄时就失败，走不到载荷生成。
    DrainAdvNodes();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    failStart = false;
    SmGetAlgoFuncs()->randNumFunc = [](uint8_t *, uint8_t) -> bool { return false; };
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_NE(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(timers.size(), 1u);
    DrainAdvNodes();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: StartSubmissionAndCryptoFailureCleanUp");
}

TEST_F(CDSM_INVITE_ADV_TEST, RestartFailureKeepsHandleUntilCleanup)
{
    CP_LOG_INFO("[UT_CDSM] start: RestartFailureKeepsHandleUntilCleanup");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(CDSM_ADV_MODE_LONG);
    failStart = true;
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: RestartFailureKeepsHandleUntilCleanup");
}

TEST_F(CDSM_INVITE_ADV_TEST, RemoveGroupWaitsForInFlightStart)
{
    CP_LOG_INFO("[UT_CDSM] start: RemoveGroupWaitsForInFlightStart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto gid = set->gid;
    const auto handle = set->advHandle;
    NLSTK_CdsmRemoveSet(gid);
    DrainTasks();
    EXPECT_EQ(CdsmFindCoopSetById(gid), set);
    EXPECT_TRUE(set->deletePending);
    EXPECT_EQ(NLSTK_CdsmCreateSet(&g_addr1), 0xFFFFFFFFu);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_NE(CdsmFindCoopSetById(gid), nullptr);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(CdsmFindCoopSetById(gid), nullptr);
    CP_LOG_INFO("[UT_CDSM] end: RemoveGroupWaitsForInFlightStart");
}

TEST_F(CDSM_INVITE_ADV_TEST, ModuleDisableClearsAdvertisingState)
{
    CP_LOG_INFO("[UT_CDSM] start: ModuleDisableClearsAdvertisingState");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, true, CDSM_ADV_MODE_LONG);
    const auto handle = set->advHandle;
    CdsmDisable();
    EXPECT_TRUE(timers.empty());
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    // CdsmDisable只提交句柄移除，DEVD节点要等结果回调才释放；默认只有1个广播实例，不回收则第二次启动拿不到句柄。
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    StartGroup(set);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    CP_LOG_INFO("[UT_CDSM] end: ModuleDisableClearsAdvertisingState");
}

TEST_F(CDSM_INVITE_ADV_TEST, AllMembersConnectedDoesNotSubmitStart)
{
    CP_LOG_INFO("[UT_CDSM] start: AllMembersConnectedDoesNotSubmitStart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    for (size_t i = 0; i < set->mebs->size; ++i) {
        auto member = static_cast<CdsmCoopSetMeb_S *>(SDF_VectorElementAt(set->mebs, i));
        ASSERT_NE(member, nullptr);
        member->state = CDSM_CONNECTED;
    }
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(removeRequests, 0);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: AllMembersConnectedDoesNotSubmitStart");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationEndsInvitation)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationEndsInvitation");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_TRUE(set->timer == CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: TerminationEndsInvitation");
}

TEST_F(CDSM_INVITE_ADV_TEST, EnableBeforeTerminationKeepsControllerEventOrder)
{
    CP_LOG_INFO("[UT_CDSM] start: EnableBeforeTerminationKeepsControllerEventOrder");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    const auto handle = set->advHandle;
    // Controller先确认开启再终止；两条结果先入队，随后才由CDSM任务依次处理。
    DLI_AdvCbkContext context = {};
    context.advHandle = handle;
    DevdEnableAdvCbk(&context, NLSTK_ERRCODE_SUCCESS, nullptr);
    DevdAdvTerminatedEvent_S terminated = {};
    terminated.advHandle = handle;
    DLI_ExecuteCmdRetParam cmdRes = {};
    cmdRes.size = sizeof(terminated);
    cmdRes.eventParameter = &terminated;
    DevdAdvTerminatedCbk(nullptr, NLSTK_ERRCODE_SUCCESS, &cmdRes);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    DrainTasks();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: EnableBeforeTerminationKeepsControllerEventOrder");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationDuringModeChangePreventsRestart)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationDuringModeChangePreventsRestart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: TerminationDuringModeChangePreventsRestart");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationAfterReconfigureEndsInvitationWithoutDisable)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationAfterReconfigureEndsInvitationWithoutDisable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(stopRequests, 1);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: TerminationAfterReconfigureEndsInvitationWithoutDisable");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopAfterTerminationDoesNotSubmitCommandsAgain)
{
    CP_LOG_INFO("[UT_CDSM] start: StopAfterTerminationDoesNotSubmitCommandsAgain");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    StopGroup();
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    StopGroup();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: StopAfterTerminationDoesNotSubmitCommandsAgain");
}

TEST_F(CDSM_INVITE_ADV_TEST, DevdFiltersUnsuccessfulTerminationBeforeCdsm)
{
    CP_LOG_INFO("[UT_CDSM] start: DevdFiltersUnsuccessfulTerminationBeforeCdsm");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 0);
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    CP_LOG_INFO("[UT_CDSM] end: DevdFiltersUnsuccessfulTerminationBeforeCdsm");
}

TEST_F(CDSM_INVITE_ADV_TEST, DisableFailureKeepsRunningAndRetriesOnExpiry)
{
    CP_LOG_INFO("[UT_CDSM] start: DisableFailureKeepsRunningAndRetriesOnExpiry");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    // 关闭结果失败时广播仍在播：保持RUNNING，句柄和定时器都不动。
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(stopRequests, 1);
    ASSERT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    // 到期再次触发停止，重发关闭成功后进入移除收尾。
    FireTimer(set->timer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(stopRequests, 2);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: DisableFailureKeepsRunningAndRetriesOnExpiry");
}

TEST_F(CDSM_INVITE_ADV_TEST, DisableFailureRestoresTargetModeAfterDroppingPending)
{
    CP_LOG_INFO("[UT_CDSM] start: DisableFailureRestoresTargetModeAfterDroppingPending");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    ASSERT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_LONG);
    // 关闭失败回退RUNNING：待启动被丢弃，targetMode也要回到当前模式。
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    // 同一个目标再次下发不能被判等跳过。
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EXPECT_EQ(stopRequests, 2);
    CP_LOG_INFO("[UT_CDSM] end: DisableFailureRestoresTargetModeAfterDroppingPending");
}

TEST_F(CDSM_INVITE_ADV_TEST, DisableTimeoutRestoresTargetModeAfterDroppingPending)
{
    CP_LOG_INFO("[UT_CDSM] start: DisableTimeoutRestoresTargetModeAfterDroppingPending");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    ASSERT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_LONG);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 关闭超时同样回退RUNNING：丢弃待启动并恢复targetMode。
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    // 迟到的关闭结果落到RUNNING（被忽略），同时清掉DEVD的busy状态，后续Disable才能再次下发。
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    ChangeMode(CDSM_ADV_MODE_LONG);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EXPECT_EQ(stopRequests, 2);
    CP_LOG_INFO("[UT_CDSM] end: DisableTimeoutRestoresTargetModeAfterDroppingPending");
}

TEST_F(CDSM_INVITE_ADV_TEST, ExpiredStopSubmitFailureRemovesHandle)
{
    CP_LOG_INFO("[UT_CDSM] start: ExpiredStopSubmitFailureRemovesHandle");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    failStop = true;
    // 窗口到期后关闭提交失败：先尝试移除节点，再由移除结果收尾。
    FireTimer(set->timer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ExpiredStopSubmitFailureRemovesHandle");
}

TEST_F(CDSM_INVITE_ADV_TEST, ExpiredStopResultFailureRemovesHandle)
{
    CP_LOG_INFO("[UT_CDSM] start: ExpiredStopResultFailureRemovesHandle");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    FireTimer(set->timer);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    // 关闭结果失败：走向移除节点，而不是直接本地清理。
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ExpiredStopResultFailureRemovesHandle");
}

TEST_F(CDSM_INVITE_ADV_TEST, ExpiredStopTimeoutRemovesHandle)
{
    CP_LOG_INFO("[UT_CDSM] start: ExpiredStopTimeoutRemovesHandle");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    FireTimer(set->timer);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 关闭结果超时：同样先移除节点。
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ExpiredStopTimeoutRemovesHandle");
}

TEST_F(CDSM_INVITE_ADV_TEST, ExpiryWhileStoppingRemovesHandleOnDisableFailure)
{
    CP_LOG_INFO("[UT_CDSM] start: ExpiryWhileStoppingRemovesHandleOnDisableFailure");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    // 停止期间窗口到期：TIMEOUT被忽略，但窗口已到期标记仍会置位。
    FireTimer(set->timer);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ExpiryWhileStoppingRemovesHandleOnDisableFailure");
}

TEST_F(CDSM_INVITE_ADV_TEST, ExpiredStopRemoveTimeoutCleansUpLocally)
{
    CP_LOG_INFO("[UT_CDSM] start: ExpiredStopRemoveTimeoutCleansUpLocally");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    failStop = true;
    FireTimer(set->timer);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 移除结果超时才落到本地清理，节点残留依赖模块复位。
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ExpiredStopRemoveTimeoutCleansUpLocally");
}

TEST_F(CDSM_INVITE_ADV_TEST, ExpiredStopRemoveResultFailureCleansUpLocally)
{
    CP_LOG_INFO("[UT_CDSM] start: ExpiredStopRemoveResultFailureCleansUpLocally");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    failStop = true;
    FireTimer(set->timer);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    ASSERT_EQ(removeRequests, 1);
    // 移除结果失败：无法确认节点已删除，本地清理收尾。
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ExpiredStopRemoveResultFailureCleansUpLocally");
}

TEST_F(CDSM_INVITE_ADV_TEST, LateDisableResultDuringRemovalKeepsRemoveTimeout)
{
    CP_LOG_INFO("[UT_CDSM] start: LateDisableResultDuringRemovalKeepsRemoveTimeout");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    failStop = true;
    FireTimer(set->timer);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 迟到的关闭结果不属于当前在途的Remove，不能清掉移除看门狗。
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: LateDisableResultDuringRemovalKeepsRemoveTimeout");
}

TEST_F(CDSM_INVITE_ADV_TEST, LateTerminatedDuringRemovalKeepsRemoveTimeout)
{
    CP_LOG_INFO("[UT_CDSM] start: LateTerminatedDuringRemovalKeepsRemoveTimeout");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    failStop = true;
    FireTimer(set->timer);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 移除期间的被动终止只忽略，不移除看门狗。
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: LateTerminatedDuringRemovalKeepsRemoveTimeout");
}

TEST_F(CDSM_INVITE_ADV_TEST, RemoveFailureEndsRoundLocally)
{
    CP_LOG_INFO("[UT_CDSM] start: RemoveFailureEndsRoundLocally");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    // 移除结果失败：不再等待第二次结果，直接清本地上下文
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: RemoveFailureEndsRoundLocally");
}

TEST_F(CDSM_INVITE_ADV_TEST, InvalidArgumentsAndSubmissionFailureDoNotSubmitCommands)
{
    CP_LOG_INFO("[UT_CDSM] start: InvalidArgumentsAndSubmissionFailureDoNotSubmitCommands");
    NLSTK_CdsmStartAdv(nullptr, CDSM_ADV_MODE_DEFAULT);
    NLSTK_CdsmStartAdv(&g_addr1, static_cast<NLSTK_CdsmAdvMode_E>(0xFF));
    NLSTK_CdsmChangeInviteAdvInterval(CDSM_ADV_MODE_LONG);
    NLSTK_CdsmChangeInviteAdvInterval(static_cast<NLSTK_CdsmAdvMode_E>(0xFF));
    NLSTK_CdsmStopAdv(nullptr);
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    EXPECT_CALL(scheduleMock, SchedulePostTask).WillOnce(TEST_SchedulePostTaskStubFail).RetiresOnSaturation();
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: InvalidArgumentsAndSubmissionFailureDoNotSubmitCommands");
}

TEST_F(CDSM_INVITE_ADV_TEST, CallbackRegistrationCopiesProfileHandlerBeforeAsyncTask)
{
    CP_LOG_INFO("[UT_CDSM] start: CallbackRegistrationCopiesProfileHandlerBeforeAsyncTask");
    NLSTK_CdsmCallbacks_S callbacks = {};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    callbacks = {Stub_CdsmEventCbk};
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    callbacks = {};
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    CP_LOG_INFO("[UT_CDSM] end: CallbackRegistrationCopiesProfileHandlerBeforeAsyncTask");
}

TEST_F(CDSM_INVITE_ADV_TEST, CallbackRegistrationAllowsProfileUnregister)
{
    CP_LOG_INFO("[UT_CDSM] start: CallbackRegistrationAllowsProfileUnregister");
    NLSTK_CdsmCallbacks_S callbacks = {};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    callbacks.eventCbk = Stub_CdsmEventCbk;
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    CP_LOG_INFO("[UT_CDSM] end: CallbackRegistrationAllowsProfileUnregister");
}

TEST_F(CDSM_INVITE_ADV_TEST, InvalidCallbackRegistrationPreservesExistingHandlers)
{
    CP_LOG_INFO("[UT_CDSM] start: InvalidCallbackRegistrationPreservesExistingHandlers");
    const auto pendingCount = tasks.size();
    NLSTK_CdsmRegisterCallbacks(nullptr);
    EXPECT_EQ(tasks.size(), pendingCount);
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    EXPECT_CALL(scheduleMock, SchedulePostTask).WillOnce(TEST_SchedulePostTaskStubFail).RetiresOnSaturation();
    NLSTK_CdsmCallbacks_S callbacks = {};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    CP_LOG_INFO("[UT_CDSM] end: InvalidCallbackRegistrationPreservesExistingHandlers");
}

TEST_F(CDSM_INVITE_ADV_TEST, ControllerEnableFailureCleansUpWithoutRunning)
{
    CP_LOG_INFO("[UT_CDSM] start: ControllerEnableFailureCleansUpWithoutRunning");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    // 开启失败：转移除收尾，等移除结果或命令超时。
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(timers.size(), 1u);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ControllerEnableFailureCleansUpWithoutRunning");
}

TEST_F(CDSM_INVITE_ADV_TEST, SecondGroupStartBeyondMaxAdvNodesKeepsFirstGroupRunning)
{
    CP_LOG_INFO("[UT_CDSM] start: SecondGroupStartBeyondMaxAdvNodesKeepsFirstGroupRunning");
    auto first = CreateGroup();
    ASSERT_NE(first, nullptr);
    StartGroup(first);
    const auto firstHandle = first->advHandle;
    const auto firstTimer = first->timer;
    SLE_Addr_S third = g_addr1;
    third.addr[0] = 0x19;
    SLE_Addr_S fourth = third;
    fourth.addr[0] = 0x29;
    auto secondId = NLSTK_CdsmCreateSet(&third);
    NLSTK_CdsmRecoverMeb(secondId, 1, &fourth);
    DrainTasks();
    auto second = CdsmFindCoopSetById(secondId);
    ASSERT_NE(second, nullptr);
    second->algoId = CDSM_AES_CMAC;
    // 默认只有一个广播实例：第二个集合启动失败并回到IDLE，但不能影响第一个集合的窗口和状态。
    ASSERT_EQ(CfgdbGetMaxAdvNodesNum(), 1);
    NLSTK_CdsmStartAdv(&third, CDSM_ADV_MODE_DEFAULT);
    DrainTasks();
    EXPECT_EQ(second->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(second->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(second->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(first->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(first->advHandle, firstHandle);
    EXPECT_EQ(first->timer, firstTimer);
    StopGroup();
    EmitEvent(firstHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(firstHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(first->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(second->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: SecondGroupStartBeyondMaxAdvNodesKeepsFirstGroupRunning");
}

TEST_F(CDSM_INVITE_ADV_TEST, IntervalRequestChangesAllActiveGroups)
{
    auto first = CreateGroup();
    ASSERT_NE(first, nullptr);
    StartGroup(first);
    const auto timer = first->timer;
    // 未创建有效handle的集合（包括未启动的Vendor集合）由Stack自然跳过。
    SLE_Addr_S secondAddr = g_addr1;
    secondAddr.addr[0] = 0x29;
    const auto secondGid = NLSTK_CdsmCreateSet(&secondAddr);
    NLSTK_CdsmRecoverMeb(secondGid, 1, &g_addr2);
    DrainTasks();
    auto second = CdsmFindCoopSetById(secondGid);
    ASSERT_NE(second, nullptr);
    NLSTK_CdsmChangeInviteAdvInterval(CDSM_ADV_MODE_LONG);
    DrainTasks();
    EXPECT_EQ(stopRequests, 1);
    EXPECT_EQ(first->advStm.targetMode, CDSM_ADV_MODE_LONG);
    EXPECT_EQ(second->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(second->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(first->timer, timer);
}

TEST_F(CDSM_INVITE_ADV_TEST, InvalidStateEventAndModeDoNotSubmitCommands)
{
    CP_LOG_INFO("[UT_CDSM] start: InvalidStateEventAndModeDoNotSubmitCommands");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    CdsmAdvStmParam_S event = {};
    event.what = CDSM_ADV_STM_START_REQUEST;
    event.mode = static_cast<NLSTK_CdsmAdvMode_E>(0xFF);
    EXPECT_FALSE(CdsmAdvStmCall(set, event));
    event.mode = CDSM_ADV_MODE_DEFAULT;
    event.what = static_cast<CdsmAdvStmEvent_E>(0xFF);
    EXPECT_FALSE(CdsmAdvStmCall(set, event));
    EXPECT_FALSE(CdsmAdvStmCall(nullptr, event));
    event.what = CDSM_ADV_STM_START_REQUEST;
    set->advStm.state = static_cast<CdsmAdvStmState_E>(0xFF);
    EXPECT_FALSE(CdsmAdvStmCall(set, event));
    set->advStm.state = CDSM_ADV_STM_IDLE;
    EXPECT_EQ(startRequests, 0);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: InvalidStateEventAndModeDoNotSubmitCommands");
}

TEST_F(CDSM_INVITE_ADV_TEST, ProfileCallbackIsClearedOnModuleDeinitialization)
{
    CP_LOG_INFO("[UT_CDSM] start: ProfileCallbackIsClearedOnModuleDeinitialization");
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    CdsmDeInit();
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    CdsmInit();
    CP_LOG_INFO("[UT_CDSM] end: ProfileCallbackIsClearedOnModuleDeinitialization");
}

TEST_F(CDSM_INVITE_ADV_TEST, GroupCreationInitializesAdvertisingWithoutEventsOrTimers)
{
    CP_LOG_INFO("[UT_CDSM] start: GroupCreationInitializesAdvertisingWithoutEventsOrTimers");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advStm.mode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_TRUE(timers.empty());
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 0);
    CP_LOG_INFO("[UT_CDSM] end: GroupCreationInitializesAdvertisingWithoutEventsOrTimers");
}

TEST_F(CDSM_INVITE_ADV_TEST, ResetCancelsLifetimeTimerAndPreservesPendingDeletion)
{
    CP_LOG_INFO("[UT_CDSM] start: ResetCancelsLifetimeTimerAndPreservesPendingDeletion");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    // 窗口 + 开启在途的命令超时定时器。
    ASSERT_EQ(timers.size(), 2u);
    const auto gid = set->gid;
    set->deletePending = true;
    CdsmAdvStmReset(set);
    EXPECT_TRUE(timers.empty());
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advStm.mode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_TRUE(set->deletePending);
    EXPECT_EQ(set->gid, gid);
    CdsmAdvStmReset(set);
    EXPECT_TRUE(set->deletePending);
    CP_LOG_INFO("[UT_CDSM] end: ResetCancelsLifetimeTimerAndPreservesPendingDeletion");
}

TEST_F(CDSM_INVITE_ADV_TEST, AdapterBuildsCompleteAdvertisingAndScanPayloads)
{
    CP_LOG_INFO("[UT_CDSM] start: AdapterBuildsCompleteAdvertisingAndScanPayloads");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    set->keyId = 0x56;
    StartGroup(set);
    const std::vector<uint8_t> expected = {
        0x03, 0x10, 0x00, 0x06, 0x11, 0x00, 0x56, CDSM_AES_CMAC,
        0x12, 0x12, 0x34, 0x34, 0x34, 0x34, 0x00, 0x00, 0x00, 0x00,
    };
    EXPECT_EQ(lastAdvPayload, expected);
    EXPECT_EQ(lastScanRspPayload, expected);
    CP_LOG_INFO("[UT_CDSM] end: AdapterBuildsCompleteAdvertisingAndScanPayloads");
}

TEST_F(CDSM_INVITE_ADV_TEST, DuplicateEnableResultWhileRunningIsIgnored)
{
    CP_LOG_INFO("[UT_CDSM] start: DuplicateEnableResultWhileRunningIsIgnored");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    // 重复或迟到的开启结果不能产生第二条命令。
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 0);
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: DuplicateEnableResultWhileRunningIsIgnored");
}

TEST_F(CDSM_INVITE_ADV_TEST, EnableFailureWhileStoppingRemovesWithoutDisable)
{
    CP_LOG_INFO("[UT_CDSM] start: EnableFailureWhileStoppingRemovesWithoutDisable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    StopGroup();
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    // 开启失败：不再下发关闭，直接转移除收尾。
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(set->advHandle, handle);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: EnableFailureWhileStoppingRemovesWithoutDisable");
}

TEST_F(CDSM_INVITE_ADV_TEST, StartWhileStoppingEnableFailureWaitsForCleanup)
{
    CP_LOG_INFO("[UT_CDSM] start: StartWhileStoppingEnableFailureWaitsForCleanup");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    StopGroup();
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    NLSTK_CdsmStartAdv(&g_addr1, CDSM_ADV_MODE_LONG);
    DrainTasks();
    ASSERT_TRUE(set->advStm.isStartPending);
    // 开启失败后转移除收尾；待启动请求等节点释放后再开新一轮。
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_TRUE(set->advStm.isStartPending);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_FALSE(set->advStm.isStartPending);
    EXPECT_EQ(startRequests, 2);
    CP_LOG_INFO("[UT_CDSM] end: StartWhileStoppingEnableFailureWaitsForCleanup");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationWhileStoppingRemovesOnceAndIgnoresLateDisable)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationWhileStoppingRemovesOnceAndIgnoresLateDisable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    // 被动终止表示Controller已停播，直接移除；在途Disable结果随后被忽略。
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(stopRequests, 1);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: TerminationWhileStoppingRemovesOnceAndIgnoresLateDisable");
}

TEST_F(CDSM_INVITE_ADV_TEST, TimeoutWhileStoppingDoesNotSubmitAnotherDisable)
{
    CP_LOG_INFO("[UT_CDSM] start: TimeoutWhileStoppingDoesNotSubmitAnotherDisable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    const auto timer = set->timer;
    ASSERT_NE(timer, CDSM_TIMER_NO_USED_HANDLE);
    // 90秒到期事件在停止收尾中只表示本轮结束，不能重复提交关闭。
    FireTimer(timer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: TimeoutWhileStoppingDoesNotSubmitAnotherDisable");
}

TEST_F(CDSM_INVITE_ADV_TEST, TimeoutWhileIdleSubmitsNoCommand)
{
    CP_LOG_INFO("[UT_CDSM] start: TimeoutWhileIdleSubmitsNoCommand");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    // 没有轮次时的迟到到期事件不创建句柄、不下发命令。
    CdsmInviteAdvTimeoutCbk(set);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 0);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: TimeoutWhileIdleSubmitsNoCommand");
}

TEST_F(CDSM_INVITE_ADV_TEST, TimeoutWhileRemovingKeepsPendingRemoval)
{
    CP_LOG_INFO("[UT_CDSM] start: TimeoutWhileRemovingKeepsPendingRemoval");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    CdsmInviteAdvTimeoutCbk(set);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: TimeoutWhileRemovingKeepsPendingRemoval");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationWhileRemovingIsIgnored)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationWhileRemovingIsIgnored");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    // 已在移除收尾，重复的终止事件不能再提交一次移除。
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: TerminationWhileRemovingIsIgnored");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationBeforeEnableResultIsIgnored)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationBeforeEnableResultIsIgnored");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    const auto handle = set->advHandle;
    // Enable成功先于Terminal是方案前提；开启结果到达前的终止事件不改变本轮。
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    EXPECT_EQ(removeRequests, 0);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: TerminationBeforeEnableResultIsIgnored");
}

TEST_F(CDSM_INVITE_ADV_TEST, ReconfigureEnableFailureRemovesRound)
{
    CP_LOG_INFO("[UT_CDSM] start: ReconfigureEnableFailureRemovesRound");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    // 重配置的开启结果失败后进入移除收尾，不再自动重开。
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(set->advHandle, handle);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ReconfigureEnableFailureRemovesRound");
}
TEST_F(CDSM_INVITE_ADV_TEST, EnableResultTimeoutGoesThroughRemoval)
{
    CP_LOG_INFO("[UT_CDSM] start: EnableResultTimeoutGoesThroughRemoval");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 开启结果超时：按开启失败转移除收尾。
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(timers.size(), 1u);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: EnableResultTimeoutGoesThroughRemoval");
}

TEST_F(CDSM_INVITE_ADV_TEST, DisableResultTimeoutReturnsToRunning)
{
    CP_LOG_INFO("[UT_CDSM] start: DisableResultTimeoutReturnsToRunning");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 关闭结果超时：广播状态未知，按仍在播处理，保留句柄与窗口。
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(timers.size(), 1u);
    CP_LOG_INFO("[UT_CDSM] end: DisableResultTimeoutReturnsToRunning");
}

TEST_F(CDSM_INVITE_ADV_TEST, ReconfigureResultTimeoutRollsBackToRunning)
{
    CP_LOG_INFO("[UT_CDSM] start: ReconfigureResultTimeoutRollsBackToRunning");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(CDSM_ADV_MODE_LONG);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: ReconfigureResultTimeoutRollsBackToRunning");
}

TEST_F(CDSM_INVITE_ADV_TEST, RemoveResultTimeoutCompletesLocalCleanup)
{
    CP_LOG_INFO("[UT_CDSM] start: RemoveResultTimeoutCompletesLocalCleanup");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: RemoveResultTimeoutCompletesLocalCleanup");
}

TEST_F(CDSM_INVITE_ADV_TEST, CommandTimerCanceledByResult)
{
    CP_LOG_INFO("[UT_CDSM] start: CommandTimerCanceledByResult");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(timers.size(), 1u);
    CP_LOG_INFO("[UT_CDSM] end: CommandTimerCanceledByResult");
}
TEST_F(CDSM_INVITE_ADV_TEST, EnableTimeoutWhileStoppingGoesThroughRemoval)
{
    CP_LOG_INFO("[UT_CDSM] start: EnableTimeoutWhileStoppingGoesThroughRemoval");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    StopGroup();
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    // 停止时开启仍在途，没有下发 Disable；超时按开启失败转移除收尾。
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: EnableTimeoutWhileStoppingGoesThroughRemoval");
}

TEST_F(CDSM_INVITE_ADV_TEST, ReconfigureEnableTimeoutGoesThroughRemoval)
{
    CP_LOG_INFO("[UT_CDSM] start: ReconfigureEnableTimeoutGoesThroughRemoval");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    ASSERT_EQ(startRequests, 2);
    ASSERT_NE(set->cmdTimer, CDSM_TIMER_NO_USED_HANDLE);
    // 关闭已完成、重开结果超时：按开启失败转移除收尾。
    FireTimer(set->cmdTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ReconfigureEnableTimeoutGoesThroughRemoval");
}

TEST_F(CDSM_INVITE_ADV_TEST, GroupDeletionDuringReconfigureReleasesAfterCleanup)
{
    CP_LOG_INFO("[UT_CDSM] start: GroupDeletionDuringReconfigureReleasesAfterCleanup");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto gid = set->gid;
    const auto handle = set->advHandle;
    ChangeMode(CDSM_ADV_MODE_LONG);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_RECONFIGURING);
    NLSTK_CdsmRemoveSet(gid);
    DrainTasks();
    EXPECT_EQ(CdsmFindCoopSetById(gid), set);
    EXPECT_TRUE(set->deletePending);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(NLSTK_CdsmCreateSet(&g_addr1), 0xFFFFFFFFu);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    // 收尾完成后释放集合，期间的新建请求一律被拒绝。
    EXPECT_EQ(CdsmFindCoopSetById(gid), nullptr);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: GroupDeletionDuringReconfigureReleasesAfterCleanup");
}
