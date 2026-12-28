#include "app_core.h"
#include <QSerialPortInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCoreApplication>
#include <QTimer>
#include <QDateTime>
#include <QGuiApplication>
#include <QWindow>
#include <QColor>
#include <QFile>
#include <QSaveFile>
#include <QProcessEnvironment>
#include <QUuid>
#include <algorithm>
#include <spdlog/spdlog.h>
#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#include <QQmlContext>
#include "screen_sampler.h"
#include "integrity_check.h"
#include <QQuickWindow>
#endif

// 平台默认 shell
static QString defaultShell()
{
#ifdef Q_OS_WIN
    return QStringLiteral("cmd.exe");
#else
    return QProcessEnvironment::systemEnvironment().value("SHELL", "/bin/bash");
#endif
}

static QString updateSuffix(const OnlineUpdate& updater)
{
#ifdef Q_OS_WIN
    return updater.installed() ? "-Windows-x64-Setup.exe" : "-Windows-x64.zip";
#elif defined(Q_OS_MACOS)
    return "-macOS.dmg";
#else
    return "-Linux.zip";
#endif
}

AppCore::AppCore(QObject* parent)
    : QObject(parent)
    , ipcServer_(nullptr)
    , hasActiveTab_(false)
    , currentTabIdx_(-1)
    , rxBytes_(0)
    , txBytes_(0)
    , checker_(updateNetwork_, updateSettings_, QStringLiteral(SERIAL_UPDATE_REPOSITORY),
               currentVersion(), updateSuffix(updater_))
    , uptimeTimer_(nullptr)
{
    statusText_ = QString::fromUtf8("就绪");
    connect(&checker_, &UpdateChecker::runningChanged, this, &AppCore::updateCheckInProgressChanged);
    connect(&checker_, &UpdateChecker::finished, this, [this](const QJsonObject& result) {
        updater_.offer(result);
        if (result["manual"].toBool() || (!result["cached"].toBool() && result["hasUpdate"].toBool()
            && ConfigManager::instance().config().display.autoCheckUpdate))
            emit updateCheckResult(result);
    });
    portConfigText_ = "";
    uptimeText_ = "";

    uptimeTimer_ = new QTimer(this);
    uptimeTimer_->setInterval(1000);
    connect(uptimeTimer_, &QTimer::timeout, this, &AppCore::updateStatus);

    sendHistorySaveTimer_.setSingleShot(true);
    sendHistorySaveTimer_.setInterval(400);
    connect(&sendHistorySaveTimer_, &QTimer::timeout, this, &AppCore::saveSendConfig);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        if (sendHistoryDirty_)
            saveSendConfig();
    });
}

QVariantList AppCore::quickCommands() const
{
    return ConfigManager::instance().config().send.quickCommands;
}

int AppCore::sendHistoryLimit() const
{
    return ConfigManager::instance().config().send.historyLimit;
}

QVariantList AppCore::sendHistory(const QString& port) const
{
    return ConfigManager::instance().config().send.recordsForPort(port);
}

QString AppCore::saveQuickCommand(const QVariantMap& command)
{
    const QString uid = command.value("uid").toString();
    QVariantMap saved;
    const QString issue = SendConfig::normalizeQuickCommand(command, saved);
    if (!issue.isEmpty())
        return issue;

    auto& commands = ConfigManager::instance().config().send.quickCommands;
    const QVariantList previous = commands;
    saved.insert("uid", uid.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : uid);
    if (uid.isEmpty()) {
        commands.append(saved);
    } else {
        auto it = std::find_if(commands.begin(), commands.end(), [&uid](const QVariant& value) {
            return value.toMap().value("uid").toString() == uid;
        });
        if (it == commands.end())
            return tr("这条快捷命令已不存在。");
        *it = saved;
    }
    if (!saveSendConfig()) {
        commands = previous;
        return tr("无法写入配置文件。");
    }
    emit quickCommandsChanged();
    return {};
}

QString AppCore::removeQuickCommand(const QString& uid)
{
    auto& commands = ConfigManager::instance().config().send.quickCommands;
    const QVariantList previous = commands;
    const auto it = std::find_if(commands.cbegin(), commands.cend(), [&uid](const QVariant& value) {
        return value.toMap().value("uid").toString() == uid;
    });
    if (it == commands.cend())
        return tr("这条快捷命令已不存在。");
    commands.erase(it);
    if (!saveSendConfig()) {
        commands = previous;
        return tr("无法写入配置文件。");
    }
    emit quickCommandsChanged();
    return {};
}

QString AppCore::importQuickCommands(const QUrl& fileUrl)
{
    const QString path = fileUrl.toLocalFile();
    if (path.isEmpty())
        return tr("请选择本机的 JSON 文件。");

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return tr("无法打开快捷命令文件。%1").arg(file.errorString());
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return tr("无法读取快捷命令文件。%1").arg(file.errorString());

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return tr("JSON 格式有误。%1").arg(parseError.errorString());

    auto& send = ConfigManager::instance().config().send;
    const QVariantList previous = send.quickCommands;
    const QString issue = send.importQuickCommands(document);
    if (!issue.isEmpty())
        return issue;
    if (!saveSendConfig()) {
        send.quickCommands = previous;
        return tr("无法保存导入的快捷命令。");
    }
    emit quickCommandsChanged();
    return {};
}

QString AppCore::exportQuickCommands(const QUrl& fileUrl, const QStringList& ids) const
{
    const QString path = fileUrl.toLocalFile();
    if (path.isEmpty())
        return tr("请选择本机的 JSON 保存位置。");

    QJsonDocument document;
    const QString issue = ConfigManager::instance().config().send.exportQuickCommands(ids, document);
    if (!issue.isEmpty())
        return issue;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return tr("无法打开导出文件。%1").arg(file.errorString());
    const QByteArray data = document.toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size() || !file.commit())
        return tr("无法保存导出文件。%1").arg(file.errorString());
    return {};
}

QString AppCore::setSendHistoryLimit(int limit)
{
    if (limit < 1 || limit > maxSendHistoryLimit())
        return tr("每个串口可保留 1 到 %1 条发送记录。").arg(maxSendHistoryLimit());
    auto& send = ConfigManager::instance().config().send;
    if (send.historyLimit == limit)
        return {};

    const SendConfig previous = send;
    send.setHistoryLimit(limit);
    if (!saveSendConfig()) {
        send = previous;
        return tr("无法写入配置文件。");
    }
    emit sendHistoryLimitChanged();
    emit sendHistoryChanged();
    return {};
}

void AppCore::recordSentCommand(const QString& port, QVariantMap command)
{
    command.insert("timestamp", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    ConfigManager::instance().config().send.addRecord(port, command);
    sendHistoryDirty_ = true;
    if (!sendHistorySaveTimer_.isActive())
        sendHistorySaveTimer_.start();
    emit sendHistoryChanged();
}

bool AppCore::saveSendConfig()
{
    if (!ConfigManager::instance().save())
        return false;
    sendHistorySaveTimer_.stop();
    sendHistoryDirty_ = false;
    return true;
}

int AppCore::serialTabCount() const
{
    int count = 0;
    for (int i = 0; i < tabModel_.count(); ++i) {
        if (tabModel_.tabAt(i)->tabType() == TabType::Serial)
            ++count;
    }
    return count;
}

int AppCore::maxSerialTabs() const
{
    return ConfigManager::instance().config().display.maxSerialTabs;
}

bool AppCore::canOpenSerialTab()
{
    if (serialTabCount() < maxSerialTabs())
        return true;
    emit serialTabLimitReached();
    return false;
}

void AppCore::applyWindowTheme(QObject* window, bool dark, const QString& caption,
                               const QString& text)
{
#ifdef Q_OS_WIN
    auto* view = qobject_cast<QWindow*>(window);
    if (!view || QGuiApplication::platformName() != QStringLiteral("windows"))
        return;
    const auto hwnd = reinterpret_cast<HWND>(view->winId());
    const BOOL enabled = dark ? TRUE : FALSE;
    // Windows 10 builds used either attribute 19 or 20. Windows 11 also accepts caption colors.
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &enabled, sizeof(enabled))))
        DwmSetWindowAttribute(hwnd, 19, &enabled, sizeof(enabled));
    constexpr DWORD defaultColor = 0xFFFFFFFF;
    const QColor background(caption);
    const QColor foreground(text);
    const DWORD captionColor = dark ? RGB(background.red(), background.green(), background.blue()) : defaultColor;
    const DWORD textColor = dark ? RGB(foreground.red(), foreground.green(), foreground.blue()) : defaultColor;
    DwmSetWindowAttribute(hwnd, 35, &captionColor, sizeof(captionColor));
    DwmSetWindowAttribute(hwnd, 36, &textColor, sizeof(textColor));
