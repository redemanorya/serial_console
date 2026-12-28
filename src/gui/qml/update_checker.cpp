#include "update_checker.h"
#include "release_update.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QTimer>

namespace {
constexpr qint64 day = 24 * 60 * 60;
QString localTime(qint64 seconds)
{
    return QDateTime::fromSecsSinceEpoch(seconds).toString("MM-dd HH:mm:ss");
}

QString limited(qint64 until)
{
    return QString("已限流，请在 %1 后重试").arg(localTime(until));
}

QString networkFailure(QNetworkReply* reply, int status)
{
    if (reply->property("deadline").toBool() || reply->error() == QNetworkReply::TimeoutError)
        return "请求超时，请检查网络或代理";
    if (reply->property("oversize").toBool()) return "返回的版本信息过大";
    if (reply->property("denied").toBool()) return "重定向地址不受信任";
    if (status == 403) return "访问被拒绝（HTTP 403），请检查访问权限或代理";
    if (status == 404) return "未找到（HTTP 404）";
    if (status >= 400) return QString("服务器返回 HTTP %1，请稍后重试").arg(status);
    switch (reply->error()) {
    case QNetworkReply::HostNotFoundError: return "域名解析失败，请检查网络或代理";
    case QNetworkReply::SslHandshakeFailedError: return "安全连接失败，请检查系统时间和证书";
    case QNetworkReply::ProxyAuthenticationRequiredError: return "代理需要身份验证";
    case QNetworkReply::TooManyRedirectsError: return "重定向次数过多";
    default: return "连接失败，请检查网络或代理";
    }
}

// A generic HTTP 403 does not establish that the shared quota was exhausted.
qint64 retryTime(QNetworkReply* reply, int status, const QByteArray& body)
{
    if (status != 403 && status != 429) return 0;
    const auto retry = reply->rawHeader("Retry-After").trimmed();
    const bool exhausted = reply->rawHeader("X-RateLimit-Remaining").trimmed() == "0";
    if (status == 403 && !exhausted && retry.isEmpty() &&
        !body.left(4096).toLower().contains("rate limit")) return 0;

    const auto now = QDateTime::currentSecsSinceEpoch();
    bool seconds = false;
    const auto delay = retry.toInt(&seconds);
    qint64 until = seconds ? now + delay :
        QDateTime::fromString(QString::fromLatin1(retry), Qt::RFC2822Date).toSecsSinceEpoch();
    if (exhausted)
        until = qMax(until, reply->rawHeader("X-RateLimit-Reset").toLongLong());
    return until > now ? qMin(until, now + day) : now + 60;
}

QJsonObject parseApi(const QJsonDocument& doc, const QString& version,
                     const QString& repository, const QString& suffix)
{
    if (!doc.isArray())
        return {{"error", true}, {"errorMsg", "发布列表格式不正确"}};
    const auto releases = doc.array();
    for (const auto& value : releases) {
        const auto release = value.toObject();
        if (release["tag_name"].toString().isEmpty() || !release["assets"].isArray())
            return {{"error", true}, {"errorMsg", "发布列表内容不完整"}};
    }
    auto result = ReleaseUpdate::newestCompatible(releases, version, repository, suffix);
    if (!result.isEmpty() && suffix.startsWith("-Windows-") &&
        result["packageName"].toString() != "SerialDebugPlatform-" + result["latestVersion"].toString() + suffix)
        return {{"error", true}, {"errorMsg", "更新包名称与版本不匹配"}};
    result["hasUpdate"] = !result.isEmpty();
    return result;
}
}

UpdateChecker::UpdateChecker(QNetworkAccessManager& network, QSettings& settings,
                             QString repository, QString version, QString suffix)
    : network_(network), settings_(settings), repository_(repository), version_(version),
      suffix_(suffix), key_("updates/v1/" + repository + "/"),
      cacheKey_(key_ + version + "/" + suffix + "/success")
{
    nextAutomatic_.setSingleShot(true);
    nextAutomatic_.setTimerType(Qt::PreciseTimer);
    connect(&nextAutomatic_, &QTimer::timeout, this, &UpdateChecker::automaticDue);
}

QJsonObject UpdateChecker::cached() const
{
    auto cache = QJsonDocument::fromJson(settings_.value(cacheKey_).toByteArray()).object();
    const auto now = QDateTime::currentSecsSinceEpoch();
    const auto checkedAt = cache["checkedAt"].toInteger();
    if (checkedAt > now || checkedAt <= now - day || !cache["hasUpdate"].isBool() || cache["error"].toBool()) return {};
    if (cache["hasUpdate"].toBool()) {
        // Revalidate the cached version and regenerate the page URL from the configured repo.
        const QJsonObject asset{{"state", "uploaded"}, {"name", cache["packageName"]}};
        const QJsonObject entry{{"tag_name", cache["latestVersion"]}, {"assets", QJsonArray{asset}}};
        const auto validated = parseApi(QJsonDocument(QJsonArray{entry}), version_, repository_, suffix_);
        if (!validated["hasUpdate"].toBool()) return {};
        cache["htmlUrl"] = validated["htmlUrl"];
    }
    cache["cached"] = true;
    return cache;
}

