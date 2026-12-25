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

#include "fuzzer/FuzzedDataProvider.h"
#include "dlilayer_fuzzer.h"
#include "securec.h"

#include "dli_layer.h"
#include "dli_layer_stru.h"
#include "dli_layer_config.h"
#include "dli_thread.h"
#include "dli_layer_utils.h"
#include "dli_layer_callback.h"
#include "dli_callback.h"
#include "sdf_worker.h"
#include "dli_def.h"
#include "dli_event.h"
#include "dli_event_struct.h"
#include "dli_log.h"
#include "sdf_thread.h"
#include "sdf_evc.h"
#include "sdf_buff.h"
#include "dli_sapi.h"
#include "SleDliLayerAdapter.h"


#define DLI_TEST_SEND_MAX_LEN 100
static SleDliCallbackFunc g_func = {NULL, NULL};
extern "C" int SleHalInit(SleDliCallbackFunc *func)
{
    if (func != NULL && func->initializationComplete != NULL) {
        func->initializationComplete(SUCCESS);
        g_func = *func;
    }
    return 0;
}

extern "C" void SleReset()
{
    return;
}

// send to drive
extern "C" int SleSendDliPacket(const SlePacket *packet)
{
    if (packet == NULL || packet->size > DLI_TEST_SEND_MAX_LEN) {
        return -1;
    }
    return 0;
}

extern "C" void SleHalClose(void)
{
}

namespace OHOS {
/* PR#331 编译修复（二轮）：定义在调用点之后，OHOS 作用域内补前向声明 */
void FuzzDliLayerFragmentSeq(uint8_t* data, size_t size);

    const uint16_t MIN_ACB_LEN = 3;
    const uint16_t TEST_DEFAULT_NUM = 10;
    const uint32_t DLI_FUZZ_TEST_SLEEP_TIME = 100;
    const int DLI_FUZZ_BLOCK_TIMEOUT = 1000;
    /* DLI_SetCallback 三必选回调的同步桩：本工程 sources 无 cp_worker.c，直接执行
     * 任务与释放（照 hadm_fuzzer SchedulePostTask 同步 mock 模式）。注册后
     * DLI_PacketReceived 的 ACB/EVENT 包分发（DLI_PostOtherThread/DLI_PostTask）
     * 才能真正进入重组/命令节点路径（此前全进程未注册，全部空转）。 */
    static uint32_t FuzzDliPostOtherThreadSync(SDF_WorkCb cb, void *arg, SDF_FreeWorkArg freeCb)
    {
        if (cb != NULL) {
            cb(arg);
        }
        if (freeCb != NULL) {
            freeCb(arg);
        }
        return 0;
    }

    static uint32_t FuzzDliPostOtherBlockedThreadSync(SDF_WorkCb cb, void *arg, SDF_FreeWorkArg freeCb,
        int timeout)
    {
        (void)timeout;
        return FuzzDliPostOtherThreadSync(cb, arg, freeCb);
    }

    void FuzzWriteLog(uint16_t type, const uint8_t *data, uint32_t len, int result)
    {
    }

    void FuzzDlilayRecvData(uint8_t *data, uint32_t len, SlePacketType type)
    {
        SlePacket packet = {data, len};
        if (g_func.dliPacketReceived != NULL) {
            g_func.dliPacketReceived(type, &packet);
        }
    }

    void FuzzDliAcbRecvHander(uint16_t lcid, SDF_Buff_S *buf)
    {
        (void)lcid;
        (void)buf; /* 缓冲区由 DLI 层在回调返回后释放（dli_layer.c:468/:479），这里不重复释放 */
    }

    void FuzzDliRecvEventHandler(uint16_t event, void *context, const uint8_t *data, uint32_t len)
    {
        (void)event;
        (void)context;
        (void)data;
        (void)len;
    }

    void FuzzDliWriteFileHandler(uint16_t type, const uint8_t *data, uint32_t len, int result)
    {
       (void)type;
       (void)data;
       (void)len;
       (void)result;
    }

