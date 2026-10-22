#pragma once
#include "protocol.h"
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace KeyboardInput {
struct Result {
    bool success;
    QString error;
};

inline Result sendKey(const QString &key)
{
    if (!Protocol::validKey(key))
        return {false, QStringLiteral("不支持的按键")};
#ifdef Q_OS_WIN
    // Submit a complete down/up pair. Unicode preserves the protocol's literal
    // lowercase letters and digits regardless of Caps Lock or keyboard layout.
    INPUT events[2] = {};
    for (auto &event : events) {
        event.type = INPUT_KEYBOARD;
        event.ki.wScan = key.at(0).unicode();
        event.ki.dwFlags = KEYEVENTF_UNICODE;
    }
    events[1].ki.dwFlags |= KEYEVENTF_KEYUP;
    SetLastError(ERROR_SUCCESS);
    const UINT sent = SendInput(2, events, sizeof(INPUT));
    if (sent == 2) return {true, QString()};
    const DWORD error = GetLastError();
    // A partially inserted pair must not leave the generated key held down.
    if (sent == 1) SendInput(1, &events[1], sizeof(INPUT));
    return {false, QStringLiteral("SendInput 仅提交 %1/2 个事件（错误码 %2）。请检查目标窗口及其权限级别。")
                       .arg(sent).arg(error)};
#else
    return {false, QStringLiteral("模拟输入目前仅支持 Windows")};
#endif
}
}
