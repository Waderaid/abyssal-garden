#include "xr_engine.h"
#include <android/log.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <sstream>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AbyssalXR", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AbyssalXR", __VA_ARGS__)

namespace abyssal {

namespace {

Quat xrToQuat(const XrQuaternionf& q) { return {q.x, q.y, q.z, q.w}; }

Vec3 rotateByQuat(const Quat& q, const Vec3& v) {
    float tx = 2.0f * (q.y * v.z - q.z * v.y);
    float ty = 2.0f * (q.z * v.x - q.x * v.z);
    float tz = 2.0f * (q.x * v.y - q.y * v.x);
    return {
        v.x + q.w * tx + (q.y * tz - q.z * ty),
        v.y + q.w * ty + (q.z * tx - q.x * tz),
        v.z + q.w * tz + (q.x * ty - q.y * tx),
    };
}

Quat quatMul(const Quat& a, const Quat& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    };
}

Quat quatFromYaw(float yawRad) {
    float h = yawRad * 0.5f;
    return {0.0f, std::sin(h), 0.0f, std::cos(h)};
}

std::vector<std::string> splitExts(const char* str) {
    std::vector<std::string> out;
    if (!str) return out;
    std::istringstream iss(str);
    std::string tok;
    while (iss >> tok) out.push_back(tok);
    return out;
}

} // namespace

XrEngine::XrEngine(android_app* app) : app_(app) {}

XrEngine::~XrEngine() {
    shutdown();
}

bool XrEngine::init() {
    PFN_xrInitializeLoaderKHR initLoader = nullptr;
    xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", reinterpret_cast<PFN_xrVoidFunction*>(&initLoader));
    if (!initLoader) {
        LOGE("xrInitializeLoaderKHR missing");
        return false;
    }
    XrLoaderInitInfoAndroidKHR loaderInfo{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
    loaderInfo.applicationVM = app_->activity->vm;
    loaderInfo.applicationContext = app_->activity->clazz;
    if (XR_FAILED(initLoader(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loaderInfo)))) {
        LOGE("xrInitializeLoaderKHR failed");
        return false;
    }

    if (!createXrInstance()) return false;
    if (!createVulkanForXr()) return false;
    if (!createXrSession()) return false;
    if (!createSwapchains()) return false;
    if (!createActions()) return false;

    if (!renderer_.init(vkInstance_, vkPhys_, vkDevice_, vkQueueFamily_, vkQueue_,
                        app_->activity->assetManager, swapFormat_, qualityLevel_)) {
        LOGE("VulkanRenderer::init failed");
        return false;
    }

    oboe_.start();
    LOGI("Abyssal Garden Quest 3 OpenXR engine ready!");
    return true;
}

bool XrEngine::createXrInstance() {
    std::vector<const char*> exts = {
        XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,
        XR_KHR_VULKAN_ENABLE_EXTENSION_NAME,
    };
    XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    androidInfo.applicationVM = app_->activity->vm;
    androidInfo.applicationActivity = app_->activity->clazz;

    XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};
    ci.next = &androidInfo;
    ci.enabledExtensionCount = static_cast<uint32_t>(exts.size());
    ci.enabledExtensionNames = exts.data();
    std::strncpy(ci.applicationInfo.applicationName, "Abyssal Garden VR", XR_MAX_APPLICATION_NAME_SIZE);
    ci.applicationInfo.applicationVersion = 1;
    std::strncpy(ci.applicationInfo.engineName, "AbyssalVulkan", XR_MAX_ENGINE_NAME_SIZE);
    ci.applicationInfo.engineVersion = 1;
    ci.applicationInfo.apiVersion = XR_API_VERSION_1_0;

    if (XR_FAILED(xrCreateInstance(&ci, &xrInstance_))) {
        LOGE("xrCreateInstance failed");
        return false;
    }
    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO};
    sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (XR_FAILED(xrGetSystem(xrInstance_, &sgi, &xrSystem_))) {
        LOGE("xrGetSystem failed");
        return false;
    }
    return true;
}