    void FuzzDliLayerApi(uint8_t* data, size_t size)
    {
        DLI_CmdStru *cmd = DLI_DefaultCmdStruCreate(1, 1, data, size);
        DLI_CmdSend(cmd);
        DLI_CmdSend(NULL);
        DLI_PostNextTask(DLI_CMD_TASK);
        DLI_CmdNumSet(1);
        DLI_PostNextTask(DLI_CMD_TASK);
        SDF_ThreadSleep(DLI_FUZZ_TEST_SLEEP_TIME);

        SDF_Buff_S *buf = SDF_BuffNewWithReserve(size);
        (void)memcpy_s(SDF_BuffAppend(buf, size), SDF_BuffTailRoom(buf), data, size);
        DLI_DataStru *dataStru = DLI_DefaultDataStruCreate(0, DLI_DATATYPE_ACB, 0, 0, buf);
        uint16_t len = size < MIN_ACB_LEN ? size : size / MIN_ACB_LEN;
        DLI_AllDataSet(len, OHOS::TEST_DEFAULT_NUM, 0, 0);
        DLI_DataSend(dataStru);
        SDF_ThreadSleep(DLI_FUZZ_TEST_SLEEP_TIME);
        FuzzDlilayRecvData(data, size, static_cast<SlePacketType>(*data));
        SDF_ThreadSleep(DLI_FUZZ_TEST_SLEEP_TIME);
        /* 合法 ACB FULL 帧（RX 帧头 4 字节：handle(2) + len(2)，无 type 字节） */
        uint8_t tmp[] = {0x20, 0x00, 0x10, 0x00, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
            0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01};
        FuzzDlilayRecvData(tmp, sizeof(tmp), static_cast<SlePacketType>(DLI_DATATYPE_ACB));
    }

    void FuzzDliLayerCallbackApi(uint8_t* data, size_t size)
    {
        FuzzedDataProvider provider(data, size);
        uint16_t lcid = provider.ConsumeIntegral<uint16_t>();
        DLI_AcbRecvHander(lcid, NULL);
        DLI_AcbRecvHander(lcid, NULL);

        DLI_SetRecvEventCallback(NULL);
        DLI_EventRecvHandler(0, NULL, data, size);
        DLI_SetRecvEventCallback(FuzzDliRecvEventHandler);
        DLI_EventRecvHandler(0, NULL, data, size);
    }

    void FuzzDliLayerUtilsApi(uint8_t* data, size_t size)
    {
        FuzzedDataProvider provider(data, size);
        uint16_t cmdIn = provider.ConsumeIntegral<uint16_t>();
        uint16_t event = provider.ConsumeIntegral<uint16_t>();
        DLI_CmdStru *cmd = DLI_DefaultCmdStruCreate(cmdIn, event, data, size);
        DLI_CmdTxNode *node = DLI_CmdNodeCreate(cmd);
        DLI_CmdNodeDestroy((void *)node);

        uint16_t lcid = provider.ConsumeIntegral<uint16_t>();
        uint16_t type = provider.ConsumeIntegral<uint16_t>();
        uint8_t ts = provider.ConsumeIntegral<uint8_t>();
        uint8_t prio = provider.ConsumeIntegral<uint8_t>();

        DLI_DataStru *dataInfo = DLI_DefaultDataStruCreate(lcid, type, ts, prio, NULL);
        DLI_DataStruDestroy(dataInfo);

        uint16_t bufSize = provider.ConsumeIntegral<uint16_t>();
        std::vector<uint8_t> bufData = provider.ConsumeBytes<uint8_t>(bufSize);
        SDF_Buff_S *buf = SDF_BuffNew(bufData.size());
        uint8_t *recvData = SDF_BuffAppend(buf, bufData.size());
        if (buf == NULL || recvData == NULL) {
            SDF_BuffFree(buf);
            DLI_LOGE("DLI_PacketReceived SDF_BuffNew error");
            return;
        }
        (void)memcpy_s(recvData, SDF_BuffLenGet(buf), bufData.data(), bufData.size());

        uint16_t pb = provider.ConsumeIntegral<uint16_t>();
        DLI_RecvDataNode *recvDataNode = DLI_RecvDataNodeCreate(lcid, pb, buf);
        (void)DLI_ReciveDataUpdate(recvDataNode, lcid, pb, buf);
        DLI_RecvDataNodeDestroy(recvDataNode);
    }

