#pragma once
#include <QtWidgets>
#include <QtNetwork>
#include <QSettings>
#include "protocol.h"
#include "keyboardinput.h"
#include "mouseinput.h"
#include "kvmkeyboard.h"
#include "uitheme.h"

class ClientWindow : public QWidget {
    Q_OBJECT
public:
    explicit ClientWindow(QWidget *parent = nullptr, bool persistAddresses = true)
        : QWidget(parent), socket(this), timeout(this), persistAddresses(persistAddresses)
    {
        // This is a direct LAN connection; do not inherit application/system proxies.
        socket.setProxy(QNetworkProxy::NoProxy);
        setWindowTitle(QStringLiteral("电脑 B · 键鼠客户端")); resize(820, 700);
        setMinimumSize(640, 500);
        auto layout = new QVBoxLayout(this);
        UiTheme::setup(this, layout);
        UiTheme::hero(layout, QStringLiteral("KVM LINK  /  CLIENT"),
                      QStringLiteral("键鼠客户端"), QStringLiteral("连接服务端，选择接收键鼠控制或查看运行日志。"));
        auto connectionPanel = UiTheme::panel(layout, QStringLiteral("连接服务端"));
        auto row = new QHBoxLayout;
        host = new QComboBox;
        host->setEditable(true);
        host->setInsertPolicy(QComboBox::NoInsert);
        host->setObjectName("serverAddress");
        QSettings settings(QStringLiteral("QtKeyboardLink"), QStringLiteral("Client"));
        const auto history = persistAddresses ? settings.value(QStringLiteral("connection/ipHistory")).toStringList() : QStringList();
        host->addItems(history);
        host->setEditText(persistAddresses ? settings.value(QStringLiteral("connection/lastIp"),
                          QStringLiteral("127.0.0.1")).toString() : QStringLiteral("127.0.0.1"));
        port = new QSpinBox; port->setRange(1, 65535); port->setValue(45454);
        toggle = new QPushButton(QStringLiteral("连接"));
        toggle->setProperty("role", "primary");
        row->addWidget(new QLabel(QStringLiteral("服务端 IP："))); row->addWidget(host);
        row->addWidget(new QLabel(QStringLiteral("端口："))); row->addWidget(port); row->addWidget(toggle); connectionPanel->addLayout(row);
        status = new QLabel(QStringLiteral("未连接")); UiTheme::status(status, false); connectionPanel->addWidget(status);
        auto controlPanel = UiTheme::panel(layout, QStringLiteral("输入控制"));
        simulate = new QCheckBox(QStringLiteral("模拟键盘输入到当前前台窗口"));
        simulate->setObjectName("simulateKeyboard");
        simulate->setEnabled(false);
        controlPanel->addWidget(simulate);
        auto inputHelp = new QLabel(QStringLiteral("连接后勾选上方开关，再切换到记事本等目标软件并放好光标。\n关闭开关时只打印按键；断开连接后开关自动关闭。"));
        inputHelp->setWordWrap(true); inputHelp->setProperty("role", "hint"); controlPanel->addWidget(inputHelp);
        inputStatus = new QLabel(QStringLiteral("模拟输入：关闭（仅打印）")); inputStatus->setProperty("role", "hint"); controlPanel->addWidget(inputStatus);
        auto mouseRow = new QHBoxLayout;
        mouseEnabled = new QCheckBox(QStringLiteral("允许远程鼠标"));
        mouseEnabled->setEnabled(false);
        mouseRow->addWidget(mouseEnabled); mouseRow->addStretch(); controlPanel->addLayout(mouseRow);
        kvmEnabled = new QCheckBox(QStringLiteral("允许 KVM 键鼠控制（Alt+4 切入）"));
        kvmEnabled->setEnabled(false);
        controlPanel->addWidget(kvmEnabled);
        auto resetKeys = new QPushButton(QStringLiteral("紧急释放本机修饰键"));
        controlPanel->addWidget(resetKeys, 0, Qt::AlignRight);
        connect(resetKeys, &QPushButton::clicked, this, [this] {
            kvmEnabled->setChecked(false);
            kvmKeyboard.resetModifiers();
            log->appendPlainText(QStringLiteral("已发送本机修饰键释放事件。"));
        });
        connect(&crossingTimer, &QTimer::timeout, this, [this] { checkCrossing(); });
        crossingTimer.setInterval(40);
        connect(kvmEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled && !mouseInput.available()) {
                kvmEnabled->setChecked(false);
                log->appendPlainText(QStringLiteral("当前环境不支持 KVM 输入。"));
                return;
            }
            if (!enabled) { stopCrossing(); kvmKeyboard.release(); mouseInput.release(); }
            if (socket.state() == QAbstractSocket::ConnectedState) {
                QJsonObject ready;
                ready["type"] = "kvm_ready"; ready["ready"] = enabled;
                ready["crossingVersion"] = 1;
                socket.write(QJsonDocument(ready).toJson(QJsonDocument::Compact) + '\n');
            }
        });
        connect(mouseEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled && !mouseInput.available()) {
                log->appendPlainText(QStringLiteral("当前环境不支持鼠标模拟输入。"));
                mouseEnabled->setChecked(false); return;
            }
            if (!enabled) mouseInput.release();
        });
        connect(simulate, &QCheckBox::toggled, this, [this](bool enabled) {
            inputStatus->setText(enabled ? QStringLiteral("模拟输入：已开启，请切换到目标软件") : QStringLiteral("模拟输入：关闭（仅打印）"));
        });
        auto logPanel = UiTheme::panel(layout, QStringLiteral("运行日志"));
        layout->setStretch(layout->count() - 1, 1);
        log = new QPlainTextEdit; log->setReadOnly(true); log->setMaximumBlockCount(2000); logPanel->addWidget(log, 1);
        auto clear = new QPushButton(QStringLiteral("清空显示")); logPanel->addWidget(clear, 0, Qt::AlignRight);
        connect(clear, &QPushButton::clicked, log, &QPlainTextEdit::clear);
        connect(toggle, &QPushButton::clicked, this, [this] {
            if (socket.state() != QAbstractSocket::UnconnectedState) { socket.abort(); resetUi(); }
            else connectTo(host->currentText().trimmed(), quint16(port->value()));
        });
        timeout.setSingleShot(true); timeout.setInterval(5000);
        connect(&timeout, &QTimer::timeout, this, [this] { socket.abort(); resetUi(); log->appendPlainText(QStringLiteral("连接超时，请检查 IP、端口和网络。")); });
        connect(&socket, &QTcpSocket::connected, this, [this] {
            timeout.stop(); socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);
            rememberAddress(requestedAddress);
            simulate->setEnabled(true);
            mouseEnabled->setEnabled(true);
            kvmEnabled->setEnabled(true);
            status->setText(QStringLiteral("已连接 %1:%2").arg(socket.peerAddress().toString()).arg(socket.peerPort()));
            UiTheme::status(status, true);
            log->appendPlainText(QStringLiteral("连接成功，等待按键……"));
        });
        connect(&socket, &QTcpSocket::disconnected, this, [this] { resetUi(); log->appendPlainText(QStringLiteral("连接已断开，可点击连接重试。")); });
        connect(&socket, QOverload<QAbstractSocket::SocketError>::of(&QTcpSocket::error), this, [this](QAbstractSocket::SocketError) {
            const auto error = socket.errorString(); socket.abort(); resetUi(); log->appendPlainText(QStringLiteral("网络错误：%1").arg(error));
        });
        socket.setReadBufferSize(8192);
        connect(&socket, &QTcpSocket::readyRead, this, &ClientWindow::readFrames);
    }
    void connectTo(const QString &address, quint16 requestedPort)
    {
        if (address.isEmpty() || socket.state() != QAbstractSocket::UnconnectedState) return;
        requestedAddress = address.trimmed();
        buffer.clear(); host->setEnabled(false); port->setEnabled(false); toggle->setText(QStringLiteral("断开"));
        status->setText(QStringLiteral("连接中……")); timeout.start(); socket.connectToHost(address, requestedPort);
    }
    bool isConnected() const { return socket.state() == QAbstractSocket::ConnectedState; }
