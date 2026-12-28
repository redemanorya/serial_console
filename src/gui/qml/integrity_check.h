#pragma once

#include <QFutureWatcher>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <atomic>
#include <memory>

class QQuickWindow;

class IntegrityCheck final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QJsonObject software READ software NOTIFY changed)
    Q_PROPERTY(QJsonObject package READ package NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
public:
    IntegrityCheck(QNetworkAccessManager& network, QString directory, QString version,
                   QObject* parent = nullptr);
    ~IntegrityCheck() override;
    QJsonObject software() const { return software_; }
    QJsonObject package() const { return package_; }
    bool busy() const { return bool(cancelled_); }
    void afterFirstFrame(QQuickWindow* window);
    Q_INVOKABLE void checkSoftware(bool full = true);
    Q_INVOKABLE void checkPackage(const QUrl& url);
    Q_INVOKABLE void cancel();

signals:
    void changed();

private:
    void fetchProof(int index);
    void verifyPackage();
    void finish(QJsonObject result);
    void status(const QString& message);

    QNetworkAccessManager& network_;
    const QString directory_, version_;
    QFutureWatcher<QJsonObject> worker_;
    std::shared_ptr<std::atomic_bool> cancelled_;
    QPointer<QNetworkReply> reply_;
    QJsonObject software_, package_;
    bool checkingPackage_ = false;
    bool startupPending_ = false;
    QString path_, tag_;
    QByteArray proof_[2];
};
