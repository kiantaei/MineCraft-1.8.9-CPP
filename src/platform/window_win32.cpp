// MineCraft-CPP: Win32 window + input + Vulkan surface (Windows build path)
#include "window.h"
#include "../core/log.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE // wide-char APIs: IDC_ARROW -> IDC_ARROWW etc.
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <vulkan/vulkan_win32.h>

#include <cstring>
#include <memory>

namespace mcpp {

namespace {

#ifndef GET_X_LPARAM
#define GET_X_LPARAM(lp) ((int)(short)((unsigned long)(lp) & 0xFFFF))
#endif
#ifndef GET_Y_LPARAM
#define GET_Y_LPARAM(lp) ((int)(short)(((unsigned long)(lp) >> 16) & 0xFFFF))
#endif

Key vkToKey(WPARAM vk) {
    switch (vk) {
        case 'W': return Key::W;
        case 'A': return Key::A;
        case 'S': return Key::S;
        case 'D': return Key::D;
        case VK_SPACE: return Key::Space;
        case VK_SHIFT: return Key::Shift;
        case VK_CONTROL: return Key::Ctrl;
        case VK_MENU: return Key::Alt;
        case 'T': return Key::T;
        case VK_OEM_2: return Key::Slash; // '/'
        case VK_RETURN: return Key::Enter;
        case VK_ESCAPE: return Key::Esc;
        case 'E': return Key::E;
        case VK_TAB: return Key::Tab;
        case VK_UP: return Key::Up;
        case VK_DOWN: return Key::Down;
        case VK_LEFT: return Key::Left;
        case VK_RIGHT: return Key::Right;
        case '1': return Key::Num1;
        case '2': return Key::Num2;
        case '3': return Key::Num3;
        case '4': return Key::Num4;
        case '5': return Key::Num5;
        case '6': return Key::Num6;
        case '7': return Key::Num7;
        case '8': return Key::Num8;
        case '9': return Key::Num9;
        case VK_OEM_4: return Key::BracketL;  // '['
        case VK_OEM_6: return Key::BracketR;  // ']'
        case VK_F3: return Key::F3;
        default: return Key::Count;
    }
}

class Win32Window final : public Window {
public:
    ~Win32Window() override {
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
    }

    bool create(const std::string& title, int width, int height, InputState& input) {
        input_ = &input;
        hinstance_ = GetModuleHandleW(nullptr);

        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_OWNDC;
        wc.lpfnWndProc = &Win32Window::wndProc;
        wc.hInstance = hinstance_;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"MineCraftCPPWindow";
        RegisterClassExW(&wc);

        // wide title (UTF-8 -> UTF-16)
        int wlen = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
        std::wstring wtitle(size_t(wlen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, wtitle.data(), wlen);

        RECT rect{0, 0, LONG(width), LONG(height)};
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
        hwnd_ = CreateWindowExW(0, wc.lpszClassName, wtitle.c_str(), WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                rect.bottom - rect.top, nullptr, nullptr, hinstance_, this);
        if (!hwnd_) {
            LOG_ERROR("CreateWindowExW failed (%lu)", unsigned long(GetLastError()));
            return false;
        }
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
        width_ = width;
        height_ = height;
        return true;
    }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
        Win32Window* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
            self = static_cast<Win32Window*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->hwnd_ = hwnd;
        } else {
            self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wparam, lparam);
        return self->handle(msg, wparam, lparam);
    }