signals:
    void keyReceived(const QString &key);
private:
    void rememberAddress(const QString &address)
    {
        if (!persistAddresses || address.isEmpty()) return;
        QSettings settings(QStringLiteral("QtKeyboardLink"), QStringLiteral("Client"));
        auto history = settings.value(QStringLiteral("connection/ipHistory")).toStringList();
        history.removeAll(address);
        history.prepend(address);
        while (history.size() > 20) history.removeLast();
        settings.setValue(QStringLiteral("connection/ipHistory"), history);
        settings.setValue(QStringLiteral("connection/lastIp"), address);
        host->clear();
        host->addItems(history);
        host->setEditText(address);
    }
    void resetUi()
    {
        simulate->setChecked(false); simulate->setEnabled(false);
        mouseEnabled->setChecked(false); mouseEnabled->setEnabled(false); mouseInput.release();
        kvmEnabled->setChecked(false); kvmEnabled->setEnabled(false);
        kvmKeyboard.release();
        stopCrossing();
        timeout.stop(); buffer.clear(); host->setEnabled(true); port->setEnabled(true);
        toggle->setText(QStringLiteral("连接")); status->setText(QStringLiteral("未连接"));
        UiTheme::status(status, false);
    }
    void readFrames()
    {
        while (socket.bytesAvailable() > 0) {
            buffer += socket.read(4096);
            int end;
            while ((end = buffer.indexOf('\n')) >= 0) {
                if (end <= 4096) {
                    const auto object = QJsonDocument::fromJson(buffer.left(end)).object();
                    if (object.value("type").toString() == "kvm") {
                        KvmProtocol::Event event;
                        if (!KvmProtocol::decode(object, &event)) {
                            qWarning() << "Invalid KVM message kind:" << object.value("kind").toString();
                            protocolError(QStringLiteral("KVM 消息格式无效，类型：%1。请确认两端版本一致。")
                                          .arg(object.value("kind").toString()));
                            return;
                        }
                        buffer.remove(0, end + 1);
                        if (kvmEnabled->isChecked()) {
                            bool ok = true;
                            if (event.kind == "stop") { stopCrossing(); kvmKeyboard.release(); mouseInput.release(); }
                            else if (event.kind == "enter") {
                                crossingDirection = event.value;
                                crossingArmed = false; edgeTicks = 0;
                                ok = mouseInput.position(event.value > 0 ? 100 : 9900, event.y);
                                if (ok) crossingTimer.start();
                            }
                            else if (event.kind == "key") ok = kvmKeyboard.send(event);
                            else if (event.kind == "move") ok = mouseInput.relative(event.x, event.y);
                            else if (event.kind == "button") ok = mouseInput.setButton(event.value, event.down);
                            else if (event.kind == "wheel") ok = mouseInput.wheel(event.value);
                            if (!ok) {
                                kvmEnabled->setChecked(false);
                                log->appendPlainText(QStringLiteral("KVM 输入失败，已关闭控制。"));
                            }
                        }
                        continue;
                    }
                    if (object.value("type").toString() == "mouse") {
                        MouseProtocol::Event event;
                        if (!MouseProtocol::decode(object, &event)) { protocolError(); return; }
                        buffer.remove(0, end + 1);
                        if (mouseEnabled->isChecked()) {
                            if (event.kind == "stop") mouseEnabled->setChecked(false);
                            else if (!mouseInput.send(event)) {
                                mouseEnabled->setChecked(false);
                                log->appendPlainText(QStringLiteral("鼠标输入失败，已关闭共享。"));
                            }
                        }
                        continue;
                    }
                }
                QString key;
                if (end > 4096 || !Protocol::decode(buffer.left(end), &key)) { protocolError(); return; }
                buffer.remove(0, end + 1);
                log->appendPlainText(QStringLiteral("%1  收到：%2").arg(QTime::currentTime().toString("HH:mm:ss.zzz"), key));
                qInfo().noquote() << "Received:" << key;
                emit keyReceived(key);
                simulateKey(key);
            }
            if (buffer.size() > 4096) { protocolError(); return; }
        }
    }
    void simulateKey(const QString &key)
    {
        if (!simulate->isChecked() || !isConnected()) return;
        // Never edit this client's connection controls with incoming characters.
        if (isActiveWindow()) {
            inputStatus->setText(QStringLiteral("模拟输入：等待切换到目标软件（当前按键仅打印）"));
            return;
        }
#ifdef Q_OS_WIN
        if (!GetForegroundWindow()) {
            inputStatus->setText(QStringLiteral("模拟输入：没有可用的前台窗口（当前按键仅打印）"));
            return;
        }
        // A locally held modifier can turn otherwise literal input into a command.
        if ((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) |
             GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_LWIN) |
             GetAsyncKeyState(VK_RWIN)) & 0x8000) {
            inputStatus->setText(QStringLiteral("模拟输入：请松开 B 端的修饰键（当前按键仅打印）"));
            return;
        }
