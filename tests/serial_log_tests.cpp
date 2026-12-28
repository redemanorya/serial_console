#include <QtTest>
#include <QAbstractItemModel>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "config_manager.h"
#include "log_exporter.h"
#include "serial_tab_page.h"
#include "release_update.h"

class SerialLogTests : public QObject {
    Q_OBJECT

private:
    static void receive(SerialTabPage& page, const QByteArray& data)
    {
        QVERIFY(QMetaObject::invokeMethod(&page, "onDataReceived",
                                         Qt::DirectConnection,
                                         Q_ARG(QByteArray, data),
                                         Q_ARG(QString, QStringLiteral("COM9"))));
    }

private slots:
    void mixedHciCom9Replay()
    {
        SerialTabPage page;
        page.setPortName("COM9");
        const QByteArray input =
            "TX:01 03 14 <CT-I> 0lad9\n02 00 08 \nRX:04 0e 07 01 03 14 00 00 08 f3\n";
        receive(page, input);
        auto* model = static_cast<LogListModel*>(page.logModel());
        QTRY_COMPARE(model->rowCount(), 3);
        const auto original = page.getRecentLogs(3);
        const auto text = model->getRangeText(0, 0, 2, 500);
        const auto frames = page.recentHci(3)["frames"].toArray();
        QCOMPARE(frames.size(), 2);
        const auto cmd = frames[0].toObject();
        QCOMPARE(cmd["raw"].toString(), QString("01 03 14"));
        QCOMPARE(cmd["type"].toString(), QString("CMD"));
        QCOMPARE(cmd["direction"].toString(), QString("TX"));
        QCOMPARE(cmd["opcode"].toInt(), 0x1403);
        QVERIFY(cmd["title"].toString().contains("Read Link Quality"));
        QVERIFY(cmd["header_incomplete"].toBool());
        QVERIFY(!cmd.contains("handle"));
        QVERIFY(!cmd["complete"].toBool());
        QCOMPARE(cmd["validation"].toString(), QString("incomplete"));
        QCOMPARE(cmd["line_count"].toInt(), 1);
        QVERIFY(cmd["mixed_log"].toBool());
        QVERIFY(cmd["warnings"].toArray().first().toString().contains("日志混入"));
        QCOMPARE(cmd["candidate_raw"].toString(), QString("01 03 14 02 00 08"));
        const auto hint = cmd["context_hint"].toString();
        for (const auto* word : {"未合并", "0x1403", "0x0800", "一致"}) QVERIFY(hint.contains(word));
        const auto evt = frames[1].toObject();
        QCOMPARE(evt["row"].toInt(), 2);
        QCOMPARE(evt["handle"].toInt(), 0x0800);
        QCOMPARE(evt["link_quality"].toInt(), 243);
        QVERIFY(evt["complete"].toBool());
        model->setTraceEnabled(true);
        auto info = [&](int i){ return model->data(model->index(i),LogListModel::TraceRole).toMap(); };
        QTRY_COMPARE(info(2)["link_quality"].toInt(), 243);
        QVERIFY(info(1).isEmpty());
        const auto selection = model->analyzeSelection(text, 0, 2);
        QCOMPARE(selection.size(), 2);
        for (const auto* key : {"raw", "candidate_raw", "validation", "warnings", "context_hint", "mixed_log"}) {
            QCOMPARE(QJsonValue::fromVariant(info(0)[key]), cmd[key]);
            QCOMPARE(QJsonValue::fromVariant(selection.first().toMap()[key]), cmd[key]);
        }
        QVERIFY(!model->analyzeSelection(text).first().toMap().contains("candidate_raw"));
        QVERIFY(!model->findMatches("0lad9").isEmpty());
        QVERIFY(model->findMatches("候选拼接").isEmpty());
        QCOMPARE(model->getRangeText(0, 0, 2, 500), text);
        QCOMPARE(page.getRecentLogs(3), original);
        const auto exported = LogExporter::generateText(page.logBuffer_.getAll(), "COM9", LogDisplayMode::Text);
        QVERIFY(exported.contains("TX:01 03 14 <CT-I> 0lad9"));
        QVERIFY(!exported.contains("候选拼接"));
        QCOMPARE(page.txBytes(), 0);
    }

    void mixedHciEventsAndAcl()
    {
        auto describe = [](QString first, QString second) {
            LogEntry a("15:11:10.223", "RX", first, {}, "COM9");
            a.sequence = 1;
            auto b = a;
            ++b.sequence;
            b.text = second;
            const BtLog::Reader row = [&](int i) -> const LogEntry& { return i ? b : a; };
            return BtLog::read(row, 0, 2).describe(row, 0, 2);
        };
        const auto evt = describe("RX:04 0e 07 01 [general] [INF] reset", "03 14 00 00 08 f3");
        QCOMPARE(evt["event_code"].toInt(), 14);
        QCOMPARE(evt["candidate_raw"].toString(), QString("04 0E 07 01 03 14 00 00 08 F3"));
        QCOMPARE(evt["raw"].toString(), QString("04 0E 07 01"));
        QCOMPARE(evt["expected_size"].toInt(), 10);
        QVERIFY(!evt.contains("opcode") && !evt.contains("link_quality"));
        const auto acl = describe("H4:02 00 28 06 00 <CT-I> 1234", "02 00 40 00 aa bb");
        QCOMPARE(acl["type"].toString(), QString("ACL"));
        QCOMPARE(acl["handle"].toInt(), 0x0800);
        QCOMPARE(acl["candidate_raw"].toString(), QString("02 00 28 06 00 02 00 40 00 AA BB"));
        QVERIFY(!acl.contains("cid"));
        const auto reset = describe("HCI:01 03 0c [general] [INF] debug", "00");
        QCOMPARE(reset["candidate_raw"].toString(), QString("01 03 0C 00"));
        for (const auto& f : {evt, acl, reset}) {
            QVERIFY(f["mixed_log"].toBool());
            QCOMPARE(f["line_count"].toInt(), 1);
            QVERIFY(!f["complete"].toBool());
            QCOMPARE(f["validation"].toString(), QString("incomplete"));
            QVERIFY(f["context_hint"].toString().contains("未合并"));
        }
        for (const auto& t : {"02 00 00 00 aa bb", "03 00 40 00 aa bb", "01 00 40 00 aa bb"})
            QVERIFY(!describe("TX:02 00 28 06 00 <CT-I> debug", t).contains("candidate_raw"));
        QVERIFY(!describe("RX:02 00 18 06 00 [DBG] log", "02 00 40 00 aa bb").contains("candidate_raw"));
        QVERIFY(!describe("RX:04 0e 06 01 <CT-I> log", "03 14 00 00 08").contains("candidate_raw"));
        QVERIFY(!describe("RX:04 0f 03 <CT-I> log", "03 14 00").contains("candidate_raw"));
        const auto complete = describe("TX:01 03 0c 00 <CT-I> debug", "aa");
        QVERIFY(complete["mixed_log"].toBool());
        QVERIFY(complete["complete"].toBool());
        QVERIFY(!complete.contains("candidate_raw"));
        QCOMPARE(complete["opcode"].toInt(), 0x0c03);
        for (const auto* invalid : {"HFP TX:01 03 14 <CT-I> debug", "br_afh_map:02 00 08 [DBG] log",
                "TX:01 <CT-I> 03 14", "TX:01 03 1 <CT-I> tag", "TX:01 03 14 plain text",
                "TX:01 ZZ 14 [DBG] debug", "TX:01 03 0c 00 ff [DBG] log", "TX:ff ff ff <CT-I> debug",
                "TX:01 03 00 [DBG] debug", "RX:04 00 [DBG] debug", "cur:01 03 14 [DBG] debug",
                "01 03 14 <CT-I> debug", "RX:02 ff 0f [DBG] debug", "TX:03 00 00 <CT-I> debug"})
            QVERIFY2(BtLog::selection(invalid).isEmpty(), invalid);
    }

    void mixedHciEventChecksOriginalRequest()
    {
        LogEntry cmd("15:11:10.223", "RX", "TX:01 05 14 02 00 08", {}, "COM9");
        cmd.sequence = 5;
        auto evt = cmd;
        evt.sequence++;
        evt.text = "RX:04 0e 07 01 <CT-I> diagnostic";
        auto tail = evt;
        tail.sequence++;
        tail.text = "05 14 00 00 08 f3";
        const BtLog::Reader row = [&](int i) -> const LogEntry& { return i == 0 ? cmd : i == 1 ? evt : tail; };
        auto result = [&] { return BtLog::read(row, 1, 3).describe(row, 1, 3); };
        QVERIFY(result()["context_hint"].toString().contains("上一条请求"));
        QVERIFY(result()["context_hint"].toString().contains("0x1405"));
        cmd.text.replace("00 08", "01 08");
        QVERIFY(!result().contains("candidate_raw"));
        cmd.sequence--;
        QVERIFY(result().contains("candidate_raw"));
        QVERIFY(!result()["context_hint"].toString().contains("一致"));
        const auto separate = BtLog::selection("TX:01 03 14 <CT-I> debug\n01030c00040e0401030c00");
        QCOMPARE(separate.size(), 3);
        QCOMPARE(separate.last().toMap()["type"].toString(), QString("EVT"));
    }

