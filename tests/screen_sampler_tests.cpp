#include "screen_sampler.h"
#include <QGuiApplication>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QSignalSpy>
#include <QTest>
#include <atomic>

namespace {
QPoint cursor;
bool grabbed;
std::atomic<int> reads;
std::atomic<bool> onGuiThread;

ScreenSampler::Desktop desktop()
{
    return {
        [](QWindow *, bool on) { grabbed = on; return true; },
        []() -> std::optional<QPoint> { return cursor; },
        [](QPoint p) {
            if (QThread::currentThread() == qApp->thread()) onGuiThread = true;
            ++reads;
            if (p.y() == 1) QThread::msleep(180); // an intentionally slow display driver
            if (p.x() == 0) return QColor();
            return QColor(p.x() < 0 ? "#123456" : "#f40742");
        }
    };
}

QQuickItem *findItem(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name && parent->isVisible()) return parent;
    for (auto *child : parent->childItems())
        if (auto *match = findItem(child, name)) return match;
    return nullptr;
}
}

class ScreenSamplerTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QQuickStyle::setStyle("Fusion"); }

    void cleanup()
    {
        QVERIFY(!grabbed);
        QVERIFY(!onGuiThread);
        QVERIFY(!QGuiApplication::overrideCursor());
    }

    void delayedPreviewAndFinalClick()
    {
        QWindow window;
        window.show();
        ScreenSampler sampler(desktop(), nullptr);
        QSignalSpy commits(&sampler, &ScreenSampler::picked);
        QSignalSpy previews(&sampler, &ScreenSampler::preview);
        cursor = {3, 1};
        reads = 0;
        sampler.start(&window);
        QVERIFY(grabbed && sampler.tracking());
        QTRY_COMPARE(reads.load(), 1);
        for (int i = 0; i < 1000; ++i) {
            QMouseEvent move(QEvent::MouseMove, QPointF(i, 0), QPointF(i, 0),
                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &move);
        }
        cursor = {-120, 0};
        QTest::mouseClick(&window, Qt::LeftButton);
        QVERIFY(!grabbed && !sampler.tracking());
        QVERIFY(!QGuiApplication::overrideCursor());
        QTRY_COMPARE(commits.size(), 1);
        QCOMPARE(commits.first().first().value<QColor>(), QColor("#123456"));
        QCOMPARE(reads.load(), 2);
        QVERIFY(previews.empty());
        QVERIFY(!sampler.active());
    }

    void cancelAndRestart()
    {
        QWindow window;
        window.show();
        ScreenSampler sampler(desktop(), nullptr);
        QSignalSpy commits(&sampler, &ScreenSampler::picked);
        QSignalSpy errors(&sampler, &ScreenSampler::failed);
        cursor = {4, 1};
        reads = 0;
        sampler.start(&window);
        QTest::keyClick(&window, Qt::Key_Return);
        QTRY_COMPARE(reads.load(), 1);
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!sampler.active());
        cursor = {-10, 0};
        sampler.start(&window);
        QTest::keyClick(&window, Qt::Key_Return);
        QTRY_COMPARE(commits.size(), 1);
        QCOMPARE(commits.first().first().value<QColor>(), QColor("#123456"));
        sampler.start(&window);
        QTest::mouseClick(&window, Qt::RightButton);
        QVERIFY(!sampler.active());
        sampler.start(&window);
        QEvent deactivate(QEvent::WindowDeactivate);
        QCoreApplication::sendEvent(&window, &deactivate);
        QVERIFY(!sampler.active());
        cursor = {0, 0};
        sampler.start(&window);
        QTest::mouseClick(&window, Qt::LeftButton);
        QTRY_COMPARE(errors.size(), 1);
        QCOMPARE(commits.size(), 1);
        sampler.start(&window);
        window.hide();
        QVERIFY(!sampler.active());
    }

    void colorPickerInteraction()
    {
        QTest::failOnWarning(QRegularExpression("ReferenceError:|TypeError:|Cannot assign|Unable to assign"));
        ScreenSampler sampler(desktop(), nullptr);
        QQmlApplicationEngine engine;
        engine.addImportPath("qrc:/qml");
        engine.rootContext()->setContextProperty("testSampler", &sampler);
        engine.loadData(R"(
            import QtQuick
            import QtQuick.Controls
            ApplicationWindow {
                width: 800; height: 600; visible: true
                property color saved: '#80a0b0'
                SettingsColorPicker {
                    id: picker
                    sampler: testSampler
                    onAccepted: value => saved = value
                }
                Component.onCompleted: picker.choose(saved)
            }
        )", QUrl("qrc:/qml/ScreenSamplerTest.qml"));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        auto *dialog = window->findChild<QObject *>("settingsColorPicker");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto click = [&](const QString &name) {
            auto *button = findItem(window->contentItem(), name);
            QVERIFY(button);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              button->mapToScene({button->width()/2,button->height()/2}).toPoint());
        };
        cursor = {5, 0};
        click("screenPick");
        QTRY_VERIFY(sampler.tracking());
        QTRY_COMPARE(dialog->property("displayColor").value<QColor>(), QColor("#f40742"));
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!sampler.active());
        QVERIFY(dialog->property("visible").toBool());
        QCOMPARE(dialog->property("draft").value<QColor>(), QColor("#80a0b0"));
        click("screenPick");
        QTRY_VERIFY(sampler.tracking());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, {30,30});
        QTRY_VERIFY(!sampler.active());
        QCOMPARE(dialog->property("draft").value<QColor>(), QColor("#f40742"));
        QCOMPARE(window->property("saved").value<QColor>(), QColor("#80a0b0"));
        click("confirmColor");
        QTRY_COMPARE(window->property("saved").value<QColor>(), QColor("#f40742"));
    }
};

QTEST_MAIN(ScreenSamplerTests)
#include "screen_sampler_tests.moc"
