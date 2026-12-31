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

#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <thread>
#include <vector>
#include "SleInterfaceProfileCdsm.h"
#include "SleInterfaceProfileASC.h"
#include "SleInterfaceProfileTws.h"
#include "CdsmService.h"
#include "TwsService.h"
#include "McpServerServiceManager.cpp"
#include "ASCService.h"
#include "log.h"
#include "mock_avsession_manager.h"
#include "mock_avsession_controller.h"
#include "../vcp_test/mock_cdsm_control.h"
#include "stub.h"

extern int32_t g_mockLastPlaybackState; // 定义在mock_nlstk_mcp_media_server.cpp

namespace OHOS {
namespace Nearlink {
// 测试目的：mock 观测点声明（定义在各 mock 源文件）——NLSTK 属性/回告计数、DFT 打点计数、
// TWS 暂停记录清理计数；用例据此做行为断言。声明在外层命名空间以命中 mock 定义符号。
void NlstkMcpMockReset();
uint32_t NlstkMcpMockUpdateMediaPropertyCount();
uint32_t NlstkMcpMockPlayControlResultCount();
uint8_t NlstkMcpMockLastPlayControlErrorCode();
void DftUeMockReset();
int DftUeMockAudioControlCount();
int DftUeMockAudioSourceCount();
int DftUeMockLastControlSubScene();
void TwsTestMockResetPauseRecordCount();
int TwsTestMockPauseRecordCount();

namespace TEST {
using namespace testing::ext;
using namespace OHOS::AVSession;
using ::testing::Return;
using ::testing::_;
using ::testing::Invoke;
using ::testing::Mock;

// 测试目的：跨 TU 注册表注入辅助——ProfileServiceManager.cpp 仅由 mcp_server_service_test.cpp 编译，
// 本套件经此函数（定义在该 TU）写入 profile 注册表，避免重复编译引入符号冲突。
void SetStartedProfile(SleTransport transport, const std::string &name, SleInterfaceProfile *profile);

constexpr int MCP_SERVICE_UT_DELAY_50_MS = 50;
constexpr int MCP_SERVICE_UT_DELAY_1200_MS = 1200;
constexpr int MCP_SERVICE_UT_DELAY_1500_MS = 1500;
static std::shared_ptr<MockAVSessionController> g_mockAVSessionController = std::make_shared<MockAVSessionController>();
static std::shared_ptr<McpServerServiceManager> g_McpManager = std::make_shared<McpServerServiceManager>();

namespace {
int32_t g_mockRendererQueryRet = 0;
std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> g_mockRendererInfos;

int32_t StubGetCurrentRendererChangeInfos(AudioStandard::AudioStreamManager *self,
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> &rendererInfos)
{
    (void)self;
    rendererInfos = g_mockRendererInfos;
    return g_mockRendererQueryRet;
}

std::shared_ptr<AudioStandard::AudioRendererChangeInfo> CreateRendererChangeInfo(int32_t uid,
    const std::string &macAddress, bool isSplitDevice,
    AudioStandard::RendererState state = AudioStandard::RendererState::RENDERER_RUNNING,
    AudioStandard::DeviceType deviceType = AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK)
{
    auto info = std::make_shared<AudioStandard::AudioRendererChangeInfo>();
    info->clientUID = uid;
    info->outputDeviceInfo.deviceType_ = deviceType;
    info->outputDeviceInfo.macAddress_ = macAddress;
    info->outputDeviceInfo.isSplitDevice_ = isSplitDevice;
    info->rendererState = state;
    return info;
}
} // namespace

class McpServerServiceManagerTest : public testing::Test {
public:
    static void SetUpTestCase();
    static void TearDownTestCase();
    void SetUp();
    void TearDown();

private:
    // 测试目的：AVSession 桩随 fixture 生命周期安装/还原，覆盖用例期的注册链与按键链调用。
    Stub stub_;
};

void McpServerServiceManagerTest::SetUpTestCase()
{
    HILOGI("SetUpTestCase McpServerServiceManagerTest start");
    // 测试目的：重建 mock 控制器——上一轮套件收尾已释放（防 gmock 退出泄漏检查报
    // leaked mock），静态初始化只跑一次，复跑轮次须在此判空重建。
    if (g_mockAVSessionController == nullptr) {
        g_mockAVSessionController = std::make_shared<MockAVSessionController>();
    }
    // 测试目的：注入 mock ASC/CDSM/TWS 服务到 profile 注册表——IsActiveDevice/按键守卫/上报链/
    // 暂停记录联动经注册表取服务；无注入时前提失败返回（非产品缺陷）。
    SetStartedProfile(SleTransport::ADAPTER_SLE, PROFILE_NAME_ASC, ASCService::GetService());
    SetStartedProfile(SleTransport::ADAPTER_SLE, PROFILE_NAME_CDSM, CdsmService::GetService());
    SetStartedProfile(SleTransport::ADAPTER_SLE, PROFILE_NAME_TWS, TwsService::GetService());

    g_McpManager->SetTwsProfileFunc([]() {
        return static_cast<ProfileTws *>(
            SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_TWS));
    });
    g_McpManager->SetCdsmProfileFunc([]() {
        return static_cast<ProfileCdsm *>(
            SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_CDSM));
    });
    g_McpManager->SetAscProfileFunc([]() {
        return static_cast<ProfileASC *>(
            SleInterfaceProfileManager::GetInstance().GetProfileService(PROFILE_NAME_ASC));
    });
    g_McpManager->Init();
    HILOGI("SetUpTestCase McpServerServiceManagerTest end");
}

void McpServerServiceManagerTest::TearDownTestCase()
{
    HILOGI("TearDownTestCase McpServerServiceManagerTest");
    // 测试目的：套件收尾解绑注册表注入，避免影响同进程后续复跑。
    SetStartedProfile(SleTransport::ADAPTER_SLE, PROFILE_NAME_ASC, nullptr);
    SetStartedProfile(SleTransport::ADAPTER_SLE, PROFILE_NAME_CDSM, nullptr);
    SetStartedProfile(SleTransport::ADAPTER_SLE, PROFILE_NAME_TWS, nullptr);
    g_McpManager->DeInit();
    // 测试目的：释放 mock 控制器——gmock 退出泄漏检查先于静态析构执行，常驻单例会被
    // 判为 leaked mock（EXIT=1）；置空后由 SetUpTestCase 判空重建支撑复跑。
    g_mockAVSessionController = nullptr;
}

void McpServerServiceManagerTest::SetUp()
{
    HILOGI("SetUp McpServerServiceManagerTest.");
    // 测试目的：MCP 任务切当前线程同步执行——DoInMcpThread 异步投递在单跑 filter 时会被
    // 静默丢弃（线程态空），同步化后断言不再依赖 sleep 赌时序。
    ThreadUtil::GetInstance().threadStateMap_.EnsureInsert(
        THREAD_ID_MCP, ThreadUtil::ThreadState::NOT_SWITCH_THREAD);
    // 测试目的：铺激活设备基线——按键链与激活判定依赖 ASC 激活设备，显式铺默认地址
    // 消除对前置用例收尾复位的顺序依赖（单跑任意用例均可复现）。
    ASCService::GetService()->SetActiveSinkDevice(NearlinkRawAddress("00:11:22:33:44:55"), 0);
    stub_.set(ADDR(AVSessionManager, GetInstance), MockAVSessionManager::StubGetInstance);
    g_mockRendererQueryRet = 0;
    g_mockRendererInfos.clear();
    stub_.set(ADDR(AudioStandard::AudioStreamManager, GetCurrentRendererChangeInfos),
        StubGetCurrentRendererChangeInfos);
    // 测试目的：注册链默认动作——每用例重建监听（isCreatedAVSession 复位）都经 mock 完成，
    // 顶层会话固定 "123" 并注入 mock controller，构成可断言的受控基线。
    ON_CALL(MockAVSessionManager::StubGetInstance(), RegisterSessionListenerForAllUsers(_))
        .WillByDefault(Return(AVSESSION_SUCCESS));
    ON_CALL(MockAVSessionManager::StubGetInstance(), GetAllSessionDescriptors(_))
        .WillByDefault(Invoke([](std::vector<AVSessionDescriptor> &avSessionDescriptor) -> int32_t {
            AVSessionDescriptor descriptor1;
            descriptor1.sessionId_ = "123";
            descriptor1.pid_ = 1;
            descriptor1.uid_ = 1;
            descriptor1.isTopSession_ = true;
            avSessionDescriptor.push_back(descriptor1);
            return AVSESSION_SUCCESS;
        }));
    ON_CALL(MockAVSessionManager::StubGetInstance(), CreateController(_, _))
        .WillByDefault(Invoke([](const std::string& sessionId,
                    std::shared_ptr<AVSessionController>& controller) -> int32_t {
            controller = g_mockAVSessionController;
            return AVSESSION_SUCCESS;
        }));
    ON_CALL(*g_mockAVSessionController, GetSessionId()).WillByDefault(Return("123"));
    ON_CALL(*g_mockAVSessionController, RegisterCallback(_)).WillByDefault(Return(AVSESSION_SUCCESS));
    ON_CALL(*g_mockAVSessionController, SetPlaybackFilter(_)).WillByDefault(Return(AVSESSION_SUCCESS));
    ON_CALL(*g_mockAVSessionController, SetMetaFilter(_)).WillByDefault(Return(AVSESSION_SUCCESS));
    ON_CALL(*g_mockAVSessionController, GetAVMetaData(_)).WillByDefault(Return(AVSESSION_SUCCESS));
    ON_CALL(*g_mockAVSessionController, GetAVPlaybackState(_))
        .WillByDefault(Invoke([](AVPlaybackState &state) -> int32_t {
            state.SetState(AVPlaybackState::PLAYBACK_STATE_PAUSE);
            return AVSESSION_SUCCESS;
        }));
    ON_CALL(*g_mockAVSessionController, GetRealPlaybackPosition()).WillByDefault(Return(int64_t(1000)));
    ON_CALL(*g_mockAVSessionController, Destroy()).WillByDefault(Return(AVSESSION_SUCCESS));
    g_McpManager->pimpl->isCreatedAVSession = false;
    g_McpManager->InitMediaListener();
}

void McpServerServiceManagerTest::TearDown()
{
    HILOGI("TearDown McpServerServiceManagerTest.");
    // 测试目的：清空共享 gmock 单例的期望（两套件共用同一 mock，防止计数断言互相污染）
    // 并全量复原 manager 进程态与外部 mock 状态，保证 --gtest_repeat 复跑不串味。
    Mock::VerifyAndClearExpectations(&MockAVSessionManager::StubGetInstance());
    Mock::VerifyAndClearExpectations(g_mockAVSessionController.get());
    auto &pimplRef = *(g_McpManager->pimpl);
    if (pimplRef.stateTimer_ != nullptr) {
        pimplRef.stateTimer_->Stop();
        pimplRef.stateTimer_ = nullptr;
    }
    pimplRef.avSessionController_ = nullptr;
    pimplRef.isCreatedAVSession = false;
    pimplRef.currDescriptor_ = AVSessionDescriptor();
    pimplRef.currPlaybackState_ = AVPlaybackState();
    pimplRef.currMateData_ = AVMetaData();
    pimplRef.renderState_ = McpRenderState::KUninitalize;
    pimplRef.realTimeRenderState_ = McpRenderState::KUninitalize;
    pimplRef.currentReportState_ = NLSTK_MCP_STATE_UNINITIALIZED;
    pimplRef.currPosition_ = 0;
    ASCService::GetService()->SetIsCallingFlag(false);
    ASCService::GetService()->SetActiveSinkDevice(NearlinkRawAddress("00:11:22:33:44:55"), 0);
    CdsmTestMock::Reset();
    NlstkMcpMockReset();
    DftUeMockReset();
    TwsTestMockResetPauseRecordCount();
    ThreadUtil::GetInstance().InitThreadStateMap();
}

/*
 * @tc.number: OnMetaDataChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnMetaDataChange001, TestSize.Level1)
{
    HILOGI("OnMetaDataChange001 start");
    const AVMetaData data;

    g_McpManager->pimpl->avControllerObserver_->OnMetaDataChange(data);

    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnMetaDataChange001 end");
}

/*
 * @tc.number: OnPlaybackStateChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnPlaybackStateChange001, TestSize.Level1)
{
    HILOGI("OnPlaybackStateChange001 start");
    AVPlaybackState state;
    g_McpManager->pimpl->avControllerObserver_->OnPlaybackStateChange(state);

    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnPlaybackStateChange001 end");
}

/*
 * @tc.number: OnSessionDestroy001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnSessionDestroy001, TestSize.Level1)
{
    HILOGI("OnSessionDestroy001 start");
    g_McpManager->pimpl->avControllerObserver_->OnSessionDestroy();
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnSessionDestroy001 end");
}

/*
 * @tc.number: OnActiveStateChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnActiveStateChange001, TestSize.Level1)
{
    HILOGI("OnActiveStateChange001 start");
    g_McpManager->pimpl->avControllerObserver_->OnActiveStateChange(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnActiveStateChange001 end");
}

/*
 * @tc.number: OnValidCommandChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnValidCommandChange001, TestSize.Level1)
{
    HILOGI("OnValidCommandChange001 start");
    std::vector<int32_t> cmds;
    g_McpManager->pimpl->avControllerObserver_->OnValidCommandChange(cmds);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnValidCommandChange001 end");
}

/*
 * @tc.number: OnOutputDeviceChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnOutputDeviceChange001, TestSize.Level1)
{
    HILOGI("OnOutputDeviceChange001 start");
    int32_t param = 0;
    const OutputDeviceInfo info;
    g_McpManager->pimpl->avControllerObserver_->OnOutputDeviceChange(param, info);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnOutputDeviceChange001 end");
}

/*
 * @tc.number: OnOutputDeviceChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnSessionEventChange001, TestSize.Level1)
{
    HILOGI("OnSessionEventChange001 start");
    std::string event;
    AAFwk::WantParams args;
    g_McpManager->pimpl->avControllerObserver_->OnSessionEventChange(event, args);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnSessionEventChange001 end");
}

/*
 * @tc.number: OnOutputDeviceChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnQueueItemsChange001, TestSize.Level1)
{
    HILOGI("OnQueueItemsChange001 start");
    std::vector<AVQueueItem> item;
    g_McpManager->pimpl->avControllerObserver_->OnQueueItemsChange(item);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnQueueItemsChange001 end");
}

/*
 * @tc.number: OnQueueTitleChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnQueueTitleChange001, TestSize.Level1)
{
    HILOGI("OnQueueTitleChange001 start");
    std::string title;
    g_McpManager->pimpl->avControllerObserver_->OnQueueTitleChange(title);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnQueueTitleChange001 end");
}

/*
 * @tc.number: OnExtrasChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnExtrasChange001, TestSize.Level1)
{
    HILOGI("OnExtrasChange001 start");
    AAFwk::WantParams extras;
    g_McpManager->pimpl->avControllerObserver_->OnExtrasChange(extras);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnExtrasChange001 end");
}

/*
 * @tc.number: OnAVCallStateChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnAVCallStateChange001, TestSize.Level1)
{
    HILOGI("OnAVCallStateChange001 start");
    AVCallState avCallState;
    g_McpManager->pimpl->avControllerObserver_->OnAVCallStateChange(avCallState);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnAVCallStateChange001 end");
}

/*
 * @tc.number: OnRendererStateChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnRendererStateChange001, TestSize.Level1)
{
    HILOGI("OnRendererStateChange001 start");
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> audioRendererChangeInfos;
    std::shared_ptr<AudioStandard::AudioRendererChangeInfo> rendererChangeInfo =
        std::make_shared<AudioStandard::AudioRendererChangeInfo>();
    rendererChangeInfo->clientPid = 100;
    rendererChangeInfo->createrUID = 100;
    rendererChangeInfo->rendererState = AudioStandard::RendererState::RENDERER_RUNNING;
    audioRendererChangeInfos.push_back(rendererChangeInfo);

    g_McpManager->OnRendererStateChange(audioRendererChangeInfos);
    g_McpManager->OnRendererStateChange(audioRendererChangeInfos); // repeat

    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_1200_MS));
    HILOGI("OnRendererStateChange001 end");
}

/*
 * @tc.number: OnRendererStateChange002
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnRendererStateChange002, TestSize.Level1)
{
    HILOGI("OnRendererStateChange002 start");
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> audioRendererChangeInfos;
    std::shared_ptr<AudioStandard::AudioRendererChangeInfo> rendererChangeInfo =
        std::make_shared<AudioStandard::AudioRendererChangeInfo>();
    rendererChangeInfo->clientPid = 100;
    rendererChangeInfo->createrUID = 100;
    rendererChangeInfo->rendererState = AudioStandard::RendererState::RENDERER_PAUSED;
    audioRendererChangeInfos.push_back(rendererChangeInfo);

    g_McpManager->OnRendererStateChange(audioRendererChangeInfos);
    g_McpManager->OnRendererStateChange(audioRendererChangeInfos); // repeat

    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_1200_MS));
    HILOGI("OnRendererStateChange002 end");
}

/*
 * @tc.number: OnTopSessionChange001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnTopSessionChange001, TestSize.Level1)
{
    HILOGI("OnTopSessionChange001 start");
    AVSessionDescriptor avSessionDescriptor;
    avSessionDescriptor.sessionId_ = "123";
    avSessionDescriptor.pid_ = 1;
    avSessionDescriptor.uid_ = 1;
    avSessionDescriptor.isTopSession_ = true;

    g_McpManager->pimpl->avSessionObserver_->OnTopSessionChange(avSessionDescriptor);

    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnTopSessionChange001 end");
}

/*
 * @tc.number: OnSessionRelease001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnSessionRelease001, TestSize.Level1)
{
    HILOGI("OnSessionRelease001 start");
    AVSessionDescriptor avSessionDescriptor;
    avSessionDescriptor.sessionId_ = "123";
    avSessionDescriptor.pid_ = 1;
    avSessionDescriptor.uid_ = 1;
    avSessionDescriptor.isTopSession_ = true;

    g_McpManager->pimpl->avSessionObserver_->OnSessionRelease(avSessionDescriptor);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnSessionRelease001 end");
}

/*
 * @tc.number: OnSessionCreate001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, OnSessionCreate001, TestSize.Level1)
{
    HILOGI("OnSessionCreate001 start");
    AVSessionDescriptor avSessionDescriptor;
    avSessionDescriptor.sessionId_ = "123";
    avSessionDescriptor.pid_ = 1;
    avSessionDescriptor.uid_ = 1;
    avSessionDescriptor.isTopSession_ = true;

    g_McpManager->pimpl->avSessionObserver_->OnSessionCreate(avSessionDescriptor);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("OnSessionCreate001 end");
}

/*
 * @tc.number: IsActiveDevice001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, IsActiveDevice001, TestSize.Level1)
{
    HILOGI("IsActiveDevice001 start");
    std::string addr = "00:11:22:33:44:55";

    bool ret = g_McpManager->pimpl->IsActiveDevice(addr);
    EXPECT_EQ(true, ret);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("IsActiveDevice001 end");
}

/*
 * @tc.number: CreateAndDestoryManager001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, CreateAndDestoryManager001, TestSize.Level1)
{
    HILOGI("CreateAndDestoryManager001 start");
    McpServerServiceManager* manager = CreateMcpMediaInterface();
    EXPECT_NE(nullptr, manager);
    DestroyMcpMediaInterface(manager);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("CreateAndDestoryManager001 end");
}

/*
 * @tc.number: WriteAudioSinkDeviceUe001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, WriteAudioSinkDeviceUe001, TestSize.Level1)
{
    HILOGI("WriteAudioSinkDeviceUe001 start");
    int mcpEvt = MCP_EVT_START_SUCCESS; // invalid param
    std::string addr = "00:11:22:33:44:55";
    int32_t result = 0;
    g_McpManager->pimpl->WriteAudioSinkDeviceUe(mcpEvt, addr, result);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("WriteAudioSinkDeviceUe001 end");
}

/*
 * @tc.number: SendKeyEvent001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, SendKeyEvent001, TestSize.Level1)
{
    HILOGI("SendKeyEvent001 start");
    McpMessage event;
    event.whatM = MCP_EVT_START_SUCCESS; // invalid param
    g_McpManager->pimpl->SendKeyEvent(event);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("SendKeyEvent001 end");
}

/*
 * @tc.number: ConvertAVPlaybackStateToMcpState001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, ConvertAVPlaybackStateToMcpState001, TestSize.Level1)
{
    HILOGI("ConvertAVPlaybackStateToMcpState001 start");
    int state = static_cast<int>(AVPlaybackState::PLAYBACK_STATE_IDLE); // invalid param
    int32_t ret = g_McpManager->pimpl->ConvertAVPlaybackStateToMcpState(state);
    EXPECT_EQ(NLSTK_MCP_STATE_UNINITIALIZED, ret);
    state = static_cast<int>(AVPlaybackState::PLAYBACK_STATE_PLAY); // valid
    ret = g_McpManager->pimpl->ConvertAVPlaybackStateToMcpState(state);
    EXPECT_EQ(NLSTK_MCP_STATE_PLAYING, ret);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("ConvertAVPlaybackStateToMcpState001 end");
}

/*
 * @tc.number: CheckPlaybackStateChanged001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, CheckPlaybackStateChanged001, TestSize.Level1)
{
    HILOGI("CheckPlaybackStateChanged001 start");
    // 测试目的：重置播放状态基线——CheckPlaybackStateChanged 与进程级缓存的 currPlaybackState_ 比较；
    // --gtest_repeat 同进程复跑时缓存已为 PLAY，先恢复默认基线，保证"PLAY 相对基线是变化"前提恒成立。
    g_McpManager->pimpl->currPlaybackState_ = AVPlaybackState();
    AVPlaybackState state;
    state.SetState(AVPlaybackState::PLAYBACK_STATE_PLAY);
    bool ret = g_McpManager->pimpl->CheckPlaybackStateChanged(state);
    EXPECT_EQ(true, ret);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("CheckPlaybackStateChanged001 end");
}

/*
 * @tc.number: UpdateMediaBasicInfo001
 * @tc.name:
 * @tc.desc:
*/
HWTEST_F(McpServerServiceManagerTest, UpdateMediaBasicInfo001, TestSize.Level1)
{
    HILOGI("UpdateMediaBasicInfo001 start");
    g_McpManager->pimpl->UpdateMediaBasicInfo();
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_50_MS));
    HILOGI("UpdateMediaBasicInfo001 end");
}

