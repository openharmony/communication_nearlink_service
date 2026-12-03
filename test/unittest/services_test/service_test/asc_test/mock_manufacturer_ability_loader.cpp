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

// 测试目的：整替 ManufacturerAbilityLoader（沿用 mock_ServiceManagerPluginLoader 的
// 链接抢占模式：本文件编入测试可执行文件后，链接器以可执行文件内定义优先解析
// ManufacturerAbilityLoader 符号，libnearlink_device_manager 真实现不再被调用）。
// 背景：真实现 GetAbilityIndex 依赖 dlopen libnearlink_manu_ability.z.so，裸测试进程
// 无该库时恒返回 -1，导致 GetLongRangeVoiceCallAbility / GetDualRecordAbility /
// IsSupportStartPlayMerged 等对端能力与门在第四道门（能力索引 >= 0）处被拦，
// GetManufacturerAbility 的按地址注入无法独立生效。
// 本 mock 默认保持真实现的裸进程行为（GetAbilityIndex 恒 -1，其余方法按
// GetLibInstance 为空返回缺省值）；仅当用例显式打开索引开关后，已知能力名
// 返回固定索引，配合 mock_sle_remote_device_adapter 的按地址能力注入即可
// 打通长距通话/双耳录音等能力与门。
#include "ManufacturerAbilityLoader.h"
#include "IManufacturerAbilityManager.h"
#include "log_util.h"

#include <map>
#include <string>

namespace OHOS {
namespace Nearlink {
namespace {
bool g_mockManuAbilityIndexEnabled = false;
}

void SetMockManuAbilityIndexEnabled(bool enabled)
{
    HILOGI("[ManuAbilityLoader Mocker] ability index enabled = %{public}d", enabled);
    g_mockManuAbilityIndexEnabled = enabled;
}

namespace {
// 能力名到固定索引的映射（与产品能力位图无对应关系，仅用于测试内自洽：
// GetAbilityIndex 返回的索引会作为 GetManufacturerAbility 的入参）
int MockAbilityIndexByName(const std::string &abilityName)
{
    if (abilityName == MANU_ABILITY_QOSID_CONFIG) {
        return 0;
    }
    if (abilityName == MANU_ABILITY_ASC_START_PLAYING_MERGE) {
        return 1;
    }
    if (abilityName == MANU_ABILITY_DUAL_EAR_HIGH_QUALITY_RECORDING) {
        return 2;
    }
    if (abilityName == MANU_ABILITY_DUAL_EAR_KARAOKE) {
        return 3;
    }
    if (abilityName == MANU_ABILITY_VOICE_CALL_AUTORATE) {
        return 4;
    }
    if (abilityName == MANU_ABILITY_VOICE_CALL_FRAME_FOUR) {
        return 5;
    }
    return -1;
}
}

ManufacturerAbilityLoader::ManufacturerAbilityLoader()
    : CxxDynamicLibraryLoader<IManufacturerAbilityManager>(
        DEFAULT_LIB_NAME, DEFAULT_UNLOAD_TIMER_MS,
        DEFAULT_LIB_CREATE_FUNC_NAME, DEFAULT_LIB_DESTROY_FUNC_NAME)
{}

ManufacturerAbilityLoader& ManufacturerAbilityLoader::GetInstance()
{
    static ManufacturerAbilityLoader instance;
    return instance;
}

void ManufacturerAbilityLoader::Load()
{
    if (!IsLibraryLoaded()) {
        OpenLib();
        HILOGI("[ManuAbilityLoader Mocker] load manu_ability lib");
    }
    auto manager = GetLibInstance();
    NL_CHECK_RETURN(manager, "load failed");
    manager->Init();
}

void ManufacturerAbilityLoader::Unload()
{
    auto manager = GetLibInstance();
    NL_CHECK_RETURN(manager, "unload failed");
    manager->UnInit();
    CloseLib();
}

std::array<uint8_t, SLE_MANU_ABILITY_LEN> ManufacturerAbilityLoader::GetLocalAbility()
{
    auto manager = GetLibInstance();
    std::array<uint8_t, SLE_MANU_ABILITY_LEN> emptyArray = {0};
    NL_CHECK_RETURN_RET(manager, emptyArray, "failed");
    return manager->GetLocalAbility();
}

void ManufacturerAbilityLoader::FilterAbility(std::array<uint8_t, SLE_MANU_ABILITY_LEN>& ability)
{
    auto manager = GetLibInstance();
    NL_CHECK_RETURN(manager, "failed");
    manager->FilterAbility(ability);
}

bool ManufacturerAbilityLoader::CheckAbility(uint8_t index)
{
    auto manager = GetLibInstance();
    NL_CHECK_RETURN_RET(manager, false, "failed");
    return manager->CheckAbility(index);
}

bool ManufacturerAbilityLoader::GetAbilityValue(const RawAddress& device, uint8_t index)
{
    auto manager = GetLibInstance();
    NL_CHECK_RETURN_RET(manager, false, "failed");
    return manager->GetAbilityValue(device, index);
}

int ManufacturerAbilityLoader::GetAbilityIndex(const std::string& abilityName)
{
    // 默认与真实现裸进程行为一致：无库时能力索引无效
    if (!g_mockManuAbilityIndexEnabled) {
        return -1;
    }
    return MockAbilityIndexByName(abilityName);
}

bool ManufacturerAbilityLoader::SetLocalAbility(uint8_t index, bool enabled)
{
    auto manager = GetLibInstance();
    NL_CHECK_RETURN_RET(manager, false, "failed");
    return manager->SetLocalAbility(index, enabled);
}

} // namespace Nearlink
} // namespace OHOS
