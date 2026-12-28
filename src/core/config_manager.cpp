#include "config_manager.h"
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <spdlog/spdlog.h>

static const QString quickCommandsSchema = QStringLiteral("serial-console-quick-commands");
static constexpr int quickCommandsVersion = 1;

static QString historyPortKey(const QString& port)
{
#ifdef Q_OS_WIN
    return port.trimmed().toUpper();
#else
    return port.trimmed();
#endif
}

QVariantList SendConfig::recordsForPort(const QString& port) const
{
    return portHistory.value(historyPortKey(port)).toList();
}

void SendConfig::addRecord(const QString& port, const QVariantMap& record)
{
    const QString key = historyPortKey(port);
    if (key.isEmpty())
        return;

    QVariantList records = portHistory.value(key).toList();
    records.prepend(record);
    if (records.size() > historyLimit)
        records.resize(historyLimit);
    portHistory.insert(key, records);
}

void SendConfig::setHistoryLimit(int limit)
{
    historyLimit = qBound(1, limit, MaxHistoryLimit);
    for (auto it = portHistory.begin(); it != portHistory.end(); ++it) {
        QVariantList records = it.value().toList();
        if (records.size() > historyLimit) {
            records.resize(historyLimit);
            it.value() = records;
        }
    }
}

QString SendConfig::normalizeQuickCommand(const QVariantMap& command, QVariantMap& normalized)
{
    const QString name = command.value("name").toString().trimmed();
    const QString format = command.value("format").toString();
    QString payload = command.value("payload").toString();
    QString ending = command.value("ending").toString();

    if (name.isEmpty())
        return QObject::tr("请输入命令名称。");

    if (format == "hex") {
        static const QRegularExpression whitespace(QStringLiteral("\\s+"));
        static const QRegularExpression nonHex(QStringLiteral("[^0-9A-Fa-f]"));
        payload.remove(whitespace);
        if (payload.isEmpty() || payload.size() % 2 != 0 || nonHex.match(payload).hasMatch())
            return QObject::tr("HEX 内容须由成对的十六进制字符组成。");
        payload = QString::fromLatin1(QByteArray::fromHex(payload.toLatin1()).toHex(' ').toUpper());
        ending = QStringLiteral("NONE");
    } else if (format != "text" || SerialEngine::normalizeAppend(ending) != ending) {
        return QObject::tr("请选择有效的发送格式和行尾。");
    } else if (payload.isEmpty() && ending == "NONE") {
        return QObject::tr("请输入要发送的内容。");
    }

    normalized = {
        {"name", name}, {"format", format}, {"payload", payload}, {"ending", ending},
        {"note", command.value("note").toString().trimmed()}
    };
    return {};
}

QString SendConfig::importQuickCommands(const QJsonDocument& document)
{
    const QJsonObject root = document.object();
    if (root.value("schema").toString() != quickCommandsSchema)
        return QObject::tr("请选择串口调试平台导出的快捷命令文件。");
    if (root.value("version").toInt(-1) != quickCommandsVersion)
        return QObject::tr("此快捷命令文件的版本暂不支持。");
    if (!root.value("commands").isArray())
        return QObject::tr("文件缺少有效的快捷命令列表。");

    const QJsonArray list = root.value("commands").toArray();
    if (list.isEmpty())
        return QObject::tr("文件中没有可导入的快捷命令。");

    QVariantList imported;
    imported.reserve(list.size());
    for (qsizetype index = 0; index < list.size(); ++index) {
        const QJsonObject command = list.at(index).toObject();
        if (!command.value("name").isString() || !command.value("format").isString() ||
            !command.value("payload").isString() || !command.value("ending").isString() ||
            (command.contains("note") && !command.value("note").isString())) {
            return QObject::tr("第 %1 条快捷命令的字段缺失或不是文本。").arg(index + 1);
        }
        if (command.value("format").toString() == "hex" &&
            command.value("ending").toString() != "NONE") {
            return QObject::tr("第 %1 条快捷命令是 HEX，行尾须为 NONE。").arg(index + 1);
        }

        QVariantMap record;
        const QString issue = normalizeQuickCommand(command.toVariantMap(), record);
        if (!issue.isEmpty())
            return QObject::tr("第 %1 条快捷命令有误。%2").arg(index + 1).arg(issue);
        record.insert("uid", QUuid::createUuid().toString(QUuid::WithoutBraces));
        imported.append(record);
    }

    quickCommands.append(imported);
    return {};
}