/*
 * @tc.number: SendKeyEventToAvSession002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：按键下发全链成功路径——合法键映射后经 AVSession 发送成功，向协议栈回告成功控制结果。
HWTEST_F(McpServerServiceManagerTest, SendKeyEventToAvSession002, TestSize.Level1)
{
    HILOGI("SendKeyEventToAvSession002 start");
    NlstkMcpMockReset();
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _))
        .Times(1).WillOnce(Return(AVSESSION_SUCCESS));

    g_McpManager->pimpl->SendKeyEventToAvSession(device, MCP_ID_PLAY, 1, 1);

    EXPECT_EQ(1U, NlstkMcpMockPlayControlResultCount());
    HILOGI("SendKeyEventToAvSession002 end");
}

/*
 * @tc.number: SendKeyEventToAvSession003
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：按键下发失败路径——AVSession 返回错误时仍回告对端（失败控制结果），日志记录错误码。
HWTEST_F(McpServerServiceManagerTest, SendKeyEventToAvSession003, TestSize.Level1)
{
    HILOGI("SendKeyEventToAvSession003 start");
    NlstkMcpMockReset();
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _))
        .Times(1).WillOnce(Return(AVSESSION_ERROR));

    g_McpManager->pimpl->SendKeyEventToAvSession(device, MCP_ID_PLAY, 1, 1);

    EXPECT_EQ(1U, NlstkMcpMockPlayControlResultCount());
    HILOGI("SendKeyEventToAvSession003 end");
}

/*
 * @tc.number: SendKeyEventToAvSession004
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：未知按键不下发——键值不在 MCP 到系统键映射表内时提前返回，不触碰 AVSession 与回告。
HWTEST_F(McpServerServiceManagerTest, SendKeyEventToAvSession004, TestSize.Level1)
{
    HILOGI("SendKeyEventToAvSession004 start");
    NlstkMcpMockReset();
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _)).Times(0);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_)).Times(0);

    g_McpManager->pimpl->SendKeyEventToAvSession(device, 0x99, 1, 1);

    EXPECT_EQ(0U, NlstkMcpMockPlayControlResultCount());
    HILOGI("SendKeyEventToAvSession004 end");
}

/*
 * @tc.number: SendKeyEventToAvSession005
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：无激活设备时仍可下发——激活设备地址为空走无地址参数的系统按键接口（产品语义：
// 下发与激活态无关），并正常回告结果。
HWTEST_F(McpServerServiceManagerTest, SendKeyEventToAvSession005, TestSize.Level1)
{
    HILOGI("SendKeyEventToAvSession005 start");
    NlstkMcpMockReset();
    ASCService::GetService()->SetActiveSinkDevice(NearlinkRawAddress(""), 0);
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_))
        .Times(1).WillOnce(Return(AVSESSION_SUCCESS));

    g_McpManager->pimpl->SendKeyEventToAvSession(device, MCP_ID_PAUSE, 1, 1);

    EXPECT_EQ(1U, NlstkMcpMockPlayControlResultCount());
    HILOGI("SendKeyEventToAvSession005 end");
}

/*
 * @tc.number: SendKeyEventToAvSession006
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：通话中按键被拦截——ASC 报告通话中时控制键不下发（避免媒体键打断通话）。
HWTEST_F(McpServerServiceManagerTest, SendKeyEventToAvSession006, TestSize.Level1)
{
    HILOGI("SendKeyEventToAvSession006 start");
    NlstkMcpMockReset();
    ASCService::GetService()->SetIsCallingFlag(true);
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _)).Times(0);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_)).Times(0);

    g_McpManager->pimpl->SendKeyEventToAvSession(device, MCP_ID_PLAY, 1, 1);

    // 自 upstream !388 起：通话中拦截路径由静默丢弃改为向对端回告控制失败（携带 requestId/instanceId 时）
    EXPECT_EQ(1U, NlstkMcpMockPlayControlResultCount());
    EXPECT_EQ(static_cast<int>(NLSTK_MCP_CONTROL_FAILED), static_cast<int>(NlstkMcpMockLastPlayControlErrorCode()));
    HILOGI("SendKeyEventToAvSession006 end");
}

/*
 * @tc.number: SendKeyEventToAvSession007
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：佩戴检测触发的按键只控制 top 应用的 AVSessionController，不走系统按键下发且不回告对端。
HWTEST_F(McpServerServiceManagerTest, SendKeyEventToAvSession007, TestSize.Level1)
{
    HILOGI("SendKeyEventToAvSession007 start");
    NlstkMcpMockReset();
    std::string addr = "00:11:22:33:44:55";
    RawAddress device(addr);
    g_McpManager->pimpl->avSessionController_ = g_mockAVSessionController;
    EXPECT_CALL(*g_mockAVSessionController, SendAVKeyEvent(_))
        .Times(1).WillOnce(Return(AVSESSION_SUCCESS));
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _)).Times(0);

    g_McpManager->pimpl->SendKeyEventToAvSession(device, MCP_ID_PAUSE, 0, 0);

    EXPECT_EQ(0U, NlstkMcpMockPlayControlResultCount());
    HILOGI("SendKeyEventToAvSession007 end");
}

/*
 * @tc.number: ProcessKeyEvent002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：六类媒体控制事件逐一分发——播放/停止/暂停/快进/上一首/下一首都走下发与回告；
// 未知事件走默认分支不下发；播放事件额外触发抢占通知（经 mock ASC 空实现收口）。
HWTEST_F(McpServerServiceManagerTest, ProcessKeyEvent002, TestSize.Level1)
{
    HILOGI("ProcessKeyEvent002 start");
    NlstkMcpMockReset();
    std::string addr = "00:11:22:33:44:55";
    const int controlEvents[] = { MCP_EVT_PLAY, MCP_EVT_STOP, MCP_EVT_PAUSE,
        MCP_EVT_FAST_FOR, MCP_EVT_PRE_MEDIA, MCP_EVT_NEXT_MEDIA };
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _))
        .Times(6).WillRepeatedly(Return(AVSESSION_SUCCESS));

    for (int evt : controlEvents) {
        McpMessage event(evt);
        event.device_ = addr;
        event.requestId_ = 1;
        event.instanceId_ = 1;
        g_McpManager->pimpl->ProcessEvent(event);
    }
    EXPECT_EQ(6U, NlstkMcpMockPlayControlResultCount());

    McpMessage unknownEvent(0x77);
    unknownEvent.device_ = addr;
    g_McpManager->pimpl->ProcessEvent(unknownEvent);
    EXPECT_EQ(6U, NlstkMcpMockPlayControlResultCount());
    HILOGI("ProcessKeyEvent002 end");
}

/*
 * @tc.number: ProcessEventStartSuccess002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：媒体实例启动成功事件——实例号匹配时播放状态复位为初始并上报就绪；实例号不匹配时忽略。
HWTEST_F(McpServerServiceManagerTest, ProcessEventStartSuccess002, TestSize.Level1)
{
    HILOGI("ProcessEventStartSuccess002 start");
    NlstkMcpMockReset();
    // 测试目的：预置上报基线为播放中——启动成功会上报就绪态，与基线错开避免状态去重吞掉计数。
    g_McpManager->pimpl->currentReportState_ = NLSTK_MCP_STATE_PLAYING;
    McpMessage event(MCP_EVT_START_SUCCESS);
    event.instanceId_ = MCP_INSTANCE_ID;
    g_McpManager->pimpl->ProcessEvent(event);
    EXPECT_EQ(static_cast<int32_t>(AVPlaybackState::PLAYBACK_STATE_INITIAL),
        g_McpManager->pimpl->currPlaybackState_.GetState());
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    McpMessage mismatchEvent(MCP_EVT_START_SUCCESS);
    mismatchEvent.instanceId_ = 0x01;
    g_McpManager->pimpl->ProcessEvent(mismatchEvent);
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());
    HILOGI("ProcessEventStartSuccess002 end");
}

/*
 * @tc.number: OnSessionRelease002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：会话释放处理——空会话号与非本控制器会话号不动作；匹配会话号销毁控制器、
// 复位播放状态并打媒体释放打点。
HWTEST_F(McpServerServiceManagerTest, OnSessionRelease002, TestSize.Level1)
{
    HILOGI("OnSessionRelease002 start");
    DftUeMockReset();
    ASSERT_NE(nullptr, g_McpManager->pimpl->avSessionController_);
    AVSessionDescriptor descriptor;
    descriptor.sessionId_ = "";

    g_McpManager->pimpl->OnSessionRelease(descriptor);
    EXPECT_NE(nullptr, g_McpManager->pimpl->avSessionController_);
    EXPECT_EQ(0, DftUeMockAudioSourceCount());

    descriptor.sessionId_ = "456";
    g_McpManager->pimpl->OnSessionRelease(descriptor);
    EXPECT_NE(nullptr, g_McpManager->pimpl->avSessionController_);
    EXPECT_EQ(0, DftUeMockAudioSourceCount());

    EXPECT_CALL(*g_mockAVSessionController, Destroy()).Times(1).WillOnce(Return(AVSESSION_SUCCESS));
    descriptor.sessionId_ = "123";
    g_McpManager->pimpl->OnSessionRelease(descriptor);
    EXPECT_EQ(nullptr, g_McpManager->pimpl->avSessionController_);
    EXPECT_EQ(static_cast<int32_t>(AVPlaybackState::PLAYBACK_STATE_STOP),
        g_McpManager->pimpl->currPlaybackState_.GetState());
    EXPECT_EQ(1, DftUeMockAudioSourceCount());
    HILOGI("OnSessionRelease002 end");
}

/*
 * @tc.number: OnTopSessionChange002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：顶层会话切换——无控制器时创建；会话号相同直接返回；会话号不同先销毁旧控制器
// 再重建并打媒体切换打点。
HWTEST_F(McpServerServiceManagerTest, OnTopSessionChange002, TestSize.Level1)
{
    HILOGI("OnTopSessionChange002 start");
    DftUeMockReset();
    g_McpManager->pimpl->avSessionController_ = nullptr;
    AVSessionDescriptor descriptor;
    descriptor.sessionId_ = "123";
    descriptor.isTopSession_ = true;

    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), CreateController(_, _))
        .Times(2).WillRepeatedly(Invoke([](const std::string& sessionId,
                    std::shared_ptr<AVSessionController>& controller) -> int32_t {
            controller = g_mockAVSessionController;
            return AVSESSION_SUCCESS;
        }));
    g_McpManager->pimpl->OnTopSessionChange(descriptor);
    EXPECT_NE(nullptr, g_McpManager->pimpl->avSessionController_);
    EXPECT_EQ(0, DftUeMockAudioSourceCount());

    g_McpManager->pimpl->OnTopSessionChange(descriptor);
    EXPECT_NE(nullptr, g_McpManager->pimpl->avSessionController_);
    EXPECT_EQ(0, DftUeMockAudioSourceCount());

    EXPECT_CALL(*g_mockAVSessionController, Destroy()).Times(1).WillOnce(Return(AVSESSION_SUCCESS));
    descriptor.sessionId_ = "456";
    g_McpManager->pimpl->OnTopSessionChange(descriptor);
    EXPECT_NE(nullptr, g_McpManager->pimpl->avSessionController_);
    EXPECT_EQ(1, DftUeMockAudioSourceCount());
    HILOGI("OnTopSessionChange002 end");
}

/*
 * @tc.number: AttemptCreateController002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：会话列表无顶层会话时不创建控制器——描述符全部非顶层时初始化监听不建控制器。
HWTEST_F(McpServerServiceManagerTest, AttemptCreateController002, TestSize.Level1)
{
    HILOGI("AttemptCreateController002 start");
    g_McpManager->pimpl->avSessionController_ = nullptr;
    g_McpManager->pimpl->isCreatedAVSession = false;
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), GetAllSessionDescriptors(_))
        .Times(1)
        .WillOnce(Invoke([](std::vector<AVSessionDescriptor> &avSessionDescriptor) -> int32_t {
            AVSessionDescriptor descriptor1;
            descriptor1.sessionId_ = "789";
            descriptor1.isTopSession_ = false;
            avSessionDescriptor.push_back(descriptor1);
            return AVSESSION_SUCCESS;
        }));
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), CreateController(_, _)).Times(0);

    g_McpManager->InitMediaListener();

    EXPECT_EQ(nullptr, g_McpManager->pimpl->avSessionController_);
    HILOGI("AttemptCreateController002 end");
}

/*
 * @tc.number: CleanUp002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：清理路径对称——无控制器时清理不触碰销毁接口；有控制器时销毁一次并置空。
HWTEST_F(McpServerServiceManagerTest, CleanUp002, TestSize.Level1)
{
    HILOGI("CleanUp002 start");
    g_McpManager->pimpl->avSessionController_ = nullptr;
    EXPECT_CALL(*g_mockAVSessionController, Destroy()).Times(0);

    g_McpManager->pimpl->CleanUp();

    g_McpManager->pimpl->avSessionController_ = g_mockAVSessionController;
    EXPECT_CALL(*g_mockAVSessionController, Destroy()).Times(1).WillOnce(Return(AVSESSION_SUCCESS));
    g_McpManager->pimpl->CleanUp();
    EXPECT_EQ(nullptr, g_McpManager->pimpl->avSessionController_);
    // 测试目的：CleanUp 会顺带清空三个观察者，重建后再交还套件公共状态，防后续用例注册空监听。
    g_McpManager->Init();
    HILOGI("CleanUp002 end");
}

/*
 * @tc.number: CheckMetaDataChanged002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：元数据变化判定——无变化返回假；标题与艺人齐变时拼接缓存（"标题 - 艺人"）并向
// 协议栈上报基础信息；仅艺人变化（标题为空）时放弃上报。
HWTEST_F(McpServerServiceManagerTest, CheckMetaDataChanged002, TestSize.Level1)
{
    HILOGI("CheckMetaDataChanged002 start");
    NlstkMcpMockReset();
    AVMetaData unchanged;
    EXPECT_EQ(false, g_McpManager->pimpl->CheckMetaDataChanged(unchanged));

    AVMetaData data;
    data.SetTitle("Song");
    data.SetArtist("Artist");
    data.SetDuration(30000);
    EXPECT_EQ(true, g_McpManager->pimpl->CheckMetaDataChanged(data));
    EXPECT_EQ("Song - Artist", g_McpManager->pimpl->currMateData_.GetTitle());
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    AVMetaData artistOnly;
    artistOnly.SetArtist("Artist2");
    EXPECT_EQ(false, g_McpManager->pimpl->CheckMetaDataChanged(artistOnly));
    HILOGI("CheckMetaDataChanged002 end");
}

/*
 * @tc.number: CheckPlaybackStateChanged002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：播放状态变化判定——状态位未置或状态未变不动作；状态变化且映射变化时上报新状态；
// 映射相同（缓冲与播放都映射播放中）不重复上报；渲染态为暂停时改报暂停；播放态联动 TWS 清理暂停记录。
HWTEST_F(McpServerServiceManagerTest, CheckPlaybackStateChanged002, TestSize.Level1)
{
    HILOGI("CheckPlaybackStateChanged002 start");
    NlstkMcpMockReset();
    TwsTestMockResetPauseRecordCount();
    AVPlaybackState maskless;
    EXPECT_EQ(false, g_McpManager->pimpl->CheckPlaybackStateChanged(maskless));

    AVPlaybackState sameState;
    sameState.SetState(AVPlaybackState::PLAYBACK_STATE_PAUSE);
    g_McpManager->pimpl->currPlaybackState_ = sameState;
    EXPECT_EQ(false, g_McpManager->pimpl->CheckPlaybackStateChanged(sameState));

    AVPlaybackState playState;
    playState.SetState(AVPlaybackState::PLAYBACK_STATE_PLAY);
    EXPECT_EQ(true, g_McpManager->pimpl->CheckPlaybackStateChanged(playState));
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());
    EXPECT_EQ(1, TwsTestMockPauseRecordCount());

    AVPlaybackState bufferingState;
    bufferingState.SetState(AVPlaybackState::PLAYBACK_STATE_BUFFERING);
    g_McpManager->pimpl->currPlaybackState_ = bufferingState;
    EXPECT_EQ(true, g_McpManager->pimpl->CheckPlaybackStateChanged(playState));
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    g_McpManager->pimpl->renderState_ = McpRenderState::KPausing;
    AVPlaybackState pauseState;
    pauseState.SetState(AVPlaybackState::PLAYBACK_STATE_STOP);
    EXPECT_EQ(true, g_McpManager->pimpl->CheckPlaybackStateChanged(pauseState));
    EXPECT_EQ(2U, NlstkMcpMockUpdateMediaPropertyCount());
    HILOGI("CheckPlaybackStateChanged002 end");
}

/*
 * @tc.number: OnRendererStateChange003
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：渲染器状态联动——运行且非通话置播放并上报；通话中的渲染运行视作非运行
//（实时态转暂停，当前非播放态时静默等待）；非运行且当前非播放时忽略；非运行且播放中
// 先启动状态定时器，随后运行事件会停掉定时器并跳过上报；定时器到点仍未恢复则转暂停上报。
HWTEST_F(McpServerServiceManagerTest, OnRendererStateChange003, TestSize.Level1)
{
    HILOGI("OnRendererStateChange003 start");
    NlstkMcpMockReset();
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> runningInfos;
    auto runningInfo = std::make_shared<AudioStandard::AudioRendererChangeInfo>();
    runningInfo->clientPid = 100;
    runningInfo->createrUID = 100;
    runningInfo->rendererState = AudioStandard::RendererState::RENDERER_RUNNING;
    runningInfos.push_back(runningInfo);

    g_McpManager->pimpl->OnRendererStateChange(runningInfos);
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());
    EXPECT_EQ(McpRenderState::KPlaying, g_McpManager->pimpl->realTimeRenderState_);

    // 测试目的：通话中渲染运行按非运行处理——实时态转暂停且当前非播放态时静默返回，
    // 不误报播放（产品发现"通话中直报播放路径不可达"已登记产品侧，该支不在本套件断言）。
    ASCService::GetService()->SetIsCallingFlag(true);
    g_McpManager->pimpl->renderState_ = McpRenderState::KUninitalize;
    g_McpManager->pimpl->OnRendererStateChange(runningInfos);
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());
    EXPECT_EQ(McpRenderState::KPausing, g_McpManager->pimpl->realTimeRenderState_);
    ASCService::GetService()->SetIsCallingFlag(false);

    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> pausedInfos;
    auto pausedInfo = std::make_shared<AudioStandard::AudioRendererChangeInfo>();
    pausedInfo->clientPid = 100;
    pausedInfo->createrUID = 100;
    pausedInfo->rendererState = AudioStandard::RendererState::RENDERER_PAUSED;
    pausedInfos.push_back(pausedInfo);

    g_McpManager->pimpl->renderState_ = McpRenderState::KUninitalize;
    g_McpManager->pimpl->OnRendererStateChange(pausedInfos);
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());
    EXPECT_EQ(McpRenderState::KPausing, g_McpManager->pimpl->realTimeRenderState_);

    g_McpManager->pimpl->renderState_ = McpRenderState::KPlaying;
    g_McpManager->pimpl->OnRendererStateChange(pausedInfos);
    EXPECT_NE(nullptr, g_McpManager->pimpl->stateTimer_);
    // 测试目的：暂停等待期内渲染恢复——定时器被停掉并置空，已上报的播放态因去重不重复下发。
    g_McpManager->pimpl->OnRendererStateChange(runningInfos);
    EXPECT_EQ(nullptr, g_McpManager->pimpl->stateTimer_);
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    // 测试目的：暂停等待超时兜底——渲染停后状态定时器到点仍未恢复时，把播放状态转为暂停上报。
    g_McpManager->pimpl->OnRendererStateChange(pausedInfos);
    EXPECT_NE(nullptr, g_McpManager->pimpl->stateTimer_);
    std::this_thread::sleep_for(std::chrono::milliseconds(OHOS::Nearlink::TEST::MCP_SERVICE_UT_DELAY_1500_MS));
    EXPECT_EQ(McpRenderState::KPausing, g_McpManager->pimpl->renderState_);
    EXPECT_EQ(2U, NlstkMcpMockUpdateMediaPropertyCount());
    HILOGI("OnRendererStateChange003 end");
}

/*
 * @tc.number: RendererStreamStateChange002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：渲染流状态映射——播放态上报播放中、暂停态上报就绪、未知态不动作。
HWTEST_F(McpServerServiceManagerTest, RendererStreamStateChange002, TestSize.Level1)
{
    HILOGI("RendererStreamStateChange002 start");
    NlstkMcpMockReset();

    g_McpManager->RendererStreamStateChange(MCP_PLAYBACK_STATE_PLAY);
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    g_McpManager->RendererStreamStateChange(MCP_PLAYBACK_STATE_PAUSE);
    EXPECT_EQ(2U, NlstkMcpMockUpdateMediaPropertyCount());

    g_McpManager->RendererStreamStateChange(0x77);
    EXPECT_EQ(2U, NlstkMcpMockUpdateMediaPropertyCount());
    HILOGI("RendererStreamStateChange002 end");
}

/*
 * @tc.number: CheckRenderStateChanged002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：实时渲染态查询联动——实时渲染中时把播放中状态同步给协议栈；否则不动作。
HWTEST_F(McpServerServiceManagerTest, CheckRenderStateChanged002, TestSize.Level1)
{
    HILOGI("CheckRenderStateChanged002 start");
    NlstkMcpMockReset();
    g_McpManager->pimpl->realTimeRenderState_ = McpRenderState::KUninitalize;
    g_McpManager->pimpl->CheckRenderStateChanged();
    EXPECT_EQ(0U, NlstkMcpMockUpdateMediaPropertyCount());

    g_McpManager->pimpl->realTimeRenderState_ = McpRenderState::KPlaying;
    g_McpManager->pimpl->CheckRenderStateChanged();
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());
    HILOGI("CheckRenderStateChanged002 end");
}

/*
 * @tc.number: UpdateMediaPlaybackLocation002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：播放位置同步——非暂停态从控制器取实时位置并上报；位置未变不重复上报；
// 非法位置（零）不上报；暂停态改读缓存状态位置（缓存为零同样落入非法位置保护）。
HWTEST_F(McpServerServiceManagerTest, UpdateMediaPlaybackLocation002, TestSize.Level1)
{
    HILOGI("UpdateMediaPlaybackLocation002 start");
    NlstkMcpMockReset();
    ON_CALL(*g_mockAVSessionController, GetRealPlaybackPosition()).WillByDefault(Return(int64_t(1000)));
    // 前置：fixture 的 InitMediaListener 已把 currPlaybackState_ 置为 PAUSE（GetAVPlaybackState
    // 默认动作），暂停态走缓存位置分支不会读控制器；先铺播放态使首段走实时位置链。
    AVPlaybackState playState;
    playState.SetState(AVPlaybackState::PLAYBACK_STATE_PLAY);
    g_McpManager->pimpl->currPlaybackState_ = playState;
    g_McpManager->pimpl->currPosition_ = 0;
    g_McpManager->pimpl->UpdateMediaPlaybackLocation();
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    g_McpManager->pimpl->UpdateMediaPlaybackLocation();
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    ON_CALL(*g_mockAVSessionController, GetRealPlaybackPosition()).WillByDefault(Return(int64_t(0)));
    g_McpManager->pimpl->UpdateMediaPlaybackLocation();
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());

    AVPlaybackState pauseState;
    pauseState.SetState(AVPlaybackState::PLAYBACK_STATE_PAUSE);
    g_McpManager->pimpl->currPlaybackState_ = pauseState;
    g_McpManager->pimpl->UpdateMediaPlaybackLocation();
    EXPECT_EQ(1U, NlstkMcpMockUpdateMediaPropertyCount());
    HILOGI("UpdateMediaPlaybackLocation002 end");
}

/*
 * @tc.number: IsActiveDevice002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：激活设备判定——按键设备经合作集上报地址换算后与音频激活设备比对：上报地址
// 等于激活设备返回真（含合作集成员，其上报地址即组上报设备）；上报地址与激活设备无关
// （无组设备保持原地址、他组上报设备）返回假。
HWTEST_F(McpServerServiceManagerTest, IsActiveDevice002, TestSize.Level1)
{
    HILOGI("IsActiveDevice002 start");
    std::string addr = "00:11:22:33:44:55";
    std::string memberAddr = "AA:BB:CC:DD:EE:FF";
    std::string idleAddr = "11:11:11:11:11:11";
    std::string otherReport = "22:22:22:22:22:22";
    std::string otherMember = "33:33:33:33:33:33";
    CdsmTestMock::CreateGroup(addr, {addr, memberAddr});

    EXPECT_EQ(true, g_McpManager->pimpl->IsActiveDevice(addr));

    EXPECT_EQ(true, g_McpManager->pimpl->IsActiveDevice(memberAddr));

    CdsmTestMock::CreateGroup(otherReport, {otherReport, otherMember});
    EXPECT_EQ(false, g_McpManager->pimpl->IsActiveDevice(otherMember));

    EXPECT_EQ(false, g_McpManager->pimpl->IsActiveDevice(idleAddr));
    HILOGI("IsActiveDevice002 end");
}

/*
 * @tc.number: WriteAudioSinkDeviceUe002
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：媒体控制打点单元行为——已知控制事件按合作集上报地址打控制打点（子场景为
// 播放控制），未知事件不打点。按键下发链已通过 ConvertMcpKeyToEvt 将按键域转换为事件域，
// SendKeyEventToAvSession 会再写一次播放控制打点（累计 2 次）。
HWTEST_F(McpServerServiceManagerTest, WriteAudioSinkDeviceUe002, TestSize.Level1)
{
    HILOGI("WriteAudioSinkDeviceUe002 start");
    DftUeMockReset();
    NlstkMcpMockReset();
    std::string addr = "00:11:22:33:44:55";
    CdsmTestMock::CreateGroup(addr, {addr});

    g_McpManager->pimpl->WriteAudioSinkDeviceUe(MCP_EVT_PLAY, addr, AVSESSION_SUCCESS);
    EXPECT_EQ(1, DftUeMockAudioControlCount());
    EXPECT_EQ(MEDIA_CONTROL_SUB_SCENE_PLAY, DftUeMockLastControlSubScene());

    g_McpManager->pimpl->WriteAudioSinkDeviceUe(0x77, addr, AVSESSION_SUCCESS);
    EXPECT_EQ(1, DftUeMockAudioControlCount());

    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _))
        .Times(1).WillOnce(Return(AVSESSION_SUCCESS));
    RawAddress device(addr);
    g_McpManager->pimpl->SendKeyEventToAvSession(device, MCP_ID_PLAY, 1, 1);
    EXPECT_EQ(2, DftUeMockAudioControlCount());
    HILOGI("WriteAudioSinkDeviceUe002 end");
}

/*
 * @tc.number: ObserverExpiredWeakPtr001
 * @tc.name:
 * @tc.desc:
*/
// 测试目的：观察者弱引用失效保护——实现对象已销毁时会话监听与控制器观察者回调
//（会话释放/顶层会话切换/元数据变化/播放状态变化）安全返回不崩溃。
HWTEST_F(McpServerServiceManagerTest, ObserverExpiredWeakPtr001, TestSize.Level1)
{
    HILOGI("ObserverExpiredWeakPtr001 start");
    auto implPtr = std::make_shared<McpServerServiceManager::impl>();
    auto sessionObserver = std::make_shared<McpServerServiceManager::impl::AVSessionObserverImpl>(implPtr);
    auto controllerObserver = std::make_shared<McpServerServiceManager::impl::AVControllerObserverImpl>(implPtr);
    implPtr.reset();

    AVSessionDescriptor descriptor;
    descriptor.sessionId_ = "123";
    sessionObserver->OnSessionRelease(descriptor);
    sessionObserver->OnTopSessionChange(descriptor);

    AVMetaData data;
    controllerObserver->OnMetaDataChange(data);
    AVPlaybackState state;
    controllerObserver->OnPlaybackStateChange(state);
    HILOGI("ObserverExpiredWeakPtr001 end");
}