    void mixedHciBoundariesAndRefresh()
    {
        LogEntry head("15:11:10.223", "RX", "TX:01 03 14 <CT-I> 0lad9", {}, "COM9");
        head.sequence = 21;
        auto tail = head;
        tail.sequence++;
        tail.text = "02 00 08";
        auto reply = tail;
        reply.sequence++;
        reply.text = "RX:04 0e 07 01 03 14 00 00 08 f3";
        auto describe = [](const QVector<LogEntry>& logs) {
            const BtLog::Reader row = [&](int i) -> const LogEntry& { return logs[i]; };
            return BtLog::read(row, 0, logs.size()).describe(row, 0, logs.size());
        };
        for (int test = 0; test < 8; ++test) {
            auto other = tail;
            switch (test) {
            case 0: other.portName = "COM8"; break;
            case 1: other.sequence++; break;
            case 2: other.timestamp = "15:11:10.224"; break;
            case 3: other.level = "TX"; break;
            case 4: other.level = "SYS"; break;
            case 5: other.text.prepend("RX:"); break;
            case 6: other.text = "02 00 08 <CT-I> debug"; break;
            case 7: other.text = "0x02,0x00,0x8"; break;
            }
            QVERIFY(!describe({head, other, reply}).contains("candidate_raw"));
        }
        for (const auto* bad : {"02 00", "02 00 08 ff", "01 08", "00", "02 00 f8", "02 ff 0f", "02 00 0z"}) {
            auto other = tail;
            other.text = bad;
            QVERIFY(!describe({head, other}).contains("candidate_raw"));
        }
        auto embedded = head;
        embedded.text += " RX:04 0e 07";
        QVERIFY(!describe({embedded, tail}).contains("candidate_raw"));
        auto mismatch = reply;
        mismatch.text.replace("03 14", "05 14");
        QVERIFY(!describe({head, tail, mismatch}).contains("candidate_raw"));
        auto later = reply;
        later.timestamp = "15:11:10.224";
        QVERIFY(!describe({head, tail, later})["context_hint"].toString().contains("一致"));
        QVector<LogEntry> burst{head};
        for (int n = 1; n <= 5; ++n) {
            auto next = tail;
            next.sequence = head.sequence + n;
            burst.append(next);
            QCOMPARE(describe(burst).contains("candidate_raw"), n <= BtLog::contextRows);
            burst.last().text = "[general] [INF] diagnostic";
        }
        burst[1].text = "[general] [INF] HCI:01 03 0C 00";
        burst[2].text = tail.text;
        QVERIFY(!describe(burst).contains("candidate_raw"));

        LogListModel model;
        model.setTraceEnabled(true);
        auto info = [&]{ return model.data(model.index(0), LogListModel::TraceRole).toMap(); };
        model.appendBatch({head});
        QTRY_VERIFY(info()["mixed_log"].toBool());
        QVERIFY(!info().contains("candidate_raw"));
        model.toggleTraceRow(0);
        QSignalSpy changes(&model, &LogListModel::dataChanged);
        model.appendBatch({tail});
        QVERIFY(!changes.isEmpty());
        QVERIFY(info().contains("candidate_raw"));
        QVERIFY(!info()["context_hint"].toString().contains("一致"));
        model.appendBatch({reply});
        QVERIFY(info()["context_hint"].toString().contains("一致"));
        mismatch.text = "RX:04 0e 07 01 03 14 00 01 08 f3";
        model.replaceLast(mismatch);
        QVERIFY(!info().contains("candidate_raw"));
        QVERIFY(info()["context_hint"].toString().contains("不符"));
        QVERIFY(info()["expanded"].toBool());
        model.replaceLast(reply);
        QVERIFY(info().contains("candidate_raw"));
        QCOMPARE(info()["raw"].toString(), QString("01 03 14"));
    }

    void mixedAfhReplay()
    {
        SerialTabPage page;
        page.setPortName("COM9");
        const QByteArray input =
            "<CT-I>0 LMRX:78 [general] [INF] bat_voltage_record_reset: reset\n"
            "[general] [INF] bat_voltage_record_reset: reset\n"
            "[general] [INF] battery_acts_charge_status_check: 3->1\n"
            "fc 80 56 00 01 03 00 00 00 00 00 00 e0 ff 7f\n"
            "<CT-I>0 LMRX:fe 1f 01\n";
        receive(page, input);
        auto* model = static_cast<LogListModel*>(page.logModel());
        QTRY_COMPARE(model->rowCount(), 5);
        const auto original = page.getRecentLogs(5);
        const auto text = model->getRangeText(0, 0, 4, 500);
        const auto frames = page.recentHci(5)["frames"].toArray();
        QCOMPARE(frames.size(), 2);
        const auto prefix = frames.first().toObject();
        QCOMPARE(prefix["raw"].toString(), QString("78"));
        QCOMPARE(prefix["line_count"].toInt(), 1);
        QCOMPARE(prefix["expected_size"].toInt(), 16);
        QVERIFY(!prefix["complete"].toBool());
        QCOMPARE(prefix["validation"].toString(), QString("incomplete"));
        QVERIFY(prefix["mixed_log"].toBool());
        QVERIFY(prefix["warnings"].toArray().first().toString().contains("日志混入"));
        QVERIFY(!prefix.contains("used_channels"));
        QCOMPARE(prefix["candidate_raw"].toString(), QString("78 FC 80 56 00 01 03 00 00 00 00 00 00 E0 FF 7F"));
        QCOMPARE(frames.last().toObject()["row"].toInt(), 4);
        model->setTraceEnabled(true);
        auto info = [&](int i){ return model->data(model->index(i),LogListModel::TraceRole).toMap(); };
        QTRY_VERIFY(!info(0).isEmpty());
        for (int i : {1, 2, 3}) QVERIFY(info(i).isEmpty());
        const auto selection = model->analyzeSelection(text, 0, 4);
        QCOMPARE(selection.size(), 2);
        for (const auto& key : {"raw", "candidate_raw", "validation", "warnings", "context_hint", "mixed_log"}) {
            QCOMPARE(QJsonValue::fromVariant(info(0)[key]), prefix[key]);
            QCOMPARE(QJsonValue::fromVariant(selection.first().toMap()[key]), prefix[key]);
        }
        QVERIFY(!model->analyzeSelection(text).first().toMap().contains("candidate_raw"));
        QCOMPARE(model->getRangeText(0, 0, 4, 500), text);
        QCOMPARE(page.getRecentLogs(5), original);
        QVERIFY(!model->findMatches("bat_voltage_record_reset").isEmpty());
        QVERIFY(model->findMatches("疑似日志混入").isEmpty());
        const auto exported = LogExporter::generateText(page.logBuffer_.getAll(), "COM9", LogDisplayMode::Text);
        QVERIFY(exported.contains("LMRX:78 [general]"));
        QVERIFY(!exported.contains("疑似日志混入"));
    }

    void mixedLogCandidateBoundaries()
    {
        LogEntry head("18:58:40.951","RX","<CT-I>0 LMRX:78 [general] [INF] message",{},"COM9");
        head.sequence = 5;
        auto tail = head;
        tail.sequence++;
        tail.text = "fc 80 56 00 01 03 00 00 00 00 00 00 e0 ff 7f";
        auto describe = [](const LogEntry& a, const LogEntry& b) {
            const BtLog::Reader row = [&](int i) -> const LogEntry& {return i ? b : a;};
            return BtLog::read(row,0,2).describe(row,0,2);
        };
        QVERIFY(describe(head,tail).contains("candidate_raw"));
        for (int test = 0; test < 9; ++test) {
            auto other = tail;
            switch (test) {
            case 0: other.portName = "COM8"; break;
            case 1: other.sequence++; break;
            case 2: other.timestamp = "18:58:40.952"; break;
            case 3: other.level = "TX"; break;
            case 4: other.level = "SYS"; break;
            case 5: other.text.prepend("LMRX:"); break;
            case 6: other.text.chop(3); break;
            case 7: other.text.replace(0,2,"fd"); break; // invalid instant
            case 8: other.text += " 00"; break;
            }
            auto result = describe(head,other);
            QVERIFY(!result.contains("candidate_raw"));
            QVERIFY(!result["complete"].toBool());
            QCOMPARE(result["line_count"].toInt(),1);
        }
        const auto escape = BtLog::selection("LMRX:fe [general] [INF] debug").value(0).toMap();
        QVERIFY(escape["mixed_log"].toBool());
        QVERIFY(!escape["complete"].toBool());
        QVERIFY(!escape.contains("extended_opcode"));
        QVERIFY(BtLog::selection("LMTX:7 [general] bad\nLMRX:zz [INF] error\ncur:78 [INF] info").isEmpty());
        LogListModel model;
        model.setTraceEnabled(true);
        auto first = [&]{ return model.data(model.index(0), LogListModel::TraceRole).toMap(); };
        model.appendBatch({head});
        QTRY_VERIFY(first()["mixed_log"].toBool());
        model.toggleTraceRow(0);
        QVERIFY(!first().contains("candidate_raw"));
        QSignalSpy updates(&model,&LogListModel::dataChanged);
        model.appendBatch({tail});
        QTRY_VERIFY(!updates.isEmpty());
        QVERIFY(first()["expanded"].toBool());
        QVERIFY(first().contains("candidate_raw"));
        tail.text += " ff";
        model.replaceLast(tail);
        QVERIFY(!first().contains("candidate_raw"));
        model.clear();
        QCOMPARE(model.rowCount(),0);
    }

    void incAndDecContext()
    {
        SerialTabPage page;
        page.setPortName("COM9");
        const QByteArray up = "<CT-I>0 LMRX:fe 1f 01\n<CT-I> cur:50\n<CT-I> INC\n<CT-I> rst:52\n";
        const QByteArray down = "<CT-I>0 LMRX:fe 1f 00\n<CT-I> cur:56\n<CT-I> DEC\n<CT-I> rst:54\n";
        const QByteArray shortReply = "<CT-I>0 LMTX:20 15\n";
        const QByteArray normal = "<CT-I>0 LMTX:fe 20 15\n";
        receive(page, up + normal + down + normal + up + shortReply + down + shortReply
                + QByteArray(up).replace("INC","DEC") + shortReply
                + QByteArray(down).replace("DEC","INC") + shortReply
                + QByteArray(up).replace("rst:52","rst:48") + shortReply);
        QTRY_COMPARE(page.bufferSize(), 35);
        const auto frames = page.recentHci(50)["frames"].toArray();
        QCOMPARE(frames.size(), 14);
        for (int i : {1,3}) {
            QCOMPARE(frames[i].toObject()["title"].toString(), QString("LMP_POWER_CONTROL_RES"));
            QVERIFY(!frames[i].toObject().contains("context_hint"));
        }
        QVERIFY(frames[5].toObject()["context_hint"].toString().contains("升功率"));
        QVERIFY(frames[7].toObject()["context_hint"].toString().contains("降功率"));
        for (int i : {5,7,9,11,13}) {
            QCOMPARE(frames[i].toObject()["validation"].toString(), QString("invalid"));
            if (i > 7) QVERIFY(!frames[i].toObject().contains("context_hint"));
        }
    }

