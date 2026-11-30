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
 * HID 域收尾测试：uhid 发送路径的等待与任务类型分支、超长报告守卫、
 * 管道注入的事件分发状态机（启停开关与输出/特征/设置报告三分发）、
 * 服务启停幂等、断连失败回报链与写属性回调的类型门与错误码映射。
 * 顺序约束：本套件须在 hid_host_service_test 之前链入（见 BUILD.gn sources 顺序）——
 * 既有 hid 套件的 TearDownTestCase 会停服务管理器，停后二次 Start 不再重建
 * 适配器与档案，本套件依赖首个完整 Start 的服务态。
 */

#include <gtest/gtest.h>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>

#include "HidHostService.h"
#include "hid_client_api.h"
#include "HidHostStackAdapter.h"
#include "HidHostUhid.h"
#include "HidHostDefines.h"
#include "SleInterfaceManager.h"
#include "SleServiceManager.h"
#include "nearlink_access_token_mock.h"
#include "nearlink_def_types.h"
#include "securec.h"
#include "mock_nlstk_hid.h"

using namespace testing;
using namespace testing::ext;

namespace {
constexpr int DELAY_1000_MS = 1000;
constexpr int DELAY_200_MS = 200;
constexpr const char *HID_ADDR = "11:22:33:44:55:66";
constexpr int HID_INFO_VENDOR_ID = 0;
constexpr int HID_INFO_PRODUCT_ID = 1;
constexpr int HID_INFO_VERSION = 2;
} // namespace

namespace OHOS {
namespace Nearlink {

/* hid_host_service_test.cpp 内定义，把服务实例写入 profile 注册表 */
void InjectHidHostServiceForTailSuite(HidHostService *service);

class HidTailTest : public testing::Test {
public:
    HidTailTest() {}
    ~HidTailTest() {}

    static void SetUpTestCase(void)
    {
        NearlinkAccessTokenMock::SetNativeTokenInfo();
        OHOS::Nearlink::SleInterfaceManager::GetInstance()->Start();
        std::this_thread::sleep_for(std::chrono::milliseconds(DELAY_1000_MS));
        /* 裸进程启动可能停在栈初始化，补建适配器对象供设备信息查询与事件分发分支使用 */
        OHOS::Nearlink::SleServiceManager::GetInstance()->CreateAdapters();
        /* 裸进程 profile 注册链不建服务实例，GetService() 取到空；借 hid_host TU 的注入缝
         * 挂入真实 HidHostService，供服务态与 uhid 特征/设置报告分发用例使用 */
        hidService_ = std::make_unique<HidHostService>();
        InjectHidHostServiceForTailSuite(hidService_.get());
    }

    static void TearDownTestCase(void)
    {
        InjectHidHostServiceForTailSuite(nullptr);
        hidService_.reset();
    }

    void SetUp(void) {}

