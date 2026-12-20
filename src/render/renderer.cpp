#include "renderer.h"
#include "../core/log.h"
#include "../core/util.h"
#include "../world/world.h"
#include "mesher.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace mcpp {

namespace {

struct ChunkPush {
    Mat4 mvp;
    float offset[4];
    float camPos[4];
    float fog[4];
    float sky[4];
};

struct UiPush {
    Mat4 ortho;
};

std::string findShaderPath(const std::string& name) {
    const char* candidates[] = {"assets/shaders/", "../assets/shaders/",
                                "../../assets/shaders/", "src/../assets/shaders/"};
    for (const char* c : candidates) {
        std::string p = std::string(c) + name;
        if (fileExists(p)) return p;
    }
    return "";
}

VkShaderModule loadModule(VkDevice dev, const std::string& file) {
    std::string path = findShaderPath(file);
    std::vector<uint8_t> code;
    if (path.empty() || !readFileBinary(path, code)) {
        LOG_ERROR("shader not found: %s", file.c_str());
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = code.size();
    ci.pCode = reinterpret_cast<const uint32_t*>(code.data());
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(dev, &ci, nullptr, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
    return m;
}

// Gribb-Hartmann frustum planes from a column-major clip matrix
struct Frustum {
    float p[6][4];
    void fromMatrix(const Mat4& m) {
        // rows of the matrix in column-major storage
        auto row = [&](int r, int c) { return m.m[c * 4 + r]; };
        float rows[4][4];
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++) rows[r][c] = row(r, c);
        auto set = [&](int i, const float a[4]) {
            float len = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
            if (len < 1e-8f) len = 1;
            p[i][0] = a[0] / len; p[i][1] = a[1] / len; p[i][2] = a[2] / len; p[i][3] = a[3] / len;
        };
        float t[4];
        for (int c = 0; c < 4; c++) t[c] = rows[3][c] + rows[0][c];
        set(0, t); // left
        for (int c = 0; c < 4; c++) t[c] = rows[3][c] - rows[0][c];
        set(1, t); // right
        for (int c = 0; c < 4; c++) t[c] = rows[3][c] + rows[1][c];
        set(2, t); // bottom
        for (int c = 0; c < 4; c++) t[c] = rows[3][c] - rows[1][c];
        set(3, t); // top
        for (int c = 0; c < 4; c++) t[c] = rows[2][c];
        set(4, t); // near (z from 0)
        for (int c = 0; c < 4; c++) t[c] = rows[3][c] - rows[2][c];
        set(5, t); // far
    }
    bool boxVisible(float minX, float minY, float minZ, float maxX, float maxY,
                    float maxZ) const {
        for (int i = 0; i < 6; i++) {
            const float* pl = p[i];
            float px = pl[0] > 0 ? maxX : minX;
            float py = pl[1] > 0 ? maxY : minY;
            float pz = pl[2] > 0 ? maxZ : minZ;
            if (pl[0] * px + pl[1] * py + pl[2] * pz + pl[3] < 0) return false;
        }
        return true;
    }
};

} // namespace

Renderer::~Renderer() { cleanup(); }

bool Renderer::init(VkContext* ctx, const std::string& packPath) {
    ctx_ = ctx;
    atlas_.load(packPath);
    LOG_INFO("renderer: atlas ready, uploading to GPU");
    if (!createAtlasImage()) return false;
    LOG_INFO("renderer: atlas image + descriptor set ready");
    if (!createPipelines()) return false;
    LOG_INFO("renderer: pipelines ready");
    return true;
}

void Renderer::cleanup() {
    if (ctx_ == nullptr || ctx_->device() == VK_NULL_HANDLE) return;
    VkDevice dev = ctx_->device();
    for (auto& kv : meshes_) destroySectionGpu(kv.second);
    meshes_.clear();
    ctx_->destroyBuffer(entityScratch_);
    entityScratch_ = {};
    entityScratchCap_ = 0;
    ctx_->destroyBuffer(uiScratch_);
    uiScratch_ = {};
    uiScratchCap_ = 0;
    if (atlasSampler_) vkDestroySampler(dev, atlasSampler_, nullptr);
    if (atlasView_) vkDestroyImageView(dev, atlasView_, nullptr);
    if (atlasImage_) vkDestroyImage(dev, atlasImage_, nullptr);
    if (atlasMemory_) vkFreeMemory(dev, atlasMemory_, nullptr);
    if (uiPipeline_) vkDestroyPipeline(dev, uiPipeline_, nullptr);
    if (uiLayout_) vkDestroyPipelineLayout(dev, uiLayout_, nullptr);
    if (solidPipeline_) vkDestroyPipeline(dev, solidPipeline_, nullptr);
    if (translucentPipeline_) vkDestroyPipeline(dev, translucentPipeline_, nullptr);
    if (chunkLayout_) vkDestroyPipelineLayout(dev, chunkLayout_, nullptr);
    if (chunkVert_) vkDestroyShaderModule(dev, chunkVert_, nullptr);
    if (chunkFrag_) vkDestroyShaderModule(dev, chunkFrag_, nullptr);
    if (uiVert_) vkDestroyShaderModule(dev, uiVert_, nullptr);
    if (uiFrag_) vkDestroyShaderModule(dev, uiFrag_, nullptr);
    if (descPool_) vkDestroyDescriptorPool(dev, descPool_, nullptr);
    if (setLayout_) vkDestroyDescriptorSetLayout(dev, setLayout_, nullptr);
    atlasSampler_ = VK_NULL_HANDLE;
    atlasView_ = VK_NULL_HANDLE;
    atlasImage_ = VK_NULL_HANDLE;
    atlasMemory_ = VK_NULL_HANDLE;
    uiPipeline_ = solidPipeline_ = translucentPipeline_ = VK_NULL_HANDLE;
    uiLayout_ = chunkLayout_ = VK_NULL_HANDLE;
    chunkVert_ = chunkFrag_ = uiVert_ = uiFrag_ = VK_NULL_HANDLE;
    descPool_ = VK_NULL_HANDLE;
    setLayout_ = VK_NULL_HANDLE;
}

bool Renderer::createAtlasImage() {
    atlasImage_ = ctx_->createImage2D(Atlas::SIZE_PX, Atlas::SIZE_PX, VK_FORMAT_R8G8B8A8_UNORM,
                                      VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                      &atlasMemory_);
    if (atlasImage_ == VK_NULL_HANDLE) return false;
    atlasView_ = ctx_->createImageView(atlasImage_, VK_FORMAT_R8G8B8A8_UNORM);
    if (atlasView_ == VK_NULL_HANDLE) return false;

    VkSamplerCreateInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    si.magFilter = VK_FILTER_NEAREST;
    si.minFilter = VK_FILTER_NEAREST;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = 1.0f;
    if (vkCreateSampler(ctx_->device(), &si, nullptr, &atlasSampler_) != VK_SUCCESS) return false;

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo li{};
    li.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    li.bindingCount = 1;
    li.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(ctx_->device(), &li, nullptr, &setLayout_) != VK_SUCCESS)
        return false;

    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo pi{};
    pi.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pi.maxSets = 1;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &ps;
    if (vkCreateDescriptorPool(ctx_->device(), &pi, nullptr, &descPool_) != VK_SUCCESS) return false;

    VkDescriptorSetAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    ai.descriptorPool = descPool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &setLayout_;
    if (vkAllocateDescriptorSets(ctx_->device(), &ai, &atlasSet_) != VK_SUCCESS) return false;

    VkDescriptorImageInfo img{};
    img.sampler = atlasSampler_;
    img.imageView = atlasView_;
    img.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet w{};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = atlasSet_;
    w.dstBinding = 0;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &img;
    vkUpdateDescriptorSets(ctx_->device(), 1, &w, 0, nullptr);
    return true;
}

bool Renderer::createPipelines() {
    VkDevice dev = ctx_->device();
    chunkVert_ = loadModule(dev, "chunk.vert.spv");
    chunkFrag_ = loadModule(dev, "chunk.frag.spv");
    uiVert_ = loadModule(dev, "ui.vert.spv");
    uiFrag_ = loadModule(dev, "ui.frag.spv");
    if (!chunkVert_ || !chunkFrag_ || !uiVert_ || !uiFrag_) return false;

    // ---- chunk pipeline(s) ----
    VkPushConstantRange chunkRanges[2] = {
        {VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4) + sizeof(float) * 8},
        {VK_SHADER_STAGE_FRAGMENT_BIT, sizeof(Mat4) + sizeof(float) * 8, sizeof(float) * 8}};
    VkPipelineLayoutCreateInfo cli{};
    cli.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    cli.setLayoutCount = 1;
    cli.pSetLayouts = &setLayout_;
    cli.pushConstantRangeCount = 2;
    cli.pPushConstantRanges = chunkRanges;
    if (vkCreatePipelineLayout(dev, &cli, nullptr, &chunkLayout_) != VK_SUCCESS) return false;

    VkVertexInputBindingDescription bind{0, sizeof(ChunkVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attribs[3] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(ChunkVertex, x)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ChunkVertex, u)},
        {2, 0, VK_FORMAT_R32_SFLOAT, offsetof(ChunkVertex, light)},
    };
    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &bind;
    vi.vertexAttributeDescriptionCount = 3;
    vi.pVertexAttributeDescriptions = attribs;

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp{};
    vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    // Viewport/scissor are set per frame via vkCmdSetViewport/Scissor in
    // beginFrame. Declaring them dynamic is what makes pViewports/pScissors =
    // NULL legal here — without this declaration some drivers (AMD) dereference
    // the NULL pointer inside vkCreateGraphicsPipelines and crash the process.
    VkDynamicState dynStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynStates;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_BACK_BIT;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS;
    ds.depthWriteEnable = VK_TRUE;

    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_TRUE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                           VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;

    VkPipelineShaderStageCreateInfo stages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, chunkVert_, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, chunkFrag_, "main", nullptr}};

    auto makeChunkPipeline = [&](bool translucent) -> VkPipeline {
        ds.depthWriteEnable = !translucent;
        VkGraphicsPipelineCreateInfo gi{};
        gi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        gi.stageCount = 2;
        gi.pStages = stages;
        gi.pVertexInputState = &vi;
        gi.pInputAssemblyState = &ia;
        gi.pViewportState = &vp;
        gi.pRasterizationState = &rs;
        gi.pMultisampleState = &ms;
        gi.pDepthStencilState = &ds;
        gi.pColorBlendState = &cb;
        gi.pDynamicState = &dyn;
        gi.layout = chunkLayout_;
        gi.renderPass = ctx_->renderPass();
        gi.subpass = 0;
        VkPipeline p = VK_NULL_HANDLE;
        if (vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gi, nullptr, &p) != VK_SUCCESS)
            return VK_NULL_HANDLE;
        return p;
    };
    solidPipeline_ = makeChunkPipeline(false);
    translucentPipeline_ = makeChunkPipeline(true);
    if (!solidPipeline_ || !translucentPipeline_) return false;

    // ---- UI pipeline (subpass 1, no depth attachment usage) ----
    VkPushConstantRange uiRange{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4)};
    VkPipelineLayoutCreateInfo uli{};
    uli.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    uli.setLayoutCount = 1;
    uli.pSetLayouts = &setLayout_;
    uli.pushConstantRangeCount = 1;
    uli.pPushConstantRanges = &uiRange;
    if (vkCreatePipelineLayout(dev, &uli, nullptr, &uiLayout_) != VK_SUCCESS) return false;

    VkVertexInputBindingDescription ubind{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription uattribs[3] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, x)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(UiVertex, u)},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(UiVertex, r)},
    };
    VkPipelineVertexInputStateCreateInfo uvi{};
    uvi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    uvi.vertexBindingDescriptionCount = 1;
    uvi.pVertexBindingDescriptions = &ubind;
    uvi.vertexAttributeDescriptionCount = 3;
    uvi.pVertexAttributeDescriptions = uattribs;

    VkPipelineRasterizationStateCreateInfo urs = rs;
    urs.cullMode = VK_CULL_MODE_NONE;
    VkPipelineDepthStencilStateCreateInfo uds{};
    uds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    uds.depthTestEnable = VK_FALSE;
    uds.depthWriteEnable = VK_FALSE;

    VkPipelineShaderStageCreateInfo ustages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, uiVert_, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, uiFrag_, "main", nullptr}};

    VkGraphicsPipelineCreateInfo ugi{};
    ugi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    ugi.stageCount = 2;
    ugi.pStages = ustages;
    ugi.pVertexInputState = &uvi;
    ugi.pInputAssemblyState = &ia;
    ugi.pViewportState = &vp;
    ugi.pRasterizationState = &urs;
    ugi.pMultisampleState = &ms;
    ugi.pDepthStencilState = &uds;
    ugi.pColorBlendState = &cb;
    ugi.pDynamicState = &dyn;
    ugi.layout = uiLayout_;
    ugi.renderPass = ctx_->renderPass();
    ugi.subpass = 1;
    if (vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ugi, nullptr, &uiPipeline_) !=
        VK_SUCCESS)
        return false;
    return true;
}

