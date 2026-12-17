#pragma once
#include <QtWidgets>
#include <QtNetwork>
#include "protocol.h"
#include "mousehook.h"
#include "kvmprotocol.h"
#include "uitheme.h"
#include <functional>
#include <QPointer>
#include <QSettings>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

class KeyboardHook : public QObject {
    Q_OBJECT
public:
#ifdef Q_OS_WIN
    std::function<bool(WPARAM, const KBDLLHOOKSTRUCT *)> intercept;
    std::function<void(WPARAM, const KBDLLHOOKSTRUCT *)> passed;
#endif
    explicit KeyboardHook(QObject *parent = nullptr) : QObject(parent) {}
    ~KeyboardHook() override { stop(); }
    bool start()
    {
#ifdef Q_OS_WIN
        if (hook) return true;
        instance = this;
        hook = SetWindowsHookExW(WH_KEYBOARD_LL, callback, GetModuleHandleW(nullptr), 0);
        if (!hook) instance = nullptr;
        return hook != nullptr;
#else
        return false;
#endif
    }
    void stop()
    {
#ifdef Q_OS_WIN
        if (hook) UnhookWindowsHookEx(hook);
        hook = nullptr;
        if (instance == this) instance = nullptr;
#endif
    }
signals:
    void keyPressed(const QString &key);
    void emergencyStop();
private:
#ifdef Q_OS_WIN
    HHOOK hook = nullptr;
    static KeyboardHook *instance;
    static LRESULT CALLBACK callback(int code, WPARAM message, LPARAM data)
    {
        if (code == HC_ACTION && instance) {
            const auto event = reinterpret_cast<const KBDLLHOOKSTRUCT *>(data);
            if (!(event->flags & LLKHF_INJECTED) && instance->intercept &&
                instance->intercept(message, event)) return 1;
            if (!(event->flags & LLKHF_INJECTED) && instance->passed)
                instance->passed(message, event);
        }
        if (code == HC_ACTION && (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && instance) {
            const auto event = reinterpret_cast<const KBDLLHOOKSTRUCT *>(data);
            if (event->vkCode == VK_F8 && !(event->flags & LLKHF_INJECTED))
                QMetaObject::invokeMethod(instance, "emergencyStop", Qt::QueuedConnection);
            // Do not forward SendInput events back into a same-host client/server
            // connection. Only physical key presses originate network messages.
            if (event->flags & LLKHF_INJECTED)
                return CallNextHookEx(nullptr, code, message, data);
            QString key;
            if (event->vkCode >= 'A' && event->vkCode <= 'Z')
                key = QChar(ushort(event->vkCode + ('a' - 'A')));
            else if (event->vkCode >= '1' && event->vkCode <= '9')
                key = QChar(ushort(event->vkCode));
            else if (event->vkCode >= VK_NUMPAD1 && event->vkCode <= VK_NUMPAD9)
                key = QChar(ushort('1' + event->vkCode - VK_NUMPAD1));
            // Return promptly; networking and UI work happen after leaving the hook.
            if (!key.isEmpty()) {
                QMetaObject::invokeMethod(instance, "keyPressed", Qt::QueuedConnection, Q_ARG(QString, key));
            }
        }
        return CallNextHookEx(nullptr, code, message, data);
    }
#endif
};
#ifdef Q_OS_WIN

#endif

class ServerWindow : public QWidget {
    Q_OBJECT
public:
    explicit ServerWindow(QWidget *parent = nullptr, bool persistPreferences = true)
        : QWidget(parent), listener(this), hook(this), persistPreferences(persistPreferences)
    {
        // Listen directly on this computer, independently of global proxy settings.
        listener.setProxy(QNetworkProxy::NoProxy);
        setWindowTitle(QStringLiteral("电脑 A · 键盘服务端"));
        resize(820, 700);
        setMinimumSize(640, 500);
        auto layout = new QVBoxLayout(this);
        UiTheme::setup(this, layout);
        UiTheme::hero(layout, QStringLiteral("KVM LINK  /  SERVER"),
                      QStringLiteral("键鼠服务端"), QStringLiteral("管理本机监听、远程控制与屏幕边缘穿越。"));
        auto connectionPanel = UiTheme::panel(layout, QStringLiteral("连接设置"));
        auto help = new QLabel(QStringLiteral("开始监听后，捕获本机全局按键 a～z、1～9（含小键盘）。\n字母统一为小写；长按会重复发送。客户端可开启模拟输入到前台软件。"));
        help->setWordWrap(true);
        help->setProperty("role", "hint");
        QStringList ips;
        for (const auto &address : QNetworkInterface::allAddresses())
            if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback()) ips << address.toString();
        auto addressLabel = new QLabel(QStringLiteral("本机 IPv4：%1").arg(ips.isEmpty() ? QStringLiteral("未检测到；本机测试用 127.0.0.1") : ips.join(", ")));
        addressLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        addressLabel->setProperty("role", "hint");
        connectionPanel->addWidget(addressLabel);
        auto row = new QHBoxLayout;
        port = new QSpinBox; port->setRange(1, 65535); port->setValue(45454);
        toggle = new QPushButton(QStringLiteral("开始监听"));
        toggle->setProperty("role", "primary");
        row->addWidget(new QLabel(QStringLiteral("端口："))); row->addWidget(port); row->addWidget(toggle); row->addStretch();
        connectionPanel->addLayout(row);
        status = new QLabel(QStringLiteral("未监听；键盘捕获未开启"));
        UiTheme::status(status, false);
        connectionPanel->addWidget(status);
        auto controlPanel = UiTheme::panel(layout, QStringLiteral("KVM 与鼠标"));
        controlPanel->addWidget(help);
        auto mouseRow = new QHBoxLayout;
        mouseEnabled = new QCheckBox(QStringLiteral("共享鼠标（F8 停止）"));
        mouseEnabled->setEnabled(false);
        mouseRow->addWidget(mouseEnabled); mouseRow->addStretch(); controlPanel->addLayout(mouseRow);
        auto sensitivityRow = new QHBoxLayout;
        sensitivityRow->addWidget(new QLabel(QStringLiteral("KVM 鼠标灵敏度（%）：")));
        sensitivity = new QSpinBox;
        sensitivity->setRange(10, 200); sensitivity->setValue(100);
        sensitivityRow->addWidget(sensitivity); sensitivityRow->addStretch();
        controlPanel->addLayout(sensitivityRow);
        auto crossingRow = new QHBoxLayout;
        crossingEnabled = new QCheckBox(QStringLiteral("启用边缘穿越"));
        monitorChoice = new QComboBox;
        directionChoice = new QComboBox;
        directionChoice->addItem(QStringLiteral("从右边进入麒麟"), 1);
        directionChoice->addItem(QStringLiteral("从左边进入麒麟"), -1);
        crossingRow->addWidget(crossingEnabled); crossingRow->addWidget(monitorChoice);
        crossingRow->addWidget(directionChoice); crossingRow->addStretch();
        controlPanel->addLayout(crossingRow);
#ifdef Q_OS_WIN
        refreshMonitors();
        edgeTimer.setInterval(25);
        connect(&edgeTimer, &QTimer::timeout, this, [this] { checkWindowsEdge(); });
        edgeTimer.start();
#else
        crossingEnabled->setEnabled(false);
#endif
        connect(crossingEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
            resetEdge();
            if (!enabled && crossingActive) leaveKvm();
        });
        connect(monitorChoice, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { resetEdge(); });
        connect(directionChoice, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { resetEdge(); });
        kvmStatus = new QLabel(QStringLiteral("KVM：Windows · Alt+4 切换，Alt+3 或 F8 返回"));
        UiTheme::status(kvmStatus, false);
        controlPanel->addWidget(kvmStatus);
        auto resetKeys = new QPushButton(QStringLiteral("紧急释放本机修饰键"));
        controlPanel->addWidget(resetKeys, 0, Qt::AlignRight);
        connect(resetKeys, &QPushButton::clicked, this, [this] { resetKeyboardState(); });
#ifdef Q_OS_WIN
        hook.intercept = [this](WPARAM message, const KBDLLHOOKSTRUCT *event) {
            return handleKvmKey(message, event);
        };
        hook.passed = [this](WPARAM message, const KBDLLHOOKSTRUCT *event) {
            const int id = keyId(event);
            if (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) localDown.insert(id);
            else if (message == WM_KEYUP || message == WM_SYSKEYUP) localDown.remove(id);
        };
        mouseHook.exclusive = [this](WPARAM message, const MSLLHOOKSTRUCT *event) {
            return handleKvmMouse(message, event);
        };
#endif
        connect(mouseEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled && !mouseHook.start()) {
                append(QStringLiteral("鼠标共享启动失败，请检查 Windows 钩子。"));
                mouseEnabled->setChecked(false); return;
            }
            if (!enabled) {
                mouseHook.stop();
                MouseProtocol::Event stop; stop.kind = "stop";
                const auto frame = MouseProtocol::encode(stop);
                const auto current = clients;
                for (auto socket : current) {
                    socket->write(frame);
                }
            }
        });
        mouseHook.received = [this](const MouseProtocol::Event &event) {
            QMetaObject::invokeMethod(this, [this, event] {
                if (!mouseEnabled->isChecked() || !listener.isListening()) return;
                const auto frame = MouseProtocol::encode(event);
                const auto current = clients;
                for (auto socket : current) {
                    if (socket->bytesToWrite() > 64 * 1024 || socket->write(frame) < 0) socket->abort();
                }
            }, Qt::QueuedConnection);
        };
        auto logPanel = UiTheme::panel(layout, QStringLiteral("运行日志"));
        layout->setStretch(layout->count() - 1, 1);
        log = new QPlainTextEdit; log->setReadOnly(true); log->setMaximumBlockCount(2000); logPanel->addWidget(log, 1);
        auto clear = new QPushButton(QStringLiteral("清空显示")); logPanel->addWidget(clear, 0, Qt::AlignRight);
        connect(clear, &QPushButton::clicked, log, &QPlainTextEdit::clear);
        connect(toggle, &QPushButton::clicked, this, [this] { if (listener.isListening()) stop(); else start(quint16(port->value())); });
        connect(&listener, &QTcpServer::newConnection, this, [this] {
            while (listener.hasPendingConnections()) {
                auto socket = listener.nextPendingConnection();
                clients.insert(socket);
                socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
                append(QStringLiteral("客户端已连接：%1").arg(socket->peerAddress().toString()));
                connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                    if (kvmTarget == socket) leaveKvm();
                    clients.remove(socket); socket->deleteLater(); updateStatus(); append(QStringLiteral("客户端已断开"));
                });
                socket->setReadBufferSize(4096);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    auto pending = socket->property("kvmBuffer").toByteArray() + socket->readAll();
                    int end;
                    while ((end = pending.indexOf('\n')) >= 0) {
                        auto object = QJsonDocument::fromJson(pending.left(end)).object();
                        pending.remove(0, end + 1);
                        if (object.value("type").toString() == "kvm_ready") {
                            bool ready = object.value("ready").toBool();
                            socket->setProperty("kvmReady", ready);
                            socket->setProperty("crossingVersion", object.value("crossingVersion").toInt());
                            if (!ready && kvmTarget == socket) leaveKvm();
                        }
                        if (object.value("type").toString() == "kvm_return" &&
                            crossingActive && kvmTarget == socket) {
#ifdef Q_OS_WIN
                            int y = qBound(0, object.value("y").toInt(5000), 10000);
                            returnFromCrossing(y);
#endif
                        }
                    }
                    if (pending.size() > 4096) { socket->abort(); return; }
                    socket->setProperty("kvmBuffer", pending);
                });
                updateStatus();
            }
        });
        connect(&hook, &KeyboardHook::keyPressed, this, &ServerWindow::sendKey);
        connect(&hook, &KeyboardHook::emergencyStop, this, [this] {
            mouseEnabled->setChecked(false); resetKeyboardState();
        });
        loadPreferences();
        connect(crossingEnabled, &QCheckBox::toggled, this, [this] { savePreferences(); });
        connect(monitorChoice, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { savePreferences(); });
        connect(directionChoice, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { savePreferences(); });
        connect(sensitivity, QOverload<int>::of(&QSpinBox::valueChanged), this, [this] { savePreferences(); });
    }
    ~ServerWindow() override { stop(); }
    bool start(quint16 requestedPort)
    {
        if (listener.isListening()) return true;
        if (!listener.listen(QHostAddress::AnyIPv4, requestedPort)) {
            append(QStringLiteral("监听失败：%1").arg(listener.errorString())); return false;
        }
        if (!hook.start()) {
            listener.close(); append(QStringLiteral("无法安装 Windows 键盘钩子，已停止监听。")); return false;
        }
        port->setEnabled(false); mouseEnabled->setEnabled(true); toggle->setText(QStringLiteral("停止监听")); updateStatus(); return true;
    }
    quint16 listeningPort() const { return listener.serverPort(); }
    int clientCount() const { return clients.size(); }
    void stop()
    {
        resetEdge();
        leaveKvm();
        mouseEnabled->setChecked(false); mouseEnabled->setEnabled(false); mouseHook.stop();
        hook.stop(); listener.close();
#ifdef Q_OS_WIN
        localDown.clear(); remoteDown.clear(); suppressUntilUp.clear(); switchKeys.clear();
#endif
        const auto current = clients;
        clients.clear();
        for (auto socket : current) { socket->abort(); socket->deleteLater(); }
        port->setEnabled(true); toggle->setText(QStringLiteral("开始监听")); updateStatus();
    }
