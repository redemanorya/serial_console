#ifndef APP_CORE_H
#define APP_CORE_H

#include <QObject>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QAbstractListModel>
#include <QVector>
#include <QSet>
#include <QHash>
#include <QDateTime>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include "update_checker.h"
#include <spdlog/spdlog.h>
#include "tab_page.h"       // Qt6 QObject-based
#include "ipc_server.h"
#include "config_manager.h"
#include "serial_tab_page.h"
#include "online_update.h"
#include "terminal_tab_page.h"

// ── Tab 列表模型 ──────────────────────────────────────────
class TabModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles { TitleRole = Qt::UserRole + 1, TabTypeRole, ConnectedRole, PageRole };

    explicit TabModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        Q_UNUSED(parent);
        return tabs_.size();
    }

    QVariant data(const QModelIndex& index, int role) const override {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid))
            return {};
        TabPage* tab = tabs_[index.row()];
        switch (role) {
        case TitleRole:   return tab->tabTitle();
        case TabTypeRole: return static_cast<int>(tab->tabType());
        case ConnectedRole: return tab->isConnected();
        case PageRole:      return QVariant::fromValue(static_cast<QObject*>(tab));
        }
        return {};
    }

    QHash<int, QByteArray> roleNames() const override {
        return {{TitleRole, "title"}, {TabTypeRole, "tabType"}, {ConnectedRole, "connected"},
                {PageRole, "page"}};
    }

    void addTab(TabPage* page) {
        beginInsertRows({}, tabs_.size(), tabs_.size());
        tabs_.append(page);
        endInsertRows();
        emit countChanged();
        spdlog::debug("TabModel::addTab: count={}, title={}",
                      tabs_.size(), page->tabTitle().toStdString());
    }

    void removeTab(int index) {
        if (index < 0 || index >= tabs_.size()) return;
        spdlog::debug("TabModel::removeTab: index={}, count={}", index, tabs_.size());
        beginRemoveRows({}, index, index);
        tabs_.removeAt(index);
        endRemoveRows();
        emit countChanged();
    }

    TabPage* tabAt(int index) const {
        if (index < 0 || index >= tabs_.size()) return nullptr;
        return tabs_[index];
    }

    Q_PROPERTY(int count READ count NOTIFY countChanged)
    int count() const { return tabs_.size(); }

signals:
    void countChanged();

private:
    QVector<TabPage*> tabs_;
};

// ── 已保存会话列表模型 ────────────────────────────────────
class SavedPortModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QVariantMap resumableSession READ resumableSession NOTIFY resumableSessionChanged)
public:
    enum Roles { SummaryRole = Qt::UserRole + 1, TypeRole, AvailableRole, NameRole, ConnectedRole };

    explicit SavedPortModel(QObject* parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex& parent = {}) const override {
        Q_UNUSED(parent);
        return ports_.size();
    }

    QVariant data(const QModelIndex& index, int role) const override {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid))
            return {};
        const auto& p = ports_[index.row()];
        switch (role) {
        case SummaryRole:  return p.summary();
        case TypeRole:     return static_cast<int>(p.type);
        case AvailableRole: return isAvailable(p);
        case NameRole:     return p.name;
        case ConnectedRole: return connected_[index.row()];
        }
        return {};
    }

    QHash<int, QByteArray> roleNames() const override {
        return {{SummaryRole, "summary"}, {TypeRole, "type"}, {AvailableRole, "available"},
                {NameRole, "name"}, {ConnectedRole, "connected"}};
    }

    void load() {
        beginResetModel();
        ports_ = ConfigManager::instance().config().savedPorts;
        connected_.fill(false, ports_.size());
        endResetModel();
        emit resumableSessionChanged();
    }

    void setAvailableSerialPorts(const QStringList& ports) {
        if (serialPorts_ == ports) return;
        serialPorts_ = ports;
        if (!ports_.isEmpty())
            emit dataChanged(index(0), index(ports_.size() - 1), {AvailableRole});
        emit resumableSessionChanged();
    }

    QVariantMap resumableSession() const {
        for (int row = ports_.size() - 1; row >= 0; --row) {
            const auto& port = ports_.at(row);
            if (!isAvailable(port)) continue;
            return {{"index", row}, {"summary", port.summary()}, {"serial", port.type == TabType::Serial}};
        }
        return {};
    }

    void setConnected(int row, bool connected) {
        if (row >= 0 && row < connected_.size()) {
            connected_[row] = connected;
            emit dataChanged(index(row), index(row), {ConnectedRole});
        }
    }

    void refreshConnected(const QVector<bool>& conn) {
        connected_ = conn;
        if (!connected_.isEmpty())
            emit dataChanged(index(0), index(connected_.size() - 1), {ConnectedRole});
    }

    int count() const { return ports_.size(); }

