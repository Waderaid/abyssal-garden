#pragma once

#include "abyssal_world.h"
#include <android/asset_manager.h>
#include <vulkan/vulkan.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace abyssal {

struct EyeRenderParams {
    VkImage targetImage = VK_NULL_HANDLE;
    VkImageView targetView = VK_NULL_HANDLE;
    uint32_t width = 0;
    uint32_t height = 0;
    Vec3 camPos{};
    Vec3 right{};
    Vec3 up{};
    Vec3 fwd{};
    float tanL = -1.0f, tanR = 1.0f, tanD = -1.0f, tanU = 1.0f;
    float time = 0.0f;
    float purpleZone = 0.0f;
    float expo = 0.62f;
    float rays = 0.54f;
    float det = 1.0f;
    bool srgbTarget = true;
    // Optional controller pointer laser (drawn when menu is open)
    bool drawLaser = false;
    Vec3 laserStart{};
    Vec3 laserEnd{};
};

struct GpuBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
};

struct GpuImage {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    std::vector<VkImageView> mipViews;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0, height = 0, depth = 1, mips = 1;
};

struct GlobalUBOData {
    float vp[16];
    float sm[16];
    float cam[4];
    float right[4];
    float up[4];
    float fwd[4];
    float sun[4];
    float res[4];
    float mis[4];
    float tanBounds[4];
};
static_assert(sizeof(GlobalUBOData) == 256, "GlobalUBOData must match std140 256 bytes");

class VulkanRenderer {
public:
    bool init(VkInstance instance, VkPhysicalDevice phys, VkDevice device,
              uint32_t queueFamilyIndex, VkQueue queue,
              AAssetManager* assets, VkFormat swapchainFormat, int qualityLevel);
    void shutdown();

    // Runs density.comp on GPU, reads back D, builds procedural world & bakes detail + shadow map.
    // Returns false on fatal Vulkan error.
    bool buildScene(const std::function<void(float, const char*)>& progressCb);

    // Ensure eye intermediate targets match OpenXR eye swapchain resolution
    bool ensureTargets(uint32_t width, uint32_t height);

    // Pre-frame pass: updates animated water caustics + wave-slope mip chain once per frame
    void renderWater(VkCommandBuffer cmd, float time);

    // Renders one stereo eye (scene -> half-res rays -> blur -> bloom -> post into targetView)
    void renderEye(VkCommandBuffer cmd, int eyeIndex, const EyeRenderParams& eye);

    const WorldData& world() const { return world_; }
    WorldData& worldMut() { return world_; }
    bool isSceneReady() const { return sceneReady_; }
    int qualityLevel() const { return qualityLevel_; }
    void setDetScale(float d) { detScale_ = clampf(d, 0.45f, 1.0f); }
    float detScale() const { return detScale_; }