public slots:
    void sendKey(const QString &key)
    {
        if (!listener.isListening() || !Protocol::validKey(key)) return;
        const auto frame = Protocol::encode(key, ++sequence);
        const auto current = clients;
        for (auto socket : current) {
            if (socket->bytesToWrite() > 64 * 1024) { socket->abort(); continue; }
            if (socket->write(frame) < 0) socket->abort();
        }
        append(QStringLiteral("%1  发送：%2  客户端：%3").arg(QTime::currentTime().toString("HH:mm:ss.zzz"), key).arg(clients.size()));
    }
private:
    void resetKeyboardState()
    {
        leaveKvm();
#ifdef Q_OS_WIN
        const WORD keys[] = { VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_RCONTROL,
                              VK_LMENU, VK_RMENU, VK_LWIN, VK_RWIN };
        for (WORD key : keys) {
            INPUT input = {}; input.type = INPUT_KEYBOARD; input.ki.wVk = key;
            input.ki.dwFlags = KEYEVENTF_KEYUP;
            if (key == VK_RCONTROL || key == VK_RMENU || key == VK_LWIN || key == VK_RWIN)
                input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
            SendInput(1, &input, sizeof(input));
        }
        localDown.clear(); remoteDown.clear(); suppressUntilUp.clear(); switchKeys.clear();
#endif
        resetEdge();
    }
    void loadPreferences()
    {
        if (!persistPreferences) return;
        QSettings settings(QStringLiteral("QtKeyboardLink"), QStringLiteral("Server"));
        sensitivity->setValue(settings.value(QStringLiteral("kvm/sensitivity"), 100).toInt());
        const int direction = settings.value(QStringLiteral("crossing/direction"), 1).toInt();
        const int directionIndex = directionChoice->findData(direction);
        if (directionIndex >= 0) directionChoice->setCurrentIndex(directionIndex);
#ifdef Q_OS_WIN
        const QString monitor = settings.value(QStringLiteral("crossing/monitor")).toString();
        const int monitorIndex = monitor.isEmpty() ? monitorChoice->currentIndex() : monitorChoice->findData(monitor);
        if (monitorIndex >= 0) monitorChoice->setCurrentIndex(monitorIndex);
        const bool requested = settings.value(QStringLiteral("crossing/enabled"), false).toBool();
        crossingEnabled->setChecked(requested && monitorIndex >= 0);
        if (requested && monitorIndex < 0)
            append(QStringLiteral("上次选择的显示器不可用，已暂时关闭边缘穿越，请重新选择显示器。"));
#endif
    }
    void savePreferences()
    {
        if (!persistPreferences) return;
        QSettings settings(QStringLiteral("QtKeyboardLink"), QStringLiteral("Server"));
        settings.setValue(QStringLiteral("crossing/enabled"), crossingEnabled->isChecked());
        settings.setValue(QStringLiteral("crossing/monitor"), monitorChoice->currentData());
        settings.setValue(QStringLiteral("crossing/direction"), directionChoice->currentData());
        settings.setValue(QStringLiteral("kvm/sensitivity"), sensitivity->value());
        settings.sync();
    }