    void afhAndChannelClassification()
    {
        auto decode = [](const QString& data) {
            return BtLog::selection("LMRX:" + data).value(0).toMap();
        };
        const QString map20 = "ff ff 0f 00 00 00 00 00 00 00";
        const auto on = decode("78 fe ff ff 07 01 " + map20);
        QCOMPARE(on["validation"].toString(), QString("valid"));
        QCOMPARE(on["used_channels"].toInt(), 20);
        const auto off = decode("78 00 00 00 00 00 00 00 00 00 00 00 00 00 00 80");
        QCOMPARE(off["validation"].toString(), QString("valid"));
        QVERIFY(!off.contains("used_channels"));
        for (const QString& header : {"78 01 00 00 00 01 ", "78 00 00 00 08 01 ", "78 00 00 00 00 02 "})
            QCOMPARE(decode(header + map20)["validation"].toString(), QString("invalid"));
        const auto low = decode("78 00 00 00 00 01 ff ff 07 00 00 00 00 00 00 80");
        QCOMPARE(low["used_channels"].toInt(), 19);
        QCOMPARE(low["validation"].toString(), QString("invalid"));
        QVERIFY(!low["warnings"].toStringList().isEmpty());
        QCOMPARE(decode("78 00 00 00 00 01 ff ff 07 00 00 00 00 00 00 00")["validation"].toString(),
                 QString("invalid"));
        QCOMPARE(decode("78 00 00 00 00 01 ff ff 0f 00 00 00 00 00 00 80")["validation"].toString(),
                 QString("invalid"));
        const auto all = decode("78 00 00 00 00 01 ff ff ff ff ff ff ff ff ff 7f");
        QCOMPARE(all["used_channels"].toInt(),79);
        QCOMPARE(all["validation"].toString(),QString("valid"));
        QCOMPARE(decode("78 01 00")["validation"].toString(), QString("incomplete"));
        const auto classification = decode("ff 11 0c f0 ff ff ff ff ff ff 0f 00");
        QCOMPARE(classification["validation"].toString(), QString("valid"));
        const auto edge = decode("fe 11 01 00 00 00 00 00 00 00 00 c0");
        QCOMPARE(edge["good_channels"].toInt(), 2);
        QCOMPARE(edge["bad_channels"].toInt(), 1);
        QCOMPARE(edge["unknown_channels"].toInt(), 76);
        const auto reserved = decode("ff 11 02 00 00 00 00 00 00 00 00 80");
        QCOMPARE(reserved["validation"].toString(), QString("invalid"));
        QCOMPARE(reserved["reserved_channels"].toInt(), 3);
        QVERIFY(reserved["warnings"].toStringList().join(" ").contains("78"));
        QCOMPARE(decode("ff 11 02")["validation"].toString(), QString("incomplete"));
    }

    void powerControlReplay()
    {
        SerialTabPage page;
        page.setPortName("COM9");
        const QByteArray lines =
            "TX:01 03 14 02 00 08\nRX:04 0e 07 01 03 14 00 00 08 fc\n"
            "<CT-I>0 LMRX:fe 1f 00\n<CT-I> cur:62\n<CT-I> DEC\n<CT-I> rst:60\n"
            "<CT-I>0 LMTX:fe 20 15\n<CT-I> 0la7a\n"
            "<CT-I>0 LMRX:fe 1f 00\n<CT-I> cur:60\n<CT-I> DEC\n<CT-I> rst:58\n"
            "<CT-I>0 LMTX:20 15 \n";
        receive(page, lines);
        auto *model = static_cast<LogListModel *>(page.logModel());
        QTRY_COMPARE(model->rowCount(), 13);
        const auto logs = page.getRecentLogs(20);
        QCOMPARE(logs.last().toObject()["raw_hex"].toString(),
                 QString("3C 43 54 2D 49 3E 30 20 4C 4D 54 58 3A 32 30 20 31 35 20 0A"));
        const auto text = model->getRangeText(0, 0, 12, 500);
        const auto frames = page.recentHci(20)["frames"].toArray();
        QCOMPARE(frames.size(), 6);
        QCOMPARE(frames[1].toObject()["link_quality"].toInt(), 252);
        QCOMPARE(frames[3].toObject()["title"].toString(), QString("LMP_POWER_CONTROL_RES"));
        const auto bad = frames.last().toObject();
        QCOMPARE(bad["raw"].toString(), QString("20 15"));
        QCOMPARE(bad["size"].toInt(), 2);
        QCOMPARE(bad["expected_size"].toInt(), 2);
        QCOMPARE(bad["serial_level"].toString(), QString("RX"));
        QCOMPARE(bad["direction"].toString(), QString("TX"));
        QCOMPARE(bad["lmp_opcode"].toInt(), 16);
        QVERIFY(bad["complete"].toBool());
        QCOMPARE(bad["validation"].toString(), QString("invalid"));
        QCOMPARE(bad["key_size"].toInt(), 21);
        const auto field = bad["fields"].toArray().last().toObject();
        QCOMPARE(field["label"].toString(), QString("Key_Size"));
        QCOMPARE(field["hex"].toString(), QString("15"));
        QVERIFY(field["value"].toString().contains("0x15"));
        QVERIFY(bad["warnings"].toArray().first().toString().contains("Key_Size"));
        QVERIFY(bad["context_hint"].toString().contains("疑似缺少 FE"));
        for (int i = 0; i < 5; ++i) {
            QVERIFY(frames[i].toObject()["warnings"].toArray().isEmpty());
            QVERIFY(!frames[i].toObject().contains("context_hint"));
        }
        const auto alone = page.recentHci(1)["frames"].toArray().first().toObject();
        QCOMPARE(alone["warnings"], bad["warnings"]);
        QVERIFY(!alone.contains("context_hint"));
        model->setTraceEnabled(true);
        auto annotation = [&] {
            return model->data(model->index(12), LogListModel::TraceRole).toMap();
        };
        QTRY_VERIFY(!annotation().isEmpty());
        const auto selected = model->analyzeSelection(text, 0, 12);
        QCOMPARE(selected.size(), frames.size());
        for (const auto &key : {"validation", "warnings", "fields", "raw", "type", "complete"}) {
            QCOMPARE(QJsonValue::fromVariant(annotation()[key]), bad[key]);
            QCOMPARE(QJsonValue::fromVariant(selected.last().toMap()[key]), bad[key]);
        }
        QCOMPARE(annotation()["context_hint"].toString(), bad["context_hint"].toString());
        QCOMPARE(selected.last().toMap()["context_hint"].toString(), bad["context_hint"].toString());
        QVERIFY(!model->analyzeSelection(text).last().toMap().contains("context_hint"));
        QVERIFY(BtLog::selection("<CT-I> cur:62\n<CT-I> rst:01").isEmpty());
        QCOMPARE(model->getRangeText(0, 0, 12, 500), text);
        QVERIFY(model->findMatches("Key_Size").isEmpty());
        QCOMPARE(page.getRecentLogs(20), logs);
        const auto entries = page.logBuffer_.getAll();
        const auto json = LogExporter::generateJson(entries, page.portName());
        const auto plain = LogExporter::generateText(entries, page.portName(), LogDisplayMode::Text);
        for (const auto& output : {json, plain}) {
            QVERIFY(output.contains("LMTX:20 15"));
            QVERIFY(!output.contains("Key_Size"));
            QVERIFY(!output.contains("疑似缺少"));
        }
        QCOMPARE(page.txBytes(), 0);
    }

    void lmpParameterBounds()
    {
        for (int tid : {0, 1}) {
            for (int value : {0, 1, 6, 7, 8, 15, 16, 17, 21, 255}) {
                const auto bytes = QByteArray(1, char(0x20 | tid)).append(char(value));
                const auto list = BtLog::selection(QString::fromLatin1(bytes.toHex(' ')));
                QCOMPARE(list.size(), 1);
                const auto f = list.first().toMap();
                const bool valid = value >= 7 && value <= 16;
                QCOMPARE(f["validation"].toString(), valid ? QString("valid") : QString("invalid"));
                QCOMPARE(f["tid"].toInt(), tid);
                QCOMPARE(f["key_size"].toInt(), value);
                QVERIFY(f["complete"].toBool());
                QVERIFY(f.contains("warnings"));
                QCOMPARE(f["warnings"].toStringList().isEmpty(), valid);
                QVERIFY(!f.contains("context_hint"));
            }
        }
        const auto partial = BtLog::selection("LMTX:20").first().toMap();
        QCOMPARE(partial["validation"].toString(), QString("incomplete"));
        QVERIFY(!partial["complete"].toBool());
        QVERIFY(!partial.contains("key_size"));
        QVERIFY(partial["warnings"].toStringList().isEmpty());
        const auto hci = BtLog::selection("TX:01 03 0C 00").first().toMap();
        QCOMPARE(hci["validation"].toString(), QString("unchecked"));
        QVERIFY(hci["complete"].toBool());
    }