/*
 * @tc.number: ResetMediaPlaybackState001
 * @tc.name: 无设备连接时清理媒体播放状态
 * @tc.desc: 复位写入READY，并清空本地播放状态缓存与定时器
 */
HWTEST_F(McpServerServiceManagerTest, ResetMediaPlaybackState001, TestSize.Level1)
{
    HILOGI("ResetMediaPlaybackState001 start");
    auto &mcpImpl = *(g_McpManager->pimpl);
    auto originAscFunc = mcpImpl.getAscProfileFunc_;
    g_McpManager->SetAscProfileFunc(nullptr); // 复核判据不可用，等价于当前无设备连接
    mcpImpl.currPlaybackState_.SetState(AVPlaybackState::PLAYBACK_STATE_PLAY);
    mcpImpl.currentReportState_ = NLSTK_MCP_STATE_PLAYING;
    mcpImpl.renderState_ = McpRenderState::KPlaying;
    g_mockLastPlaybackState = -1;

    g_McpManager->ResetMediaPlaybackState();

    EXPECT_EQ(NLSTK_MCP_STATE_READY, g_mockLastPlaybackState);
    EXPECT_EQ(NLSTK_MCP_STATE_READY, mcpImpl.currentReportState_);
    EXPECT_EQ(static_cast<int32_t>(AVPlaybackState::PLAYBACK_STATE_INITIAL),
        static_cast<int32_t>(mcpImpl.currPlaybackState_.GetState()));
    EXPECT_EQ(static_cast<int>(McpRenderState::KUninitalize), static_cast<int>(mcpImpl.renderState_));
    EXPECT_EQ(nullptr, mcpImpl.stateTimer_);
    g_McpManager->SetAscProfileFunc(originAscFunc);
    HILOGI("ResetMediaPlaybackState001 end");
}