bool XrEngine::createVulkanForXr() {
    PFN_xrGetVulkanGraphicsRequirementsKHR getReqs = nullptr;
    PFN_xrGetVulkanInstanceExtensionsKHR getInstExts = nullptr;
    PFN_xrGetVulkanDeviceExtensionsKHR getDevExts = nullptr;
    PFN_xrGetVulkanGraphicsDeviceKHR getPhys = nullptr;
    xrGetInstanceProcAddr(xrInstance_, "xrGetVulkanGraphicsRequirementsKHR", reinterpret_cast<PFN_xrVoidFunction*>(&getReqs));
    xrGetInstanceProcAddr(xrInstance_, "xrGetVulkanInstanceExtensionsKHR", reinterpret_cast<PFN_xrVoidFunction*>(&getInstExts));
    xrGetInstanceProcAddr(xrInstance_, "xrGetVulkanDeviceExtensionsKHR", reinterpret_cast<PFN_xrVoidFunction*>(&getDevExts));
    xrGetInstanceProcAddr(xrInstance_, "xrGetVulkanGraphicsDeviceKHR", reinterpret_cast<PFN_xrVoidFunction*>(&getPhys));

    XrGraphicsRequirementsVulkanKHR reqs{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    getReqs(xrInstance_, xrSystem_, &reqs);

    uint32_t instExtLen = 0;
    getInstExts(xrInstance_, xrSystem_, 0, &instExtLen, nullptr);
    std::vector<char> instExtBuf(instExtLen);
    getInstExts(xrInstance_, xrSystem_, instExtLen, &instExtLen, instExtBuf.data());
    auto instExtStrs = splitExts(instExtBuf.data());
    std::vector<const char*> instExts;
    for (auto& s : instExtStrs) instExts.push_back(s.c_str());

    VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    ai.pApplicationName = "AbyssalGardenVR";
    ai.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &ai;
    ici.enabledExtensionCount = static_cast<uint32_t>(instExts.size());
    ici.ppEnabledExtensionNames = instExts.data();
    if (vkCreateInstance(&ici, nullptr, &vkInstance_) != VK_SUCCESS) {
        LOGE("vkCreateInstance failed");
        return false;
    }

    if (XR_FAILED(getPhys(xrInstance_, xrSystem_, vkInstance_, &vkPhys_))) {
        LOGE("xrGetVulkanGraphicsDeviceKHR failed");
        return false;
    }

    uint32_t qCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(vkPhys_, &qCount, nullptr);
    std::vector<VkQueueFamilyProperties> qProps(qCount);
    vkGetPhysicalDeviceQueueFamilyProperties(vkPhys_, &qCount, qProps.data());
    vkQueueFamily_ = 0;
    for (uint32_t i = 0; i < qCount; ++i) {
        if ((qProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qProps[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
            vkQueueFamily_ = i;
            break;
        }
    }

    uint32_t devExtLen = 0;
    getDevExts(xrInstance_, xrSystem_, 0, &devExtLen, nullptr);
    std::vector<char> devExtBuf(devExtLen);
    getDevExts(xrInstance_, xrSystem_, devExtLen, &devExtLen, devExtBuf.data());
    auto devExtStrs = splitExts(devExtBuf.data());
    std::vector<const char*> devExts;
    for (auto& s : devExtStrs) devExts.push_back(s.c_str());

    float qPrio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = vkQueueFamily_;
    qci.queueCount = 1;
    qci.pQueuePriorities = &qPrio;

    VkPhysicalDeviceFeatures feats{};
    VkPhysicalDeviceFeatures avail{};
    vkGetPhysicalDeviceFeatures(vkPhys_, &avail);
    if (avail.samplerAnisotropy) feats.samplerAnisotropy = VK_TRUE;
    if (avail.wideLines) feats.wideLines = VK_TRUE;

    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = static_cast<uint32_t>(devExts.size());
    dci.ppEnabledExtensionNames = devExts.data();
    dci.pEnabledFeatures = &feats;
    if (vkCreateDevice(vkPhys_, &dci, nullptr, &vkDevice_) != VK_SUCCESS) {
        LOGE("vkCreateDevice failed");
        return false;
    }
    vkGetDeviceQueue(vkDevice_, vkQueueFamily_, 0, &vkQueue_);

    VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpci.queueFamilyIndex = vkQueueFamily_;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    vkCreateCommandPool(vkDevice_, &cpci, nullptr, &frameCmdPool_);
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbai.commandPool = frameCmdPool_; cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cbai.commandBufferCount = 1;
    vkAllocateCommandBuffers(vkDevice_, &cbai, &frameCmd_);
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    vkCreateFence(vkDevice_, &fci, nullptr, &frameFence_);
    return true;
}

bool XrEngine::createXrSession() {
    XrGraphicsBindingVulkanKHR bind{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    bind.instance = vkInstance_;
    bind.physicalDevice = vkPhys_;
    bind.device = vkDevice_;
    bind.queueFamilyIndex = vkQueueFamily_;
    bind.queueIndex = 0;

    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO};
    sci.next = &bind;
    sci.systemId = xrSystem_;
    if (XR_FAILED(xrCreateSession(xrInstance_, &sci, &xrSession_))) {
        LOGE("xrCreateSession failed");
        return false;
    }

    XrReferenceSpaceCreateInfo rsi{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    rsi.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
    rsi.poseInReferenceSpace = {{0, 0, 0, 1}, {0, 0, 0}};
    xrCreateReferenceSpace(xrSession_, &rsi, &localSpace_);

    rsi.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    xrCreateReferenceSpace(xrSession_, &rsi, &viewSpace_);
    return true;
}

bool XrEngine::createSwapchains() {
    uint32_t viewCount = 0;
    xrEnumerateViewConfigurationViews(xrInstance_, xrSystem_, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 0, &viewCount, nullptr);
    viewConfigs_.resize(viewCount, {XR_TYPE_VIEW_CONFIGURATION_VIEW});
    xrEnumerateViewConfigurationViews(xrInstance_, xrSystem_, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, viewCount, &viewCount, viewConfigs_.data());

    uint32_t fmtCount = 0;
    xrEnumerateSwapchainFormats(xrSession_, 0, &fmtCount, nullptr);
    std::vector<int64_t> fmts(fmtCount);
    xrEnumerateSwapchainFormats(xrSession_, fmtCount, &fmtCount, fmts.data());
    swapFormat_ = static_cast<VkFormat>(fmts[0]);
    for (int64_t f : fmts) {
        if (f == VK_FORMAT_R8G8B8A8_SRGB) { swapFormat_ = VK_FORMAT_R8G8B8A8_SRGB; break; }
    }
    LOGI("Selected OpenXR swapchain format: %d", static_cast<int>(swapFormat_));

    // Scale render resolution slightly (0.85x) for rock-solid Quest 3 frame pacing with rich ray/bloom shaders
    for (int e = 0; e < 2; ++e) {
        auto& vc = viewConfigs_[e];
        uint32_t w = std::max(512u, (static_cast<uint32_t>(vc.recommendedImageRectWidth * 0.85f)) & ~1u);
        uint32_t h = std::max(512u, (static_cast<uint32_t>(vc.recommendedImageRectHeight * 0.85f)) & ~1u);
        XrSwapchainCreateInfo sci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sci.format = swapFormat_;
        sci.sampleCount = 1;
        sci.width = w; sci.height = h;
        sci.faceCount = 1; sci.arraySize = 1; sci.mipCount = 1;
        if (XR_FAILED(xrCreateSwapchain(xrSession_, &sci, &eyeSC_[e].handle))) {
            LOGE("Failed to create eye swapchain %d", e);
            return false;
        }
        eyeSC_[e].width = w; eyeSC_[e].height = h;

        uint32_t imgCount = 0;
        xrEnumerateSwapchainImages(eyeSC_[e].handle, 0, &imgCount, nullptr);
        eyeSC_[e].images.resize(imgCount, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        xrEnumerateSwapchainImages(eyeSC_[e].handle, imgCount, &imgCount,
                                   reinterpret_cast<XrSwapchainImageBaseHeader*>(eyeSC_[e].images.data()));
        eyeSC_[e].views.resize(imgCount);
        for (uint32_t i = 0; i < imgCount; ++i) {
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image = eyeSC_[e].images[i].image;
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.format = swapFormat_;
            vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCreateImageView(vkDevice_, &vi, nullptr, &eyeSC_[e].views[i]);
        }
    }

    // Floating 3D VR Menu Quad Layer swapchain (1024x768; Android Canvas outputs sRGB-encoded pixels)
    {
        VkFormat menuFormat = swapFormat_;
        for (int64_t f : fmts) {
            if (f == VK_FORMAT_R8G8B8A8_SRGB) { menuFormat = VK_FORMAT_R8G8B8A8_SRGB; break; }
            if (f == VK_FORMAT_R8G8B8A8_UNORM) { menuFormat = VK_FORMAT_R8G8B8A8_UNORM; }
        }
        XrSwapchainCreateInfo sci{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sci.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
        sci.format = menuFormat;
        sci.sampleCount = 1;
        sci.width = kMenuW; sci.height = kMenuH;
        sci.faceCount = 1; sci.arraySize = 1; sci.mipCount = 1;
        if (XR_SUCCEEDED(xrCreateSwapchain(xrSession_, &sci, &menuSC_))) {
            uint32_t cnt = 0;
            xrEnumerateSwapchainImages(menuSC_, 0, &cnt, nullptr);
            menuImages_.resize(cnt, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
            xrEnumerateSwapchainImages(menuSC_, cnt, &cnt,
                                       reinterpret_cast<XrSwapchainImageBaseHeader*>(menuImages_.data()));
        }
    }
    return true;
}

bool XrEngine::createActions() {
    XrActionSetCreateInfo asci{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strncpy(asci.actionSetName, "abyssal_controls", XR_MAX_ACTION_SET_NAME_SIZE);
    std::strncpy(asci.localizedActionSetName, "Abyssal Garden Controls", XR_MAX_LOCALIZED_ACTION_SET_NAME_SIZE);
    xrCreateActionSet(xrInstance_, &asci, &actionSet_);

    xrStringToPath(xrInstance_, "/user/hand/left", &handLeft_);
    xrStringToPath(xrInstance_, "/user/hand/right", &handRight_);
    XrPath bothHands[2] = {handLeft_, handRight_};

    auto mkAct = [&](const char* name, const char* loc, XrActionType type, XrAction& out, uint32_t nSub = 0, const XrPath* subs = nullptr) {
        XrActionCreateInfo aci{XR_TYPE_ACTION_CREATE_INFO};
        aci.actionType = type;
        std::strncpy(aci.actionName, name, XR_MAX_ACTION_NAME_SIZE);
        std::strncpy(aci.localizedActionName, loc, XR_MAX_LOCALIZED_ACTION_NAME_SIZE);
        aci.countSubactionPaths = nSub;
        aci.subactionPaths = subs;
        xrCreateAction(actionSet_, &aci, &out);
    };

    mkAct("move", "Swim Move", XR_ACTION_TYPE_VECTOR2F_INPUT, actMove_, 1, &handLeft_);
    mkAct("turn_elev", "Turn / Elevate", XR_ACTION_TYPE_VECTOR2F_INPUT, actTurnElev_, 1, &handRight_);
    mkAct("boost", "Swim Boost", XR_ACTION_TYPE_FLOAT_INPUT, actBoost_, 2, bothHands);
    mkAct("trigger", "Menu Click", XR_ACTION_TYPE_BOOLEAN_INPUT, actTrigger_, 1, &handRight_);
    mkAct("menu_toggle", "Toggle Menu", XR_ACTION_TYPE_BOOLEAN_INPUT, actMenuToggle_, 1, &handLeft_);
    mkAct("next_view", "Next Viewpoint", XR_ACTION_TYPE_BOOLEAN_INPUT, actNextView_, 1, &handRight_);
    mkAct("toggle_tour", "Toggle Tour", XR_ACTION_TYPE_BOOLEAN_INPUT, actToggleTour_, 1, &handRight_);
    mkAct("aim_pose", "Aim Pose", XR_ACTION_TYPE_POSE_INPUT, actAimPose_, 1, &handRight_);

    auto path = [&](const char* s) { XrPath p = XR_NULL_PATH; xrStringToPath(xrInstance_, s, &p); return p; };
    std::vector<XrActionSuggestedBinding> binds = {
        {actMove_, path("/user/hand/left/input/thumbstick")},
        {actTurnElev_, path("/user/hand/right/input/thumbstick")},
        {actBoost_, path("/user/hand/left/input/trigger/value")},
        {actBoost_, path("/user/hand/right/input/trigger/value")},
        {actTrigger_, path("/user/hand/right/input/trigger/value")},
        {actMenuToggle_, path("/user/hand/left/input/x/click")},
        {actMenuToggle_, path("/user/hand/left/input/menu/click")},
        {actNextView_, path("/user/hand/right/input/a/click")},
        {actToggleTour_, path("/user/hand/right/input/b/click")},
        {actAimPose_, path("/user/hand/right/input/aim/pose")},
    };
    XrInteractionProfileSuggestedBinding sug{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    sug.interactionProfile = path("/interaction_profiles/oculus/touch_controller");
    sug.countSuggestedBindings = static_cast<uint32_t>(binds.size());
    sug.suggestedBindings = binds.data();
    xrSuggestInteractionProfileBindings(xrInstance_, &sug);

    XrActionSpaceCreateInfo asci2{XR_TYPE_ACTION_SPACE_CREATE_INFO};
    asci2.action = actAimPose_;
    asci2.subactionPath = handRight_;
    asci2.poseInActionSpace = {{0, 0, 0, 1}, {0, 0, 0}};
    xrCreateActionSpace(xrSession_, &asci2, &aimSpace_);

    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &actionSet_;
    xrAttachSessionActionSets(xrSession_, &attach);
    return true;
}

void XrEngine::pollXrEvents() {
    XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(xrInstance_, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto* sc = reinterpret_cast<XrEventDataSessionStateChanged*>(&ev);
            sessionState_ = sc->state;
            if (sessionState_ == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO};
                bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                if (XR_SUCCEEDED(xrBeginSession(xrSession_, &bi))) {
                    sessionRunning_ = true;
                    LOGI("OpenXR session begun");
                }
            } else if (sessionState_ == XR_SESSION_STATE_STOPPING) {
                xrEndSession(xrSession_);
                sessionRunning_ = false;
            } else if (sessionState_ == XR_SESSION_STATE_EXITING || sessionState_ == XR_SESSION_STATE_LOSS_PENDING) {
                exitRequested_ = true;
                sessionRunning_ = false;
            }
        }
        ev = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}

void XrEngine::updateMenuPlacement() {
    if (menuAnchored_) return;
    Quat rigQ = quatFromYaw(rigYaw_);
    Vec3 headFwdLocal = rotateByQuat(xrToQuat(lastHeadPose_.orientation), {0, 0, -1});
    float hLen = std::hypot(headFwdLocal.x, headFwdLocal.z);
    if (hLen < 1e-4f) { headFwdLocal.x = 0; headFwdLocal.z = -1; }
    else { headFwdLocal.x /= hLen; headFwdLocal.z /= hLen; }
    float yaw = std::atan2(-headFwdLocal.x, -headFwdLocal.z);
    Quat faceQ = quatFromYaw(yaw);
    menuPose_.orientation = {faceQ.x, faceQ.y, faceQ.z, faceQ.w};
    menuPose_.position = {
        lastHeadPose_.position.x + headFwdLocal.x * 1.75f,
        lastHeadPose_.position.y - 0.05f,
        lastHeadPose_.position.z + headFwdLocal.z * 1.75f,
    };
    (void)rigQ;
    menuAnchored_ = true;
}

void XrEngine::updateRaycast(bool& hit, Vec3& start, Vec3& end, float& hitU, float& hitV) {
    hit = false;
    if (!menuVisible_ || !lastAimValid_) return;
    Vec3 ro{lastAimPose_.position.x, lastAimPose_.position.y, lastAimPose_.position.z};
    Quat rq = xrToQuat(lastAimPose_.orientation);
    Vec3 rd = rotateByQuat(rq, {0, 0, -1});
    start = ro;
    end = {ro.x + rd.x * 2.5f, ro.y + rd.y * 2.5f, ro.z + rd.z * 2.5f};

    Vec3 pc{menuPose_.position.x, menuPose_.position.y, menuPose_.position.z};
    Quat pq = xrToQuat(menuPose_.orientation);
    Vec3 pn = rotateByQuat(pq, {0, 0, 1});
    Vec3 pr = rotateByQuat(pq, {1, 0, 0});
    Vec3 pu = rotateByQuat(pq, {0, 1, 0});

    float denom = rd.x * pn.x + rd.y * pn.y + rd.z * pn.z;
    if (std::fabs(denom) < 1e-4f) return;
    float t = ((pc.x - ro.x) * pn.x + (pc.y - ro.y) * pn.y + (pc.z - ro.z) * pn.z) / denom;
    if (t <= 0.05f || t > 6.0f) return;
    Vec3 p{ro.x + rd.x * t, ro.y + rd.y * t, ro.z + rd.z * t};
    Vec3 d{p.x - pc.x, p.y - pc.y, p.z - pc.z};
    float lx = d.x * pr.x + d.y * pr.y + d.z * pr.z;
    float ly = d.x * pu.x + d.y * pu.y + d.z * pu.z;
    if (std::fabs(lx) <= kMenuPhysW * 0.5f && std::fabs(ly) <= kMenuPhysH * 0.5f) {
        hit = true;
        end = p;
        hitU = lx / kMenuPhysW + 0.5f;
        hitV = 0.5f - ly / kMenuPhysH; // top = 0, bottom = 1
    }
}

void XrEngine::pollInput(float dt) {
    if (!sessionRunning_) return;
    XrActiveActionSet active{actionSet_, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1; sync.activeActionSets = &active;
    xrSyncActions(xrSession_, &sync);

    auto readBool = [&](XrAction a, XrPath sub = XR_NULL_PATH) -> bool {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO}; gi.action = a; gi.subactionPath = sub;
        XrActionStateBoolean st{XR_TYPE_ACTION_STATE_BOOLEAN};
        xrGetActionStateBoolean(xrSession_, &gi, &st);
        return st.isActive && st.currentState;
    };
    auto readFloat = [&](XrAction a, XrPath sub = XR_NULL_PATH) -> float {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO}; gi.action = a; gi.subactionPath = sub;
        XrActionStateFloat st{XR_TYPE_ACTION_STATE_FLOAT};
        xrGetActionStateFloat(xrSession_, &gi, &st);
        return st.isActive ? st.currentState : 0.0f;
    };
    auto readVec2 = [&](XrAction a, XrPath sub) -> XrVector2f {
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO}; gi.action = a; gi.subactionPath = sub;
        XrActionStateVector2f st{XR_TYPE_ACTION_STATE_VECTOR2F};
        xrGetActionStateVector2f(xrSession_, &gi, &st);
        return st.isActive ? st.currentState : XrVector2f{0, 0};
    };

    bool menuBtn = readBool(actMenuToggle_, handLeft_);
    if (menuBtn && !menuLatch_) {
        menuVisible_ = !menuVisible_;
        if (menuVisible_) menuAnchored_ = false;
    }
    menuLatch_ = menuBtn;

    bool nextViewBtn = readBool(actNextView_, handRight_);
    if (nextViewBtn && !viewLatch_ && renderer_.isSceneReady()) {
        jumpToViewpoint((curViewpoint_ + 1) % 6);
    }
    viewLatch_ = nextViewBtn;

    bool tourBtn = readBool(actToggleTour_, handRight_);
    if (tourBtn && !tourLatch_ && renderer_.isSceneReady()) {
        tourActive_ = !tourActive_;
    }
    tourLatch_ = tourBtn;

    // Menu pointer click edge detection
    bool trigBtn = (readFloat(actBoost_, handRight_) > 0.6f) || readBool(actTrigger_, handRight_);
    bool hit = false; Vec3 lStart{}, lEnd{}; float hu = 0, hv = 0;
    updateRaycast(hit, lStart, lEnd, hu, hv);
    if (hit && menuCb_.onPointerMove) menuCb_.onPointerMove(hu, hv);
    if (hit && trigBtn && !triggerLatch_ && menuCb_.onPointerClick) menuCb_.onPointerClick(hu, hv);
    triggerLatch_ = trigBtn;

    if (!renderer_.isSceneReady()) return;

    // Swim locomotion (paused while guided tour runs)
    if (tourActive_) {
        tourTime_ += dt;
        if (tourTime_ > 60.0f) tourTime_ -= 60.0f;
        Pose6 p = evalFlyTour(tourTime_, renderer_.world().flyData, renderer_.world().flyLUT);
        velX_ = (p.x - camX_) / std::max(dt, 1e-3f);
        velY_ = (p.y - camY_) / std::max(dt, 1e-3f);
        velZ_ = (p.z - camZ_) / std::max(dt, 1e-3f);
        camX_ = p.x; camY_ = p.y; camZ_ = p.z;
        rigYaw_ = std::atan2(p.x - p.tx, p.z - p.tz);
        return;
    }

    XrVector2f mv = readVec2(actMove_, handLeft_);
    XrVector2f te = readVec2(actTurnElev_, handRight_);
    if (std::fabs(mv.x) < 0.12f) mv.x = 0.0f;
    if (std::fabs(mv.y) < 0.12f) mv.y = 0.0f;
    if (std::fabs(te.x) < 0.12f) te.x = 0.0f;
    if (std::fabs(te.y) < 0.12f) te.y = 0.0f;

    if (smoothTurn_) {
        rigYaw_ -= te.x * 1.4f * dt;
    } else {
        if (std::fabs(te.x) > 0.65f && !snapLatch_) {
            rigYaw_ += (te.x > 0.0f ? -1.0f : 1.0f) * (30.0f * kPi / 180.0f);
            snapLatch_ = true;
        } else if (std::fabs(te.x) < 0.35f) {
            snapLatch_ = false;
        }
    }

    bool boosting = !menuVisible_ && (readFloat(actBoost_, handLeft_) > 0.35f || readFloat(actBoost_, handRight_) > 0.35f);
    float sp = boosting ? 26.0f : 7.0f;
    Quat rigQ = quatFromYaw(rigYaw_);
    Quat worldHeadQ = quatMul(rigQ, xrToQuat(lastHeadPose_.orientation));
    Vec3 fwd = rotateByQuat(worldHeadQ, {0, 0, -1});
    Vec3 right = rotateByQuat(worldHeadQ, {1, 0, 0});
    right.y = 0.0f;
    float rl = std::hypot(right.x, right.z);
    if (rl > 1e-4f) { right.x /= rl; right.z /= rl; }

    float tx = (fwd.x * mv.y + right.x * mv.x) * sp;
    float ty = (fwd.y * mv.y + te.y) * sp;
    float tz = (fwd.z * mv.y + right.z * mv.x) * sp;
    float k = 1.0f - std::exp(-dt * 4.5f);
    velX_ += (tx - velX_) * k;
    velY_ += (ty - velY_) * k;
    velZ_ += (tz - velZ_) * k;

    float nx = camX_ + velX_ * dt;
    float ny = camY_ + velY_ * dt;
    float nz = camZ_ + velZ_ * dt;
    float rad = std::hypot(nx, nz);
    if (rad > 150.0f) { nx *= 150.0f / rad; nz *= 150.0f / rad; }
    ny = clampf(ny, -52.0f, -1.2f);
    renderer_.world().collision.collide(camX_, camY_, camZ_, velX_, velY_, velZ_, nx - camX_, ny - camY_, nz - camZ_, 0.5f);
}

void XrEngine::jumpToViewpoint(int index) {
    if (!renderer_.isSceneReady()) return;
    curViewpoint_ = clampi(index, 0, 5);
    tourActive_ = false;
    const auto& p = renderer_.world().poses[curViewpoint_];
    camX_ = p.x; camY_ = p.y; camZ_ = p.z;
    velX_ = velY_ = velZ_ = 0.0f;
    rigYaw_ = std::atan2(p.x - p.tx, p.z - p.tz);
}

void XrEngine::setTourActive(bool active) {
    tourActive_ = active;
    if (active) tourTime_ = 0.0f;
}

void XrEngine::setMenuVisible(bool visible) {
    menuVisible_ = visible;
    if (visible) menuAnchored_ = false;
}

void XrEngine::setQualityLevel(int level) {
    qualityLevel_ = clampi(level, 0, 2);
    renderer_.setDetScale(qualityLevel_ == 2 ? 0.65f : (qualityLevel_ == 1 ? 0.85f : 1.0f));
}

void XrEngine::setAudioMode(int mode) {
    audioEngine_.setMode(static_cast<audio::AudioMode>(clampi(mode, 0, 2)));
}

void XrEngine::uploadMenuRgba(const uint8_t* rgba, int w, int h) {
    if (!rgba || w != static_cast<int>(kMenuW) || h != static_cast<int>(kMenuH)) return;
    std::lock_guard<std::mutex> lock(menuMutex_);
    pendingMenuRgba_.assign(rgba, rgba + static_cast<size_t>(w) * h * 4);
    menuDirty_ = true;
}

void XrEngine::uploadPendingMenuQuad() {
    if (!menuSC_) return;
    std::vector<uint8_t> pixels;
    {
        std::lock_guard<std::mutex> lock(menuMutex_);
        if (!menuDirty_ || pendingMenuRgba_.empty()) return;
        pixels.swap(pendingMenuRgba_);
        menuDirty_ = false;
    }
    uint32_t imgIdx = 0;
    XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    if (XR_FAILED(xrAcquireSwapchainImage(menuSC_, &ai, &imgIdx))) return;
    XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wi.timeout = XR_INFINITE_DURATION;
    xrWaitSwapchainImage(menuSC_, &wi);
    renderer_.uploadRgbaToImage(menuImages_[imgIdx].image, kMenuW, kMenuH, pixels.data());
    XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    xrReleaseSwapchainImage(menuSC_, &ri);
    menuHasImage_ = true;
}

void XrEngine::runFrame() {
    pollXrEvents();
    if (!sessionRunning_) return;

    XrFrameWaitInfo fwi{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState fs{XR_TYPE_FRAME_STATE};
    if (XR_FAILED(xrWaitFrame(xrSession_, &fwi, &fs))) return;

    XrFrameBeginInfo fbi{XR_TYPE_FRAME_BEGIN_INFO};
    if (XR_FAILED(xrBeginFrame(xrSession_, &fbi))) return;

    float dt = 1.0f / 72.0f;
    if (lastFrameNs_ != 0 && fs.predictedDisplayTime > lastFrameNs_) {
        dt = clampf(static_cast<float>(fs.predictedDisplayTime - lastFrameNs_) / 1e9f, 0.001f, 0.1f);
        fpsSmooth_ += 0.05f * ((1.0f / dt) - fpsSmooth_);
    }
    lastFrameNs_ = fs.predictedDisplayTime;
    worldTime_ += dt;

    // Locate head & right controller aim poses
    XrSpaceLocation headLoc{XR_TYPE_SPACE_LOCATION};
    if (XR_SUCCEEDED(xrLocateSpace(viewSpace_, localSpace_, fs.predictedDisplayTime, &headLoc)) &&
        (headLoc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT)) {
        lastHeadPose_ = headLoc.pose;
    }
    XrSpaceLocation aimLoc{XR_TYPE_SPACE_LOCATION};
    if (XR_SUCCEEDED(xrLocateSpace(aimSpace_, localSpace_, fs.predictedDisplayTime, &aimLoc)) &&
        (aimLoc.locationFlags & XR_SPACE_LOCATION_ORIENTATION_VALID_BIT) &&
        (aimLoc.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
        lastAimPose_ = aimLoc.pose;
        lastAimValid_ = true;
    } else {
        lastAimValid_ = false;
    }

    uploadPendingMenuQuad();

    // After first splash frame is rendered, build procedural world once
    if (!sceneBuildStarted_ && ++warmupFrames_ > 2) {
        sceneBuildStarted_ = true;
        auto prog = [this](float p, const char* label) {
            if (menuCb_.onLoadingProgress) menuCb_.onLoadingProgress(p, label);
        };
        if (renderer_.buildScene(prog)) {
            audioEngine_.setLandmarks(renderer_.world().vents, renderer_.world().mantaDefs, renderer_.world().gardens);
            jumpToViewpoint(0);
            if (menuCb_.onLoadingProgress) menuCb_.onLoadingProgress(1.0f, "Ready — Dive In");
        }
    }

    pollInput(dt);
    updateMenuPlacement();

    // Update live 6DoF Spatial Atmos audio listener pose & environment telemetry
    Quat rigQ = quatFromYaw(rigYaw_);
    Quat worldHeadQ = quatMul(rigQ, xrToQuat(lastHeadPose_.orientation));
    float zx = camX_ - kPurpleCenter[0], zz = camZ_ - kPurpleCenter[1];
    float zt = clampf((44.0f - std::hypot(zx, zz)) / 18.0f, 0.0f, 1.0f);
    float purpleZone = zt * zt * (3.0f - 2.0f * zt);
    audio::ListenerState lst{};
    lst.posX = camX_; lst.posY = camY_; lst.posZ = camZ_;
    lst.qx = worldHeadQ.x; lst.qy = worldHeadQ.y; lst.qz = worldHeadQ.z; lst.qw = worldHeadQ.w;
    lst.velX = velX_; lst.velY = velY_; lst.velZ = velZ_;
    lst.worldTime = worldTime_; lst.purpleZone = purpleZone;
    audioEngine_.updateListener(lst);

    telemetryAccum_ += dt;
    if (telemetryAccum_ > 0.25f && menuCb_.onTelemetry) {
        float speed = std::sqrt(velX_ * velX_ + velY_ * velY_ + velZ_ * velZ_);
        menuCb_.onTelemetry(-camY_, speed, fpsSmooth_, purpleZone > 0.45f ? 1 : 0, curViewpoint_, tourActive_);
        telemetryAccum_ = 0.0f;
    }

    std::vector<XrCompositionLayerBaseHeader*> layers;
    XrCompositionLayerProjection projLayer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    std::array<XrCompositionLayerProjectionView, 2> projViews{};
    std::array<XrView, 2> views{{{XR_TYPE_VIEW}, {XR_TYPE_VIEW}}};
    XrViewState vs{XR_TYPE_VIEW_STATE};
    uint32_t viewCount = 2;
    XrViewLocateInfo vli{XR_TYPE_VIEW_LOCATE_INFO};
    vli.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    vli.displayTime = fs.predictedDisplayTime;
    vli.space = localSpace_;

    bool canRenderProj = fs.shouldRender && renderer_.isSceneReady() &&
                         XR_SUCCEEDED(xrLocateViews(xrSession_, &vli, &vs, 2, &viewCount, views.data())) &&
                         viewCount == 2;

    if (canRenderProj) {
        vkWaitForFences(vkDevice_, 1, &frameFence_, VK_TRUE, UINT64_MAX);
        vkResetFences(vkDevice_, 1, &frameFence_);
        vkResetCommandBuffer(frameCmd_, 0);
        VkCommandBufferBeginInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(frameCmd_, &cbi);

        renderer_.renderWater(frameCmd_, worldTime_);

        bool hit = false; Vec3 lStart{}, lEnd{}; float hu = 0, hv = 0;
        updateRaycast(hit, lStart, lEnd, hu, hv);
        Vec3 lStartW = rotateByQuat(rigQ, lStart); lStartW.x += camX_; lStartW.y += camY_; lStartW.z += camZ_;
        Vec3 lEndW = rotateByQuat(rigQ, lEnd); lEndW.x += camX_; lEndW.y += camY_; lEndW.z += camZ_;
        float ek = clampf((-camY_ - 8.0f) / 26.0f, 0.0f, 1.0f);

        for (int e = 0; e < 2; ++e) {
            uint32_t imgIdx = 0;
            XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            xrAcquireSwapchainImage(eyeSC_[e].handle, &ai, &imgIdx);
            XrSwapchainImageWaitInfo wi{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wi.timeout = XR_INFINITE_DURATION;
            xrWaitSwapchainImage(eyeSC_[e].handle, &wi);

            Quat eyeQ = quatMul(rigQ, xrToQuat(views[e].pose.orientation));
            Vec3 eyeOff = rotateByQuat(rigQ, {views[e].pose.position.x, views[e].pose.position.y, views[e].pose.position.z});

            EyeRenderParams ep{};
            ep.targetImage = eyeSC_[e].images[imgIdx].image;
            ep.targetView = eyeSC_[e].views[imgIdx];
            ep.width = eyeSC_[e].width;
            ep.height = eyeSC_[e].height;
            ep.camPos = {camX_ + eyeOff.x, camY_ + eyeOff.y, camZ_ + eyeOff.z};
            ep.right = rotateByQuat(eyeQ, {1, 0, 0});
            ep.up = rotateByQuat(eyeQ, {0, 1, 0});
            ep.fwd = rotateByQuat(eyeQ, {0, 0, -1});
            ep.tanL = std::tan(views[e].fov.angleLeft);
            ep.tanR = std::tan(views[e].fov.angleRight);
            ep.tanD = std::tan(views[e].fov.angleDown);
            ep.tanU = std::tan(views[e].fov.angleUp);
            ep.time = worldTime_;
            ep.purpleZone = purpleZone;
            ep.expo = 0.62f * (0.6f + 0.4f * ek);
            ep.rays = 0.54f;
            ep.srgbTarget = (swapFormat_ == VK_FORMAT_R8G8B8A8_SRGB);
            ep.drawLaser = menuVisible_ && lastAimValid_;
            ep.laserStart = lStartW;
            ep.laserEnd = lEndW;

            renderer_.renderEye(frameCmd_, e, ep);

            projViews[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
            projViews[e].pose = views[e].pose;
            projViews[e].fov = views[e].fov;
            projViews[e].subImage.swapchain = eyeSC_[e].handle;
            projViews[e].subImage.imageRect = {{0, 0}, {static_cast<int32_t>(eyeSC_[e].width), static_cast<int32_t>(eyeSC_[e].height)}};
        }

        vkEndCommandBuffer(frameCmd_);
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1; si.pCommandBuffers = &frameCmd_;
        vkQueueSubmit(vkQueue_, 1, &si, frameFence_);

        for (int e = 0; e < 2; ++e) {
            XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            xrReleaseSwapchainImage(eyeSC_[e].handle, &ri);
        }

        projLayer.space = localSpace_;
        projLayer.viewCount = 2;
        projLayer.views = projViews.data();
        layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&projLayer));
    }

    XrCompositionLayerQuad quadLayer{XR_TYPE_COMPOSITION_LAYER_QUAD};
    if (menuVisible_ && menuSC_ && menuHasImage_) {
        quadLayer.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        quadLayer.space = localSpace_;
        quadLayer.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        quadLayer.subImage.swapchain = menuSC_;
        quadLayer.subImage.imageRect = {{0, 0}, {static_cast<int32_t>(kMenuW), static_cast<int32_t>(kMenuH)}};
        quadLayer.pose = menuPose_;
        quadLayer.size = {kMenuPhysW, kMenuPhysH};
        layers.push_back(reinterpret_cast<XrCompositionLayerBaseHeader*>(&quadLayer));
    }

    XrFrameEndInfo fei{XR_TYPE_FRAME_END_INFO};
    fei.displayTime = fs.predictedDisplayTime;
    fei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    fei.layerCount = static_cast<uint32_t>(layers.size());
    fei.layers = layers.data();
    xrEndFrame(xrSession_, &fei);
}

void XrEngine::shutdown() {
    oboe_.stop();
    if (vkDevice_) vkDeviceWaitIdle(vkDevice_);
    renderer_.shutdown();
    for (auto& e : eyeSC_) {
        for (auto v : e.views) if (v) vkDestroyImageView(vkDevice_, v, nullptr);
        e.views.clear();
        if (e.handle) { xrDestroySwapchain(e.handle); e.handle = XR_NULL_HANDLE; }
    }
    if (menuSC_) { xrDestroySwapchain(menuSC_); menuSC_ = XR_NULL_HANDLE; }
    if (frameFence_) { vkDestroyFence(vkDevice_, frameFence_, nullptr); frameFence_ = VK_NULL_HANDLE; }
    if (frameCmdPool_) { vkDestroyCommandPool(vkDevice_, frameCmdPool_, nullptr); frameCmdPool_ = VK_NULL_HANDLE; }
    if (aimSpace_) { xrDestroySpace(aimSpace_); aimSpace_ = XR_NULL_HANDLE; }
    if (viewSpace_) { xrDestroySpace(viewSpace_); viewSpace_ = XR_NULL_HANDLE; }
    if (localSpace_) { xrDestroySpace(localSpace_); localSpace_ = XR_NULL_HANDLE; }
    if (actionSet_) { xrDestroyActionSet(actionSet_); actionSet_ = XR_NULL_HANDLE; }
    if (xrSession_) { xrDestroySession(xrSession_); xrSession_ = XR_NULL_HANDLE; }
    if (xrInstance_) { xrDestroyInstance(xrInstance_); xrInstance_ = XR_NULL_HANDLE; }
    if (vkDevice_) { vkDestroyDevice(vkDevice_, nullptr); vkDevice_ = VK_NULL_HANDLE; }
    if (vkInstance_) { vkDestroyInstance(vkInstance_, nullptr); vkInstance_ = VK_NULL_HANDLE; }
}

} // namespace abyssal