    void powerControlParameterBounds()
    {
        for (const auto& hex : {"fe 1f 00", "ff 1f 01", "ff 1f 02"}) {
            const auto f = BtLog::selection("LMRX:" + QString(hex)).first().toMap();
            QCOMPARE(f["validation"].toString(), QString("valid"));
            QVERIFY(f["warnings"].toStringList().isEmpty());
        }
        for (const auto& hex : {"fe 1f 03", "ff 1f ff"}) {
            const auto f = BtLog::selection("LMTX:" + QString(hex)).first().toMap();
            QVERIFY(f["complete"].toBool());
            QCOMPARE(f["validation"].toString(), QString("invalid"));
            QCOMPARE(f["warnings"].toStringList().size(), 1);
            QVERIFY(!f.contains("context_hint"));
        }
        for (const auto& hex : {"ff 20 aa", "ff 20 55", "fe 20 15"}) {
            const auto f = BtLog::selection("LMRX:" + QString(hex)).first().toMap();
            QCOMPARE(f["validation"].toString(), QString("unchecked"));
            QVERIFY(f["warnings"].toStringList().isEmpty());
            const auto fields = f["fields"].toList();
            QCOMPARE(fields.size(), QString(hex).startsWith("ff") ? 6 : 5);
            for (int i = 2; i <= 4; ++i)
                QCOMPARE(fields[i].toMap()["value"].toString(),
                         QString(hex).endsWith("aa") ? QString("最大功率") : QString("已调整一级"));
        }
        const auto shortReply = BtLog::selection("LMTX:fe 20").first().toMap();
        QCOMPARE(shortReply["validation"].toString(), QString("incomplete"));
        QVERIFY(shortReply["warnings"].toStringList().isEmpty());
    }

    void powerHintRequiresContinuousEvidence()
    {
        LogEntry request("17:13:34.974", "RX", "<CT-I>0 LMRX:fe 1f 00", {}, "COM9");
        LogEntry reply("17:13:34.974", "RX", "<CT-I>0 LMTX:20 15", {}, "COM9");
        request.sequence = 1;
        reply.sequence = 2;
        auto hasHint = [](const LogEntry& a, const LogEntry& b) {
            const BtLog::Reader row = [&](int i) -> const LogEntry& { return i ? b : a; };
            return BtLog::read(row, 1, 2).describe(row, 1).contains("context_hint");
        };
        QVERIFY(hasHint(request, reply));
        for (const auto& line : {"<CT-I>1 LMRX:fe 1f 00", "<CT-I>0 LMTX:fe 1f 00",
                                 "<CT-I>0 LMRX:ff 1f 00", "<CT-I>0 LMRX:fe 1f 03",
                                 "<CT-I>0 LMTX:fe 20 15", "LMRX:fe 1f 00"}) {
            auto other = request;
            other.text = line;
            QVERIFY(!hasHint(other, reply));
        }
        for (const auto& line : {"<CT-I>0 LMTX:20 10", "<CT-I>0 LMTX:21 15",
                                 "<CT-I>0 LMTX:20 ff", "<CT-I>0 LMRX:20 15", "LMTX:20 15"}) {
            auto other = reply;
            other.text = line;
            QVERIFY(!hasHint(request, other));
        }
        auto other = reply;
        other.portName = "COM8";
        QVERIFY(!hasHint(request, other));
        other = reply;
        other.timestamp = "17:13:35.225";
        QVERIFY(!hasHint(request, other));
        other.timestamp = "17:13:34.950";
        QVERIFY(!hasHint(request, other));
        other = reply;
        other.sequence = 3;
        QVERIFY(!hasHint(request, other));

        LogListModel m;
        m.setMaxEntries(100);
        m.setTraceEnabled(true);
        m.appendBatch({request, reply});
        auto info = [&](int i) { return m.data(m.index(i), LogListModel::TraceRole).toMap(); };
        QTRY_VERIFY(info(1).contains("context_hint"));
        m.appendBatch(QVector<LogEntry>(99, LogEntry("17:13:35.000", "RX", "other", {}, "COM9")));
        QCOMPARE(info(0)["validation"].toString(), QString("invalid"));
        QVERIFY(!info(0).contains("context_hint"));
        m.setTraceEnabled(false);
        QVERIFY(info(0).isEmpty());
    }

    void powerHintRespectsReconnectFilterAndPause()
    {
        SerialTabPage page;
        page.setPortName("COM9");
        const QByteArray request = "<CT-I>0 LMRX:fe 1f 00\n";
        const QByteArray reply = "<CT-I>0 LMTX:20 15\n";
        auto *model = static_cast<LogListModel *>(page.logModel());
        model->setTraceEnabled(true);
        auto last = [&] { return page.recentHci(30)["frames"].toArray().last().toObject(); };
        receive(page, request);
        QVERIFY(QMetaObject::invokeMethod(&page, "onEngineStatusChanged", Qt::DirectConnection,
            Q_ARG(QString, QString("COM9")), Q_ARG(bool, false), Q_ARG(SerialConfig, SerialConfig{})));
        QVERIFY(QMetaObject::invokeMethod(&page, "onEngineStatusChanged", Qt::DirectConnection,
            Q_ARG(QString, QString("COM9")), Q_ARG(bool, true), Q_ARG(SerialConfig, SerialConfig{})));
        receive(page, reply);
        QTRY_COMPARE(model->rowCount(), 2);
        QVERIFY(!last().contains("context_hint"));
        QVERIFY(!model->analyzeSelection(model->getRangeText(0, 0, 1, 500), 0, 1)
                     .last().toMap().contains("context_hint"));
        for (const auto& middle : {"<CT-I>0 LMTX:fe 20 15\n", "<CT-I>0 LMRX:fe 11 00\n",
                                   "<CT-I> DEC\n<CT-I> DEC\n<CT-I> DEC\n<CT-I> DEC\n"}) {
            page.clearLogs();
            receive(page, request + middle + reply);
            QTRY_VERIFY(page.bufferSize() >= 3);
            QVERIFY(!last().contains("context_hint"));
        }
        page.clearLogs();
        page.setPaused(true);
        receive(page, request + "<CT-I> DEC\n" + reply);
        QTRY_COMPARE(page.bufferSize(), 3);
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(last().contains("context_hint"));
        page.setPaused(false);
        page.setFilter("LM");
        QCOMPARE(model->rowCount(), 2);
        auto info = [&](int i) { return model->data(model->index(i), LogListModel::TraceRole).toMap(); };
        QTRY_COMPARE(info(1)["validation"].toString(), QString("invalid"));
        QVERIFY(!info(1).contains("context_hint"));
        QVERIFY(last().contains("context_hint"));
        page.setFilter("");
        QTRY_VERIFY(info(2).contains("context_hint"));
    }

    void mixedBluetoothLogsRemainIntact()
    {
        SerialTabPage page,other;
        const QByteArray lines=
            "LineIn Play Init\nTX:01 03 14 02 00 08\nRX:04 0e 07 01 03 14 00 00 08 fc\n"
            "HFP RX:\n+CIEV: 4,2\nle_afh_map: 01 01 f0 01 1c\n"
            "<CT-I>0 LMRX:78 92 52 3a 01 01 e4 ff 0b 00 00 38 00 00 00 60\n";
        receive(page,lines);
        auto* m=static_cast<LogListModel*>(page.logModel());
        QTRY_COMPARE(m->rowCount(),7);
        const auto before=page.getRecentLogs(10);
        const auto text=m->getRangeText(0,0,6,500);
        auto info=[&](int r){return m->data(m->index(r),LogListModel::TraceRole).toMap();};
        QVERIFY(info(1).isEmpty());
        m->setTraceEnabled(true);
        QTRY_COMPARE(info(2)["link_quality"].toInt(),252);
        QCOMPARE(info(1)["opcode"].toInt(),0x1403);
        QCOMPARE(info(1)["handle"].toInt(),0x0800);
        QCOMPARE(info(1)["direction"].toString(),QString("TX"));
        QCOMPARE(info(6)["type"].toString(),QString("LMP"));
        QCOMPARE(info(6)["used_channels"].toInt(),20);
        for(int i:{0,3,4,5}) QVERIFY(info(i).isEmpty());
        m->toggleTraceRow(1);
        QVERIFY(info(1)["expanded"].toBool());
        QCOMPARE(text,m->getRangeText(0,0,6,500));
        QCOMPARE(before,page.getRecentLogs(10));
        QVERIFY(!other.logModel()->property("traceEnabled").toBool());
        m->setTraceEnabled(false);
        QVERIFY(info(2).isEmpty());
        page.setPaused(true);
        receive(page,"DBG: 01 03 0c 00\n");
        QTRY_COMPARE(page.recentHci(100)["frame_count"].toInt(),4);
        QCOMPARE(page.recentHci(1)["frames"].toArray()[0].toObject()["opcode"].toInt(),0x0c03);
        QCOMPARE(other.recentHci(100)["frame_count"].toInt(),0);
        QCOMPARE(m->rowCount(),7);
    }

    void wrappedAclIsRetriedWithoutConsumingLogs()
    {
        LogListModel m;
        auto info=[&](int r){return m.data(m.index(r),LogListModel::TraceRole).toMap();};
        auto line=[](QString s){return LogEntry("00:00:00.001","RX",s,{},"COM9");};
        const auto first=line("TX:02 00 08 10 00 0c 00 01 00 03 0e 08 00 45 00 41 00");
        m.setMaxEntries(100);
        m.setTraceEnabled(true);
        m.appendBatch({first});
        QTRY_COMPARE(info(0)["expected_size"].toInt(),21);
        QVERIFY(!info(0)["complete"].toBool());
        m.appendBatch({line("00 0")});
        QTRY_COMPARE(info(0)["expected_size"].toInt(),21);
        m.replaceLast(line("00 00 00 00"));
        QTRY_VERIFY(info(1)["complete"].toBool());
        QVERIFY(info(0).isEmpty());
        QCOMPARE(info(1)["line_count"].toInt(),2);
        QCOMPARE(info(1)["cid"].toInt(),1);
        QVERIFY(info(1)["title"].toString().contains("Connection Response"));
        m.appendBatch(QVector<LogEntry>(99,line("Audio Init")));
        QVERIFY(info(0).isEmpty());
        m.rebuild({first,line("hello"),line("RX:04 0E 04 01 03 0C 00")});
        QTRY_COMPARE(info(2)["opcode"].toInt(),0x0c03);
        QCOMPARE(info(0)["line_count"].toInt(),1);
        QVERIFY(info(1).isEmpty());
        m.rebuild({line("DBG: 01 03 14 02")});
        QTest::qWait(25);
        QVERIFY(info(0).isEmpty());
        m.appendBatch({line("00 08")});
        QTRY_COMPARE(info(1)["handle"].toInt(),0x0800);
        m.clear();
        QCOMPARE(m.rowCount(),0);
    }

