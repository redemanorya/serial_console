#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QJsonObject>
#include <QJsonDocument>
#include <QSerialPort>
#include <QVariantMap>
#include "serial_engine.h"
#include "tab_type.h"

struct SavedPort {
    TabType type = TabType::Serial;
    QString name;
    QString port;
    int baudrate = 115200;
    QSerialPort::DataBits databits = QSerialPort::Data8;
    QSerialPort::Parity parity = QSerialPort::NoParity;
    QSerialPort::StopBits stopbits = QSerialPort::OneStop;
    QSerialPort::FlowControl flowcontrol = QSerialPort::NoFlowControl;
    bool showTimestamp = true;
    int receiveMode = 0;
    QJsonObject extra;

    QString summary() const {
        switch (type) {
        case TabType::CMD:
            return QString("[终端] %1").arg(
                name.isEmpty() ? extra["shell"].toString("bash.exe") : name);
        case TabType::SSH: {
            QString host = extra["host"].toString();
            int p = extra["port"].toInt(22);
            QString user = extra["user"].toString();
            QString label = user.isEmpty() ? host : QString("%1@%2").arg(user, host);
            if (p != 22) label += QString(":%1").arg(p);
            return QString("[SSH] %1").arg(name.isEmpty() ? label : name);
        }
        default:
            if (!name.isEmpty()) return name;
            return port.isEmpty() ? QString() : port;
        }
    }

    SerialConfig toSerialConfig() const {
        SerialConfig cfg;
        cfg.port = port;
        cfg.baudrate = baudrate;
        cfg.databits = databits;
        cfg.parity = parity;
        cfg.stopbits = stopbits;
        cfg.flowcontrol = flowcontrol;
        return cfg;
    }
};

struct TabConfig {
    TabType type = TabType::Serial;
    QString port;
    QString name;
    QJsonObject extra;
};

struct DisplayConfig {
    static constexpr int DefaultMaxSerialTabs = 4;
    static constexpr int MaxSerialTabs = 8;

    QString theme = "dark";
    bool showTimestamp = true;
    bool hexMode = false;
    int fontSize = 12;
    QString timestampColor;
    QStringList rates={"115200","921600","460800","230400","57600","38400","19200","9600"};
    QString logFontColor;  // 空字符串表示使用主题默认日志颜色
    int bufferSize = 10000;
    int maxSerialTabs = DefaultMaxSerialTabs;
    bool autoScroll = true;
    bool autoReconnect = true;
    bool autoCheckUpdate = true;   // 自动检查更新 (默认开启)
    QString exportFormat = "json"; // 日志导出格式: "json" | "text"
};

struct SendConfig {
    static constexpr int DefaultHistoryLimit = 30;
    static constexpr int MaxHistoryLimit = 500;

    QStringList history;
    QString append = "CRLF";
    QVariantList quickCommands;
    QVariantMap portHistory;
    int historyLimit = DefaultHistoryLimit;

    QVariantList recordsForPort(const QString& port) const;
    void addRecord(const QString& port, const QVariantMap& record);
    void setHistoryLimit(int limit);
    static QString normalizeQuickCommand(const QVariantMap& command, QVariantMap& normalized);
    QString importQuickCommands(const QJsonDocument& document);
    QString exportQuickCommands(const QStringList& ids, QJsonDocument& document) const;
};

struct AppConfig {
    QString port;
    int baudrate = 115200;
    int databits = 8;
    QString parity = "N";
    int stopbits = 1;
    QString flowcontrol = "N";
    DisplayConfig display;
    QStringList filterHistory;
    SendConfig send;
    int windowWidth = 1000;
    int windowHeight = 700;
    QVector<TabConfig> tabs;
    QVector<SavedPort> savedPorts;
    QString ipcName = "serial_monitor_ipc";
};

class ConfigManager {
public:
    static ConfigManager& instance();

    bool load(const QString& path = "");
    bool save(const QString& path = "");
    AppConfig& config();
    QString configPath() const;
    void resetToDefault();
    // 更新已保存会话的参数 (索引需有效)
    bool updateSavedPort(int index, const SavedPort& sp);

private:
    ConfigManager() = default;
    ConfigManager(const ConfigManager&) = delete;
    ConfigManager& operator=(const ConfigManager&) = delete;

    AppConfig config_;
    QString configPath_;
    QString defaultConfigPath() const;
};

#endif