    void FuzzDliLayerConfigApi(uint8_t* data, size_t size)
    {
        FuzzedDataProvider provider(data, size);
        uint16_t acbLen = provider.ConsumeIntegral<uint16_t>();
        uint16_t acbNum = provider.ConsumeIntegral<uint16_t>();
        uint16_t icbLen = provider.ConsumeIntegral<uint16_t>();
        uint16_t icbNum = provider.ConsumeIntegral<uint16_t>();
        DLI_AllDataSet(acbLen, acbNum, icbLen, icbNum);

        uint8_t tmpSize = provider.ConsumeIntegral<uint8_t>();
        std::vector<uint8_t> tmpData = provider.ConsumeBytes<uint8_t>(tmpSize);
        uint8_t tmp[TEST_DEFAULT_NUM] = {0};
        (void)memcpy_s(tmp, sizeof(tmp),
            tmpData.data(), tmpData.size() > TEST_DEFAULT_NUM ? TEST_DEFAULT_NUM : tmpData.size());

        DLI_DataType type = static_cast<DLI_DataType>(provider.ConsumeIntegral<uint8_t>());
        DLI_DataNumGet(type);
        DLI_DataLenGet(type);
    }

    /* 生产路径 DLI_Disable 通过 DLI_BlockPostTask 投递到 DLI 线程执行，与命令/事件/定时器
     * 回调串行；主线程直调 DLI_LayerDisable 会与异步任务并发释放 cmdTx 节点。 */
    static void FuzzDliLayerDisableOnThread(void *arg)
    {
        (void)arg;
        DLI_LayerDisable();
    }

    void FuzzDliLayerAllApi(uint8_t* data, size_t size)
    {
        DLI_LOGE("FuzzDliLayerAllApi enter");
        DLI_LayerInit();
        DLI_LayerEnable();
        DLI_Callback dliCb = {0};
        dliCb.postOtherThread = OHOS::FuzzDliPostOtherThreadSync;
        dliCb.postOtherBlockedThread = OHOS::FuzzDliPostOtherBlockedThreadSync;
        dliCb.recvAcbHandler = OHOS::FuzzDliAcbRecvHander;
        (void)DLI_SetCallback(&dliCb);
        FuzzDliLayerApi(data, size);
        FuzzDliLayerCallbackApi(data, size);
        FuzzDliLayerFragmentSeq(data, size);
        FuzzDliLayerUtilsApi(data, size);
        FuzzDliLayerConfigApi(data, size);
        (void)DLI_BlockPostTask(FuzzDliLayerDisableOnThread, nullptr, nullptr, DLI_FUZZ_BLOCK_TIMEOUT);
        DLI_LayerDeinit();
        DLI_LOGE("FuzzDliLayerAllApi exit");
    }

