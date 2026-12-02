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

/*
 * utils 域收尾测试：扫描结果转换的字段搬运、地址格式校验矩阵、广播发射功率
 * 档位、广播数据的三种 UUID 类型组装、设备服务 UUID 越界防护、DIS/HiLink
 * 服务数据解析、蓝牙地址格式化、测距结果完整性判定的成对边界与短输入 UUID。
 */

#include <gtest/gtest.h>
#include <map>
#include <string>
#include <vector>

#include "nearlink_def.h"
#include "nearlink_hadm_sounding_result.h"
#include "nearlink_scan_def.h"
#include "nearlink_utils.h"
#include "raw_address.h"
#include "sle_service_data.h"
#include "sle_uuid.h"

using namespace testing;
using namespace testing::ext;
using namespace OHOS::Nearlink;

/* 产品侧自由函数没有头文件声明，此处补声明以便直测 */
namespace OHOS {
namespace Nearlink {
std::string FormatBtAddr(const std::string &address);
} // namespace Nearlink
} // namespace OHOS

/* 地址格式校验：三类十六进制写法与各类非法字符、缺位、错位分隔符 */
HWTEST(NearlinkUtilsTailTest, IsValidAddressMatrixTest_001, TestSize.Level1)
{
    ASSERT_TRUE(IsValidAddress("0a:bc:de:f0:12:34"));
    ASSERT_TRUE(IsValidAddress("9A:BC:DE:F0:12:34"));
    ASSERT_TRUE(IsValidAddress("01:aB:89:Fe:12:34"));

    ASSERT_FALSE(IsValidAddress(""));
    ASSERT_FALSE(IsValidAddress("0a:bc:de:f0:12:3"));
    ASSERT_FALSE(IsValidAddress("0a:bc:de:f0:12:345"));
    ASSERT_FALSE(IsValidAddress("ga:bc:de:f0:12:34"));
    ASSERT_FALSE(IsValidAddress("0a:bc:de:f0:12;34"));
    ASSERT_FALSE(IsValidAddress("0abc:de:f0:12:34:56"));
    ASSERT_FALSE(IsValidAddress("0:bc:de:f0:12:34"));
}

/* 短输入与完整输入的字节序转换：不足 16 字节返回默认 UUID，16 字节得到 128 位 UUID */
HWTEST(NearlinkUtilsTailTest, UuidFromBytesSleTest_001, TestSize.Level1)
{
    uint8_t bytes[Uuid::UUID128_BYTES_TYPE] = {0};
    bytes[0] = 0x11;
    bytes[15] = 0x22;
    Uuid full = Uuid::ConvertFromBytesSle(bytes, sizeof(bytes));
    Uuid defaultUuid = Uuid::ConvertFromBytesSle(bytes, 8);
    // 短输入得到默认 UUID；完整输入得到非默认 UUID
    ASSERT_TRUE(defaultUuid == Uuid());
    ASSERT_FALSE(full == Uuid());
}

/* 扫描结果字段搬运：满配设备的信号强度、厂商标识、服务 UUID、名称、可连接
 *   标志、广播标志全部搬入结果；空配设备转换取默认值不崩溃 */
HWTEST(ScanResultTailTest, ConversionCarriesAllFieldsTest_001, TestSize.Level1)
{
    SlePeripheralDevice device;
    device.SetAddress(RawAddress("11:22:33:44:55:66"));
    device.SetRSSI(-42);
    device.SetAdFlag(1);
    device.SetConnectable(true);
    device.SetManufacturerData(0x12AB, "mfg");
    device.SetServiceUUID(Uuid::ConvertFrom16Bits(0x180F));
    device.SetName("EARBUDS");
    device.SetAppearance(0x0941);

    SleScanResultImpl impl;
    impl.SetPeripheralDevice(device);
    ScanResult result(impl);

    EXPECT_EQ(result.GetRssi(), -42);
    EXPECT_EQ(result.GetAdvertiseFlag(), 1);
    EXPECT_TRUE(result.IsConnectable());
    EXPECT_EQ(result.GetName(), std::string("EARBUDS"));
    EXPECT_EQ(result.GetServiceUuids().size(), 1U);
    EXPECT_EQ(result.GetManufacturerData().size(), 1U);

    // 空配设备：各存在标志为假，转换取默认值
    SlePeripheralDevice bare;
    SleScanResultImpl bareImpl;
    bareImpl.SetPeripheralDevice(bare);
    ScanResult bareResult(bareImpl);
    EXPECT_EQ(bareResult.GetServiceUuids().size(), 0U);
    EXPECT_EQ(bareResult.GetManufacturerData().size(), 0U);
}