#else
    Q_UNUSED(window);
    Q_UNUSED(dark);
    Q_UNUSED(caption);
    Q_UNUSED(text);
#endif
}

void AppCore::init(QQmlApplicationEngine* engine)
{
#ifdef Q_OS_WIN
    engine->rootContext()->setContextProperty("screenSampler", new ScreenSampler(engine));
    auto* integrity = new IntegrityCheck(updateNetwork_, QCoreApplication::applicationDirPath(),
                                         currentVersion(), engine);
    engine->rootContext()->setContextProperty("integrityCheck", integrity);
    connect(engine, &QQmlApplicationEngine::objectCreated, integrity, [integrity](QObject* root) {
        if (auto* window = qobject_cast<QQuickWindow*>(root)) integrity->afterFirstFrame(window);
    }, Qt::SingleShotConnection);
#else
    Q_UNUSED(engine);
#endif

    // 启动 IPC 服务器
    ipcServer_ = new IPCServer(this);
    ipcServer_->start(ConfigManager::instance().config().ipcName);
    connect(ipcServer_, &IPCServer::commandReceived,
            this, &AppCore::onIpcCommand);

    // 加载已保存会话
    savedPortModel_.load();
    refreshSavedPortConnected();

    // 初始串口扫描
    refreshSerialPorts();

    spdlog::info("AppCore initialized");
    const auto autoCheck = [this]() {
        if (ConfigManager::instance().config().display.autoCheckUpdate)
            checkUpdate(false);
    };
    connect(&checker_, &UpdateChecker::automaticDue, this, autoCheck);
    QTimer::singleShot(2500, this, autoCheck);
}

// ── 已使用端口跟踪 ───────────────────────────────────────

bool AppCore::isPortUsed(const QString& port) const
{
    return usedPorts_.contains(port);
}

void AppCore::refreshSerialPorts()
{
    QStringList detectedPorts;
    QStringList freePorts;
    for (const auto& info : QSerialPortInfo::availablePorts()) {
        const auto portName = info.portName();
        detectedPorts.append(portName);
        if (!isPortUsed(portName))
            freePorts.append(portName);
    }
    savedPortModel_.setAvailableSerialPorts(detectedPorts);
    if (availablePorts_ != freePorts) {
        availablePorts_ = freePorts;
        emit availableSerialPortsChanged();
    }
}

void AppCore::refreshSavedPortConnected()
{
    const auto& savedPorts = ConfigManager::instance().config().savedPorts;
    QVector<bool> conn(savedPorts.size(), false);
    for (int i = 0; i < savedPorts.size(); ++i) {
        int tabIdx = findTabForSavedPort(i);
        if (tabIdx >= 0) {
            TabPage* page = tabModel_.tabAt(tabIdx);
            conn[i] = page && page->isConnected();
        }
    }
    savedPortModel_.refreshConnected(conn);
}

void AppCore::saveSessionPort(const SavedPort& sp)
{
    auto& config = ConfigManager::instance().config();
    for (const auto& existing : config.savedPorts) {
        bool same = existing.type == sp.type && existing.port == sp.port;
        if (sp.type == TabType::SSH) {
            same = same && existing.extra["user"].toString() == sp.extra["user"].toString();
        }
        if (same) return;  // 同类型同端口已存在, 不重复添加
    }
    config.savedPorts.append(sp);
    ConfigManager::instance().save();
    savedPortModel_.load();
    refreshSavedPortConnected();
}

// ── Tab 管理 ─────────────────────────────────────────────

static bool matchesSerialPort(const SavedPort& saved, const QString& port)
{
    return saved.type == TabType::Serial && saved.port.compare(port, Qt::CaseInsensitive) == 0;
}

void AppCore::addTab(TabPage* page)
{
    spdlog::debug("AppCore::addTab: type={}, title={}",
                  static_cast<int>(page->tabType()), page->tabTitle().toStdString());

    connect(page, &TabPage::rxBytesChanged, this, &AppCore::onTabRxChanged);
    connect(page, &TabPage::txBytesChanged, this, &AppCore::onTabTxChanged);
    connect(page, &TabPage::statusChanged, this, &AppCore::onTabStatusChanged);

    if (page->tabType() == TabType::Serial) {
        auto* sp = qobject_cast<SerialTabPage*>(page);
        if (sp) {
            const auto& display = ConfigManager::instance().config().display;
            sp->applyLogSettings(display.bufferSize, display.autoScroll);
            for (const auto& saved : ConfigManager::instance().config().savedPorts) {
                if (!matchesSerialPort(saved, sp->portName())) continue;
                sp->setShowTimestamp(saved.showTimestamp);
                sp->setReceiveDisplayMode(saved.receiveMode);
                break;
            }
            auto saveDisplay=[sp]() {
                auto& manager = ConfigManager::instance();
                bool changed = false;
                for (auto& saved : manager.config().savedPorts) {
                    if (!matchesSerialPort(saved, sp->portName()) ||
                        (saved.showTimestamp == sp->showTimestamp() && saved.receiveMode==sp->receiveDisplayMode())) continue;
                    saved.receiveMode=sp->receiveDisplayMode();
                    saved.showTimestamp = sp->showTimestamp();
                    changed = true;
                }
                if (changed)
                    manager.save();
            };
            connect(sp,&SerialTabPage::showTimestampChanged,this,saveDisplay);
            connect(sp,&SerialTabPage::receiveDisplayModeChanged,this,saveDisplay);
            connect(sp, &SerialTabPage::logEntryCreated, this,
                    [this](const LogEntry& entry) {
                if (ipcServer_) ipcServer_->broadcastLog(entry, TabType::Serial);
            });
            connect(sp, &SerialTabPage::commandSent, this, [this, sp](const QVariantMap& command) {
                recordSentCommand(sp->portName(), command);
            });
            connect(sp, &SerialTabPage::rawDataReceived, this,
                    [this](const QByteArray& data, const QString& port,
                           const QString& timestamp) {
                if (ipcServer_ && ipcServer_->clientCount()) ipcServer_->broadcastRawData(data, port, timestamp);
            });
        }
    }

    // 终端 Tab: 连接 dataReceived 信号, 转发到 IPC 订阅客户端
    if (page->tabType() == TabType::CMD || page->tabType() == TabType::SSH) {
        auto* tp = qobject_cast<TerminalTabPage*>(page);
        if (tp) {
            int newTabIndex = tabModel_.count();  // 即将插入的索引
            connect(tp, &TerminalTabPage::dataReceived, this, [this, tp, newTabIndex](const QByteArray& data) {
                if (ipcServer_) {
                    // 查找当前实际索引 (防止 Tab 顺序变化)
                    int idx = -1;
                    for (int i = 0; i < tabModel_.count(); ++i) {
                        if (tabModel_.tabAt(i) == tp) { idx = i; break; }
                    }
                    if (idx >= 0) {
                        ipcServer_->sendTerminalOutput(idx, data, tp->tabType());
                    }
                }
            });
        }
    }

    tabModel_.addTab(page);
    currentTabIdx_ = tabModel_.count() - 1;
    spdlog::debug("AppCore::addTab: tabModel count={}, currentTabIdx={}",
                  tabModel_.count(), currentTabIdx_);
    emit currentTabIndexChanged();
    if (page->tabType() == TabType::Serial)
        emit serialTabCountChanged();
    updateStatus();
    if (!uptimeTimer_->isActive())
        uptimeTimer_->start();
}