    void manualAndBinaryBluetoothParsing()
    {
        auto list=BtLog::selection("[12:00:00.112] 0x01, 0x03, 0x0c, 0x00\n"
                                   "04 0E 07 01 05 14 00 00 08 FC\nnot a packet\n"
                                   "LMTX:fe 20 03");
        QCOMPARE(list.size(),3);
        QCOMPARE(list[1].toMap()["rssi"].toInt(),-4);
        QCOMPARE(list[2].toMap()["extended_opcode"].toInt(),32);
        QCOMPARE(BtLog::selection("01030c00040e0401030c00").size(),2);
        QVERIFY(BtLog::selection("01 0g 0c 00\n01 03 0c 00 ff\n0 1\nLMP:eb ff").isEmpty());
        SerialTabPage p;
        p.setReceiveDisplayMode(3);
        receive(p,QByteArray::fromHex("01030c00040e0401030c00"));
        QTRY_COMPARE(p.recentHci(10)["frame_count"].toInt(),2);
        QCOMPARE(p.recentHci(10)["frames"].toArray()[1].toObject()["source"].toString(),QString("binary"));
    }

    void scheduledSendsStopOnCountDisconnectAndShortWrite()
    {
        struct Port : SerialTabPage {
            QList<QByteArray> writes;
            bool fail=false;
            qint64 writeBytes(const QByteArray& data) override {
                writes<<data;
                return fail?0:data.size();
            }
            bool online(bool value) {
                return QMetaObject::invokeMethod(this,"onEngineStatusChanged",Qt::DirectConnection,
                    Q_ARG(QString,QString("COM9")),Q_ARG(bool,value),Q_ARG(SerialConfig,SerialConfig{}));
            }
        } port;
        QVERIFY(port.online(true));
        QVERIFY(!port.startTimed("01 ZZ",true,"NONE",20,2));
        QVERIFY(!port.startTimed("01 FF",true,"NONE",19,2));
        QSignalSpy sent(&port,&SerialTabPage::commandSent);
        QVERIFY(port.startTimed("01 FF",true,"CRLF",20,3));
        QCOMPARE(port.writes.size(),1);
        QTRY_VERIFY(!port.sending());
        QCOMPARE(port.writes.size(),3);
        QCOMPARE(port.txBytes(),6);
        QCOMPARE(sent.size(),1);
        QCOMPARE(port.writes.last(),QByteArray::fromHex("01ff"));
        QVERIFY(port.startTimed("AT",false,"CRLF",20,0));
        QCOMPARE(port.writes.last(),QByteArray("AT\r\n"));
        QVERIFY(port.online(false));
        QVERIFY(port.online(true));
        QTest::qWait(55);
        QCOMPARE(port.writes.size(),4);
        port.fail=true;
        QVERIFY(!port.startTimed("AT",false,"NONE",20,0));
        QVERIFY(!port.sending());
        QVERIFY(!port.sendError().isEmpty());
    }

    void rawIpcPrecedesDisplayAndIgnoresPause()
    {
        SerialTabPage p;
        p.setPaused(true);
        QSignalSpy raw(&p,&SerialTabPage::rawDataReceived);
        receive(p,"no newline");
        QCOMPARE(raw.size(),1);
        QCOMPARE(raw.first().first().toByteArray(),QByteArray("no newline"));
        QCOMPARE(p.bufferSize(),0);
        p.setSplit(2,"32");
        receive(p,QByteArray(5000,'A'));
        QCOMPARE(raw.size(),3);
        QCOMPARE(raw.at(1).first().toByteArray().size(),4096);
        QCOMPARE(raw.at(2).first().toByteArray().size(),904);
    }

    void hciAndSplitBoundaries()
    {
        SerialTabPage p;
        p.setReceiveDisplayMode(3);
        receive(p,QByteArray::fromHex("040e04"));
        QCOMPARE(p.bufferSize(),0);
        receive(p,QByteArray::fromHex("01030c000201200200abcd03010001ff0501000140ff01030c00"));
        QCOMPARE(p.bufferSize(),5);
        auto* m=static_cast<LogListModel*>(p.logModel());
        QTRY_COMPARE(m->rowCount(),5);
        QVERIFY(m->getText(0).contains("Reset"));
        QVERIFY(m->getText(3).contains("ISO"));
        QCOMPARE(m->hciDetail(0)["fields"].toList().size(),6);
        QVERIFY(p.getRecentLogs(5).first().toObject()["hci"].toObject()["title"].toString().contains("Reset"));
        p.setReceiveDisplayMode(0);
        p.clearLogs();
        QVERIFY(!p.setSplit(3,"F"));
        QVERIFY(p.setSplit(3,"0D0A"));
        receive(p,"abc\r"); receive(p,"\nxyz\r\n");
        QCOMPARE(p.bufferSize(),2);
        QCOMPARE(p.getRecentLogs(2).first().toObject()["raw_hex"].toString(),QString("61 62 63 0D 0A"));
        QVERIFY(p.setSplit(2,"2"));
        receive(p,"12345");
        QCOMPARE(p.bufferSize(),4);
        QVERIFY(p.setSplit(1,"15"));
        receive(p,"678");
        QTRY_COMPARE(p.bufferSize(),6);
        QVERIFY(!p.startTimed("AA",true,"NONE",20,2));
        QVERIFY(!p.sending());
    }

    void sustainedTrafficRefreshesWithoutWaitingForSilence()
    {
        SerialTabPage first;
        SerialTabPage second;
        SerialTabPage third;
        const QList<SerialTabPage*> panes{&first, &second, &third};
        QByteArray block;
        QVector<QByteArray> expected;
        qsizetype delivered = 0;
        QTimer input;
        input.setTimerType(Qt::PreciseTimer);
        input.setInterval(5);
        connect(&input, &QTimer::timeout, this, [&] {
            block.clear();
            for (int i = 0; i < 26; ++i) {
                const auto line = "LineIn " + QByteArray::number(expected.size()) +
                                  " " + QByteArray(42, 'x') + "\r\n";
                expected.append(line);
                block += line;
            }
            for (auto* pane : panes) receive(*pane, block);
            delivered += block.size();
        });
        input.start();
        QTRY_VERIFY_WITH_TIMEOUT(first.logModel_.rowCount() >= 100 &&
                                 second.logModel_.rowCount() >= 100 &&
                                 third.logModel_.rowCount() >= 100, 600);
        QVERIFY(input.isActive());
        input.stop();
        for (auto* pane : panes) {
            QTRY_COMPARE_WITH_TIMEOUT(pane->logModel_.rowCount(), expected.size(), 400);
            QCOMPARE(pane->rxBytes(), delivered);
            const auto actual = pane->logBuffer_.getAll();
            for (qsizetype i = 0; i < expected.size(); ++i)
                QCOMPARE(actual[i].rawBytes, expected[i]);
        }
    }