    /* FUZZ-012: 分片重组序列——同 lcid 连续 FULL/FIRST/MIDDLE/LAST 真实帧投递
     * DLI_AcbRecvHander（覆盖 dli_layer.c:467/:478 两条真实投递路径）；超 FragmentMaxLen
     * 的 DataSend 触发 DLI_SplitData 真实分片；结构化 CMD_STATUS 回执触发
     * 命令节点回收（dli_layer.c:597 CmdNodeRemove 路径）。 */
    void FuzzDliLayerFragmentSeq(uint8_t* data, size_t size)
    {
        FuzzedDataProvider provider(data, size);
        constexpr uint16_t lcidMask = 0x0FFF;
        constexpr uint16_t rxLenOffset = 2;
        constexpr uint16_t opcodeByteLen = 2;
        uint16_t lcid = static_cast<uint16_t>(provider.ConsumeIntegral<uint16_t>() & lcidMask);
        uint16_t cmdOpcode = provider.ConsumeIntegral<uint16_t>(); /* EVENT 帧回执 opcode */

        /* ACB 帧走真实收包入口 g_func.dliPacketReceived（SleHalInit 桩保存的
         * DLI_PacketReceived）：RX 帧头 4 字节无 type 字段，格式为
         * handle|lid|pb<<12 (2) + len (2) + payload；解析后经 AcbPacketReceived →
         * 重组状态机 DLI_ReceiveDataNodeUpdate（dli_layer.c:472/:475）→ 投递 recvAcbHandler。 */
        static const DLI_PbFlag pbStages[] = {
            DLI_FULL_FRAGMENT, DLI_FIRST_FRAGMENT, DLI_MIDDLE_FRAGMENT, DLI_LAST_FRAGMENT,
        };
        for (size_t s = 0; s < sizeof(pbStages) / sizeof(pbStages[0]); s++) {
            uint16_t payloadLen = (uint16_t)(provider.ConsumeIntegral<uint8_t>() + 1);
            uint8_t frame[UINT8_MAX + 1 + DLI_HEADER_WITHOUT_TYPE_SIZE] = {0};
            uint32_t frameLen = (uint32_t)(DLI_HEADER_WITHOUT_TYPE_SIZE + payloadLen);
            uint16_t flags = (uint16_t)(lcid | ((uint16_t)pbStages[s] << 12));
            DLI_ENCODE2BYTE(frame, flags);
            DLI_ENCODE2BYTE(frame + rxLenOffset, payloadLen);
            for (uint16_t i = 0; i < payloadLen; i++) {
                frame[DLI_HEADER_WITHOUT_TYPE_SIZE + i] = provider.ConsumeIntegral<uint8_t>();
            }
            if (g_func.dliPacketReceived != NULL) {
                SlePacket packet = {frame, frameLen};
                g_func.dliPacketReceived(static_cast<SlePacketType>(DLI_DATATYPE_ACB), &packet);
            }
        }

        /* EVENT 帧（STATUS/COMPLETE）同入口 → DLI_EventPacketReceived →
         * DLI_CmdNodeRemove（dli_layer.c:597）：RX 格式为 event(2) + len(2) + opcode(2)。 */
        if (g_func.dliPacketReceived != NULL) {
            uint8_t evtFrame[DLI_HEADER_WITHOUT_TYPE_SIZE + opcodeByteLen] = {0};
            DLI_ENCODE2BYTE(evtFrame, DLI_CMD_STATUS_EVT);
            DLI_ENCODE2BYTE(evtFrame + rxLenOffset, opcodeByteLen);
            DLI_ENCODE2BYTE(evtFrame + DLI_HEADER_WITHOUT_TYPE_SIZE, cmdOpcode);
            SlePacket evtPacket = {evtFrame, (uint32_t)sizeof(evtFrame)};
            g_func.dliPacketReceived(static_cast<SlePacketType>(DLI_DATATYPE_EVENT), &evtPacket);
        }

        /* SplitData 直调（公开 API，dli_layer.h:61；红蓝对抗确认 DataSend 链不触发
         * 分片，全仓唯一直调点在 dtap_scheduler——本工程自行构造 fragmentBuf 驱动）。
         * buf 由 DLI_DataStruDestroy 释放，fragmentBuf 自行释放。 */
        uint16_t bigLen = (uint16_t)(DLI_GetFragmentMaxLen() + DLI_HEADER + 64);
        SDF_Buff_S *bigBuf = SDF_BuffNewWithReserve(bigLen);
        if (bigBuf != nullptr) {
            uint8_t *bp = SDF_BuffAppend(bigBuf, bigLen);
            if (bp != nullptr) {
                for (uint16_t i = 0; i < bigLen; i++) {
                    bp[i] = provider.ConsumeIntegral<uint8_t>();
                }
                SDF_Buff_S *fragBufs[2] = {
                    SDF_BuffNewWithReserve(DLI_GetFragmentMaxLen() + DLI_HEADER),
                    SDF_BuffNewWithReserve(DLI_GetFragmentMaxLen() + DLI_HEADER),
                };
                DLI_DataStru *bigData = DLI_DefaultDataStruCreate(lcid, DLI_DATATYPE_ACB, 0, 0, bigBuf);
                if (bigData != nullptr) {
                    if (fragBufs[0] != nullptr && fragBufs[1] != nullptr) {
                        (void)DLI_SplitData(bigData, fragBufs, 2);
                    }
                    DLI_DataStruDestroy(bigData);
                } else {
                    SDF_BuffFree(bigBuf);
                }
                SDF_BuffFree(fragBufs[0]);
                SDF_BuffFree(fragBufs[1]);
            } else {
                SDF_BuffFree(bigBuf);
            }
        }
    }
}

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    (void) argc;
    (void) argv;
    /* staking builds starburst connection */

    (void)SDF_ThreadInit(OHOS::TEST_DEFAULT_NUM);
    (void)SDF_EvcInit();
    DLI_LOGE("dlilayer_fuzzer init success");
    return 0;
}

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (data == nullptr || size == 0) {
        return 0;
    }
    uint8_t *fuzzData = (uint8_t*)malloc(size);
    if (fuzzData == nullptr) {
        return 0;
    }
    memcpy_s(fuzzData, size, data, size);
    OHOS::FuzzDliLayerAllApi(static_cast<uint8_t *>(fuzzData), size);
    free(fuzzData);
    return 0;
}