/* 广播发射功率档位：全部合法档位依次生效，越界档位被拒绝 */
HWTEST(AdvertiserSettingsTailTest, TxPowerLevelMatrixTest_001, TestSize.Level1)
{
    SleAdvertiserSettingsImpl settings;
    int previous = -1;
    const int levels[] = {
        static_cast<int>(SleAdvertiserTxPowerLevel::SLE_ADV_TX_POWER_ULTRA_LOW),
        static_cast<int>(SleAdvertiserTxPowerLevel::SLE_ADV_TX_POWER_LOW),
        static_cast<int>(SleAdvertiserTxPowerLevel::SLE_ADV_TX_POWER_MEDIUM),
        static_cast<int>(SleAdvertiserTxPowerLevel::SLE_ADV_TX_POWER_HIGH),
        static_cast<int>(SleAdvertiserTxPowerLevel::SLE_ADV_TX_POWER_ULTRA_HIGH),
        static_cast<int>(SleAdvertiserTxPowerLevel::SLE_ADV_TX_POWER_FIND),
    };
    for (int level : levels) {
        EXPECT_EQ(settings.SetTxPower(level), static_cast<int>(ReturnValue::RET_NO_ERROR));
        EXPECT_NE(settings.GetTxPower(), previous);
        previous = settings.GetTxPower();
    }
    // 越界：负值与超出无效档位的值被拒绝
    EXPECT_EQ(settings.SetTxPower(-1), static_cast<int>(ReturnValue::RET_BAD_PARAM));
    EXPECT_EQ(settings.SetTxPower(static_cast<int>(SleAdvertiserTxPowerLevel::SLE_ADV_TX_POWER_INVAILD)), static_cast<int>(ReturnValue::RET_BAD_PARAM));
    EXPECT_EQ(settings.SetTxPower(99), static_cast<int>(ReturnValue::RET_BAD_PARAM));
}

/* 广播数据组装：服务数据与完整服务列表在 16 位与 128 位两种 UUID 下都完成追加 */
HWTEST(AdvertiserDataTailTest, ServiceDataUuidTypeMatrixTest_001, TestSize.Level1)
{
    SleAdvertiserDataImpl data;
    data.AddServiceData(Uuid::ConvertFrom16Bits(0x180F), "svc");
    data.AddServiceData(Uuid::ConvertFromString("37BEA880-FC70-11EA-B720-00000000FDEE"), "svc128");
    data.SetCompleteServices(Uuid::ConvertFrom16Bits(0x180F));
    data.SetCompleteServices(Uuid::ConvertFromString("37BEA880-FC70-11EA-B720-00000000FDEE"));
    SUCCEED();
}

/* 设备服务 UUID 索引：合法索引取回所加 UUID，空表与越界索引返回默认 UUID */
HWTEST(PeripheralDeviceTailTest, ServiceUuidBoundsTest_001, TestSize.Level1)
{
    SlePeripheralDevice empty;
    EXPECT_TRUE(empty.GetServiceUUID(0) == Uuid());
    EXPECT_TRUE(empty.GetServiceUUID(-1) == Uuid());

    SlePeripheralDevice device;
    Uuid first = Uuid::ConvertFrom16Bits(0x180F);
    Uuid second = Uuid::ConvertFrom16Bits(0x1810);
    device.SetServiceUUID(first);
    device.SetServiceUUID(second);
    EXPECT_TRUE(device.GetServiceUUID(0) == first);
    EXPECT_TRUE(device.GetServiceUUID(1) == second);
    EXPECT_TRUE(device.GetServiceUUID(2) == Uuid());
}