QString SendConfig::exportQuickCommands(const QStringList& ids, QJsonDocument& document) const
{
    if (ids.isEmpty())
        return QObject::tr("请选择要导出的快捷命令。");

    QSet<QString> remaining(ids.cbegin(), ids.cend());
    QJsonArray exported;
    for (const QVariant& value : quickCommands) {
        const QVariantMap command = value.toMap();
        if (!remaining.remove(command.value("uid").toString()))
            continue;

        QVariantMap record;
        const QString issue = normalizeQuickCommand(command, record);
        if (!issue.isEmpty())
            return QObject::tr("无法导出「%1」。%2").arg(command.value("name").toString(), issue);
        exported.append(QJsonObject::fromVariantMap(record));
    }
    if (!remaining.isEmpty())
        return QObject::tr("选中的快捷命令已变化，请重新勾选。");

    document = QJsonDocument(QJsonObject{
        {"schema", quickCommandsSchema}, {"version", quickCommandsVersion}, {"commands", exported}
    });
    return {};
}

ConfigManager& ConfigManager::instance()
{
    static ConfigManager inst;
    return inst;
}

QString ConfigManager::defaultConfigPath() const
{
    QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir dir(appData);
    if (!dir.exists()) {
        dir.mkpath(".");
    }
    return dir.filePath("config.json");
}

