#ifndef QML_SERIAL_TAB_PAGE_H
#define QML_SERIAL_TAB_PAGE_H

#include "tab_page.h"
#include "serial_engine.h"
#include "log_parser.h"
#include <QAbstractListModel>
#include <QTimer>
#include <QMutex>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QVariantList>
#include <QVariantMap>
#include <deque>

// ── 日志列表模型 (供 QML ListView 使用) ─────────────────
class LogListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY darkThemeChanged)
    Q_PROPERTY(QString logFontColor READ logFontColor WRITE setLogFontColor NOTIFY logFontColorChanged)
public:
    enum Roles {
        DisplayRole = Qt::UserRole + 1,
        TimestampRole,
        LevelRole,
        ColorRole,
        RawHexRole,
        HtmlDisplayRole,
        PlainDisplayRole
    };

    explicit LogListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void appendBatch(const QVector<LogEntry>& entries);
    void rebuild(const QVector<LogEntry>& entries);
    void clear();

    Q_INVOKABLE QString getText(int row) const;
    Q_INVOKABLE QString getRangeText(int startRow, int startColumn,
                                     int endRow, int endColumn) const;
    Q_INVOKABLE QVariantList findMatches(const QString& pattern,
                                         bool caseSensitive = false,
                                         bool regularExpression = false,
                                         bool wholeWord = false) const;
    Q_INVOKABLE void setHighlightRules(const QVariantList& rules);

    bool darkTheme() const { return darkTheme_; }
    void setDarkTheme(bool dark);
    QString logFontColor() const { return logFontColor_; }
    void setLogFontColor(const QString& value);

    void setDisplayMode(LogDisplayMode mode) { displayMode_ = mode; }
    void setShowTimestamp(bool show) { showTimestamp_ = show; }

    int maxEntries() const { return maxEntries_; }
    void setMaxEntries(int n);

signals:
    void darkThemeChanged();
    void logFontColorChanged();

private:
    QString displayText(const LogEntry& entry) const;
    QString displayHtml(const LogEntry& entry) const;
    QString applyHighlights(const QString& plain, const QString& baseColor,
                            int timestampPrefixLength = 0) const;
    QString themedLevelColor(const LogEntry& entry) const;
    QString timestampColor() const;
    int timestampPrefixLength(const LogEntry& entry) const;

    std::deque<LogEntry> entries_;
    struct HighlightRule {
        QRegularExpression pattern;
        QString foreground;
        QString background;
    };
    QVector<HighlightRule> highlightRules_;
    int maxEntries_;
    LogDisplayMode displayMode_ = LogDisplayMode::Auto;
    bool showTimestamp_ = true;
    bool darkTheme_ = true;
    QString logFontColor_;
};

// ── 串口 Tab 页 (纯逻辑, 无 QWidget) ────────────────────
class SerialTabPage : public TabPage {
    Q_OBJECT
    friend class SerialLogTests;

    Q_PROPERTY(QObject* logModel READ logModel CONSTANT)
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)
    Q_PROPERTY(int receiveDisplayMode READ receiveDisplayMode NOTIFY receiveDisplayModeChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool showTimestamp READ showTimestamp NOTIFY showTimestampChanged)
    Q_PROPERTY(bool autoScroll READ autoScroll NOTIFY autoScrollChanged)
    Q_PROPERTY(QString filter READ filter NOTIFY filterChanged)
    Q_PROPERTY(QString portName READ portName NOTIFY portNameChanged)
    Q_PROPERTY(QString serialConfigText READ serialConfigText NOTIFY serialConfigChanged)

