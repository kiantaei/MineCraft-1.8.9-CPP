#include "vkcontext.h"
#include "../core/log.h"
#include "../platform/window.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace mcpp {

#define VK_CHECK(expr)                                                        \
    do {                                                                      \
        VkResult _r = (expr);                                                 \
        if (_r != VK_SUCCESS) {                                               \
            LOG_ERROR("Vulkan call failed: %s -> %d (%s:%d)", #expr, int(_r), \
                      __FILE__, __LINE__);                                    \
            return false;                                                     \
        }                                                                     \
    } while (0)

VkContext::~VkContext() { cleanup(); }

bool VkContext::createInstance(Window* window) {
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "MineCraft-CPP";
    app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    app.pEngineName = "mcpp";
    app.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    app.apiVersion = VK_API_VERSION_1_0;

    uint32_t extCount = 0;
    const char** exts = Window::requiredInstanceExtensions(&extCount);
    std::vector<const char*> enabled(exts, exts + extCount);

    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    ci.enabledExtensionCount = uint32_t(enabled.size());
    ci.ppEnabledExtensionNames = enabled.data();
    VK_CHECK(vkCreateInstance(&ci, nullptr, &instance_));
    return true;
}

bool VkContext::createSurface(Window* window) {
    return window->createVulkanSurface(instance_, &surface_);
}

bool VkContext::pickPhysicalDevice() {
    uint32_t count = 0;
    VK_CHECK(vkEnumeratePhysicalDevices(instance_, &count, nullptr));
    if (count == 0) {
        LOG_ERROR("no Vulkan-capable GPU found");
        return false;
    }
    std::vector<VkPhysicalDevice> devices(count);
    VK_CHECK(vkEnumeratePhysicalDevices(instance_, &count, devices.data()));

    VkPhysicalDevice best = VK_NULL_HANDLE;
    int bestScore = -1;
    for (VkPhysicalDevice dev : devices) {
        uint32_t qCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &qCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(qCount);
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &qCount, queues.data());

        bool hasGraphics = false, hasPresent = false;
        for (uint32_t i = 0; i < qCount; i++) {
            if (queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) hasGraphics = true;
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(dev, i, surface_, &present);
            if (present) hasPresent = true;
        }
        if (!hasGraphics || !hasPresent) continue;

        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(dev, &props);
        int score = (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 1000 : 100;
        score += int(queues.size());
        if (score > bestScore) {
            bestScore = score;
            best = dev;
            // remember family indices
            for (uint32_t i = 0; i < qCount; i++) {
                if (queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) graphicsFamily_ = i;
                VkBool32 present = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(dev, i, surface_, &present);
                if (present) presentFamily_ = i;
            }
        }
    }
    if (best == VK_NULL_HANDLE || graphicsFamily_ == UINT32_MAX || presentFamily_ == UINT32_MAX) {
        LOG_ERROR("no GPU with graphics+present queues");
        return false;
    }
    physical_ = best;
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physical_, &props);
    LOG_INFO("GPU: %s", props.deviceName);
    return true;
}

bool VkContext::createLogicalDevice() {
    std::set<uint32_t> families{graphicsFamily_, presentFamily_};
    float priority = 1.0f;
    std::vector<VkDeviceQueueCreateInfo> qInfos;
    for (uint32_t fam : families) {
        VkDeviceQueueCreateInfo qi{};
        qi.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qi.queueFamilyIndex = fam;
        qi.queueCount = 1;
        qi.pQueuePriorities = &priority;
        qInfos.push_back(qi);
    }
    VkPhysicalDeviceFeatures features{};
    const char* swapchainExt = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo di{};
    di.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    di.queueCreateInfoCount = uint32_t(qInfos.size());
    di.pQueueCreateInfos = qInfos.data();
    di.enabledExtensionCount = 1;
    di.ppEnabledExtensionNames = &swapchainExt;
    di.pEnabledFeatures = &features;
    VK_CHECK(vkCreateDevice(physical_, &di, nullptr, &device_));
    vkGetDeviceQueue(device_, graphicsFamily_, 0, &graphicsQueue_);
    vkGetDeviceQueue(device_, presentFamily_, 0, &presentQueue_);
    return true;
}