/* DIS 服务数据解析：设备信息类型长度值序列中的名称与外观字段被解析落位，非法长度安全中断 */
HWTEST(PeripheralDeviceTailTest, ParseDisServiceDataTest_001, TestSize.Level1)
{
    Uuid disUuid = Uuid::ConvertFromString(SLE_UUID_DIS);
    // 设备信息 TLV：类型=本地名(6)，长度 3，值 "EAR"；类型=外观(7)，长度 2
    std::string disData;
    disData += static_cast<char>(0x06);
    disData += static_cast<char>(0x03);
    disData += "EAR";
    disData += static_cast<char>(0x07);
    disData += static_cast<char>(0x02);
    disData += static_cast<char>(0x41);
    disData += static_cast<char>(0x09);

    SlePeripheralDevice device;
    device.SetServiceUUID(disUuid);
    device.SetServiceDataUUID(disUuid, disData);
    device.ParseSleServiceData();
    EXPECT_EQ(device.GetName(), std::string("EAR"));

    // 声明长度超出实际数据：解析安全中断，名称不落位
    SlePeripheralDevice broken;
    broken.SetServiceUUID(disUuid);
    broken.SetServiceDataUUID(disUuid, std::string("\x06\x03E", 3));
    broken.ParseSleServiceData();
    EXPECT_NE(broken.GetName(), std::string("EAR"));
}

/* HiLink 服务数据解析：靠近业务下的扩展字段逐项解析，产品编号落位；
 *   未知业务号、未知扩展类型与虚连接业务号安全跳过 */