void Renderer::uploadAtlasIfDirty() {
    if (!atlas_.uploadNeeded()) return;
    GpuBuffer staging = ctx_->createBuffer(VkDeviceSize(atlas_.pixelsBytes()),
                                           VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                               VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!staging.buffer) return;
    void* mapped = nullptr;
    if (vkMapMemory(ctx_->device(), staging.memory, 0, VkDeviceSize(atlas_.pixelsBytes()), 0,
                    &mapped) == VK_SUCCESS) {
        std::memcpy(mapped, atlas_.pixels(), atlas_.pixelsBytes());
        vkUnmapMemory(ctx_->device(), staging.memory);
        ctx_->oneShotCopyBufferToImage(staging, atlasImage_, uint32_t(Atlas::SIZE_PX),
                                       uint32_t(Atlas::SIZE_PX));
    }
    atlas_.clearUploadFlag();
}

uint64_t Renderer::sectionKey(int32_t cx, int32_t sy, int32_t cz) {
    return (uint64_t(uint32_t(cx)) << 40) | (uint64_t(uint32_t(cz)) << 8) | uint64_t(sy);
}

void Renderer::destroySectionGpu(SectionGpu& s) {
    ctx_->destroyBuffer(s.solid);
    ctx_->destroyBuffer(s.translucent);
    s = {};
}

