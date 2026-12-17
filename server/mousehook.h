#pragma once
#include "mouseprotocol.h"
#include <functional>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

class MouseHook {
public:
    std::function<void(const MouseProtocol::Event &)> received;
#ifdef Q_OS_WIN
    std::function<bool(WPARAM, const MSLLHOOKSTRUCT *)> exclusive;
#endif
    ~MouseHook() { stop(); }
    bool start() {
#ifdef Q_OS_WIN
        if (handle) return true;
        active() = this;
        handle = SetWindowsHookExW(WH_MOUSE_LL, callback, GetModuleHandleW(nullptr), 0);
        if (!handle) active() = nullptr;
        return handle != nullptr;
#else
        return false;
#endif
    }
    void stop() {
#ifdef Q_OS_WIN
        if (handle) UnhookWindowsHookEx(handle);
        handle = nullptr;
        if (active() == this) active() = nullptr;
#endif
    }
private:
#ifdef Q_OS_WIN
    HHOOK handle = nullptr;
    DWORD lastMove = 0;
    static MouseHook *&active() { static MouseHook *value = nullptr; return value; }
    static LRESULT CALLBACK callback(int code, WPARAM message, LPARAM data) {
        auto self = active();
        if (code == HC_ACTION && self) {
            const auto info = reinterpret_cast<const MSLLHOOKSTRUCT *>(data);
            if (!(info->flags & LLMHF_INJECTED)) {
                if (self->exclusive && self->exclusive(message, info)) return 1;
                MouseProtocol::Event event;
                switch (message) {
                case WM_MOUSEMOVE: {
                    DWORD now = GetTickCount();
                    if (now - self->lastMove >= 16) { event.kind = "move"; self->lastMove = now; }
                    break;
                }
                case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
                    event.kind = "down"; event.value = message == WM_LBUTTONDOWN ? 1 : message == WM_RBUTTONDOWN ? 2 : 3; break;
                case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
                    event.kind = "up"; event.value = message == WM_LBUTTONUP ? 1 : message == WM_RBUTTONUP ? 2 : 3; break;
                case WM_MOUSEWHEEL:
                    event.kind = "wheel"; event.value = SHORT(HIWORD(info->mouseData)) > 0 ? 1 : -1; break;
                }
                int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
                if (!event.kind.isEmpty() && w > 1 && h > 1) {
                    event.x = int(10000LL * qBound(0L, info->pt.x, LONG(w - 1)) / (w - 1));
                    event.y = int(10000LL * qBound(0L, info->pt.y, LONG(h - 1)) / (h - 1));
                    if (self->received) self->received(event);
                }
            }
        }
        return CallNextHookEx(nullptr, code, message, data);
    }
#endif
};
