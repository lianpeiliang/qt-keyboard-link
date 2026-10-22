#pragma once
#include <QtWidgets>
#include <QtNetwork>
#include "protocol.h"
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
private:
#ifdef Q_OS_WIN
    HHOOK hook = nullptr;
    static KeyboardHook *instance;
    static LRESULT CALLBACK callback(int code, WPARAM message, LPARAM data)
    {
        if (code == HC_ACTION && (message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && instance) {
            const auto event = reinterpret_cast<const KBDLLHOOKSTRUCT *>(data);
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
                // This protocol is one-way; discard unexpected inbound data in bounded chunks.
                socket->setReadBufferSize(4096);
                connect(socket, &QTcpSocket::readyRead, socket, [socket] { socket->readAll(); });
                updateStatus();
            }
        });
        connect(&hook, &KeyboardHook::keyPressed, this, &ServerWindow::sendKey);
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
        port->setEnabled(false); toggle->setText(QStringLiteral("停止监听")); updateStatus(); return true;
    }
    quint16 listeningPort() const { return listener.serverPort(); }
    int clientCount() const { return clients.size(); }
    void stop()
    {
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
    QSet<QTcpSocket *> clients;
    QSpinBox *port;
    QPushButton *toggle;
    QLabel *status;
    QPlainTextEdit *log;
    qint64 sequence = 0;
};