bool ConfigManager::load(const QString& path)
{
    if (!path.isEmpty()) {
        configPath_ = path;
    } else {
        configPath_ = defaultConfigPath();
    }

    QFile file(configPath_);
    if (!file.exists()) {
        spdlog::info("Config file not found at {}, using defaults", configPath_.toStdString());
        return false;
    }

    if (!file.open(QIODevice::ReadOnly)) {
        spdlog::warn("Cannot open config file: {}", configPath_.toStdString());
        return false;
    }

    QByteArray data = file.readAll();
    file.close();

    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (doc.isNull() || !doc.isObject()) {
        spdlog::warn("Invalid config JSON, using defaults");
        return false;
    }

    QJsonObject root = doc.object();
    config_ = AppConfig();

    config_.port = root["port"].toString();
    config_.baudrate = root["baudrate"].toInt(115200);
    config_.databits = root["databits"].toInt(8);
    config_.parity = root["parity"].toString("N");
    config_.stopbits = root["stopbits"].toInt(1);
    config_.flowcontrol = root["flowcontrol"].toString("N");

    QJsonObject display = root["display"].toObject();
    config_.display.theme = display["theme"].toString("dark");
    config_.display.showTimestamp = display["timestamp"].toBool(true);
    config_.display.hexMode = display["hex_mode"].toBool(false);
    config_.display.fontSize = qBound(10,display["font_size"].toInt(12),36);
    config_.display.timestampColor=display["timestamp_color"].toString();
    QStringList rates;
    for (const auto& item:display["rates"].toArray()) {
        int n=item.toString().toInt();
        if (n>0 && !rates.contains(QString::number(n))) rates.append(QString::number(n));
    }
    config_.display.rates=rates.isEmpty()?DisplayConfig{}.rates:rates;
    config_.display.logFontColor = display["log_font_color"].toString();
    config_.display.bufferSize = display["buffer_size"].toInt(10000);
    config_.display.maxSerialTabs = qBound(1, display["max_serial_tabs"].toInt(DisplayConfig::DefaultMaxSerialTabs),
                                          DisplayConfig::MaxSerialTabs);
    config_.display.autoScroll = display["auto_scroll"].toBool(true);
    config_.display.autoReconnect = display["auto_reconnect"].toBool(true);
    config_.display.autoCheckUpdate = display["auto_check_update"].toBool(true);
    config_.display.exportFormat = display["export_format"].toString("json");

    QJsonObject filters = root["filters"].toObject();
    QJsonArray filterArr = filters["history"].toArray();
    for (const auto& val : filterArr) {
        config_.filterHistory.append(val.toString());
    }

    QJsonObject send = root["send"].toObject();
    QJsonArray sendArr = send["history"].toArray();
    for (const auto& val : sendArr) {
        config_.send.history.append(val.toString());
    }
    config_.send.append = send["append"].toString("CRLF");
    config_.send.quickCommands = send["quick_commands"].toArray().toVariantList();
    config_.send.portHistory = send["port_history"].toObject().toVariantMap();
    config_.send.setHistoryLimit(send["history_limit"].toInt(SendConfig::DefaultHistoryLimit));

    QJsonObject gui = root["gui"].toObject();
    config_.windowWidth = gui["window_width"].toInt(1000);
    config_.windowHeight = gui["window_height"].toInt(700);
    config_.ipcName = gui["ipc_name"].toString("serial_monitor_ipc");
    QJsonArray tabsArr = gui["tabs"].toArray();
    for (const auto& val : tabsArr) {
        QJsonObject tab = val.toObject();
        TabConfig tc;
        bool typeOk = false;
        tc.type = tabTypeFromString(tab["type"].toString("serial"), &typeOk);
        if (!typeOk) {
            spdlog::warn("Unknown tab type '{}', defaulting to serial", tab["type"].toString().toStdString());
        }
        tc.port = tab["port"].toString();
        tc.name = tab["name"].toString();
        tc.extra = tab["extra"].toObject();
        config_.tabs.append(tc);
    }

    QJsonArray savedArr = root["saved_ports"].toArray();
    for (const auto& val : savedArr) {
        QJsonObject sp = val.toObject();
        SavedPort saved;
        bool savedTypeOk = false;
        saved.type = tabTypeFromString(sp["type"].toString("serial"), &savedTypeOk);
        if (!savedTypeOk) {
            spdlog::warn("Unknown saved port type '{}', defaulting to serial", sp["type"].toString().toStdString());
        }
        saved.name = sp["name"].toString();
        saved.port = sp["port"].toString();
        saved.showTimestamp = sp["show_timestamp"].toBool(true);
        saved.receiveMode = sp["receive_mode"].toInt();
        if (saved.receiveMode<0 || saved.receiveMode>3) saved.receiveMode=0;
        saved.baudrate = sp["baudrate"].toInt(115200);
        int db = sp["databits"].toInt(8);
        if (db != 5 && db != 6 && db != 7 && db != 8) {
            spdlog::warn("Invalid databits value {}, using default 8", db);
            db = 8;
        }
        saved.databits = static_cast<QSerialPort::DataBits>(db);
        QString p = sp["parity"].toString("N");
        if (p == "E") saved.parity = QSerialPort::EvenParity;
        else if (p == "O") saved.parity = QSerialPort::OddParity;
        else if (p == "M") saved.parity = QSerialPort::MarkParity;
        else if (p == "S") saved.parity = QSerialPort::SpaceParity;
        else saved.parity = QSerialPort::NoParity;
        int sb = sp["stopbits"].toInt(1);
        if (sb != 1 && sb != 2 && sb != 3) {
            spdlog::warn("Invalid stopbits value {}, using default 1", sb);
            sb = 1;
        }
        saved.stopbits = static_cast<QSerialPort::StopBits>(sb);
        // flowcontrol 反序列化
        QString fc = sp["flowcontrol"].toString("N");
        if (fc == "H") saved.flowcontrol = QSerialPort::HardwareControl;
        else if (fc == "S") saved.flowcontrol = QSerialPort::SoftwareControl;
        else saved.flowcontrol = QSerialPort::NoFlowControl;
        saved.extra = sp["extra"].toObject();
        config_.savedPorts.append(saved);
    }

    spdlog::info("Config loaded from {}", configPath_.toStdString());
    return true;
}