void Renderer::updateMeshes(World& world, double camX, double camZ, int viewDistance,
                            int maxRebuilds) {
    uploadAtlasIfDirty();
    int32_t pcx = int32_t(std::floor(camX / 16.0));
    int32_t pcz = int32_t(std::floor(camZ / 16.0));
    int budget = maxRebuilds;

    auto keys = world.snapshotKeys();
    for (auto [cx, cz] : keys) {
        int dist = std::max(std::abs(cx - pcx), std::abs(cz - pcz));
        if (dist > viewDistance + 2) continue;
        uint64_t version = world.chunkVersion(cx, cz);
        for (int sy = 0; sy < 16; sy++) {
            uint64_t key = sectionKey(cx, sy, cz);
            auto it = meshes_.find(key);
            if (it != meshes_.end() && it->second.valid && it->second.version == version) continue;
            if (budget <= 0) continue;
            budget--;
            SectionMesh mesh;
            if (!meshSection(world, cx, sy, cz, atlas_, mesh) || mesh.empty()) {
                if (it != meshes_.end()) {
                    destroySectionGpu(it->second);
                    meshes_.erase(key);
                }
                continue;
            }
            SectionGpu& g = meshes_[key];
            destroySectionGpu(g);
            if (!mesh.solid.empty()) {
                size_t bytes = mesh.solid.size() * sizeof(ChunkVertex);
                g.solid = ctx_->createBuffer(VkDeviceSize(bytes), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                                               VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (g.solid.buffer) {
                    ctx_->uploadBuffer(g.solid, mesh.solid.data(), VkDeviceSize(bytes));
                    g.solidCount = uint32_t(mesh.solid.size());
                }
            }
            if (!mesh.translucent.empty()) {
                size_t bytes = mesh.translucent.size() * sizeof(ChunkVertex);
                g.translucent = ctx_->createBuffer(VkDeviceSize(bytes),
                                                   VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                                                       VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                                   VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (g.translucent.buffer) {
                    ctx_->uploadBuffer(g.translucent, mesh.translucent.data(),
                                       VkDeviceSize(bytes));
                    g.translucentCount = uint32_t(mesh.translucent.size());
                }
            }
            g.version = version;
            g.valid = true;
        }
    }
    // drop far meshes
    for (auto it = meshes_.begin(); it != meshes_.end();) {
        int32_t cx = int32_t(uint32_t(it->first >> 40));
        int32_t cz = int32_t(uint32_t((it->first >> 8) & 0xFFFFFFFF));
        int sy = int(it->first & 0xFF);
        (void)sy;
        int dist = std::max(std::abs(cx - pcx), std::abs(cz - pcz));
        if (dist > viewDistance + 2) {
            destroySectionGpu(it->second);
            it = meshes_.erase(it);
        } else {
            ++it;
        }
    }
}

void Renderer::recordWorld(const Mat4& vp, const Vec3f& camPos, float fogNear, float fogFar,
                           const float skyColor[3]) {
    lastVp_ = vp;
    vpValid_ = true;
    VkCommandBuffer cmd = ctx_->cmd();
    sectionsDrawn = 0;
    trisDrawn = 0;

    Frustum frustum;
    frustum.fromMatrix(vp);

    VkDeviceSize offset = 0;
    // collect visible sections
    struct Visible {
        SectionGpu* gpu;
        float ox, oz;
        float dist;
    };
    std::vector<Visible> visible;
    for (auto& kv : meshes_) {
        SectionGpu& g = kv.second;
        if (!g.valid) continue;
        int32_t cx = int32_t(uint32_t(kv.first >> 40));
        int32_t cz = int32_t(uint32_t((kv.first >> 8) & 0xFFFFFFFF));
        int sy = int(kv.first & 0xFF);
        float ox = float(cx * 16), oz = float(cz * 16), oy = float(sy * 16);
        if (!frustum.boxVisible(ox, oy, oz, ox + 16, oy + 16, oz + 16)) continue;
        float mx = ox + 8 - camPos.x, mz = oz + 8 - camPos.z;
        visible.push_back({&g, ox, oz, mx * mx + mz * mz});
    }

    // opaque + cutout
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, solidPipeline_);
    for (const Visible& v : visible) {
        if (!v.gpu->solidCount) continue;
        ChunkPush push{};
        push.mvp = vp;
        push.offset[0] = v.ox;
        push.offset[1] = 0;
        push.offset[2] = v.oz;
        push.camPos[0] = camPos.x;
        push.camPos[1] = camPos.y;
        push.camPos[2] = camPos.z;
        push.fog[0] = fogNear;
        push.fog[1] = fogFar;
        push.fog[2] = 1.0f;
        push.fog[3] = 0.5f; // alpha discard for cutout textures
        push.sky[0] = skyColor[0];
        push.sky[1] = skyColor[1];
        push.sky[2] = skyColor[2];
        push.sky[3] = 0;
        vkCmdPushConstants(cmd, chunkLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           sizeof(Mat4) + sizeof(float) * 8, &push);
        vkCmdPushConstants(cmd, chunkLayout_, VK_SHADER_STAGE_FRAGMENT_BIT,
                           sizeof(Mat4) + sizeof(float) * 8, sizeof(float) * 8,
                           reinterpret_cast<const uint8_t*>(&push) + sizeof(Mat4) +
                               sizeof(float) * 8);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, chunkLayout_, 0, 1,
                                &atlasSet_, 0, nullptr);
        vkCmdBindVertexBuffers(cmd, 0, 1, &v.gpu->solid.buffer, &offset);
        vkCmdDraw(cmd, v.gpu->solidCount, 1, 0, 0);
        sectionsDrawn++;
        trisDrawn += int(v.gpu->solidCount / 3);
    }

    // translucent (back-to-front)
    std::sort(visible.begin(), visible.end(),
              [](const Visible& a, const Visible& b) { return a.dist > b.dist; });
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, translucentPipeline_);
    for (const Visible& v : visible) {
        if (!v.gpu->translucentCount) continue;
        ChunkPush push{};
        push.mvp = vp;
        push.offset[0] = v.ox;
        push.offset[1] = 0;
        push.offset[2] = v.oz;
        push.camPos[0] = camPos.x;
        push.camPos[1] = camPos.y;
        push.camPos[2] = camPos.z;
        push.fog[0] = fogNear;
        push.fog[1] = fogFar;
        push.fog[2] = 1.0f;
        push.fog[3] = 0.0f;
        push.sky[0] = skyColor[0];
        push.sky[1] = skyColor[1];
        push.sky[2] = skyColor[2];
        push.sky[3] = 0;
        vkCmdPushConstants(cmd, chunkLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           sizeof(Mat4) + sizeof(float) * 8, &push);
        vkCmdPushConstants(cmd, chunkLayout_, VK_SHADER_STAGE_FRAGMENT_BIT,
                           sizeof(Mat4) + sizeof(float) * 8, sizeof(float) * 8,
                           reinterpret_cast<const uint8_t*>(&push) + sizeof(Mat4) +
                               sizeof(float) * 8);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, chunkLayout_, 0, 1,
                                &atlasSet_, 0, nullptr);
        vkCmdBindVertexBuffers(cmd, 0, 1, &v.gpu->translucent.buffer, &offset);
        vkCmdDraw(cmd, v.gpu->translucentCount, 1, 0, 0);
        trisDrawn += int(v.gpu->translucentCount / 3);
    }
}

