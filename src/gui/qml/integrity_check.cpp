#include "integrity_check.h"
#include "release_update.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTimer>
#include <QXmlStreamReader>
#include <QtConcurrent/QtConcurrentRun>
#include <windows.h>
#include <bcrypt.h>

namespace {
constexpr int maxProof = 4096;
constexpr qint64 maxPackage = 512 * 1024 * 1024;
const QStringList critical{"serial-monitor.exe", "serial-monitor-cli.exe", "serial-update.exe",
                           "qt.conf", "platforms/qwindows.dll"};
const QStringList suffixes{".sha256", ".sha256.sig"};

QJsonObject result(const QString& state, const QString& message)
{
    return {{"state", state}, {"message", message}};
}

QByteArray readLimited(const QString& path, int limit)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    auto data = f.read(limit + 1);
    if (data.size() > limit || f.error() != QFileDevice::NoError) return {};
    return data;
}

// Verify exactly the bytes signed by the packaging scripts. Never load a key
// or execute a helper from the directory being inspected.
bool authentic(const QByteArray& data, QByteArray signature)
{
    QXmlStreamReader xml(readLimited(":/update-public.xml", maxProof));
    QByteArray n, e;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        if (xml.name() == u"Modulus") n = QByteArray::fromBase64(xml.readElementText().toLatin1());
        else if (xml.name() == u"Exponent") e = QByteArray::fromBase64(xml.readElementText().toLatin1());
    }
    if (xml.hasError() || n.isEmpty() || e.isEmpty() || n.size() != signature.size()) return false;
    BCRYPT_RSAKEY_BLOB header{BCRYPT_RSAPUBLIC_MAGIC, ULONG(8 * n.size()), ULONG(e.size()),
                              ULONG(n.size()), 0, 0};
    QByteArray blob(reinterpret_cast<const char*>(&header), sizeof header);
    blob += e;
    blob += n;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_RSA_ALGORITHM, nullptr, 0) != 0) return false;
    bool ok = false;
    if (BCryptImportKeyPair(alg, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key,
                            reinterpret_cast<PUCHAR>(blob.data()), blob.size(), 0) == 0) {
        BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
        auto digest = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        ok = BCryptVerifySignature(key, &padding, reinterpret_cast<PUCHAR>(digest.data()), digest.size(),
                                   reinterpret_cast<PUCHAR>(signature.data()), signature.size(),
                                   BCRYPT_PAD_PKCS1) == 0;
        BCryptDestroyKey(key);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

QByteArray hashFile(const QString& path, const std::atomic_bool& stop)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > maxPackage) return {};
    const auto size = f.size();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    while (!stop && !f.atEnd()) {
        const auto n = f.read(buffer.data(), buffer.size());
        if (n <= 0 || f.pos() > size) return {};
        hash.addData(QByteArrayView(buffer.constData(), n));
    }
    if (stop || f.pos() != size || f.error() != QFileDevice::NoError) return {};
    return hash.result().toHex();
}

