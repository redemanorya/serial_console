#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QUrl>

namespace ReleaseUpdate {
bool trustedDownload(const QUrl& url);
// A valid manifest with no newer version is a success, not a reason to call the API.
QJsonObject fromManifest(const QJsonObject& manifest, const QString& installedVersion,
                         const QString& repository, const QString& assetSuffix);
QJsonObject newestCompatible(const QJsonArray& releases, const QString& installedVersion,
                             const QString& repository, const QString& assetSuffix);
}
