// MineCraft-CPP: platform window abstraction (Win32 / X11) + Vulkan surface
#pragma once
#include <vulkan/vulkan.h>

#include <memory>
#include <string>

#include "../input/input.h"

namespace mcpp {

class Window {
public:
    // Creates the platform-native window; fills input state as events arrive.
    static std::unique_ptr<Window> create(const std::string& title, int width, int height,
                                          InputState& input);
    virtual ~Window();

    // Process OS message pump; returns false once the close button was pressed.
    virtual bool pollEvents() = 0;
    virtual void getFramebufferSize(int* width, int* height) = 0;
    virtual bool createVulkanSurface(VkInstance instance, VkSurfaceKHR* outSurface) = 0;
    virtual void setPointerLocked(bool locked) = 0;
    virtual bool pointerLocked() const { return pointerLocked_; }
    virtual bool wasResized() const { return resized_; }
    virtual void clearResized() { resized_ = false; }

    // Known platform instance extension names for this window system.
    static const char** requiredInstanceExtensions(uint32_t* count);

protected:
    Window() = default;
    bool resized_ = false;
    bool pointerLocked_ = false;
};

} // namespace mcpp