void AppCore::removeTab(TabPage* page)
{
    spdlog::debug("AppCore::removeTab: type={}, title={}",
                  static_cast<int>(page->tabType()), page->tabTitle().toStdString());

    // 先断开所有信号, 防止 closeConnection/deleteLater 期间信号触发回调
    disconnect(page, nullptr, this, nullptr);

    if (page->tabType() == TabType::Serial) {
        auto* sp = qobject_cast<SerialTabPage*>(page);
        if (sp) {
            usedPorts_.remove(sp->portName());
            refreshSerialPorts();
        }
    }
    tabConnParams_.remove(page);
    tabConnectTimes_.remove(page);
}

SerialTabPage* AppCore::resolveSerialTab(const QJsonObject& params,
                                         int* tabIndex) const
{
    if (tabIndex) *tabIndex = -1;

    if (params.contains("tab_index")) {
        const int index = params["tab_index"].toInt(-1);
        auto* sp = qobject_cast<SerialTabPage*>(tabModel_.tabAt(index));
        if (sp && tabIndex) *tabIndex = index;
        return sp;
    }

    const QString requestedPort = params["port"].toString().trimmed();
    if (!requestedPort.isEmpty()) {
        for (int i = 0; i < tabModel_.count(); ++i) {
            auto* sp = qobject_cast<SerialTabPage*>(tabModel_.tabAt(i));
            if (sp && QString::compare(sp->portName(), requestedPort,
                                       Qt::CaseInsensitive) == 0) {
                if (tabIndex) *tabIndex = i;
                return sp;
            }
        }
        return nullptr;
    }

    auto* sp = qobject_cast<SerialTabPage*>(tabModel_.tabAt(currentTabIdx_));
    if (sp && tabIndex) *tabIndex = currentTabIdx_;
    return sp;
}

QObject* AppCore::getTabPage(int index)
{
    auto* page = tabModel_.tabAt(index);
    spdlog::debug("AppCore::getTabPage: index={}, page={}", index,
                  page ? page->tabTitle().toStdString() : "null");
    return page;
}

int AppCore::indexOfTabPage(QObject* page) const
{
    for (int i = 0; i < tabModel_.count(); ++i) {
        if (tabModel_.tabAt(i) == page)
            return i;
    }
    return -1;
}

void AppCore::createConnection(int initialPage)
{
    refreshSerialPorts();
    emit wizardRequested(initialPage);
}

void AppCore::showWizard()
{
    createConnection();
}

void AppCore::confirmConnection(const QJsonObject& params)
{
    QString connType = params["type"].toString();
    QString name = params["name"].toString().trimmed();
    spdlog::debug("AppCore::confirmConnection: type={}, name={}", connType.toStdString(), name.toStdString());

    SavedPort sp;
    sp.name = name;

    if (connType == "serial") {
        sp.type = TabType::Serial;
        sp.port = params["port"].toString().trimmed();
        if (sp.port.isEmpty()) return;
        int existingIndex = -1;
        if (resolveSerialTab(QJsonObject{{"port", sp.port}}, &existingIndex)) {
            setCurrentTab(existingIndex);
            return;
        }
        if (!canOpenSerialTab()) return;
        sp.baudrate = params["baud"].toInt(115200);
        sp.databits = static_cast<QSerialPort::DataBits>(params["data_bits"].toInt(8));
        sp.parity = static_cast<QSerialPort::Parity>(params["parity"].toInt(0));
        sp.stopbits = static_cast<QSerialPort::StopBits>(params["stop_bits"].toInt(1));
        sp.flowcontrol=static_cast<QSerialPort::FlowControl>(params["flow_control"].toInt());

        auto* page = new SerialTabPage(this);
        page->setPortName(sp.port);
        addTab(page);
        sp.showTimestamp = page->showTimestamp();
        sp.receiveMode=page->receiveDisplayMode();

        QJsonObject connParams;
        connParams["port"] = sp.port;
        connParams["baud"] = sp.baudrate;
        connParams["data_bits"] = static_cast<int>(sp.databits);
        connParams["parity"] = static_cast<int>(sp.parity);
        connParams["stop_bits"] = static_cast<int>(sp.stopbits);
        connParams["flow_control"]=int(sp.flowcontrol);
        // 先显示"连接中"
        statusText_ = QString::fromUtf8("○ %1 连接中...").arg(sp.port);
        emit statusTextChanged();

        page->connectTo(connParams);

        usedPorts_.insert(sp.port);
        refreshSerialPorts();
        tabConnParams_[page] = connParams;
        tabConnectTimes_[page] = QDateTime::currentDateTime();

    } else if (connType == "terminal") {
        sp.type = TabType::CMD;
        sp.port = params["shell"].toString();
        sp.extra["shell"] = params["shell"].toString();

        QString shell = params["shell"].toString();
        spdlog::debug("AppCore::confirmConnection: creating TerminalTabPage(CMD), shell={}", shell.toStdString());
        auto* page = new TerminalTabPage(TabType::CMD, this);
        addTab(page);

        QJsonObject connParams;
        connParams["shell"] = shell;
        spdlog::debug("AppCore::confirmConnection: calling page->connectTo, view_={}", (void*)nullptr);
        page->connectTo(connParams);

        statusText_ = QString::fromUtf8("○ %1 连接中...").arg(shell);
        emit statusTextChanged();
        tabConnParams_[page] = connParams;
        tabConnectTimes_[page] = QDateTime::currentDateTime();

    } else if (connType == "ssh") {
        sp.type = TabType::SSH;
        sp.extra["host"] = params["host"].toString().trimmed();
        sp.extra["port"] = params["ssh_port"].toInt(22);
        sp.extra["user"] = params["user"].toString().trimmed();
        sp.extra["password"] = params["password"].toString();

        QString host = sp.extra["host"].toString();
        QString user = sp.extra["user"].toString();
        sp.port = params["ssh_port"].toString();

        auto* page = new TerminalTabPage(TabType::SSH, this);
        addTab(page);

        QJsonObject connParams;
        connParams["host"] = host;
        connParams["port"] = sp.extra["port"].toInt(22);
        connParams["user"] = user;
        connParams["password"] = sp.extra["password"].toString();
        page->connectTo(connParams);

        statusText_ = QString::fromUtf8("○ %1@%2 连接中...").arg(user, host);
        emit statusTextChanged();
        tabConnParams_[page] = connParams;
        tabConnectTimes_[page] = QDateTime::currentDateTime();
    } else {
        spdlog::warn("AppCore::confirmConnection: unknown connection type '{}'", connType.toStdString());
        statusText_ = QString::fromUtf8("未知连接类型: %1").arg(connType);
        emit statusTextChanged();
        return;
    }

    // 保存到配置文件
    auto& config = ConfigManager::instance().config();
    config.savedPorts.append(sp);
    ConfigManager::instance().save();
    savedPortModel_.load();

    emit statusTextChanged();
    emit portConfigTextChanged();
    emit uptimeTextChanged();
    refreshSavedPortConnected();
    spdlog::info("Connection created: type={}, name={}", connType.toStdString(), name.toStdString());
}