/*
 * @tc.number: ResetMediaPlaybackState002
 * @tc.name: 已有设备连接时不做复位
 * @tc.desc: 执行侧复核不通过时保持原状态，不向协议栈写入
 */
HWTEST_F(McpServerServiceManagerTest, ResetMediaPlaybackState002, TestSize.Level1)
{
    HILOGI("ResetMediaPlaybackState002 start");
    auto &mcpImpl = *(g_McpManager->pimpl);
    mcpImpl.currentReportState_ = NLSTK_MCP_STATE_PLAYING;
    mcpImpl.renderState_ = McpRenderState::KPlaying;
    g_mockLastPlaybackState = -1;

    g_McpManager->ResetMediaPlaybackState(); // 默认桩始终有一个设备在连

    EXPECT_EQ(-1, g_mockLastPlaybackState);
    EXPECT_EQ(NLSTK_MCP_STATE_PLAYING, mcpImpl.currentReportState_);
    EXPECT_EQ(static_cast<int>(McpRenderState::KPlaying), static_cast<int>(mcpImpl.renderState_));
    HILOGI("ResetMediaPlaybackState002 end");
}

/*
 * @tc.number: ResetMediaPlaybackState003
 * @tc.name: 复位后到达的旧定时器回调被丢弃
 * @tc.desc: 定时器已到期且回调已入队时，复位后旧回调不得把暂停状态写回
 */
