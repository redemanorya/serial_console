#include "online_update.h"
#include "release_update.h"
#include "update_checker.h"
#ifdef Q_OS_WIN
#include "integrity_check.h"
#include <QDragEnterEvent>
#include <QMimeData>
#endif
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtTest>

namespace {
const QString zip = "-Windows-x64.zip";
const QString setup = "-Windows-x64-Setup.exe";
const QString repo = "owner/project";
const QString manifestUrl = "https://github.com/owner/project/releases/latest/download/latest.json";
const QString apiUrl = "https://api.github.com/repos/owner/project/releases?per_page=30";

QJsonObject manifest(QString tag = "v2.0.3")
{
    auto package = [&](const QString& suffix) {
        return QJsonObject{{"name", "SerialDebugPlatform-" + tag + suffix}, {"size", 12345},
                           {"sha256", QString(64, 'a')}};
    };
    return {{"schema", 1}, {"version", tag}, {"notes", "更新说明"},
            {"generatedAt", "2026-12-28T03:00:00Z"},
            {"packages", QJsonObject{{"portable", package(zip)}, {"installer", package(setup)}}}};
}

const QByteArray releases = R"([{"tag_name":"v2.0.3","body":"fallback",
    "assets":[{"name":"SerialDebugPlatform-v2.0.3-Windows-x64.zip","state":"uploaded"}]}])";

struct Response {
    int status;
    QByteArray body;
    QMap<QByteArray, QByteArray> headers = {};
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
};

class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest& req, const Response& r, QObject* parent)
        : QNetworkReply(parent), data(r.body)
    {
        setRequest(req);
        setUrl(req.url());
        setOperation(QNetworkAccessManager::GetOperation);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, r.status);
        for (auto it = r.headers.begin(); it != r.headers.end(); ++it)
            setRawHeader(it.key(), it.value());
        if (r.error != NoError) setError(r.error, "raw Qt error");
        open(QIODevice::ReadOnly);
        QTimer::singleShot(0, this, [this] {
            if (isFinished()) return;
            emit readyRead();
            if (!isFinished()) { setFinished(true); emit finished(); }
        });
    }
    void abort() override {
        if (isFinished()) return;
        setError(OperationCanceledError, "aborted");
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override { return data.size() + QIODevice::bytesAvailable(); }
    qint64 readData(char* buffer, qint64 maximum) override {
        if (data.isEmpty()) return -1;
        const auto n = qMin(maximum, qint64(data.size()));
        memcpy(buffer, data.constData(), n);
        data.remove(0, n);
        return n;
    }
    QByteArray data;
};

class Network final : public QNetworkAccessManager {
public:
    QList<Response> responses;
    QStringList urls;
    QNetworkReply* createRequest(Operation, const QNetworkRequest& req, QIODevice*) override {
        urls.append(req.url().toString());
        return new Reply(req, responses.isEmpty() ? Response{500, {}} : responses.takeFirst(), this);
    }
};

struct Fixture {
    QTemporaryDir directory;
    QSettings settings{directory.filePath("cache.ini"), QSettings::IniFormat};
    Network network;
    UpdateChecker checker{network, settings, repo, "v2.0.2", zip};
    QSignalSpy done{&checker, &UpdateChecker::finished};
    QJsonObject result() { return done.last().first().toJsonObject(); }
};
}

class UpdateTests : public QObject {
    Q_OBJECT
    Q_PROPERTY(OnlineUpdate* updater READ updater CONSTANT)
    Q_PROPERTY(bool updateCheckInProgress READ checking CONSTANT)
    OnlineUpdate uiUpdater;
public:
    OnlineUpdate* updater() { return &uiUpdater; }
    bool checking() const { return false; }
    Q_INVOKABLE QString currentVersion() const { return "v2.0.2"; }

private slots:
    void initTestCase() { QQuickStyle::setStyle("Fusion"); }

