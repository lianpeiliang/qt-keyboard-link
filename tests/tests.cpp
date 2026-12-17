#include "../server/serverwindow.h"
#include "../client/clientwindow.h"
#include <QtTest>
#ifdef Q_OS_WIN
KeyboardHook *KeyboardHook::instance = nullptr;
#endif

class KeyboardTests : public QObject {
    Q_OBJECT
private:
#ifdef Q_OS_WIN
    static bool modifiersPressed()
    {
        return (GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) |
                GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_LWIN) |
                GetAsyncKeyState(VK_RWIN)) & 0x8000;
    }
    static bool activateOwnedWindow(QWidget &window, QWidget *focus = nullptr)
    {
        window.show();
        window.raise();
        window.activateWindow();
        (focus ? focus : &window)->setFocus(Qt::OtherFocusReason);
        return QTest::qWaitForWindowActive(&window, 1500) &&
               GetForegroundWindow() == reinterpret_cast<HWND>(window.winId());
    }
#endif
private slots:
    void kvmProtocolValidation()
    {
        KvmProtocol::Event original;
        original.kind = "move"; original.x = -20; original.y = 35;
        auto object = QJsonDocument::fromJson(KvmProtocol::encode(original)).object();
        KvmProtocol::Event decoded;
        QVERIFY(KvmProtocol::decode(object, &decoded));
        QCOMPARE(decoded.x, -20);
        QCOMPARE(decoded.y, 35);
        object["x"] = 40000;
        QVERIFY(!KvmProtocol::decode(object, &decoded));
        original.kind = "enter"; original.value = -1; original.y = 4200;
        object = QJsonDocument::fromJson(KvmProtocol::encode(original)).object();
        QVERIFY(KvmProtocol::decode(object, &decoded));
        QCOMPARE(decoded.value, -1);
        QCOMPARE(decoded.y, 4200);
    }

    void mouseProtocolValidation()
    {
        MouseProtocol::Event original;
        original.kind = "down"; original.x = 1234; original.y = 9876; original.value = 1;
        const auto object = QJsonDocument::fromJson(MouseProtocol::encode(original)).object();
        MouseProtocol::Event decoded;
        QVERIFY(MouseProtocol::decode(object, &decoded));
        QCOMPARE(decoded.kind, original.kind);
        QCOMPARE(decoded.x, original.x);
        QCOMPARE(decoded.y, original.y);
        QCOMPARE(decoded.value, original.value);
        auto invalid = object;
        invalid["x"] = 10001;
        QVERIFY(!MouseProtocol::decode(invalid, &decoded));
        invalid = object;
        invalid["value"] = 4;
        QVERIFY(!MouseProtocol::decode(invalid, &decoded));
    }

    void simulationSwitchLifecycle()
    {
        QTcpServer fake;
        QVERIFY(fake.listen(QHostAddress::LocalHost, 0));
        ClientWindow client(nullptr, false);
        auto simulate = client.findChild<QCheckBox *>("simulateKeyboard");
        QVERIFY(simulate);
        QVERIFY(!simulate->isChecked());
        QVERIFY(!simulate->isEnabled());

        client.connectTo("127.0.0.1", fake.serverPort());
        QTRY_VERIFY(fake.hasPendingConnections());
        auto peer = fake.nextPendingConnection();
        QTRY_VERIFY(client.isConnected());
        QVERIFY(simulate->isEnabled());
        QVERIFY(!simulate->isChecked());
        simulate->setChecked(true);
        QVERIFY(simulate->isChecked());

        peer->disconnectFromHost();
        QTRY_VERIFY(!client.isConnected());
        QVERIFY(!simulate->isChecked());
        QVERIFY(!simulate->isEnabled());
        peer->deleteLater();

        client.connectTo("127.0.0.1", fake.serverPort());
        QTRY_VERIFY(fake.hasPendingConnections());
        peer = fake.nextPendingConnection();
        QTRY_VERIFY(client.isConnected());
        QVERIFY(simulate->isEnabled());
        QVERIFY(!simulate->isChecked());

        // Protocol errors must also revoke a previously enabled input switch.
        simulate->setChecked(true);
        peer->write("{\"type\":\"key\",\"key\":\"0\"}\n");
        QTRY_VERIFY(!client.isConnected());
        QVERIFY(!simulate->isChecked());
        QVERIFY(!simulate->isEnabled());
    }
    void invalidKeyboardInput_data()
    {
        QTest::addColumn<QString>("key");
        QTest::newRow("empty") << QString();
        QTest::newRow("zero") << QString("0");
        QTest::newRow("uppercase") << QString("A");
        QTest::newRow("multiple") << QString("123");
        QTest::newRow("newline") << QString("\n");
        QTest::newRow("non-ascii") << QString(QChar(0x4e2d));
    }
    void invalidKeyboardInput()
    {
        QFETCH(QString, key);
        // Only invalid values reach this test: the helper must reject them
        // before calling SendInput, even without the native-test opt-in.
        const auto result = KeyboardInput::sendKey(key);
        QVERIFY(!result.success);
        QVERIFY(!result.error.isEmpty());
    }
    void nativeInputToForegroundEditor()
    {
        if (qgetenv("KEYBOARD_NATIVE_INPUT_TEST") != "1")
            QSKIP("Set KEYBOARD_NATIVE_INPUT_TEST=1 to allow input into a dedicated test editor.");
#ifndef Q_OS_WIN
        QSKIP("Native input integration requires Windows.");
#else
        if (modifiersPressed()) QSKIP("Release local modifiers before running native input tests.");
        ServerWindow server(nullptr, false);
        QVERIFY(server.start(0));
        ClientWindow client(nullptr, false);
        QSignalSpy received(&client, &ClientWindow::keyReceived);
        client.connectTo("127.0.0.1", server.listeningPort());
        QTRY_VERIFY(client.isConnected());
        QTRY_COMPARE(server.clientCount(), 1);
        auto simulate = client.findChild<QCheckBox *>("simulateKeyboard");
        QVERIFY(simulate);

        QLineEdit editor;
        editor.setWindowTitle("Keyboard Link native test target");
        editor.resize(700, 100);
        if (!activateOwnedWindow(editor)) QSKIP("Could not focus the dedicated test editor.");
        HWND expectedForeground = reinterpret_cast<HWND>(editor.winId());
        bool focusLost = false;
        // keyReceived is emitted immediately before simulateKey. Recheck here
        // too, since receiving a network frame is asynchronous. Never inject
        // into an unrelated window if focus changes while the test is running.
        connect(&client, &ClientWindow::keyReceived, &client,
                [&](const QString &) {
                    if (GetForegroundWindow() != expectedForeground || modifiersPressed()) {
                        focusLost = true;
                        simulate->setChecked(false);
                    }
                }, Qt::DirectConnection);

        server.sendKey("1"); // Default mode still receives and prints only.
        QTRY_COMPARE(received.count(), 1);
        QTest::qWait(40);
        QVERIFY2(!focusLost, "Test editor lost foreground focus.");
        QCOMPARE(editor.text(), QString());

        simulate->setChecked(true);
        QString expected;
        const QString keys = "123abcabcdefghijklmnopqrstuvwxyz123456789";
        for (const auto character : keys) {
            if (GetForegroundWindow() != expectedForeground || modifiersPressed())
                QSKIP("Foreground focus or modifier state changed; native input stopped.");
            expected += character;
            server.sendKey(QString(character));
            QTRY_VERIFY(focusLost || editor.text() == expected);
            QVERIFY2(!focusLost, "Test editor lost foreground focus; input was disabled.");
            QCOMPARE(editor.text(), expected);
        }
        QCOMPARE(received.count(), keys.size() + 1);
        QVERIFY(simulate->isChecked());

        simulate->setChecked(false);
        server.sendKey("z");
        QTRY_COMPARE(received.count(), keys.size() + 2);
        QTest::qWait(40);
        QVERIFY2(!focusLost, "Test editor lost foreground focus.");
        QCOMPARE(editor.text(), expected);

        // Focusing the client's own connection field must never edit its IP.
        auto host = client.findChild<QComboBox *>("serverAddress")->lineEdit();
        QVERIFY(host);
        const auto originalHost = host->text();
        if (!activateOwnedWindow(client, host)) QSKIP("Could not focus the test client window.");
        QVERIFY(client.isActiveWindow());
        expectedForeground = reinterpret_cast<HWND>(client.winId());
        simulate->setChecked(true);
        server.sendKey("a");
        QTRY_COMPARE(received.count(), keys.size() + 3);
        QTest::qWait(40);
        QVERIFY2(!focusLost, "Test client lost foreground focus.");
        QCOMPARE(host->text(), originalHost);
        QCOMPARE(editor.text(), expected);
        QVERIFY(simulate->isChecked());

        server.stop();
        QTRY_VERIFY(!client.isConnected());
        QVERIFY(!simulate->isChecked());
        QVERIFY(!simulate->isEnabled());
#endif
    }
    void nativeHookIgnoresInjectedVirtualKeys()
    {
        if (qgetenv("KEYBOARD_NATIVE_INPUT_TEST") != "1")
            QSKIP("Set KEYBOARD_NATIVE_INPUT_TEST=1 to allow input into a dedicated test editor.");
#ifndef Q_OS_WIN
        QSKIP("Native hook integration requires Windows.");
#else
        QLineEdit editor;
        editor.setWindowTitle("Keyboard Link injected-key hook test target");
        editor.resize(700, 100);
        if (!activateOwnedWindow(editor)) QSKIP("Could not focus the dedicated test editor.");
        KeyboardHook hook;
        QVERIFY(hook.start());
        QSignalSpy forwarded(&hook, &KeyboardHook::keyPressed);

        static int injectedAKeyDowns = 0;
        injectedAKeyDowns = 0;
        struct ScopedInputProbe {
            HHOOK handle = nullptr;
            ~ScopedInputProbe() { if (handle) UnhookWindowsHookEx(handle); }
            static LRESULT CALLBACK callback(int code, WPARAM message, LPARAM data)
            {
                if (code == HC_ACTION && (message == WM_KEYDOWN || message == WM_SYSKEYDOWN)) {
                    const auto event = reinterpret_cast<const KBDLLHOOKSTRUCT *>(data);
                    if ((event->flags & LLKHF_INJECTED) && event->vkCode == 'A')
                        ++injectedAKeyDowns;
                }
                return CallNextHookEx(nullptr, code, message, data);
            }
        } probe;
        probe.handle = SetWindowsHookExW(WH_KEYBOARD_LL, ScopedInputProbe::callback,
                                        GetModuleHandleW(nullptr), 0);
        QVERIFY2(probe.handle, "Could not install the test input probe.");
        if (GetForegroundWindow() != reinterpret_cast<HWND>(editor.winId()) || modifiersPressed())
            QSKIP("Foreground focus or modifier state is unsuitable for native input.");

        // A virtual A would normally map to protocol key 'a'. A Unicode packet
        // would be ignored even without the LLKHF_INJECTED regression fix.
        INPUT events[2] = {};
        events[0].type = events[1].type = INPUT_KEYBOARD;
        events[0].ki.wVk = events[1].ki.wVk = 'A';
        events[1].ki.dwFlags = KEYEVENTF_KEYUP;
        const UINT sent = SendInput(2, events, sizeof(INPUT));
        if (sent == 1) SendInput(1, &events[1], sizeof(INPUT));
        QCOMPARE(sent, UINT(2));
        // Observe the actual injected event before layout/IME processing: a
        // virtual A need not produce editor text on every input method.
        QTRY_COMPARE(injectedAKeyDowns, 1);
        QTest::qWait(40); // Drain the hook's queued signal, if incorrectly sent.
        QCOMPARE(forwarded.count(), 0);
#endif
    }
    void directConnectionIgnoresProxy()
    {
        // HttpCachingProxy cannot carry a raw TCP connection. Both endpoints must
        // override it without changing the application's proxy configuration.
        const auto previous = QNetworkProxy::applicationProxy();
        struct RestoreProxy {
            QNetworkProxy proxy;
            ~RestoreProxy() { QNetworkProxy::setApplicationProxy(proxy); }
        } restore{previous};
        const QNetworkProxy invalidProxy(QNetworkProxy::HttpCachingProxy, "127.0.0.1", 9);
        QNetworkProxy::setApplicationProxy(invalidProxy);

        ServerWindow server(nullptr, false);
        QVERIFY(server.start(0));
        ClientWindow client(nullptr, false);
        QSignalSpy received(&client, &ClientWindow::keyReceived);
        client.connectTo("127.0.0.1", server.listeningPort());
        QTRY_COMPARE(server.clientCount(), 1);
        QTRY_VERIFY(client.isConnected());
        server.sendKey("a");
        QTRY_COMPARE(received.count(), 1);
        QCOMPARE(received.at(0).at(0).toString(), QString("a"));
        QCOMPARE(QNetworkProxy::applicationProxy().type(), invalidProxy.type());
    }
    void protocol()
    {
        QString key;
        QVERIFY(Protocol::decode(Protocol::encode("a", 1), &key));
        QCOMPARE(key, QString("a"));
        QVERIFY(!Protocol::decode("garbage", &key));
        QVERIFY(!Protocol::decode("{\"type\":\"key\",\"key\":\"0\"}", &key));
        QVERIFY(!Protocol::decode("{\"type\":\"other\",\"key\":\"a\"}", &key));
    }
    void broadcastAndRestart()
    {
        ServerWindow server(nullptr, false);
        QVERIFY(server.start(0)); // Also verifies Windows hook installation.
        ClientWindow first(nullptr, false), second(nullptr, false);
        QSignalSpy one(&first, &ClientWindow::keyReceived), two(&second, &ClientWindow::keyReceived);
        first.connectTo("127.0.0.1", server.listeningPort());
        second.connectTo("127.0.0.1", server.listeningPort());
        QTRY_COMPARE(server.clientCount(), 2);
        QTRY_VERIFY(first.isConnected() && second.isConnected());
        const QString keys = "abcdefghijklmnopqrstuvwxyz123456789";
        for (const auto ch : keys) server.sendKey(QString(ch));
        QTRY_COMPARE(one.count(), keys.size());
        QTRY_COMPARE(two.count(), keys.size());
        for (int i = 0; i < keys.size(); ++i) {
            QCOMPARE(one.at(i).at(0).toString(), QString(keys.at(i)));
            QCOMPARE(two.at(i).at(0).toString(), QString(keys.at(i)));
        }
        server.stop();
        QTRY_VERIFY(!first.isConnected() && !second.isConnected());
        QVERIFY(server.start(0));
        first.connectTo("127.0.0.1", server.listeningPort());
        QTRY_COMPARE(server.clientCount(), 1);
        server.sendKey("z");
        QTRY_COMPARE(one.count(), keys.size() + 1);
    }
    void fragmentedAndCombinedFrames()
    {
        QTcpServer fake;
        QVERIFY(fake.listen(QHostAddress::LocalHost, 0));
        ClientWindow client(nullptr, false);
        QSignalSpy received(&client, &ClientWindow::keyReceived);
        client.connectTo("127.0.0.1", fake.serverPort());
        QTRY_VERIFY(fake.hasPendingConnections());
        auto peer = fake.nextPendingConnection();
        const auto frame = Protocol::encode("a", 1);
        peer->write(frame.left(5)); peer->flush();
        QTest::qWait(30);
        QCOMPARE(received.count(), 0);
        peer->write(frame.mid(5) + Protocol::encode("9", 2));
        QTRY_COMPARE(received.count(), 2);
        QCOMPARE(received.at(0).at(0).toString(), QString("a"));
        QCOMPARE(received.at(1).at(0).toString(), QString("9"));
        peer->write(QByteArray(5000, 'x'));
        QTRY_VERIFY(!client.isConnected());
    }
    void refusedConnection()
    {
        QTcpServer reserved;
        QVERIFY(reserved.listen(QHostAddress::LocalHost, 0));
        const auto port = reserved.serverPort(); reserved.close();
        ClientWindow client(nullptr, false);
        client.connectTo("127.0.0.1", port);
        QTRY_VERIFY(client.findChild<QPushButton *>()->text() == QStringLiteral("连接"));
        QVERIFY(!client.isConnected());
    }
};
QTEST_MAIN(KeyboardTests)
#include "tests.moc"