bool VkContext::createSwapchain(Window* window) {
    VkSurfaceCapabilitiesKHR caps{};
    VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps));

    uint32_t fmtCount = 0;
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &fmtCount, nullptr));
    std::vector<VkSurfaceFormatKHR> formats(fmtCount);
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &fmtCount, formats.data()));
    swapFormat_ = formats[0].format;
    for (const VkSurfaceFormatKHR& f : formats) {
        if ((f.format == VK_FORMAT_B8G8R8A8_SRGB || f.format == VK_FORMAT_R8G8B8A8_SRGB) &&
            f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            swapFormat_ = f.format;
            break;
        }
    }

    uint32_t pmCount = 0;
    VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &pmCount, nullptr));
    std::vector<VkPresentModeKHR> modes(pmCount);
    VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(physical_, surface_, &pmCount, modes.data()));
    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR; // always supported
    for (VkPresentModeKHR m : modes) {
        if (m == VK_PRESENT_MODE_MAILBOX_KHR) presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
        else if (m == VK_PRESENT_MODE_IMMEDIATE_KHR && presentMode != VK_PRESENT_MODE_MAILBOX_KHR)
            presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
    }

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {
        int w = 0, h = 0;
        window->getFramebufferSize(&w, &h);
        extent.width = std::min(uint32_t(w), caps.maxImageExtent.width);
        extent.height = std::min(uint32_t(h), caps.maxImageExtent.height);
        extent.width = std::max(extent.width, caps.minImageExtent.width);
        extent.height = std::max(extent.height, caps.minImageExtent.height);
    }
    swapExtent_ = extent;

    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount)
        imageCount = caps.maxImageCount;

    std::vector<uint32_t> families{graphicsFamily_, presentFamily_};
    VkSwapchainCreateInfoKHR sci{};
    sci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    sci.surface = surface_;
    sci.minImageCount = imageCount;
    sci.imageFormat = swapFormat_;
    sci.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    sci.imageExtent = swapExtent_;
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (graphicsFamily_ != presentFamily_) {
        sci.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        sci.queueFamilyIndexCount = 2;
        sci.pQueueFamilyIndices = families.data();
    } else {
        sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    sci.preTransform = caps.currentTransform;
    sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    sci.presentMode = presentMode;
    sci.clipped = VK_TRUE;
    sci.oldSwapchain = VK_NULL_HANDLE;
    VK_CHECK(vkCreateSwapchainKHR(device_, &sci, nullptr, &swapchain_));

    uint32_t n = 0;
    VK_CHECK(vkGetSwapchainImagesKHR(device_, swapchain_, &n, nullptr));
    swapImages_.resize(n);
    VK_CHECK(vkGetSwapchainImagesKHR(device_, swapchain_, &n, swapImages_.data()));

    swapViews_.resize(n);
    for (uint32_t i = 0; i < n; i++)
        swapViews_[i] = createImageView(swapImages_[i], swapFormat_);
    return true;
}

bool VkContext::createDepthResources() {
    // choose a supported depth format
    VkFormat candidates[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT,
                             VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D16_UNORM};
    depthFormat_ = VK_FORMAT_UNDEFINED;
    for (VkFormat f : candidates) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(physical_, f, &props);
        if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
            depthFormat_ = f;
            break;
        }
    }
    if (depthFormat_ == VK_FORMAT_UNDEFINED) return false;

    depthImage_ = createImage2D(swapExtent_.width, swapExtent_.height, depthFormat_,
                                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, &depthMemory_);
    if (depthImage_ == VK_NULL_HANDLE) return false;
    depthView_ = createImageView(depthImage_, depthFormat_);
    return depthView_ != VK_NULL_HANDLE;
}