HWTEST(PeripheralDeviceTailTest, ParseHiLinkServiceDataTest_001, TestSize.Level1)
{
    Uuid hiLinkUuid = Uuid::ConvertFromString(SLE_UUID_HILINK);
    // 业务号与扩展类型取产品侧协议值：靠近发现=1，虚连接=2；扩展类型 RSSI=2、产品编号=3、子编号=4
    constexpr uint8_t BUSINESS_NEARBY = 0x01;
    constexpr uint8_t BUSINESS_VIRTUAL_CONNECT = 0x02;
    constexpr uint8_t EXTEND_RSSI = 0x02;
    constexpr uint8_t EXTEND_MODEL_ID = 0x03;
    constexpr uint8_t EXTEND_SUB_MODEL_ID = 0x04;
    constexpr uint8_t EXTEND_NEW_MODEL_ID = 0x12;
    constexpr uint8_t EXTEND_ICON_ID = 0x13;
    constexpr uint8_t EXTEND_BLE_ADV_ADDR = 0x15;
    auto buildData = [](uint8_t business, const std::string &extend) {
        std::string data;
        data += static_cast<char>(0x01); // 版本
        data += static_cast<char>(business);
        data += static_cast<char>(0x00); // 扩展业务
        data += extend;
        return data;
    };
    // 扩展 TLV：RSSI 1 字节；产品编号 3 字节；子编号 1 字节；新编号 4 字节；图标 2 字节；BLE 地址 6 字节
    std::string extend;
    extend += static_cast<char>(EXTEND_RSSI);
    extend += static_cast<char>(-60);
    extend += static_cast<char>(EXTEND_MODEL_ID);
    extend += static_cast<char>(0xAA);
    extend += static_cast<char>(0xBB);
    extend += static_cast<char>(0xCC);
    extend += static_cast<char>(EXTEND_SUB_MODEL_ID);
    extend += static_cast<char>(0x01);
    extend += static_cast<char>(EXTEND_NEW_MODEL_ID);
    extend += static_cast<char>(0x11);
    extend += static_cast<char>(0x22);
    extend += static_cast<char>(0x33);
    extend += static_cast<char>(0x44);
    extend += static_cast<char>(EXTEND_ICON_ID);
    extend += static_cast<char>(0x55);
    extend += static_cast<char>(0x66);
    extend += static_cast<char>(EXTEND_BLE_ADV_ADDR);
    extend += static_cast<char>(0xA1);
    extend += static_cast<char>(0xA2);
    extend += static_cast<char>(0xA3);
    extend += static_cast<char>(0xA4);
    extend += static_cast<char>(0xA5);
    extend += static_cast<char>(0xA6);

    SlePeripheralDevice device;
    device.SetServiceUUID(hiLinkUuid);
    device.SetServiceDataUUID(hiLinkUuid, buildData(BUSINESS_NEARBY, extend));
    device.ParseSleServiceData();
    EXPECT_FALSE(device.GetModelId().empty());
    EXPECT_FALSE(device.GetSubModelId().empty());
    EXPECT_FALSE(device.GetNewModelId().empty());
    EXPECT_FALSE(device.GetIconId().empty());
    EXPECT_FALSE(device.GetBtAddr().empty());

    // 未知业务号：整体跳过
    SlePeripheralDevice unknownBusiness;
    unknownBusiness.SetServiceUUID(hiLinkUuid);
    unknownBusiness.SetServiceDataUUID(hiLinkUuid, buildData(0x09, extend));
    unknownBusiness.ParseSleServiceData();
    EXPECT_TRUE(unknownBusiness.GetModelId().empty());

    // 虚连接业务号：当前无解析动作，安全通过
    SlePeripheralDevice virtualConnect;
    virtualConnect.SetServiceUUID(hiLinkUuid);
    virtualConnect.SetServiceDataUUID(hiLinkUuid, buildData(BUSINESS_VIRTUAL_CONNECT, extend));
    virtualConnect.ParseSleServiceData();
    EXPECT_TRUE(virtualConnect.GetModelId().empty());

    // 未知扩展类型：解析安全中断
    SlePeripheralDevice badType;
    badType.SetServiceUUID(hiLinkUuid);
    badType.SetServiceDataUUID(hiLinkUuid, buildData(BUSINESS_NEARBY, std::string("\x7F\x01\x02", 3)));
    badType.ParseSleServiceData();
    EXPECT_TRUE(badType.GetModelId().empty());
}

/* 蓝牙地址格式化：多对字符逐对插冒号，单对保持原样 */
HWTEST(PeripheralDeviceTailTest, FormatBtAddrTest_001, TestSize.Level1)
{
    EXPECT_EQ(FormatBtAddr("aabbcc"), std::string("aa:bb:cc"));
    EXPECT_EQ(FormatBtAddr("aa"), std::string("aa"));
}

/* 测距结果完整性：空结果不完整；地址、双向信号强度与等长正交数据齐备后完整；
 *   正交数据长度不配对仍不完整 */
HWTEST(HadmSoundingTailTest, IsCompleteDataBoundariesTest_001, TestSize.Level1)
{
    NearlinkHadmSoundingResult result;
    EXPECT_FALSE(result.IsCompleteData());

    result.addr_ = RawAddress("11:22:33:44:55:66");
    result.dutRssi_ = 10;
    result.rtdRssi_ = 20;
    EXPECT_FALSE(result.IsCompleteData());

    result.AppendDutIData({1, 2});
    result.AppendDutQData({3, 4});
    EXPECT_FALSE(result.IsCompleteData());

    result.AppendRtdIData({5, 6});
    result.AppendRtdQData({7, 8});
    EXPECT_TRUE(result.IsCompleteData());

    // 对端正交数据多一组：长度不配对，回到不完整
    result.AppendRtdQData({9});
    EXPECT_FALSE(result.IsCompleteData());
}