void AppCore::connectSavedPort(int index)
{
    const auto& ports = ConfigManager::instance().config().savedPorts;
    if (index < 0 || index >= ports.size()) {
        spdlog::warn("AppCore::connectSavedPort: invalid index={}, size={}", index, ports.size());
        return;
    }

    const SavedPort& sp = ports[index];
    spdlog::debug("AppCore::connectSavedPort: index={}, type={}, name={}",
                  index, static_cast<int>(sp.type), sp.name.toStdString());

    // ── 去重: 检查是否已有相同配置的 Tab，有则切换 ──
    for (int i = 0; i < tabModel_.count(); ++i) {
        TabPage* existing = tabModel_.tabAt(i);
        if (!existing || existing->tabType() != sp.type) continue;

        auto it = tabConnParams_.find(existing);
        if (it == tabConnParams_.end()) continue;
        const QJsonObject& cp = it.value();

        bool match = false;
        switch (sp.type) {
        case TabType::Serial:
            match = (cp["port"].toString() == sp.port);
            break;
        case TabType::CMD:
            match = (cp["shell"].toString() == sp.extra["shell"].toString(defaultShell()));
            break;
        case TabType::SSH:
            match = (cp["host"].toString() == sp.extra["host"].toString() &&
                     cp["user"].toString() == sp.extra["user"].toString());
            break;
        default: break;
        }

        if (match) {
            spdlog::info("Tab already exists, switching to index={}", i);
            setCurrentTab(i);
            // 如果 Tab 已断开，重新连接
            if (!existing->isConnected()) {
                existing->connectTo(it.value());
                spdlog::info("Reconnecting tab index={}", i);
            }
            return;
        }
    }

    switch (sp.type) {
    case TabType::Serial: {
        if (!canOpenSerialTab()) return;
        if (isPortUsed(sp.port)) {
            statusText_ = QString::fromUtf8("端口 %1 已连接").arg(sp.port);
            emit statusTextChanged();
            return;
        }

        // 检查端口是否存在于系统中
        bool portExists = false;
        for (const auto& info : QSerialPortInfo::availablePorts()) {
            if (info.portName() == sp.port) {
                portExists = true;
                break;
            }
        }
        if (!portExists) {
            statusText_ = QString::fromUtf8("端口 %1 不存在").arg(sp.port);
            emit statusTextChanged();
            return;
        }

        auto* page = new SerialTabPage(this);
        page->setPortName(sp.port);
        addTab(page);

        QJsonObject connParams;
        connParams["port"] = sp.port;
        connParams["baud"] = sp.baudrate;
        connParams["data_bits"] = static_cast<int>(sp.databits);
        connParams["parity"] = static_cast<int>(sp.parity);
        connParams["stop_bits"] = static_cast<int>(sp.stopbits);
        connParams["flow_control"]=int(sp.flowcontrol);

        // 先显示"连接中"
        statusText_ = QString::fromUtf8("○ %1 连接中...").arg(sp.port);
        emit statusTextChanged();

        page->connectTo(connParams);

        usedPorts_.insert(sp.port);
        refreshSerialPorts();
        tabConnParams_[page] = connParams;
        tabConnectTimes_[page] = QDateTime::currentDateTime();
        break;
    }
    case TabType::CMD: {
        QString shell = sp.extra["shell"].toString(defaultShell());
        auto* page = new TerminalTabPage(TabType::CMD, this);
        addTab(page);

        QJsonObject connParams;
        connParams["shell"] = shell;
        page->connectTo(connParams);

        statusText_ = QString::fromUtf8("● %1").arg(shell);
        tabConnParams_[page] = connParams;
        tabConnectTimes_[page] = QDateTime::currentDateTime();
        break;
    }
    case TabType::SSH: {
        QString host = sp.extra["host"].toString();
        QString user = sp.extra["user"].toString();
        int port = sp.extra["port"].toInt(22);

        auto* page = new TerminalTabPage(TabType::SSH, this);
        addTab(page);

        QJsonObject connParams;
        connParams["host"] = host;
        connParams["port"] = port;
        connParams["user"] = user;
        connParams["password"] = sp.extra["password"].toString();
        page->connectTo(connParams);

        statusText_ = QString::fromUtf8("● %1@%2").arg(user, host);
        tabConnParams_[page] = connParams;
        tabConnectTimes_[page] = QDateTime::currentDateTime();
        break;
    }
    default:
        break;
    }
    emit statusTextChanged();
    emit portConfigTextChanged();
    emit uptimeTextChanged();
}

void AppCore::removeSavedPort(int index)
{
    auto& config = ConfigManager::instance().config();
    if (index < 0 || index >= config.savedPorts.size()) {
        spdlog::warn("AppCore::removeSavedPort: invalid index={}, size={}", index, config.savedPorts.size());
        return;
    }

    spdlog::debug("AppCore::removeSavedPort: index={}, name={}",
                  index, config.savedPorts[index].name.toStdString());

    // 先关闭对应的 Tab
    closeTabForSavedPort(index);

    config.savedPorts.removeAt(index);
    ConfigManager::instance().save();
    savedPortModel_.load();

    spdlog::info("Saved port removed: index={}", index);
}

void AppCore::setCurrentTab(int index)
{
    if (index < 0 || index >= tabModel_.count()) return;
    currentTabIdx_ = index;
    emit currentTabIndexChanged();

    TabPage* page = tabModel_.tabAt(currentTabIdx_);
    if (page) {
        // 恢复当前 tab 的 statusText
        switch (page->tabType()) {
        case TabType::Serial: {
            auto it = tabConnParams_.find(page);
            QString port = it != tabConnParams_.end() ? it.value()["port"].toString() : page->tabTitle();
            statusText_ = QString::fromUtf8("● %1").arg(port);
            break;
        }
        case TabType::CMD: {
            auto it = tabConnParams_.find(page);
            QString shell = it != tabConnParams_.end() ? it.value()["shell"].toString() : page->tabTitle();
            statusText_ = QString::fromUtf8("● %1").arg(shell);
            break;
        }
        case TabType::SSH: {
            auto it = tabConnParams_.find(page);
            QString user = it != tabConnParams_.end() ? it.value()["user"].toString() : "";
            QString host = it != tabConnParams_.end() ? it.value()["host"].toString() : "";
            if (!user.isEmpty() && !host.isEmpty())
                statusText_ = QString::fromUtf8("● %1@%2").arg(user, host);
            else
                statusText_ = QString::fromUtf8("● %1").arg(page->tabTitle());
            break;
        }
        default:
            statusText_ = QString::fromUtf8("● %1").arg(page->tabTitle());
            break;
        }
    }
    updateStatus();
    emit statusTextChanged();
}

void AppCore::closeCurrentTab()
{
    closeTab(currentTabIdx_);
}

void AppCore::closeTab(int index)
{
    if (index < 0 || index >= tabModel_.count()) {
        spdlog::warn("AppCore::closeTab: invalid index={}, count={}", index, tabModel_.count());
        return;
    }

    TabPage* page = tabModel_.tabAt(index);
    const bool removedSerial = page && page->tabType() == TabType::Serial;
    spdlog::debug("AppCore::closeTab: index={}, title={}", index,
                  page ? page->tabTitle().toStdString() : "null");
    if (page) {
        // 1. 断开信号 + 清理引用 (防止回调访问无效状态)
        if (removedSerial && page->isConnected() && ipcServer_ && ipcServer_->clientCount()>0) {
            auto* sp=static_cast<SerialTabPage*>(page);
            ipcServer_->broadcastStatus(sp->portName(),false,{},sp->rxBytes(),sp->txBytes(),0,TabType::Serial);
        }
        removeTab(page);
        // 2. 关闭底层连接
        page->closeConnection();
        // 3. 延迟删除对象 (等当前事件循环完成)
        page->deleteLater();
    }
    // 4. 从模型移除 (触发 QML Repeater 移除 Loader)
    tabModel_.removeTab(index);

    // 5. 调整当前索引 (必须在 removeTab 之后, 确保索引有效)
    if (index < currentTabIdx_)
        --currentTabIdx_;
    else if (currentTabIdx_ >= tabModel_.count())
        currentTabIdx_ = tabModel_.count() - 1;
    spdlog::debug("AppCore::closeTab: after close, count={}, currentTabIdx={}",
                  tabModel_.count(), currentTabIdx_);
    emit currentTabIndexChanged();
    if (removedSerial)
        emit serialTabCountChanged();
    updateStatus();
    if (tabModel_.count() == 0 && uptimeTimer_->isActive())
        uptimeTimer_->stop();
}