    void TearDown(void) {}

private:
    static std::unique_ptr<HidHostService> hidService_;
};

std::unique_ptr<HidHostService> HidTailTest::hidService_ = nullptr;

/* uhid 发送路径：未打开设备直接失败；重试等待超限后失败；就绪后按任务类型
 *   分发获取/设置回包与未知类型，任务字段分发后复位，超长报告安全拒绝 */
HWTEST_F(HidTailTest, UhidSendGuardsTest_001, TestSize.Level1)
{
    auto uhid = std::make_shared<HidHostUhid>(HID_ADDR);
    uint8_t data[4] = {0x01, 0x02, 0x03, 0x04};

    // 未打开设备：三条发送路径都直接失败
    EXPECT_EQ(uhid->SendData(data, sizeof(data)), HID_HOST_FAILURE);
    EXPECT_EQ(uhid->SendControlData(data, sizeof(data)), HID_HOST_FAILURE);
    EXPECT_EQ(uhid->SendHandshake(0), HID_HOST_FAILURE);
    EXPECT_EQ(uhid->SendHidInfo(HidInformation()), HID_HOST_FAILURE);

    // 管道替代真实设备：等待次数超限跳过轮询，未就绪仍失败
    int fds[2] = {-1, -1};
    ASSERT_EQ(pipe(fds), 0);
    uhid->fd_ = fds[0];
    uhid->waitingTimes = MAX_WAITING_TIME;
    EXPECT_EQ(uhid->SendData(data, sizeof(data)), HID_HOST_FAILURE);

    // 就绪后的普通数据写入与未知任务类型：安全完成并复位任务字段
    uhid->readyForData_ = true;
    uhid->taskType_ = -1;
    EXPECT_EQ(uhid->SendData(data, sizeof(data)), HID_HOST_SUCCESS);
    EXPECT_EQ(uhid->SendControlData(data, sizeof(data)), HID_HOST_SUCCESS);
    EXPECT_EQ(uhid->taskType_, -1);

    // 获取报告任务：走获取回包路径并复位任务字段
    uhid->taskType_ = HID_HOST_DATA_TYPE_GET_REPORT;
    uhid->taskId_ = 7;
    EXPECT_EQ(uhid->SendControlData(data, sizeof(data)), HID_HOST_SUCCESS);
    EXPECT_EQ(uhid->taskType_, -1);

    // 设置报告任务：走设置回包路径
    uhid->taskType_ = HID_HOST_DATA_TYPE_SET_REPORT;
    EXPECT_EQ(uhid->SendControlData(data, sizeof(data)), HID_HOST_SUCCESS);
    EXPECT_EQ(uhid->taskType_, -1);

    // 握手路径的任务类型分支
    uhid->taskType_ = HID_HOST_DATA_TYPE_GET_REPORT;
    EXPECT_EQ(uhid->SendHandshake(0), HID_HOST_SUCCESS);
    uhid->taskType_ = HID_HOST_DATA_TYPE_SET_REPORT;
    EXPECT_EQ(uhid->SendHandshake(0), HID_HOST_SUCCESS);
    uhid->taskType_ = -1;
    EXPECT_EQ(uhid->SendHandshake(0), HID_HOST_SUCCESS);

    // 超长获取报告回包：长度守卫拒绝写入，不崩溃且任务字段复位
    std::vector<uint8_t> huge(4097, 0x01);
    uhid->taskType_ = HID_HOST_DATA_TYPE_GET_REPORT;
    uhid->SendControlData(huge.data(), static_cast<uint16_t>(huge.size()));
    EXPECT_EQ(uhid->taskType_, -1);

    // 先解除 fd 归属再关闭，避免析构路径对悬垂 fd 号做带 tag 关闭
    uhid->fd_ = -1;
    close(fds[0]);
    close(fds[1]);
}

/* uhid 事件状态机：管道注入内核事件，启停开关切换就绪标记，
 *   未知事件与输出事件族安全分发 */
HWTEST_F(HidTailTest, UhidEventStatesTest_001, TestSize.Level1)
{
    auto uhid = std::make_shared<HidHostUhid>(HID_ADDR);
    int fds[2] = {-1, -1};
    ASSERT_EQ(pipe(fds), 0);
    uhid->fd_ = fds[0];

    auto feed = [&fds](const struct uhid_event &ev) {
        ASSERT_EQ(write(fds[1], &ev, sizeof(ev)), static_cast<ssize_t>(sizeof(ev)));
    };
    struct uhid_event ev = {};
    ev.type = UHID_START;
    feed(ev);
    ASSERT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    EXPECT_TRUE(uhid->readyForData_.load());

    ev = {};
    ev.type = UHID_STOP;
    feed(ev);
    ASSERT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    EXPECT_FALSE(uhid->readyForData_.load());

    ev = {};
    ev.type = UHID_OPEN;
    feed(ev);
    ASSERT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    EXPECT_TRUE(uhid->readyForData_.load());

    ev = {};
    ev.type = UHID_CLOSE;
    feed(ev);
    ASSERT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    EXPECT_FALSE(uhid->readyForData_.load());

    // 未知事件与输出事件族：安全处理不改就绪标记
    ev = {};
    ev.type = UHID_OUTPUT_EV;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);