    void textResumesAcrossBurstBoundaryAndKeepsCrLfTogether()
    {
        SerialTabPage page;
        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Text));
        const QByteArray first = QByteArray(4095, 'A') + '\r';
        receive(page, first);
        receive(page, "\nnext\r\n");
        QTRY_COMPARE_WITH_TIMEOUT(page.bufferSize(), 2, 200);
        const auto records = page.logBuffer_.getAll();
        QCOMPARE(records[0].rawBytes, first + '\n');
        QCOMPARE(records[1].rawBytes, QByteArray("next\r\n"));
    }

    void overCapacityBatchKeepsNewestRows()
    {
        LogListModel model;
        model.setMaxEntries(100);
        QVector<LogEntry> rows;
        for (int i = 0; i < 250; ++i)
            rows.append(LogParser::parseLine(QByteArray::number(i), QStringLiteral("COM9")));
        model.appendBatch(rows);
        QCOMPARE(model.rowCount(), 100);
        QVERIFY(model.getText(0).endsWith(QStringLiteral(" 150")));
        model.appendBatch(rows.sliced(0, 25));
        QCOMPARE(model.rowCount(), 100);
        QVERIFY(model.getText(0).endsWith(QStringLiteral(" 175")));
        QVERIFY(model.getText(99).endsWith(QStringLiteral(" 24")));
    }

    void releaseCheckUsesVersionOrderAndPlatformAssets()
    {
        const auto release = [](const QString& tag, bool pre = false, bool draft = false,
                                const QString& package = "SerialDebugPlatform-Windows-x64.zip") {
            return QJsonObject{{"tag_name", tag}, {"prerelease", pre}, {"draft", draft},
                               {"assets", QJsonArray{QJsonObject{{"name", package}, {"state", "uploaded"}}}}};
        };
        const QJsonArray releases{
            release("v1.9.0"), release("v2.0.0-rc2", true), release("v2.0.0", false),
            release("v2.0.0-rc10", true), release("v2.1.0-rc2", true),
            release("v2.2.0", false, false, "macOS.dmg"), release("v9.0.0", false, true)
        };
        const auto check = [&](const QString& installed) {
            return ReleaseUpdate::newestCompatible(releases, installed, "owner/serial_console",
                                                   "-Windows-x64.zip");
        };
        QCOMPARE(check("2.0.0-rc2")["latestVersion"].toString(), QStringLiteral("v2.1.0-rc2"));
        QVERIFY(check("2.0.0").isEmpty());
        QVERIFY(check("2.1.0-rc2").isEmpty());
        QCOMPARE(ReleaseUpdate::newestCompatible(
                     QJsonArray{release("v2.0.0-rc10", true), release("v2.0.0-rc2", true)},
                     "2.0.0-rc1", "owner/serial_console", "-Windows-x64.zip")["latestVersion"].toString(),
                 QStringLiteral("v2.0.0-rc10"));
        QCOMPARE(ReleaseUpdate::newestCompatible(
                     QJsonArray{release("v2.0.0"), release("v2.0.0-rc3", true)},
                     "2.0.0-rc3", "owner/serial_console", "-Windows-x64.zip")["latestVersion"].toString(),
                 QStringLiteral("v2.0.0"));
    }

    void sendSettingsPreserveLegacyHistoryAndSeparatePorts()
    {
        QTemporaryDir directory(QDir::current().filePath("serial-console-send-XXXXXX"));
        QVERIFY2(directory.isValid(), qPrintable(directory.errorString()));
        const QString path = directory.filePath("settings.json");
        {
            QFile legacy(path);
            QVERIFY(legacy.open(QIODevice::WriteOnly));
            const QByteArray data = R"({"send":{"append":"LF","history":["legacy"]}})";
            QCOMPARE(legacy.write(data), data.size());
        }

        auto& manager = ConfigManager::instance();
        QVERIFY(manager.load(path));
        auto& send = manager.config().send;
        QCOMPARE(send.history, QStringList{QStringLiteral("legacy")});
        QCOMPARE(send.append, QStringLiteral("LF"));
        QCOMPARE(send.historyLimit, 30);
        QVERIFY(send.recordsForPort("COM9").isEmpty());

        const QVariantMap preset{
            {"uid", QStringLiteral("command-1")}, {"name", QStringLiteral("读版本")},
            {"note", QStringLiteral("CR 行尾")}, {"format", QStringLiteral("text")},
            {"payload", QStringLiteral(" version ")}, {"ending", QStringLiteral("CR")}
        };
        send.quickCommands.append(preset);
        const QVariantMap record{
            {"format", QStringLiteral("hex")}, {"payload", QStringLiteral("00 FE")},
            {"ending", QStringLiteral("NONE")}, {"source", QStringLiteral("CLI")},
            {"timestamp", QStringLiteral("2026-12-03T00:00:00.100Z")}
        };
        send.addRecord("COM9", record);
        send.addRecord("COM9", preset);
        send.addRecord("COM9", record);
        send.addRecord("COM30", preset);
        send.setHistoryLimit(2);
        QVERIFY(manager.save());
        manager.resetToDefault();
        QVERIFY(manager.load(path));

        const auto& restored = manager.config().send;
        QCOMPARE(restored.history, QStringList{QStringLiteral("legacy")});
        QCOMPARE(restored.historyLimit, 2);
        QCOMPARE(restored.quickCommands, QVariantList{preset});
        QCOMPARE(restored.recordsForPort("COM9"), (QVariantList{record, preset}));
        QCOMPARE(restored.recordsForPort("COM30"), QVariantList{preset});
        manager.resetToDefault();
    }

    void quickCommandTransferRoundTripsOnlySelectedEntries()
    {
        const QVariantMap text{
            {"uid", QStringLiteral("test-text")}, {"name", QStringLiteral("读取状态")},
            {"format", QStringLiteral("text")}, {"payload", QStringLiteral(" 状态\n ")},
            {"ending", QStringLiteral("CRLF")}, {"note", QStringLiteral("设备联调")}
        };
        const QVariantMap hex{
            {"uid", QStringLiteral("test-hex")}, {"name", QStringLiteral("设备版本")},
            {"format", QStringLiteral("hex")}, {"payload", QStringLiteral("00 A5 FF")},
            {"ending", QStringLiteral("NONE")}, {"note", QString()}
        };
        QVariantMap unselected = text;
        unselected["uid"] = QStringLiteral("unselected");
        SendConfig source;
        source.quickCommands = {text, unselected, hex};

        QJsonDocument document;
        const QStringList ids{QStringLiteral("test-hex"), QStringLiteral("test-text")};
        QVERIFY(source.exportQuickCommands(ids, document).isEmpty());
        QCOMPARE(document.object()["schema"].toString(), QStringLiteral("serial-console-quick-commands"));
        QCOMPARE(document.object()["version"].toInt(), 1);
        const auto commands = document.object()["commands"].toArray();
        QCOMPARE(commands.size(), 2);
        QCOMPARE(commands[0].toObject()["name"].toString(), text.value("name").toString());
        QCOMPARE(commands[0].toObject()["payload"].toString(), text.value("payload").toString());
        QVERIFY(!commands[0].toObject().contains("uid"));
        QCOMPARE(commands[1].toObject()["payload"].toString(), hex.value("payload").toString());

        SendConfig target;
        target.quickCommands = {text};
        QVERIFY(target.importQuickCommands(QJsonDocument::fromJson(document.toJson())).isEmpty());
        QCOMPARE(target.quickCommands.size(), 3);
        QCOMPARE(target.quickCommands.first().toMap(), text);
        QVariantMap importedText = target.quickCommands[1].toMap();
        QVariantMap importedHex = target.quickCommands[2].toMap();
        const QString textId = importedText.take("uid").toString();
        const QString hexId = importedHex.take("uid").toString();
        QVERIFY(!textId.isEmpty() && !hexId.isEmpty() && textId != hexId);
        QVERIFY(textId != text.value("uid").toString());
        QVERIFY(hexId != hex.value("uid").toString());
        QVariantMap expectedText = text;
        QVariantMap expectedHex = hex;
        expectedText.remove("uid");
        expectedHex.remove("uid");
        QCOMPARE(importedText, expectedText);
        QCOMPARE(importedHex, expectedHex);
    }

    void invalidQuickCommandFileDoesNotPartiallyAppend()
    {
        const QJsonObject valid{
            {"name", QStringLiteral("测试")}, {"format", QStringLiteral("text")},
            {"payload", QStringLiteral("status")}, {"ending", QStringLiteral("LF")}
        };
        QJsonObject invalid = valid;
        invalid["format"] = QStringLiteral("hex");
        invalid["payload"] = QStringLiteral("ABC");
        invalid["ending"] = QStringLiteral("NONE");

        SendConfig state;
        const QJsonObject document{
            {"schema", QStringLiteral("serial-console-quick-commands")}, {"version", 1},
            {"commands", QJsonArray{valid, invalid}}
        };
        QVERIFY(!state.importQuickCommands(QJsonDocument(document)).isEmpty());
        QVERIFY(state.quickCommands.isEmpty());

        QJsonObject newer = document;
        newer["version"] = 2;
        QVERIFY(!state.importQuickCommands(QJsonDocument(newer)).isEmpty());
        QJsonObject invalidType = valid;
        invalidType["payload"] = true;
        newer["version"] = 1;
        newer["commands"] = QJsonArray{invalidType};
        QVERIFY(!state.importQuickCommands(QJsonDocument(newer)).isEmpty());
        QVERIFY(state.quickCommands.isEmpty());
        QJsonDocument unused;
        QVERIFY(!state.exportQuickCommands({}, unused).isEmpty());
        QVERIFY(!state.exportQuickCommands({QStringLiteral("missing")}, unused).isEmpty());
        QVERIFY(unused.isNull());
    }

    void textSendPayloadPreservesSelectedEnding()
    {
        const QString text = QStringLiteral(" 发送 ");
        QCOMPARE(SerialEngine::textPayload(text, "NONE"), text.toUtf8());
        QCOMPARE(SerialEngine::textPayload(text, "LF"), text.toUtf8() + '\n');
        QCOMPARE(SerialEngine::textPayload(text, "CR"), text.toUtf8() + '\r');
        QCOMPARE(SerialEngine::textPayload(text, "CRLF"), text.toUtf8() + "\r\n");
        QCOMPARE(SerialEngine::textPayload(text, "unknown"), text.toUtf8() + "\r\n");

        SerialTabPage disconnected;
        QSignalSpy sent(&disconnected, &SerialTabPage::commandSent);
        QCOMPARE(disconnected.sendText(text, "NONE"), 0);
        QCOMPARE(disconnected.sendHex("00 FE"), 0);
        QCOMPARE(sent.count(), 0);
    }

    void displaySettingsSurviveReload()
    {
        QTemporaryDir directory(QDir::current().filePath("serial-console-settings-XXXXXX"));
        QVERIFY2(directory.isValid(), qPrintable(directory.errorString()));
        const auto path = directory.filePath("settings.json");
        auto& manager = ConfigManager::instance();
        manager.resetToDefault();
        auto& display = manager.config().display;
        display.theme = "light";
        display.fontSize = 36;
        display.timestampColor="#abc123";
        display.rates={"512000","1000000"};
        display.logFontColor = "#37b9ad";
        display.bufferSize = 750;
        display.maxSerialTabs = 8;
        SavedPort first;
        first.port = "COM9";
        first.showTimestamp = false;
        first.receiveMode=3;
        first.flowcontrol=QSerialPort::HardwareControl;
        SavedPort second;
        second.port = "COM30";
        manager.config().savedPorts = {first, second};
        display.autoScroll = false;
        display.autoCheckUpdate = false;
        display.exportFormat = "text";
        QVERIFY(manager.save(path));
        manager.resetToDefault();
        QVERIFY(manager.load(path));

        const auto& restored = manager.config().display;
        QCOMPARE(restored.theme, QStringLiteral("light"));
        QCOMPARE(restored.fontSize, 36);
        QCOMPARE(restored.timestampColor,QString("#abc123"));
        QCOMPARE(restored.rates.size(),2);
        QCOMPARE(restored.logFontColor, QStringLiteral("#37b9ad"));
        QCOMPARE(restored.bufferSize, 750);
        QCOMPARE(restored.maxSerialTabs, 8);
        QCOMPARE(manager.config().savedPorts.size(), 2);
        QVERIFY(!manager.config().savedPorts[0].showTimestamp);
        QCOMPARE(manager.config().savedPorts[0].receiveMode,3);
        QCOMPARE(manager.config().savedPorts[0].flowcontrol,QSerialPort::HardwareControl);
        QVERIFY(manager.config().savedPorts[1].showTimestamp);
        QVERIFY(!restored.autoScroll);
        QVERIFY(!restored.autoCheckUpdate);
        QCOMPARE(restored.exportFormat, QStringLiteral("text"));
        manager.resetToDefault();
    }

    void serialWorkspaceSettingsAcceptLegacyConfig()
    {
        QTemporaryDir directory(QDir::current().filePath("serial-console-workspace-XXXXXX"));
        QVERIFY2(directory.isValid(), qPrintable(directory.errorString()));
        QFile file(directory.filePath("legacy.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(R"({"display":{},"saved_ports":[{"port":"COM9"}]})") > 0);
        file.close();

        auto& manager = ConfigManager::instance();
        QVERIFY(manager.load(file.fileName()));
        QCOMPARE(manager.config().display.maxSerialTabs, 4);
        QCOMPARE(manager.config().savedPorts.size(), 1);
        QVERIFY(manager.config().savedPorts.front().showTimestamp);

        manager.config().display.maxSerialTabs = 99;
        QVERIFY(manager.save());
        QVERIFY(manager.load(file.fileName()));
        QCOMPARE(manager.config().display.maxSerialTabs, 8);

        manager.config().display.maxSerialTabs = 0;
        QVERIFY(manager.save());
        QVERIFY(manager.load(file.fileName()));
        QCOMPARE(manager.config().display.maxSerialTabs, 1);
        manager.resetToDefault();
    }

    void savedLogLimitsApplyToOpenSessions()
    {
        SerialTabPage page;
        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Text));
        QByteArray data;
        for (int i = 0; i < 150; ++i)
            data += "line " + QByteArray::number(i) + "\r\n";
        receive(page, data);
        QTRY_COMPARE_WITH_TIMEOUT(page.logModel_.rowCount(), 150, 500);

        page.applyLogSettings(100, false);
        QVERIFY(!page.autoScroll());
        QCOMPARE(page.bufferSize(), 100);
        QCOMPARE(page.logModel_.rowCount(), 100);
        QVERIFY(page.logModel_.getText(0).endsWith(QStringLiteral("line 50")));
    }

    void rawModeDoesNotSplitEmbeddedNewline()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Hex));

        const QByteArray frame = QByteArray::fromHex("AA000AFF55");
        receive(page, frame.left(3));
        receive(page, frame.mid(3));

        QTRY_COMPARE_WITH_TIMEOUT(page.bufferSize(), 1, 250);
        const QJsonObject entry = page.getRecentLogs(1).first().toObject();
        QCOMPARE(entry["raw_hex"].toString(), QStringLiteral("AA 00 0A FF 55"));
        QCOMPARE(page.rxBytes(), qint64(frame.size()));
    }

    void noNewlineDataIsFlushedAfterIdle()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        receive(page, QByteArray("partial"));

        QCOMPARE(page.bufferSize(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(page.bufferSize(), 1, 250);
        const QJsonObject entry = page.getRecentLogs(1).first().toObject();
        QCOMPARE(entry["raw_hex"].toString(), QStringLiteral("70 61 72 74 69 61 6C"));
    }

    void pauseKeepsBufferingButStopsModelRefresh()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Hex));
        page.setPaused(true);
        receive(page, QByteArray::fromHex("010203"));

        QTRY_COMPARE_WITH_TIMEOUT(page.bufferSize(), 1, 250);
        QCOMPARE(page.rxBytes(), qint64(3));
        auto* model = qobject_cast<QAbstractItemModel*>(page.logModel());
        QVERIFY(model);
        QCOMPARE(model->rowCount(), 0);

        page.setPaused(false);
        QCOMPARE(model->rowCount(), 1);
    }

    void textModePreservesOriginalLineBytes()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Text));
        receive(page, QByteArray::fromHex("FF410D0A"));

        QTRY_COMPARE_WITH_TIMEOUT(page.bufferSize(), 1, 300);
        const QJsonObject entry = page.getRecentLogs(1).first().toObject();
        QCOMPARE(entry["raw_hex"].toString(), QStringLiteral("FF 41 0D 0A"));
        QCOMPARE(entry["text"].toString(), QStringLiteral("\\xFFA"));
        auto* model = qobject_cast<LogListModel*>(page.logModel());
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 1, 300);
        QVERIFY(model->getText(0).endsWith(QStringLiteral("\\xFFA")));
    }

    void mixedStartupBurstKeepsReadableLines()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        const QByteArray first("jump_to_code_addr\r\n");
        const QByteArray mixed = "Start U" + QByteArray::fromHex("F0F000F800F00000F8") +
                                 "DCDC 1@Circuit\r\n";
        const QByteArray last("Rst:0x20-LVD\r\n");
        const QByteArray burst = first + mixed + last;
        receive(page, burst.left(first.size() + 8));
        receive(page, burst.mid(first.size() + 8));

        QTRY_COMPARE_WITH_TIMEOUT(page.bufferSize(), 3, 300);
        const auto entries = page.getRecentLogs(3);
        QByteArray restored;
        for (const auto& entry : entries)
            restored += QByteArray::fromHex(entry.toObject()["raw_hex"].toString().toLatin1());
        QCOMPARE(restored, burst);
        auto* model = qobject_cast<LogListModel*>(page.logModel());
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 3, 300);
        const QString expected = QStringLiteral("Start U\\xF0\\xF0\\x00\\xF8\\x00\\xF0\\x00\\x00\\xF8DCDC 1@Circuit");
        QVERIFY(model->getText(0).endsWith(QStringLiteral("jump_to_code_addr")));
        QVERIFY(model->getText(1).endsWith(expected));
        QVERIFY(model->getText(2).endsWith(QStringLiteral("Rst:0x20-LVD")));
        QVERIFY(LogExporter::generateText(page.logBuffer_.getAll(), QStringLiteral("COM9")).contains(expected));

        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Hex));
        QVERIFY(model->getText(1).contains(QStringLiteral("55 F0 F0 00 F8")));
        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Text));
        QVERIFY(model->getText(1).endsWith(expected));
    }

    void escapedTextPreservesValidUtf8AndEscapesIncompleteBytes()
    {
        const QByteArray raw = QStringLiteral("启动🙂").toUtf8() + QByteArray::fromHex("7FC2A2F09F");
        QCOMPARE(LogParser::decodeEscapedText(raw), QStringLiteral("启动🙂\\x7F¢\\xF0\\x9F"));
    }

    void splitBootLogKeepsFirstTimestampAndRawBytes()
    {
        const auto gbk = QByteArray::fromHex("D5FDB3A3C6F4B6AF");
        const auto colon = QByteArray::fromHex("A3BA");
        const QByteArray stream = "Rst:0x2-Power/Pin\r\n\r\n" + QByteArray(64, '*') +
             "\r\nB62_Audio_SDK\r\n" + gbk + "\r\nAudioCore" + colon +
             "Effect service started\r\nMicVolume:12,12\r\n";
        for (const int offset : {12, 13}) {
            SerialTabPage p;
            p.setPortName("COM9");
            QSignalSpy raw(&p, &SerialTabPage::rawDataReceived);
            QSignalSpy entries(&p, &SerialTabPage::logEntryCreated);
            receive(p, stream.left(offset));
            QTRY_COMPARE_WITH_TIMEOUT(p.logModel_.rowCount(), 1, 300);
            QCOMPARE(p.logBuffer_.getAll().first().rawBytes, stream.left(offset));
            const auto firstTime = p.logBuffer_.getAll().first().timestamp;
            QTest::qWait(45);
            receive(p,stream.mid(offset,stream.size()-offset-3));
            QTRY_COMPARE_WITH_TIMEOUT(p.logModel_.rowCount(), 7, 350);
            receive(p,stream.right(3));
            QTRY_VERIFY(p.logModel_.getText(6).endsWith("MicVolume:12,12"));
            const auto rows = p.logBuffer_.getAll();
            QCOMPARE(rows.size(),7);
            QCOMPARE(rows.first().timestamp,firstTime);
            QVERIFY(p.logModel_.getText(0).endsWith("Rst:0x2-Power/Pin"));
            QVERIFY(p.logModel_.getText(4).endsWith(QStringLiteral("正常启动")));
            QVERIFY(p.logModel_.getText(5).endsWith(QStringLiteral("AudioCore：Effect service started")));
            QCOMPARE(p.logModel_.findMatches(QStringLiteral("正常启动"),false,false,false).size(),1);
            QVERIFY(LogExporter::generateText(rows,"COM9").contains(QStringLiteral("正常启动")));
            QCOMPARE(p.rxBytes(), stream.size());
            QByteArray buffered,received,broadcast;
            for (const auto& e : rows) buffered += e.rawBytes;
            for (const auto& e : raw) received += e.first().toByteArray();
            for (const auto& e : entries) broadcast += qvariant_cast<LogEntry>(e.first()).rawBytes;
            QCOMPARE(buffered,stream);
            QCOMPARE(received,stream);
            QCOMPARE(broadcast,stream);
            p.setReceiveDisplayMode(int(LogDisplayMode::Hex));
            QVERIFY(p.logModel_.getText(4).contains("D5 FD B3 A3 C6 F4 B6 AF 0D 0A"));
        }
    }

    void provisionalLineEndsAtProtocolOrDirectionChange()
    {
        SerialTabPage p;
        const auto frame = QByteArray::fromHex("4F52455011000A0000000000115A5AAAA1");
        receive(p,"prompt");
        QTRY_COMPARE(p.bufferSize(),1);
        receive(p,frame);
        QTRY_COMPARE(p.logModel_.rowCount(),2);
        QCOMPARE(p.logBuffer_.getAll()[1].rawBytes,frame);
        QVERIFY(p.logModel_.getText(1).contains("4F 52 45 50 11 00 0A"));
        receive(p,"second");
        QTRY_COMPARE(p.bufferSize(),3);
        p.appendTxEntry(frame);
        receive(p,"fresh\r\n");
        QTRY_COMPARE(p.logModel_.rowCount(),5);
        const auto rows = p.logBuffer_.getAll();
        QCOMPARE(rows[2].rawBytes,QByteArray("second"));
        QCOMPARE(rows[3].level,QString("TX"));
        QCOMPARE(rows[4].rawBytes,QByteArray("fresh\r\n"));
        p.clearLogs();
        p.setFilter("complete");
        receive(p,"comp");
        QTRY_COMPARE(p.bufferSize(),1);
        receive(p,"lete\r\n");
        QTRY_COMPARE(p.logModel_.rowCount(),1);
        QCOMPARE(p.bufferSize(),1);
        p.setFilter({});
        receive(p,"one");
        QTRY_COMPARE(p.logModel_.rowCount(),2);
        p.setPaused(true);
        receive(p,"two\r\n");
        QTRY_VERIFY(p.logBuffer_.getAll().last().text == "onetwo");
        QVERIFY(p.logModel_.getText(1).endsWith("one"));
        p.setPaused(false);
        QVERIFY(p.logModel_.getText(1).endsWith("onetwo"));
    }

    void multibyteContinuationDoesNotSwallowProtocol()
    {
        QList<QByteArray> lines{QStringLiteral("正常启动\r\n").toUtf8()};
#ifdef Q_OS_WIN
        lines.append(QByteArray::fromHex("D5FDB3A3C6F4B6AF0D0A"));
#endif
        for (const auto& line : lines) {
            SerialTabPage p;
            receive(p, "application boot\r\n" + line.left(line.size()-3));
            p.flushRawBurst();
            receive(p, line.right(3) + "ready\r\n");
            p.flushRawBurst();
            const auto rows = p.logBuffer_.getAll();
            QCOMPARE(rows.size(),3);
            QCOMPARE(rows[1].text,QStringLiteral("正常启动"));
            QCOMPARE(rows[1].rawBytes,line);
            QVERIFY(!LogParser::isTextContinuation(line.left(3), QByteArray::fromHex("4F52455011000A0000000000115A5AAAA1")));
        }
    }

    void legacyTextDoesNotClaimBinaryOrUtf8()
    {
        const auto mode = LogDisplayMode::Auto;
        const auto chinese = QStringLiteral("正常启动\r\n");
        const auto gbk = QByteArray::fromHex("D5FDB3A3C6F4B6AF0D0A");
        QVERIFY(!LogParser::displaysAsHex(chinese.toUtf8(),mode));
        QCOMPARE(LogParser::decodeEscapedText(chinese.toUtf8()),chinese);
#ifdef Q_OS_WIN
        QCOMPARE(LogParser::decodeEscapedText(gbk),chinese);
        QVERIFY(!LogParser::displaysAsHex(gbk,mode));
#endif
        QVERIFY(LogParser::displaysAsHex(gbk,LogDisplayMode::Hex));
        QVERIFY(LogParser::displaysAsHex(QByteArray::fromHex("AABBCCDD"),mode));
        QVERIFY(LogParser::displaysAsHex(QByteArray::fromHex("4F52455011000A0000000000115A5AAAA1"),mode));
    }

    void smartTextModeRendersBinaryAsCompactHex()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        const QByteArray frame = QByteArray::fromHex("4F524550160090000A005A5A4C39");
        receive(page, frame.left(6));
        receive(page, frame.mid(6));

        QTRY_COMPARE_WITH_TIMEOUT(page.bufferSize(), 1, 300);
        auto* model = qobject_cast<LogListModel*>(page.logModel());
        QVERIFY(model);
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 1, 300);
        const QString display = model->getText(0);
        QVERIFY(display.contains(QStringLiteral("RX")));
        QVERIFY(display.contains(QStringLiteral("4F 52 45 50 16 00 90")));
        QVERIFY(!display.contains(QChar::ReplacementCharacter));
        QVERIFY(!display.contains('|'));
    }

    void hexDisplayKeepsTimestampAndDirection()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        page.setReceiveDisplayMode(static_cast<int>(LogDisplayMode::Hex));
        receive(page, QByteArray::fromHex("01020304"));

        auto* model = qobject_cast<LogListModel*>(page.logModel());
        QVERIFY(model);
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 1, 300);
        const QString display = model->getText(0);
        QVERIFY(display.startsWith('['));
        QVERIFY(display.contains(QStringLiteral("] RX  01 02 03 04")));
        QVERIFY(!display.contains(QStringLiteral("00000000")));
    }

    void rangeCopyAndSearchUseDisplayedText()
    {
        LogListModel model;
        LogEntry first(QStringLiteral("10:00:00.000"), QStringLiteral("INFO"),
                       QStringLiteral("USB device ready"), QByteArray("USB device ready"),
                       QStringLiteral("COM9"));
        LogEntry second(QStringLiteral("10:00:00.010"), QStringLiteral("ERROR"),
                        QStringLiteral("USB timeout"), QByteArray("USB timeout"),
                        QStringLiteral("COM9"));
        model.appendBatch({first, second});

        const QVariantList matches = model.findMatches(QStringLiteral("USB"));
        QCOMPARE(matches.size(), 2);
        const QString copied = model.getRangeText(0, 15, 1, 18);
        QVERIFY(copied.contains(QStringLiteral("USB")));
        QVERIFY(copied.contains('\n'));
    }

    void timestampToggleKeepsBracketedTextAndSelectionOffsets()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        receive(page, QByteArray("ready\r\n"));

        auto* model = qobject_cast<LogListModel*>(page.logModel());
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 1, 300);
        const QModelIndex row = model->index(0, 0);
        const QString prefix = QStringLiteral("[%1] ")
            .arg(model->data(row, LogListModel::TimestampRole).toString());
        QVERIFY(model->getText(0).startsWith(prefix));
        QVERIFY(model->data(row, LogListModel::HtmlDisplayRole).toString().contains(prefix));
        const int offset = model->findMatches(QStringLiteral("ready")).first().toMap()["start"].toInt();
        QVERIFY(offset >= prefix.size());

        page.setShowTimestamp(false);
        const auto match = model->findMatches(QStringLiteral("ready")).first().toMap();
        QCOMPARE(offset - match["start"].toInt(), prefix.size());
        QVERIFY(!model->data(row, LogListModel::PlainDisplayRole).toString().contains(prefix));
    }

    void lightThemeUsesHighContrastContentAndDistinctTimestamp()
    {
        LogListModel model;
        model.setDarkTheme(false);
        LogEntry entry(QStringLiteral("15:31:51.957"), QStringLiteral("RX"),
                       QStringLiteral("device ready"), QByteArray("device ready"),
                       QStringLiteral("COM9"));
        model.appendBatch({entry});

        const QModelIndex first = model.index(0, 0);
        QCOMPARE(model.data(first, LogListModel::ColorRole).toString(),
                 QStringLiteral("#0550AE"));
        const QString html = model.data(first, LogListModel::HtmlDisplayRole).toString();
        QVERIFY(html.contains(QStringLiteral("color:#4B5563")));
        QVERIFY(html.contains(QStringLiteral("color:#0550AE")));
    }

    void customLogFontColorPreservesTimestampAndHighlights()
    {
        LogListModel model;
        const LogEntry entry(QStringLiteral("15:31:51.957"), QStringLiteral("RX"),
                             QStringLiteral("device ready"), QByteArray("device ready"),
                             QStringLiteral("COM9"));
        model.appendBatch({entry});
        const QModelIndex first = model.index(0, 0);
        const auto role = [&] { return model.data(first, LogListModel::HtmlDisplayRole).toString(); };
        const QString originalColor = model.data(first, LogListModel::ColorRole).toString();
        model.setHighlightRules(QVariantList{QVariantMap{
            {"pattern", QStringLiteral("ready")}, {"color", QStringLiteral("#F3C783")}
        }});

        model.setLogFontColor(QStringLiteral("#A9E3BF"));
        QVERIFY(role().contains(QStringLiteral("color:#99ADC3;\">[15:31:51.957] ")));
        QVERIFY(role().contains(QStringLiteral("color:#a9e3bf;\">device ")));
        QVERIFY(role().contains(QStringLiteral("color:#F3C783;\">ready")));
        QCOMPARE(model.getText(0), QStringLiteral("[15:31:51.957] device ready"));

        model.setDarkTheme(false);
        QVERIFY(role().contains(QStringLiteral("color:#4B5563;\">[15:31:51.957] ")));
        QVERIFY(role().contains(QStringLiteral("color:#a9e3bf;\">device ")));
        model.setDarkTheme(true);
        model.setLogFontColor(QString());
        QCOMPARE(model.data(first, LogListModel::ColorRole).toString(), originalColor);
    }

    void binaryTxUsesTheUnifiedLogPath()
    {
        SerialTabPage page;
        page.setPortName(QStringLiteral("COM9"));
        page.appendTxEntry(QByteArray::fromHex("AA000AFF55"));

        QCOMPARE(page.bufferSize(), 1);
        const QJsonObject entry = page.getRecentLogs(1).first().toObject();
        QCOMPARE(entry["level"].toString(), QStringLiteral("TX"));
        QCOMPARE(entry["raw_hex"].toString(), QStringLiteral("AA 00 0A FF 55"));
        QCOMPARE(entry["port"].toString(), QStringLiteral("COM9"));
    }
};

QTEST_GUILESS_MAIN(SerialLogTests)
#include "serial_log_tests.moc"
