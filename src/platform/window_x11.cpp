// MineCraft-CPP: X11 window + input + Vulkan surface (Linux build path)
#include "window.h"
#include "../core/log.h"

#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <vulkan/vulkan_xlib.h>

#include <cstring>
#include <memory>

namespace mcpp {

namespace {

Key keysymToKey(KeySym ks) {
    switch (ks) {
        case XK_w: case XK_W: return Key::W;
        case XK_a: case XK_A: return Key::A;
        case XK_s: case XK_S: return Key::S;
        case XK_d: case XK_D: return Key::D;
        case XK_space: return Key::Space;
        case XK_Shift_L: case XK_Shift_R: return Key::Shift;
        case XK_Control_L: case XK_Control_R: return Key::Ctrl;
        case XK_Alt_L: case XK_Alt_R: return Key::Alt;
        case XK_t: case XK_T: return Key::T;
        case XK_slash: return Key::Slash;
        case XK_Return: case XK_KP_Enter: return Key::Enter;
        case XK_Escape: return Key::Esc;
        case XK_e: case XK_E: return Key::E;
        case XK_Tab: return Key::Tab;
        case XK_Up: return Key::Up;
        case XK_Down: return Key::Down;
        case XK_Left: return Key::Left;
        case XK_Right: return Key::Right;
        case XK_1: return Key::Num1;
        case XK_2: return Key::Num2;
        case XK_3: return Key::Num3;
        case XK_4: return Key::Num4;
        case XK_5: return Key::Num5;
        case XK_6: return Key::Num6;
        case XK_7: return Key::Num7;
        case XK_8: return Key::Num8;
        case XK_9: return Key::Num9;
        case XK_bracketleft: return Key::BracketL;
        case XK_bracketright: return Key::BracketR;
        case XK_F3: return Key::F3;
        default: return Key::Count;
    }
}

class X11Window final : public Window {
public:
    ~X11Window() override {
        if (display_) {
            if (hiddenCursor_) XFreeCursor(display_, hiddenCursor_);
            if (win_) XDestroyWindow(display_, win_);
            XCloseDisplay(display_);
        }
    }