bool VkContext::createRenderPass() {
    VkAttachmentDescription color{};
    color.format = swapFormat_;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentDescription depth{};
    depth.format = depthFormat_;
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthRef{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkSubpassDescription world{};
    world.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    world.colorAttachmentCount = 1;
    world.pColorAttachments = &colorRef;
    world.pDepthStencilAttachment = &depthRef;

    VkSubpassDescription ui{};
    ui.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    ui.colorAttachmentCount = 1;
    ui.pColorAttachments = &colorRef;

    std::vector<VkAttachmentDescription> atts{color, depth};

    VkSubpassDependency extToWorld{};
    extToWorld.srcSubpass = VK_SUBPASS_EXTERNAL;
    extToWorld.dstSubpass = 0;
    extToWorld.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    extToWorld.srcAccessMask = 0;
    extToWorld.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    extToWorld.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkSubpassDependency worldToUi{};
    worldToUi.srcSubpass = 0;
    worldToUi.dstSubpass = 1;
    worldToUi.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    worldToUi.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    worldToUi.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    worldToUi.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkSubpassDependency uiToExt{};
    uiToExt.srcSubpass = 1;
    uiToExt.dstSubpass = VK_SUBPASS_EXTERNAL;
    uiToExt.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    uiToExt.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    uiToExt.dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
    uiToExt.dstAccessMask = 0;

    VkSubpassDependency deps[3] = {extToWorld, worldToUi, uiToExt};

    VkSubpassDescription subs[2] = {world, ui};
    VkRenderPassCreateInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rp.attachmentCount = uint32_t(atts.size());
    rp.pAttachments = atts.data();
    rp.subpassCount = 2;
    rp.pSubpasses = subs;
    rp.dependencyCount = 3;
    rp.pDependencies = deps;
    VK_CHECK(vkCreateRenderPass(device_, &rp, nullptr, &renderPass_));
    return true;
}

bool VkContext::createFramebuffers() {
    framebuffers_.resize(swapViews_.size());
    for (size_t i = 0; i < swapViews_.size(); i++) {
        VkImageView views[2] = {swapViews_[i], depthView_};
        VkFramebufferCreateInfo fi{};
        fi.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fi.renderPass = renderPass_;
        fi.attachmentCount = 2;
        fi.pAttachments = views;
        fi.width = swapExtent_.width;
        fi.height = swapExtent_.height;
        fi.layers = 1;
        VK_CHECK(vkCreateFramebuffer(device_, &fi, nullptr, &framebuffers_[i]));
    }
    return true;
}

bool VkContext::createCommandObjects() {
    VkCommandPoolCreateInfo pi{};
    pi.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pi.queueFamilyIndex = graphicsFamily_;
    VK_CHECK(vkCreateCommandPool(device_, &pi, nullptr, &commandPool_));

    cmdBuffers_.resize(MAX_FRAMES);
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = commandPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = MAX_FRAMES;
    VK_CHECK(vkAllocateCommandBuffers(device_, &ai, cmdBuffers_.data()));
    return true;
}

bool VkContext::createSyncObjects() {
    VkSemaphoreCreateInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    VkFenceCreateInfo fi{};
    fi.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (uint32_t i = 0; i < MAX_FRAMES; i++) {
        VK_CHECK(vkCreateSemaphore(device_, &si, nullptr, &imageAvailable_[i]));
        VK_CHECK(vkCreateSemaphore(device_, &si, nullptr, &renderFinished_[i]));
        VK_CHECK(vkCreateFence(device_, &fi, nullptr, &inFlight_[i]));
    }
    imageFences_.assign(swapImages_.size(), VK_NULL_HANDLE);
    return true;
}

bool VkContext::init(Window* window) {
    if (!createInstance(window)) return false;
    if (!createSurface(window)) return false;
    if (!pickPhysicalDevice()) return false;
    if (!createLogicalDevice()) return false;
    if (!createSwapchain(window)) return false;
    if (!createDepthResources()) return false;
    if (!createRenderPass()) return false;
    if (!createFramebuffers()) return false;
    if (!createCommandObjects()) return false;
    if (!createSyncObjects()) return false;
    LOG_INFO("Vulkan initialized: %ux%u, %zu swap images", swapExtent_.width,
             swapExtent_.height, swapImages_.size());
    return true;
}

void VkContext::cleanupSwapchain() {
    for (VkFramebuffer fb : framebuffers_)
        if (fb) vkDestroyFramebuffer(device_, fb, nullptr);
    framebuffers_.clear();
    for (VkImageView v : swapViews_)
        if (v) vkDestroyImageView(device_, v, nullptr);
    swapViews_.clear();
    if (depthView_) { vkDestroyImageView(device_, depthView_, nullptr); depthView_ = VK_NULL_HANDLE; }
    if (depthImage_) { vkDestroyImage(device_, depthImage_, nullptr); depthImage_ = VK_NULL_HANDLE; }
    if (depthMemory_) { vkFreeMemory(device_, depthMemory_, nullptr); depthMemory_ = VK_NULL_HANDLE; }
    if (swapchain_) { vkDestroySwapchainKHR(device_, swapchain_, nullptr); swapchain_ = VK_NULL_HANDLE; }
    swapImages_.clear();
}

bool VkContext::recreateSwapchain(Window* window) {
    vkDeviceWaitIdle(device_);
    VkExtent2D old = swapExtent_;
    cleanupSwapchain();
    if (!createSwapchain(window)) return false;
    if (!createDepthResources()) return false;
    // render pass depends only on formats, which rarely change; keep it
    if (!createFramebuffers()) return false;
    imageFences_.assign(swapImages_.size(), VK_NULL_HANDLE);
    framebufferResized_ = false;
    LOG_INFO("swapchain recreated: %ux%u (was %ux%u)", swapExtent_.width, swapExtent_.height,
             old.width, old.height);
    return true;
}

void VkContext::cleanup() {
    if (device_ == VK_NULL_HANDLE) {
        if (surface_ && instance_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
        if (instance_) vkDestroyInstance(instance_, nullptr);
        return;
    }
    vkDeviceWaitIdle(device_);
    cleanupSwapchain();
    if (renderPass_) vkDestroyRenderPass(device_, renderPass_, nullptr);
    for (uint32_t i = 0; i < MAX_FRAMES; i++) {
        if (imageAvailable_[i]) vkDestroySemaphore(device_, imageAvailable_[i], nullptr);
        if (renderFinished_[i]) vkDestroySemaphore(device_, renderFinished_[i], nullptr);
        if (inFlight_[i]) vkDestroyFence(device_, inFlight_[i], nullptr);
    }
    if (commandPool_) vkDestroyCommandPool(device_, commandPool_, nullptr);
    vkDestroyDevice(device_, nullptr);
    if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    if (instance_) vkDestroyInstance(instance_, nullptr);
    device_ = VK_NULL_HANDLE;
    instance_ = VK_NULL_HANDLE;
}

// ---------------------------------------------------------------- frame loop

bool VkContext::beginFrame(const float clearColor[4]) {
    vkWaitForFences(device_, 1, &inFlight_[frameIndex_], VK_TRUE, UINT64_MAX);

    uint32_t image = 0;
    VkResult r = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX,
                                       imageAvailable_[frameIndex_], VK_NULL_HANDLE, &image);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
        framebufferResized_ = true;
        return false;
    }
    if (r == VK_SUBOPTIMAL_KHR) framebufferResized_ = true;
    else if (r != VK_SUCCESS) return false;

    // wait for this image not to be in flight
    if (imageFences_[image] != VK_NULL_HANDLE)
        vkWaitForFences(device_, 1, &imageFences_[image], VK_TRUE, UINT64_MAX);
    imageFences_[image] = inFlight_[frameIndex_];
    imageIndex_ = image;

    vkResetFences(device_, 1, &inFlight_[frameIndex_]);
    VkCommandBuffer cmdBuf = cmdBuffers_[frameIndex_];
    vkResetCommandBuffer(cmdBuf, 0);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    if (vkBeginCommandBuffer(cmdBuf, &bi) != VK_SUCCESS) return false;

    VkClearValue clears[2];
    clears[0].color = {{clearColor[0], clearColor[1], clearColor[2], clearColor[3]}};
    clears[1].depthStencil = {1.0f, 0};

    VkRenderPassBeginInfo rp{};
    rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rp.renderPass = renderPass_;
    rp.framebuffer = framebuffers_[image];
    rp.renderArea.offset = {0, 0};
    rp.renderArea.extent = swapExtent_;
    rp.clearValueCount = 2;
    rp.pClearValues = clears;
    vkCmdBeginRenderPass(cmdBuf, &rp, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp{0.0f, 0.0f, float(swapExtent_.width), float(swapExtent_.height), 0.0f, 1.0f};
    VkRect2D sc{{0, 0}, swapExtent_};
    vkCmdSetViewport(cmdBuf, 0, 1, &vp);
    vkCmdSetScissor(cmdBuf, 0, 1, &sc);
    return true;
}

bool VkContext::handleResize(Window* window) {
    if (!framebufferResized_) return true;
    return recreateSwapchain(window);
}

void VkContext::endFrame() {
    VkCommandBuffer cmdBuf = cmdBuffers_[frameIndex_];
    vkCmdEndRenderPass(cmdBuf);
    if (vkEndCommandBuffer(cmdBuf) != VK_SUCCESS) return;

    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    VkSemaphore waitSems[] = {imageAvailable_[frameIndex_]};
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = waitSems;
    si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmdBuf;
    VkSemaphore signalSems[] = {renderFinished_[frameIndex_]};
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = signalSems;
    if (vkQueueSubmit(graphicsQueue_, 1, &si, inFlight_[frameIndex_]) != VK_SUCCESS) return;

    VkPresentInfoKHR pi{};
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = signalSems;
    pi.swapchainCount = 1;
    pi.pSwapchains = &swapchain_;
    pi.pImageIndices = &imageIndex_;
    VkResult r = vkQueuePresentKHR(presentQueue_, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) framebufferResized_ = true;

    frameIndex_ = (frameIndex_ + 1) % MAX_FRAMES;
}

// ---------------------------------------------------------------- resources

uint32_t VkContext::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
    VkPhysicalDeviceMemoryProperties mp{};
    vkGetPhysicalDeviceMemoryProperties(physical_, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props)
            return i;
    return UINT32_MAX;
}