void AppCore::openSettings()
{
    emit settingsRequested();
    statusText_ = QString::fromUtf8("● 设置");
    emit statusTextChanged();
}

void AppCore::openAbout()
{
    // 仅发出信号让 QML 的 AboutDialog 处理显示
    // 移除 QMessageBox::about 调用，避免双重弹窗和 QWidget 依赖
    emit aboutRequested();
}

static QString normalizedLogFontColor(const QString& value)
{
    const QColor color = QColor::fromString(value);
    return color.isValid() ? color.name(QColor::HexRgb) : QString();
}

QStringList AppCore::rates() const {return ConfigManager::instance().config().display.rates;}

bool AppCore::saveRates(QStringList values)
{
    QStringList valid;
    for (const auto& s:values) {
        if (s.toInt()<=0 || valid.contains(QString::number(s.toInt()))) return false;
        valid.append(QString::number(s.toInt()));
    }
    if (valid.isEmpty()) return false;
    auto& m=ConfigManager::instance();
    auto before=rates();
    m.config().display.rates=valid;
    if (!m.save()) {m.config().display.rates=before;return false;}
    emit ratesChanged();
    return true;
}

QString AppCore::timestampColor() const
{
    return normalizedLogFontColor(ConfigManager::instance().config().display.timestampColor);
}

QString AppCore::logFontColor() const
{
    return normalizedLogFontColor(ConfigManager::instance().config().display.logFontColor);
}

bool AppCore::saveSettings(const QVariantMap& settings)
{
    auto& manager = ConfigManager::instance();
    auto& display = manager.config().display;
    const DisplayConfig previous = display;
    const QString theme = settings.value("theme", display.theme).toString();
    const QString format = settings.value("exportFormat", display.exportFormat).toString();
    display.theme = theme == "light" ? "light" : "dark";
    display.fontSize = qBound(10, settings.value("fontSize", display.fontSize).toInt(), 36);
    display.timestampColor=normalizedLogFontColor(settings.value("timestampColor",display.timestampColor).toString());
    display.bufferSize = qBound(100, settings.value("maxLogLines", display.bufferSize).toInt(), 1000000);
    display.maxSerialTabs = qBound(1, settings.value("maxSerialTabs", display.maxSerialTabs).toInt(), serialTabLimit());
    display.autoScroll = settings.value("autoScroll", display.autoScroll).toBool();
    display.logFontColor = normalizedLogFontColor(settings.value("logFontColor", display.logFontColor).toString());
    display.autoCheckUpdate = settings.value("autoCheckUpdate", display.autoCheckUpdate).toBool();
    display.exportFormat = format == "text" ? "text" : "json";
    if (!manager.save()) {
        display = previous;
        return false;
    }

    for (int i = 0; i < tabModel_.count(); ++i) {
        if (auto* page = qobject_cast<SerialTabPage*>(tabModel_.tabAt(i)))
            page->applyLogSettings(display.bufferSize, display.autoScroll);
    }
    if (previous.timestampColor!=display.timestampColor || normalizedLogFontColor(previous.logFontColor) != display.logFontColor)
        emit logFontColorChanged();
    if (previous.maxSerialTabs != display.maxSerialTabs)
        emit maxSerialTabsChanged();
    return true;
}

static QVariantMap settingsMap(const DisplayConfig& display)
{
    return {
        {"theme", display.theme},
        {"fontSize", display.fontSize},
        {"timestampColor", normalizedLogFontColor(display.timestampColor)},
        {"logFontColor", normalizedLogFontColor(display.logFontColor)},
        {"maxLogLines", qBound(100, display.bufferSize, 1000000)},
        {"maxSerialTabs", display.maxSerialTabs},
        {"autoScroll", display.autoScroll},
        {"hexMode", display.hexMode},
        {"showTimestamp", display.showTimestamp},
        {"autoReconnect", display.autoReconnect},
        {"autoCheckUpdate", display.autoCheckUpdate},
        {"exportFormat", display.exportFormat}
    };
}

QVariantMap AppCore::loadSettings() const
{
    return settingsMap(ConfigManager::instance().config().display);
}

QVariantMap AppCore::defaultSettings() const
{
    return settingsMap(DisplayConfig{});
}

QString AppCore::currentVersion() const
{
    return QString("v%1").arg(QCoreApplication::applicationVersion());
}

void AppCore::cancelCheck()
{
    checker_.cancel();
}

QString AppCore::restartWarning() const
{
    QStringList ports;
    int running=0;
    for (int i=0;i<tabModel_.count();++i) {
        if (auto* page=qobject_cast<SerialTabPage*>(tabModel_.tabAt(i))) {
            if (page->isConnected()) ports<<page->portName();
            if (page->sending()) ++running;
        }
    }
    return (ports.isEmpty()?QString():ports.join("、")+" 将断开。")+
        QString("将停止 %1 个定时发送任务并退出所有会话，CLI 监听会结束。请先保存日志。重启后不会自动发送。").arg(running);
}

void AppCore::checkUpdate(bool userRequested)
{
    if (updater_.busy()) {
        if (userRequested) emit updateCheckResult(updater_.state());
        return;
    }
    checker_.check(userRequested);
}


void AppCore::loadTabContent(int index, QObject* container)
{
    Q_UNUSED(index);
    Q_UNUSED(container);
    // Phase 3: QML Loader 按 tabType 自动加载
    // TabPage 引用通过 getTabPage() 获取
}

QString AppCore::formatUptime(qint64 seconds) const
{
    int h = seconds / 3600;
    int m = (seconds % 3600) / 60;
    int s = seconds % 60;
    return QString::fromUtf8("运行 %1:%2:%3")
        .arg(h, 2, 10, QLatin1Char('0'))
        .arg(m, 2, 10, QLatin1Char('0'))
        .arg(s, 2, 10, QLatin1Char('0'));
}

void AppCore::updateStatus()
{
    TabPage* page = tabModel_.tabAt(currentTabIdx_);
    hasActiveTab_ = (page != nullptr);

    if (page) {
        rxBytesText_ = QString("RX: %1").arg(page->rxBytes());
        txBytesText_ = QString("TX: %1").arg(page->txBytes());

        // 端口配置文本
        auto it = tabConnParams_.find(page);
        if (it != tabConnParams_.end()) {
            const QJsonObject& cp = it.value();
            if (page->tabType() == TabType::Serial) {
                int baud = cp["baud"].toInt(115200);
                int dataBits = cp["data_bits"].toInt(8);
                int parity = cp["parity"].toInt(0);
                int stopBits = cp["stop_bits"].toInt(1);
                const char* parityChars[] = {"N", "O", "E"};
                const char* parityStr = (parity >= 0 && parity <= 2) ? parityChars[parity] : "N";
                portConfigText_ = QString("%1 %2%3%4")
                    .arg(baud).arg(dataBits).arg(parityStr).arg(stopBits);
            } else {
                portConfigText_ = "";
            }
        } else {
            portConfigText_ = "";
        }

        // 运行时长
        auto itt = tabConnectTimes_.find(page);
        if (itt != tabConnectTimes_.end()) {
            qint64 elapsed = itt.value().secsTo(QDateTime::currentDateTime());
            uptimeText_ = formatUptime(elapsed);
        } else {
            uptimeText_ = "";
        }
    } else {
        rxBytesText_ = "RX: 0";
        txBytesText_ = "TX: 0";
        portConfigText_ = "";
        uptimeText_ = "";
        statusText_ = QString::fromUtf8("就绪");
    }

    emit hasActiveTabChanged();
    emit rxBytesTextChanged();
    emit txBytesTextChanged();
    emit portConfigTextChanged();
    emit uptimeTextChanged();
    if (!hasActiveTab_)
        emit statusTextChanged();
}