#ifdef Q_OS_WIN
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    bool nativeEvent(const QByteArray &type, void *message, qintptr *result) override
#else
    bool nativeEvent(const QByteArray &type, void *message, long *result) override
#endif
    {
        auto msg = static_cast<MSG *>(message);
        if (msg->message == WM_DISPLAYCHANGE) {
            QTimer::singleShot(0, this, [this] {
                if (crossingActive) leaveKvm();
                refreshMonitors();
            });
        }
        if (msg->message == WM_INPUT && kvmTarget) {
            RAWINPUT input = {};
            UINT size = sizeof(input);
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(msg->lParam), RID_INPUT,
                                &input, &size, sizeof(RAWINPUTHEADER)) != UINT(-1) &&
                input.header.dwType == RIM_TYPEMOUSE &&
                !(input.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
                // Preserve fractional movement at low sensitivity.
                remainderX += double(input.data.mouse.lLastX) * sensitivity->value() / 100.0;
                remainderY += double(input.data.mouse.lLastY) * sensitivity->value() / 100.0;
                KvmProtocol::Event out; out.kind = "move";
                out.x = qBound(-32767, int(remainderX), 32767);
                out.y = qBound(-32767, int(remainderY), 32767);
                remainderX -= int(remainderX); remainderY -= int(remainderY);
                if (out.x || out.y) sendKvm(out);
            }
        }
        return QWidget::nativeEvent(type, message, result);
    }
    bool registerRawMouse(bool enable)
    {
        RAWINPUTDEVICE device = {};
        device.usUsagePage = 0x01; device.usUsage = 0x02;
        device.dwFlags = enable ? RIDEV_INPUTSINK : RIDEV_REMOVE;
        device.hwndTarget = enable ? reinterpret_cast<HWND>(winId()) : nullptr;
        return RegisterRawInputDevices(&device, 1, sizeof(device)) != FALSE;
    }
    struct MonitorInfo { QString name; QRect rect; bool primary; };
    static BOOL CALLBACK collectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data)
    {
        auto list = reinterpret_cast<QVector<MonitorInfo> *>(data);
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, reinterpret_cast<MONITORINFO *>(&info))) {
            const RECT r = info.rcMonitor;
            MonitorInfo item;
            item.name = QString::fromWCharArray(info.szDevice);
            item.rect = QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
            item.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
            list->append(item);
        }
        return TRUE;
    }
    void refreshMonitors()
    {
        QString selected = monitorChoice->currentData().toString();
        QVector<MonitorInfo> found;
        EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&found));
        monitors = found;
        monitorChoice->blockSignals(true);
        monitorChoice->clear();
        int preferred = 0;
        for (int i = 0; i < monitors.size(); ++i) {
            const auto &m = monitors.at(i);
            monitorChoice->addItem(QStringLiteral("%1 · %2×%3%4").arg(m.name)
                .arg(m.rect.width()).arg(m.rect.height()).arg(m.primary ? QStringLiteral(" 主屏") : QString()), m.name);
            if (m.primary) preferred = i;
        }
        int index = monitorChoice->findData(selected);
        monitorChoice->setCurrentIndex(index >= 0 ? index : preferred);
        monitorChoice->blockSignals(false);
        if (!selected.isEmpty() && index < 0 && crossingEnabled->isChecked()) {
            crossingEnabled->setChecked(false);
            append(QStringLiteral("所选显示器已断开，边缘穿越已关闭。"));
        }
        resetEdge();
    }
    void checkWindowsEdge()
    {
        if (!crossingEnabled->isChecked() || !listener.isListening() || kvmTarget ||
            monitorChoice->currentIndex() < 0 || monitorChoice->currentIndex() >= monitors.size()) {
            resetEdge(); return;
        }
        POINT p;
        if (!GetCursorPos(&p)) return;
        const QRect r = monitors.at(monitorChoice->currentIndex()).rect;
        const int direction = directionChoice->currentData().toInt();
        const int distance = direction > 0 ? r.right() - p.x : p.x - r.left();
        const bool inside = r.contains(p.x, p.y);
        if (inside && distance > 48) edgeArmed = true;
        const bool crossed = haveLastPoint && r.contains(lastPoint) && p.y >= r.top() && p.y <= r.bottom() &&
            (direction > 0 ? lastPoint.x() <= r.right() && p.x > r.right()
                           : lastPoint.x() >= r.left() && p.x < r.left());
        if (edgeArmed && ((inside && distance <= 1) || crossed)) ++edgeTicks;
        else edgeTicks = 0;
        lastPoint = QPoint(p.x, p.y); haveLastPoint = true;
        if (!edgeArmed || (!crossed && edgeTicks < 5)) return;
        if ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) |
             GetAsyncKeyState(VK_MBUTTON)) & 0x8000) { resetEdge(); return; }
        resetEdge();
        if (clients.size() == 1 && (*clients.begin())->property("kvmReady").toBool() &&
            (*clients.begin())->property("crossingVersion").toInt() < 1) {
            kvmStatus->setText(QStringLiteral("KVM：客户端版本不支持穿越，请两端更新并重新编译"));
            return;
        }
        enterKvm();
        if (!kvmTarget) return;
        crossingActive = true; crossingRect = r; crossingDirection = direction;
        KvmProtocol::Event enter; enter.kind = "enter"; enter.value = direction;
        enter.y = qBound(0, int(10000LL * (p.y - r.top()) / qMax(1, r.height() - 1)), 10000);
        kvmTarget->write(KvmProtocol::encode(enter));
    }
    void returnFromCrossing(int y)
    {
        const QRect r = crossingRect;
        const int direction = crossingDirection;
        leaveKvm();
        const int x = direction > 0 ? r.right() - 60 : r.left() + 60;
        SetCursorPos(x, r.top() + int(1LL * y * (r.height() - 1) / 10000));
        resetEdge();
    }