GpuBuffer VkContext::createBuffer(VkDeviceSize bytes, VkBufferUsageFlags usage,
                                  VkMemoryPropertyFlags props) const {
    GpuBuffer out;
    VkBufferCreateInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bi.size = bytes;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device_, &bi, nullptr, &out.buffer) != VK_SUCCESS) return out;
    out.size = bytes;

    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(device_, out.buffer, &req);
    uint32_t type = findMemoryType(req.memoryTypeBits, props);
    if (type == UINT32_MAX) { vkDestroyBuffer(device_, out.buffer, nullptr); out.buffer = VK_NULL_HANDLE; return out; }
    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = type;
    if (vkAllocateMemory(device_, &ai, nullptr, &out.memory) != VK_SUCCESS) {
        vkDestroyBuffer(device_, out.buffer, nullptr);
        out.buffer = VK_NULL_HANDLE;
        return out;
    }
    vkBindBufferMemory(device_, out.buffer, out.memory, 0);
    return out;
}

void VkContext::uploadBuffer(GpuBuffer& dst, const void* data, VkDeviceSize bytes) {
    // staging copy to DEVICE_LOCAL — recorded into the current frame's command
    // buffer (caller runs this inside updateMeshes before beginFrame records
    // fresh commands; the copy must therefore be submitted immediately).
    GpuBuffer staging = createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!staging.buffer) return;
    void* mapped = nullptr;
    if (vkMapMemory(device_, staging.memory, 0, bytes, 0, &mapped) == VK_SUCCESS) {
        std::memcpy(mapped, data, size_t(bytes));
        vkUnmapMemory(device_, staging.memory);
    }

    // one-shot submit outside the frame loop
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = commandPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(device_, &ai, &cmd) != VK_SUCCESS || !cmd) {
        destroyBuffer(staging);
        return;
    }
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) {
        vkFreeCommandBuffers(device_, commandPool_, 1, &cmd);
        destroyBuffer(staging);
        return;
    }
    VkBufferCopy region{0, 0, bytes};
    vkCmdCopyBuffer(cmd, staging.buffer, dst.buffer, 1, &region);
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VkFence fence = VK_NULL_HANDLE;
    VkFenceCreateInfo fi{};
    fi.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    vkCreateFence(device_, &fi, nullptr, &fence);
    vkQueueSubmit(graphicsQueue_, 1, &si, fence);
    vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX);
    vkDestroyFence(device_, fence, nullptr);
    vkFreeCommandBuffers(device_, commandPool_, 1, &cmd);
    destroyBuffer(staging);
}