// ── Tab 回调 ──────────────────────────────────────────────

void AppCore::onTabRxChanged(qint64 bytes)
{
    // 仅当信号来自当前 Tab 时才更新状态栏，避免多 Tab 场景下显示错乱
    TabPage* page = qobject_cast<TabPage*>(sender());
    if (page && page == tabModel_.tabAt(currentTabIdx_)) {
        rxBytes_ = bytes;
        emit rxBytesTextChanged();
    }
}

void AppCore::onTabTxChanged(qint64 bytes)
{
    // 仅当信号来自当前 Tab 时才更新状态栏
    TabPage* page = qobject_cast<TabPage*>(sender());
    if (page && page == tabModel_.tabAt(currentTabIdx_)) {
        txBytes_ = bytes;
        emit txBytesTextChanged();
    }
}

void AppCore::onTabStatusChanged(bool connected)
{
    // 根据当前 Tab 的连接状态更新状态栏文本
    TabPage* page = qobject_cast<TabPage*>(sender());
    if (!page) return;

    // IPC 广播: 状态变更
    if (ipcServer_ && ipcServer_->clientCount() > 0) {
        SerialConfig cfg;
        QString port = page->tabTitle();
        if (page->tabType() == TabType::Serial) {
            auto* sp = qobject_cast<SerialTabPage*>(page);
            if (sp) {
                port = sp->portName();
            }
        }
        qint64 uptime = 0;
        auto itt = tabConnectTimes_.find(page);
        if (itt != tabConnectTimes_.end())
            uptime = itt.value().secsTo(QDateTime::currentDateTime());
        ipcServer_->broadcastStatus(port, connected, cfg,
                                    page->rxBytes(), page->txBytes(), uptime,
                                    page->tabType());
    }

    if (page->tabType() == TabType::Serial) {
        auto it = tabConnParams_.find(page);
        QString port = it != tabConnParams_.end() ? it.value()["port"].toString() : page->tabTitle();
        if (connected) {
            statusText_ = QString::fromUtf8("● %1").arg(port);
        } else {
            statusText_ = QString::fromUtf8("○ %1 已断开").arg(port);
        }
        emit statusTextChanged();
    }

    updateStatus();
    refreshSavedPortConnected();
}