public:
    explicit SerialTabPage(QObject* parent = nullptr);
    ~SerialTabPage();

    TabType tabType() const override { return TabType::Serial; }
    QString tabTitle() const override;
    bool isConnected() const override { return connected_; }
    qint64 rxBytes() const override { return rxBytes_; }
    qint64 txBytes() const override { return txBytes_; }

    void connectTo(const QJsonObject& params) override;
    void closeConnection() override;
    void clearContent() override;
    void exportContent(const QString& path) override;

    // QML 可访问属性
    QObject* logModel() { return &logModel_; }
    bool connected() const { return connected_; }
    int receiveDisplayMode() const { return static_cast<int>(displayMode_); }
    bool paused() const { return paused_; }
    bool showTimestamp() const { return showTimestamp_; }
    bool autoScroll() const { return autoScroll_; }
    QString filter() const { return filter_; }
    QString portName() const { return portName_; }
    QString serialConfigText() const;
    Q_INVOKABLE QString uptimeText() const;

    // QML 可调用方法
    Q_INVOKABLE void reconnect();
    Q_INVOKABLE qint64 sendText(const QString& text, const QString& append,
                               const QString& source = QStringLiteral("GUI"),
                               const QString& name = QString());
    Q_INVOKABLE qint64 sendHex(const QString& hex,
                              const QString& source = QStringLiteral("GUI"),
                              const QString& name = QString());
    Q_INVOKABLE qint64 sendRaw(const QByteArray& data);
    Q_INVOKABLE void setFilter(const QString& keyword);
    Q_INVOKABLE void setReceiveDisplayMode(int mode);
    Q_INVOKABLE void setPaused(bool p);
    Q_INVOKABLE void setShowTimestamp(bool show);
    Q_INVOKABLE void setAutoScroll(bool enabled);
    Q_INVOKABLE void clearLogs();
    Q_INVOKABLE bool exportLogs(const QString& path);
    Q_INVOKABLE bool exportLogsText(const QString& path);

    // 连接参数读写 (供重配置用)
    Q_INVOKABLE QJsonObject connParams() const { return lastConnParams_; }
    Q_INVOKABLE void updateConnParams(const QJsonObject& params);

    // 内部接口
    void applyLogSettings(int maxLines, bool autoScroll);
    void setPortName(const QString& name);
    QJsonArray getRecentLogs(int count) const;
    int bufferSize() const { return logBuffer_.size(); }
    void insertSeparator(const QString& text);

signals:
    void connectedChanged();
    void receiveDisplayModeChanged();
    void pausedChanged();
    void showTimestampChanged();
    void autoScrollChanged();
    void filterChanged();
    void portNameChanged();
    void serialConfigChanged();
    void logEntryCreated(const LogEntry& entry);
    void commandSent(const QVariantMap& command);
    void rawDataReceived(const QByteArray& data, const QString& port,
                         const QString& timestamp);

private slots:
    void onDataReceived(const QByteArray& data, const QString& port);
    void onEngineStatusChanged(const QString& port, bool connected,
                               const SerialConfig& config);
    void onDataSent(const QString& port, qint64 bytes);
    void onFlushTimer();
    void onRemainderTimeout();
    void onRawBurstTimeout();

private:
    void processData(const QByteArray& data, const QString& timestamp);
    void flushPending();
    void rebuildModel();
    void appendEntry(const LogEntry& entry);
    void appendRxEntry(const QByteArray& rawData,
                       const QString& timestamp = QString());
    void appendTxEntry(const QByteArray& rawData);
    void flushRemainder();
    void flushRawBurst();

    SerialEngine engine_;
    LogBuffer logBuffer_;
    LogListModel logModel_;
    QTimer* flushTimer_;
    QTimer* remainderTimer_;
    QTimer* rawBurstTimer_;

    QString portName_;
    bool connected_;
    LogDisplayMode displayMode_ = LogDisplayMode::Auto;
    bool paused_;
    bool showTimestamp_;
    bool autoScroll_;
    QString filter_;
    qint64 rxBytes_;
    qint64 txBytes_;
    QByteArray remainder_;
    QString remainderTimestamp_;
    QByteArray rawBurst_;
    QString rawBurstTimestamp_;
    QJsonObject lastConnParams_;  // 保存最后一次连接参数，用于重连

    // 批量处理: 待刷新的条目
    mutable QMutex pendingMutex_;
    std::deque<LogEntry> pendingEntries_;
    QElapsedTimer connectionTimer_;
    QElapsedTimer uptimeTimer_;
};

#endif
