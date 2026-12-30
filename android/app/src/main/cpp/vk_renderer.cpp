#include "vk_renderer.h"
#include <android/log.h>
#include <cmath>
#include <cstring>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AbyssalVK", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AbyssalVK", __VA_ARGS__)

namespace abyssal {

namespace {

constexpr float kNear = 0.1f;
constexpr Vec3 kSunRaw = {0.27f, 1.0f, -0.24f};

Vec3 sunDir() {
    float l = std::sqrt(kSunRaw.x * kSunRaw.x + kSunRaw.y * kSunRaw.y + kSunRaw.z * kSunRaw.z);
    return {kSunRaw.x / l, kSunRaw.y / l, kSunRaw.z / l};
}

void setFullViewportNegY(VkCommandBuffer cmd, uint32_t w, uint32_t h) {
    VkViewport vp{};
    vp.x = 0.0f;
    vp.y = static_cast<float>(h);
    vp.width = static_cast<float>(w);
    vp.height = -static_cast<float>(h); // Flip NDC +Y up & gl_FragCoord top-left to match WebGPU
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vkCmdSetViewport(cmd, 0, 1, &vp);
    VkRect2D sc{{0, 0}, {w, h}};
    vkCmdSetScissor(cmd, 0, 1, &sc);
}

void computeSunMatrix(float out[16]) {
    Vec3 L = sunDir();
    float lrx = L.y, lry = -L.x, lrz = 0.0f;
    float ll = std::sqrt(lrx * lrx + lry * lry);
    lrx /= ll; lry /= ll;
    float lux = L.y * lrz - L.z * lry;
    float luy = L.z * lrx - L.x * lrz;
    float luz = L.x * lry - L.y * lrx;
    constexpr float R = 225.0f, d0 = -175.0f, d1 = 125.0f;
    std::memset(out, 0, 16 * sizeof(float));
    out[0] = lrx / R; out[4] = lry / R; out[8] = lrz / R;
    out[1] = lux / R; out[5] = luy / R; out[9] = luz / R;
    out[2] = -L.x / (d1 - d0); out[6] = -L.y / (d1 - d0); out[10] = -L.z / (d1 - d0);
    out[14] = d1 / (d1 - d0);
    out[15] = 1.0f;
}

void computeAsymmetricVP(const EyeRenderParams& e, float out[16]) {
    float sx = 2.0f / (e.tanR - e.tanL);
    float sy = 2.0f / (e.tanU - e.tanD);
    float ox = -(e.tanR + e.tanL) / (e.tanR - e.tanL);
    float oy = -(e.tanU + e.tanD) / (e.tanU - e.tanD);
    const Vec3& r = e.right;
    const Vec3& u = e.up;
    const Vec3& f = e.fwd;
    const Vec3& c = e.camPos;

    // Column-major matrix:
    // clip.x = sx * dot(p-c, r) + ox * dot(p-c, f)
    // clip.y = sy * dot(p-c, u) + oy * dot(p-c, f)
    // clip.z = kNear (reverse-Z infinite far)
    // clip.w = dot(p-c, f)
    out[0]  = sx * r.x + ox * f.x;
    out[4]  = sx * r.y + ox * f.y;
    out[8]  = sx * r.z + ox * f.z;
    out[12] = -(out[0] * c.x + out[4] * c.y + out[8] * c.z);

    out[1]  = sy * u.x + oy * f.x;
    out[5]  = sy * u.y + oy * f.y;
    out[9]  = sy * u.z + oy * f.z;
    out[13] = -(out[1] * c.x + out[5] * c.y + out[9] * c.z);

    out[2]  = 0.0f; out[6] = 0.0f; out[10] = 0.0f; out[14] = kNear;

    out[3]  = f.x; out[7] = f.y; out[11] = f.z;
    out[15] = -(f.x * c.x + f.y * c.y + f.z * c.z);
}

VkDescriptorSetLayoutBinding binding(uint32_t idx, VkDescriptorType type, VkShaderStageFlags stages) {
    VkDescriptorSetLayoutBinding b{};
    b.binding = idx;
    b.descriptorType = type;
    b.descriptorCount = 1;
    b.stageFlags = stages;
    return b;
}

} // namespace

uint32_t VulkanRenderer::findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props) const {
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(phys_, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((typeFilter & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) return i;
    }
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if (typeFilter & (1u << i)) return i;
    }
    return 0;
}

bool VulkanRenderer::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, GpuBuffer& out) {
    destroyBuffer(out);
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = std::max<VkDeviceSize>(size, 16);
    ci.usage = usage;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device_, &ci, nullptr, &out.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements mr{};
    vkGetBufferMemoryRequirements(device_, out.buffer, &mr);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, props);
    if (vkAllocateMemory(device_, &ai, nullptr, &out.memory) != VK_SUCCESS) {
        vkDestroyBuffer(device_, out.buffer, nullptr);
        out.buffer = VK_NULL_HANDLE;
        return false;
    }
    vkBindBufferMemory(device_, out.buffer, out.memory, 0);
    out.size = size;
    return true;
}

void VulkanRenderer::destroyBuffer(GpuBuffer& b) {
    if (b.buffer) vkDestroyBuffer(device_, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(device_, b.memory, nullptr);
    b = {};
}

bool VulkanRenderer::uploadBuffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage, GpuBuffer& out) {
    if (size == 0 || !data) {
        // Create tiny dummy buffer so bindings stay valid
        uint32_t zero[12]{};
        return createBuffer(sizeof(zero), usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, out) &&
               [&]() {
                   void* p = nullptr;
                   vkMapMemory(device_, out.memory, 0, sizeof(zero), 0, &p);
                   std::memcpy(p, zero, sizeof(zero));
                   vkUnmapMemory(device_, out.memory);
                   return true;
               }();
    }
    GpuBuffer staging;
    if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging)) {
        return false;
    }
    void* p = nullptr;
    vkMapMemory(device_, staging.memory, 0, size, 0, &p);
    std::memcpy(p, data, static_cast<size_t>(size));
    vkUnmapMemory(device_, staging.memory);

    if (!createBuffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out)) {
        destroyBuffer(staging);
        return false;
    }
    VkCommandBuffer cmd = beginOneShot();
    VkBufferCopy region{0, 0, size};
    vkCmdCopyBuffer(cmd, staging.buffer, out.buffer, 1, &region);
    endOneShot(cmd);
    destroyBuffer(staging);
    return true;
}

bool VulkanRenderer::createImage(uint32_t w, uint32_t h, uint32_t d, uint32_t mips, VkFormat fmt,
                                 VkImageUsageFlags usage, VkImageAspectFlags aspect, GpuImage& out, bool perMipViews) {
    destroyImage(out);
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = d > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent = {std::max(1u, w), std::max(1u, h), std::max(1u, d)};
    ci.mipLevels = mips;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = usage;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device_, &ci, nullptr, &out.image) != VK_SUCCESS) return false;
    VkMemoryRequirements mr{};
    vkGetImageMemoryRequirements(device_, out.image, &mr);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(device_, &ai, nullptr, &out.memory) != VK_SUCCESS) {
        vkDestroyImage(device_, out.image, nullptr);
        out.image = VK_NULL_HANDLE;
        return false;
    }
    vkBindImageMemory(device_, out.image, out.memory, 0);

    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = out.image;
    vi.viewType = d > 1 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = {aspect, 0, mips, 0, 1};
    if (vkCreateImageView(device_, &vi, nullptr, &out.view) != VK_SUCCESS) {
        destroyImage(out);
        return false;
    }
    if (perMipViews) {
        out.mipViews.resize(mips, VK_NULL_HANDLE);
        for (uint32_t m = 0; m < mips; ++m) {
            vi.subresourceRange.baseMipLevel = m;
            vi.subresourceRange.levelCount = 1;
            vkCreateImageView(device_, &vi, nullptr, &out.mipViews[m]);
        }
    }
    out.format = fmt;
    out.width = w; out.height = h; out.depth = d; out.mips = mips;
    return true;
}

void VulkanRenderer::destroyImage(GpuImage& img) {
    for (auto v : img.mipViews) if (v) vkDestroyImageView(device_, v, nullptr);
    if (img.view) vkDestroyImageView(device_, img.view, nullptr);
    if (img.image) vkDestroyImage(device_, img.image, nullptr);
    if (img.memory) vkFreeMemory(device_, img.memory, nullptr);
    img = {};
}

VkShaderModule VulkanRenderer::loadShader(const char* name) {
    std::string path = std::string("shaders/") + name + ".spv";
    AAsset* asset = AAssetManager_open(assets_, path.c_str(), AASSET_MODE_BUFFER);
    if (!asset) {
        LOGE("Missing shader asset: %s", path.c_str());
        return VK_NULL_HANDLE;
    }
    off_t len = AAsset_getLength(asset);
    std::vector<uint32_t> code((static_cast<size_t>(len) + 3) / 4);
    AAsset_read(asset, code.data(), len);
    AAsset_close(asset);

    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = static_cast<size_t>(len);
    ci.pCode = code.data();
    VkShaderModule mod = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device_, &ci, nullptr, &mod) != VK_SUCCESS) {
        LOGE("vkCreateShaderModule failed for %s", name);
        return VK_NULL_HANDLE;
    }
    return mod;
}

VkCommandBuffer VulkanRenderer::beginOneShot() {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = cmdPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device_, &ai, &cmd);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    return cmd;
}

void VulkanRenderer::endOneShot(VkCommandBuffer cmd) {
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    vkCreateFence(device_, &fi, nullptr, &fence);
    vkQueueSubmit(queue_, 1, &si, fence);
    vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX);
    vkDestroyFence(device_, fence, nullptr);
    vkFreeCommandBuffers(device_, cmdPool_, 1, &cmd);
}

