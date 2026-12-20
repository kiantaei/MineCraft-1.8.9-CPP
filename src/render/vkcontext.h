// MineCraft-CPP: Vulkan device/swapchain core (instance, queues, render pass, sync)
#pragma once
#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace mcpp {

class Window;

struct GpuBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
};

class VkContext {
public:
    ~VkContext();
    bool init(Window* window);
    void cleanup();

    // frame loop -------------------------------------------------------------
    // Acquires an image, begins the command buffer and starts the render pass.
    // Returns false when the frame must be skipped (swapchain recreate pending).
    bool beginFrame(const float clearColor[4]);
    void endFrame();
    // Recreates the swapchain when a resize was flagged. Returns false on failure.
    bool handleResize(Window* window);
    VkCommandBuffer cmd() const { return cmdBuffers_[frameIndex_]; }
    uint32_t currentSwapImage() const { return imageIndex_; }
    bool swapchainOutOfDate() const { return framebufferResized_; }
    void requestResize() { framebufferResized_ = true; }

    // resources ---------------------------------------------------------------
    uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const;
    GpuBuffer createBuffer(VkDeviceSize bytes, VkBufferUsageFlags usage,
                           VkMemoryPropertyFlags props) const;
    void uploadBuffer(GpuBuffer& dst, const void* data, VkDeviceSize bytes);
    void destroyBuffer(GpuBuffer& b) const;
    VkImage createImage2D(uint32_t w, uint32_t h, VkFormat format,
                          VkImageUsageFlags usage, VkDeviceMemory* outMemory) const;
    // Immediate one-shot upload (own cmd buffer + submit + wait). Safe to call
    // outside the frame loop (e.g. before the first beginFrame).
    void oneShotCopyBufferToImage(GpuBuffer& staging, VkImage image, uint32_t w, uint32_t h);
    void destroyImage(VkImage image, VkDeviceMemory memory) const;
    VkImageView createImageView(VkImage image, VkFormat format) const;
    void destroyImageView(VkImageView view) const;

    // accessors ---------------------------------------------------------------
    VkDevice device() const { return device_; }
    VkPhysicalDevice physical() const { return physical_; }
    VkRenderPass renderPass() const { return renderPass_; }
    VkFormat swapFormat() const { return swapFormat_; }
    VkExtent2D swapExtent() const { return swapExtent_; }
    uint32_t graphicsFamily() const { return graphicsFamily_; }

private:
    bool createInstance(Window* window);
    bool createSurface(Window* window);
    bool pickPhysicalDevice();
    bool createLogicalDevice();
    bool createSwapchain(Window* window);
    bool createDepthResources();
    bool createRenderPass();
    bool createFramebuffers();
    bool createCommandObjects();
    bool createSyncObjects();
    void cleanupSwapchain();
    bool recreateSwapchain(Window* window);

    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    uint32_t graphicsFamily_ = UINT32_MAX;
    uint32_t presentFamily_ = UINT32_MAX;
    VkQueue graphicsQueue_ = VK_NULL_HANDLE;
    VkQueue presentQueue_ = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    std::vector<VkImage> swapImages_;
    std::vector<VkImageView> swapViews_;
    VkFormat swapFormat_ = VK_FORMAT_B8G8R8A8_SRGB;
    VkExtent2D swapExtent_ = {1280, 720};

    VkFormat depthFormat_ = VK_FORMAT_D32_SFLOAT;
    VkImage depthImage_ = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory_ = VK_NULL_HANDLE;
    VkImageView depthView_ = VK_NULL_HANDLE;

    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers_;

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> cmdBuffers_; // one per frame in flight

    static constexpr uint32_t MAX_FRAMES = 2;
    VkSemaphore imageAvailable_[MAX_FRAMES] = {};
    VkSemaphore renderFinished_[MAX_FRAMES] = {};
    VkFence inFlight_[MAX_FRAMES] = {};
    std::vector<VkFence> imageFences_; // per swap image

    uint32_t frameIndex_ = 0;
    uint32_t imageIndex_ = 0;
    bool framebufferResized_ = false;
};

} // namespace mcpp
