#include "release_update.h"
#include <QRegularExpression>
#include <QVersionNumber>
#include <QDateTime>

namespace {
struct ReleaseVersion {
    QVersionNumber number;
    int rc = -1;
};

ReleaseVersion parseVersion(const QString& tag)
{
    static const QRegularExpression syntax(QStringLiteral(
        "^v?(\\d+\\.\\d+\\.\\d+)(?:-rc([1-9]\\d*))?$"));
    const auto match = syntax.match(tag);
    if (!match.hasMatch()) return {};
    const auto number = QVersionNumber::fromString(match.capturedView(1));
    if (number.segmentCount() != 3) return {};
    if (match.capturedView(2).isEmpty()) return {number, -1};

    bool valid = false;
    const int rc = match.capturedView(2).toInt(&valid);
    return valid ? ReleaseVersion{number, rc} : ReleaseVersion{};
}

bool isNewer(const ReleaseVersion& candidate, const ReleaseVersion& current)
{
    const int compare = QVersionNumber::compare(candidate.number, current.number);
    if (compare != 0) return compare > 0;
    return current.rc >= 0 && (candidate.rc < 0 || candidate.rc > current.rc);
}
}

bool ReleaseUpdate::trustedDownload(const QUrl& url)
{
    static const QStringList hosts{"github.com", "release-assets.githubusercontent.com",
                                   "objects.githubusercontent.com"};
    return url.isValid() && url.scheme() == "https" && hosts.contains(url.host()) &&
           url.port(443) == 443 && url.userInfo().isEmpty();
}

QJsonObject ReleaseUpdate::fromManifest(const QJsonObject& manifest, const QString& installedVersion,
                                       const QString& repository, const QString& assetSuffix)
{
    const QString tag = manifest["version"].toString();
    const auto candidate = parseVersion(tag);
    const auto installed = parseVersion(installedVersion);
    const auto invalid = [](const QString& reason) {
        return QJsonObject{{"error", true}, {"errorMsg", reason}};
    };
    if (manifest["schema"].toInt() != 1 || !tag.startsWith('v') || candidate.number.isNull() ||
        candidate.rc >= 0 || installed.number.isNull() || !manifest["notes"].isString() ||
        !QDateTime::fromString(manifest["generatedAt"].toString(), Qt::ISODate).isValid())
        return invalid("版本清单格式不正确");

    const auto packages = manifest["packages"].toObject();
    const auto key = assetSuffix == "-Windows-x64.zip" ? "portable" : "installer";
    const auto package = packages[key].toObject();
    const QString name = package["name"].toString();
    const QString digest = package["sha256"].toString();
    const auto size = package["size"].toInteger();
    static const QRegularExpression sha256("^[a-f0-9]{64}$");
    if (name != "SerialDebugPlatform-" + tag + assetSuffix || size <= 0 ||
        size > 512 * 1024 * 1024 || !sha256.match(digest).hasMatch())
        return invalid("版本清单缺少匹配的更新包或校验信息");

    const bool newer = isNewer(candidate, installed);
    QJsonObject result{{"hasUpdate", newer}};
    if (newer) {
        result["latestVersion"] = tag;
        result["packageName"] = name;
        result["sha256"] = digest;
        result["size"] = size;
        result["releaseNotes"] = manifest["notes"].toString().left(12000);
        result["htmlUrl"] = "https://github.com/" + repository + "/releases/tag/" + tag;
    }
    return result;
}

QJsonObject ReleaseUpdate::newestCompatible(const QJsonArray& releases,
                                            const QString& installedVersion,
                                            const QString& repository,
                                            const QString& assetSuffix)
{
    const auto installed = parseVersion(installedVersion);
    auto best = installed;
    QJsonObject result;
    if (best.number.isNull()) return result;
    for (const auto& entry : releases) {
        const auto release = entry.toObject();
        if (release["draft"].toBool()) continue;
        const QString tag = release["tag_name"].toString();
        const auto candidate = parseVersion(tag);
        if (candidate.number.isNull() || !isNewer(candidate, best)) continue;
        if (installed.rc < 0 && (candidate.rc >= 0 || release["prerelease"].toBool()))
            continue;

        QString packageName;
        for (const auto& value : release["assets"].toArray()) {
            const auto asset = value.toObject();
            const QString name = asset["name"].toString();
            if (asset["state"].toString() == QStringLiteral("uploaded") &&
                name.endsWith(assetSuffix, Qt::CaseInsensitive) &&
                !name.contains('/') && !name.contains('\\')) {
                packageName = name;
                break;
            }
        }
        if (packageName.isEmpty()) continue;
        best = candidate;
        result = {
            {"latestVersion", tag},
            {"packageName", packageName},
            {"releaseNotes", release["body"].toString().left(12000)},
            {"htmlUrl", "https://github.com/" + repository + "/releases/tag/" + tag}
        };
    }
    return result;
}
