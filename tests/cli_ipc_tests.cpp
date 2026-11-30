#include <QtTest>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QElapsedTimer>
#include <QJsonDocument>
#include "ipc_protocol.h"

class CliIpcTests : public QObject {
    Q_OBJECT

private:
    static QJsonObject waitForCommand(QLocalSocket* socket, const QString& type)
    {
        QByteArray buffer;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 3000) {
            if (!socket->bytesAvailable()) socket->waitForReadyRead(100);
            buffer += socket->readAll();
            while (true) {
                const int newline = buffer.indexOf('\n');
                if (newline < 0) break;
                const QByteArray line = buffer.left(newline).trimmed();
                buffer.remove(0, newline + 1);
                const QJsonObject message = IpcProtocol::parseMessage(line);
                if (message["type"].toString() == type) return message;
            }
        }
        return {};
    }

    static void sendResponse(QLocalSocket* socket, const QJsonObject& request,
                             bool success, const QString& message)
    {
        QJsonObject data;
        data["message"] = message;
        data["port"] = "COM9";
        const qint64 written = socket->write(
            IpcProtocol::buildResponse(request["id"].toString(), success, data));
        QVERIFY(written > 0);
        socket->flush();
        if (socket->bytesToWrite() > 0)
            QVERIFY(socket->waitForBytesWritten(1000));
    }

private slots:
    void clearIsPortScopedAndExitsAfterResponse()
    {
        const QString name = QStringLiteral("ember_cli_test_%1_clear")
                                 .arg(QCoreApplication::applicationPid());
        QLocalServer::removeServer(name);
        QLocalServer server;
        QVERIFY2(server.listen(name), qPrintable(server.errorString()));

        QProcess cli;
        QElapsedTimer elapsed;
        elapsed.start();
        cli.start(QStringLiteral(SERIAL_MONITOR_CLI_PATH),
                  {"--ipc", name, "--clear", "-p", "COM9"});
        QVERIFY(server.waitForNewConnection(2000));
        QLocalSocket* socket = server.nextPendingConnection();
        QVERIFY(socket);

        const QJsonObject request = waitForCommand(socket, "clear_logs");
        QVERIFY(!request.isEmpty());
        QCOMPARE(request["payload"].toObject()["port"].toString(), QStringLiteral("COM9"));
        QVERIFY(!request["id"].toString().isEmpty());
        sendResponse(socket, request, true, QStringLiteral("Logs cleared"));

        QVERIFY(cli.waitForFinished(2000));
        QCOMPARE(cli.exitCode(), 0);
        QVERIFY(elapsed.elapsed() < 2000);
    }

    void sendHexCarriesPortAndFailureExitCode()
    {
        const QString name = QStringLiteral("ember_cli_test_%1_send")
                                 .arg(QCoreApplication::applicationPid());
        QLocalServer::removeServer(name);
        QLocalServer server;
        QVERIFY2(server.listen(name), qPrintable(server.errorString()));

        QProcess cli;
        cli.start(QStringLiteral(SERIAL_MONITOR_CLI_PATH),
                  {"--ipc", name, "--send-hex", "AA 00 0A FF", "-p", "COM9"});
        QVERIFY(server.waitForNewConnection(2000));
        QLocalSocket* socket = server.nextPendingConnection();
        QVERIFY(socket);

        const QJsonObject request = waitForCommand(socket, "send_hex");
        QVERIFY(!request.isEmpty());
        const QJsonObject payload = request["payload"].toObject();
        QCOMPARE(payload["port"].toString(), QStringLiteral("COM9"));
        QCOMPARE(payload["data"].toString(), QStringLiteral("AA000AFF"));
        sendResponse(socket, request, false, QStringLiteral("Serial port not found: COM9"));

        QVERIFY(cli.waitForFinished(2000));
        QCOMPARE(cli.exitCode(), 4);
    }
};

QTEST_GUILESS_MAIN(CliIpcTests)
#include "cli_ipc_tests.moc"