void VulkanRenderer::transitionImage(VkCommandBuffer cmd, VkImage img, VkImageAspectFlags aspect,
                                     VkImageLayout oldL, VkImageLayout newL, uint32_t baseMip, uint32_t mipCount) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = oldL;
    b.newLayout = newL;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {aspect, baseMip, mipCount, 0, 1};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &b);
}

bool VulkanRenderer::init(VkInstance instance, VkPhysicalDevice phys, VkDevice device,
                          uint32_t queueFamilyIndex, VkQueue queue,
                          AAssetManager* assets, VkFormat swapchainFormat, int qualityLevel) {
    instance_ = instance;
    phys_ = phys;
    device_ = device;
    queueFamily_ = queueFamilyIndex;
    queue_ = queue;
    assets_ = assets;
    swapFormat_ = swapchainFormat;
    qualityLevel_ = clampi(qualityLevel, 0, 2);
    shadowRes_ = qualityLevel_ == 0 ? 4096 : 2048;
    waterRes_ = qualityLevel_ > 1 ? 256 : 512;
    raySteps_ = qualityLevel_ > 1 ? 12 : (qualityLevel_ == 1 ? 20 : 30);

    VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpci.queueFamilyIndex = queueFamily_;
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    if (vkCreateCommandPool(device_, &cpci, nullptr, &cmdPool_) != VK_SUCCESS) return false;

    std::array<VkDescriptorPoolSize, 4> poolSizes{{
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 64},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 128},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 256},
    }};
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 128;
    dpci.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
    dpci.pPoolSizes = poolSizes.data();
    if (vkCreateDescriptorPool(device_, &dpci, nullptr, &descPool_) != VK_SUCCESS) return false;

    buildSamplersAndLayouts();
    computeSunMatrix(sunMat_);

    // Static textures
    createImage(shadowRes_, shadowRes_, 1, 1, VK_FORMAT_D32_SFLOAT,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, tShadow_);
    createImage(1, 1, 1, 1, VK_FORMAT_D32_SFLOAT,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, tDummy_);
    createImage(waterRes_, waterRes_, 1, 5, VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tWater_, true);
    createImage(1024, 1024, 1, 11, VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tDetail_, true);
    createImage(kNX / 2, kNY / 2, kNZ / 2, 1, VK_FORMAT_R8G8_UNORM,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tVol_);
    createImage(512, 512, 1, 1, VK_FORMAT_R8G8B8A8_UNORM,
                VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tMap_);

    // Initialize dummy shadow & water layouts so descriptor sets are always valid
    VkCommandBuffer cmd = beginOneShot();
    transitionImage(cmd, tDummy_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    transitionImage(cmd, tShadow_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    transitionImage(cmd, tWater_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 5);
    transitionImage(cmd, tDetail_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 11);
    transitionImage(cmd, tVol_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transitionImage(cmd, tMap_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    endOneShot(cmd);

    // Uniform buffers
    for (int i = 0; i < 2; ++i) {
        createBuffer(sizeof(GlobalUBOData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, uboEye_[i]);
    }
    createBuffer(sizeof(GlobalUBOData), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, uboShadow_);
    createBuffer(16, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, uboWater_);

    buildPipelines();

    // Allocate static descriptor sets
    auto allocSet = [&](VkDescriptorSetLayout layout) -> VkDescriptorSet {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = descPool_;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &layout;
        VkDescriptorSet ds = VK_NULL_HANDLE;
        VkResult res = vkAllocateDescriptorSets(device_, &ai, &ds);
        if (res != VK_SUCCESS) {
            LOGE("vkAllocateDescriptorSets failed in allocSet: %d", static_cast<int>(res));
        }
        return ds;
    };

    auto writeSceneDS = [&](VkDescriptorSet ds, const GpuBuffer& ubo, const GpuImage& sh) {
        VkDescriptorBufferInfo bi{ubo.buffer, 0, sizeof(GlobalUBOData)};
        VkDescriptorImageInfo siRep{sRep_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo siCl{sClamp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo siCmp{sCmp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo imSh{VK_NULL_HANDLE, sh.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imW{VK_NULL_HANDLE, tWater_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imD{VK_NULL_HANDLE, tDetail_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imV{VK_NULL_HANDLE, tVol_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imM{VK_NULL_HANDLE, tMap_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet w[9]{};
        for (int i = 0; i < 9; ++i) { w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; w[i].dstSet = ds; w[i].dstBinding = i; w[i].descriptorCount = 1; }
        w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; w[0].pBufferInfo = &bi;
        w[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; w[1].pImageInfo = &siRep;
        w[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; w[2].pImageInfo = &siCl;
        w[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER; w[3].pImageInfo = &siCmp;
        w[4].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; w[4].pImageInfo = &imSh;
        w[5].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; w[5].pImageInfo = &imW;
        w[6].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; w[6].pImageInfo = &imD;
        w[7].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; w[7].pImageInfo = &imV;
        w[8].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; w[8].pImageInfo = &imM;
        vkUpdateDescriptorSets(device_, 9, w, 0, nullptr);
    };

    for (int i = 0; i < 2; ++i) {
        dsSceneEye_[i] = allocSet(dslScene_);
        writeSceneDS(dsSceneEye_[i], uboEye_[i], tShadow_);
        dsRaysEye_[i] = allocSet(dslRays_);
        dsPostEye_[i] = allocSet(dslPost_);
    }
    dsSceneShadow_ = allocSet(dslScene_);
    writeSceneDS(dsSceneShadow_, uboShadow_, tDummy_);

    dsWater_ = allocSet(dslWater_);
    {
        VkDescriptorBufferInfo bi{uboWater_.buffer, 0, 16};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = dsWater_; w.dstBinding = 0; w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; w.pBufferInfo = &bi;
        vkUpdateDescriptorSets(device_, 1, &w, 0, nullptr);
    }

    fbWater_.resize(5, VK_NULL_HANDLE);
    dsWaterMip_.resize(4, VK_NULL_HANDLE);
    for (int m = 0; m < 5; ++m) {
        uint32_t sz = std::max(1, waterRes_ >> m);
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = rpWater_;
        fci.attachmentCount = 1;
        fci.pAttachments = &tWater_.mipViews[m];
        fci.width = sz; fci.height = sz; fci.layers = 1;
        vkCreateFramebuffer(device_, &fci, nullptr, &fbWater_[m]);
        if (m < 4) {
            dsWaterMip_[m] = allocSet(dslBlit_);
            VkDescriptorImageInfo im{VK_NULL_HANDLE, tWater_.mipViews[m], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo sm{sClamp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            VkWriteDescriptorSet w[2]{};
            w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsWaterMip_[m], 0, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &im, nullptr, nullptr};
            w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsWaterMip_[m], 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &sm, nullptr, nullptr};
            vkUpdateDescriptorSets(device_, 2, w, 0, nullptr);
        }
    }
    dsBlur_ = allocSet(dslBlur_);

    LOGI("VulkanRenderer initialized (quality=%d, shadow=%d, water=%d, rays=%d)",
         qualityLevel_, shadowRes_, waterRes_, raySteps_);
    return true;
}

void VulkanRenderer::buildSamplersAndLayouts() {
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = VK_FILTER_LINEAR; sci.minFilter = VK_FILTER_LINEAR;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.maxLod = 12.0f;
    sci.anisotropyEnable = (qualityLevel_ <= 1) ? VK_TRUE : VK_FALSE;
    sci.maxAnisotropy = (qualityLevel_ == 0) ? 8.0f : 4.0f;
    vkCreateSampler(device_, &sci, nullptr, &sRep_);

    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.anisotropyEnable = VK_FALSE;
    vkCreateSampler(device_, &sci, nullptr, &sClamp_);

    sci.compareEnable = VK_TRUE;
    sci.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    sci.maxLod = 0.0f;
    vkCreateSampler(device_, &sci, nullptr, &sCmp_);

    VkShaderStageFlags VF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    std::array<VkDescriptorSetLayoutBinding, 9> bScene{{
        binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VF),
        binding(1, VK_DESCRIPTOR_TYPE_SAMPLER, VF),
        binding(2, VK_DESCRIPTOR_TYPE_SAMPLER, VF),
        binding(3, VK_DESCRIPTOR_TYPE_SAMPLER, VF),
        binding(4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VF),
        binding(5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VF),
        binding(6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VF),
        binding(7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VF),
        binding(8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VF),
    }};
    VkDescriptorSetLayoutCreateInfo dslCI{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dslCI.bindingCount = 9; dslCI.pBindings = bScene.data();
    vkCreateDescriptorSetLayout(device_, &dslCI, nullptr, &dslScene_);
    VkPipelineLayoutCreateInfo plCI{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plCI.setLayoutCount = 1; plCI.pSetLayouts = &dslScene_;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &plScene_);

    std::array<VkDescriptorSetLayoutBinding, 2> bBlit{{
        binding(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(1, VK_DESCRIPTOR_TYPE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT),
    }};
    dslCI.bindingCount = 2; dslCI.pBindings = bBlit.data();
    vkCreateDescriptorSetLayout(device_, &dslCI, nullptr, &dslBlit_);
    VkPushConstantRange pcBlit{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int)};
    plCI.setLayoutCount = 1; plCI.pSetLayouts = &dslBlit_;
    plCI.pushConstantRangeCount = 1; plCI.pPushConstantRanges = &pcBlit;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &plBlit_);
    plCI.pushConstantRangeCount = 0; plCI.pPushConstantRanges = nullptr;

    auto bWater = binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT);
    dslCI.bindingCount = 1; dslCI.pBindings = &bWater;
    vkCreateDescriptorSetLayout(device_, &dslCI, nullptr, &dslWater_);
    plCI.setLayoutCount = 1; plCI.pSetLayouts = &dslWater_;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &plWater_);

    std::array<VkDescriptorSetLayoutBinding, 8> bRays{{
        binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(1, VK_DESCRIPTOR_TYPE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(2, VK_DESCRIPTOR_TYPE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(3, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(7, VK_DESCRIPTOR_TYPE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT),
    }};
    dslCI.bindingCount = 8; dslCI.pBindings = bRays.data();
    vkCreateDescriptorSetLayout(device_, &dslCI, nullptr, &dslRays_);
    plCI.setLayoutCount = 1; plCI.pSetLayouts = &dslRays_;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &plRays_);

    dslCI.bindingCount = 2; dslCI.pBindings = bBlit.data();
    vkCreateDescriptorSetLayout(device_, &dslCI, nullptr, &dslBlur_);
    plCI.setLayoutCount = 1; plCI.pSetLayouts = &dslBlur_;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &plBlur_);

    std::array<VkDescriptorSetLayoutBinding, 6> bPost{{
        binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(1, VK_DESCRIPTOR_TYPE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(2, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(3, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
        binding(5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_SHADER_STAGE_FRAGMENT_BIT),
    }};
    dslCI.bindingCount = 6; dslCI.pBindings = bPost.data();
    vkCreateDescriptorSetLayout(device_, &dslCI, nullptr, &dslPost_);
    plCI.setLayoutCount = 1; plCI.pSetLayouts = &dslPost_;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &plPost_);

    VkPushConstantRange pcLaser{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 112};
    plCI.setLayoutCount = 0; plCI.pSetLayouts = nullptr;
    plCI.pushConstantRangeCount = 1; plCI.pPushConstantRanges = &pcLaser;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &plLaser_);
}

void VulkanRenderer::buildPipelines() {
    auto mkColorRP = [&](VkFormat fmt, bool clear, bool addBlend, VkImageLayout finalL) {
        VkAttachmentDescription att{};
        att.format = fmt;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout = clear ? VK_IMAGE_LAYOUT_UNDEFINED : finalL;
        att.finalLayout = finalL;
        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.colorAttachmentCount = 1;
        sp.pColorAttachments = &ref;
        VkSubpassDependency dep{};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL; dep.dstSubpass = 0;
        dep.srcStageMask = VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | (addBlend ? VK_ACCESS_COLOR_ATTACHMENT_READ_BIT : 0);
        VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        ci.attachmentCount = 1; ci.pAttachments = &att;
        ci.subpassCount = 1; ci.pSubpasses = &sp;
        ci.dependencyCount = 1; ci.pDependencies = &dep;
        VkRenderPass rp = VK_NULL_HANDLE;
        vkCreateRenderPass(device_, &ci, nullptr, &rp);
        return rp;
    };

    rpDetail_ = mkColorRP(VK_FORMAT_R8G8B8A8_UNORM, true, false, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rpWater_ = mkColorRP(VK_FORMAT_R16G16B16A16_SFLOAT, true, false, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rpHdrClear_ = mkColorRP(VK_FORMAT_R16G16B16A16_SFLOAT, true, false, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rpHdrAdd_ = mkColorRP(VK_FORMAT_R16G16B16A16_SFLOAT, false, true, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rpPost_ = mkColorRP(swapFormat_, true, false, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

    // Shadow depth-only render pass
    {
        VkAttachmentDescription att{};
        att.format = VK_FORMAT_D32_SFLOAT;
        att.samples = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        att.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.pDepthStencilAttachment = &ref;
        VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        ci.attachmentCount = 1; ci.pAttachments = &att;
        ci.subpassCount = 1; ci.pSubpasses = &sp;
        vkCreateRenderPass(device_, &ci, nullptr, &rpShadow_);
    }

    // Scene color + depth render pass
    {
        VkAttachmentDescription atts[2]{};
        atts[0].format = VK_FORMAT_R16G16B16A16_SFLOAT;
        atts[0].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        atts[1].format = VK_FORMAT_D32_SFLOAT;
        atts[1].samples = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        atts[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        VkAttachmentReference cRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference dRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sp{};
        sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sp.colorAttachmentCount = 1; sp.pColorAttachments = &cRef;
        sp.pDepthStencilAttachment = &dRef;
        VkSubpassDependency dep{};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL; dep.dstSubpass = 0;
        dep.srcStageMask = VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT;
        dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dep.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        ci.attachmentCount = 2; ci.pAttachments = atts;
        ci.subpassCount = 1; ci.pSubpasses = &sp;
        ci.dependencyCount = 1; ci.pDependencies = &dep;
        vkCreateRenderPass(device_, &ci, nullptr, &rpScene_);
    }

    auto mkGfxPipe = [&](VkPipelineLayout layout, VkRenderPass rp,
                         VkShaderModule vs, VkShaderModule fs,
                         const std::vector<VkVertexInputBindingDescription>& vbs,
                         const std::vector<VkVertexInputAttributeDescription>& attrs,
                         VkPrimitiveTopology topo, VkCullModeFlags cull,
                         bool depthTest, bool depthWrite, VkCompareOp depthOp,
                         bool depthBias, int blendMode,
                         const VkSpecializationInfo* vsSpec = nullptr,
                         const VkSpecializationInfo* fsSpec = nullptr) -> VkPipeline {
        std::vector<VkPipelineShaderStageCreateInfo> stages;
        stages.push_back({VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", vsSpec});
        if (fs != VK_NULL_HANDLE) {
            stages.push_back({VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", fsSpec});
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = static_cast<uint32_t>(vbs.size());
        vi.pVertexBindingDescriptions = vbs.data();
        vi.vertexAttributeDescriptionCount = static_cast<uint32_t>(attrs.size());
        vi.pVertexAttributeDescriptions = attrs.data();
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = topo;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1; vp.scissorCount = 1;
        VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        ds.dynamicStateCount = 2; ds.pDynamicStates = dyn;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = cull;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.depthBiasEnable = depthBias ? VK_TRUE : VK_FALSE;
        rs.depthBiasConstantFactor = depthBias ? 2.0f : 0.0f;
        rs.depthBiasSlopeFactor = depthBias ? 1.5f : 0.0f;
        rs.lineWidth = (topo == VK_PRIMITIVE_TOPOLOGY_LINE_LIST) ? 3.0f : 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo dss{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        dss.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE;
        dss.depthWriteEnable = depthWrite ? VK_TRUE : VK_FALSE;
        dss.depthCompareOp = depthOp;
        VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (blendMode == 1) { // additive
            cba.blendEnable = VK_TRUE;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        } else if (blendMode == 2) { // premultiplied alpha
            cba.blendEnable = VK_TRUE;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = (fs != VK_NULL_HANDLE) ? 1 : 0;
        cb.pAttachments = &cba;
        VkGraphicsPipelineCreateInfo pci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pci.stageCount = static_cast<uint32_t>(stages.size());
        pci.pStages = stages.data();
        pci.pVertexInputState = &vi; pci.pInputAssemblyState = &ia;
        pci.pViewportState = &vp; pci.pRasterizationState = &rs;
        pci.pMultisampleState = &ms; pci.pDepthStencilState = &dss;
        pci.pColorBlendState = &cb; pci.pDynamicState = &ds;
        pci.layout = layout; pci.renderPass = rp;
        VkPipeline pipe = VK_NULL_HANDLE;
        if (vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pci, nullptr, &pipe) != VK_SUCCESS) {
            LOGE("Failed to create graphics pipeline");
        }
        return pipe;
    };

    // Load SPIR-V modules
    VkShaderModule mFS = loadShader("fullscreen.vert");
    VkShaderModule mDetail = loadShader("detail.frag");
    VkShaderModule mBlit = loadShader("blit.frag");
    VkShaderModule mWater = loadShader("water.frag");
    VkShaderModule mSolidV = loadShader("solid.vert");
    VkShaderModule mSolidF = loadShader("solid.frag");
    VkShaderModule mLeafV = loadShader("leaf.vert");
    VkShaderModule mLeafF = loadShader("leaf.frag");
    VkShaderModule mGlintV = loadShader("glint.vert");
    VkShaderModule mGlintF = loadShader("glint.frag");
    VkShaderModule mFishV = loadShader("fish.vert");
    VkShaderModule mFishF = loadShader("fish.frag");
    VkShaderModule mMantaV = loadShader("manta.vert");
    VkShaderModule mMantaF = loadShader("manta.frag");
    VkShaderModule mSurfV = loadShader("surf.vert");
    VkShaderModule mSurfF = loadShader("surf.frag");
    VkShaderModule mBackV = loadShader("back.vert");
    VkShaderModule mBackF = loadShader("back.frag");
    VkShaderModule mBubV = loadShader("bubble.vert");
    VkShaderModule mBubF = loadShader("bubble.frag");
    VkShaderModule mSnowV = loadShader("snow.vert");
    VkShaderModule mSnowF = loadShader("snow.frag");
    VkShaderModule mRaysF = loadShader("rays.frag");
    VkShaderModule mBlurF = loadShader("ray_blur.frag");
    VkShaderModule mPostF = loadShader("post.frag");
    VkShaderModule mLaserV = loadShader("laser.vert");
    VkShaderModule mLaserF = loadShader("laser.frag");

    // Specialization info helpers
    struct FSConst { float shadowRes; int lowQ; } fsConst{static_cast<float>(shadowRes_), qualityLevel_ > 1 ? 1 : 0};
    VkSpecializationMapEntry fsMap[2] = {{10, 0, sizeof(float)}, {11, sizeof(float), sizeof(int)}};
    VkSpecializationInfo fsSpec{2, fsMap, sizeof(fsConst), &fsConst};

    struct LeafConst { float rows; float far; } lc9{9, 150}, lc5{5, 150}, lc3{3, 150}, lc3S{3, 70};
    VkSpecializationMapEntry lcMap[2] = {{0, 0, sizeof(float)}, {1, sizeof(float), sizeof(float)}};
    VkSpecializationInfo lSpec9{2, lcMap, sizeof(LeafConst), &lc9};
    VkSpecializationInfo lSpec5{2, lcMap, sizeof(LeafConst), &lc5};
    VkSpecializationInfo lSpec3{2, lcMap, sizeof(LeafConst), &lc3};
    VkSpecializationInfo lSpec3S{2, lcMap, sizeof(LeafConst), &lc3S};

    VkSpecializationMapEntry rMap{0, 0, sizeof(int)};
    VkSpecializationInfo rSpec{1, &rMap, sizeof(int), &raySteps_};

    // Vertex layouts
    std::vector<VkVertexInputBindingDescription> vbSolid{{0, 16, VK_VERTEX_INPUT_RATE_VERTEX}, {1, 48, VK_VERTEX_INPUT_RATE_INSTANCE}};
    std::vector<VkVertexInputAttributeDescription> attrSolid{
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R8G8B8A8_SNORM, 12},
        {2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16}, {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32}};

    std::vector<VkVertexInputBindingDescription> vbLeaf{{0, 36, VK_VERTEX_INPUT_RATE_INSTANCE}};
    std::vector<VkVertexInputAttributeDescription> attrLeaf{
        {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 32}};

    std::vector<VkVertexInputBindingDescription> vbAnim{{0, 16, VK_VERTEX_INPUT_RATE_VERTEX}, {1, 32, VK_VERTEX_INPUT_RATE_INSTANCE}};
    std::vector<VkVertexInputAttributeDescription> attrAnim{
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R8G8B8A8_SNORM, 12},
        {2, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16}};

    std::vector<VkVertexInputBindingDescription> vbBub{{0, 32, VK_VERTEX_INPUT_RATE_INSTANCE}};
    std::vector<VkVertexInputAttributeDescription> attrBub{{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16}};

    std::vector<VkVertexInputBindingDescription> vbSnow{{0, 16, VK_VERTEX_INPUT_RATE_INSTANCE}};
    std::vector<VkVertexInputAttributeDescription> attrSnow{{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}};

    pDetail_ = mkGfxPipe(plWater_, rpDetail_, mFS, mDetail, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0);
    pMip8_ = mkGfxPipe(plBlit_, rpDetail_, mFS, mBlit, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0);
    pMip16_ = mkGfxPipe(plBlit_, rpWater_, mFS, mBlit, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0);
    pBloomDown0_ = mkGfxPipe(plBlit_, rpHdrClear_, mFS, mBlit, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0);
    pBloomDown_ = pBloomDown0_;
    pBloomUp_ = mkGfxPipe(plBlit_, rpHdrAdd_, mFS, mBlit, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 1);
    pWater_ = mkGfxPipe(plWater_, rpWater_, mFS, mWater, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0);

    pTerrSh_ = mkGfxPipe(plScene_, rpShadow_, mSolidV, VK_NULL_HANDLE, vbSolid, attrSolid, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_FRONT_BIT, true, true, VK_COMPARE_OP_LESS, true, 0);
    pSolidSh_ = mkGfxPipe(plScene_, rpShadow_, mSolidV, VK_NULL_HANDLE, vbSolid, attrSolid, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_LESS, true, 0);
    pLeafSh_ = mkGfxPipe(plScene_, rpShadow_, mLeafV, VK_NULL_HANDLE, vbLeaf, attrLeaf, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_LESS, true, 0, &lSpec3);

    pTerrain_ = mkGfxPipe(plScene_, rpScene_, mSolidV, mSolidF, vbSolid, attrSolid, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_BACK_BIT, true, true, VK_COMPARE_OP_GREATER, false, 0, nullptr, &fsSpec);
    pSolid_ = mkGfxPipe(plScene_, rpScene_, mSolidV, mSolidF, vbSolid, attrSolid, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, nullptr, &fsSpec);
    pLeaf9_ = mkGfxPipe(plScene_, rpScene_, mLeafV, mLeafF, vbLeaf, attrLeaf, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, &lSpec9, &fsSpec);
    pLeaf5_ = mkGfxPipe(plScene_, rpScene_, mLeafV, mLeafF, vbLeaf, attrLeaf, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, &lSpec5, &fsSpec);
    pLeaf3_ = mkGfxPipe(plScene_, rpScene_, mLeafV, mLeafF, vbLeaf, attrLeaf, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, &lSpec3, &fsSpec);
    pLeaf3S_ = mkGfxPipe(plScene_, rpScene_, mLeafV, mLeafF, vbLeaf, attrLeaf, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, &lSpec3S, &fsSpec);
    pFish_ = mkGfxPipe(plScene_, rpScene_, mFishV, mFishF, vbAnim, attrAnim, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, nullptr, &fsSpec);
    pManta_ = mkGfxPipe(plScene_, rpScene_, mMantaV, mMantaF, vbAnim, attrAnim, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, nullptr, &fsSpec);
    pSurf_ = mkGfxPipe(plScene_, rpScene_, mSurfV, mSurfF, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, nullptr, &fsSpec);
    pBack_ = mkGfxPipe(plScene_, rpScene_, mBackV, mBackF, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, true, VK_COMPARE_OP_GREATER, false, 0, nullptr, &fsSpec);
    pBubble_ = mkGfxPipe(plScene_, rpScene_, mBubV, mBubF, vbBub, attrBub, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, false, VK_COMPARE_OP_GREATER, false, 2, nullptr, &fsSpec);
    pGlint_ = mkGfxPipe(plScene_, rpScene_, mGlintV, mGlintF, vbBub, attrBub, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, false, VK_COMPARE_OP_GREATER, false, 1, nullptr, &fsSpec);
    pSnow_ = mkGfxPipe(plScene_, rpScene_, mSnowV, mSnowF, vbSnow, attrSnow, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_CULL_MODE_NONE, true, false, VK_COMPARE_OP_GREATER, false, 1, nullptr, &fsSpec);

    pRays_ = mkGfxPipe(plRays_, rpHdrClear_, mFS, mRaysF, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0, nullptr, &rSpec);
    pRayBlur_ = mkGfxPipe(plBlur_, rpHdrClear_, mFS, mBlurF, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0);
    pPost_ = mkGfxPipe(plPost_, rpPost_, mFS, mPostF, {}, {}, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 0);
    pLaser_ = mkGfxPipe(plLaser_, rpPost_, mLaserV, mLaserF, {}, {}, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_CULL_MODE_NONE, false, false, VK_COMPARE_OP_ALWAYS, false, 2);

    // Destroy shader modules once compiled into pipelines
    for (VkShaderModule m : {mFS, mDetail, mBlit, mWater, mSolidV, mSolidF, mLeafV, mLeafF, mGlintV, mGlintF,
                             mFishV, mFishF, mMantaV, mMantaF, mSurfV, mSurfF, mBackV, mBackF,
                             mBubV, mBubF, mSnowV, mSnowF, mRaysF, mBlurF, mPostF, mLaserV, mLaserF}) {
        if (m) vkDestroyShaderModule(device_, m, nullptr);
    }
}

bool VulkanRenderer::buildScene(const std::function<void(float, const char*)>& progressCb) {
    if (progressCb) progressCb(0.08f, "Sculpting the seabed…");
    auto wc = getWorldConstants();

    // 1. Run density.comp compute shader (512x80x512 float32 = 80 MB)
    const VkDeviceSize densSize = static_cast<VkDeviceSize>(kNX) * kNY * kNZ * sizeof(float);
    struct DensUBO { uint32_t n[4]; float o[4]; uint32_t c[4]; } du{};
    du.n[0] = kNX; du.n[1] = kNY; du.n[2] = kNZ;
    du.o[0] = kOX; du.o[1] = kOY; du.o[2] = kOZ; du.o[3] = kVS;
    du.c[0] = wc.nMesas; du.c[1] = wc.nArches; du.c[2] = wc.nHoles; du.c[3] = wc.nClears;

    GpuBuffer bUbo, bPrims, bDens, bRead;
    uploadBuffer(&du, sizeof(du), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, bUbo);
    uploadBuffer(wc.primBuffer.data(), wc.primBuffer.size() * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, bPrims);
    createBuffer(densSize, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, bDens);
    createBuffer(densSize, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, bRead);

    VkDescriptorSetLayoutBinding cb[3] = {
        binding(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT),
        binding(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT),
        binding(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT),
    };
    VkDescriptorSetLayoutCreateInfo dslCI{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dslCI.bindingCount = 3; dslCI.pBindings = cb;
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
    vkCreateDescriptorSetLayout(device_, &dslCI, nullptr, &dsl);
    VkPipelineLayoutCreateInfo plCI{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plCI.setLayoutCount = 1; plCI.pSetLayouts = &dsl;
    VkPipelineLayout pl = VK_NULL_HANDLE;
    vkCreatePipelineLayout(device_, &plCI, nullptr, &pl);
    VkShaderModule mDens = loadShader("density.comp");
    VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mDens, "main", nullptr};
    cpci.layout = pl;
    VkPipeline pDens = VK_NULL_HANDLE;
    vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &cpci, nullptr, &pDens);

    VkDescriptorSetAllocateInfo dsAI{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dsAI.descriptorPool = descPool_; dsAI.descriptorSetCount = 1; dsAI.pSetLayouts = &dsl;
    VkDescriptorSet ds = VK_NULL_HANDLE;
    if (VkResult res = vkAllocateDescriptorSets(device_, &dsAI, &ds); res != VK_SUCCESS) {
        LOGE("vkAllocateDescriptorSets failed in buildScene: %d", static_cast<int>(res));
    }
    VkDescriptorBufferInfo bi0{bUbo.buffer, 0, sizeof(du)};
    VkDescriptorBufferInfo bi1{bDens.buffer, 0, densSize};
    VkDescriptorBufferInfo bi2{bPrims.buffer, 0, wc.primBuffer.size() * sizeof(float)};
    VkWriteDescriptorSet wd[3]{};
    wd[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, ds, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi0, nullptr};
    wd[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, ds, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi1, nullptr};
    wd[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, ds, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi2, nullptr};
    vkUpdateDescriptorSets(device_, 3, wd, 0, nullptr);

    VkCommandBuffer cmd = beginOneShot();
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pDens);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, nullptr);
    vkCmdDispatch(cmd, kNX / 4, kNY / 4, kNZ / 4);
    VkBufferMemoryBarrier bb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
    bb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    bb.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    bb.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bb.buffer = bDens.buffer; bb.size = densSize;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 1, &bb, 0, nullptr);
    VkBufferCopy cpy{0, 0, densSize};
    vkCmdCopyBuffer(cmd, bDens.buffer, bRead.buffer, 1, &cpy);
    endOneShot(cmd);

    std::vector<float> D(static_cast<size_t>(kNX) * kNY * kNZ);
    void* mapped = nullptr;
    vkMapMemory(device_, bRead.memory, 0, densSize, 0, &mapped);
    std::memcpy(D.data(), mapped, static_cast<size_t>(densSize));
    vkUnmapMemory(device_, bRead.memory);

    vkDestroyPipeline(device_, pDens, nullptr);
    vkDestroyShaderModule(device_, mDens, nullptr);
    vkDestroyPipelineLayout(device_, pl, nullptr);
    vkDestroyDescriptorSetLayout(device_, dsl, nullptr);
    destroyBuffer(bUbo); destroyBuffer(bPrims); destroyBuffer(bDens); destroyBuffer(bRead);

    // 2. Prune floating rock & build world geometry + instances on CPU
    if (progressCb) progressCb(0.24f, "Clearing floating rock…");
    pruneFloatingRock(D);
    world_ = buildWorld(D, qualityLevel_, progressCb);
    D.clear(); D.shrink_to_fit();

    if (progressCb) progressCb(0.90f, "Uploading reef to GPU…");
    // 3. Upload meshes & instance buffers
    size_t nV = 0, nI = 0;
    for (const auto& m : world_.meshes) { nV += m.nv; nI += m.ib.size(); }
    std::vector<uint8_t> allV(nV * 16);
    std::vector<uint32_t> allI(nI);
    for (const auto& m : world_.meshes) {
        std::memcpy(&allV[m.v0 * 16], m.vb.data(), m.vb.size());
        std::memcpy(&allI[m.i0], m.ib.data(), m.ib.size() * sizeof(uint32_t));
    }
    uploadBuffer(allV.data(), allV.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vbMesh_);
    uploadBuffer(allI.data(), allI.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, ibMesh_);
    uploadBuffer(world_.terrain.vb.data(), world_.terrain.vb.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vbTerrain_);
    uploadBuffer(world_.terrain.ib.data(), world_.terrain.ib.size() * sizeof(uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, ibTerrain_);
    uploadBuffer(world_.solidData.data(), world_.solidData.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibSolids_);
    for (int i = 0; i < kNChunk; ++i) {
        uploadBuffer(world_.chunks[i].data.data(), world_.chunks[i].data.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibChunk_[i]);
    }
    for (int i = 0; i < 6; ++i) {
        uploadBuffer(world_.props[i].data.data(), world_.props[i].data.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibProp_[i]);
    }
    uploadBuffer(world_.big.buf.data(), world_.big.buf.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibBig_);
    uploadBuffer(world_.bigF.buf.data(), world_.bigF.buf.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibBigF_);
    uploadBuffer(world_.small.buf.data(), world_.small.buf.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibSmall_);
    uploadBuffer(world_.fish.data(), world_.fish.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibFish_);
    uploadBuffer(world_.mantas.data(), world_.mantas.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibManta_);
    uploadBuffer(world_.bubbles.data(), world_.bubbles.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibBubbles_);
    uploadBuffer(world_.glints.data(), world_.glints.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibGl_);
    uploadBuffer(world_.snow.data(), world_.snow.size() * sizeof(float), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, ibSnow_);

    // Upload 3D volume texture & 512x512 ground map
    auto uploadImgData = [&](GpuImage& img, const void* data, VkDeviceSize bytes) {
        GpuBuffer st;
        createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, st);
        void* p = nullptr;
        vkMapMemory(device_, st.memory, 0, bytes, 0, &p);
        std::memcpy(p, data, static_cast<size_t>(bytes));
        vkUnmapMemory(device_, st.memory);
        VkCommandBuffer c = beginOneShot();
        transitionImage(c, img.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy reg{};
        reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        reg.imageExtent = {img.width, img.height, img.depth};
        vkCmdCopyBufferToImage(c, st.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        transitionImage(c, img.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        endOneShot(c);
        destroyBuffer(st);
    };
    uploadImgData(tVol_, world_.volD.data(), world_.volD.size());
    uploadImgData(tMap_, world_.gm.data(), world_.gm.size());

    if (progressCb) progressCb(0.96f, "Baking sunlight & caustics…");
    bakeDetailAndShadows();
    world_.releaseTransientCpu();
    sceneReady_ = true;
    return true;
}

void VulkanRenderer::bakeDetailAndShadows() {
    // Write shadow UBO
    GlobalUBOData ubs{};
    std::memcpy(ubs.vp, sunMat_, sizeof(sunMat_));
    std::memcpy(ubs.sm, sunMat_, sizeof(sunMat_));
    Vec3 L = sunDir();
    ubs.cam[1] = -20.0f;
    ubs.sun[0] = L.x; ubs.sun[1] = L.y; ubs.sun[2] = L.z;
    ubs.mis[2] = 1.0f; // det = 1
    // ubs.res[0] == 0 marks shadow pass
    void* p = nullptr;
    vkMapMemory(device_, uboShadow_.memory, 0, sizeof(ubs), 0, &p);
    std::memcpy(p, &ubs, sizeof(ubs));
    vkUnmapMemory(device_, uboShadow_.memory);

    // Detail texture + 11 mips
    VkFramebuffer fbDet[11]{};
    VkDescriptorSet dsDet[10]{};
    for (int m = 0; m < 11; ++m) {
        uint32_t sz = std::max(1u, 1024u >> m);
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = rpDetail_; fci.attachmentCount = 1; fci.pAttachments = &tDetail_.mipViews[m];
        fci.width = sz; fci.height = sz; fci.layers = 1;
        vkCreateFramebuffer(device_, &fci, nullptr, &fbDet[m]);
        if (m < 10) {
            VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            dai.descriptorPool = descPool_; dai.descriptorSetCount = 1; dai.pSetLayouts = &dslBlit_;
            if (VkResult res = vkAllocateDescriptorSets(device_, &dai, &dsDet[m]); res != VK_SUCCESS) {
                LOGE("vkAllocateDescriptorSets failed in bakeDetailAndShadows (mip %d): %d", m, static_cast<int>(res));
            }
            VkDescriptorImageInfo im{VK_NULL_HANDLE, tDetail_.mipViews[m], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkDescriptorImageInfo sm{sClamp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            VkWriteDescriptorSet w[2]{
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsDet[m], 0, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &im, nullptr, nullptr},
                {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsDet[m], 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &sm, nullptr, nullptr},
            };
            vkUpdateDescriptorSets(device_, 2, w, 0, nullptr);
        }
    }

    VkFramebuffer fbSh = VK_NULL_HANDLE;
    {
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = rpShadow_; fci.attachmentCount = 1; fci.pAttachments = &tShadow_.view;
        fci.width = shadowRes_; fci.height = shadowRes_; fci.layers = 1;
        vkCreateFramebuffer(device_, &fci, nullptr, &fbSh);
    }

    VkCommandBuffer cmd = beginOneShot();
    VkClearValue clrCol{};
    {
        VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rbi.renderPass = rpDetail_; rbi.framebuffer = fbDet[0];
        rbi.renderArea = {{0, 0}, {1024, 1024}}; rbi.clearValueCount = 1; rbi.pClearValues = &clrCol;
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        setFullViewportNegY(cmd, 1024, 1024);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pDetail_);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);

        int mode = 0;
        for (int m = 1; m < 11; ++m) {
            uint32_t sz = std::max(1u, 1024u >> m);
            rbi.framebuffer = fbDet[m]; rbi.renderArea = {{0, 0}, {sz, sz}};
            vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
            setFullViewportNegY(cmd, sz, sz);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pMip8_);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plBlit_, 0, 1, &dsDet[m - 1], 0, nullptr);
            vkCmdPushConstants(cmd, plBlit_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int), &mode);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
        }
    }

    // Bake shadow map
    {
        VkClearValue clrD{}; clrD.depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rbi.renderPass = rpShadow_; rbi.framebuffer = fbSh;
        rbi.renderArea = {{0, 0}, {static_cast<uint32_t>(shadowRes_), static_cast<uint32_t>(shadowRes_)}};
        rbi.clearValueCount = 1; rbi.pClearValues = &clrD;
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        setFullViewportNegY(cmd, shadowRes_, shadowRes_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plScene_, 0, 1, &dsSceneShadow_, 0, nullptr);
        VkDeviceSize off0 = 0;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pTerrSh_);
        vkCmdBindVertexBuffers(cmd, 0, 1, &vbTerrain_.buffer, &off0);
        vkCmdBindVertexBuffers(cmd, 1, 1, &ibSolids_.buffer, &off0);
        vkCmdBindIndexBuffer(cmd, ibTerrain_.buffer, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd, static_cast<uint32_t>(world_.terrain.ib.size()), 1, 0, 0, world_.nSolid);

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSolidSh_);
        vkCmdBindVertexBuffers(cmd, 0, 1, &vbMesh_.buffer, &off0);
        vkCmdBindIndexBuffer(cmd, ibMesh_.buffer, 0, VK_INDEX_TYPE_UINT32);
        for (int i = 0; i < 12; ++i) {
            auto rng = world_.solidRanges[i];
            if (rng[1] > 0) {
                const auto& m = world_.meshes[i];
                vkCmdDrawIndexed(cmd, static_cast<uint32_t>(m.ib.size()), rng[1], m.i0, m.v0, rng[0]);
            }
        }
        if (qualityLevel_ == 0) {
            for (int i = 0; i < kNChunk; ++i) {
                if (world_.chunks[i].count == 0) continue;
                vkCmdBindVertexBuffers(cmd, 1, 1, &ibChunk_[i].buffer, &off0);
                const auto& m = world_.meshes[14 + i];
                vkCmdDrawIndexed(cmd, static_cast<uint32_t>(m.ib.size()), world_.chunks[i].count, m.i0, m.v0, 0);
            }
            for (int i = 0; i < 6; ++i) {
                if (world_.props[i].count == 0) continue;
                vkCmdBindVertexBuffers(cmd, 1, 1, &ibProp_[i].buffer, &off0);
                const auto& m = world_.meshes[4 + i];
                vkCmdDrawIndexed(cmd, static_cast<uint32_t>(m.ib.size()), world_.props[i].count, m.i0, m.v0, 0);
            }
        }
        if (world_.big.count > 0) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pLeafSh_);
            vkCmdBindVertexBuffers(cmd, 0, 1, &ibBig_.buffer, &off0);
            vkCmdDraw(cmd, 6, world_.big.count, 0, 0);
        }
        vkCmdEndRenderPass(cmd);
    }
    endOneShot(cmd);

    for (auto fb : fbDet) vkDestroyFramebuffer(device_, fb, nullptr);
    vkDestroyFramebuffer(device_, fbSh, nullptr);
}

void VulkanRenderer::destroyEyeTargets() {
    for (auto& kv : fbPostCache_) vkDestroyFramebuffer(device_, kv.second, nullptr);
    fbPostCache_.clear();
    if (fbScene_) { vkDestroyFramebuffer(device_, fbScene_, nullptr); fbScene_ = VK_NULL_HANDLE; }
    if (fbRays_) { vkDestroyFramebuffer(device_, fbRays_, nullptr); fbRays_ = VK_NULL_HANDLE; }
    if (fbBlur_) { vkDestroyFramebuffer(device_, fbBlur_, nullptr); fbBlur_ = VK_NULL_HANDLE; }
    for (auto& fb : fbBloom_) if (fb) { vkDestroyFramebuffer(device_, fb, nullptr); fb = VK_NULL_HANDLE; }
    destroyImage(tSceneColor_);
    destroyImage(tSceneDepth_);
    destroyImage(tRays_);
    destroyImage(tRaysBlur_);
    for (auto& im : tBloom_) destroyImage(im);
    eyeW_ = eyeH_ = 0;
}

bool VulkanRenderer::ensureTargets(uint32_t width, uint32_t height) {
    if (width == eyeW_ && height == eyeH_ && fbScene_ != VK_NULL_HANDLE) return true;
    vkDeviceWaitIdle(device_);
    destroyEyeTargets();
    eyeW_ = width; eyeH_ = height;
    uint32_t hw = std::max(1u, width / 2), hh = std::max(1u, height / 2);

    createImage(width, height, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tSceneColor_);
    createImage(width, height, 1, 1, VK_FORMAT_D32_SFLOAT,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, tSceneDepth_);
    createImage(hw, hh, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tRays_);
    createImage(hw, hh, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tRaysBlur_);

    VkImageView sAtt[2] = {tSceneColor_.view, tSceneDepth_.view};
    VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fci.renderPass = rpScene_; fci.attachmentCount = 2; fci.pAttachments = sAtt;
    fci.width = width; fci.height = height; fci.layers = 1;
    vkCreateFramebuffer(device_, &fci, nullptr, &fbScene_);

    fci.renderPass = rpHdrClear_; fci.attachmentCount = 1;
    fci.pAttachments = &tRays_.view; fci.width = hw; fci.height = hh;
    vkCreateFramebuffer(device_, &fci, nullptr, &fbRays_);
    fci.pAttachments = &tRaysBlur_.view;
    vkCreateFramebuffer(device_, &fci, nullptr, &fbBlur_);

    auto allocOnce = [&](VkDescriptorSet& slot, VkDescriptorSetLayout l) {
        if (slot == VK_NULL_HANDLE) {
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = descPool_; ai.descriptorSetCount = 1; ai.pSetLayouts = &l;
            if (VkResult res = vkAllocateDescriptorSets(device_, &ai, &slot); res != VK_SUCCESS) {
                LOGE("vkAllocateDescriptorSets failed in ensureTargets: %d", static_cast<int>(res));
            }
        }
    };

    for (int i = 0; i < kNumBloom; ++i) {
        uint32_t bw = std::max(1u, width >> (i + 1)), bh = std::max(1u, height >> (i + 1));
        createImage(bw, bh, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT,
                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, tBloom_[i]);
        fci.renderPass = rpHdrClear_; fci.pAttachments = &tBloom_[i].view; fci.width = bw; fci.height = bh;
        vkCreateFramebuffer(device_, &fci, nullptr, &fbBloom_[i]);
        allocOnce(dsBloomDown_[i], dslBlit_);
        VkDescriptorImageInfo im{VK_NULL_HANDLE, i == 0 ? tSceneColor_.view : tBloom_[i - 1].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo sm{sClamp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet w[2]{
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsBloomDown_[i], 0, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &im, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsBloomDown_[i], 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &sm, nullptr, nullptr},
        };
        vkUpdateDescriptorSets(device_, 2, w, 0, nullptr);
    }
    for (int i = 0; i < kNumBloom - 1; ++i) {
        allocOnce(dsBloomUp_[i], dslBlit_);
        VkDescriptorImageInfo im{VK_NULL_HANDLE, tBloom_[i + 1].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo sm{sClamp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet w[2]{
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsBloomUp_[i], 0, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &im, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsBloomUp_[i], 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &sm, nullptr, nullptr},
        };
        vkUpdateDescriptorSets(device_, 2, w, 0, nullptr);
    }

    // Update blur, rays, and post descriptor sets
    {
        VkDescriptorImageInfo imR{VK_NULL_HANDLE, tRays_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo smC{sClamp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet w[2]{
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsBlur_, 0, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imR, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsBlur_, 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &smC, nullptr, nullptr},
        };
        vkUpdateDescriptorSets(device_, 2, w, 0, nullptr);
    }
    for (int e = 0; e < 2; ++e) {
        VkDescriptorBufferInfo bi{uboEye_[e].buffer, 0, sizeof(GlobalUBOData)};
        VkDescriptorImageInfo smR{sRep_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo smCmp{sCmp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo smC{sClamp_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo imSh{VK_NULL_HANDLE, tShadow_.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imW{VK_NULL_HANDLE, tWater_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imDp{VK_NULL_HANDLE, tSceneDepth_.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imV{VK_NULL_HANDLE, tVol_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet wr[8]{
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &smR, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 2, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &smCmp, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 3, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imSh, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 4, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imW, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 5, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imDp, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 6, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imV, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsRaysEye_[e], 7, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &smC, nullptr, nullptr},
        };
        vkUpdateDescriptorSets(device_, 8, wr, 0, nullptr);

        VkDescriptorImageInfo imS{VK_NULL_HANDLE, tSceneColor_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imRb{VK_NULL_HANDLE, tRaysBlur_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo imBl{VK_NULL_HANDLE, tBloom_[0].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet wp[6]{
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsPostEye_[e], 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsPostEye_[e], 1, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &smC, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsPostEye_[e], 2, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imS, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsPostEye_[e], 3, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imRb, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsPostEye_[e], 4, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imBl, nullptr, nullptr},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, dsPostEye_[e], 5, 0, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &imDp, nullptr, nullptr},
        };
        vkUpdateDescriptorSets(device_, 6, wp, 0, nullptr);
    }
    return true;
}

void VulkanRenderer::renderWater(VkCommandBuffer cmd, float time) {
    float wt[4] = {time, static_cast<float>(waterRes_), 0.0f, 0.0f};
    void* p = nullptr;
    vkMapMemory(device_, uboWater_.memory, 0, 16, 0, &p);
    std::memcpy(p, wt, 16);
    vkUnmapMemory(device_, uboWater_.memory);

    VkClearValue clr{};
    VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rbi.renderPass = rpWater_; rbi.framebuffer = fbWater_[0];
    rbi.renderArea = {{0, 0}, {static_cast<uint32_t>(waterRes_), static_cast<uint32_t>(waterRes_)}};
    rbi.clearValueCount = 1; rbi.pClearValues = &clr;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    setFullViewportNegY(cmd, waterRes_, waterRes_);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pWater_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plWater_, 0, 1, &dsWater_, 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);

    int mode = 0;
    for (int m = 1; m < 5; ++m) {
        uint32_t sz = std::max(1, waterRes_ >> m);
        rbi.framebuffer = fbWater_[m]; rbi.renderArea = {{0, 0}, {sz, sz}};
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        setFullViewportNegY(cmd, sz, sz);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pMip16_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plBlit_, 0, 1, &dsWaterMip_[m - 1], 0, nullptr);
        vkCmdPushConstants(cmd, plBlit_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int), &mode);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
    }
}

void VulkanRenderer::drawCells(VkCommandBuffer cmd, const EyeRenderParams& e,
                               const std::vector<uint32_t>& start, const std::vector<float>& lo, const std::vector<float>& hi,
                               float mar, int meshIdx, uint32_t verts, float minD, float maxD) {
    if (start.empty()) return;
    int cr = clampi(static_cast<int>(std::floor((e.camPos.z - kOZ) / kCellW)), 0, kCells - 1);
    int rowOrd[kCells], rn = 0;
    rowOrd[rn++] = cr;
    for (int d = 1; d < kCells; ++d) {
        if (cr - d >= 0) rowOrd[rn++] = cr - d;
        if (cr + d < kCells) rowOrd[rn++] = cr + d;
    }
    float ds = (meshIdx == -1) ? 1.0f : (detScale_ * detScale_);
    float tx = std::max(std::fabs(e.tanL), std::fabs(e.tanR));
    float ty = std::max(std::fabs(e.tanD), std::fabs(e.tanU));
    float hw = kCellW * 0.5f, ex = hw + mar;
    float min2 = minD * minD * ds, max2 = maxD * maxD * ds;

    for (int k = 0; k < kCells; ++k) {
        int rw = rowOrd[k], row = rw * kCells;
        float pz = kOZ + (rw + 0.5f) * kCellW - e.camPos.z;
        float hz = std::max(std::fabs(pz) - hw, 0.0f);
        int run = -1;
        for (int x = 0; x <= kCells; ++x) {
            int c = row + x;
            bool vis = false;
            if (x < kCells) {
                float l = lo[c], h = hi[c];
                if (l <= h) {
                    float px = kOX + (x + 0.5f) * kCellW - e.camPos.x;
                    float py = (l + h) * 0.5f - e.camPos.y;
                    float ey = (h - l) * 0.5f + mar;
                    float hx = std::max(std::fabs(px) - hw, 0.0f);
                    float h2 = hx * hx + hz * hz;
                    if (h2 < max2 && h2 >= min2) {
                        float lim = px * e.fwd.x + py * e.fwd.y + pz * e.fwd.z +
                                    ex * std::fabs(e.fwd.x) + ey * std::fabs(e.fwd.y) + ex * std::fabs(e.fwd.z);
                        if (lim >= 0.0f) {
                            float rx = px * e.right.x + py * e.right.y + pz * e.right.z;
                            float re = ex * std::fabs(e.right.x) + ey * std::fabs(e.right.y) + ex * std::fabs(e.right.z);
                            if (std::fabs(rx) - re <= lim * tx) {
                                float uy = px * e.up.x + py * e.up.y + pz * e.up.z;
                                float ue = ex * std::fabs(e.up.x) + ey * std::fabs(e.up.y) + ex * std::fabs(e.up.z);
                                vis = (std::fabs(uy) - ue <= lim * ty);
                            }
                        }
                    }
                }
            }
            if (vis) {
                if (run < 0) run = c;
            } else if (run >= 0) {
                uint32_t a = start[run], n = start[c] - a;
                if (n > 0) {
                    if (meshIdx == -1) {
                        vkCmdDrawIndexed(cmd, n * 6, 1, a * 6, 0, world_.nSolid);
                    } else if (meshIdx >= 0) {
                        const auto& m = world_.meshes[meshIdx];
                        vkCmdDrawIndexed(cmd, static_cast<uint32_t>(m.ib.size()), n, m.i0, m.v0, a);
                    } else {
                        vkCmdDraw(cmd, verts, n, 0, a);
                    }
                }
                run = -1;
            }
        }
    }
}

void VulkanRenderer::renderEye(VkCommandBuffer cmd, int eyeIndex, const EyeRenderParams& e) {
    if (!sceneReady_ || !ensureTargets(e.width, e.height)) return;

    GlobalUBOData u{};
    computeAsymmetricVP(e, u.vp);
    std::memcpy(u.sm, sunMat_, sizeof(sunMat_));
    Vec3 L = sunDir();
    u.cam[0] = e.camPos.x; u.cam[1] = e.camPos.y; u.cam[2] = e.camPos.z; u.cam[3] = e.time;
    u.right[0] = e.right.x; u.right[1] = e.right.y; u.right[2] = e.right.z;
    u.up[0] = e.up.x; u.up[1] = e.up.y; u.up[2] = e.up.z;
    u.fwd[0] = e.fwd.x; u.fwd[1] = e.fwd.y; u.fwd[2] = e.fwd.z; u.fwd[3] = kNear;
    u.sun[0] = L.x; u.sun[1] = L.y; u.sun[2] = L.z; u.sun[3] = e.purpleZone;
    u.res[0] = static_cast<float>(e.width); u.res[1] = static_cast<float>(e.height);
    u.res[2] = 1.0f / u.res[0]; u.res[3] = 1.0f / u.res[1];
    u.mis[0] = e.expo; u.mis[1] = e.rays; u.mis[2] = detScale_; u.mis[3] = e.srgbTarget ? 1.0f : 0.0f;
    u.tanBounds[0] = e.tanL; u.tanBounds[1] = e.tanR; u.tanBounds[2] = e.tanD; u.tanBounds[3] = e.tanU;

    void* p = nullptr;
    vkMapMemory(device_, uboEye_[eyeIndex].memory, 0, sizeof(u), 0, &p);
    std::memcpy(p, &u, sizeof(u));
    vkUnmapMemory(device_, uboEye_[eyeIndex].memory);

    VkDeviceSize off0 = 0;

    // 1. Scene Pass
    VkClearValue cls[2]{};
    cls[0].color = {{0, 0, 0, 1}};
    cls[1].depthStencil = {0.0f, 0}; // Reverse-Z clear = 0
    VkRenderPassBeginInfo rbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rbi.renderPass = rpScene_; rbi.framebuffer = fbScene_;
    rbi.renderArea = {{0, 0}, {e.width, e.height}};
    rbi.clearValueCount = 2; rbi.pClearValues = cls;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    setFullViewportNegY(cmd, e.width, e.height);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plScene_, 0, 1, &dsSceneEye_[eyeIndex], 0, nullptr);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pTerrain_);
    vkCmdBindVertexBuffers(cmd, 0, 1, &vbTerrain_.buffer, &off0);
    vkCmdBindVertexBuffers(cmd, 1, 1, &ibSolids_.buffer, &off0);
    vkCmdBindIndexBuffer(cmd, ibTerrain_.buffer, 0, VK_INDEX_TYPE_UINT32);
    drawCells(cmd, e, world_.terrain.start, world_.terrain.lo, world_.terrain.hi, 1.5f, -1, 0, 0.0f, 240.0f);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSolid_);
    vkCmdBindVertexBuffers(cmd, 0, 1, &vbMesh_.buffer, &off0);
    vkCmdBindIndexBuffer(cmd, ibMesh_.buffer, 0, VK_INDEX_TYPE_UINT32);
    for (int i = 0; i < 12; ++i) {
        auto rng = world_.solidRanges[i];
        if (rng[1] > 0) {
            const auto& m = world_.meshes[i];
            vkCmdDrawIndexed(cmd, static_cast<uint32_t>(m.ib.size()), rng[1], m.i0, m.v0, rng[0]);
        }
    }
    for (int i = 0; i < kNChunk; ++i) {
        bool big = (i > 2 && i < 6);
        vkCmdBindVertexBuffers(cmd, 1, 1, &ibChunk_[i].buffer, &off0);
        drawCells(cmd, e, world_.chunks[i].start, world_.chunks[i].lo, world_.chunks[i].hi, 3.0f, 14 + i, 0, 0.0f, i > 5 ? 30.0f : (big ? 40.0f : 96.0f));
        if (big) drawCells(cmd, e, world_.chunks[i].start, world_.chunks[i].lo, world_.chunks[i].hi, 3.0f, 20 + i, 0, 40.0f, 150.0f);
    }
    for (int i = 0; i < 6; ++i) {
        bool lod = (i == 3 || i == 4);
        vkCmdBindVertexBuffers(cmd, 1, 1, &ibProp_[i].buffer, &off0);
        drawCells(cmd, e, world_.props[i].start, world_.props[i].lo, world_.props[i].hi, 3.0f, 4 + i, 0, 0.0f, lod ? 6.0f : 110.0f);
        if (lod) drawCells(cmd, e, world_.props[i].start, world_.props[i].lo, world_.props[i].hi, 3.0f, 18 + i, 0, 6.0f, 110.0f);
    }

    if (world_.nMantas() > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pManta_);
        vkCmdBindVertexBuffers(cmd, 1, 1, &ibManta_.buffer, &off0);
        const auto& m = world_.meshes[12];
        vkCmdDrawIndexed(cmd, static_cast<uint32_t>(m.ib.size()), world_.nMantas(), m.i0, m.v0, 0);
    }
    if (world_.nFish() > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pFish_);
        vkCmdBindVertexBuffers(cmd, 1, 1, &ibFish_.buffer, &off0);
        const auto& m = world_.meshes[13];
        vkCmdDrawIndexed(cmd, static_cast<uint32_t>(m.ib.size()), world_.nFish(), m.i0, m.v0, 0);
    }

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pLeaf9_);
    vkCmdBindVertexBuffers(cmd, 0, 1, &ibBig_.buffer, &off0);
    drawCells(cmd, e, world_.big.start, world_.big.lo, world_.big.hi, 5.0f, -2, 18, 0.0f, 24.0f);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pLeaf5_);
    drawCells(cmd, e, world_.big.start, world_.big.lo, world_.big.hi, 5.0f, -2, 10, 24.0f, 58.0f);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pLeaf3_);
    vkCmdBindVertexBuffers(cmd, 0, 1, &ibBigF_.buffer, &off0);
    drawCells(cmd, e, world_.bigF.start, world_.bigF.lo, world_.bigF.hi, 5.0f, -2, 6, 58.0f, 150.0f);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pLeaf3S_);
    vkCmdBindVertexBuffers(cmd, 0, 1, &ibSmall_.buffer, &off0);
    drawCells(cmd, e, world_.small.start, world_.small.lo, world_.small.hi, 1.5f, -2, 6, 0.0f, 70.0f);

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSurf_);
    vkCmdDraw(cmd, 4, 1, 0, 0);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pBack_);
    vkCmdDraw(cmd, 4, 1, 0, 0);

    if (world_.nBubbles() > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pBubble_);
        vkCmdBindVertexBuffers(cmd, 0, 1, &ibBubbles_.buffer, &off0);
        vkCmdDraw(cmd, 4, world_.nBubbles(), 0, 0);
    }
    if (world_.nGlints() > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pGlint_);
        vkCmdBindVertexBuffers(cmd, 0, 1, &ibGl_.buffer, &off0);
        vkCmdDraw(cmd, 4, world_.nGlints(), 0, 0);
    }
    if (world_.nSnow() > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pSnow_);
        vkCmdBindVertexBuffers(cmd, 0, 1, &ibSnow_.buffer, &off0);
        vkCmdDraw(cmd, 4, world_.nSnow(), 0, 0);
    }
    vkCmdEndRenderPass(cmd);

    // 2. Half-res volumetric light shafts + depth-aware blur
    uint32_t hw = std::max(1u, e.width / 2), hh = std::max(1u, e.height / 2);
    VkClearValue clr0{};
    rbi.renderPass = rpHdrClear_; rbi.framebuffer = fbRays_;
    rbi.renderArea = {{0, 0}, {hw, hh}}; rbi.clearValueCount = 1; rbi.pClearValues = &clr0;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    setFullViewportNegY(cmd, hw, hh);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pRays_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plRays_, 0, 1, &dsRaysEye_[eyeIndex], 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);

    rbi.framebuffer = fbBlur_;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    setFullViewportNegY(cmd, hw, hh);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pRayBlur_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plBlur_, 0, 1, &dsBlur_, 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);

    // 3. Bloom downsample + additive upsample chain
    for (int i = 0; i < kNumBloom; ++i) {
        uint32_t bw = std::max(1u, e.width >> (i + 1)), bh = std::max(1u, e.height >> (i + 1));
        int mode = (i == 0) ? 1 : 2;
        rbi.renderPass = rpHdrClear_; rbi.framebuffer = fbBloom_[i];
        rbi.renderArea = {{0, 0}, {bw, bh}}; rbi.clearValueCount = 1; rbi.pClearValues = &clr0;
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        setFullViewportNegY(cmd, bw, bh);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, i == 0 ? pBloomDown0_ : pBloomDown_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plBlit_, 0, 1, &dsBloomDown_[i], 0, nullptr);
        vkCmdPushConstants(cmd, plBlit_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int), &mode);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
    }
    for (int i = kNumBloom - 2; i >= 0; --i) {
        uint32_t bw = std::max(1u, e.width >> (i + 1)), bh = std::max(1u, e.height >> (i + 1));
        int mode = 3;
        rbi.renderPass = rpHdrAdd_; rbi.framebuffer = fbBloom_[i];
        rbi.renderArea = {{0, 0}, {bw, bh}}; rbi.clearValueCount = 0;
        vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
        setFullViewportNegY(cmd, bw, bh);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pBloomUp_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plBlit_, 0, 1, &dsBloomUp_[i], 0, nullptr);
        vkCmdPushConstants(cmd, plBlit_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(int), &mode);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
    }

    // 4. Final composite into OpenXR swapchain image (+ controller laser when menu is open)
    VkFramebuffer fbOut = VK_NULL_HANDLE;
    auto it = fbPostCache_.find(e.targetView);
    if (it != fbPostCache_.end()) {
        fbOut = it->second;
    } else {
        VkFramebufferCreateInfo fci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fci.renderPass = rpPost_; fci.attachmentCount = 1; fci.pAttachments = &e.targetView;
        fci.width = e.width; fci.height = e.height; fci.layers = 1;
        vkCreateFramebuffer(device_, &fci, nullptr, &fbOut);
        fbPostCache_[e.targetView] = fbOut;
    }
    VkClearValue clrPost{}; clrPost.color = {{0.01f, 0.05f, 0.08f, 1.0f}};
    rbi.renderPass = rpPost_; rbi.framebuffer = fbOut;
    rbi.renderArea = {{0, 0}, {e.width, e.height}}; rbi.clearValueCount = 1; rbi.pClearValues = &clrPost;
    vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    setFullViewportNegY(cmd, e.width, e.height);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pPost_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, plPost_, 0, 1, &dsPostEye_[eyeIndex], 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    if (e.drawLaser) {
        struct LaserPC { float vp[16]; float p0[4]; float p1[4]; float col[4]; } lpc{};
        std::memcpy(lpc.vp, u.vp, sizeof(u.vp));
        lpc.p0[0] = e.laserStart.x; lpc.p0[1] = e.laserStart.y; lpc.p0[2] = e.laserStart.z;
        lpc.p1[0] = e.laserEnd.x; lpc.p1[1] = e.laserEnd.y; lpc.p1[2] = e.laserEnd.z;
        lpc.col[0] = 0.48f; lpc.col[1] = 0.96f; lpc.col[2] = 1.0f; lpc.col[3] = 0.95f;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pLaser_);
        vkCmdPushConstants(cmd, plLaser_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(lpc), &lpc);
        vkCmdDraw(cmd, 2, 1, 0, 0);
    }
    vkCmdEndRenderPass(cmd);
}

bool VulkanRenderer::uploadRgbaToImage(VkImage dstImage, uint32_t w, uint32_t h, const uint8_t* rgbaBytes) {
    if (!dstImage || !rgbaBytes || w == 0 || h == 0) return false;
    VkDeviceSize bytes = static_cast<VkDeviceSize>(w) * h * 4;
    GpuBuffer st;
    if (!createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, st)) return false;
    void* p = nullptr;
    vkMapMemory(device_, st.memory, 0, bytes, 0, &p);
    std::memcpy(p, rgbaBytes, static_cast<size_t>(bytes));
    vkUnmapMemory(device_, st.memory);
    VkCommandBuffer cmd = beginOneShot();
    transitionImage(cmd, dstImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(cmd, st.buffer, dstImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
    transitionImage(cmd, dstImage, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    endOneShot(cmd);
    destroyBuffer(st);
    return true;
}

void VulkanRenderer::shutdown() {
    if (!device_) return;
    vkDeviceWaitIdle(device_);
    destroyEyeTargets();
    for (auto fb : fbWater_) if (fb) vkDestroyFramebuffer(device_, fb, nullptr);
    fbWater_.clear();

    destroyBuffer(vbMesh_); destroyBuffer(ibMesh_); destroyBuffer(vbTerrain_); destroyBuffer(ibTerrain_); destroyBuffer(ibSolids_);
    for (auto& b : ibChunk_) destroyBuffer(b);
    for (auto& b : ibProp_) destroyBuffer(b);
    destroyBuffer(ibBig_); destroyBuffer(ibBigF_); destroyBuffer(ibSmall_);
    destroyBuffer(ibFish_); destroyBuffer(ibManta_); destroyBuffer(ibBubbles_); destroyBuffer(ibGl_); destroyBuffer(ibSnow_);
    for (auto& b : uboEye_) destroyBuffer(b);
    destroyBuffer(uboShadow_); destroyBuffer(uboWater_);

    destroyImage(tShadow_); destroyImage(tDummy_); destroyImage(tWater_); destroyImage(tDetail_); destroyImage(tVol_); destroyImage(tMap_);

    for (VkPipeline p : {pDetail_, pMip8_, pMip16_, pBloomDown0_, pBloomUp_, pWater_, pSolidSh_, pTerrSh_, pLeafSh_,
                         pTerrain_, pSolid_, pLeaf9_, pLeaf5_, pLeaf3_, pLeaf3S_, pFish_, pManta_, pSurf_, pBack_,
                         pBubble_, pGlint_, pSnow_, pRays_, pRayBlur_, pPost_, pLaser_}) {
        if (p) vkDestroyPipeline(device_, p, nullptr);
    }
    for (VkRenderPass rp : {rpDetail_, rpShadow_, rpWater_, rpScene_, rpHdrClear_, rpHdrAdd_, rpPost_}) {
        if (rp) vkDestroyRenderPass(device_, rp, nullptr);
    }
    for (VkPipelineLayout pl : {plScene_, plBlit_, plWater_, plRays_, plBlur_, plPost_, plLaser_}) {
        if (pl) vkDestroyPipelineLayout(device_, pl, nullptr);
    }
    for (VkDescriptorSetLayout dsl : {dslScene_, dslBlit_, dslWater_, dslRays_, dslBlur_, dslPost_}) {
        if (dsl) vkDestroyDescriptorSetLayout(device_, dsl, nullptr);
    }
    if (sRep_) vkDestroySampler(device_, sRep_, nullptr);
    if (sClamp_) vkDestroySampler(device_, sClamp_, nullptr);
    if (sCmp_) vkDestroySampler(device_, sCmp_, nullptr);
    if (descPool_) vkDestroyDescriptorPool(device_, descPool_, nullptr);
    if (cmdPool_) vkDestroyCommandPool(device_, cmdPool_, nullptr);
    device_ = VK_NULL_HANDLE;
}

} // namespace abyssal