#endif
    void sendKvm(const KvmProtocol::Event &event)
    {
        QPointer<QTcpSocket> target = kvmTarget;
        QMetaObject::invokeMethod(this, [this, target, event] {
            if (!target || target != kvmTarget) return;
            if (target->bytesToWrite() > 64 * 1024 || target->write(KvmProtocol::encode(event)) < 0) {
                leaveKvm(); target->abort();
            }
        }, Qt::QueuedConnection);
    }
    void leaveKvm()
    {
        if (!kvmTarget) return;
        auto target = kvmTarget;
        kvmTarget.clear();
#ifdef Q_OS_WIN
        suppressUntilUp.unite(remoteDown);
        remoteDown.clear();
#endif
        crossingActive = false;
        resetEdge();
        KvmProtocol::Event stop; stop.kind = "stop";
        if (target && target->state() == QAbstractSocket::ConnectedState)
            target->write(KvmProtocol::encode(stop));
#ifdef Q_OS_WIN
        registerRawMouse(false);
        SetCursorPos(originalCursor.x, originalCursor.y);
#endif
        if (!mouseEnabled->isChecked()) mouseHook.stop();
        mouseEnabled->setEnabled(listener.isListening());
        kvmStatus->setText(QStringLiteral("KVM：Windows · Alt+4 切换，Alt+3 或 F8 返回"));
        UiTheme::status(kvmStatus, false);
    }
