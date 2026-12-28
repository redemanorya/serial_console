#pragma once
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QTemporaryDir>
#include <QFile>
#include <memory>

class OnlineUpdate final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QJsonObject state READ state NOTIFY changed)
    Q_PROPERTY(bool installed READ installed CONSTANT)
public:
    using QObject::QObject;
    QJsonObject state() const { return state_; }
    bool installed() const;
    bool busy() const;
    void offer(const QJsonObject& result);
    Q_INVOKABLE void download();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void apply();
signals:
    void changed();
private:
    void fetch(int part);
    void fail(QString message);
    void verify();
    QJsonObject state_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> active_;
    QFile output_;
    std::unique_ptr<QTemporaryDir> folder_;
    QString package_, helper_;
};
