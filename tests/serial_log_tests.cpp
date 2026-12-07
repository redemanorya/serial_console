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
        display.fontSize = 16;
        display.logFontColor = "#37b9ad";
        display.bufferSize = 750;
        display.maxSerialTabs = 8;
        SavedPort first;
        first.port = "COM9";
        first.showTimestamp = false;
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
        QCOMPARE(restored.fontSize, 16);
        QCOMPARE(restored.logFontColor, QStringLiteral("#37b9ad"));
        QCOMPARE(restored.bufferSize, 750);
        QCOMPARE(restored.maxSerialTabs, 8);
        QCOMPARE(manager.config().savedPorts.size(), 2);
        QVERIFY(!manager.config().savedPorts[0].showTimestamp);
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
        QCOMPARE(entry["text"].toString(), QStringLiteral("\\FFA"));
        auto* model = qobject_cast<LogListModel*>(page.logModel());
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 1, 300);
        QVERIFY(model->getText(0).endsWith(QStringLiteral("\\FFA")));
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
        const QString expected = QStringLiteral("Start U\\F0\\F0\\00\\F8\\00\\F0\\00\\00\\F8DCDC 1@Circuit");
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
        QCOMPARE(LogParser::decodeEscapedText(raw), QStringLiteral("启动🙂\\7F¢\\F0\\9F"));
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