void VkContext::destroyBuffer(GpuBuffer& b) const {
    if (b.buffer) vkDestroyBuffer(device_, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(device_, b.memory, nullptr);
    b = {};
}

VkImage VkContext::createImage2D(uint32_t w, uint32_t h, VkFormat format,
                                 VkImageUsageFlags usage, VkDeviceMemory* outMemory) const {
    VkImageCreateInfo ii{};
    ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = format;
    ii.extent = {w, h, 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage image = VK_NULL_HANDLE;
    if (vkCreateImage(device_, &ii, nullptr, &image) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(device_, image, &req);
    uint32_t type = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) { vkDestroyImage(device_, image, nullptr); return VK_NULL_HANDLE; }
    VkMemoryAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = type;
    if (vkAllocateMemory(device_, &ai, nullptr, outMemory) != VK_SUCCESS) {
        vkDestroyImage(device_, image, nullptr);
        return VK_NULL_HANDLE;
    }
    vkBindImageMemory(device_, image, *outMemory, 0);
    return image;
}

// (copyBufferToImage was superseded by oneShotCopyBufferToImage: uploads now
//  happen outside the frame loop, so recording into cmdBuffers_[frameIndex_]
//  before vkBeginCommandBuffer would be lost — and undefined on some drivers.)

void VkContext::oneShotCopyBufferToImage(GpuBuffer& staging, VkImage image, uint32_t w, uint32_t h) {
    // allocate a short-lived command buffer from the (resettable) pool
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = commandPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(device_, &ai, &cmd) != VK_SUCCESS || !cmd) {
        destroyBuffer(staging);
        return;
    }
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) {
        vkFreeCommandBuffers(device_, commandPool_, 1, &cmd);
        destroyBuffer(staging);
        return;
    }
    VkImageMemoryBarrier bar{};
    bar.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    bar.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    bar.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    bar.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bar.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bar.image = image;
    bar.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    bar.srcAccessMask = 0;
    bar.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                          VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &bar);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(cmd, staging.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                           &region);
    bar.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    bar.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    bar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    bar.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                         &bar);
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VkFence fence = VK_NULL_HANDLE;
    VkFenceCreateInfo fi{};
    fi.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    vkCreateFence(device_, &fi, nullptr, &fence);
    vkQueueSubmit(graphicsQueue_, 1, &si, fence);
    vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX);
    vkDestroyFence(device_, fence, nullptr);
    vkFreeCommandBuffers(device_, commandPool_, 1, &cmd);
    destroyBuffer(staging);
}

void VkContext::destroyImage(VkImage image, VkDeviceMemory memory) const {
    if (image) vkDestroyImage(device_, image, nullptr);
    if (memory) vkFreeMemory(device_, memory, nullptr);
}

VkImageView VkContext::createImageView(VkImage image, VkFormat format) const {
    VkImageViewCreateInfo vi{};
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    vkCreateImageView(device_, &vi, nullptr, &view);
    return view;
}

void VkContext::destroyImageView(VkImageView view) const {
    if (view) vkDestroyImageView(device_, view, nullptr);
}

} // namespace mcpp