    ev = {};
    ev.type = UHID_OUTPUT;
    ev.u.output.rtype = UHID_FEATURE_REPORT;
    ev.u.output.size = 1;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);

    ev = {};
    ev.type = UHID_OUTPUT;
    ev.u.output.rtype = UHID_OUTPUT_REPORT;
    ev.u.output.size = 1;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);

    ev = {};
    ev.type = UHID_OUTPUT;
    ev.u.output.rtype = HID_HOST_INPUT_REPORT;
    ev.u.output.size = 1;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);

    uhid->fd_ = -1;
    close(fds[0]);
    close(fds[1]);
}

/* 特征与设置报告事件：报告类型三分发后置任务字段，供控制回包按任务续接 */
HWTEST_F(HidTailTest, UhidFeatureAndSetReportTest_001, TestSize.Level1)
{
    auto uhid = std::make_shared<HidHostUhid>(HID_ADDR);
    int fds[2] = {-1, -1};
    ASSERT_EQ(pipe(fds), 0);
    uhid->fd_ = fds[0];

    struct uhid_event ev = {};
    ev.type = UHID_FEATURE;
    ev.u.feature.id = 9;
    ev.u.feature.rtype = UHID_FEATURE_REPORT;
    ASSERT_EQ(write(fds[1], &ev, sizeof(ev)), static_cast<ssize_t>(sizeof(ev)));
    ASSERT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    EXPECT_EQ(uhid->taskType_, static_cast<int>(HID_HOST_DATA_TYPE_GET_REPORT));
    EXPECT_EQ(uhid->taskId_, 9);

    ev = {};
    ev.type = UHID_SET_REPORT;
    ev.u.set_report.id = 5;
    ev.u.set_report.rtype = UHID_OUTPUT_REPORT;
    ev.u.set_report.size = 1;
    ASSERT_EQ(write(fds[1], &ev, sizeof(ev)), static_cast<ssize_t>(sizeof(ev)));
    ASSERT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    EXPECT_EQ(uhid->taskType_, static_cast<int>(HID_HOST_DATA_TYPE_SET_REPORT));

    uhid->fd_ = -1;
    close(fds[0]);
    close(fds[1]);
}

/* HID 服务启停幂等与断连失败回报：重复启停安全，断连且带失败码时走配对失败上报链 */
HWTEST_F(HidTailTest, ServiceStatesAndDisconnReportTest_001, TestSize.Level1)
{
    HidHostService *service = HidHostService::GetService();
    ASSERT_NE(service, nullptr);

    // 重复启用与重复停用：幂等安全
    service->Enable();
    std::this_thread::sleep_for(std::chrono::milliseconds(DELAY_200_MS));
    service->Enable();
    service->Disable();
    std::this_thread::sleep_for(std::chrono::milliseconds(DELAY_200_MS));
    service->Disable();
    std::this_thread::sleep_for(std::chrono::milliseconds(DELAY_200_MS));

    // 断连且前置连接中、返回码非零：触发配对失败上报分支
    service->NotifyStateChanged(RawAddress(HID_ADDR),
        static_cast<int>(OHOS::Nearlink::SleConnectState::DISCONNECTED),
        static_cast<int>(OHOS::Nearlink::SleConnectState::CONNECTING), 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(DELAY_200_MS));
}

