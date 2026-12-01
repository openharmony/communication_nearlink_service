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

#include "cm_dli_mocker.h"
#include "dli_cmd.h"
#include "dli_errno.h"

static uint32_t g_icbStubRet = DLI_SUCCESS;

void DLI_SetIcbStubRet(uint32_t ret)
{
    g_icbStubRet = ret;
}

uint32_t DLI_SetICGParam(DLI_ICGParam *param, DLI_ICGCbkParam *cbkParam)
{
    (void)param;
    (void)cbkParam;
    return g_icbStubRet;
}

uint32_t DLI_SetICGAutorateParam(DLI_ICGAutorateParam *param, DLI_ICGCbkParam *cbkParam)
{
    (void)param;
    (void)cbkParam;
    return g_icbStubRet;
}

uint32_t DLI_RemoveICGParam(DLI_CmdOpcode opCode, DLI_ICGCbkParam *cbkParam)
{
    (void)opCode;
    (void)cbkParam;
    return g_icbStubRet;
}

uint32_t DLI_CreateICB(DLI_ICBConnectionParam *param, DLI_ICGCbkParam *cbkParam)
{
    (void)param;
    (void)cbkParam;
    return g_icbStubRet;
}

uint32_t DLI_DisconnectICB(DLI_DisconnectParam *param, DLI_ICGCbkParam *cbkParam)
{
    (void)param;
    (void)cbkParam;
    return g_icbStubRet;
}

uint32_t DLI_AcceptICBReq(DLI_AcceptICBReqParam *param)
{
    (void)param;
    return g_icbStubRet;
}

uint32_t DLI_RejectICBReq(DLI_RejectICBReqParam *param)
{
    (void)param;
    return g_icbStubRet;
}

uint32_t DLI_SetupICBDataPath(DLI_SetupICBDataPathParam *dataPath, DLI_ICGCbkParam *cbkParam)
{
    (void)dataPath;
    (void)cbkParam;
    return g_icbStubRet;
}

uint32_t DLI_RemoveICBDataPath(DLI_RemoveICBDataPathParam *dataPath, DLI_ICGCbkParam *cbkParam)
{
    (void)dataPath;
    (void)cbkParam;
    return g_icbStubRet;
}
