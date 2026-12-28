#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QSettings>
#include <QTimer>

// One logical check includes at most one manifest request and one API fallback.
class UpdateChecker final : public QObject {
    Q_OBJECT
public:
    UpdateChecker(QNetworkAccessManager& network, QSettings& settings, QString repository,
                  QString version, QString suffix);
    bool running() const { return running_; }
    void check(bool manual);
    void cancel();

signals:
    void runningChanged();
    void finished(const QJsonObject& result);
    void automaticDue();

private:
    enum class Source { Manifest, Api };
    void request(Source source);
    void handleFailure(Source source, const QString& reason);
    void complete(QJsonObject result, Source source);
    QJsonObject cached() const;
    QNetworkAccessManager& network_;
    QSettings& settings_;
    const QString repository_, version_, suffix_, key_, cacheKey_;
    QTimer nextAutomatic_;
    bool running_ = false;
    bool manual_ = false;
    QString primaryFailure_;
    QPointer<QNetworkReply> reply_;
};