/* 写属性回调：描述符类型直接早退；报告类型按返回码映射握手结果并下发服务 */
HWTEST_F(HidTailTest, WritePropertyCbkArmsTest_001, TestSize.Level1)
{
    SLE_Addr_S stackAddr = {};
    stackAddr.type = 0;
    (void)memset_s(stackAddr.addr, SLE_ADDR_LEN, 0x11, 1);

    // 描述符类型：不进入握手链
    HidHostStackAdapter::HidWritePropertyCbk(&stackAddr, HID_TYPE_AND_FORMAT_DESC, NLSTK_ERRCODE_SUCCESS);
    // 报告类型 + 失败返回码：错误码映射为握手错误下发
    HidHostStackAdapter::HidWritePropertyCbk(&stackAddr, HID_INPUT_REPORT_INFO, NLSTK_ERRCODE_FAIL);
    // 报告类型 + 成功返回码：正常握手下发
    HidHostStackAdapter::HidWritePropertyCbk(&stackAddr, HID_OUTPUT_REPORT_INFO, NLSTK_ERRCODE_SUCCESS);
    SUCCEED();
}

/* 报告类型三分发补臂：特征与设置报告各补非特性类型，未知事件走默认臂 */
HWTEST_F(HidTailTest, UhidReportTypeRemainingArmsTest_001, TestSize.Level1)
{
    auto uhid = std::make_shared<HidHostUhid>(HID_ADDR);
    int fds[2] = {-1, -1};
    ASSERT_EQ(pipe(fds), 0);
    uhid->fd_ = fds[0];
    auto feed = [&fds](const struct uhid_event &ev) {
        ASSERT_EQ(write(fds[1], &ev, sizeof(ev)), static_cast<ssize_t>(sizeof(ev)));
    };
    struct uhid_event ev = {};

    // 特征报告：输出报告与内核输入报告（回落臂）两种类型
    ev.type = UHID_FEATURE;
    ev.u.feature.id = 3;
    ev.u.feature.rtype = UHID_OUTPUT_REPORT;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    ev.u.feature.rtype = UHID_INPUT_REPORT;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);

    // 设置报告：特性报告与内核输入报告（回落臂）两种类型
    ev = {};
    ev.type = UHID_SET_REPORT;
    ev.u.set_report.id = 4;
    ev.u.set_report.rtype = UHID_FEATURE_REPORT;
    ev.u.set_report.size = 1;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);
    ev.u.set_report.rtype = UHID_INPUT_REPORT;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);

    // 未处理的事件类型：默认臂
    ev = {};
    ev.type = UHID_GET_REPORT;
    feed(ev);
    EXPECT_EQ(uhid->ReadUhidEvent(), HID_HOST_SUCCESS);

    uhid->fd_ = -1;
    close(fds[0]);
    close(fds[1]);
}