HWTEST_F(McpServerServiceManagerTest, ResetMediaPlaybackState003, TestSize.Level1)
{
    HILOGI("ResetMediaPlaybackState003 start");
    auto &mcpImpl = *(g_McpManager->pimpl);
    auto originAscFunc = mcpImpl.getAscProfileFunc_;
    g_McpManager->SetAscProfileFunc(nullptr);
    DoInMcpThread([]() { std::this_thread::sleep_for(std::chrono::milliseconds(1500)); }); // 占住队列
    mcpImpl.renderState_ = McpRenderState::KPlaying;
    mcpImpl.StartStateTimer();
    std::this_thread::sleep_for(std::chrono::milliseconds(1150)); // 定时器到期，回调已入队

    g_McpManager->ResetMediaPlaybackState(); // 复位先执行
    std::this_thread::sleep_for(std::chrono::milliseconds(800)); // 等旧回调执行

    EXPECT_EQ(static_cast<int>(McpRenderState::KUninitalize), static_cast<int>(mcpImpl.renderState_));
    g_McpManager->SetAscProfileFunc(originAscFunc);
    HILOGI("ResetMediaPlaybackState003 end");
}

/*
 * @tc.number: SendPauseForPreemption001
 * @tc.name: 合法地址抢占暂停下发
 * @tc.desc: 设备地址合法时按设备参数下发系统暂停键事件，并按暂停子场景打控制点；该链路不回告协议栈
 */