    void manifestSelection()
    {
        for (const auto& suffix : {zip, setup}) {
            const auto result = ReleaseUpdate::fromManifest(manifest(), "v2.0.2", repo, suffix);
            QVERIFY(result["hasUpdate"].toBool());
            QCOMPARE(result["packageName"].toString(), "SerialDebugPlatform-v2.0.3" + suffix);
            QCOMPARE(result["releaseNotes"].toString(), QString("更新说明"));
            QCOMPARE(result["sha256"].toString(), QString(64, 'a'));
            QCOMPARE(result["size"].toInteger(), 12345);
        }
        for (auto tag : {"v2.0.3-rc1", "v2", "v2.0.3/../file", "9.0.0"})
            QVERIFY(ReleaseUpdate::fromManifest(manifest(tag), "v2.0.2", repo, zip)["error"].toBool());
        const auto bytes = QJsonDocument(manifest()).toJson();
        for (const auto& bad : {QByteArray(bytes).replace("SerialDebugPlatform-", "../"),
                                 QByteArray(bytes).replace("12345", "-2"),
                                 QByteArray(bytes).replace(QByteArray(64, 'a'), "invalid")})
            QVERIFY(ReleaseUpdate::fromManifest(QJsonDocument::fromJson(bad).object(),
                                                "v2.0.2", repo, zip)["error"].toBool());
        QVERIFY(ReleaseUpdate::trustedDownload(QUrl("https://release-assets.githubusercontent.com/a")));
        for (auto url : {"http://github.com/a", "https://github.com.bad.test/a", "https://github.com:8443",
                         "https://evil@github.com/a", "file:///foo"})
            QVERIFY(!ReleaseUpdate::trustedDownload(QUrl(url)));
    }

    void primaryNoFallback()
    {
        for (auto tag : {"v2.0.1", "v2.0.2", "v2.0.3"}) {
            Fixture f;
            f.network.responses = {{200, QJsonDocument(manifest(tag)).toJson()}};
            f.checker.check(true);
            QTRY_COMPARE(f.done.size(), 1);
            QVERIFY(!f.result()["error"].toBool());
            QCOMPARE(f.result()["hasUpdate"].toBool(), QString(tag) == "v2.0.3");
            QCOMPARE(f.result()["source"].toString(), QString("latest.json"));
            f.checker.check(false); // delayed startup timer
            QCOMPARE(f.network.urls, QStringList{manifestUrl});
        }
    }

    void fallbackOnce()
    {
        const QList<Response> failures{
            {404, "missing"}, {200, "<html>"}, {200, "{}"}, {200, QByteArray(262145, 'x')},
            {0, {}, {}, QNetworkReply::TimeoutError}, {0, {}, {}, QNetworkReply::HostNotFoundError}
        };
        for (const auto& failure : failures) {
            Fixture f;
            f.network.responses = {failure, {200, releases}};
            f.checker.check(false);
            f.checker.check(true);
            QTRY_COMPARE(f.done.size(), 1);
            QCOMPARE(f.network.urls, (QStringList{manifestUrl, apiUrl}));
            QCOMPARE(f.result()["source"].toString(), QString("GitHub API"));
            QCOMPARE(f.result()["latestVersion"].toString(), QString("v2.0.3"));
            QVERIFY(f.result()["manual"].toBool());
            QVERIFY(!f.checker.running());
        }
    }

    void cancellation()
    {
        for (bool fallback : {false, true}) {
            Fixture f;
            f.network.responses = {{404, {}}, {200, releases}};
            f.checker.check(true);
            if (fallback) QCoreApplication::processEvents();
            f.checker.cancel();
            f.checker.check(false);
            QCoreApplication::processEvents();
            QCOMPARE(f.done.size(), 0);
            QCOMPARE(f.network.urls.size(), fallback ? 2 : 1);
            QVERIFY(!f.checker.running());
        }
    }