#endif
        const auto result = KeyboardInput::sendKey(key);
        if (!result.success) {
            simulate->setChecked(false);
            inputStatus->setText(QStringLiteral("模拟输入：失败，开关已关闭"));
            log->appendPlainText(result.error);
            return;
        }
        inputStatus->setText(QStringLiteral("模拟输入：已发送 %1").arg(key));
    }
    void stopCrossing()
    {
        crossingTimer.stop(); crossingDirection = 0; crossingArmed = false; edgeTicks = 0;
    }
    void checkCrossing()
    {
        int x, y, w, h;
        if (!crossingDirection || !kvmEnabled->isChecked() || !isConnected()) { stopCrossing(); return; }
        if (!mouseInput.pointerPosition(&x, &y, &w, &h)) return;
        const int distance = crossingDirection > 0 ? x : w - 1 - x;
        if (distance > qMax(4, w / 200)) crossingArmed = true;
        if (crossingArmed && distance <= 2) ++edgeTicks;
        else edgeTicks = 0;
        if (edgeTicks < 4) return;
        QJsonObject reply;
        reply["type"] = "kvm_return";
        reply["y"] = qBound(0, int(10000LL * y / (h - 1)), 10000);
        socket.write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
        stopCrossing();
    }
    void protocolError(const QString &reason = QString())
    {
        socket.abort(); resetUi();
        log->appendPlainText(reason.isEmpty() ? QStringLiteral("收到无效或过长的数据，已断开连接。")
                                              : reason + QStringLiteral(" 已断开连接。"));
    }
    QTcpSocket socket;
    QTimer timeout;
    QByteArray buffer;
    QComboBox *host;
    QString requestedAddress;
    bool persistAddresses;
    QSpinBox *port;
    QPushButton *toggle;
    QLabel *status;
    QCheckBox *simulate;
    QCheckBox *mouseEnabled;
    MouseInput mouseInput;
    KvmKeyboard kvmKeyboard{mouseInput};
    QCheckBox *kvmEnabled;
    QTimer crossingTimer;
    int crossingDirection = 0;
    int edgeTicks = 0;
    bool crossingArmed = false;
    QLabel *inputStatus;
    QPlainTextEdit *log;
};

