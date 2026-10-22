#include "../server/serverwindow.h"
#include "../client/clientwindow.h"
#include <QtTest>
KeyboardHook *KeyboardHook::instance = nullptr;

class KeyboardTests : public QObject {
    Q_OBJECT
private slots:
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

        ServerWindow server;
        QVERIFY(server.start(0));
        ClientWindow client;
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
        ServerWindow server;
        QVERIFY(server.start(0)); // Also verifies Windows hook installation.
        ClientWindow first, second;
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
        ClientWindow client;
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
        ClientWindow client;
        client.connectTo("127.0.0.1", port);
        QTRY_VERIFY(client.findChild<QPushButton *>()->text() == QStringLiteral("连接"));
        QVERIFY(!client.isConnected());
    }
};
QTEST_MAIN(KeyboardTests)
#include "tests.moc"