signals:
    void resumableSessionChanged();

private:
    QVector<SavedPort> ports_;
    QVector<bool> connected_;
    QStringList serialPorts_;

    bool isAvailable(const SavedPort& p) const {
        return p.type != TabType::Serial || serialPorts_.contains(p.port);
    }
};

// ── AppCore: 主应用逻辑 ───────────────────────────────────
class AppCore : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
    Q_PROPERTY(QString portConfigText READ portConfigText NOTIFY portConfigTextChanged)
    Q_PROPERTY(QString rxBytesText READ rxBytesText NOTIFY rxBytesTextChanged)
    Q_PROPERTY(QString txBytesText READ txBytesText NOTIFY txBytesTextChanged)
    Q_PROPERTY(QString uptimeText READ uptimeText NOTIFY uptimeTextChanged)
    Q_PROPERTY(bool hasActiveTab READ hasActiveTab NOTIFY hasActiveTabChanged)
    Q_PROPERTY(int currentTabIndex READ currentTabIndex NOTIFY currentTabIndexChanged)
    Q_PROPERTY(int serialTabCount READ serialTabCount NOTIFY serialTabCountChanged)
    Q_PROPERTY(int maxSerialTabs READ maxSerialTabs NOTIFY maxSerialTabsChanged)
    Q_PROPERTY(int serialTabLimit READ serialTabLimit CONSTANT)
    Q_PROPERTY(QStringList rates READ rates NOTIFY ratesChanged)
    Q_PROPERTY(QString timestampColor READ timestampColor NOTIFY logFontColorChanged)
    Q_PROPERTY(QString logFontColor READ logFontColor NOTIFY logFontColorChanged)
    Q_PROPERTY(OnlineUpdate* updater READ updater CONSTANT)
    Q_PROPERTY(bool updateCheckInProgress READ updateCheckInProgress NOTIFY updateCheckInProgressChanged)
    Q_PROPERTY(QObject* tabModel READ tabModel CONSTANT)
    Q_PROPERTY(QObject* savedPorts READ savedPorts CONSTANT)
    Q_PROPERTY(QStringList availableSerialPorts READ availableSerialPorts NOTIFY availableSerialPortsChanged)
    Q_PROPERTY(QVariantList quickCommands READ quickCommands NOTIFY quickCommandsChanged)
    Q_PROPERTY(int sendHistoryLimit READ sendHistoryLimit NOTIFY sendHistoryLimitChanged)
    Q_PROPERTY(int maxSendHistoryLimit READ maxSendHistoryLimit CONSTANT)

public:
    explicit AppCore(QObject* parent = nullptr);

    QString statusText() const { return statusText_; }
    QString portConfigText() const { return portConfigText_; }
    QString rxBytesText() const { return rxBytesText_; }
    QString txBytesText() const { return txBytesText_; }
    QString uptimeText() const { return uptimeText_; }
    bool hasActiveTab() const { return hasActiveTab_; }
    int currentTabIndex() const { return currentTabIdx_; }
    int serialTabCount() const;
    int maxSerialTabs() const;
    int serialTabLimit() const { return DisplayConfig::MaxSerialTabs; }
    QStringList rates() const;
    Q_INVOKABLE bool saveRates(QStringList values);
    QString timestampColor() const;
    QString logFontColor() const;
    OnlineUpdate* updater() { return &updater_; }
    Q_INVOKABLE void cancelCheck();
    Q_INVOKABLE QString restartWarning() const;
    bool updateCheckInProgress() const { return checker_.running(); }
    QObject* tabModel() { return &tabModel_; }
    QObject* savedPorts() { return &savedPortModel_; }
    QStringList availableSerialPorts() const { return availablePorts_; }
    QVariantList quickCommands() const;
    int sendHistoryLimit() const;
    int maxSendHistoryLimit() const { return SendConfig::MaxHistoryLimit; }

    void init(QQmlApplicationEngine* engine);

    Q_INVOKABLE void refreshSerialPorts();
    Q_INVOKABLE void createConnection(int initialPage = 0);
    Q_INVOKABLE void connectSavedPort(int index);
    Q_INVOKABLE void removeSavedPort(int index);
    Q_INVOKABLE void setCurrentTab(int index);
    Q_INVOKABLE void closeCurrentTab();
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void openAbout();
    Q_INVOKABLE void loadTabContent(int index, QObject* container);
    Q_INVOKABLE QObject* getTabPage(int index);
    Q_INVOKABLE int indexOfTabPage(QObject* page) const;
    Q_INVOKABLE void applyWindowTheme(QObject* window, bool dark, const QString& caption,
                                      const QString& text);
    Q_INVOKABLE QVariantList sendHistory(const QString& port) const;
    Q_INVOKABLE QString saveQuickCommand(const QVariantMap& command);
    Q_INVOKABLE QString removeQuickCommand(const QString& uid);
    Q_INVOKABLE QString importQuickCommands(const QUrl& fileUrl);
    Q_INVOKABLE QString exportQuickCommands(const QUrl& fileUrl, const QStringList& ids) const;
    Q_INVOKABLE QString setSendHistoryLimit(int limit);

    // Tab 右键菜单操作
    Q_INVOKABLE void renameTab(int index, const QString& name);
    Q_INVOKABLE void toggleConnection(int index);
    Q_INVOKABLE void deleteSavedPortForTab(int index);
    Q_INVOKABLE int findSavedPortForTab(int index) const;
    Q_INVOKABLE QString reconfigureTab(int index, const QJsonObject& newParams);

    // 会话列表右键菜单操作
    Q_INVOKABLE int findTabForSavedPort(int savedIndex) const;
    Q_INVOKABLE void toggleSavedPort(int savedIndex);
    Q_INVOKABLE void closeTabForSavedPort(int savedIndex);
    Q_INVOKABLE void renameSavedPort(int savedIndex, const QString& name);

    // 连接向导
    Q_INVOKABLE void showWizard();
    Q_INVOKABLE void confirmConnection(const QJsonObject& params);

    // 设置
    Q_INVOKABLE bool saveSettings(const QVariantMap& settings);
    Q_INVOKABLE QVariantMap loadSettings() const;
    Q_INVOKABLE QVariantMap defaultSettings() const;

    // 更新检查 (通过 GitHub API)
    Q_INVOKABLE void checkUpdate(bool userRequested);
    Q_INVOKABLE QString currentVersion() const;