void UpdateChecker::check(bool manual)
{
    // The startup timer can fire after a quick manual check has finished or been cancelled.
    if (!manual && nextAutomatic_.isActive()) return;
    if (running_) {
        manual_ |= manual;
        return;
    }
    manual_ = manual;
    primaryFailure_.clear();
    nextAutomatic_.start(day * 1000);
    if (!manual) {
        auto result = cached();
        if (!result.isEmpty()) {
            result["manual"] = false;
            const auto remaining = result["checkedAt"].toInteger() + day - QDateTime::currentSecsSinceEpoch();
            nextAutomatic_.start(qBound<qint64>(1, remaining, day) * 1000);
            qInfo() << "Update check: using cached result" << result["checkedAt"].toInteger();
            emit finished(result);
            return;
        }
    }
    running_ = true;
    emit runningChanged();
    // The stable Windows manifest does not describe pre-release or Unix packages.
    request(suffix_.startsWith("-Windows-") && !version_.contains("-rc")
                ? Source::Manifest : Source::Api);
}

void UpdateChecker::cancel()
{
    if (!running_) return;
    running_ = false;
    auto* pending = reply_.data();
    reply_.clear();
    if (pending) pending->abort();
    emit runningChanged();
}

void UpdateChecker::request(Source source)
{
    if (!running_) return;
    const bool primary = source == Source::Manifest;
    const QString label = primary ? "latest.json" : "GitHub API";
    const QString retryKey = key_ + (primary ? "manifestRetry" : "apiRetry");
    const auto until = settings_.value(retryKey).toLongLong();
    if (until > QDateTime::currentSecsSinceEpoch()) {
        qInfo() << "Update check: cooling down" << label << localTime(until);
        return handleFailure(source, limited(until));
    }
    const QString url = primary
        ? "https://github.com/" + repository_ + "/releases/latest/download/latest.json"
        : "https://api.github.com/repos/" + repository_ + "/releases?per_page=30";
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, "SerialDebugPlatform-UpdateCheck");
    req.setRawHeader("Accept", primary ? "application/octet-stream" : "application/vnd.github+json");
    req.setMaximumRedirectsAllowed(5);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, primary
        ? QNetworkRequest::UserVerifiedRedirectPolicy : QNetworkRequest::SameOriginRedirectPolicy);
    req.setTransferTimeout(10000);
    auto* reply = network_.get(req);
    reply_ = reply;
    const int limit = primary ? 256 * 1024 : 4 * 1024 * 1024;
    reply->setReadBufferSize(limit + 1);
    QTimer::singleShot(10000, reply, [reply] {
        if (!reply->isFinished()) {
            reply->setProperty("deadline", true);
            reply->abort();
        }
    });
    if (primary) {
        connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& next) {
            if (ReleaseUpdate::trustedDownload(next)) reply->redirectAllowed();
            else {
                reply->setProperty("denied", true);
                reply->abort();
            }
        });
    }
    connect(reply, &QIODevice::readyRead, reply, [reply, limit] {
        if (reply->bytesAvailable() > limit) {
            reply->setProperty("oversize", true);
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, source, label, retryKey, limit] {
        reply->deleteLater();
        if (reply != reply_) return;
        reply_.clear();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto body = reply->isReadable() ? reply->read(limit + 1) : QByteArray();
        qInfo() << "Update check" << (manual_ ? "manual" : "auto") << label << "HTTP" << status
                << "remaining" << reply->rawHeader("X-RateLimit-Remaining");
        if (const auto retry = retryTime(reply, status, body)) {
            settings_.setValue(retryKey, retry);
            return handleFailure(source, limited(retry));
        }
        settings_.remove(retryKey);
        if (reply->error() != QNetworkReply::NoError || status != 200)
            return handleFailure(source, networkFailure(reply, status));
        if (body.size() > limit) return handleFailure(source, "返回的版本信息过大");
        const auto doc = QJsonDocument::fromJson(body);
        auto result = source == Source::Manifest
            ? ReleaseUpdate::fromManifest(doc.object(), version_, repository_, suffix_)
            : parseApi(doc, version_, repository_, suffix_);
        if (result["error"].toBool()) return handleFailure(source, result["errorMsg"].toString());
        complete(result, source);
    });
}

void UpdateChecker::handleFailure(Source source, const QString& reason)
{
    qInfo() << "Update check failed" << reason;
    if (source == Source::Manifest) {
        primaryFailure_ = QString("版本清单%1。\n").arg(reason);
        return request(Source::Api);
    }
    complete({{"error", true}, {"hasUpdate", false},
              {"errorMsg", primaryFailure_ + "GitHub API " + reason}}, source);
}

void UpdateChecker::complete(QJsonObject result, Source source)
{
    result["source"] = source == Source::Manifest ? "latest.json" : "GitHub API";
    if (!result["error"].toBool()) {
        result["error"] = false;
        result["checkedAt"] = QDateTime::currentSecsSinceEpoch();
        nextAutomatic_.start(day * 1000);
        settings_.setValue(cacheKey_, QJsonDocument(result).toJson(QJsonDocument::Compact));
    }
    result["manual"] = manual_;
    running_ = false;
    emit runningChanged();
    emit finished(result);
}
