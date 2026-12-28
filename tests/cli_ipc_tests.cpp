#include <QtTest>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QElapsedTimer>
#include <QJsonDocument>
#include "ipc_protocol.h"
#include "bt_log.h"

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
    void bluetoothQueryIsReadOnlyAndPortScoped()
    {
        const auto name=QString("sc_bt_%1").arg(QCoreApplication::applicationPid());
        QLocalServer server;
        QVERIFY(server.listen(name));
        QProcess cli;
        cli.start(QStringLiteral(SERIAL_MONITOR_CLI_PATH),{"--ipc",name,"--get-hci","120","-p","COM9","--json"});
        QVERIFY(server.waitForNewConnection(3000));
        auto *s=server.nextPendingConnection();
        const auto request=waitForCommand(s,"get_hci");
        QCOMPARE(request["payload"].toObject()["port"].toString(),QString("COM9"));
        QCOMPARE(request["payload"].toObject()["count"].toInt(),120);
        const auto parsed = BtLog::selection("LMTX:20 15");
        QCOMPARE(parsed.size(), 1);
        auto bad = QJsonObject::fromVariantMap(parsed.first().toMap());
        QCOMPARE(bad["validation"].toString(), QString("invalid"));
        QVERIFY(bad["complete"].toBool());
        QCOMPARE(bad["warnings"].toArray().size(), 1);
        bad["context_hint"] = "疑似缺少 FE，可能为功率控制回复。";
        // The first row also covers older servers without validation metadata.
        const auto mixed = QJsonObject::fromVariantMap(
            BtLog::selection("LMRX:78 [general] [INF] interrupted").value(0).toMap());
        QVERIFY(mixed["mixed_log"].toBool());
        LogEntry cmd("15:11:10.223", "RX", "TX:01 03 14 <CT-I> 0lad9", {}, "COM9");
        cmd.sequence = 1;
        auto tail = cmd;
        tail.sequence++;
        tail.text = "02 00 08";
        const BtLog::Reader row = [&](int i) -> const LogEntry& { return i ? tail : cmd; };
        const auto hci = QJsonObject::fromVariantMap(BtLog::read(row,0,2).describe(row,0,2));
        QCOMPARE(hci["candidate_raw"].toString(), QString("01 03 14 02 00 08"));
        const QJsonArray frames{QJsonObject{{"link_quality",252},{"complete",true}}, bad, mixed, hci};
        s->write(IpcProtocol::buildResponse(request["id"].toString(),true,{{"frames",frames}}));
        s->flush();
        QVERIFY(cli.waitForFinished(3000));
        QCOMPARE(cli.exitCode(),0);
        const auto json=QJsonDocument::fromJson(cli.readAllStandardOutput()).object();
        QCOMPARE(json["data"].toObject()["frames"].toArray(),frames);
        cli.start(QStringLiteral(SERIAL_MONITOR_CLI_PATH),{"--ipc",name,"--get-hci","120","-p","COM9"});
        QVERIFY(server.waitForNewConnection(3000));
        s = server.nextPendingConnection();
        const auto plain = waitForCommand(s, "get_hci");
        QCOMPARE(plain["payload"], request["payload"]);
        s->write(IpcProtocol::buildResponse(plain["id"].toString(),true,{{"frames",frames}}));
        s->flush();
        QVERIFY(cli.waitForFinished(3000));
        QCOMPARE(cli.exitCode(),0);
        const auto output = QString::fromUtf8(cli.readAllStandardOutput());
        QVERIFY(output.contains("20 15"));
        QVERIFY(output.contains(bad["warnings"].toArray().first().toString()));
        QVERIFY(output.contains(bad["context_hint"].toString()));
        QVERIFY(output.contains("疑似日志混入"));
        QVERIFY(output.contains("帧头不完整"));
        QVERIFY(output.contains("候选拼接（未合并）"));
        QVERIFY(output.contains(hci["candidate_raw"].toString()));
        QCOMPARE(output.count("参数异常 ·"), 1);
        for(const auto& args:QList<QStringList>{{"--get-hci","0","-p","COM9"},
                {"--get-hci","501","-p","COM9"},{"--get-hci","30"},
                {"--get-hci","5","-p","COM9","--send-hex","ff"}}) {
            cli.start(QStringLiteral(SERIAL_MONITOR_CLI_PATH),QStringList{"--ipc",name}+args);
            QVERIFY(cli.waitForFinished(3000));
            QVERIFY(cli.exitCode()!=0);
            QVERIFY(!server.hasPendingConnections());
        }
    }

    void waitTimeoutAndDisconnect()
    {
        for (bool drop:{false,true}) {
            const auto name=QString("sc_deadline_%1_%2").arg(QCoreApplication::applicationPid()).arg(drop);
            QLocalServer server;
            QVERIFY(server.listen(name));
            QProcess cli;
            cli.start(QStringLiteral(SERIAL_MONITOR_CLI_PATH),{"--ipc",name,"-p","COM9","--wait-for","Ready",
                "--timeout","1","--json"});
            QVERIFY(server.waitForNewConnection(3000));
            auto* s=server.nextPendingConnection();
            auto request=waitForCommand(s,"get_status");
            s->write(IpcProtocol::buildResponse(request["id"].toString(),true,{{"connected",true},{"port","COM9"},{"wait_rx",true}}));
            if (drop) s->write(IpcProtocol::buildMessage("status_update",{{"port","COM9"},{"connected",false}}));
            s->flush();
            QVERIFY(cli.waitForFinished(3000));
            QCOMPARE(cli.exitCode(),drop?4:5);
        }
    }

    void waitOnlyMatchesNewBytesOnRequestedPort()
    {
        const auto name=QString("sc_wait_%1").arg(QCoreApplication::applicationPid());
        QLocalServer server;
        QVERIFY(server.listen(name));
        QProcess cli;
        cli.start(QStringLiteral(SERIAL_MONITOR_CLI_PATH),{"--ipc",name,"-p","COM9","--send-hex","FF",
            "--wait-hex","AA BB","--timeout","3","--json"});
        QVERIFY(server.waitForNewConnection(3000));
        auto* s=server.nextPendingConnection();
        auto raw=[&](QString port,QString hex){
            s->write(IpcProtocol::buildMessage("raw_data",{{"port",port},{"raw_hex",hex}}));
        };
        auto request=waitForCommand(s,"get_status");
        QVERIFY(!request.isEmpty());
        raw("COM9","AA BB FF");
        s->write(IpcProtocol::buildResponse(request["id"].toString(),true,{{"connected",true},{"port","COM9"},{"wait_rx",true}}));
        s->flush();
        request=waitForCommand(s,"send_hex");
        QVERIFY(!request.isEmpty());
        s->write(IpcProtocol::buildResponse(request["id"].toString(),true,{{"sent_bytes",1}}));
        raw("COM1","AA BB 00"); raw("COM9","01 AA"); raw("COM9","BB 44");
        s->flush();
        QVERIFY(cli.waitForFinished(4000));
        QCOMPARE(cli.exitCode(),0);
        auto result=QJsonDocument::fromJson(cli.readAllStandardOutput()).object();
        QCOMPARE(result["raw_hex"].toString(),QString("AA BB 44"));
        QCOMPARE(result["sent_bytes"].toInt(),1);
    }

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
