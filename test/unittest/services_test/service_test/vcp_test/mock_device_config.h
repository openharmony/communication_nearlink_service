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

#ifndef MOCK_DEVICE_CONFIG_H
#define MOCK_DEVICE_CONFIG_H

#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "AdapterDeviceConfig.h"

namespace OHOS {
namespace Nearlink {
/**
 * 测试目的：设备配置的内存实现——单测进程不加载真实 xml 配置（SleConfig::SetDeviceVolume
 * 写入会因配置未加载而失败，读回退化为默认值），用内存表替换后音量的存与读在同一进程内
 * 自洽，用例可确定性断言音量槽位。
 */
class MockDeviceConfig : public IAdapterDeviceConfig {
public:
    bool CreateFile() override
    {
        return true;
    }

    bool Load() override
    {
        return true;
    }

    bool Reload() override
    {
        return true;
    }

    bool Save() override
    {
        return true;
    }

    bool Fsync() override
    {
        return true;
    }

    bool GetValue(const std::string &section, const std::string &subSection, const std::string &property,
        int &value) override
    {
        std::string raw;
        if (!GetRawValue(section, subSection, property, raw)) {
            return false;
        }
        value = std::atoi(raw.c_str());
        return true;
    }

    bool GetValue(const std::string &section, const std::string &subSection, const std::string &property,
        std::string &value) override
    {
        return GetRawValue(section, subSection, property, value);
    }

    bool GetValue(const std::string &section, const std::string &subSection, const std::string &property,
        char *value, uint8_t valueLen) override
    {
        std::string raw;
        if (!GetRawValue(section, subSection, property, raw) || value == nullptr || raw.size() >= valueLen) {
            return false;
        }
        for (size_t i = 0; i < raw.size(); ++i) {
            value[i] = raw[i];
        }
        value[raw.size()] = '\0';
        return true;
    }

    bool GetValue(const std::string &section, const std::string &subSection, const std::string &property,
        bool &value) override
    {
        std::string raw;
        if (!GetRawValue(section, subSection, property, raw)) {
            return false;
        }
        value = (raw == "1" || raw == "true");
        return true;
    }

    bool SetValue(const std::string &section, const std::string &subSection, const std::string &property,
        const int &value) override
    {
        return SetRawValue(section, subSection, property, std::to_string(value));
    }

    bool SetValue(const std::string &section, const std::string &subSection, const std::string &property,
        const std::string &value) override
    {
        return SetRawValue(section, subSection, property, value);
    }

    bool SetValue(const std::string &section, const std::string &subSection, const std::string &property,
        const bool &value) override
    {
        return SetRawValue(section, subSection, property, value ? "1" : "0");
    }

    bool GetSubSections(const std::string &section, std::vector<std::string> &subSections) override
    {
        std::string prefix = section + "\x1f";
        for (const auto &entry : values_) {
            if (entry.first.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }
            std::string rest = entry.first.substr(prefix.size());
            std::string subSection = rest.substr(0, rest.find('\x1f'));
            bool exists = false;
            for (const auto &item : subSections) {
                exists = exists || (item == subSection);
            }
            if (!exists) {
                subSections.push_back(subSection);
            }
        }
        return !subSections.empty();
    }

    bool RemoveSection(const std::string &section, const std::string &subSection) override
    {
        std::string prefix = section + "\x1f" + subSection + "\x1f";
        for (auto it = values_.begin(); it != values_.end();) {
            if (it->first.compare(0, prefix.size(), prefix) == 0) {
                it = values_.erase(it);
            } else {
                ++it;
            }
        }
        return true;
    }

    bool RemoveSection(const std::string &section) override
    {
        std::string prefix = section + "\x1f";
        for (auto it = values_.begin(); it != values_.end();) {
            if (it->first.compare(0, prefix.size(), prefix) == 0) {
                it = values_.erase(it);
            } else {
                ++it;
            }
        }
        return true;
    }

    bool GetValue(const std::string &section, const std::string &property, int &value) override
    {
        return GetValue(section, "", property, value);
    }

    bool GetValue(const std::string &section, const std::string &property, std::string &value) override
    {
        return GetRawValue(section, "", property, value);
    }

    bool GetValue(const std::string &section, const std::string &property, bool &value) override
    {
        return GetValue(section, "", property, value);
    }

    bool SetValue(const std::string &section, const std::string &property, const int &value) override
    {
        return SetRawValue(section, "", property, std::to_string(value));
    }

    bool SetValue(const std::string &section, const std::string &property, const std::string &value) override
    {
        return SetRawValue(section, "", property, value);
    }

private:
    bool GetRawValue(const std::string &section, const std::string &subSection, const std::string &property,
        std::string &value)
    {
        auto iter = values_.find(MakeKey(section, subSection, property));
        if (iter == values_.end()) {
            return false;
        }
        value = iter->second;
        return true;
    }

    bool SetRawValue(const std::string &section, const std::string &subSection, const std::string &property,
        const std::string &value)
    {
        values_[MakeKey(section, subSection, property)] = value;
        return true;
    }

    static std::string MakeKey(const std::string &section, const std::string &subSection, const std::string &property)
    {
        return section + "\x1f" + subSection + "\x1f" + property;
    }

    std::map<std::string, std::string> values_;
};
} // namespace Nearlink
} // namespace OHOS

#endif // MOCK_DEVICE_CONFIG_H