/* 栈侧取信息与取设备表：成功构建、失败清理与释放回调三态 */
HWTEST_F(HidTailTest, HidStackAdapterFreeFuncTest_001, TestSize.Level1)
{
    HidHostStackAdapter adapter;
    MockNlstkHidResetInjection();
    RawAddress device(HID_ADDR);

    // 非法报告类型经取报告入口触发属性类型转换的默认臂
    HidReportInfo badReport;
    badReport.dev_ = device;
    badReport.reportType_ = 0xFF;
    badReport.reportId_ = 1;
    EXPECT_EQ(adapter.SendGetReport(badReport), HID_HOST_FAILURE);

    // 成功且带描述符与释放回调：拷贝长度并释放一次
    MockNlstkHidSetInformationResult(true, 0, 4, true);
    HidInformation info = adapter.GetRemoteHidInfo(device);
    EXPECT_EQ(info.descLength, 4);
    EXPECT_NE(info.descInfo, nullptr);
    EXPECT_EQ(MockNlstkHidGetInformationFreeCalls(), 1);

    // 失败但带信息与释放回调：错误清理臂
    MockNlstkHidSetInformationResult(false, 0, 4, true);
    info = adapter.GetRemoteHidInfo(device);
    EXPECT_EQ(info.descLength, 0);
    EXPECT_EQ(MockNlstkHidGetInformationFreeCalls(), 2);

    // 失败且未挂释放回调：不触发释放
    MockNlstkHidSetInformationResult(false, 0, 4, false);
    info = adapter.GetRemoteHidInfo(device);
    EXPECT_EQ(info.descLength, 0);
    EXPECT_EQ(MockNlstkHidGetInformationFreeCalls(), 2);

    // 描述符数据为空：拷贝守卫跳过拷贝，仍释放
    MockNlstkHidSetInformationResult(true, 0, 0, true);
    info = adapter.GetRemoteHidInfo(device);
    EXPECT_EQ(info.descLength, 0);
    EXPECT_EQ(MockNlstkHidGetInformationFreeCalls(), 3);

    // 描述符类型非零：跳过描述符拷贝，仍释放
    MockNlstkHidSetInformationResult(true, 1, 4, true);
    info = adapter.GetRemoteHidInfo(device);
    EXPECT_EQ(info.descLength, 0);
    EXPECT_EQ(MockNlstkHidGetInformationFreeCalls(), 4);

    // 未挂释放回调：正常返回不触发释放
    MockNlstkHidSetInformationResult(true, 0, 2, false);
    info = adapter.GetRemoteHidInfo(device);
    EXPECT_EQ(info.descLength, 2);
    EXPECT_EQ(MockNlstkHidGetInformationFreeCalls(), 4);

    // 设备表：成功两台并释放一次
    MockNlstkHidSetConnectedDevicesResult(true, 2, true);
    auto devices = adapter.GetConnectDevices();
    EXPECT_EQ(devices.size(), 2U);
    EXPECT_EQ(MockNlstkHidGetConnectedFreeCalls(), 1);

    // 设备表：成功但未挂释放回调，不触发释放
    MockNlstkHidSetConnectedDevicesResult(true, 1, false);
    EXPECT_EQ(adapter.GetConnectDevices().size(), 1U);
    EXPECT_EQ(MockNlstkHidGetConnectedFreeCalls(), 1);

    // 设备表：失败但带数组与释放回调，走错误清理
    MockNlstkHidSetConnectedDevicesResult(false, 2, true);
    EXPECT_TRUE(adapter.GetConnectDevices().empty());
    EXPECT_EQ(MockNlstkHidGetConnectedFreeCalls(), 2);

    // 设备表：失败且未挂释放回调，不触发释放
    MockNlstkHidSetConnectedDevicesResult(false, 1, false);
    EXPECT_TRUE(adapter.GetConnectDevices().empty());
    EXPECT_EQ(MockNlstkHidGetConnectedFreeCalls(), 2);
    MockNlstkHidResetInjection();
}

/* 设备信息查询的类型分支：厂商、产品、版本与非法类型 */
HWTEST_F(HidTailTest, HidServiceDeviceInfoTypeTest_001, TestSize.Level1)
{
    HidHostService *service = HidHostService::GetService();
    ASSERT_NE(service, nullptr);
    RawAddress device(HID_ADDR);
    auto *adapter = static_cast<SleInterfaceAdapter *>(
        SleInterfaceManager::GetInstance()->GetAdapter(ADAPTER_SLE));
    ASSERT_NE(adapter, nullptr);
    // 三类信息分别映射到适配器的厂商/产品/版本查询
    EXPECT_EQ(service->GetHidDeviceInfo(device, HID_INFO_VENDOR_ID), adapter->GetDeviceVendorId(device));
    EXPECT_EQ(service->GetHidDeviceInfo(device, HID_INFO_PRODUCT_ID), adapter->GetDeviceProductId(device));
    EXPECT_EQ(service->GetHidDeviceInfo(device, HID_INFO_VERSION), adapter->GetDeviceVersion(device));
    EXPECT_EQ(service->GetHidDeviceInfo(device, 0x7F), 0);
}

} // namespace Nearlink
} // namespace OHOS
