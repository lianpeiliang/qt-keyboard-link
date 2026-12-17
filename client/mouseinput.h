#pragma once
#include <QGuiApplication>
#include <QScreen>
#include "mouseprotocol.h"
#ifdef Q_OS_WIN
#include <windows.h>
#elif defined(HAVE_XTEST)
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
// Xlib macros collide with QEvent::KeyPress and QEvent::KeyRelease.
#undef KeyPress
#undef KeyRelease
#endif

class MouseInput {
public:
    ~MouseInput() { release();
#ifdef HAVE_XTEST
        if (display) XCloseDisplay(display);
#endif
    }
    bool available() {
#ifdef Q_OS_WIN
        return true;
#elif defined(HAVE_XTEST)
        if (QGuiApplication::platformName() != "xcb") return false;
        if (!display) display = XOpenDisplay(nullptr);
        int a, b, c, d;
        return display && XTestQueryExtension(display, &a, &b, &c, &d);
#else
        return false;
#endif
    }
    bool send(const MouseProtocol::Event &event) {
        if (!available() || !move(event.x, event.y)) return false;
        if (event.kind == "move") return true;
        if (event.kind == "wheel") return button(event.value > 0 ? 4 : 5, true) && button(event.value > 0 ? 4 : 5, false);
        if (event.value < 1 || event.value > 3) return false;
        bool down = event.kind == "down";
        if (!down && event.kind != "up") return false;
        if (!button(event.value, down)) return false;
        held[event.value] = down;
        return true;
    }
    void release() {
        for (int i = 1; i <= 3; ++i) if (held[i]) { button(i, false); held[i] = false; }
    }
private:
    bool held[4] = {};
#ifdef HAVE_XTEST
    Display *display = nullptr;
#endif
    bool move(int x, int y) {
#ifdef Q_OS_WIN
        INPUT input = {};
        input.type = INPUT_MOUSE;
        input.mi.dx = LONG(x * 65535LL / 10000); input.mi.dy = LONG(y * 65535LL / 10000);
        input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
        return SendInput(1, &input, sizeof(input)) == 1;
#elif defined(HAVE_XTEST)
        int screen = DefaultScreen(display);
        int px = int(x * (DisplayWidth(display, screen) - 1) / 10000);
        int py = int(y * (DisplayHeight(display, screen) - 1) / 10000);
        bool ok = XTestFakeMotionEvent(display, screen, px, py, CurrentTime);
        XFlush(display); return ok;
#else
        Q_UNUSED(x); Q_UNUSED(y); return false;
#endif
    }
    bool button(int number, bool down) {
#ifdef Q_OS_WIN
        INPUT input = {}; input.type = INPUT_MOUSE;
        if (number == 1) input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        else if (number == 2) input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        else if (number == 3) input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
        else { if (!down) return true; input.mi.dwFlags = MOUSEEVENTF_WHEEL; input.mi.mouseData = number == 4 ? WHEEL_DELTA : DWORD(-WHEEL_DELTA); }
        return SendInput(1, &input, sizeof(input)) == 1;
#elif defined(HAVE_XTEST)
        // X11 numbers middle as 2 and right as 3.
        unsigned int xbutton = number == 2 ? 3 : number == 3 ? 2 : number;
        if (!display) return false;
        bool ok = XTestFakeButtonEvent(display, xbutton, down, CurrentTime);
        XFlush(display); return ok;
#else
        Q_UNUSED(number); Q_UNUSED(down); return false;
#endif
    }
};
