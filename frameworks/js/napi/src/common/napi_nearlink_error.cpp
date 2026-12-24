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

#include "napi_nearlink_error.h"
#include "nearlink_errorcode.h"
#include "napi_nearlink_utils.h"
#include "log.h"
#include <set>

namespace OHOS {
namespace Nearlink {
namespace {
constexpr int32_t NL_ERR_SYSCAP_BASE_CODE = 36100000;
constexpr int32_t NL_ERR_CODE_MAX = 99999;

std::set<int32_t> napiErrInvalidParameterSet = {
    napi_invalid_arg,
    napi_object_expected,
    napi_string_expected,
    napi_name_expected,
    napi_function_expected,
    napi_number_expected,
    napi_boolean_expected,
    napi_array_expected,
    napi_bigint_expected,
    napi_date_expected,
    napi_arraybuffer_expected,
    napi_detachable_arraybuffer_expected,
};

std::map<int32_t, std::string> napiErrCommonMsgMap {
    { NlErrCode::NL_ERR_PERMISSION_FAILED,
        "Permission verification failed. The application does not have the permission required to call the API." },
    { NlErrCode::NL_ERR_SYSTEM_PERMISSION_FAILED,
        "Permission verification failed. A non-system application calls a system API." },
    { NlErrCode::NL_ERR_PROHIBITED_BY_EDM,
        "This function is prohibited by enterprise management policies." },
    { NlErrCode::NL_ERR_INVALID_PARAM, "Invalid parameter." },
    { NlErrCode::NL_ERR_API_NOT_SUPPORT,
        "Capability not supported. Possible causes: 1. The hardware does not support the capability; "
        "2. The chip does not support the capability; 3. A dependent service feature is not supported." },
    { NlErrCode::NL_ERR_EMULATOR, "The capability is not supported on the emulator at this time." },
    { NlErrCode::NL_ERR_SLE_OFF, "NearLink disabled." },
    { NlErrCode::NL_ERR_DATATRANSFER_DUPLICATE_REGISTER, "The UUID is already registered." },
    { NlErrCode::NL_ERR_DATATRANSFER_LIMITED, "Port exceeds the upper limit." },
    { NlErrCode::NL_ERR_DATATRANSFER_NO_REGISTER, "The UUID is not registered." },
    { NlErrCode::NL_ERR_DATATRANSFER_WRITE_DATA_CONGESTED, "Data transmission congested." },
    { NlErrCode::NL_ERR_CONNECTION_NOT_ESTABLISHED, "The connection is not established." },
    { NlErrCode::NL_ERR_INVALID_INTEGER, "Integer out of range." },
    { NlErrCode::NL_ERR_INVALID_ADDRESS, "Invalid address." },
    { NlErrCode::NL_ERR_EMPTY_ARRAY, "Empty array." },
    { NlErrCode::NL_ERR_INVALID_UUID, "Invalid UUID." },
    { NlErrCode::NL_ERR_STANDARD_UUID_NOT_ALLOWED, "NearLink standard UUID not allowed." },
    { NlErrCode::NL_ERR_INVALID_PASSCODE, "Passcode must be a 6-digit number." },
    { NlErrCode::NL_ERR_STRING_LENGTH_LIMITED, "String exceeds maximum length." },
    { NlErrCode::NL_ERR_PEER_NOT_SUPPORT_BATTERY_SERVICE, "The remote device does not support battery service." },
    { NlErrCode::NL_ERR_INTERNAL_ERROR, "Operation failed." },
    { NlErrCode::NL_ERR_CDSM_NOT_SUPPORT, "Coordinated Devices Set Management not supported."},
    { NlErrCode::NL_ERR_INVALID_ADV_ID, "Invalid advertising ID."},
    { NlErrCode::NL_ERR_UNBONDED_DEVICE,
        "Operation failed. Possible causes: The remote device is not paired with the local device." },
    { NlErrCode::NL_ERR_PEER_NOT_VEHICLE_LOCK_DEVICE,
        "Operation failed. Possible causes: The remote device is not a vehicle lock device." },
};

napi_value GenerateBusinessError(napi_env env, int32_t errCode, const std::string &errMsg)
{
    napi_value businessError = nullptr;
    napi_value code = nullptr;
    napi_create_int32(env, errCode, &code);

    napi_value message = nullptr;
    napi_create_string_utf8(env, errMsg.c_str(), NAPI_AUTO_LENGTH, &message);

    napi_create_error(env, nullptr, message, &businessError);
    napi_set_named_property(env, businessError, "code", code);
    return businessError;
}
} // namespace

std::string GetNapiErrMsg(const napi_env &env, const int32_t errCode)
{
    auto iter = napiErrCommonMsgMap.find(errCode);
    if (iter != napiErrCommonMsgMap.end()) {
        return iter->second;
    }
    return "";
}

void HandleSyncErr(const napi_env &env, int32_t errCode)
{
    if (errCode == NlErrCode::NL_NO_ERROR) {
        return;
    }
    if (napiErrInvalidParameterSet.find(errCode) != napiErrInvalidParameterSet.end()) {
        // napi_status中与参数异常相关的枚举值，转换为401
        errCode = static_cast<int32_t>(NlErrCode::NL_ERR_INVALID_PARAM);
    }
    std::string errMsg = "";
    ConvertNapiError(env, errCode, errMsg);
    auto ret = napi_throw(env, GenerateBusinessError(env, errCode, errMsg));
    NL_CHECK_RETURN(ret == napi_ok, "napi_throw failed, ret: %{public}d", ret);
}

void ConvertNapiError(const napi_env &env, int32_t &errCode, std::string &errMsg)
{
    errMsg = GetNapiErrMsg(env, errCode);
    // 如果错误信息无效，表示未识别的错误码，判定为内部错误
    if (errMsg == "") {
        HILOGW("unknown errCode: %{public}d, covert to internal error", errCode);
        errCode = NlErrCode::NL_ERR_INTERNAL_ERROR;
        errMsg = "Operation failed.";
    }

    // 内部错误码转换为标准错误码抛出，错误信息差异化
    if (errCode == NlErrCode::NL_ERR_INVALID_ADV_ID) {
        errCode = NlErrCode::NL_ERR_INVALID_INTEGER;
    } else if (errCode == NlErrCode::NL_ERR_PROFILE_PROHIBITED_BY_EDM ||
        errCode == NlErrCode::NL_ERR_UNBONDED_DEVICE ||
        errCode == NlErrCode::NL_ERR_PEER_NOT_VEHICLE_LOCK_DEVICE) {
        errCode = NlErrCode::NL_ERR_INTERNAL_ERROR;
    }

    // 将错误码转换到正确范围
    if (errCode >= static_cast<int32_t>(NlErrCode::NL_ERR_BASE_SYSCAP) &&
        errCode <= static_cast<int32_t>(NlErrCode::NL_ERR_BASE_SYSCAP) + NL_ERR_CODE_MAX) {
        // 业务错误码10097XXXXX，转换为361XXXXX
        errCode = errCode - static_cast<int32_t>(NlErrCode::NL_ERR_BASE_SYSCAP) + NL_ERR_SYSCAP_BASE_CODE;
    }
}
} // namespace Nearlink
} // namespace OHOS