signals:
    void statusTextChanged();
    void portConfigTextChanged();
    void rxBytesTextChanged();
    void txBytesTextChanged();
    void uptimeTextChanged();
    void hasActiveTabChanged();
    void currentTabIndexChanged();
    void serialTabCountChanged();
    void maxSerialTabsChanged();
    void serialTabLimitReached();
    void ratesChanged();
    void logFontColorChanged();
    void availableSerialPortsChanged();
    void quickCommandsChanged();
    void sendHistoryChanged();
    void sendHistoryLimitChanged();
    void wizardRequested(int initialPage);
    void settingsRequested();
    void aboutRequested();
    // 更新检查结果: latestVersion, downloadUrl, hasUpdate, errorMsg
    void updateCheckResult(const QJsonObject& result);
    void updateCheckInProgressChanged();

private slots:
    void onIpcCommand(const QString& clientId, const QString& cmd,
                      const QJsonObject& params, const QString& reqId);
    void onTabRxChanged(qint64 bytes);
    void onTabTxChanged(qint64 bytes);
    void onTabStatusChanged(bool connected);

private:
    void addTab(TabPage* page);
    void removeTab(TabPage* page);
    void updateStatus();
    void refreshSavedPortConnected();
    bool isPortUsed(const QString& port) const;
    bool canOpenSerialTab();
    QString formatUptime(qint64 seconds) const;
    /// 保存会话到 "我的会话" (同类型同端口已存在时不重复添加)
    void saveSessionPort(const SavedPort& sp);
    SerialTabPage* resolveSerialTab(const QJsonObject& params,
                                    int* tabIndex = nullptr) const;
    void recordSentCommand(const QString& port, QVariantMap command);
    bool saveSendConfig();

    IPCServer* ipcServer_;
    TabModel tabModel_;
    SavedPortModel savedPortModel_;

    QString statusText_;
    QString portConfigText_;
    QString rxBytesText_;
    QString txBytesText_;
    QString uptimeText_;
    bool hasActiveTab_;
    int currentTabIdx_;
    qint64 rxBytes_;
    qint64 txBytes_;

    QStringList availablePorts_;
    QSet<QString> usedPorts_;   // 当前已打开的串口号

    // 更新检查
    OnlineUpdate updater_;
    QNetworkAccessManager updateNetwork_;
    QSettings updateSettings_;
    UpdateChecker checker_;

    // 每个 Tab 的连接参数和连接时间（用于状态栏显示）
    QHash<TabPage*, QJsonObject> tabConnParams_;
    QHash<TabPage*, QDateTime> tabConnectTimes_;
    QTimer* uptimeTimer_;
    QTimer sendHistorySaveTimer_;
    bool sendHistoryDirty_ = false;
};

#endif