// 测试目的：抢占暂停下发主路径——键映射命中后下发系统暂停键（带设备参数重载），
// 媒体控制打点命中暂停子场景，且不产生按键控制结果回告（区别于佩戴/对端按键链路）。
HWTEST_F(McpServerServiceManagerTest, SendPauseForPreemption001, TestSize.Level1)
{
    HILOGI("SendPauseForPreemption001 start");
    NlstkMcpMockReset();
    DftUeMockReset();
    std::string addr = "00:11:22:33:44:55";
    CdsmTestMock::CreateGroup(addr, {addr});
    RawAddress device(addr);
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_, _))
        .Times(1).WillOnce(Return(AVSESSION_SUCCESS));

    g_McpManager->SendPauseForPreemption(device);

    EXPECT_EQ(1, DftUeMockAudioControlCount());
    EXPECT_EQ(MEDIA_CONTROL_SUB_SCENE_PAUSE, DftUeMockLastControlSubScene());
    EXPECT_EQ(0U, NlstkMcpMockPlayControlResultCount());
    HILOGI("SendPauseForPreemption001 end");
}

/*
 * @tc.number: SendPauseForPreemption002
 * @tc.name: 无效地址抢占暂停降级下发
 * @tc.desc: 设备地址不合法时改走无设备参数的系统暂停键接口，仍按暂停子场景打控制点
 */
