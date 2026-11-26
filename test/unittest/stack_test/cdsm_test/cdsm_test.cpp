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
#include "common_ext_func_wrapper.h"
#include "common_reg_ext_func.h"
#include "sm_algos.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS;

static uint16_t g_lcid = 0;

static SLE_Addr_S g_addr1 = {.type = PUBLIC_ADDRESS, .addr = {0x01, 0x01, 0x02, 0x02, 0x03, 0x03}};
static SLE_Addr_S g_addr2 = {.type = PUBLIC_ADDRESS, .addr = {0x03, 0x03, 0x04, 0x04, 0x05, 0x05}};
static uint8_t g_addrConnState = CDSM_EVENT_DISCONNECT;
static std::vector<NLSTK_CdsmAdvEvent_S> g_advEvents;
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

static void Stub_CdsmAdvEventCbk(NLSTK_CdsmAdvEvent_S *event)
{
    if (event != nullptr) {
        g_advEvents.push_back(*event);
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
        NLSTK_CdsmCallbacks_S callbacks = {Stub_CdsmEventCbk, nullptr};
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
    COMMON_IsSupportDualMacPtr previousDualMacFunc = nullptr;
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
    bool failRequestTimer = false;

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
        g_advEvents.clear();
        previousDualMacFunc = COMMON_GetExtFuncList()->isSupportDualMac;
        COMMON_GetExtFuncList()->isSupportDualMac = []() { return false; };
        EXPECT_CALL(scheduleMock, ScheduleTimerAdd).WillRepeatedly([this](int *handle, SDF_TimerParam *param) {
            if ((param->callback == CdsmInviteAdvTimeoutCbk && failLifetimeTimer) ||
                (param->callback == CdsmAdvRequestTimeoutCbk && failRequestTimer)) {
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
        NLSTK_CdsmCallbacks_S callbacks = {Stub_CdsmEventCbk, Stub_CdsmAdvEventCbk};
        NLSTK_CdsmRegisterCallbacks(&callbacks);
        ChangeMode(false);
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
        NLSTK_DevdAdvCbkParam_S param = {};
        param.advHandle = handle;
        param.event = event;
        param.result = result;
        node->cbk(&param);

        if (result == NLSTK_ERRCODE_SUCCESS) {
            if (event == DEVD_CBK_EVENT_TERMINATED_ADV) {
                node->advStatus = ADV_DISABLED;
                node->status = DEVD_SLE_STATUS_IDLE; // 与DevdAdvTerminatedCbk成功路径保持一致。
            }
        }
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

    void StartGroup(CdsmCoopSet_S *set, bool complete = true)
    {
        NLSTK_CdsmStartAdv(&g_addr1);
        DrainTasks();
        ASSERT_NE(set->advHandle, INVALID_ADV_HANDLE);
        if (complete) {
            EmitEvent(set->advHandle, DEVD_CBK_EVENT_ENABLE_ADV);
        }
    }

    void ChangeMode(bool isCalling)
    {
        NLSTK_CdsmChangeInviteAdvInterval(isCalling);
        DrainTasks();
    }

    void StopGroup()
    {
        NLSTK_CdsmStopAdv(&g_addr2);
        DrainTasks();
    }

    void TearDown() override
    {
        failStart = failStop = failRemove = failLifetimeTimer = failRequestTimer = false;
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
        ChangeMode(false);
        COMMON_GetExtFuncList()->isSupportDualMac = previousDualMacFunc;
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
    NLSTK_CdsmStartAdv(&g_addr1);
    EXPECT_EQ(startRequests, 0);
    DrainTasks();
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    ASSERT_FALSE(g_advEvents.empty());
    EXPECT_EQ(g_advEvents.back().state, CDSM_ADV_STATE_STARTING);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    StopGroup();
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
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
    const auto deadline = set->advStm.deadlineMs;
    const auto timer = set->timer;
    const auto handle = set->advHandle;
    NLSTK_CdsmStartAdv(&g_addr2);
    DrainTasks();
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    NLSTK_CdsmStartAdv(&g_addr1);
    DrainTasks();
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(set->timer, timer);
    EXPECT_EQ(set->advStm.deadlineMs, deadline);
    CP_LOG_INFO("[UT_CDSM] end: DuplicateStartPreservesLifetime");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopBeforeStartTaskAndCallbackIsRetained)
{
    CP_LOG_INFO("[UT_CDSM] start: StopBeforeStartTaskAndCallbackIsRetained");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    NLSTK_CdsmStartAdv(&g_addr1);
    NLSTK_CdsmStopAdv(&g_addr2);
    DrainTasks();
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    CP_LOG_INFO("[UT_CDSM] end: StopBeforeStartTaskAndCallbackIsRetained");
}

TEST_F(CDSM_INVITE_ADV_TEST, CallModeRestartKeepsDeadline)
{
    CP_LOG_INFO("[UT_CDSM] start: CallModeRestartKeepsDeadline");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto deadline = set->advStm.deadlineMs;
    const auto timer = set->timer;
    const auto handle = set->advHandle;
    ChangeMode(true);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 2);
    EXPECT_EQ(lastInterval, 0x320u);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(set->timer, timer);
    EXPECT_EQ(set->advStm.deadlineMs, deadline);
    ChangeMode(false);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    EXPECT_EQ(set->timer, timer);
    CP_LOG_INFO("[UT_CDSM] end: CallModeRestartKeepsDeadline");
}

TEST_F(CDSM_INVITE_ADV_TEST, CallModeDuringStartUsesLatestTarget)
{
    CP_LOG_INFO("[UT_CDSM] start: CallModeDuringStartUsesLatestTarget");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    ChangeMode(true);
    EXPECT_EQ(stopRequests, 0);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    ChangeMode(false);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    EXPECT_EQ(startRequests, 2);
    CP_LOG_INFO("[UT_CDSM] end: CallModeDuringStartUsesLatestTarget");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopOverridesCallModeRestart)
{
    CP_LOG_INFO("[UT_CDSM] start: StopOverridesCallModeRestart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(true);
    StopGroup();
    ChangeMode(false);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    CP_LOG_INFO("[UT_CDSM] end: StopOverridesCallModeRestart");
}

TEST_F(CDSM_INVITE_ADV_TEST, LifetimeDuringStartStillDisablesLateEnable)
{
    CP_LOG_INFO("[UT_CDSM] start: LifetimeDuringStartStillDisablesLateEnable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    FireTimer(set->timer);
    EXPECT_FALSE(set->advStm.wantRunning);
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
    ChangeMode(true);
    FireTimer(set->timer);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    CP_LOG_INFO("[UT_CDSM] end: LifetimeDuringModeChangePreventsRestart");
}

TEST_F(CDSM_INVITE_ADV_TEST, AbsoluteDeadlineBlocksRestartBeforeTimerDelivery)
{
    CP_LOG_INFO("[UT_CDSM] start: AbsoluteDeadlineBlocksRestartBeforeTimerDelivery");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(true);
    set->advStm.deadlineMs = 0;
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    CP_LOG_INFO("[UT_CDSM] end: AbsoluteDeadlineBlocksRestartBeforeTimerDelivery");
}

TEST_F(CDSM_INVITE_ADV_TEST, BusyStartWatchdogWaitsWithoutConflictingDisable)
{
    CP_LOG_INFO("[UT_CDSM] start: BusyStartWatchdogWaitsWithoutConflictingDisable");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    StopGroup();
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(stopRequests, 0);
    ASSERT_NE(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(timers.at(set->requestTimer).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(stopRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: BusyStartWatchdogWaitsWithoutConflictingDisable");
}

TEST_F(CDSM_INVITE_ADV_TEST, LostUpperEnableResultRecoveredByWatchdog)
{
    CP_LOG_INFO("[UT_CDSM] start: LostUpperEnableResultRecoveredByWatchdog");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    StopGroup();
    auto node = DevdGetAdvNode(set->advHandle, DEVD_ADV_LIST);
    ASSERT_NE(node, nullptr);
    node->status = DEVD_SLE_STATUS_IDLE;
    node->advStatus = DEVD_CBK_EVENT_ENABLE_ADV;
    FireTimer(set->requestTimer);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    CP_LOG_INFO("[UT_CDSM] end: LostUpperEnableResultRecoveredByWatchdog");
}

TEST_F(CDSM_INVITE_ADV_TEST, LifetimeRecoversAfterStartupWatchdogExhaustion)
{
    CP_LOG_INFO("[UT_CDSM] start: LifetimeRecoversAfterStartupWatchdogExhaustion");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    const auto recovery = set->requestTimer;
    ASSERT_NE(recovery, CDSM_TIMER_NO_USED_HANDLE);
    ASSERT_EQ(timers.at(recovery).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    auto node = DevdGetAdvNode(set->advHandle, DEVD_ADV_LIST);
    ASSERT_NE(node, nullptr);
    node->status = DEVD_SLE_STATUS_IDLE;
    node->advStatus = DEVD_CBK_EVENT_ENABLE_ADV;
    FireTimer(set->timer);
    // 生命周期到期只保留停止目标，不刷新已有的低频恢复周期。
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(set->requestTimer, recovery);
    EXPECT_EQ(set->advStm.retryCount, CDSM_ADV_STM_RETRY_MAX + 1);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_FALSE(set->advStm.wantRunning);
    FireTimer(recovery);
    EXPECT_EQ(stopRequests, 1);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: LifetimeRecoversAfterStartupWatchdogExhaustion");
}

TEST_F(CDSM_INVITE_ADV_TEST, StopSubmissionFailureBoundsFastRetriesAndKeepsRecovery)
{
    CP_LOG_INFO("[UT_CDSM] start: StopSubmissionFailureBoundsFastRetriesAndKeepsRecovery");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto lifetime = set->timer;
    failStop = true;
    StopGroup();
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    EXPECT_EQ(stopRequests, CDSM_ADV_STM_RETRY_MAX + 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOP_FAILED);
    EXPECT_EQ(set->timer, lifetime);
    const auto recovery = set->requestTimer;
    ASSERT_NE(recovery, CDSM_TIMER_NO_USED_HANDLE);
    ASSERT_EQ(timers.at(recovery).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    failStop = false;
    FireTimer(lifetime);
    // 不以生命周期事件绕过低频恢复，也不重置已经耗尽的快速重试次数。
    EXPECT_EQ(stopRequests, CDSM_ADV_STM_RETRY_MAX + 1);
    EXPECT_EQ(set->requestTimer, recovery);
    EXPECT_EQ(set->advStm.retryCount, CDSM_ADV_STM_RETRY_MAX + 1);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_FALSE(set->advStm.wantRunning);
    FireTimer(recovery);
    EXPECT_EQ(stopRequests, CDSM_ADV_STM_RETRY_MAX + 2);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: StopSubmissionFailureBoundsFastRetriesAndKeepsRecovery");
}

TEST_F(CDSM_INVITE_ADV_TEST, DisableFailureDoesNotReportStopped)
{
    CP_LOG_INFO("[UT_CDSM] start: DisableFailureDoesNotReportStopped");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    StopGroup();
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV, 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOP_FAILED);
    EXPECT_NE(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    FireTimer(set->requestTimer);
    EXPECT_EQ(stopRequests, 2);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    CP_LOG_INFO("[UT_CDSM] end: DisableFailureDoesNotReportStopped");
}

TEST_F(CDSM_INVITE_ADV_TEST, LostUpperDisableResultStillRemovesResource)
{
    CP_LOG_INFO("[UT_CDSM] start: LostUpperDisableResultStillRemovesResource");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    StopGroup();
    auto node = DevdGetAdvNode(set->advHandle, DEVD_ADV_LIST);
    ASSERT_NE(node, nullptr);
    node->status = DEVD_SLE_STATUS_IDLE;
    node->advStatus = DEVD_CBK_EVENT_DISABLE_ADV;
    FireTimer(set->requestTimer);
    EXPECT_EQ(stopRequests, 1);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    CP_LOG_INFO("[UT_CDSM] end: LostUpperDisableResultStillRemovesResource");
}

TEST_F(CDSM_INVITE_ADV_TEST, RemoveFailureRetainsHandleUntilConfirmed)
{
    CP_LOG_INFO("[UT_CDSM] start: RemoveFailureRetainsHandleUntilConfirmed");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV, 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_REMOVE_FAILED);
    EXPECT_EQ(set->advHandle, handle);
    FireTimer(set->requestTimer);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: RemoveFailureRetainsHandleUntilConfirmed");
}

TEST_F(CDSM_INVITE_ADV_TEST, RemoveTimeoutIgnoresDuplicateStopAndRejectsStart)
{
    CP_LOG_INFO("[UT_CDSM] start: RemoveTimeoutIgnoresDuplicateStopAndRejectsStart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    EXPECT_EQ(removeRequests, 1); // 旧Remove仍在途，不重叠下发。
    ASSERT_NE(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(timers.at(set->requestTimer).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    const auto recoveryTimer = set->requestTimer;
    StopGroup();
    EXPECT_EQ(set->requestTimer, recoveryTimer);
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(timers.at(set->requestTimer).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    NLSTK_CdsmStartAdv(&g_addr1);
    DrainTasks();
    EXPECT_EQ(startRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: RemoveTimeoutIgnoresDuplicateStopAndRejectsStart");
}

TEST_F(CDSM_INVITE_ADV_TEST, DuplicateStopDoesNotResubmitRemoveWithoutWatchdog)
{
    CP_LOG_INFO("[UT_CDSM] start: DuplicateStopDoesNotResubmitRemoveWithoutWatchdog");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    failRequestTimer = true;
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    ASSERT_EQ(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(removeRequests, 1);
    for (int i = 0; i < 10; ++i) {
        StopGroup();
    }
    EXPECT_EQ(removeRequests, 1);
    EXPECT_EQ(set->advHandle, handle);
    EXPECT_EQ(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
    failRequestTimer = false;
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: DuplicateStopDoesNotResubmitRemoveWithoutWatchdog");
}

TEST_F(CDSM_INVITE_ADV_TEST, SlowRemoveRecoveryFinishesPendingDeletionWithoutExternalStop)
{
    CP_LOG_INFO("[UT_CDSM] start: SlowRemoveRecoveryFinishesPendingDeletionWithoutExternalStop");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto gid = set->gid;
    const auto handle = set->advHandle;
    failRemove = true;
    NLSTK_CdsmRemoveSet(gid);
    DrainTasks();
    ASSERT_TRUE(set->deletePending);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    EXPECT_EQ(removeRequests, CDSM_ADV_STM_RETRY_MAX + 1);
    ASSERT_NE(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(timers.at(set->requestTimer).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    EXPECT_EQ(NLSTK_CdsmCreateSet(&g_addr1), UINT32_MAX);
    failRemove = false;
    FireTimer(set->requestTimer);
    EXPECT_EQ(removeRequests, CDSM_ADV_STM_RETRY_MAX + 2);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(CdsmFindCoopSetById(gid), nullptr);
    EXPECT_TRUE(timers.empty());
    EXPECT_NE(NLSTK_CdsmCreateSet(&g_addr1), UINT32_MAX);
    CP_LOG_INFO("[UT_CDSM] end: SlowRemoveRecoveryFinishesPendingDeletionWithoutExternalStop");
}

TEST_F(CDSM_INVITE_ADV_TEST, SlowRecoveryCountSaturatesAndModuleDisableCancelsTimer)
{
    CP_LOG_INFO("[UT_CDSM] start: SlowRecoveryCountSaturatesAndModuleDisableCancelsTimer");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    failRemove = true;
    StopGroup();
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    for (int i = 0; i < 300; ++i) {
        ASSERT_NE(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
        FireTimer(set->requestTimer);
    }
    EXPECT_EQ(set->advStm.retryCount, CDSM_ADV_STM_RETRY_MAX + 1);
    EXPECT_EQ(timers.at(set->requestTimer).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    CdsmDisable();
    EXPECT_TRUE(timers.empty());
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_FALSE(set->advStm.removeFailed);
    CP_LOG_INFO("[UT_CDSM] end: SlowRecoveryCountSaturatesAndModuleDisableCancelsTimer");
}

TEST_F(CDSM_INVITE_ADV_TEST, ExplicitRemoveFailureRetriesAfterBusyMarkerAndKeepsSlowSchedule)
{
    CP_LOG_INFO("[UT_CDSM] start: ExplicitRemoveFailureRetriesAfterBusyMarkerAndKeepsSlowSchedule");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    StopGroup();
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_REMOVE_ADV, 1);
    EXPECT_TRUE(set->advStm.removeFailed);
    EXPECT_EQ(timers.at(set->requestTimer).expires, CDSM_ADV_RECOVERY_TIMEOUT_MS);
    FireTimer(set->requestTimer);
    EXPECT_EQ(removeRequests, 2);
    EXPECT_FALSE(set->advStm.removeFailed);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: ExplicitRemoveFailureRetriesAfterBusyMarkerAndKeepsSlowSchedule");
}

TEST_F(CDSM_INVITE_ADV_TEST, BusyModeChangeAndRepeatedStopKeepRecoverySchedule)
{
    CP_LOG_INFO("[UT_CDSM] start: BusyModeChangeAndRepeatedStopKeepRecoverySchedule");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    auto node = DevdGetAdvNode(set->advHandle, DEVD_ADV_LIST);
    ASSERT_NE(node, nullptr);
    node->status = DEVD_SLE_STATUS_SET_ADV_DATA;
    const auto deadline = set->advStm.deadlineMs;
    ChangeMode(true);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPING);
    const auto pending = set->requestTimer;
    StopGroup();
    ChangeMode(true);
    EXPECT_EQ(set->requestTimer, pending);
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    const auto recovery = set->requestTimer;
    StopGroup();
    EXPECT_EQ(set->requestTimer, recovery);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(set->advStm.deadlineMs, deadline);
    node->status = DEVD_SLE_STATUS_IDLE;
    FireTimer(set->requestTimer);
    EXPECT_EQ(stopRequests, 1);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: BusyModeChangeAndRepeatedStopKeepRecoverySchedule");
}

TEST_F(CDSM_INVITE_ADV_TEST, SlowRecoveryCompletesWhenDevdNodeAlreadyRemoved)
{
    CP_LOG_INFO("[UT_CDSM] start: SlowRecoveryCompletesWhenDevdNodeAlreadyRemoved");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    for (int i = 0; i <= CDSM_ADV_STM_RETRY_MAX; ++i) {
        FireTimer(set->requestTimer);
    }
    DevdRemoveAdvNode(handle, DEVD_ADV_LIST);
    FireTimer(set->requestTimer);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: SlowRecoveryCompletesWhenDevdNodeAlreadyRemoved");
}

TEST_F(CDSM_INVITE_ADV_TEST, InitialCallStateAndDualMacSelectMode)
{
    CP_LOG_INFO("[UT_CDSM] start: InitialCallStateAndDualMacSelectMode");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    ChangeMode(true);
    StartGroup(set);
    EXPECT_EQ(lastInterval, 0x320u);
    const auto handle = set->advHandle;
    StopGroup();
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    COMMON_GetExtFuncList()->isSupportDualMac = []() { return true; };
    StartGroup(set);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    ChangeMode(false);
    ChangeMode(true);
    EXPECT_EQ(stopRequests, 1);
    CP_LOG_INFO("[UT_CDSM] end: InitialCallStateAndDualMacSelectMode");
}

TEST_F(CDSM_INVITE_ADV_TEST, SameModeDoesNotSubmitCommands)
{
    CP_LOG_INFO("[UT_CDSM] start: SameModeDoesNotSubmitCommands");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(false);
    ChangeMode(false);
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
    NLSTK_CdsmStartAdv(&g_addr1);
    DrainTasks();
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    failLifetimeTimer = false;
    failRequestTimer = true;
    NLSTK_CdsmStartAdv(&g_addr1);
    DrainTasks();
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: TimerCreationFailurePreventsStarting");
}

TEST_F(CDSM_INVITE_ADV_TEST, StartSubmissionAndCryptoFailureCleanUp)
{
    CP_LOG_INFO("[UT_CDSM] start: StartSubmissionAndCryptoFailureCleanUp");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    failStart = true;
    NLSTK_CdsmStartAdv(&g_addr1);
    DrainTasks();
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_FAILED);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    failStart = false;
    SmGetAlgoFuncs()->randNumFunc = [](uint8_t *, uint8_t) -> bool { return false; };
    NLSTK_CdsmStartAdv(&g_addr1);
    DrainTasks();
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: StartSubmissionAndCryptoFailureCleanUp");
}

TEST_F(CDSM_INVITE_ADV_TEST, RestartFailureDoesNotLeakRunningState)
{
    CP_LOG_INFO("[UT_CDSM] start: RestartFailureDoesNotLeakRunningState");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    ChangeMode(true);
    failStart = true;
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_FAILED);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: RestartFailureDoesNotLeakRunningState");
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

TEST_F(CDSM_INVITE_ADV_TEST, ModuleDisableClearsTimersAndModeCache)
{
    CP_LOG_INFO("[UT_CDSM] start: ModuleDisableClearsTimersAndModeCache");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    ChangeMode(true);
    StartGroup(set);
    CdsmDisable();
    EXPECT_TRUE(timers.empty());
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    StartGroup(set);
    EXPECT_EQ(lastInterval, DEVD_ADV_INTERVAL_MIN);
    CP_LOG_INFO("[UT_CDSM] end: ModuleDisableClearsTimersAndModeCache");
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
    NLSTK_CdsmStartAdv(&g_addr1);
    DrainTasks();
    EXPECT_EQ(startRequests, 0);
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
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_TRUE(set->timer == CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    CP_LOG_INFO("[UT_CDSM] end: TerminationEndsInvitation");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationDuringStartPreventsLateEnableFromRunning)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationDuringStartPreventsLateEnableFromRunning");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STARTING);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 1);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: TerminationDuringStartPreventsLateEnableFromRunning");
}

TEST_F(CDSM_INVITE_ADV_TEST, TerminationDuringModeChangePreventsRestart)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationDuringModeChangePreventsRestart");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    ChangeMode(true);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    ASSERT_TRUE(set->advStm.wantRunning);
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV);
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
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

TEST_F(CDSM_INVITE_ADV_TEST, TerminationFailureDuringModeChangeStillEndsInvitation)
{
    CP_LOG_INFO("[UT_CDSM] start: TerminationFailureDuringModeChangeStillEndsInvitation");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set);
    const auto handle = set->advHandle;
    const auto timer = set->timer;
    ChangeMode(true);
    ASSERT_EQ(set->advStm.state, CDSM_ADV_STM_STOPPING);
    ASSERT_TRUE(set->advStm.wantRunning);
    EmitEvent(handle, DEVD_CBK_EVENT_TERMINATED_ADV, 1);
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOP_FAILED);
    EXPECT_EQ(set->timer, timer);
    EmitEvent(handle, DEVD_CBK_EVENT_DISABLE_ADV);
    EXPECT_EQ(startRequests, 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_TRUE(timers.empty());
    CP_LOG_INFO("[UT_CDSM] end: TerminationFailureDuringModeChangeStillEndsInvitation");
}

TEST_F(CDSM_INVITE_ADV_TEST, InvalidArgumentsAndSubmissionFailureAreReported)
{
    CP_LOG_INFO("[UT_CDSM] start: InvalidArgumentsAndSubmissionFailureAreReported");
    NLSTK_CdsmStartAdv(nullptr);
    NLSTK_CdsmStopAdv(nullptr);
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    EXPECT_CALL(scheduleMock, SchedulePostTask).WillOnce(TEST_SchedulePostTaskStubFail).RetiresOnSaturation();
    NLSTK_CdsmStartAdv(&g_addr1);
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: InvalidArgumentsAndSubmissionFailureAreReported");
}

TEST_F(CDSM_INVITE_ADV_TEST, CallbackRegistrationCopiesBothHandlersBeforeAsyncTask)
{
    CP_LOG_INFO("[UT_CDSM] start: CallbackRegistrationCopiesBothHandlersBeforeAsyncTask");
    NLSTK_CdsmCallbacks_S callbacks = {};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    callbacks = {Stub_CdsmEventCbk, Stub_CdsmAdvEventCbk};
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    EXPECT_EQ(CdsmGetAdvEventCbk(), Stub_CdsmAdvEventCbk);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    EXPECT_EQ(CdsmGetAdvEventCbk(), nullptr);
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    callbacks = {};
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    EXPECT_EQ(CdsmGetAdvEventCbk(), nullptr);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    EXPECT_EQ(CdsmGetAdvEventCbk(), Stub_CdsmAdvEventCbk);
    CP_LOG_INFO("[UT_CDSM] end: CallbackRegistrationCopiesBothHandlersBeforeAsyncTask");
}

TEST_F(CDSM_INVITE_ADV_TEST, CallbackRegistrationSupportsOptionalHandlers)
{
    CP_LOG_INFO("[UT_CDSM] start: CallbackRegistrationSupportsOptionalHandlers");
    NLSTK_CdsmCallbacks_S callbacks = {Stub_CdsmEventCbk, nullptr};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    EXPECT_EQ(CdsmGetAdvEventCbk(), nullptr);
    callbacks = {nullptr, Stub_CdsmAdvEventCbk};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    EXPECT_EQ(CdsmGetAdvEventCbk(), Stub_CdsmAdvEventCbk);
    CP_LOG_INFO("[UT_CDSM] end: CallbackRegistrationSupportsOptionalHandlers");
}

TEST_F(CDSM_INVITE_ADV_TEST, InvalidCallbackRegistrationPreservesExistingHandlers)
{
    CP_LOG_INFO("[UT_CDSM] start: InvalidCallbackRegistrationPreservesExistingHandlers");
    const auto pendingCount = tasks.size();
    NLSTK_CdsmRegisterCallbacks(nullptr);
    EXPECT_EQ(tasks.size(), pendingCount);
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    EXPECT_EQ(CdsmGetAdvEventCbk(), Stub_CdsmAdvEventCbk);
    EXPECT_CALL(scheduleMock, SchedulePostTask).WillOnce(TEST_SchedulePostTaskStubFail).RetiresOnSaturation();
    NLSTK_CdsmCallbacks_S callbacks = {};
    NLSTK_CdsmRegisterCallbacks(&callbacks);
    DrainTasks();
    EXPECT_EQ(CdsmGetEventCbk(), Stub_CdsmEventCbk);
    EXPECT_EQ(CdsmGetAdvEventCbk(), Stub_CdsmAdvEventCbk);
    CP_LOG_INFO("[UT_CDSM] end: InvalidCallbackRegistrationPreservesExistingHandlers");
}

TEST_F(CDSM_INVITE_ADV_TEST, ControllerEnableFailureCleansUpWithoutRunning)
{
    CP_LOG_INFO("[UT_CDSM] start: ControllerEnableFailureCleansUpWithoutRunning");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    const auto handle = set->advHandle;
    EmitEvent(handle, DEVD_CBK_EVENT_ENABLE_ADV, 1);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_FAILED);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_REMOVING);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EmitEvent(handle, DEVD_CBK_EVENT_REMOVE_ADV);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    CP_LOG_INFO("[UT_CDSM] end: ControllerEnableFailureCleansUpWithoutRunning");
}

TEST_F(CDSM_INVITE_ADV_TEST, IndependentGroupsHaveIndependentTimersAndStopTargets)
{
    CP_LOG_INFO("[UT_CDSM] start: IndependentGroupsHaveIndependentTimersAndStopTargets");
    auto first = CreateGroup();
    ASSERT_NE(first, nullptr);
    StartGroup(first);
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
    NLSTK_CdsmStartAdv(&third);
    DrainTasks();
    if (CfgdbGetMaxAdvNodesNum() < 2) {
        // The original UT configuration allows only one advertising set by default.
        EXPECT_EQ(second->advState, CDSM_ADV_STATE_FAILED);
        EXPECT_EQ(second->advHandle, INVALID_ADV_HANDLE);
        EXPECT_EQ(second->timer, CDSM_TIMER_NO_USED_HANDLE);
    } else {
        const auto secondHandle = second->advHandle;
        EmitEvent(secondHandle, DEVD_CBK_EVENT_ENABLE_ADV);
        EXPECT_NE(firstTimer, second->timer);
        EXPECT_NE(first->advHandle, secondHandle);
        FireTimer(second->timer);
        EmitEvent(secondHandle, DEVD_CBK_EVENT_DISABLE_ADV);
        EmitEvent(secondHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    }
    EXPECT_EQ(second->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(first->advStm.state, CDSM_ADV_STM_RUNNING);
    EXPECT_EQ(first->timer, firstTimer);
    CP_LOG_INFO("[UT_CDSM] end: IndependentGroupsHaveIndependentTimersAndStopTargets");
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

TEST_F(CDSM_INVITE_ADV_TEST, AdvCallbackIsClearedOnModuleDeinitialization)
{
    CP_LOG_INFO("[UT_CDSM] start: AdvCallbackIsClearedOnModuleDeinitialization");
    EXPECT_EQ(CdsmGetAdvEventCbk(), Stub_CdsmAdvEventCbk);
    CdsmDeInit();
    EXPECT_EQ(CdsmGetAdvEventCbk(), nullptr);
    EXPECT_EQ(CdsmGetEventCbk(), nullptr);
    CdsmInit();
    CP_LOG_INFO("[UT_CDSM] end: AdvCallbackIsClearedOnModuleDeinitialization");
}

TEST_F(CDSM_INVITE_ADV_TEST, GroupCreationInitializesAdvertisingWithoutEventsOrTimers)
{
    CP_LOG_INFO("[UT_CDSM] start: GroupCreationInitializesAdvertisingWithoutEventsOrTimers");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advStm.mode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(set->advStm.retryCount, 0);
    EXPECT_EQ(set->advStm.deadlineMs, 0u);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(set->advState, CDSM_ADV_STATE_STOPPED);
    EXPECT_TRUE(timers.empty());
    EXPECT_TRUE(g_advEvents.empty());
    EXPECT_EQ(startRequests, 0);
    EXPECT_EQ(stopRequests, 0);
    EXPECT_EQ(removeRequests, 0);
    CP_LOG_INFO("[UT_CDSM] end: GroupCreationInitializesAdvertisingWithoutEventsOrTimers");
}

TEST_F(CDSM_INVITE_ADV_TEST, ResetCancelsTimersPreservesPendingDeletionAndNotifiesOnce)
{
    CP_LOG_INFO("[UT_CDSM] start: ResetCancelsTimersPreservesPendingDeletionAndNotifiesOnce");
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    ASSERT_EQ(timers.size(), 2u);
    const auto gid = set->gid;
    set->deletePending = true;
    const auto eventCount = g_advEvents.size();
    CdsmAdvStmReset(set);
    EXPECT_TRUE(timers.empty());
    EXPECT_EQ(set->advStm.state, CDSM_ADV_STM_IDLE);
    EXPECT_EQ(set->advStm.mode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_EQ(set->advStm.targetMode, CDSM_ADV_MODE_DEFAULT);
    EXPECT_FALSE(set->advStm.wantRunning);
    EXPECT_EQ(set->advStm.deadlineMs, 0u);
    EXPECT_EQ(set->advHandle, INVALID_ADV_HANDLE);
    EXPECT_EQ(set->timer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_EQ(set->requestTimer, CDSM_TIMER_NO_USED_HANDLE);
    EXPECT_TRUE(set->deletePending);
    EXPECT_EQ(set->gid, gid);
    ASSERT_EQ(g_advEvents.size(), eventCount + 1);
    EXPECT_EQ(g_advEvents.back().state, CDSM_ADV_STATE_STOPPED);
    CdsmAdvStmReset(set);
    EXPECT_EQ(g_advEvents.size(), eventCount + 1);
    EXPECT_TRUE(set->deletePending);
    CP_LOG_INFO("[UT_CDSM] end: ResetCancelsTimersPreservesPendingDeletionAndNotifiesOnce");
}

TEST_F(CDSM_INVITE_ADV_TEST, AdapterNormalizesDevdStates)
{
    CP_LOG_INFO("[UT_CDSM] start: AdapterNormalizesDevdStates");
    EXPECT_EQ(CdsmAdvAdapterGetState(INVALID_ADV_HANDLE), CDSM_ADV_ADAPTER_ABSENT);
    auto set = CreateGroup();
    ASSERT_NE(set, nullptr);
    StartGroup(set, false);
    auto node = DevdGetAdvNode(set->advHandle, DEVD_ADV_LIST);
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(CdsmAdvAdapterGetState(set->advHandle), CDSM_ADV_ADAPTER_BUSY);
    node->status = DEVD_SLE_STATUS_IDLE;
    const uint8_t disabledStatuses[] = {ADV_DISABLED, DEVD_CBK_EVENT_DISABLE_ADV};
    for (uint8_t status : disabledStatuses) {
        node->advStatus = status;
        EXPECT_EQ(CdsmAdvAdapterGetState(set->advHandle), CDSM_ADV_ADAPTER_DISABLED);
    }
    const uint8_t enabledStatuses[] = {ADV_ENABLED, DEVD_CBK_EVENT_ENABLE_ADV, UINT8_MAX};
    for (uint8_t status : enabledStatuses) {
        node->advStatus = status;
        EXPECT_EQ(CdsmAdvAdapterGetState(set->advHandle), CDSM_ADV_ADAPTER_ENABLED);
    }
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_ENABLE_ADV);
    StopGroup();
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_DISABLE_ADV);
    EmitEvent(set->advHandle, DEVD_CBK_EVENT_REMOVE_ADV);
    CP_LOG_INFO("[UT_CDSM] end: AdapterNormalizesDevdStates");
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