QJsonObject inspectSoftware(const QDir& root, const QString& version, bool full,
                            const std::atomic_bool& stop)
{
    const auto bytes = readLimited(root.filePath("integrity.json"), 2 * 1024 * 1024);
    const auto sig = readLimited(root.filePath("integrity.json.sig"), maxProof);
    if (bytes.isEmpty() || sig.isEmpty())
        return result("unavailable", "缺少可用的完整性清单或签名，请使用完整发行包。");
    if (!authentic(bytes, sig)) return result("failed", "完整性清单签名无效，请从官方发布页重新下载。");
    const auto doc = QJsonDocument::fromJson(bytes).object();
    const auto files = doc["files"].toObject();
    if (doc["schema"].toInt() != 1 || doc["version"].toString() != version ||
        files.isEmpty() || files.size() > 20000)
        return result("failed", "完整性清单与当前版本不匹配。");
    for (const auto& path : critical)
        if (!files.contains(path)) return result("failed", "清单缺少关键文件 " + path);

    const auto paths = full ? files.keys() : critical;
    QStringList problems;
    int failures = 0;
    for (const auto& path : paths) {
        if (stop) return {};
        if (path.isEmpty() || path.contains(':') || path.contains('\\') || path.startsWith('/') ||
            path == ".." || path.startsWith("../") || QDir::cleanPath(path) != path)
            return result("failed", "清单含无效路径，已停止检查。");
        const QString file = root.filePath(path);
        const auto hash = hashFile(file, stop);
        if (hash.isEmpty() || hash != files[path].toString().toLatin1()) {
            ++failures;
            if (problems.size() < 3)
                problems << path + (hash.isEmpty() ? "（缺失或无法读取）" : "（内容不符）");
        }
    }
    if (failures)
        return result("failed", QString("发现 %1 个异常文件，请重新下载完整软件包。\n%2")
                      .arg(failures).arg(problems.join('\n')));
    return result("passed", full ? QString("清单签名有效，全部 %1 个发布文件校验通过。").arg(paths.size())
                                 : QString("清单签名有效，%1 个关键文件校验通过。").arg(paths.size()));
}

QJsonObject inspectPackage(const QString& path, QByteArray checksum, QByteArray sig,
                           const std::atomic_bool& stop)
{
    QFileInfo package(path);
    if (!package.isFile() || package.size() <= 0 || package.size() > maxPackage)
        return result("failed", "文件无法读取、为空或超过 512 MB。");
    QByteArray* proofs[] = {&checksum, &sig};
    for (int i = 0; i < 2; ++i) {
        if (!proofs[i]->isEmpty()) continue;
        const auto sidecar = path + suffixes[i];
        if (!QFileInfo::exists(sidecar)) return {{"need", i}};
        *proofs[i] = readLimited(sidecar, maxProof);
        if (proofs[i]->isEmpty()) return result("failed", "本地校验文件损坏或无法读取，请核对同目录附件。");
    }
    checksum = checksum.trimmed();
    const auto name = package.fileName().toLatin1();
    if (checksum.size() != 66 + name.size() ||
        (checksum.mid(64) != " *" + name && checksum.mid(64) != "  " + name))
        return result("failed", "校验文件与所选软件包名称不一致。");
    if (!authentic(checksum + '\n', sig)) return result("failed", "发布签名无效，请勿使用此软件包。");
    const auto actual = hashFile(path, stop);
    if (actual.isEmpty()) return result("failed", "文件读取失败，请检查文件权限。");
    if (actual != checksum.left(64))
        return result("failed", "文件 SHA-256 与签名记录不符，请重新下载。");
    return result("passed", "发布签名和 SHA-256 均已通过。");
}
}

IntegrityCheck::IntegrityCheck(QNetworkAccessManager& network, QString directory,
                               QString version, QObject* parent)
    : QObject(parent), network_(network), directory_(directory), version_(version)
{
    connect(&worker_, &QFutureWatcher<QJsonObject>::finished, this, [this] {
        const auto outcome = worker_.result();
        if (!*cancelled_ && outcome.contains("need")) fetchProof(outcome["need"].toInt());
        else finish(outcome);
    });
}

IntegrityCheck::~IntegrityCheck()
{
    if (cancelled_) *cancelled_ = true;
    if (reply_) {
        reply_->disconnect(this);
        reply_->abort();
    }
}

void IntegrityCheck::afterFirstFrame(QQuickWindow* window)
{
    connect(window, &QQuickWindow::frameSwapped, this, [this] {
        QTimer::singleShot(1500, this, [this] {
            if (!software_.isEmpty()) return;
            if (busy()) startupPending_ = true;
            else checkSoftware(false);
        });
    }, Qt::ConnectionType(Qt::SingleShotConnection | Qt::QueuedConnection));
}

void IntegrityCheck::status(const QString& message)
{
    auto& current = checkingPackage_ ? package_ : software_;
    current = result("checking", message);
    emit changed();
}

