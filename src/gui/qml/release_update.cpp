#include "release_update.h"
#include <QRegularExpression>
#include <QVersionNumber>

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
