#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace ReleaseUpdate {
QJsonObject newestCompatible(const QJsonArray& releases, const QString& installedVersion,
                             const QString& repository, const QString& assetSuffix);
}