    void limitAndRecovery()
    {
        for (int status : {403, 429}) {
            Fixture f;
            const auto reset = QDateTime::currentSecsSinceEpoch() + 600;
            Response limited{status, {}};
            if (status == 403) {
                limited.headers = {{"X-RateLimit-Remaining", "0"}, {"X-RateLimit-Reset", QByteArray::number(reset)}};
            } else limited.headers = {{"Retry-After", "600"}};
            f.network.responses = {{404, {}}, limited, {404, {}}, {200, QJsonDocument(manifest()).toJson()}};
            f.checker.check(true);
            QTRY_COMPARE(f.done.size(), 1);
            const auto message = f.result()["errorMsg"].toString();
            QVERIFY(message.contains("404") && message.contains("限流") && message.contains("重试"));
            if (status == 403)
                QVERIFY(message.contains(QDateTime::fromSecsSinceEpoch(reset).toString("MM-dd HH:mm:ss")));
            f.checker.check(true);
            QTRY_COMPARE(f.done.size(), 2);
            QCOMPARE(f.network.urls.count(apiUrl), 1);
            QVERIFY(f.result()["error"].toBool());
            f.checker.check(true);
            QTRY_COMPARE(f.done.size(), 3);
            QCOMPARE(f.network.urls.count(manifestUrl), 3);
            QVERIFY(f.result()["hasUpdate"].toBool());
            QVERIFY(!f.result()["error"].toBool());
        }
    }

    void manualErrorsAndSilentStartup()
    {
        for (const auto& error : QList<Response>{{403, {}}, {200, "<html>"}, {200, "[{}]"},
                                                 {0, {}, {}, QNetworkReply::SslHandshakeFailedError}}) {
            Fixture f;
            f.network.responses = {{0, {}, {}, QNetworkReply::TimeoutError}, error};
            f.checker.check(false);
            QTRY_COMPARE(f.done.size(), 1);
            QVERIFY(f.result()["error"].toBool());
            const auto message = f.result()["errorMsg"].toString();
            QVERIFY(message.contains("超时") && !message.contains("限流") && !message.contains("raw Qt"));
            if (error.status == 403) QVERIFY(message.contains("访问被拒绝"));
            if (error.status == 0) QVERIFY(message.contains("证书"));
            OnlineUpdate updater;
            updater.offer(f.result());
            QVERIFY(updater.state().isEmpty());
            auto manual = f.result();
            manual["manual"] = true;
            updater.offer(manual);
            QCOMPARE(updater.state()["stage"].toString(), QString("error"));
            QCOMPARE(f.network.urls.size(), 2);
        }
    }

    void dailyCache()
    {
        Fixture f;
        f.network.responses = {{200, QJsonDocument(manifest()).toJson()}};
        f.checker.check(false);
        QTRY_COMPARE(f.done.size(), 1);
        f.settings.sync();
        QSettings restarted(f.settings.fileName(), QSettings::IniFormat);
        UpdateChecker next(f.network, restarted, repo, "v2.0.2", zip);
        QSignalSpy spy(&next, &UpdateChecker::finished);
        next.check(false);
        QCOMPARE(spy.size(), 1);
        QVERIFY(spy.last().first().toJsonObject()["cached"].toBool());
        QVERIFY(spy.last().first().toJsonObject()["hasUpdate"].toBool());
        QCOMPARE(f.network.urls.size(), 1);
        f.network.responses = {{200, QJsonDocument(manifest("v2.0.2")).toJson()}};
        next.check(true);
        QTRY_COMPARE(spy.size(), 2);
        QVERIFY(!spy.last().first().toJsonObject()["hasUpdate"].toBool());
        QCOMPARE(f.network.urls.size(), 2);
        UpdateChecker other(f.network, restarted, repo, "v2.0.2", setup);
        other.check(false);
        QCOMPARE(f.network.urls.size(), 3);
        other.cancel();
        for (const auto& key : restarted.allKeys()) {
            if (!key.endsWith("/success")) continue;
            auto value = QJsonDocument::fromJson(restarted.value(key).toByteArray()).object();
            value["checkedAt"] = QDateTime::currentSecsSinceEpoch() - 86400;
            restarted.setValue(key, QJsonDocument(value).toJson());
        }
        UpdateChecker expired(f.network, restarted, repo, "v2.0.2", zip);
        expired.check(false);
        QCOMPARE(f.network.urls.size(), 4);
        expired.cancel();
    }

