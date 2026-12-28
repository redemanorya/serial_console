#include "online_update.h"
#include "release_update.h"
#include <QCoreApplication>
#include <QProcess>
#include <QSettings>
#include <QRegularExpression>
#include <QDir>
#include <QFileInfo>

bool OnlineUpdate::installed() const
{
#ifdef Q_OS_WIN
    const QSettings keys("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{B8F7A3D2-9C4E-4A1B-8F6D-3E2C5A7B9D1F}_is1",QSettings::NativeFormat);
    const QString location=keys.value("InstallLocation").toString();
    if (!location.isEmpty() && QDir(location)==QDir(QCoreApplication::applicationDirPath())) return true;
#endif
    return false;
}

bool OnlineUpdate::busy() const
{
    const auto stage=state_["stage"].toString();
    return stage=="download" || stage=="verify" || stage=="ready" || stage=="apply";
}

void OnlineUpdate::offer(const QJsonObject& result)
{
    if (busy() || (result["error"].toBool() && !result["manual"].toBool())) return;
    state_=result;
    state_["stage"]=result["error"].toBool()?"error":result["hasUpdate"].toBool()?"found":"latest";
    emit changed();
}

void OnlineUpdate::fail(QString message)
{
    state_["stage"]="error";
    state_["errorMsg"]=message;
    output_.close();
    folder_.reset();
    emit changed();
}

void OnlineUpdate::download()
{
    if (busy() || !state_["hasUpdate"].toBool()) return;
    const QString tag=state_["latestVersion"].toString();
    const QString name=state_["packageName"].toString();
    if (!QRegularExpression(R"(^v\d+\.\d+\.\d+$)").match(tag).hasMatch() ||
        name!="SerialDebugPlatform-"+tag+"-Windows-x64"+(installed()?QString("-Setup.exe"):QString(".zip")))
        return fail("发布文件名与版本或安装类型不一致");
    QDir app(QCoreApplication::applicationDirPath());
    if (!app.exists("qt.conf") || !app.exists("serial-monitor-cli.exe") || !app.exists("serial-update.exe"))
        return fail("请在完整的 Windows 发行目录中更新");
    folder_=std::make_unique<QTemporaryDir>(QDir::tempPath()+"/serial-update-XXXXXX");
    helper_=folder_->filePath("serial-update.exe");
    package_=folder_->filePath(name);
    if (!folder_->isValid() || !QFile::copy(app.filePath("serial-update.exe"),helper_))
        return fail("无法准备当前用户的临时更新目录");
    state_["stage"]="download";
    state_["received"]=0;
    state_["total"]=0;
    emit changed();
    fetch(0);
}

void OnlineUpdate::cancel()
{
    if (state_["stage"]!="download") return;
    if (auto* reply=active_.data()) {
        active_=nullptr;
        reply->abort();
    }
    output_.close();
    folder_.reset();
    state_["stage"]="found";
    emit changed();
}

void OnlineUpdate::fetch(int part)
{
    // Fetch the two small release proofs first. Do not follow redirects to arbitrary hosts.
    const QString suffix=part==0?".sha256":part==1?".sha256.sig":"";
    const QString name=state_["packageName"].toString()+suffix;
    const QString url=QStringLiteral("https://github.com/" SERIAL_UPDATE_REPOSITORY "/releases/download/")+
                      state_["latestVersion"].toString()+"/"+name;
    output_.setFileName(folder_->filePath(name));
    if (!output_.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return fail("无法写入临时文件");
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(30000);
    req.setMaximumRedirectsAllowed(5);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::UserVerifiedRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Serial-Console-Updater");
    auto* reply=network_.get(req);
    active_=reply;
    reply->setReadBufferSize(256*1024);
    connect(reply,&QNetworkReply::redirected,reply,[reply](const QUrl& url){
        if (ReleaseUpdate::trustedDownload(url))
            reply->redirectAllowed();
        else reply->abort();
    });
    auto consume=[this,reply,part] {
        if (active_!=reply || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200) return;
        const auto data=reply->readAll();
        if (data.size()+output_.size()>(part<2?4096:512*1024*1024) || output_.write(data)!=data.size()) {
            active_=nullptr;
            reply->abort();
            fail("更新文件超出限制或磁盘写入失败");
        }
    };
    connect(reply,&QIODevice::readyRead,this,consume);
    connect(reply,&QNetworkReply::downloadProgress,this,[this,reply,part](qint64 got,qint64 total){
        if (active_!=reply || part!=2) return;
        state_["received"]=got; state_["total"]=total; emit changed();
    });
    connect(reply,&QNetworkReply::finished,this,[this,reply,part,consume]{
        reply->deleteLater();
        if (active_!=reply) return;
        consume();
        if (active_!=reply) return;
        active_=nullptr;
        if (reply->error()!=QNetworkReply::NoError || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200 ||
            !output_.flush() || !output_.size())
            return fail(part<2?"无法下载校验文件或发布签名":"下载中断，请检查网络或磁盘空间");
        output_.close();
        if (part == 0 && state_.contains("sha256")) {
            QFile checksum(output_.fileName());
            if (!checksum.open(QIODevice::ReadOnly) ||
                checksum.read(64) != state_["sha256"].toString().toLatin1())
                return fail("校验文件与版本清单不一致，请重新检查更新");
        }
        if (part == 2 && state_.contains("size") && QFileInfo(output_.fileName()).size() != state_["size"].toInteger())
            return fail("下载大小与版本清单不一致，请重新检查更新");
        if (part<2) fetch(part+1);
        else verify();
    });
}

void OnlineUpdate::verify()
{
    state_["stage"]="verify";
    emit changed();
    auto* child=new QProcess(this);
    connect(child,&QProcess::errorOccurred,this,[this,child](QProcess::ProcessError error){
        if (error!=QProcess::FailedToStart) return;
        child->deleteLater();
        fail("无法启动更新校验工具");
    });
    connect(child,&QProcess::finished,this,[this,child](int code,QProcess::ExitStatus status){
        child->deleteLater();
        if (code || status!=QProcess::NormalExit) return fail("签名、版本或文件完整性校验失败，更新已停止");
        state_["stage"]="ready";
        emit changed();
    });
    child->start(helper_,{"--verify",package_});
}

void OnlineUpdate::apply()
{
    if (state_["stage"]!="ready" || !folder_) return;
    if (!QProcess::startDetached(helper_,{"--apply",package_,QCoreApplication::applicationDirPath(),
        QString::number(QCoreApplication::applicationPid())},folder_->path()))
        return fail("更新助手启动失败，当前应用将保持打开");
    folder_->setAutoRemove(false);
    state_["stage"]="apply";
    emit changed();
    QCoreApplication::quit();
}
