#include <QTest>
#include <QRegularExpression>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>

class WizardCore : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList availableSerialPorts READ ports CONSTANT)
    Q_PROPERTY(QStringList rates READ rates CONSTANT)
public:
    QStringList ports() const { return {"COM5", "COM9"}; }
    QStringList rates() const { return {"115200", "921600"}; }
    QList<QVariantMap> requests;
    QVariantMap params;
    Q_INVOKABLE void refreshSerialPorts() {}
    Q_INVOKABLE QVariantMap connParams() const { return params; }
    Q_INVOKABLE int indexOfTabPage(QObject *page) const { return page == this ? 0 : -1; }
    Q_INVOKABLE QString reconfigureTab(int index, const QVariantMap &values) {
        if (index != 0) return "Invalid tab";
        requests.append(values);
        params = values;
        return {};
    }
    Q_INVOKABLE bool saveRates(const QStringList &values) { return values == rates(); }
    Q_INVOKABLE void confirmConnection(const QVariantMap &params) { requests.append(params); }
};

static QQuickItem *control(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name && parent->isVisible()) return parent;
    for (auto *child : parent->childItems())
        if (auto *match = control(child, name)) return match;
    return nullptr;
}

class ConnectionWizardTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QQuickStyle::setStyle("Fusion"); }

    void reconfigureSerial()
    {
        QTest::failOnWarning(QRegularExpression("ReferenceError:|TypeError:|Binding loop"));
        WizardCore core;
        core.params = {{"port", "COM5"}, {"baud", 115200}, {"data_bits", 8},
                       {"parity", 0}, {"stop_bits", 1}, {"flow_control", 0}};
        QQmlApplicationEngine engine;
        engine.addImportPath("qrc:/qml");
        engine.rootContext()->setContextProperty("appCore", &core);
        engine.loadData(R"(
            import QtQuick
            import QtQuick.Controls
            ApplicationWindow {
                width: 900; height: 680; visible: true
                ReconfigureDialog { parent: Overlay.overlay; page: appCore }
            }
        )", QUrl("qrc:/qml/ReconfigureTest.qml"));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        auto *dialog = window->findChild<QObject *>("serialReconfigure");
        QVERIFY(dialog);
        auto field = [&](QString suffix) {
            return control(window->contentItem(), "serialReconfigure" + suffix);
        };
        auto click = [&](QQuickItem *item) {
            QVERIFY(item);
            const auto pos = item->mapToScene({item->width()/2, item->height()/2});
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pos.toPoint());
        };
        auto open = [&] {
            QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
            QTRY_VERIFY(dialog->property("opened").toBool());
        };
        open();
        auto *baud = field("Baud");
        auto *bits = field("DataBits");
        auto *flow = field("Flow");
        auto *port = field("Port");
        auto *parity = field("Parity");
        auto *stop = field("StopBits");
        QVERIFY(baud && bits && flow && port && parity && stop);
        QTRY_VERIFY(baud->width() >= 120 && qAbs(baud->width()-bits->width()) < 2);
        QCOMPARE(baud->height(), bits->height());
        auto *scroll = field("Scroll");
        QVERIFY(scroll);
        QTRY_VERIFY(flow->mapToItem(scroll, {0,flow->height()}).y() <= scroll->height());
        QCOMPARE(baud->property("currentText").toString(), "115200");
        click(baud);
        auto *popup = baud->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(baud->property("rate").toString(), "921600");
        port->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(port->property("editText").toString(), "COM9");
        for (auto *box : {bits, parity, stop, flow}) {
            box->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Down);
            QCOMPARE(box->property("currentIndex").toInt(), 1);
        }
        click(field("Save"));
        QTRY_COMPARE(core.requests.size(), 1);
        const QVariantMap expected{{"port","COM9"},{"baud",921600},{"data_bits",7},
                                   {"parity",2},{"stop_bits",3},{"flow_control",1}};
        QCOMPARE(core.params, expected);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        open();
        QCOMPARE(baud->property("rate").toString(), "921600");
        for (auto *box : {bits, parity, stop, flow})
            QCOMPARE(box->property("currentIndex").toInt(), 1);

        // Open the custom rate popup and use Enter, then discard the outer form.
        baud->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_VERIFY(field("BaudInput"));
        field("BaudInput")->setProperty("text","512000");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(baud->property("rate").toString(), "512000");
        QTRY_VERIFY(!field("BaudInput"));
        click(field("Cancel"));
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(core.requests.size(), 1);
        open();
        QCOMPARE(baud->property("rate").toString(), "921600");
        click(baud);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(field("BaudList"));
        field("BaudList")->setProperty("currentIndex",0);
        click(field("BaudUse"));
        QTRY_COMPARE(baud->property("rate").toString(), "115200");
        QTRY_VERIFY(!field("BaudList"));
        click(field("Save"));
        QTRY_COMPARE(core.requests.size(), 2);
        QCOMPARE(core.params.value("baud").toInt(), 115200);
    }

    void submitAndReopen()
    {
        QTest::failOnWarning(QRegularExpression("ReferenceError:|TypeError:"));
        WizardCore core;
        QQmlApplicationEngine engine;
        engine.addImportPath("qrc:/qml");
        engine.rootContext()->setContextProperty("appCore", &core);
        engine.loadData(R"(
            import QtQuick
            import QtQuick.Controls
            ApplicationWindow {
                width: 900; height: 680; visible: true
                ConnectionWizard { parent: Overlay.overlay }
            }
        )", QUrl("qrc:/qml/WizardTest.qml"));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *wizard = window->findChild<QObject *>("connectionWizard");
        QVERIFY(wizard);
        QTRY_VERIFY(window->isExposed());

        // The form is loaded anew for each opening. Exercise the actual footer
        // button and capture its request without opening a device.
        for (int attempt = 0; attempt < 3; ++attempt) {
            QVERIFY(QMetaObject::invokeMethod(wizard, "openAt", Q_ARG(QVariant, 0)));
            QTRY_VERIFY(wizard->property("opened").toBool());
            auto *port = control(window->contentItem(), "wizardSerialPort");
            auto *baud = control(window->contentItem(), "wizardBaud");
            auto *flow = control(window->contentItem(), "wizardFlow");
            auto *create = control(window->contentItem(), "wizardCreate");
            QVERIFY(port && baud && flow && create);
            QVERIFY(!create->property("enabled").toBool());
            QCOMPARE(baud->property("rate").toString(), "115200");
            QCOMPARE(flow->property("currentIndex").toInt(), 0);
            port->forceActiveFocus();
            QTest::keyClick(window, Qt::Key_Down);
            QTRY_COMPARE(wizard->property("wizardSerialPort").toString(), "COM5");
            QTRY_VERIFY(create->property("enabled").toBool());

            const bool custom = attempt == 1;
            if (custom) {
                QTest::keyClick(window, Qt::Key_Down);
                QTRY_COMPARE(wizard->property("wizardSerialPort").toString(), "COM9");
                for (auto *invalid : {"", "0", "bad", "2147483648"}) {
                    QVERIFY(baud->setProperty("rate", invalid));
                    QVERIFY(!create->property("enabled").toBool());
                }
                QVERIFY(baud->setProperty("rate", "512000"));
                QVERIFY(flow->setProperty("currentIndex", 1));
                QVERIFY(create->property("enabled").toBool());
            }

            QTRY_VERIFY(create->width() > 0 && create->height() > 0);
            auto center = create->mapToScene({create->width()/2, create->height()/2});
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
            QTRY_COMPARE(core.requests.size(), attempt+1);
            const auto request = core.requests.last();
            QCOMPARE(request.value("type").toString(), "serial");
            QCOMPARE(request.value("port").toString(), custom ? "COM9" : "COM5");
            QCOMPARE(request.value("baud").toInt(), custom ? 512000 : 115200);
            QCOMPARE(request.value("data_bits").toInt(), 8);
            QCOMPARE(request.value("stop_bits").toInt(), 1);
            QCOMPARE(request.value("parity").toInt(), 0);
            QCOMPARE(request.value("flow_control").toInt(), custom ? 1 : 0);
            QTRY_VERIFY(!wizard->property("visible").toBool());
        }
        for (int page : {1, 2}) {
            QVERIFY(QMetaObject::invokeMethod(wizard, "openAt", Q_ARG(QVariant, page)));
            QTRY_VERIFY(wizard->property("opened").toBool());
            QCOMPARE(wizard->property("currentPage").toInt(), page);
            auto *create = control(window->contentItem(), "wizardCreate");
            QVERIFY(create);
            QCOMPARE(create->property("enabled").toBool(), page == 1);
            QVERIFY(QMetaObject::invokeMethod(wizard, "close"));
            QTRY_VERIFY(!wizard->property("visible").toBool());
        }
    }
};

QTEST_MAIN(ConnectionWizardTests)
#include "connection_wizard_tests.moc"