void Renderer::recordEntities(const Mat4& vp, const Vec3f& camPos,
                              const std::vector<Entity>& ents, float now) {
    if (ents.empty()) return;
    VkCommandBuffer cmd = ctx_->cmd();
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, solidPipeline_);
    entitiesDrawn = 0;

    // per-type body colors (procedural stand-ins until real models/skins)
    auto bodyColor = [](const Entity& e) -> uint32_t {
        switch (e.type) {
            case EntityType::Player: return uint32_t(0x3E5FAF);      // steve-ish blue shirt
            case EntityType::Living:
                switch (e.livingType) {
                    case 50: return 0x4B4B4B;  // creeper
                    case 51: return 0x2F2F2F;  // skeleton
                    case 54: return 0x5FAF5F;  // zombie
                    case 92: return 0x8B5A2B;  // cow
                    case 93: return 0xE0E0E0;  // chicken
                    default:  return 0x9A6BB3;  // generic purple-ish mob
                }
            case EntityType::Object: return uint32_t(0xD4AF37);       // item gold
            case EntityType::Orb: return uint32_t(0x7FE830);          // xp green
            default: return uint32_t(0xFFFFFF);
        }
    };

    for (const Entity& e : ents) {
        if (e.invisible) continue;
        double ex = e.renderX, ey = e.renderY, ez = e.renderZ;
        double halfW = 0.3, height = 1.8;
        if (e.type == EntityType::Object) { // dropped item: small spinning box
            halfW = 0.15;
            height = 0.3;
            ey += 0.15 + 0.05 * std::sin(now * 2.0 + double(e.id)); // bob
        } else if (e.type == EntityType::Orb) {
            halfW = 0.125;
            height = 0.25;
            ey += 0.125;
        }
        // frustum-ish culling: skip very far entities
        float dx = float(ex) - camPos.x, dz = float(ez) - camPos.z;
        if (dx * dx + dz * dz > 128.0f * 128.0f) continue;

        uint32_t c = bodyColor(e);
        float r = ((c >> 16) & 0xFF) / 255.0f;
        float g = ((c >> 8) & 0xFF) / 255.0f;
        float b = (c & 0xFF) / 255.0f;
        float light = e.type == EntityType::Player ? 1.0f : 0.85f;

        // build one cube (12 tris) per entity in the chunk-vertex format
        ChunkVertex verts[36];
        int n = 0;
        AtlasTile white = atlas_.tile("white");
        float u0 = float(white.u0) + 2, v0 = float(white.v0) + 2;
        float u1 = float(white.u1) - 2, v1 = float(white.v1) - 2;
        auto quad = [&](float x0, float y0, float z0, float x1, float y1, float z1, int axis) {
            // axis: 0 = Y face (top/bottom), 1 = X face, 2 = Z face
            ChunkVertex q[4];
            q[0] = {x0, y0, z0, u0, v0, light};
            q[1] = {x1, y0, z1, u1, v0, light};
            q[2] = {x1, y1, z1, u1, v1, light};
            q[3] = {x0, y1, z0, u0, v1, light};
            if (axis == 1) { q[0].u = u0; q[1].u = u1; }
            const int idx[6] = {0, 1, 2, 0, 2, 3};
            for (int i : idx) verts[n++] = q[i];
        };
        float x0 = float(ex - halfW), x1 = float(ex + halfW);
        float y0 = float(ey), y1 = float(ey + height);
        float z0 = float(ez - halfW), z1 = float(ez + halfW);
        // top / bottom / 4 sides
        quad(x0, y1, z0, x1, y1, z1, 0);
        quad(x0, y0, z0, x1, y0, z1, 0);
        quad(x1, y0, z0, x1, y1, z1, 1);
        quad(x0, y0, z0, x0, y1, z1, 1);
        quad(x0, y0, z1, x1, y1, z1, 2);
        quad(x0, y0, z0, x1, y1, z0, 2);

        ChunkPush push{};
        push.mvp = vp;
        push.offset[0] = 0;
        push.offset[1] = 0;
        push.offset[2] = 0;
        push.camPos[0] = camPos.x;
        push.camPos[1] = camPos.y;
        push.camPos[2] = camPos.z;
        push.fog[0] = 1000.0f;
        push.fog[1] = 2000.0f;
        push.fog[2] = 1.0f;
        push.fog[3] = -1.0f; // entity mode flag: shader tints with sky.rgb
        push.sky[0] = r;
        push.sky[1] = g;
        push.sky[2] = b;

        // reuse the entity scratch buffer (rebuilt every frame)
        size_t bytes = sizeof(verts);
        if (entityScratchCap_ < bytes) {
            if (entityScratch_.buffer) ctx_->destroyBuffer(entityScratch_);
            entityScratch_ = ctx_->createBuffer(VkDeviceSize(bytes),
                                                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            entityScratchCap_ = entityScratch_.buffer ? bytes : 0;
        }
        if (!entityScratch_.buffer) return;
        void* mapped = nullptr;
        if (vkMapMemory(ctx_->device(), entityScratch_.memory, 0, VkDeviceSize(bytes), 0,
                        &mapped) != VK_SUCCESS)
            return;
        std::memcpy(mapped, verts, bytes);
        vkUnmapMemory(ctx_->device(), entityScratch_.memory);

        vkCmdPushConstants(cmd, chunkLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                           sizeof(Mat4) + sizeof(float) * 8, &push);
        vkCmdPushConstants(cmd, chunkLayout_, VK_SHADER_STAGE_FRAGMENT_BIT,
                           sizeof(Mat4) + sizeof(float) * 8, sizeof(float) * 8,
                           reinterpret_cast<const uint8_t*>(&push) + sizeof(Mat4) +
                               sizeof(float) * 8);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, chunkLayout_, 0, 1,
                                &atlasSet_, 0, nullptr);
        VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &entityScratch_.buffer, &offset);
        vkCmdDraw(cmd, uint32_t(n), 1, 0, 0);
        entitiesDrawn++;
    }
}