void AppCore::onIpcCommand(const QString& clientId, const QString& cmd,
                           const QJsonObject& params, const QString& reqId)
{
    QJsonObject data;
    TabPage* page = tabModel_.tabAt(currentTabIdx_);

    // ── 无状态命令 ──
    if (cmd == "activate_window") {
        if (QWindow* w = QGuiApplication::focusWindow()) {
            w->requestActivate();
        } else if (!QGuiApplication::topLevelWindows().isEmpty()) {
            QGuiApplication::topLevelWindows().first()->requestActivate();
        }
        return;
    }

    if (cmd == "list_ports") {
        QJsonArray ports;
        for (const auto& info : QSerialPortInfo::availablePorts()) {
            QJsonObject port;
            port["name"] = info.portName();
            port["description"] = info.description();
            port["manufacturer"] = info.manufacturer();
            // 标记有厂商信息的物理设备为推荐
            port["recommended"] = !info.manufacturer().isEmpty();
            ports.append(port);
        }
        data["ports"] = ports;
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    // ── Tab 管理命令 (新增) ──

    if (cmd == "list_tabs") {
        QJsonArray tabs;
        for (int i = 0; i < tabModel_.count(); ++i) {
            TabPage* t = tabModel_.tabAt(i);
            if (!t) continue;
            QJsonObject tab;
            tab["index"] = i;
            tab["type"] = tabTypeToString(t->tabType());
            tab["title"] = t->tabTitle();
            tab["connected"] = t->isConnected();
            tab["is_current"] = (i == currentTabIdx_);
            tabs.append(tab);
        }
        data["tabs"] = tabs;
        data["current_index"] = currentTabIdx_;
        data["count"] = tabModel_.count();
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    if (cmd == "switch_tab") {
        int index = params["index"].toInt(-1);
        if (index < 0 || index >= tabModel_.count()) {
            data["message"] = QString("Invalid tab index: %1").arg(index);
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        setCurrentTab(index);
        data["message"] = QString("Switched to tab %1").arg(index);
        data["current_index"] = currentTabIdx_;
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    if (cmd == "close_tab") {
        int index = params["index"].toInt(currentTabIdx_);
        if (index < 0 || index >= tabModel_.count()) {
            data["message"] = QString("Invalid tab index: %1").arg(index);
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        closeTab(index);
        data["message"] = QString("Tab %1 closed").arg(index);
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    // create_tab: 创建 CMD/SSH 终端 Tab
    if (cmd == "create_tab") {
        QString type = params["type"].toString().toLower();
        QJsonObject connParams;

        if (type == "cmd" || type == "terminal") {
            QString shell = params.value("shell").toString(defaultShell());
            connParams["shell"] = shell;
            auto* tp = new TerminalTabPage(TabType::CMD, this);
            addTab(tp);
            tp->connectTo(connParams);
            tabConnParams_[tp] = connParams;
            tabConnectTimes_[tp] = QDateTime::currentDateTime();

            // 写入已保存会话列表 ("我的会话")
            SavedPort sp;
            sp.type = TabType::CMD;
            sp.port = shell;
            sp.extra["shell"] = shell;
            sp.name.clear();  // summary 显示为 shell 名
            saveSessionPort(sp);

            data["message"] = QString("Terminal tab created: %1").arg(shell);
            data["tab_index"] = tabModel_.count() - 1;
            data["tab_type"] = tabTypeToString(TabType::CMD);
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }

        if (type == "ssh") {
            QString host = params.value("host").toString();
            int port = params.value("port").toInt(22);
            QString user = params.value("user").toString();
            if (host.isEmpty()) {
                data["message"] = "SSH requires 'host' parameter";
                ipcServer_->sendResponse(clientId, reqId, false, data);
                return;
            }
            connParams["host"] = host;
            connParams["port"] = port;
            connParams["user"] = user;
            connParams["password"] = params.value("password").toString();

            auto* tp = new TerminalTabPage(TabType::SSH, this);
            addTab(tp);
            tp->connectTo(connParams);
            tabConnParams_[tp] = connParams;
            tabConnectTimes_[tp] = QDateTime::currentDateTime();

            // 写入已保存会话列表 ("我的会话")
            SavedPort sp;
            sp.type = TabType::SSH;
            sp.extra["host"] = host;
            sp.extra["port"] = port;
            sp.extra["user"] = user;
            sp.extra["password"] = connParams["password"].toString();
            sp.port = QString::number(port);
            sp.name.clear();
            saveSessionPort(sp);

            data["message"] = QString("SSH tab created: %1@%2:%3").arg(user, host).arg(port);
            data["tab_index"] = tabModel_.count() - 1;
            data["tab_type"] = tabTypeToString(TabType::SSH);
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }

        data["message"] = QString("Unknown tab type: %1 (use cmd/ssh)").arg(type);
        ipcServer_->sendResponse(clientId, reqId, false, data);
        return;
    }

    // 终端输出订阅
    if (cmd == "subscribe_tab") {
        int index = params["index"].toInt(-1);
        if (index < 0 || index >= tabModel_.count()) {
            data["message"] = QString("Invalid tab index: %1").arg(index);
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        ipcServer_->subscribeTab(clientId, index);
        data["message"] = QString("Subscribed to tab %1").arg(index);
        data["tab_index"] = index;
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    if (cmd == "unsubscribe_tab") {
        ipcServer_->unsubscribeTab(clientId);
        data["message"] = "Unsubscribed";
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    // 终端输入: 向指定 Tab (默认当前) 的终端发送原始数据
    if (cmd == "terminal_input") {
        int index = params.value("tab_index").toInt(currentTabIdx_);
        if (index < 0 || index >= tabModel_.count()) {
            data["message"] = QString("Invalid tab index: %1").arg(index);
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        TabPage* target = tabModel_.tabAt(index);
        auto* tp = qobject_cast<TerminalTabPage*>(target);
        if (!tp) {
            data["message"] = QString("Tab %1 is not a terminal tab").arg(index);
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        // data 字段: 优先用 base64 (保留原始字节), 否则用 text 字符串
        QByteArray input;
        if (params.contains("data")) {
            input = QByteArray::fromBase64(params["data"].toString().toLatin1());
        } else if (params.contains("text")) {
            input = params["text"].toString().toUtf8();
        }
        if (input.isEmpty()) {
            data["message"] = "No input data provided (use 'data' base64 or 'text')";
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        tp->writeRawInput(input);
        data["message"] = QString("Sent %1 bytes to tab %2").arg(input.size()).arg(index);
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    if (cmd == "get_status") {
        int targetIndex = -1;
        auto* sp = resolveSerialTab(params, &targetIndex);
        if ((params.contains("port") || params.contains("tab_index")) && !sp) {
            data["message"] = "Requested serial port/tab was not found";
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        TabPage* target = sp ? static_cast<TabPage*>(sp) : page;
        if (sp && params["wait_rx"].toBool()) {
            data["wait_rx"]=true;
        }
        data["connected"] = target ? target->isConnected() : false;
        data["rx_bytes"] = target ? target->rxBytes() : 0;
        data["tx_bytes"] = target ? target->txBytes() : 0;
        data["buffer_size"] = sp ? sp->bufferSize() : 0;
        if (target) {
            data["port"] = sp ? sp->portName() : target->tabTitle();
            data["tab_type"] = tabTypeToString(target->tabType());
            data["tab_index"] = sp ? targetIndex : currentTabIdx_;
        }
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    if (cmd == "clear" || cmd == "clear_logs") {
        int targetIndex = -1;
        auto* sp = resolveSerialTab(params, &targetIndex);
        if ((params.contains("port") || params.contains("tab_index")) && !sp) {
            data["message"] = "Requested serial port/tab was not found";
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }
        TabPage* target = sp ? static_cast<TabPage*>(sp) : page;
        if (target) target->clearContent();
        data["message"] = "Logs cleared";
        if (sp) {
            data["port"] = sp->portName();
            data["tab_index"] = targetIndex;
        }
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    // ── 需要活动串口 Tab 的命令 ──
    // CLI 新连接与 GUI 共用串口工作区上限。
    if (cmd == "connect") {
        const QString port = params["port"].toString().trimmed();
        if (port.isEmpty() || resolveSerialTab(QJsonObject{{"port", port}})) {
            ipcServer_->sendResponse(clientId, reqId, false,
                                     QJsonObject{{"error", "Serial port is empty or already open"}});
            return;
        }
        if (serialTabCount() >= maxSerialTabs()) {
            ipcServer_->sendResponse(clientId, reqId, false,
                                     QJsonObject{{"error", QStringLiteral("At most %1 serial sessions can be open")
                                                               .arg(maxSerialTabs())}});
            return;
        }
        int baud = params["baudrate"].toInt(115200);
        QJsonObject c;
        c["port"] = port;
        c["baud"] = baud;
        c["data_bits"] = params.value("data_bits").toInt(8);
        c["parity"] = params.value("parity").toInt(0);
        c["stop_bits"] = params.value("stop_bits").toInt(1);

        auto* sp = new SerialTabPage(this);
        sp->setPortName(port);
        addTab(sp);
        usedPorts_.insert(port);
        refreshSerialPorts();
        tabConnParams_[sp] = c;
        tabConnectTimes_[sp] = QDateTime::currentDateTime();
        sp->connectTo(c);

        // 写入已保存会话列表 ("我的会话"), 与 GUI 向导行为一致
        SavedPort spEntry;
        spEntry.type = TabType::Serial;
        spEntry.port = port;
        spEntry.baudrate = baud;
        spEntry.databits = static_cast<QSerialPort::DataBits>(c["data_bits"].toInt(8));
        spEntry.parity = static_cast<QSerialPort::Parity>(c["parity"].toInt(0));
        spEntry.stopbits = static_cast<QSerialPort::StopBits>(c["stop_bits"].toInt(1));
        spEntry.name.clear();  // summary 显示为端口名
        spEntry.showTimestamp = sp->showTimestamp();
        spEntry.receiveMode=sp->receiveDisplayMode();
        saveSessionPort(spEntry);

        data["message"] = "Connecting...";
        data["tab_index"] = currentTabIdx_;
        data["tab_type"] = tabTypeToString(TabType::Serial);
        ipcServer_->sendResponse(clientId, reqId, true, data);
        return;
    }

    if (cmd == "send_text" || cmd == "send_hex" || cmd == "send_file" ||
        cmd == "disconnect" ||
        cmd == "get_logs" || cmd == "get_hci" || cmd == "set_filter" || cmd == "export_logs" ||
        cmd == "pause" || cmd == "resume") {

        int targetIndex = -1;
        auto* sp = resolveSerialTab(params, &targetIndex);
        if (!sp) {
            data["message"] = params["port"].toString().isEmpty()
                ? "No active serial tab"
                : QString("Serial port not found: %1").arg(params["port"].toString());
            ipcServer_->sendResponse(clientId, reqId, false, data);
            return;
        }

        if (cmd == "send_text") {
            QString text = params["data"].toString();
            qint64 sent = sp->sendText(text, params["append"].toString("CRLF"), QStringLiteral("CLI"));
            data["sent_bytes"] = sent;
            data["message"] = sent > 0 ? "Sent" : "Serial port is not connected";
            ipcServer_->sendResponse(clientId, reqId, sent > 0, data);
            return;
        }

        if (cmd == "send_hex") {
            QString hexStr = params["data"].toString();
            qint64 sent = sp->sendHex(hexStr, QStringLiteral("CLI"));
            data["sent_bytes"] = sent;
            data["message"] = sent > 0 ? "HEX sent" : "Serial port is not connected";
            ipcServer_->sendResponse(clientId, reqId, sent > 0, data);
            return;
        }

        if (cmd == "send_file") {
            // CLI 发送 Base64 编码的文件内容
            QString b64 = params["data"].toString();
            QByteArray raw = QByteArray::fromBase64(b64.toLatin1());
            qint64 sent = sp->sendRaw(raw);
            data["sent_bytes"] = sent;
            data["message"] = QString("Sent %1 of %2 bytes").arg(sent).arg(raw.size());
            ipcServer_->sendResponse(clientId, reqId, sent == raw.size(), data);
            return;
        }

        if (cmd == "disconnect") {
            sp->closeConnection();
            data["message"] = "Disconnected";
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }

        if (cmd == "get_hci") {
            ipcServer_->sendResponse(clientId, reqId, true, sp->recentHci(params["count"].toInt(100)));
            return;
        }
        if (cmd == "get_logs") {
            int count = params["count"].toInt(100);
            QJsonArray entries = sp->getRecentLogs(qMin(count, 500));
            data["total_count"] = sp->bufferSize();
            data["returned_count"] = entries.size();
            data["entries"] = entries;
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }

        if (cmd == "set_filter") {
            QString kw = params["keyword"].toString();
            sp->setFilter(kw);
            data["message"] = "Filter set";
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }

        if (cmd == "export_logs") {
            QString path = params["file_path"].toString();
            sp->exportContent(path);
            data["message"] = QString("Exported to %1").arg(path);
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }

        if (cmd == "pause") {
            sp->setPaused(true);
            data["message"] = "Log paused";
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }

        if (cmd == "resume") {
            sp->setPaused(false);
            data["message"] = "Log resumed";
            ipcServer_->sendResponse(clientId, reqId, true, data);
            return;
        }
    }

    ipcServer_->sendResponse(clientId, reqId, false, data);
}

// ── Tab 右键菜单操作 ──────────────────────────────────────

void AppCore::renameTab(int index, const QString& name)
{
    TabPage* page = tabModel_.tabAt(index);
    if (!page) return;
    QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return;
    page->setTabTitle(trimmed);
    // 触发 TabModel 数据更新 (标题角色)
    QModelIndex idx = tabModel_.index(index);
    emit tabModel_.dataChanged(idx, idx, {TabModel::TitleRole});
    spdlog::info("Tab renamed: index={}, name={}", index, trimmed.toStdString());
}

void AppCore::toggleConnection(int index)
{
    TabPage* page = tabModel_.tabAt(index);
    if (!page) return;

    if (page->isConnected()) {
        page->closeConnection();
        spdlog::info("Connection toggled off: index={}", index);
    } else {
        // 重新连接: 使用保存的连接参数
        auto it = tabConnParams_.find(page);
        if (it != tabConnParams_.end()) {
            page->connectTo(it.value());
            spdlog::info("Connection toggled on: index={}", index);
        }
    }
}

int AppCore::findSavedPortForTab(int index) const
{
    TabPage* page = tabModel_.tabAt(index);
    if (!page) return -1;

    auto it = tabConnParams_.constFind(page);
    if (it == tabConnParams_.constEnd()) return -1;
    const QJsonObject& cp = it.value();

    const auto& ports = ConfigManager::instance().config().savedPorts;
    for (int i = 0; i < ports.size(); ++i) {
        const SavedPort& sp = ports[i];
        if (sp.type != page->tabType()) continue;

        bool match = false;
        switch (sp.type) {
        case TabType::Serial:
            match = (cp["port"].toString() == sp.port);
            break;
        case TabType::CMD:
            match = (cp["shell"].toString() == sp.extra["shell"].toString(defaultShell()));
            break;
        case TabType::SSH:
            match = (cp["host"].toString() == sp.extra["host"].toString() &&
                     cp["user"].toString() == sp.extra["user"].toString());
            break;
        default: break;
        }
        if (match) return i;
    }
    return -1;
}

void AppCore::deleteSavedPortForTab(int index)
{
    int savedIdx = findSavedPortForTab(index);
    if (savedIdx >= 0) {
        removeSavedPort(savedIdx);
        spdlog::info("Saved port deleted for tab: index={}, savedIdx={}", index, savedIdx);
    }
}

// Empty on success. Report persistence errors before disturbing a live port.
QString AppCore::reconfigureTab(int index, const QJsonObject& newParams)
{
    auto* page = qobject_cast<SerialTabPage*>(tabModel_.tabAt(index));
    if (!page) return QStringLiteral("串口会话已关闭");

    const QString port = newParams["port"].toString().trimmed();
    const int baud = newParams["baud"].toInt();
    const int bits = newParams["data_bits"].toInt();
    const int parity = newParams["parity"].toInt(-1);
    const int stop = newParams["stop_bits"].toInt();
    const int flow = newParams["flow_control"].toInt(-1);
    if (port.isEmpty() || baud <= 0 || bits < 5 || bits > 8 ||
        parity < 0 || parity == 1 || parity > 5 || stop < 1 || stop > 3 || flow < 0 || flow > 2)
        return QStringLiteral("请检查串口参数");
    if (auto* other = resolveSerialTab(QJsonObject{{"port", port}}); other && other != page)
        return QStringLiteral("该串口已在其他会话打开");

    const int savedIdx = findSavedPortForTab(index);
    if (savedIdx >= 0) {
        auto& manager = ConfigManager::instance();
        SavedPort sp = manager.config().savedPorts[savedIdx];
        sp.port = port;
        sp.baudrate = baud;
        sp.databits = static_cast<QSerialPort::DataBits>(bits);
        sp.parity = static_cast<QSerialPort::Parity>(parity);
        sp.stopbits = static_cast<QSerialPort::StopBits>(stop);
        sp.flowcontrol = static_cast<QSerialPort::FlowControl>(flow);
        sp.showTimestamp = page->showTimestamp();
        sp.receiveMode = page->receiveDisplayMode();
        if (!manager.updateSavedPort(savedIdx, sp))
            return QStringLiteral("无法保存串口配置，请检查文件权限");
    }

    // Close any worker still retrying the old port. An offline tab stays offline.
    const bool wasConnected = page->isConnected();
    page->closeConnection();
    const QString oldPort = page->portName();
    auto params = newParams;
    params["port"] = port;
    page->updateConnParams(params);
    tabConnParams_[page] = params;
    if (oldPort != port) {
        usedPorts_.remove(oldPort);
        usedPorts_.insert(port);
        page->setPortName(port);
        refreshSerialPorts();
    }
    if (savedIdx >= 0) savedPortModel_.load();
    refreshSavedPortConnected();
    updateStatus();

    if (wasConnected) {
        tabConnectTimes_[page] = QDateTime::currentDateTime();
        page->insertSeparator(QStringLiteral("--- 正在重连 @ %1 ---").arg(page->serialConfigText()));
        page->reconnect();
    }
    return {};
}

// ── 会话列表右键菜单操作 ──────────────────────────────────

int AppCore::findTabForSavedPort(int savedIndex) const
{
    const auto& ports = ConfigManager::instance().config().savedPorts;
    if (savedIndex < 0 || savedIndex >= ports.size()) return -1;

    const SavedPort& sp = ports[savedIndex];
    for (int i = 0; i < tabModel_.count(); ++i) {
        TabPage* page = tabModel_.tabAt(i);
        if (!page || page->tabType() != sp.type) continue;

        auto it = tabConnParams_.constFind(page);
        if (it == tabConnParams_.constEnd()) continue;
        const QJsonObject& cp = it.value();

        bool match = false;
        switch (sp.type) {
        case TabType::Serial:
            match = (cp["port"].toString() == sp.port);
            break;
        case TabType::CMD:
            match = (cp["shell"].toString() == sp.extra["shell"].toString(defaultShell()));
            break;
        case TabType::SSH:
            match = (cp["host"].toString() == sp.extra["host"].toString() &&
                     cp["user"].toString() == sp.extra["user"].toString());
            break;
        default: break;
        }
        if (match) return i;
    }
    return -1;
}

void AppCore::toggleSavedPort(int savedIndex)
{
    int tabIdx = findTabForSavedPort(savedIndex);
    if (tabIdx >= 0) {
        // Tab 已存在, 切换连接状态
        toggleConnection(tabIdx);
    } else {
        // Tab 不存在, 创建并连接
        connectSavedPort(savedIndex);
    }
}

void AppCore::closeTabForSavedPort(int savedIndex)
{
    int tabIdx = findTabForSavedPort(savedIndex);
    if (tabIdx >= 0) {
        closeTab(tabIdx);
    }
}

void AppCore::renameSavedPort(int savedIndex, const QString& name)
{
    auto& config = ConfigManager::instance().config();
    if (savedIndex < 0 || savedIndex >= config.savedPorts.size()) return;
    QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return;

    config.savedPorts[savedIndex].name = trimmed;
    ConfigManager::instance().save();
    savedPortModel_.load();

    // 如果对应的 Tab 已打开, 也重命名 Tab
    int tabIdx = findTabForSavedPort(savedIndex);
    if (tabIdx >= 0) {
        renameTab(tabIdx, trimmed);
    }
    spdlog::info("Saved port renamed: index={}, name={}", savedIndex, trimmed.toStdString());
}
