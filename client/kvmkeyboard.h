#pragma once
#include "mouseinput.h"
#include "kvmprotocol.h"
#include <QHash>

class KvmKeyboard {
public:
    explicit KvmKeyboard(MouseInput &mouse) : mouse(mouse) {}
    ~KvmKeyboard() { release(); }
    bool send(const KvmProtocol::Event &e) {
        if (e.kind != "key") return false;
        const int id = e.value * 2 + int(e.extended);
        if (!e.down && !held.contains(id)) return true;
        if (!inject(e.value, e.extended, e.down)) return false;
        if (e.down) held.insert(id, e.extended);
        else held.remove(id);
        return true;
    }
    void release() {
        const auto keys = held.keys();
        for (int id : keys) inject(id / 2, bool(id % 2), false);
        held.clear();
    }
    void resetModifiers() {
        release();
        const int keys[] = { 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0x5b, 0x5c };
        for (int key : keys) inject(key, key == 0xa3 || key == 0xa5 || key == 0x5b || key == 0x5c, false);
    }
private:
    MouseInput &mouse;
    QHash<int, bool> held;
    bool inject(int vk, bool extended, bool down) {
#ifdef Q_OS_WIN
        INPUT input = {}; input.type = INPUT_KEYBOARD;
        input.ki.wVk = WORD(vk);
        input.ki.dwFlags = (extended ? KEYEVENTF_EXTENDEDKEY : 0) | (down ? 0 : KEYEVENTF_KEYUP);
        return SendInput(1, &input, sizeof(input)) == 1;
#elif defined(HAVE_XTEST)
        const char *name = nullptr;
        char single[2] = {};
        if (vk >= 'A' && vk <= 'Z') { single[0] = char(vk + 32); name = single; }
        else if (vk >= '0' && vk <= '9') { single[0] = char(vk); name = single; }
        else if (vk >= 0x70 && vk <= 0x87) {
            QByteArray fn = QByteArray("F") + QByteArray::number(vk - 0x6f);
            return injectName(fn.constData(), down);
        } else switch (vk) {
        case 0x08: name = "BackSpace"; break;
        case 0x09: name = "Tab"; break;
        case 0x0d: name = extended ? "KP_Enter" : "Return"; break;
        case 0x10: name = "Shift_L"; break;
        case 0x11: name = extended ? "Control_R" : "Control_L"; break;
        case 0x12: name = extended ? "Alt_R" : "Alt_L"; break;
        case 0x14: name = "Caps_Lock"; break;
        case 0x90: name = "Num_Lock"; break;
        case 0x91: name = "Scroll_Lock"; break;
        case 0x1b: name = "Escape"; break;
        case 0x20: name = "space"; break;
        case 0x21: name = "Page_Up"; break;
        case 0x22: name = "Page_Down"; break;
        case 0x23: name = "End"; break;
        case 0x24: name = "Home"; break;
        case 0x25: name = "Left"; break;
        case 0x26: name = "Up"; break;
        case 0x27: name = "Right"; break;
        case 0x28: name = "Down"; break;
        case 0x2d: name = "Insert"; break;
        case 0x2e: name = "Delete"; break;
        case 0x5b: name = "Super_L"; break;
        case 0x5c: name = "Super_R"; break;
        case 0xa0: name = "Shift_L"; break;
        case 0xa1: name = "Shift_R"; break;
        case 0xa2: name = "Control_L"; break;
        case 0xa3: name = "Control_R"; break;
        case 0xa4: name = "Alt_L"; break;
        case 0xa5: name = "Alt_R"; break;
        case 0xba: name = "semicolon"; break;
        case 0xbb: name = "equal"; break;
        case 0xbc: name = "comma"; break;
        case 0xbd: name = "minus"; break;
        case 0xbe: name = "period"; break;
        case 0xbf: name = "slash"; break;
        case 0xc0: name = "grave"; break;
        case 0xdb: name = "bracketleft"; break;
        case 0xdc: name = "backslash"; break;
        case 0xdd: name = "bracketright"; break;
        case 0xde: name = "apostrophe"; break;
        }
        return name && injectName(name, down);
#else
        Q_UNUSED(vk); Q_UNUSED(extended); Q_UNUSED(down); return false;
#endif
    }
#ifdef HAVE_XTEST
    bool injectName(const char *name, bool down) { return mouse.keyByName(name, down); }
#endif
};
