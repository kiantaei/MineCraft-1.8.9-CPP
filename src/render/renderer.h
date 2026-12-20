// MineCraft-CPP: world + UI renderer (pipelines, section mesh cache, frustum)
#pragma once
#include "../core/math.h"
#include "../render/atlas.h"
#include "../render/vkcontext.h"
#include "../ui/ui.h"
#include "../world/entities.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace mcpp {

class World;

class Renderer {
public:
    ~Renderer();
    bool init(VkContext* ctx, const std::string& packPath);
    void cleanup();

    // rebuild up to `maxRebuilds` section meshes near the camera
    void updateMeshes(World& world, double camX, double camZ, int viewDistance, int maxRebuilds);
    // record world draws (subpass 0). Must be inside beginFrame/endFrame.
    void recordWorld(const Mat4& vp, const Vec3f& camPos, float fogNear, float fogFar,
                     const float skyColor[3]);
    // record entity boxes (players/mobs/orbs) into the world subpass
    void recordEntities(const Mat4& vp, const Vec3f& camPos, const std::vector<Entity>& ents,
                        float now);
    // record UI draws (subpass 1)
    void recordUI(UiDrawList& list, int fbW, int fbH);

    Atlas& atlas() { return atlas_; }
    int sectionsDrawn = 0;
    int trisDrawn = 0;
    int entitiesDrawn = 0;

private:
    struct SectionGpu {
        GpuBuffer solid;
        uint32_t solidCount = 0;
        GpuBuffer translucent;
        uint32_t translucentCount = 0;
        uint64_t version = 0;
        bool valid = false;
    };

    bool createPipelines();
    bool createAtlasImage();
    void uploadAtlasIfDirty();
    void destroySectionGpu(SectionGpu& s);
    static uint64_t sectionKey(int32_t cx, int32_t sy, int32_t cz);

    VkContext* ctx_ = nullptr;
    Atlas atlas_;

    VkShaderModule chunkVert_ = VK_NULL_HANDLE, chunkFrag_ = VK_NULL_HANDLE;
    VkShaderModule uiVert_ = VK_NULL_HANDLE, uiFrag_ = VK_NULL_HANDLE;
    VkPipelineLayout chunkLayout_ = VK_NULL_HANDLE;
    VkPipeline solidPipeline_ = VK_NULL_HANDLE;
    VkPipeline translucentPipeline_ = VK_NULL_HANDLE;
    VkPipelineLayout uiLayout_ = VK_NULL_HANDLE;
    VkPipeline uiPipeline_ = VK_NULL_HANDLE;
    VkDescriptorPool descPool_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorSet atlasSet_ = VK_NULL_HANDLE;
    VkSampler atlasSampler_ = VK_NULL_HANDLE;
    VkImage atlasImage_ = VK_NULL_HANDLE;
    VkDeviceMemory atlasMemory_ = VK_NULL_HANDLE;
    VkImageView atlasView_ = VK_NULL_HANDLE;

    std::unordered_map<uint64_t, SectionGpu> meshes_;
    Mat4 lastVp_;
    bool vpValid_ = false;
    GpuBuffer entityScratch_;   // per-frame vertex upload for entity boxes
    size_t entityScratchCap_ = 0;
    GpuBuffer uiScratch_;       // per-frame UI quad upload
    size_t uiScratchCap_ = 0;
};

} // namespace mcpp
