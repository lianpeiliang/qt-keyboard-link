#pragma once
#include <QtWidgets>
#include <QtNetwork>
#include "protocol.h"
#include "mousehook.h"
#ifdef Q_OS_WIN
#include <windows.h>
#endif

class KeyboardHook : public QObject {
    Q_OBJECT
public:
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
    explicit ServerWindow(QWidget *parent = nullptr) : QWidget(parent), listener(this), hook(this)
    {
        // Listen directly on this computer, independently of global proxy settings.
        listener.setProxy(QNetworkProxy::NoProxy);
        setWindowTitle(QStringLiteral("电脑 A · 键盘服务端"));
        resize(760, 500);
        auto layout = new QVBoxLayout(this);
        auto help = new QLabel(QStringLiteral("开始监听后，捕获本机全局按键 a～z、1～9（含小键盘）。\n字母统一为小写；长按会重复发送。客户端可开启模拟输入到前台软件。"));
        help->setWordWrap(true);
        layout->addWidget(help);
        QStringList ips;
        for (const auto &address : QNetworkInterface::allAddresses())
            if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback()) ips << address.toString();
        auto addressLabel = new QLabel(QStringLiteral("本机 IPv4：%1").arg(ips.isEmpty() ? QStringLiteral("未检测到；本机测试用 127.0.0.1") : ips.join(", ")));
        addressLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(addressLabel);
        auto row = new QHBoxLayout;
        port = new QSpinBox; port->setRange(1, 65535); port->setValue(45454);
        toggle = new QPushButton(QStringLiteral("开始监听"));
        row->addWidget(new QLabel(QStringLiteral("端口："))); row->addWidget(port); row->addWidget(toggle); row->addStretch();
        layout->addLayout(row);
        auto mouseRow = new QHBoxLayout;
        mouseToken = new QLineEdit;
        mouseToken->setEchoMode(QLineEdit::Password);
        mouseToken->setPlaceholderText(QStringLiteral("两端填写相同密钥（至少12字符）"));
        mouseEnabled = new QCheckBox(QStringLiteral("共享鼠标（F8 停止）"));
        mouseEnabled->setEnabled(false);
        mouseRow->addWidget(mouseToken); mouseRow->addWidget(mouseEnabled); layout->addLayout(mouseRow);
        connect(mouseEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled && (mouseToken->text().size() < 12 || !mouseHook.start())) {
                append(QStringLiteral("鼠标共享启动失败，请检查密钥和 Windows 钩子。"));
                mouseEnabled->setChecked(false); return;
            }
            if (!enabled) {
                mouseHook.stop();
                MouseProtocol::Event stop; stop.kind = "stop";
                const auto frame = MouseProtocol::encode(stop);
                const auto current = clients;
                for (auto socket : current) {
                    if (socket->property("mouseAuthorized").toBool()) socket->write(frame);
                    socket->setProperty("mouseAuthorized", false);
                }
            }
            mouseToken->setEnabled(!enabled);
        });
        mouseHook.received = [this](const MouseProtocol::Event &event) {
            QMetaObject::invokeMethod(this, [this, event] {
                if (!mouseEnabled->isChecked() || !listener.isListening()) return;
                const auto frame = MouseProtocol::encode(event);
                const auto current = clients;
                for (auto socket : current) {
                    if (!socket->property("mouseAuthorized").toBool()) continue;
                    if (socket->bytesToWrite() > 64 * 1024 || socket->write(frame) < 0) socket->abort();
                }
            }, Qt::QueuedConnection);
        };
        status = new QLabel(QStringLiteral("未监听；键盘捕获未开启")); layout->addWidget(status);
        log = new QPlainTextEdit; log->setReadOnly(true); log->setMaximumBlockCount(2000); layout->addWidget(log);
        auto clear = new QPushButton(QStringLiteral("清空显示")); layout->addWidget(clear);
        connect(clear, &QPushButton::clicked, log, &QPlainTextEdit::clear);
        connect(toggle, &QPushButton::clicked, this, [this] { if (listener.isListening()) stop(); else start(quint16(port->value())); });
        connect(&listener, &QTcpServer::newConnection, this, [this] {
            while (listener.hasPendingConnections()) {
                auto socket = listener.nextPendingConnection();
                clients.insert(socket);
                socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
                append(QStringLiteral("客户端已连接：%1").arg(socket->peerAddress().toString()));
                connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                    clients.remove(socket); socket->deleteLater(); updateStatus(); append(QStringLiteral("客户端已断开"));
                });
                // Only mouse authorization messages are accepted from clients.
                socket->setReadBufferSize(4096);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    QByteArray pending = socket->property("authBuffer").toByteArray();
                    pending += socket->readAll();
                    int end;
                    while ((end = pending.indexOf('\n')) >= 0) {
                        const auto object = QJsonDocument::fromJson(pending.left(end)).object();
                        pending.remove(0, end + 1);
                        const bool authorized = mouseEnabled->isChecked() &&
                            object.value("type").toString() == "mouse_auth" &&
                            object.value("token").toString() == mouseToken->text();
                        socket->setProperty("mouseAuthorized", authorized);
                    }
                    if (pending.size() > 4096) { socket->abort(); return; }
                    socket->setProperty("authBuffer", pending);
                });
                updateStatus();
            }
        });
        connect(&hook, &KeyboardHook::keyPressed, this, &ServerWindow::sendKey);
        connect(&hook, &KeyboardHook::emergencyStop, this, [this] { mouseEnabled->setChecked(false); });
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
        mouseEnabled->setChecked(false); mouseEnabled->setEnabled(false); mouseHook.stop();
        hook.stop(); listener.close();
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
    void append(const QString &text) { log->appendPlainText(text); }
    void updateStatus() { status->setText(listener.isListening() ? QStringLiteral("监听中 · 端口 %1 · 客户端 %2 · 全局键盘捕获已开启").arg(listener.serverPort()).arg(clients.size()) : QStringLiteral("未监听；键盘捕获未开启")); }
    QTcpServer listener;
    KeyboardHook hook;
    MouseHook mouseHook;
    QLineEdit *mouseToken;
    QCheckBox *mouseEnabled;
    QSet<QTcpSocket *> clients;
    QSpinBox *port;
    QPushButton *toggle;
    QLabel *status;
    QPlainTextEdit *log;
    qint64 sequence = 0;
};