// 测试目的：地址兜底分支——地址非法时不携带设备参数下发（单参重载），保证抢占暂停不因地址异常丢失，
// 控制点仍按原地址上报。
HWTEST_F(McpServerServiceManagerTest, SendPauseForPreemption002, TestSize.Level1)
{
    HILOGI("SendPauseForPreemption002 start");
    NlstkMcpMockReset();
    DftUeMockReset();
    RawAddress device("invalid");
    EXPECT_CALL(MockAVSessionManager::StubGetInstance(), SendSystemAVKeyEvent(_))
        .Times(1).WillOnce(Return(AVSESSION_SUCCESS));

    g_McpManager->SendPauseForPreemption(device);

    EXPECT_EQ(1, DftUeMockAudioControlCount());
    EXPECT_EQ(MEDIA_CONTROL_SUB_SCENE_PAUSE, DftUeMockLastControlSubScene());
    EXPECT_EQ(0U, NlstkMcpMockPlayControlResultCount());
    HILOGI("SendPauseForPreemption002 end");
}

/**
 * @tc.number: CollectSplitUidsOnDevice001
 * @tc.name:
 * @tc.desc: 仅收集输出到目标星闪设备且带分流标记的流，不过滤流状态和uid，保留重复uid；非分流/不匹配流不计入
 */