    void aboutDialog()
    {
        QTest::failOnWarning(QRegularExpression("ReferenceError:|TypeError:|Binding loop|Unable to assign"));
        QQmlApplicationEngine engine;
        engine.addImportPath("qrc:/qml");
        engine.rootContext()->setContextProperty("appCore", this);
        engine.load(QUrl("qrc:/qml/AboutDialog.qml"));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(470, 430);
        window->show();
        QTRY_VERIFY(window->isExposed());
        auto* title = window->findChild<QQuickItem*>("updateTitle");
        auto* detail = window->findChild<QQuickItem*>("updateDetail");
        auto* action = window->findChild<QQuickItem*>("onlineUpdateAction");
        QVERIFY(title && detail && action);
        Fixture f;
        f.network.responses = {{404, {}}, {429, {}, {{"Retry-After", "120"}}}};
        f.checker.check(true);
        QTRY_COMPARE(f.done.size(), 1);
        uiUpdater.offer(f.result());
        QTRY_COMPARE(title->property("text").toString(), QString("检查更新失败"));
        QCOMPARE(action->property("text").toString(), QString("重新检查"));
        QVERIFY(detail->property("text").toString().contains("限流"));
        QTRY_VERIFY(detail->property("contentWidth").toReal() <= detail->width() + 1);
        QTRY_VERIFY(detail->mapToItem(action, QPointF(detail->width(), 0)).x() <= 1);
        QTRY_VERIFY(detail->mapToScene(QPointF(0, detail->height())).y() < window->height() - 40);
        if (qEnvironmentVariableIsSet("SERIAL_TEST_SCREENSHOTS")) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save("update-limit.png"));
        }
        uiUpdater.offer({{"checkedAt", QDateTime::currentSecsSinceEpoch()}, {"cached", true},
                         {"source", "latest.json"}, {"hasUpdate", false}});
        QTRY_VERIFY(detail->property("text").toString().contains("上次检查"));
        QVERIFY(detail->property("text").toString().contains("latest.json"));
    }