    bool create(const std::string& title, int width, int height, InputState& input) {
        input_ = &input;
        display_ = XOpenDisplay(nullptr);
        if (!display_) {
            LOG_ERROR("cannot open X display");
            return false;
        }
        int screen = DefaultScreen(display_);
        ::Window root = RootWindow(display_, screen);
        XSetWindowAttributes attrs{};
        attrs.event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                           PointerMotionMask | StructureNotifyMask | FocusChangeMask;
        win_ = XCreateWindow(display_, root, 0, 0, static_cast<unsigned>(width),
                             static_cast<unsigned>(height), 0, CopyFromParent, InputOutput,
                             CopyFromParent, CWEventMask, &attrs);
        XStoreName(display_, win_, title.c_str());
        deleteAtom_ = XInternAtom(display_, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(display_, win_, &deleteAtom_, 1);
        XMapWindow(display_, win_);
        XFlush(display_);
        XkbSetDetectableAutoRepeat(display_, True, nullptr);
        width_ = width;
        height_ = height;

        Pixmap pm = XCreatePixmap(display_, win_, 1, 1, 1);
        XColor color{};
        color.pixel = 0;
        hiddenCursor_ = XCreatePixmapCursor(display_, pm, pm, &color, &color, 0, 0);
        XFreePixmap(display_, pm);
        return true;
    }

    bool pollEvents() override {
        while (XPending(display_)) {
            XEvent ev{};
            XNextEvent(display_, &ev);
            switch (ev.type) {
                case ClientMessage:
                    if (static_cast<unsigned long>(ev.xclient.data.l[0]) == deleteAtom_)
                        input_->closeRequested = true;
                    break;
                case ConfigureNotify:
                    if (ev.xconfigure.width != width_ || ev.xconfigure.height != height_) {
                        width_ = ev.xconfigure.width;
                        height_ = ev.xconfigure.height;
                        resized_ = true;
                    }
                    break;
                case KeyPress:
                case KeyRelease: {
                    KeySym ks = XK_VoidSymbol;
                    char buf[32] = {};
                    XLookupString(&ev.xkey, buf, sizeof(buf), &ks, nullptr);
                    Key k = keysymToKey(ks);
                    if (k != Key::Count) {
                        if (ev.type == KeyPress) input_->press(k);
                        else input_->release(k);
                    }
                    if (ev.type == KeyPress) {
                        for (int i = 0; buf[i] && i < 32; i++)
                            input_->pushCodepoint(static_cast<unsigned char>(buf[i])); // latin-1
                    }
                    break;
                }
                case ButtonPress:
                case ButtonRelease: {
                    bool down = ev.type == ButtonPress;
                    if (ev.xbutton.button == Button1) input_->mouseLeft = down;
                    if (ev.xbutton.button == Button3) input_->mouseRight = down;
                    if (ev.xbutton.button == Button2) input_->mouseMiddle = down;
                    if (down && ev.xbutton.button == Button4) input_->scroll += 1;
                    if (down && ev.xbutton.button == Button5) input_->scroll -= 1;
                    break;
                }
                case MotionNotify: {
                    if (pointerLocked_) {
                        int cx = width_ / 2, cy = height_ / 2;
                        input_->mouseDX += float(ev.xmotion.x - cx);
                        input_->mouseDY += float(ev.xmotion.y - cy);
                        XWarpPointer(display_, None, win_, 0, 0, 0, 0, cx, cy);
                    }
                    break;
                }
                default:
                    break;
            }
        }
        XFlush(display_);
        return !input_->closeRequested;
    }

    void getFramebufferSize(int* w, int* h) override {
        ::Window root;
        int x, y;
        unsigned ww = 0, wh = 0, bw = 0, depth = 0;
        if (XGetGeometry(display_, win_, &root, &x, &y, &ww, &wh, &bw, &depth)) {
            if (int(ww) != width_ || int(wh) != height_) {
                width_ = int(ww);
                height_ = int(wh);
                resized_ = true;
            }
        }
        *w = width_;
        *h = height_;
    }

    bool createVulkanSurface(VkInstance instance, VkSurfaceKHR* out) override {
        VkXlibSurfaceCreateInfoKHR ci{};
        ci.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
        ci.dpy = display_;
        ci.window = win_;
        return vkCreateXlibSurfaceKHR(instance, &ci, nullptr, out) == VK_SUCCESS;
    }

    void setPointerLocked(bool locked) override {
        if (locked == pointerLocked_) return;
        pointerLocked_ = locked;
        input_->pointerLocked = locked;
        if (locked) {
            XGrabPointer(display_, win_, True, 0, GrabModeAsync, GrabModeAsync, win_, None,
                         CurrentTime);
            XDefineCursor(display_, win_, hiddenCursor_);
            XWarpPointer(display_, None, win_, 0, 0, 0, 0, width_ / 2, height_ / 2);
        } else {
            XUngrabPointer(display_, CurrentTime);
            XUndefineCursor(display_, win_);
        }
        XFlush(display_);
    }

private:
    Display* display_ = nullptr;
    ::Window win_ = 0;
    InputState* input_ = nullptr;
    Atom deleteAtom_ = 0;
    Cursor hiddenCursor_ = 0;
    int width_ = 0, height_ = 0;
};

} // namespace

Window::~Window() = default;

std::unique_ptr<Window> Window::create(const std::string& title, int width, int height,
                                       InputState& input) {
    auto w = std::make_unique<X11Window>();
    if (!w->create(title, width, height, input)) return nullptr;
    return w;
}

const char** Window::requiredInstanceExtensions(uint32_t* count) {
    static const char* exts[] = {"VK_KHR_surface", "VK_KHR_xlib_surface"};
    *count = 2;
    return exts;
}

} // namespace mcpp