void Renderer::recordUI(UiDrawList& list, int fbW, int fbH) {
    if (list.vertexCount() == 0) return;
    VkCommandBuffer cmd = ctx_->cmd();
    vkCmdNextSubpass(cmd, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipeline_);
    UiPush push{Mat4::orthoPixels(float(fbW), float(fbH))};
    vkCmdPushConstants(cmd, uiLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &push);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, uiLayout_, 0, 1, &atlasSet_, 0,
                            nullptr);

    // upload quad list through a host-visible scratch buffer each frame
    size_t bytes = list.verts.size() * sizeof(UiVertex);
    if (uiScratchCap_ < bytes) {
        ctx_->destroyBuffer(uiScratch_);
        uiScratch_ = ctx_->createBuffer(VkDeviceSize(bytes),
                                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        uiScratchCap_ = uiScratch_.buffer ? bytes : 0;
        if (!uiScratch_.buffer) return;
    }
    void* mapped = nullptr;
    if (vkMapMemory(ctx_->device(), uiScratch_.memory, 0, VkDeviceSize(bytes), 0, &mapped) !=
        VK_SUCCESS)
        return;
    std::memcpy(mapped, list.verts.data(), bytes);
    vkUnmapMemory(ctx_->device(), uiScratch_.memory);
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &uiScratch_.buffer, &offset);
    vkCmdDraw(cmd, uint32_t(list.verts.size()), 1, 0, 0);
}

} // namespace mcpp