    LRESULT handle(UINT msg, WPARAM wparam, LPARAM lparam) {
        switch (msg) {
            case WM_CLOSE:
                input_->closeRequested = true;
                return 0;
            case WM_SIZE: {
                int w = LOWORD(lparam), h = HIWORD(lparam);
                if (w > 0 && h > 0 && (w != width_ || h != height_)) {
                    width_ = w;
                    height_ = h;
                    resized_ = true;
                }
                return 0;
            }
            case WM_KEYDOWN:
            case WM_SYSKEYDOWN: {
                Key k = vkToKey(wparam);
                if (k != Key::Count) input_->press(k);
                if (msg == WM_SYSKEYDOWN && wparam == VK_MENU) return 0; // no menu
                break;
            }
            case WM_KEYUP:
            case WM_SYSKEYUP: {
                Key k = vkToKey(wparam);
                if (k != Key::Count) input_->release(k);
                break;
            }
            case WM_CHAR: {
                // UTF-16 code unit(s) -> codepoint
                static uint32_t pendingSurrogate = 0;
                uint32_t cp = uint32_t(wparam);
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    pendingSurrogate = cp;
                    return 0;
                }
                if (cp >= 0xDC00 && cp <= 0xDFFF && pendingSurrogate) {
                    cp = 0x10000 + ((pendingSurrogate - 0xD800) << 10) + (cp - 0xDC00);
                    pendingSurrogate = 0;
                }
                input_->pushCodepoint(cp);
                return 0;
            }
            case WM_LBUTTONDOWN:
                input_->mouseLeft = true;
                SetCapture(hwnd_);
                return 0;
            case WM_LBUTTONUP:
                input_->mouseLeft = false;
                ReleaseCapture();
                return 0;
            case WM_RBUTTONDOWN:
                input_->mouseRight = true;
                return 0;
            case WM_RBUTTONUP:
                input_->mouseRight = false;
                return 0;
            case WM_MBUTTONDOWN:
                input_->mouseMiddle = true;
                return 0;
            case WM_MBUTTONUP:
                input_->mouseMiddle = false;
                return 0;
            case WM_MOUSEWHEEL:
                input_->scroll += GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? 1 : -1;
                return 0;
            case WM_MOUSEMOVE: {
                if (pointerLocked_) {
                    RECT rc{};
                    GetClientRect(hwnd_, &rc);
                    POINT center{(rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2};
                    ClientToScreen(hwnd_, &center);
                    POINT p{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                    ClientToScreen(hwnd_, &p);
                    input_->mouseDX += float(p.x - center.x);
                    input_->mouseDY += float(p.y - center.y);
                    SetCursorPos(center.x, center.y);
                }
                return 0;
            }
            case WM_SETCURSOR:
                if (pointerLocked_ && LOWORD(lparam) == HTCLIENT) {
                    SetCursor(nullptr);
                    return TRUE;
                }
                break;
            case WM_ACTIVATE:
                if (LOWORD(wparam) == WA_INACTIVE && pointerLocked_) setPointerLocked(false);
                break;
            default:
                break;
        }
        return DefWindowProcW(hwnd_, msg, wparam, lparam);
    }

    bool pollEvents() override {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                input_->closeRequested = true;
                return false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return !input_->closeRequested;
    }

    void getFramebufferSize(int* w, int* h) override {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        *w = int(rc.right - rc.left);
        *h = int(rc.bottom - rc.top);
        if (*w != width_ || *h != height_) {
            width_ = *w;
            height_ = *h;
            resized_ = true;
        }
    }

    bool createVulkanSurface(VkInstance instance, VkSurfaceKHR* out) override {
        VkWin32SurfaceCreateInfoKHR ci{};
        ci.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        ci.hinstance = hinstance_;
        ci.hwnd = hwnd_;
        return vkCreateWin32SurfaceKHR(instance, &ci, nullptr, out) == VK_SUCCESS;
    }

    void setPointerLocked(bool locked) override {
        if (locked == pointerLocked_) return;
        pointerLocked_ = locked;
        input_->pointerLocked = locked;
        if (locked) {
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            POINT tl{rc.left, rc.top}, br{rc.right, rc.bottom};
            ClientToScreen(hwnd_, &tl);
            ClientToScreen(hwnd_, &br);
            RECT screenRc{tl.x, tl.y, br.x, br.y};
            ClipCursor(&screenRc);
            ShowCursor(FALSE);
            POINT center{(rc.right - rc.left) / 2, (rc.bottom - rc.top) / 2};
            ClientToScreen(hwnd_, &center);
            SetCursorPos(center.x, center.y);
        } else {
            ShowCursor(TRUE);
            ClipCursor(nullptr);
        }
    }

    HWND hwnd_ = nullptr;
    HINSTANCE hinstance_ = nullptr;
    InputState* input_ = nullptr;
    int width_ = 0, height_ = 0;
};

} // namespace

Window::~Window() = default;

std::unique_ptr<Window> Window::create(const std::string& title, int width, int height,
                                       InputState& input) {
    auto w = std::make_unique<Win32Window>();
    if (!w->create(title, width, height, input)) return nullptr;
    return w;
}

const char** Window::requiredInstanceExtensions(uint32_t* count) {
    static const char* exts[] = {"VK_KHR_surface", "VK_KHR_win32_surface"};
    *count = 2;
    return exts;
}

} // namespace mcpp
