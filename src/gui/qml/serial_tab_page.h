#ifndef QML_SERIAL_TAB_PAGE_H
#define QML_SERIAL_TAB_PAGE_H

#include "tab_page.h"
#include "bt_log.h"
#include <QMap>
#include <QSet>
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
    Q_PROPERTY(bool traceEnabled READ traceEnabled WRITE setTraceEnabled NOTIFY traceEnabledChanged)
    Q_PROPERTY(QString timeColor READ timeColor WRITE setTimeColor NOTIFY timeColorChanged)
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
        PlainDisplayRole,
        TraceRole
    };

    explicit LogListModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void appendBatch(const QVector<LogEntry>& entries);
    void replaceLast(const LogEntry& entry);
    void rebuild(const QVector<LogEntry>& entries);
    void clear();

    QString timeColor() const {return timeColor_;}
    void setTimeColor(QString color);
    bool traceEnabled() const { return traceEnabled_; }
    void setTraceEnabled(bool enabled);
    Q_INVOKABLE void toggleTraceRow(int row);
    Q_INVOKABLE QVariantList analyzeSelection(const QString& text, int first = -1, int last = -1) const;
    Q_INVOKABLE QVariantMap hciDetail(int row) const;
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
    void traceEnabledChanged();
    void traceCaughtUp();
    void timeColorChanged();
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

    void scanTrace();
    void restartTrace();
    void removeOldest(int count);
    void retryTail(bool replaced);
    void refreshMixedRows(int changedRow);
    bool traceEnabled_=false;
    QTimer traceTimer_;
    // Absolute keys survive deque eviction. Each annotation belongs to the
    // final physical row of a packet, including wrapped device dumps.
    qint64 base_=0, cursor_=0, pendingFrom_=-1;
    QMap<qint64,BtLog::Frame> frames_;
    QSet<qint64> expanded_;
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
    QString logFontColor_, timeColor_;
};

// ── 串口 Tab 页 (纯逻辑, 无 QWidget) ────────────────────
class SerialTabPage : public TabPage {
    Q_OBJECT
    friend class SerialLogTests;

    Q_PROPERTY(QObject* logModel READ logModel CONSTANT)
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)
    Q_PROPERTY(int receiveDisplayMode READ receiveDisplayMode NOTIFY receiveDisplayModeChanged)
    Q_PROPERTY(int waitingBytes READ waitingBytes NOTIFY waitingChanged)
    Q_PROPERTY(int splitMode READ splitMode NOTIFY splitChanged)
    Q_PROPERTY(QString splitArg READ splitArg NOTIFY splitChanged)
    Q_PROPERTY(bool sending READ sending NOTIFY timingChanged)
    Q_PROPERTY(int sentCount READ sentCount NOTIFY timingChanged)
    Q_PROPERTY(QString sendError READ sendError NOTIFY timingChanged)
    Q_PROPERTY(int zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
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
    int zoom() const { return zoom_; }
    void setZoom(int n) { zoom_=n?qBound(10,n,36):0; emit zoomChanged(); }
    int waitingBytes() const { return packet_.size(); }
    Q_INVOKABLE int payloadSize(QString text,bool hex,QString ending) const;
    int splitMode() const { return splitMode_; }
    QString splitArg() const { return splitArg_; }
    bool sending() const { return timed_.isActive(); }
    int sentCount() const { return sentCount_; }
    QString sendError() const { return sendError_; }
    Q_INVOKABLE bool setSplit(int mode, const QString& arg);
    Q_INVOKABLE QVariantMap modem(const QString& line, bool high) {return engine_.modem(line,high);}
    Q_INVOKABLE bool startTimed(QString text, bool hex, QString ending, int period, int count);
    Q_INVOKABLE void stopTimed();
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
    QJsonObject recentHci(int count) const;
    int bufferSize() const { return logBuffer_.size(); }
    void insertSeparator(const QString& text);

signals:
    void connectedChanged();
    void receiveDisplayModeChanged();
    void zoomChanged();
    void waitingChanged();
    void splitChanged();
    void timingChanged();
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
    void appendEntry(LogEntry entry);
    void appendRxEntry(const QByteArray& rawData,
                       const QString& timestamp = QString());
    void appendTxEntry(const QByteArray& rawData);
    void publishLine(const QByteArray& data, const QString& stamp);
    void flushRemainder();
    void flushRawBurst();

    void acceptPacketBytes(const QByteArray& data, const QString& timestamp);
    void flushPacket();
    void tick();
    virtual qint64 writeBytes(const QByteArray& bytes) { return engine_.sendRaw(bytes); }
    QTimer packetTimeout_, timed_;
    int splitMode_ = 0, zoom_ = 0, sentCount_ = 0, repeat_ = 0;
    QString splitArg_, packetTimestamp_, sendError_;
    QByteArray packet_, delimiter_, snapshot_;
    SerialEngine engine_;
    LogBuffer logBuffer_;
    quint64 logSequence_ = 0;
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
    qsizetype publishedBytes_ = 0; // Visible prefix of the still-open RX line.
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