void IntegrityCheck::checkSoftware(bool full)
{
    if (busy()) return;
    checkingPackage_ = false;
    cancelled_ = std::make_shared<std::atomic_bool>(false);
    status(full ? "正在检查清单内的全部文件…" : "正在后台检查关键文件…");
    worker_.setFuture(QtConcurrent::run([dir = directory_, version = version_, full, stop = cancelled_] {
        QElapsedTimer timer;
        timer.start();
        auto outcome = inspectSoftware(QDir(dir), version, full, *stop);
        qInfo() << "Integrity scan" << (full ? "full" : "startup")
                << outcome["state"].toString() << timer.elapsed() << "ms";
        return outcome;
    }));
}

void IntegrityCheck::checkPackage(const QUrl& url)
{
    if (busy()) return;
    const auto path = url.toLocalFile();
    static const QRegularExpression pattern(
        R"(\ASerialDebugPlatform-(v[0-9]+\.[0-9]+\.[0-9]+)-Windows-x64(?:\.zip|-Setup\.exe)\z)");
    const auto match = pattern.match(QFileInfo(path).fileName());
    if (!url.isLocalFile() || path.startsWith("//") || !match.hasMatch()) {
        package_ = result("failed", "请选择保留原始文件名的 Windows x64 正式版 ZIP 或 Setup.exe。");
        emit changed();
        return;
    }
    checkingPackage_ = true;
    cancelled_ = std::make_shared<std::atomic_bool>(false);
    path_ = path;
    tag_ = match.captured(1);
    proof_[0].clear();
    proof_[1].clear();
    verifyPackage();
}

void IntegrityCheck::verifyPackage()
{
    status("正在校验发布签名和 SHA-256…");
    worker_.setFuture(QtConcurrent::run([path = path_, checksum = proof_[0], sig = proof_[1],
                                         stop = cancelled_] {
        return inspectPackage(path, checksum, sig, *stop);
    }));
}

void IntegrityCheck::fetchProof(int index)
{
    status("正在从 GitHub 获取 " + suffixes[index] + "…");
    const auto url = QStringLiteral("https://github.com/" SERIAL_UPDATE_REPOSITORY "/releases/download/") +
                     tag_ + "/" + QFileInfo(path_).fileName() + suffixes[index];
    QNetworkRequest request{QUrl(url)};
    request.setMaximumRedirectsAllowed(5);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, "Serial-Console-Verifier");
    auto* reply = network_.get(request);
    reply_ = reply;
    reply->setReadBufferSize(maxProof + 1);
    QTimer::singleShot(10000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& next) {
        if (ReleaseUpdate::trustedDownload(next)) reply->redirectAllowed();
        else reply->abort();
    });
    connect(reply, &QIODevice::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > maxProof) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, index] {
        reply->deleteLater();
        reply_.clear();
        const auto statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto data = reply->isReadable() ? reply->read(maxProof + 1) : QByteArray();
        if (reply->error() != QNetworkReply::NoError || statusCode != 200 ||
            data.isEmpty() || data.size() > maxProof) {
            return finish(result("unavailable", statusCode == 404
                ? "该版本未提供校验附件，无法确认来源。可将配套的校验文件和签名放在同一目录后重试。"
                : "无法获取校验附件，请检查网络或使用同目录的校验文件和签名。"));
        }
        proof_[index] = data;
        verifyPackage();
    });
}

void IntegrityCheck::finish(QJsonObject outcome)
{
    if (*cancelled_) outcome = result("cancelled", "已取消校验。");
    if (checkingPackage_) {
        outcome["file"] = QFileInfo(path_).fileName();
        package_ = outcome;
    } else software_ = outcome;
    cancelled_.reset();
    emit changed();
    if (startupPending_ && !busy()) {
        startupPending_ = false;
        if (software_.isEmpty()) checkSoftware(false);
    }
}

void IntegrityCheck::cancel()
{
    if (!busy()) return;
    *cancelled_ = true;
    if (reply_) reply_->abort();
}
