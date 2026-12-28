#include "serial_tab_page.h"
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtTest>

namespace {
QQuickItem* visibleItem(QQuickItem* root, const QString& name)
{
    if (!root->isVisible()) return nullptr;
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems())
        if (auto* item = visibleItem(child, name)) return item;
    return nullptr;
}
}

class BluetoothUiTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QQuickStyle::setStyle("Fusion"); }

    void warningAndSelection_data()
    {
        QTest::addColumn<QByteArray>("input");
        QTest::addColumn<int>("target");
        QTest::addColumn<QString>("warningText");
        QTest::addColumn<QString>("hintText");
        QTest::newRow("dec") << QByteArray("<CT-I>0 LMRX:fe 1f 00\n<CT-I> DEC\n<CT-I>0 LMTX:20 15\n")
                             << 2 << QString("21") << QString("降功率");
        QTest::newRow("inc") << QByteArray("<CT-I>0 LMRX:fe 1f 01\n<CT-I> INC\n<CT-I>0 LMTX:20 15\n")
                             << 2 << QString("21") << QString("升功率");
        QTest::newRow("mixed") << QByteArray("<CT-I>0 LMRX:78 [general] [INF] interrupted\n"
                                             "[general] [INF] debug\nfc 80 56 00 01 03 00 00 00 00 00 00 e0 ff 7f\n")
                               << 0 << QString("日志混入") << QString("候选拼接");
        QTest::newRow("hci-cmd") << QByteArray("TX:01 03 14 <CT-I> 0lad9\n02 00 08 \n"
                                               "RX:04 0e 07 01 03 14 00 00 08 f3\n")
                                 << 0 << QString("日志混入") << QString("0x0800 一致");
        QTest::newRow("hci-evt") << QByteArray("RX:04 0e 07 01 [general] [INF] log\n"
                                               "03 14 00 00 08 f3\nend\n")
                                 << 0 << QString("日志混入") << QString("04 0E 07 01 03 14 00 00 08 F3");
        QTest::newRow("hci-acl") << QByteArray("TX:02 00 28 06 00 <CT-I> log\n"
                                               "02 00 40 00 aa bb\nend\n")
                                 << 0 << QString("日志混入") << QString("02 00 28 06 00 02 00 40 00 AA BB");
    }

    void warningAndSelection()
    {
        QFETCH(QByteArray, input);
        QFETCH(int, target);
        QFETCH(QString, warningText);
        QFETCH(QString, hintText);
        QTest::failOnWarning(QRegularExpression("ReferenceError:|TypeError:|Binding loop|Unable to assign"));
        SerialTabPage page;
        page.setPortName("Replay");
        QQmlApplicationEngine engine;
        engine.addImportPath("qrc:/qml");
        engine.rootContext()->setContextProperty("replayPage", &page);
        engine.loadData(R"(
            import QtQuick
            import QtQuick.Controls
            import EmberDesign 1.0
            ApplicationWindow {
                width: 720; height: 840; visible: true
                function light() { DesignSystem.setTheme(1) }
                SerialTab { objectName: "tab"; tabPage: replayPage }
            }
        )", QUrl("qrc:/qml/BluetoothTest.qml"));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        auto item = [&](const QString& name) { return visibleItem(window->contentItem(), name); };
        auto* tab = item("tab");
        QVERIFY(tab);
        auto* model = static_cast<LogListModel*>(page.logModel());
        model->setTraceEnabled(true);
        QVERIFY(QMetaObject::invokeMethod(&page, "onDataReceived", Qt::DirectConnection,
                Q_ARG(QByteArray, input), Q_ARG(QString, page.portName())));
        QTRY_COMPARE(model->rowCount(), 3);
        QTRY_VERIFY(model->data(model->index(target), LogListModel::TraceRole).toMap().contains("context_hint"));
        model->toggleTraceRow(target);
        QTRY_VERIFY(item("btFrameWarnings") && item("btFrameHint"));
        for (bool light : {false, true}) {
            if (light) {
                QVERIFY(QMetaObject::invokeMethod(window, "light"));
                window->resize(370, 920);
                page.setZoom(21);
            }
            QVERIFY(QTest::qWaitForWindowExposed(window));
            QTRY_VERIFY(item("btFrameWarnings") && item("btFrameHint"));
            auto* warning = item("btFrameWarnings");
            auto* hint = item("btFrameHint");
            QCOMPARE(warning->property("color").value<QColor>(),
                     QColor(light ? "#814C0F" : "#F4CB8E"));
            QVERIFY(warning->property("text").toString().contains(warningText));
            QVERIFY(hint->property("text").toString().contains(hintText));
            auto* panel = warning;
            while (panel && panel->objectName() != "bluetoothAnnotation") panel = panel->parentItem();
            QVERIFY(panel);
            auto* title = visibleItem(panel, "btFrameTitle");
            QVERIFY(title && title->property("text").toString().contains(target ? "参数异常" : "疑似日志混入"));
            QTRY_VERIFY(panel->height() > 0 && hint->height() > 0);
            if (qEnvironmentVariableIsSet("SERIAL_TEST_SCREENSHOTS")) {
                QTest::qWait(100);
                const auto name = QString("lmp-%1-%2.png").arg(QTest::currentDataTag(), light ? "light" : "dark");
                QVERIFY(window->grabWindow().save(name));
            }
            for (auto* text : {title, warning, hint}) {
                QTRY_VERIFY(text->property("contentWidth").toReal() <= text->width() + 1);
                QTRY_VERIFY(text->mapToItem(panel, QPointF(0, text->height())).y() <= panel->height());
            }
            QTRY_VERIFY(warning->mapToItem(hint, QPointF(0, warning->height())).y() <= 0);
        }
        model->setTraceEnabled(false);
        QTRY_VERIFY(!item("btFrameWarnings"));
        QVERIFY(QMetaObject::invokeMethod(tab, "selectAllLogs"));
        QVERIFY(QMetaObject::invokeMethod(tab, "analyzeSelected"));
        QTRY_VERIFY(item("btFrameWarnings") && item("btFrameHint"));
        QVERIFY(item("btFrameHint")->property("text").toString().contains(hintText));
        QCOMPARE(page.txBytes(), 0);
    }
};

QTEST_MAIN(BluetoothUiTests)
#include "bluetooth_ui_tests.moc"