#ifdef Q_OS_WIN
    void packageProofs()
    {
        Network net;
        QTemporaryDir dir;
        IntegrityCheck check(net, dir.path(), currentVersion());
        check.checkPackage(QUrl("https://example.org/test.exe"));
        QCOMPARE(check.package()["state"].toString(), QString("failed"));
        check.checkPackage(QUrl::fromLocalFile(dir.filePath("random.exe")));
        QCOMPARE(check.package()["state"].toString(), QString("failed"));
        QVERIFY(net.urls.isEmpty());

        const QString name = "SerialDebugPlatform-v2.0.2" + zip;
        const QString file = dir.filePath(name);
        const QUrl url = QUrl::fromLocalFile(file);
        auto write = [](const QString& path, const QByteArray& data) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(data), data.size());
        };
        write(file, "example");
        const auto checksum = QByteArray(64, 'a') + " *" + name.toUtf8() + "\n";
        net.responses = {{200, checksum}, {404, {}}};
        check.checkPackage(url);
        QTRY_VERIFY(!check.busy());
        const QString origin = "https://github.com/owner/project/releases/download/v2.0.2/" + name;
        QCOMPARE(net.urls, (QStringList{origin + ".sha256", origin + ".sha256.sig"}));
        QCOMPARE(check.package()["state"].toString(), QString("unavailable"));
        QVERIFY(!QFileInfo::exists(file + ".sha256"));
        write(file + ".sha256", checksum);
        net.responses = {{200, QByteArray(384, 'x')}};
        check.checkPackage(url);
        QTRY_VERIFY(!check.busy());
        QCOMPARE(net.urls.size(), 3);
        QCOMPARE(net.urls.last(), origin + ".sha256.sig");
        QVERIFY(check.package()["message"].toString().contains("签名无效"));
        write(file + ".sha256.sig", QByteArray(384, 'y'));
        check.checkPackage(url);
        QTRY_VERIFY(!check.busy());
        QCOMPARE(net.urls.size(), 3);
        QCOMPARE(check.package()["state"].toString(), QString("failed"));
        check.checkPackage(url);
        check.cancel();
        QTRY_VERIFY(!check.busy());
        QCOMPARE(check.package()["state"].toString(), QString("cancelled"));
        check.checkSoftware(false);
        QTRY_VERIFY(!check.busy());
        QCOMPARE(check.software()["state"].toString(), QString("unavailable"));
        write(dir.filePath("integrity.json"), "{}");
        write(dir.filePath("integrity.json.sig"), QByteArray(384, 'x'));
        check.checkSoftware(true);
        QTRY_VERIFY(!check.busy());
        QVERIFY(check.software()["message"].toString().contains("签名无效"));
        QCOMPARE(net.urls.size(), 3);
    }

    void integrityPanel()
    {
        QTest::failOnWarning(QRegularExpression("ReferenceError:|TypeError:|Binding loop|Unable to assign|is not a type"));
        QTemporaryDir dir;
        Network net;
        const auto payload = qEnvironmentVariable("SERIAL_SIGNED_PAYLOAD", dir.path());
        IntegrityCheck check(net, payload, currentVersion());
        QQmlApplicationEngine engine;
        engine.addImportPath("qrc:/qml");
        engine.rootContext()->setContextProperty("appCore", this);
        engine.rootContext()->setContextProperty("integrityCheck", &check);
        engine.load(QUrl("qrc:/qml/AboutDialog.qml"));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        check.afterFirstFrame(window);
        window->show();
        QTRY_VERIFY(window->isExposed());
        QVERIFY(check.software().isEmpty());
        auto item = [&](const char* name) { return window->findChild<QQuickItem*>(name); };
        QVERIFY(!item("checkSoftware"));
        const auto click = [&](QQuickItem* button) {
            QVERIFY(button);
            QTest::mouseClick(window, Qt::LeftButton, {}, button->mapToScene(
                QPointF(button->width()/2, button->height()/2)).toPoint());
        };
        click(item("aboutIntegrity"));
        QTRY_VERIFY(item("checkSoftware") && item("choosePackage") && item("integrityDrop"));
        QTRY_VERIFY(!check.software().isEmpty() && !check.busy());
        const bool signedPayload = qEnvironmentVariableIsSet("SERIAL_SIGNED_PAYLOAD");
        QCOMPARE(check.software()["state"].toString(), signedPayload ? QString("passed") : QString("unavailable"));
        if (signedPayload) QVERIFY(check.software()["message"].toString().contains("5 个关键文件"));
        click(item("checkSoftware"));
        QTRY_VERIFY(!check.busy());
        if (signedPayload) {
            QVERIFY(check.software()["message"].toString().contains("全部"));
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(payload.chopped(9) + ".zip")});
            const QPoint point = item("integrityDrop")->mapToScene(QPointF(30, 20)).toPoint();
            QDragEnterEvent enter(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &enter);
            QVERIFY(enter.isAccepted());
            QDropEvent drop(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &drop);
            QVERIFY(drop.isAccepted());
            QTRY_VERIFY(!check.busy());
            QCOMPARE(check.package()["state"].toString(), QString("passed"));
        }
        for (bool narrow : {false, true}) {
            if (narrow) window->resize(470, 430);
            QTest::qWait(80);
            for (const auto& name : {"checkSoftware", "choosePackage", "softwareStatus", "packageStatus"}) {
                auto* element = item(name);
                QVERIFY(element && element->isVisible());
                QVERIFY(element->mapToScene(QPointF(element->width(), 0)).x() <= window->width());
                if (element->property("contentWidth").isValid())
                    QVERIFY(element->property("contentWidth").toReal() <= element->width() + 1);
            }
            if (qEnvironmentVariableIsSet("SERIAL_TEST_SCREENSHOTS"))
                QVERIFY(window->grabWindow().save(narrow ? "integrity-small.png" : "integrity.png"));
        }
        click(item("aboutNotes"));
        QTRY_VERIFY(!item("checkSoftware"));
        QVERIFY(net.urls.isEmpty());
    }

    // Optional integration pass uses locally built release artifacts, never a private key.
    void signedArtifacts()
    {
        const auto payload = qEnvironmentVariable("SERIAL_SIGNED_PAYLOAD");
        if (payload.isEmpty()) QSKIP("Run with SERIAL_SIGNED_PAYLOAD after packaging");
        Network net;
        const QString base = payload.chopped(9);
        IntegrityCheck check(net, payload, currentVersion());
        for (const auto& suffix : {zip, setup}) {
            const auto path = base + (suffix == zip ? ".zip" : "-Setup.exe");
            check.checkPackage(QUrl::fromLocalFile(path));
            QTRY_VERIFY_WITH_TIMEOUT(!check.busy(), 15000);
            QCOMPARE(check.package()["state"].toString(), QString("passed"));
        }
        QVERIFY(net.urls.isEmpty());
        const QString file = base + ".zip";
        QTemporaryDir dir;
        const auto copy = dir.filePath(QFileInfo(file).fileName());
        QVERIFY(QFile::copy(file, copy));
        auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto checksum = read(file + ".sha256");
        const auto sig = read(file + ".sha256.sig");
        net.responses = {{200, checksum}, {200, sig}};
        check.checkPackage(QUrl::fromLocalFile(copy));
        QTRY_VERIFY_WITH_TIMEOUT(!check.busy(), 15000);
        QCOMPARE(check.package()["state"].toString(), QString("passed"));
        QCOMPARE(net.urls.size(), 2);
        const auto append = [](const QString& path) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::Append));
            QCOMPARE(f.write("x"), 1);
        };
        append(copy);
        net.responses = {{200, checksum}, {200, sig}};
        check.checkPackage(QUrl::fromLocalFile(copy));
        QTRY_VERIFY_WITH_TIMEOUT(!check.busy(), 15000);
        QVERIFY(check.package()["message"].toString().contains("SHA-256 与签名记录不符"));

        QVERIFY(QDir(dir.path()).mkdir("platforms"));
        for (const QString name : {"serial-monitor.exe", "serial-monitor-cli.exe", "serial-update.exe",
                                   "qt.conf", "platforms/qwindows.dll", "integrity.json", "integrity.json.sig"})
            QVERIFY(QFile::copy(QDir(payload).filePath(name), dir.filePath(name)));
        IntegrityCheck subset(net, dir.path(), currentVersion());
        subset.checkSoftware(false);
        QTRY_VERIFY(!subset.busy());
        QCOMPARE(subset.software()["state"].toString(), QString("passed"));
        subset.checkSoftware(true);
        QTRY_VERIFY(!subset.busy());
        QCOMPARE(subset.software()["state"].toString(), QString("failed"));
        append(dir.filePath("qt.conf"));
        subset.checkSoftware(false);
        QTRY_VERIFY(!subset.busy());
        QVERIFY(subset.software()["message"].toString().contains("qt.conf"));
        append(dir.filePath("integrity.json"));
        subset.checkSoftware(false);
        QTRY_VERIFY(!subset.busy());
        QVERIFY(subset.software()["message"].toString().contains("签名无效"));
    }

    void generatedManifest()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto write = [&](QString name, QByteArray data) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(data), data.size());
        };
        auto generate = [&](bool portableOnly) {
            QProcess ps;
            QStringList args{"-NoProfile", "-NonInteractive", "-File", GENERATOR_SCRIPT,
                             "-Version", "2.0.2", "-Directory", dir.path()};
            if (portableOnly) args << "-PortableOnly";
            ps.setProcessChannelMode(QProcess::MergedChannels);
            ps.start("powershell.exe", args);
            if (!ps.waitForFinished() || ps.exitStatus() != QProcess::NormalExit) return -1;
            if (ps.exitCode()) qInfo() << ps.readAll();
            return ps.exitCode();
        };
        const QString base = "SerialDebugPlatform-v2.0.2";
        for (const auto& suffix : {zip, setup}) {
            const auto name = base + suffix;
            write(name, name.toUtf8());
            const auto hash = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex();
            write(name + ".sha256", hash + (suffix == zip ? "  " : " *") + name.toUtf8());
        }
        for (bool portableOnly : {true, false}) {
            QCOMPARE(generate(portableOnly), 0);
            QFile file(dir.filePath("latest.json"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto data = QJsonDocument::fromJson(file.readAll()).object();
            QCOMPARE(data["version"].toString(), QString("v2.0.2"));
            QVERIFY(data["notes"].toString().contains("在线更新"));
            QCOMPARE(data["packages"].toObject().size(), portableOnly ? 1 : 2);
            for (const auto& suffix : {zip, setup}) {
                auto parsed = ReleaseUpdate::fromManifest(data, "v2.0.1", repo, suffix);
                QCOMPARE(parsed["hasUpdate"].toBool(), suffix == zip || !portableOnly);
            }
        }
        write(base + zip, "changed");
        QVERIFY(generate(false) > 0);
    }
#endif
};

QTEST_MAIN(UpdateTests)
#include "update_tests.moc"