#ifdef Q_OS_WIN
    static int keyId(const KBDLLHOOKSTRUCT *event)
    {
        return int(event->vkCode) * 2 + int((event->flags & LLKHF_EXTENDED) != 0);
    }
    static bool isAltId(int id)
    {
        const int vk = id / 2;
        return vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU;
    }
    void enterKvm(bool shortcut = false)
    {
        if (kvmTarget || clients.size() != 1) return;
        // Keys already delivered to Windows must also have their releases delivered there.
        for (int id : localDown) if (!shortcut || !isAltId(id)) {
            kvmStatus->setText(QStringLiteral("KVM：请先松开其他按键再切换"));
            return;
        }
        SHORT modifiers = GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_SHIFT) |
                          GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN);
        if (!shortcut) modifiers |= GetAsyncKeyState(VK_MENU);
        if (modifiers & 0x8000) {
            kvmStatus->setText(QStringLiteral("KVM：请先松开修饰键再切换"));
            return;
        }
        auto target = *clients.begin();
        if (!target->property("kvmReady").toBool() || !mouseHook.start()) return;
        GetCursorPos(&originalCursor);
        if (mouseEnabled->isChecked()) mouseEnabled->setChecked(false);
        if (!mouseHook.start() || !registerRawMouse(true)) {
            mouseHook.stop();
            kvmStatus->setText(QStringLiteral("KVM：鼠标钩子或 Raw Input 注册失败"));
            return;
        }
        remainderX = remainderY = 0;
        kvmTarget = target;
        mouseEnabled->setEnabled(false);
        kvmStatus->setText(QStringLiteral("KVM：麒麟 · Alt+3 或 F8 返回 Windows"));
        UiTheme::status(kvmStatus, true);
    }
    bool handleKvmKey(WPARAM message, const KBDLLHOOKSTRUCT *event)
    {
        bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
        bool up = message == WM_KEYUP || message == WM_SYSKEYUP;
        if (!down && !up) return false;
        DWORD vk = event->vkCode;
        const int id = keyId(event);
        if (suppressUntilUp.contains(id)) {
            if (up) suppressUntilUp.remove(id);
            return true;
        }
        if (up && switchKeys.remove(vk)) return true;
        if (down && switchKeys.contains(vk)) return true;
        if (!listener.isListening()) return false;
        if (down && (event->flags & LLKHF_ALTDOWN) && (vk == '3' || vk == '4')) {
            if (vk == '4' && !kvmTarget) {
                kvmStatus->setText(QStringLiteral("KVM：需要恰好一个已允许 KVM 的客户端"));
                enterKvm(true);
                if (!kvmTarget) return false;
            } else if (vk == '3' && kvmTarget) leaveKvm();
            else return false;
            switchKeys.insert(vk);
            return true;
        }
        if (!kvmTarget) return false;
        if (vk == VK_F8) {
            switchKeys.insert(vk); leaveKvm();
            QMetaObject::invokeMethod(this, [this] { resetKeyboardState(); }, Qt::QueuedConnection);
            return true;
        }
        // A key pressed locally before switching must be released locally.
        if (localDown.contains(id)) return false;
        if (down) remoteDown.insert(id);
        else remoteDown.remove(id);
        KvmProtocol::Event out; out.kind = "key"; out.value = int(vk);
        out.down = down; out.extended = (event->flags & LLKHF_EXTENDED) != 0;
        if (vk == VK_SHIFT) out.value = MapVirtualKeyW(event->scanCode, MAPVK_VSC_TO_VK_EX);
        sendKvm(out);
        return true;
    }
    bool handleKvmMouse(WPARAM message, const MSLLHOOKSTRUCT *event)
    {
        if (!kvmTarget) return false;
        KvmProtocol::Event out;
        switch (message) {
        case WM_MOUSEMOVE:
            // Movement is forwarded only from WM_INPUT, never from screen coordinates.
            return true;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
        case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
            out.kind = "button"; out.down = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN;
            out.value = (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) ? 1 :
                        (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP) ? 2 : 3;
            sendKvm(out); return true;
        case WM_MOUSEWHEEL:
            out.kind = "wheel"; out.value = SHORT(HIWORD(event->mouseData)) > 0 ? 1 : -1;
            sendKvm(out); return true;
        default: return true;
        }
    }
    POINT originalCursor = {};
    double remainderX = 0, remainderY = 0;
    QSet<DWORD> switchKeys;
    QSet<int> localDown, remoteDown, suppressUntilUp;