bool ConfigManager::save(const QString& path)
{
    if (!path.isEmpty()) {
        configPath_ = path;
    } else if (configPath_.isEmpty()) {
        configPath_ = defaultConfigPath();
    }

    QJsonObject display;
    display["theme"] = config_.display.theme;
    display["timestamp"] = config_.display.showTimestamp;
    display["hex_mode"] = config_.display.hexMode;
    display["timestamp_color"]=config_.display.timestampColor;
    display["rates"]=QJsonArray::fromStringList(config_.display.rates);
    display["font_size"] = config_.display.fontSize;
    display["log_font_color"] = config_.display.logFontColor;
    display["buffer_size"] = config_.display.bufferSize;
    display["max_serial_tabs"] = config_.display.maxSerialTabs;
    display["auto_scroll"] = config_.display.autoScroll;
    display["auto_reconnect"] = config_.display.autoReconnect;
    display["auto_check_update"] = config_.display.autoCheckUpdate;
    display["export_format"] = config_.display.exportFormat;

    QJsonObject filters;
    QJsonArray filterArr;
    for (const auto& f : config_.filterHistory) {
        filterArr.append(f);
    }
    filters["history"] = filterArr;

    QJsonObject send;
    QJsonArray sendArr;
    for (const auto& s : config_.send.history) {
        sendArr.append(s);
    }
    send["history"] = sendArr;
    send["append"] = config_.send.append;
    send["quick_commands"] = QJsonArray::fromVariantList(config_.send.quickCommands);
    send["port_history"] = QJsonObject::fromVariantMap(config_.send.portHistory);
    send["history_limit"] = config_.send.historyLimit;

    QJsonObject gui;
    gui["window_width"] = config_.windowWidth;
    gui["window_height"] = config_.windowHeight;
    gui["ipc_name"] = config_.ipcName;
    QJsonArray tabsArr;
    for (const auto& t : config_.tabs) {
        QJsonObject tab;
        tab["type"] = tabTypeToString(t.type);
        tab["port"] = t.port;
        tab["name"] = t.name;
        if (!t.extra.isEmpty()) {
            tab["extra"] = t.extra;
        }
        tabsArr.append(tab);
    }
    gui["tabs"] = tabsArr;

    QJsonObject root;
    root["version"] = "2.0";
    root["port"] = config_.port;
    root["baudrate"] = config_.baudrate;
    root["databits"] = config_.databits;
    root["parity"] = config_.parity;
    root["stopbits"] = config_.stopbits;
    root["flowcontrol"] = config_.flowcontrol;
    root["display"] = display;
    root["filters"] = filters;
    root["send"] = send;
    root["gui"] = gui;

    QJsonArray savedArr;
    for (const auto& s : config_.savedPorts) {
        QJsonObject sp;
        sp["type"] = tabTypeToString(s.type);
        sp["name"] = s.name;
        sp["port"] = s.port;
        if (s.type == TabType::Serial) {
            sp["show_timestamp"] = s.showTimestamp;
            sp["receive_mode"] = s.receiveMode;
        }
        sp["baudrate"] = s.baudrate;
        sp["databits"] = static_cast<int>(s.databits);
        switch (s.parity) {
            case QSerialPort::EvenParity: sp["parity"] = "E"; break;
            case QSerialPort::OddParity: sp["parity"] = "O"; break;
            case QSerialPort::MarkParity: sp["parity"] = "M"; break;
            case QSerialPort::SpaceParity: sp["parity"] = "S"; break;
            default: sp["parity"] = "N"; break;
        }
        sp["stopbits"] = static_cast<int>(s.stopbits);
        // flowcontrol 序列化
        switch (s.flowcontrol) {
            case QSerialPort::HardwareControl: sp["flowcontrol"] = "H"; break;
            case QSerialPort::SoftwareControl: sp["flowcontrol"] = "S"; break;
            default: sp["flowcontrol"] = "N"; break;
        }
        if (!s.extra.isEmpty()) {
            sp["extra"] = s.extra;
        }
        savedArr.append(sp);
    }
    root["saved_ports"] = savedArr;

    QDir().mkpath(QFileInfo(configPath_).absolutePath());

    QSaveFile file(configPath_);
    if (!file.open(QIODevice::WriteOnly)) {
        spdlog::error("Cannot write config file: {}", configPath_.toStdString());
        return false;
    }

    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size() || !file.commit()) {
        spdlog::error("Cannot save config file {}: {}", configPath_.toStdString(),
                      file.errorString().toStdString());
        return false;
    }

    spdlog::info("Config saved to {}", configPath_.toStdString());
    return true;
}

AppConfig& ConfigManager::config()
{
    return config_;
}

QString ConfigManager::configPath() const
{
    return configPath_;
}

void ConfigManager::resetToDefault()
{
    config_ = AppConfig();
}

bool ConfigManager::updateSavedPort(int index, const SavedPort& sp)
{
    if (index < 0 || index >= config_.savedPorts.size()) {
        spdlog::warn("ConfigManager::updateSavedPort: invalid index={}, size={}",
                     index, config_.savedPorts.size());
        return false;
    }
    const auto previous = config_.savedPorts[index];
    config_.savedPorts[index] = sp;
    if (!save()) {
        config_.savedPorts[index] = previous;
        return false;
    }
    spdlog::info("ConfigManager::updateSavedPort: updated index={}, port={}",
                 index, sp.port.toStdString());
    return true;
}