HWTEST_F(McpServerServiceManagerTest, CollectSplitUidsOnDevice001, TestSize.Level1)
{
    HILOGI("CollectSplitUidsOnDevice001 start");
    const std::string targetDevAddr = "AA:BB:CC:DD:EE:FF";
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> rendererInfos = {
        CreateRendererChangeInfo(1001, "AA:BB:CC:DD:EE:FF", true),
        CreateRendererChangeInfo(1001, "AA:BB:CC:DD:EE:FF", true),
        CreateRendererChangeInfo(1005, "aa-bb-cc-dd-ee-ff", true),
        CreateRendererChangeInfo(1002, "AA:BB:CC:DD:EE:FF", false,
            AudioStandard::RendererState::RENDERER_PAUSED),
        CreateRendererChangeInfo(1003, "11:22:33:44:55:66", true),
        CreateRendererChangeInfo(1004, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_RUNNING,
            AudioStandard::DeviceType::DEVICE_TYPE_BLUETOOTH_A2DP),
        CreateRendererChangeInfo(-1, "AA:BB:CC:DD:EE:FF", true),
        nullptr,
    };
    std::vector<int32_t> splitUids = g_McpManager->pimpl->CollectSplitUidsOnDevice(rendererInfos, targetDevAddr);
    ASSERT_EQ(splitUids.size(), 3u);
    EXPECT_EQ(splitUids[0], 1001);
    EXPECT_EQ(splitUids[1], 1001);
    EXPECT_EQ(splitUids[2], -1);
    HILOGI("CollectSplitUidsOnDevice001 end");
}

/**
 * @tc.number: CollectSplitUidsOnDevice002
 * @tc.name:
 * @tc.desc: STOPPED/RELEASED/PREPARED流也收集，不按流状态过滤，空快照返回空集合
 */
HWTEST_F(McpServerServiceManagerTest, CollectSplitUidsOnDevice002, TestSize.Level1)
{
    HILOGI("CollectSplitUidsOnDevice002 start");
    const std::string targetDevAddr = "AA:BB:CC:DD:EE:FF";
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> rendererInfos = {
        CreateRendererChangeInfo(2001, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_STOPPED),
        CreateRendererChangeInfo(2002, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_RELEASED),
        CreateRendererChangeInfo(2003, "AA:BB:CC:DD:EE:FF", true,
            AudioStandard::RendererState::RENDERER_PREPARED),
    };
    std::vector<int32_t> splitUids = g_McpManager->pimpl->CollectSplitUidsOnDevice(rendererInfos, targetDevAddr);
    ASSERT_EQ(splitUids.size(), 3u);
    EXPECT_EQ(splitUids[0], 2001);
    EXPECT_EQ(splitUids[1], 2002);
    EXPECT_EQ(splitUids[2], 2003);

    rendererInfos.clear();
    splitUids = g_McpManager->pimpl->CollectSplitUidsOnDevice(rendererInfos, targetDevAddr);
    EXPECT_TRUE(splitUids.empty());
    HILOGI("CollectSplitUidsOnDevice002 end");
}

/**
 * @tc.number: CollectSplitUidsOnDevice003
 * @tc.name:
 * @tc.desc: 仅带isSplitDevice_标记且设备匹配的流被收集，不区分流状态和usage
 */
HWTEST_F(McpServerServiceManagerTest, CollectSplitUidsOnDevice003, TestSize.Level1)
{
    HILOGI("CollectSplitUidsOnDevice003 start");
    const std::string targetDevAddr = "AA:BB:CC:DD:EE:FF";
    std::vector<std::shared_ptr<AudioStandard::AudioRendererChangeInfo>> rendererInfos = {
        CreateRendererChangeInfo(3001, "AA:BB:CC:DD:EE:FF", false),
        CreateRendererChangeInfo(3002, "AA:BB:CC:DD:EE:FF", false,
            AudioStandard::RendererState::RENDERER_PAUSED),
    };
    std::vector<int32_t> splitUids = g_McpManager->pimpl->CollectSplitUidsOnDevice(rendererInfos, targetDevAddr);
    EXPECT_TRUE(splitUids.empty());

    // 其它设备、其它设备类型的流即使带标记也不计入
    rendererInfos.push_back(CreateRendererChangeInfo(3003, "11:22:33:44:55:66", true));
    rendererInfos.push_back(CreateRendererChangeInfo(3004, "AA:BB:CC:DD:EE:FF", true,
        AudioStandard::RendererState::RENDERER_RUNNING, AudioStandard::DeviceType::DEVICE_TYPE_SPEAKER));
    splitUids = g_McpManager->pimpl->CollectSplitUidsOnDevice(rendererInfos, targetDevAddr);
    EXPECT_TRUE(splitUids.empty());

    // 本设备带分流标记的流计入，不区分流状态和usage
    rendererInfos.push_back(CreateRendererChangeInfo(3005, "AA:BB:CC:DD:EE:FF", true,
        AudioStandard::RendererState::RENDERER_PAUSED));
    splitUids = g_McpManager->pimpl->CollectSplitUidsOnDevice(rendererInfos, targetDevAddr);
    ASSERT_EQ(splitUids.size(), 1u);
    EXPECT_EQ(splitUids[0], 3005);

    rendererInfos.push_back(CreateRendererChangeInfo(3006, "AA:BB:CC:DD:EE:FF", true,
        AudioStandard::RendererState::RENDERER_PAUSED, AudioStandard::DeviceType::DEVICE_TYPE_NEARLINK));
    splitUids = g_McpManager->pimpl->CollectSplitUidsOnDevice(rendererInfos, targetDevAddr);
    ASSERT_EQ(splitUids.size(), 2u);
    EXPECT_EQ(splitUids[0], 3005);
    EXPECT_EQ(splitUids[1], 3006);
    HILOGI("CollectSplitUidsOnDevice003 end");
}

} // namespace TEST
} // namespace Nearlink
} // namespace OHOS