    // Upload RGBA8 bitmap into an existing OpenXR Quad Layer VkImage
    bool uploadRgbaToImage(VkImage dstImage, uint32_t w, uint32_t h, const uint8_t* rgbaBytes);

private:
    uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const;
    bool createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, GpuBuffer& out);
    void destroyBuffer(GpuBuffer& b);
    bool uploadBuffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer& out);
    bool createImage(uint32_t w, uint32_t h, uint32_t d, uint32_t mips, VkFormat fmt,
                     VkImageUsageFlags usage, VkImageAspectFlags aspect, GpuImage& out, bool perMipViews = false);
    void destroyImage(GpuImage& img);
    VkShaderModule loadShader(const char* name);
    VkCommandBuffer beginOneShot();
    void endOneShot(VkCommandBuffer cmd);
    void transitionImage(VkCommandBuffer cmd, VkImage img, VkImageAspectFlags aspect,
                         VkImageLayout oldL, VkImageLayout newL, uint32_t baseMip = 0, uint32_t mipCount = 1);
    void buildSamplersAndLayouts();
    void buildPipelines();
    void rebuildEyeFramebuffers(uint32_t w, uint32_t h);
    void destroyEyeTargets();
    void bakeDetailAndShadows();
    void drawCells(VkCommandBuffer cmd, const EyeRenderParams& eye,
                   const std::vector<uint32_t>& start, const std::vector<float>& lo, const std::vector<float>& hi,
                   float mar, int meshIdx, uint32_t verts, float minD, float maxD);

    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    VkQueue queue_ = VK_NULL_HANDLE;
    AAssetManager* assets_ = nullptr;
    VkFormat swapFormat_ = VK_FORMAT_R8G8B8A8_SRGB;
    int qualityLevel_ = 1; // Medium default on Quest 3
    int shadowRes_ = 2048;
    int waterRes_ = 512;
    int raySteps_ = 20;
    float detScale_ = 1.0f;
    bool sceneReady_ = false;

    VkCommandPool cmdPool_ = VK_NULL_HANDLE;
    VkDescriptorPool descPool_ = VK_NULL_HANDLE;
    VkSampler sRep_ = VK_NULL_HANDLE;
    VkSampler sClamp_ = VK_NULL_HANDLE;
    VkSampler sCmp_ = VK_NULL_HANDLE;

    VkDescriptorSetLayout dslScene_ = VK_NULL_HANDLE;
    VkPipelineLayout plScene_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout dslBlit_ = VK_NULL_HANDLE;
    VkPipelineLayout plBlit_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout dslWater_ = VK_NULL_HANDLE;
    VkPipelineLayout plWater_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout dslRays_ = VK_NULL_HANDLE;
    VkPipelineLayout plRays_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout dslBlur_ = VK_NULL_HANDLE;
    VkPipelineLayout plBlur_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout dslPost_ = VK_NULL_HANDLE;
    VkPipelineLayout plPost_ = VK_NULL_HANDLE;
    VkPipelineLayout plLaser_ = VK_NULL_HANDLE;

    // Render passes
    VkRenderPass rpDetail_ = VK_NULL_HANDLE;
    VkRenderPass rpShadow_ = VK_NULL_HANDLE;
    VkRenderPass rpWater_ = VK_NULL_HANDLE;
    VkRenderPass rpScene_ = VK_NULL_HANDLE;
    VkRenderPass rpHdrClear_ = VK_NULL_HANDLE;
    VkRenderPass rpHdrAdd_ = VK_NULL_HANDLE;
    VkRenderPass rpPost_ = VK_NULL_HANDLE;

    // Pipelines
    VkPipeline pDetail_ = VK_NULL_HANDLE;
    VkPipeline pMip8_ = VK_NULL_HANDLE;
    VkPipeline pMip16_ = VK_NULL_HANDLE;
    VkPipeline pBloomDown0_ = VK_NULL_HANDLE;
    VkPipeline pBloomDown_ = VK_NULL_HANDLE;
    VkPipeline pBloomUp_ = VK_NULL_HANDLE;
    VkPipeline pWater_ = VK_NULL_HANDLE;
    VkPipeline pSolidSh_ = VK_NULL_HANDLE;
    VkPipeline pTerrSh_ = VK_NULL_HANDLE;
    VkPipeline pLeafSh_ = VK_NULL_HANDLE;
    VkPipeline pTerrain_ = VK_NULL_HANDLE;
    VkPipeline pSolid_ = VK_NULL_HANDLE;
    VkPipeline pLeaf9_ = VK_NULL_HANDLE;
    VkPipeline pLeaf5_ = VK_NULL_HANDLE;
    VkPipeline pLeaf3_ = VK_NULL_HANDLE;
    VkPipeline pLeaf3S_ = VK_NULL_HANDLE;
    VkPipeline pFish_ = VK_NULL_HANDLE;
    VkPipeline pManta_ = VK_NULL_HANDLE;
    VkPipeline pSurf_ = VK_NULL_HANDLE;
    VkPipeline pBack_ = VK_NULL_HANDLE;
    VkPipeline pBubble_ = VK_NULL_HANDLE;
    VkPipeline pGlint_ = VK_NULL_HANDLE;
    VkPipeline pSnow_ = VK_NULL_HANDLE;
    VkPipeline pRays_ = VK_NULL_HANDLE;
    VkPipeline pRayBlur_ = VK_NULL_HANDLE;
    VkPipeline pPost_ = VK_NULL_HANDLE;
    VkPipeline pLaser_ = VK_NULL_HANDLE;

    // Static textures
    GpuImage tShadow_, tDummy_, tWater_, tDetail_, tVol_, tMap_;
    std::vector<VkFramebuffer> fbWater_;
    std::vector<VkDescriptorSet> dsWaterMip_;
    VkDescriptorSet dsWater_ = VK_NULL_HANDLE;

    // Uniform buffers (per eye for concurrent stereo recording inside one cmd buffer!)
    std::array<GpuBuffer, 2> uboEye_;
    GpuBuffer uboShadow_, uboWater_;
    std::array<VkDescriptorSet, 2> dsSceneEye_{};
    VkDescriptorSet dsSceneShadow_ = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 2> dsRaysEye_{};
    VkDescriptorSet dsBlur_ = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, 2> dsPostEye_{};
    float sunMat_[16]{};

    // Scene geometry buffers
    WorldData world_;
    GpuBuffer vbMesh_, ibMesh_, vbTerrain_, ibTerrain_, ibSolids_;
    std::array<GpuBuffer, kNChunk> ibChunk_;
    std::array<GpuBuffer, 6> ibProp_;
    GpuBuffer ibBig_, ibBigF_, ibSmall_, ibFish_, ibManta_, ibBubbles_, ibGl_, ibSnow_;

    // Reusable per-eye HDR/depth/rays/bloom intermediate targets
    uint32_t eyeW_ = 0, eyeH_ = 0;
    GpuImage tSceneColor_, tSceneDepth_, tRays_, tRaysBlur_;
    static constexpr int kNumBloom = 5;
    std::array<GpuImage, kNumBloom> tBloom_;
    VkFramebuffer fbScene_ = VK_NULL_HANDLE;
    VkFramebuffer fbRays_ = VK_NULL_HANDLE;
    VkFramebuffer fbBlur_ = VK_NULL_HANDLE;
    std::array<VkFramebuffer, kNumBloom> fbBloom_{};
    std::array<VkDescriptorSet, kNumBloom> dsBloomDown_{};
    std::array<VkDescriptorSet, kNumBloom - 1> dsBloomUp_{};
    // Temporary framebuffer cache for OpenXR swapchain target image views
    std::unordered_map<VkImageView, VkFramebuffer> fbPostCache_;
};

} // namespace abyssal