#endif
    QPointer<QTcpSocket> kvmTarget;
    void resetEdge() { edgeArmed = false; edgeTicks = 0; haveLastPoint = false; }
    bool crossingActive = false;
    bool edgeArmed = false, haveLastPoint = false;
    int edgeTicks = 0;
    QPoint lastPoint;
    QTimer edgeTimer;
#ifdef Q_OS_WIN
    QVector<MonitorInfo> monitors;
    QRect crossingRect;
    int crossingDirection = 0;
#endif
    QCheckBox *crossingEnabled;
    QComboBox *monitorChoice;
    QComboBox *directionChoice;
    QLabel *kvmStatus;
    QSpinBox *sensitivity;
    bool persistPreferences;
    void append(const QString &text) { log->appendPlainText(text); }
    void updateStatus()
    {
        status->setText(listener.isListening() ? QStringLiteral("监听中 · 端口 %1 · 客户端 %2 · 全局键盘捕获已开启").arg(listener.serverPort()).arg(clients.size()) : QStringLiteral("未监听；键盘捕获未开启"));
        UiTheme::status(status, listener.isListening());
    }
    QTcpServer listener;
    KeyboardHook hook;
    MouseHook mouseHook;
    QCheckBox *mouseEnabled;
    QSet<QTcpSocket *> clients;
    QSpinBox *port;
    QPushButton *toggle;
    QLabel *status;
    QPlainTextEdit *log;
    qint64 sequence = 0;
};


