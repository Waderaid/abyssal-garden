#pragma once

#include "abyssal_world.h"
#include "atmos_audio_engine.h"
#include "oboe_audio_output.h"
#include "vk_renderer.h"
#include <android_native_app_glue.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <vulkan/vulkan.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace abyssal {

struct MenuCallbacks {
    void (*onPointerMove)(float u, float v) = nullptr;
    void (*onPointerClick)(float u, float v) = nullptr;
    void (*onTelemetry)(float depthM, float speedMs, float fps, int zone, int viewpoint, bool tourActive) = nullptr;
    void (*onLoadingProgress)(float progress, const char* label) = nullptr;
};

class XrEngine {
public:
    explicit XrEngine(android_app* app);
    ~XrEngine();

    bool init();
    void shutdown();
    void runFrame();
    bool isRunning() const { return !exitRequested_; }
    void requestExit() { exitRequested_ = true; }

    // Controls called from Kotlin VR Menu via JNI
    void setMenuVisible(bool visible);
    bool isMenuVisible() const { return menuVisible_; }
    void jumpToViewpoint(int index);
    void setTourActive(bool active);
    void setQualityLevel(int level);
    void setSmoothTurn(bool smooth) { smoothTurn_ = smooth; }
    void setShowStats(bool show) { showStats_ = show; }
    void uploadMenuRgba(const uint8_t* rgba, int w, int h);

    // Spatial Atmos Audio Engine access
    audio::SpatialAtmosEngine& audioEngine() { return audioEngine_; }
    void setAudioMode(int mode);
    void setMuted(bool muted) { audioEngine_.setMuted(muted); }
    void setVolume(float vol) { audioEngine_.setMasterVolume(vol); }
    void startAudio() { oboe_.start(); }
    void stopAudio() { oboe_.stop(); }

    void setMenuCallbacks(const MenuCallbacks& cb) { menuCb_ = cb; }

private:
    bool createXrInstance();
    bool createVulkanForXr();
    bool createXrSession();
    bool createSwapchains();
    bool createActions();
    void pollXrEvents();
    void pollInput(float dt);
    void updateMenuPlacement();
    void updateRaycast(bool& hit, Vec3& start, Vec3& end, float& hitU, float& hitV);
    void uploadPendingMenuQuad();

    android_app* app_ = nullptr;
    MenuCallbacks menuCb_{};

    XrInstance xrInstance_ = XR_NULL_HANDLE;
    XrSystemId xrSystem_ = XR_NULL_SYSTEM_ID;
    XrSession xrSession_ = XR_NULL_HANDLE;
    XrSpace localSpace_ = XR_NULL_HANDLE;
    XrSpace viewSpace_ = XR_NULL_HANDLE;
    XrSpace aimSpace_ = XR_NULL_HANDLE;
    XrSessionState sessionState_ = XR_SESSION_STATE_UNKNOWN;
    bool sessionRunning_ = false;
    bool exitRequested_ = false;
    bool sceneBuildStarted_ = false;
    int warmupFrames_ = 0;

    VkInstance vkInstance_ = VK_NULL_HANDLE;
    VkPhysicalDevice vkPhys_ = VK_NULL_HANDLE;
    VkDevice vkDevice_ = VK_NULL_HANDLE;
    VkQueue vkQueue_ = VK_NULL_HANDLE;
    uint32_t vkQueueFamily_ = 0;
    VkCommandPool frameCmdPool_ = VK_NULL_HANDLE;
    VkCommandBuffer frameCmd_ = VK_NULL_HANDLE;
    VkFence frameFence_ = VK_NULL_HANDLE;
    VkFormat swapFormat_ = VK_FORMAT_R8G8B8A8_SRGB;

    struct EyeSwapchain {
        XrSwapchain handle = XR_NULL_HANDLE;
        uint32_t width = 0, height = 0;
        std::vector<XrSwapchainImageVulkanKHR> images;
        std::vector<VkImageView> views;
    };
    std::array<EyeSwapchain, 2> eyeSC_{};
    std::vector<XrViewConfigurationView> viewConfigs_;

    // Floating 3D VR Menu Quad Layer (1024 x 768)
    static constexpr uint32_t kMenuW = 1024;
    static constexpr uint32_t kMenuH = 768;
    static constexpr float kMenuPhysW = 1.28f;
    static constexpr float kMenuPhysH = 0.96f;
    XrSwapchain menuSC_ = XR_NULL_HANDLE;
    std::vector<XrSwapchainImageVulkanKHR> menuImages_;
    bool menuVisible_ = true; // Starts open as "Dive In" + Audio/Update launcher!
    bool menuAnchored_ = false;
    XrPosef menuPose_{{0, 0, 0, 1}, {0, 0, -1.75f}};
    std::mutex menuMutex_;
    std::vector<uint8_t> pendingMenuRgba_;
    bool menuDirty_ = false;
    bool menuHasImage_ = false;

    // Input Actions
    XrActionSet actionSet_ = XR_NULL_HANDLE;
    XrAction actMove_ = XR_NULL_HANDLE;
    XrAction actTurnElev_ = XR_NULL_HANDLE;
    XrAction actBoost_ = XR_NULL_HANDLE;
    XrAction actTrigger_ = XR_NULL_HANDLE;
    XrAction actMenuToggle_ = XR_NULL_HANDLE;
    XrAction actNextView_ = XR_NULL_HANDLE;
    XrAction actToggleTour_ = XR_NULL_HANDLE;
    XrAction actAimPose_ = XR_NULL_HANDLE;
    XrPath handLeft_ = XR_NULL_PATH;
    XrPath handRight_ = XR_NULL_PATH;

    // Navigation & simulation state
    float camX_ = 10.0f, camY_ = -41.0f, camZ_ = 7.0f;
    float velX_ = 0.0f, velY_ = 0.0f, velZ_ = 0.0f;
    float rigYaw_ = 0.0f;
    float headYawLast_ = 0.0f;
    float worldTime_ = 0.0f;
    float tourTime_ = 0.0f;
    bool tourActive_ = false;
    bool smoothTurn_ = false;
    bool showStats_ = false;
    int qualityLevel_ = 1;
    int curViewpoint_ = 0;
    bool snapLatch_ = false;
    bool triggerLatch_ = false;
    bool menuLatch_ = false;
    bool viewLatch_ = false;
    bool tourLatch_ = false;
    int64_t lastFrameNs_ = 0;
    float fpsSmooth_ = 72.0f;
    float telemetryAccum_ = 0.0f;

    // Latest head pose (local space) for menu anchoring & laser raycast
    XrPosef lastHeadPose_{{0, 0, 0, 1}, {0, 0, 0}};
    XrPosef lastAimPose_{{0, 0, 0, 1}, {0, 0, 0}};
    bool lastAimValid_ = false;

    VulkanRenderer renderer_;
    audio::SpatialAtmosEngine audioEngine_{48000};
    audio::OboeAudioOutput oboe_{audioEngine_};
};

} // namespace abyssal
