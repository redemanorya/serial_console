#include "serial_tab_page.h"
#include "log_parser.h"
#include "log_exporter.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QRegularExpression>
#include <QVariantMap>
#include <QColor>
#include <spdlog/spdlog.h>

// ═══════════════════════════════════════════════════════════
// LogListModel
// ═══════════════════════════════════════════════════════════

LogListModel::LogListModel(QObject* parent)
    : QAbstractListModel(parent)
    , maxEntries_(10000)
{
}

int LogListModel::rowCount(const QModelIndex& parent) const
{
    Q_UNUSED(parent);
    return entries_.size();
}

QVariant LogListModel::data(const QModelIndex& index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};

    const auto& e = entries_[index.row()];
    switch (role) {
    case DisplayRole:      return displayText(e);
    case HtmlDisplayRole:  return displayHtml(e);
    case PlainDisplayRole: return displayText(e);
    case TimestampRole: return e.timestamp;
    case LevelRole:     return e.level;
    case ColorRole:     return themedLevelColor(e);
    case RawHexRole:    return QString::fromUtf8(e.rawBytes.toHex(' ').toUpper());
    }
    return {};
}

QHash<int, QByteArray> LogListModel::roleNames() const
{
    return {
        {DisplayRole,   "display"},
        {TimestampRole, "timestamp"},
        {LevelRole,     "level"},
        {ColorRole,     "color"},
        {RawHexRole,    "rawHex"},
        {HtmlDisplayRole, "htmlDisplay"},
        {PlainDisplayRole, "plainDisplay"}
    };
}

void LogListModel::appendBatch(const QVector<LogEntry>& entries)
{
    if (entries.isEmpty()) return;

    const int incoming = qMin(maxEntries_, static_cast<int>(entries.size()));
    const int overflow = qMax(0, rowCount() + incoming - maxEntries_);
    if (overflow > 0) {
        beginRemoveRows({}, 0, overflow - 1);
        for (int i = 0; i < overflow; ++i)
            entries_.pop_front();
        endRemoveRows();
    }

    const int oldCount = rowCount();
    beginInsertRows({}, oldCount, oldCount + incoming - 1);
    entries_.insert(entries_.end(), entries.cend() - incoming, entries.cend());
    endInsertRows();
}

void LogListModel::rebuild(const QVector<LogEntry>& entries)
{
    beginResetModel();
    const int count = qMin(maxEntries_, static_cast<int>(entries.size()));
    entries_.assign(entries.cend() - count, entries.cend());
    endResetModel();
}

void LogListModel::clear()
{
    beginResetModel();
    entries_.clear();
    endResetModel();
}

QString LogListModel::getText(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    return displayText(entries_[row]);
}

QString LogListModel::displayText(const LogEntry& entry) const
{
    if (LogParser::displaysAsHex(entry.rawBytes, displayMode_)) {
        QString result;
        if (showTimestamp_ && !entry.timestamp.isEmpty())
            result += QStringLiteral("[%1] ").arg(entry.timestamp);
        if (!entry.level.isEmpty())
            result += QStringLiteral("%1  ").arg(entry.level.leftJustified(2, ' '));
        result += LogParser::formatCompactHex(entry.rawBytes);
        return result;
    }
    return LogParser::formatDisplay(entry, showTimestamp_);
}

QString LogListModel::themedLevelColor(const LogEntry& entry) const
{
    if (!logFontColor_.isEmpty())
        return logFontColor_;

    const bool isZephyr = LogParser::isZephyrLine(entry.text);
    const QString level = entry.level.trimmed().toUpper();
    if (darkTheme_) {
        if (isZephyr) return LogParser::zephyrColorHex(entry.level);
        if (level == QStringLiteral("RX") || level == QStringLiteral("INFO") || level.isEmpty())
            return QStringLiteral("#D4E2F0");
        if (level == QStringLiteral("TX")) return QStringLiteral("#8BC2FC");
        if (level == QStringLiteral("WARN")) return QStringLiteral("#F3C783");
        return LogParser::levelColorHex(entry.level);
    }

    if (level == QStringLiteral("ERROR") || level == QStringLiteral("ERR"))
        return QStringLiteral("#A40E26");
    if (level == QStringLiteral("WARN") || level == QStringLiteral("WRN") ||
        level == QStringLiteral("WARNING"))
        return QStringLiteral("#7D4E00");
    if (level == QStringLiteral("TX"))
        return QStringLiteral("#116329");
    if (level == QStringLiteral("RX"))
        return QStringLiteral("#0550AE");
    if (level == QStringLiteral("DEBUG") || level == QStringLiteral("DBG"))
        return isZephyr ? QStringLiteral("#075985") : QStringLiteral("#374151");
    if (level == QStringLiteral("TRACE"))
        return QStringLiteral("#4B5563");
    if (isZephyr && (level == QStringLiteral("INFO") || level == QStringLiteral("INF")))
        return QStringLiteral("#116329");
    return QStringLiteral("#1F2328");
}

QString LogListModel::timestampColor() const
{
    return darkTheme_ ? QStringLiteral("#99ADC3") : QStringLiteral("#4B5563");
}

int LogListModel::timestampPrefixLength(const LogEntry& entry) const
{
    if (!showTimestamp_ || entry.timestamp.isEmpty())
        return 0;
    return QStringLiteral("[%1] ").arg(entry.timestamp).size();
}

void LogListModel::setDarkTheme(bool dark)
{
    if (darkTheme_ == dark)
        return;
    darkTheme_ = dark;
    if (!entries_.empty())
        emit dataChanged(index(0), index(entries_.size() - 1),
                         {ColorRole, HtmlDisplayRole});
    emit darkThemeChanged();
}

void LogListModel::setLogFontColor(const QString& value)
{
    const QColor requested = QColor::fromString(value);
    const QString color = requested.isValid() ? requested.name(QColor::HexRgb) : QString();
    if (logFontColor_ == color)
        return;
    logFontColor_ = color;
    if (!entries_.empty())
        emit dataChanged(index(0), index(entries_.size() - 1), {ColorRole, HtmlDisplayRole});
    emit logFontColorChanged();
}

QString LogListModel::applyHighlights(const QString& plain,
                                      const QString& baseColor,
                                      int timestampPrefixLength) const
{
    if (plain.isEmpty()) return {};
    const int prefixLength = qBound(0, timestampPrefixLength, plain.size());
    if (highlightRules_.isEmpty()) {
        QString html;
        if (prefixLength > 0)
            html = QStringLiteral("<span style=\"color:%1;\">%2</span>")
                       .arg(timestampColor(), plain.left(prefixLength).toHtmlEscaped());
        return html + QStringLiteral("<span style=\"color:%1;\">%2</span>")
                          .arg(baseColor, plain.mid(prefixLength).toHtmlEscaped());
    }
    QVector<QString> foreground(plain.size(), baseColor);
    QVector<QString> background(plain.size());

    for (int i = 0; i < prefixLength; ++i)
        foreground[i] = timestampColor();

    for (const auto& rule : highlightRules_) {
        auto it = rule.pattern.globalMatch(plain);
        while (it.hasNext()) {
            const auto match = it.next();
            const int begin = match.capturedStart();
            const int end = begin + match.capturedLength();
            if (begin < 0 || end <= begin) continue;
            for (int i = begin; i < end && i < plain.size(); ++i) {
                if (!rule.foreground.isEmpty()) foreground[i] = rule.foreground;
                if (!rule.background.isEmpty()) background[i] = rule.background;
            }
        }
    }

    QString html;
    int start = 0;
    while (start < plain.size()) {
        int end = start + 1;
        while (end < plain.size() && foreground[end] == foreground[start] &&
               background[end] == background[start]) {
            ++end;
        }
        QString style = QStringLiteral("color:%1;").arg(foreground[start]);
        if (!background[start].isEmpty())
            style += QStringLiteral("background-color:%1;").arg(background[start]);
        html += QStringLiteral("<span style=\"%1\">%2</span>")
                    .arg(style, plain.mid(start, end - start).toHtmlEscaped());
        start = end;
    }
    return html;
}

QString LogListModel::displayHtml(const LogEntry& entry) const
{
    const QString plain = displayText(entry);
    const QString baseColor = themedLevelColor(entry);
    const int prefixLength = timestampPrefixLength(entry);

    if (!highlightRules_.isEmpty() || LogParser::displaysAsHex(entry.rawBytes, displayMode_))
        return applyHighlights(plain, baseColor, prefixLength);

    if (entry.rawBytes.contains('\033')) {
        const QString rawLine = LogParser::decodeEscapedText(entry.rawBytes).trimmed();
        QString htmlBody = LogParser::ansiToHtml(rawLine);
        if (!htmlBody.contains("<span"))
            htmlBody = QString("<span style=\"color:%1\">%2</span>")
                           .arg(baseColor, htmlBody);
        if (showTimestamp_)
            return QString("<span style=\"color:%1\">[%2]</span> %3")
                .arg(timestampColor(), entry.timestamp, htmlBody);
        return htmlBody;
    }
    return applyHighlights(plain, baseColor, prefixLength);
}

QString LogListModel::getRangeText(int startRow, int startColumn,
                                   int endRow, int endColumn) const
{
    if (entries_.empty()) return {};
    if (startRow > endRow || (startRow == endRow && startColumn > endColumn)) {
        qSwap(startRow, endRow);
        qSwap(startColumn, endColumn);
    }
    startRow = qBound(0, startRow, rowCount() - 1);
    endRow = qBound(0, endRow, rowCount() - 1);

    QStringList result;
    for (int row = startRow; row <= endRow; ++row) {
        const QString line = displayText(entries_[row]);
        const int begin = row == startRow ? qBound(0, startColumn, line.size()) : 0;
        const int finish = row == endRow ? qBound(0, endColumn, line.size()) : line.size();
        result.append(line.mid(begin, qMax(0, finish - begin)));
    }
    return result.join('\n');
}

QVariantList LogListModel::findMatches(const QString& pattern, bool caseSensitive,
                                       bool regularExpression, bool wholeWord) const
{
    QVariantList result;
    if (pattern.isEmpty()) return result;
    QString expression = regularExpression ? pattern : QRegularExpression::escape(pattern);
    if (wholeWord)
        expression = QStringLiteral("\\b(?:%1)\\b").arg(expression);
    QRegularExpression::PatternOptions options = QRegularExpression::NoPatternOption;
    if (!caseSensitive) options |= QRegularExpression::CaseInsensitiveOption;
    QRegularExpression re(expression, options);
    if (!re.isValid()) return result;

    for (int row = 0; row < rowCount(); ++row) {
        const QString line = displayText(entries_[row]);
        auto it = re.globalMatch(line);
        while (it.hasNext()) {
            const auto match = it.next();
            QVariantMap item;
            item["row"] = row;
            item["start"] = match.capturedStart();
            item["length"] = match.capturedLength();
            result.append(item);
        }
    }
    return result;
}

void LogListModel::setHighlightRules(const QVariantList& rules)
{
    highlightRules_.clear();
    for (const auto& value : rules) {
        const auto rule = value.toMap();
        const QString pattern = rule.value("pattern").toString();
        if (pattern.isEmpty() || !rule.value("enabled", true).toBool()) continue;
        QString expression = rule.value("regularExpression").toBool()
            ? pattern : QRegularExpression::escape(pattern);
        if (rule.value("wholeWord").toBool())
            expression = QStringLiteral("\\b(?:%1)\\b").arg(expression);
        const auto options = rule.value("caseSensitive").toBool()
            ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption;
        QRegularExpression regex(expression, options);
        if (regex.isValid()) {
            regex.optimize();
            highlightRules_.push_back({regex, rule.value("color").toString(),
                                      rule.value("background").toString()});
        }
    }
    if (!entries_.empty())
        emit dataChanged(index(0), index(entries_.size() - 1),
                         {HtmlDisplayRole});
}

void LogListModel::setMaxEntries(int n)
{
    maxEntries_ = qMax(100, n);
    const int overflow = rowCount() - maxEntries_;
    if (overflow > 0) {
        beginRemoveRows({}, 0, overflow - 1);
        entries_.erase(entries_.begin(), entries_.begin() + overflow);
        endRemoveRows();
    }
}

// ═══════════════════════════════════════════════════════════
// SerialTabPage
// ═══════════════════════════════════════════════════════════

SerialTabPage::SerialTabPage(QObject* parent)
    : TabPage(parent)
    , connected_(false)
    , paused_(false)
    , showTimestamp_(true)
    , autoScroll_(true)
    , rxBytes_(0)
    , txBytes_(0)
{
    spdlog::debug("SerialTabPage::ctor: this={}", (void*)this);
    flushTimer_ = new QTimer(this);
    flushTimer_->setInterval(24);
    flushTimer_->setSingleShot(true);
    connect(flushTimer_, &QTimer::timeout, this, &SerialTabPage::onFlushTimer);

    remainderTimer_ = new QTimer(this);
    remainderTimer_->setInterval(50);
    remainderTimer_->setSingleShot(true);
    connect(remainderTimer_, &QTimer::timeout,
            this, &SerialTabPage::onRemainderTimeout);

    rawBurstTimer_ = new QTimer(this);
    rawBurstTimer_->setInterval(24);
    rawBurstTimer_->setSingleShot(true);
    connect(rawBurstTimer_, &QTimer::timeout,
            this, &SerialTabPage::onRawBurstTimeout);

    connect(&engine_, &SerialEngine::dataReceived,
            this, &SerialTabPage::onDataReceived);
    connect(&engine_, &SerialEngine::statusChanged,
            this, &SerialTabPage::onEngineStatusChanged);
    connect(&engine_, &SerialEngine::dataSent,
            this, &SerialTabPage::onDataSent);
}

SerialTabPage::~SerialTabPage()
{
    // 析构时直接关闭引擎，不发信号（避免析构期间信号触发未定义行为）
    engine_.close();
}

QString SerialTabPage::tabTitle() const
{
    if (!customTitle_.isEmpty()) return customTitle_;
    return QString::fromUtf8("[串口] %1").arg(portName_);
}

void SerialTabPage::connectTo(const QJsonObject& params)
{
    portName_ = params["port"].toString();
    updateConnParams(params);
    emit portNameChanged();
    emit tabTitleChanged();

    SerialConfig cfg;
    cfg.port       = portName_;
    cfg.baudrate   = params["baud"].toInt(115200);
    cfg.databits   = static_cast<QSerialPort::DataBits>(params["data_bits"].toInt(8));
    cfg.parity     = static_cast<QSerialPort::Parity>(params["parity"].toInt(0));
    cfg.stopbits   = static_cast<QSerialPort::StopBits>(params["stop_bits"].toInt(1));

    connectionTimer_.start();
    engine_.open(cfg);

    spdlog::info("SerialTabPage: connecting to {}", portName_.toStdString());
}

void SerialTabPage::updateConnParams(const QJsonObject& params)
{
    if (lastConnParams_ == params)
        return;
    lastConnParams_ = params;
    emit serialConfigChanged();
}

QString SerialTabPage::serialConfigText() const
{
    if (lastConnParams_.isEmpty()) return {};
    QChar parity = u'N';
    switch (lastConnParams_.value("parity").toInt()) {
    case QSerialPort::OddParity: parity = u'O'; break;
    case QSerialPort::EvenParity: parity = u'E'; break;
    case QSerialPort::MarkParity: parity = u'M'; break;
    case QSerialPort::SpaceParity: parity = u'S'; break;
    default: break;
    }
    const int stop = lastConnParams_.value("stop_bits").toInt(QSerialPort::OneStop);
    const QString stops = stop == QSerialPort::OneAndHalfStop ? QStringLiteral("1.5")
                                                            : QString::number(stop);
    return QStringLiteral("%1 %2%3%4")
        .arg(lastConnParams_.value("baud").toInt(115200))
        .arg(lastConnParams_.value("data_bits").toInt(8)).arg(parity, stops);
}

QString SerialTabPage::uptimeText() const
{
    if (!uptimeTimer_.isValid()) return QStringLiteral("--:--:--");
    const qint64 seconds = uptimeTimer_.elapsed() / 1000;
    return QStringLiteral("%1:%2:%3")
        .arg(seconds / 3600, 2, 10, QLatin1Char('0'))
        .arg((seconds / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

void SerialTabPage::closeConnection()
{
    flushRawBurst();
    flushRemainder();
    flushPending();
    engine_.close();
    uptimeTimer_.invalidate();
    connected_ = false;
    emit connectedChanged();
    emit statusChanged(false);
}

void SerialTabPage::clearContent()
{
    QMutexLocker lock(&pendingMutex_);
    pendingEntries_.clear();
    logBuffer_.clear();
    logModel_.clear();
    remainder_.clear();
    remainderTimer_->stop();
    remainderTimestamp_.clear();
    rawBurst_.clear();
    rawBurstTimestamp_.clear();
    rawBurstTimer_->stop();
    rxBytes_ = 0;
    txBytes_ = 0;
    emit rxBytesChanged(0);
    emit txBytesChanged(0);
}

void SerialTabPage::exportContent(const QString& path)
{
    bool ok = LogExporter::exportToJson(logBuffer_.getAll(), portName_, path);
    if (ok) {
        spdlog::info("SerialTabPage: exported {} entries to {} (JSON)",
                     logBuffer_.size(), path.toStdString());
    }
}

// ── QML 可调用 ──────────────────────────────────────────

void SerialTabPage::reconnect()
{
    if (connected_) return;
    if (lastConnParams_.isEmpty()) return;

    SerialConfig cfg;
    cfg.port       = lastConnParams_["port"].toString();
    cfg.baudrate   = lastConnParams_["baud"].toInt(115200);
    cfg.databits   = static_cast<QSerialPort::DataBits>(lastConnParams_["data_bits"].toInt(8));
    cfg.parity     = static_cast<QSerialPort::Parity>(lastConnParams_["parity"].toInt(0));
    cfg.stopbits   = static_cast<QSerialPort::StopBits>(lastConnParams_["stop_bits"].toInt(1));

    connectionTimer_.restart();
    engine_.open(cfg);
    spdlog::info("SerialTabPage: reconnecting to {}", portName_.toStdString());
}

qint64 SerialTabPage::sendText(const QString& text, const QString& append,
                              const QString& source, const QString& name)
{
    const QString ending = SerialEngine::normalizeAppend(append);
    const QByteArray data = SerialEngine::textPayload(text, ending);
    const qint64 sent = sendRaw(data);
    if (sent > 0 && sent == data.size()) {
        emit commandSent({
            {"format", QStringLiteral("text")}, {"payload", text}, {"ending", ending},
            {"source", source}, {"name", name}
        });
    }
    return sent;
}

qint64 SerialTabPage::sendHex(const QString& hex, const QString& source, const QString& name)
{
    const QByteArray data = QByteArray::fromHex(hex.toUtf8().replace(' ', ""));
    const qint64 sent = sendRaw(data);
    if (sent > 0 && sent == data.size()) {
        emit commandSent({
            {"format", QStringLiteral("hex")},
            {"payload", QString::fromLatin1(data.toHex(' ').toUpper())},
            {"ending", QStringLiteral("NONE")}, {"source", source}, {"name", name}
        });
    }
    return sent;
}

qint64 SerialTabPage::sendRaw(const QByteArray& data)
{
    if (!connected_) return 0;

    const qint64 sent = engine_.sendRaw(data);
    if (sent > 0) {
        txBytes_ += sent;
        emit txBytesChanged(txBytes_);
        appendTxEntry(data.left(sent));
    }
    return sent;
}

void SerialTabPage::setFilter(const QString& keyword)
{
    filter_ = keyword;
    emit filterChanged();

    if (filter_.isEmpty()) {
        rebuildModel();
    } else {
        auto filtered = logBuffer_.getFiltered(filter_);
        logModel_.rebuild(filtered);
    }
}

void SerialTabPage::setReceiveDisplayMode(int mode)
{
    if (mode < static_cast<int>(LogDisplayMode::Auto) ||
        mode > static_cast<int>(LogDisplayMode::Hex))
        return;
    const auto next = static_cast<LogDisplayMode>(mode);
    if (displayMode_ == next) return;
    flushRawBurst();
    flushRemainder();
    displayMode_ = next;
    logModel_.setDisplayMode(next);
    emit receiveDisplayModeChanged();
    if (logModel_.rowCount() > 0)
        emit logModel_.dataChanged(logModel_.index(0), logModel_.index(logModel_.rowCount() - 1),
                                   {LogListModel::DisplayRole, LogListModel::HtmlDisplayRole,
                                    LogListModel::PlainDisplayRole});
}

void SerialTabPage::setPaused(bool p)
{
    paused_ = p;
    emit pausedChanged();
    if (!p) {
        // 恢复时刷新
        flushPending();
        if (!filter_.isEmpty()) {
            auto filtered = logBuffer_.getFiltered(filter_);
            logModel_.rebuild(filtered);
        } else {
            rebuildModel();
        }
    }
}

void SerialTabPage::setShowTimestamp(bool show)
{
    if (showTimestamp_ == show) return;
    showTimestamp_ = show;
    logModel_.setShowTimestamp(show);
    emit showTimestampChanged();
    if (logModel_.rowCount() > 0)
        emit logModel_.dataChanged(logModel_.index(0), logModel_.index(logModel_.rowCount() - 1),
                                   {LogListModel::DisplayRole, LogListModel::HtmlDisplayRole,
                                    LogListModel::PlainDisplayRole});
}

void SerialTabPage::setAutoScroll(bool enabled)
{
    if (autoScroll_ == enabled) return;
    autoScroll_ = enabled;
    emit autoScrollChanged();
}

void SerialTabPage::applyLogSettings(int maxLines, bool autoScroll)
{
    setAutoScroll(autoScroll);
    const int limit = qBound(100, maxLines, 1000000);
    const int previousLimit = logBuffer_.maxSize();
    if (limit == previousLimit) return;

    if (!paused_) flushPending();
    logBuffer_.setMaxSize(limit);
    logModel_.setMaxEntries(limit);
    if (!paused_ && limit < previousLimit && !filter_.isEmpty())
        rebuildModel();
}

void SerialTabPage::clearLogs()
{
    clearContent();
}

bool SerialTabPage::exportLogs(const QString& path)
{
    return LogExporter::exportToJson(logBuffer_.getAll(), portName_, path);
}

bool SerialTabPage::exportLogsText(const QString& path)
{
    return LogExporter::exportToText(logBuffer_.getAll(), portName_, path, displayMode_);
}

void SerialTabPage::setPortName(const QString& name)
{
    portName_ = name;
    emit portNameChanged();
    emit tabTitleChanged();
}

void SerialTabPage::insertSeparator(const QString& text)
{
    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");
    entry.level = "SYS";
    entry.text = text;
    entry.rawBytes = text.toUtf8();
    entry.portName = portName_;

    appendEntry(entry);
}

// ── 内部逻辑 ────────────────────────────────────────────

void SerialTabPage::onDataReceived(const QByteArray& data, const QString& port)
{
    Q_UNUSED(port);
    if (data.isEmpty()) return;

    rxBytes_ += data.size();
    emit rxBytesChanged(rxBytes_);

    constexpr qsizetype maxBurstBytes = 4096;
    const QString received = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");
    qsizetype offset = 0;
    while (offset < data.size()) {
        if (rawBurst_.isEmpty())
            rawBurstTimestamp_ = received;
        const qsizetype length = qMin(maxBurstBytes - rawBurst_.size(), data.size() - offset);
        rawBurst_.append(data.constData() + offset, length);
        offset += length;
        if (rawBurst_.size() == maxBurstBytes)
            flushRawBurst();
    }
    // 持续接收时也要按时刷新，不能每次收到数据都重新计时。
    if (!rawBurst_.isEmpty() && !rawBurstTimer_->isActive())
        rawBurstTimer_->start();
}

void SerialTabPage::processData(const QByteArray& data, const QString& timestamp)
{
    const QString previousTimestamp = remainder_.isEmpty() ? timestamp : remainderTimestamp_;
    QByteArray combined = remainder_ + data;
    remainder_.clear();
    remainderTimer_->stop();

    // 文本模式按字节查找换行，避免 QString 往返破坏非 UTF-8 数据。
    int start = 0;
    for (int i = 0; i < combined.size(); ++i) {
        const char ch = combined.at(i);
        if (ch != '\r' && ch != '\n') continue;
        if (ch == '\r' && i + 1 == combined.size()) break;
        int end = i + 1;
        if (ch == '\r' && end < combined.size() && combined.at(end) == '\n') {
            ++end;
            ++i;
        }
        appendRxEntry(combined.mid(start, end - start), start == 0 ? previousTimestamp : timestamp);
        start = end;
    }
    remainder_ = combined.mid(start);
    remainderTimestamp_ = start == 0 ? previousTimestamp : timestamp;
    if (remainder_.size() >= 65536) {
        const QByteArray bounded = remainder_;
        remainder_.clear();
        appendRxEntry(bounded, remainderTimestamp_);
    } else if (!remainder_.isEmpty()) {
        remainderTimer_->start();
    }
}

void SerialTabPage::onEngineStatusChanged(const QString& port, bool connected,
                                          const SerialConfig& config)
{
    Q_UNUSED(port);
    Q_UNUSED(config);

    if (connected && !uptimeTimer_.isValid())
        uptimeTimer_.start();
    else if (!connected)
        uptimeTimer_.invalidate();
    connected_ = connected;
    emit connectedChanged();
    emit statusChanged(connected);

    if (connected) {
        qint64 elapsed = connectionTimer_.elapsed();
        spdlog::info("SerialTabPage: {} connected in {}ms",
                     portName_.toStdString(), elapsed);
    } else {
        spdlog::info("SerialTabPage: {} disconnected", portName_.toStdString());
    }
}

void SerialTabPage::onDataSent(const QString& port, qint64 bytes)
{
    Q_UNUSED(port);
    Q_UNUSED(bytes);
}

void SerialTabPage::onFlushTimer()
{
    flushPending();
}

void SerialTabPage::onRemainderTimeout()
{
    flushRemainder();
}

void SerialTabPage::onRawBurstTimeout()
{
    flushRawBurst();
}

void SerialTabPage::appendEntry(const LogEntry& entry)
{
    logBuffer_.append(entry);
    emit logEntryCreated(entry);

    if (paused_) return;
    {
        QMutexLocker lock(&pendingMutex_);
        if (static_cast<int>(pendingEntries_.size()) >= logModel_.maxEntries())
            pendingEntries_.pop_front();
        pendingEntries_.push_back(entry);
    }
    if (!flushTimer_->isActive())
        flushTimer_->start();
}

void SerialTabPage::appendRxEntry(const QByteArray& rawData,
                                  const QString& timestamp)
{
    if (rawData.isEmpty()) return;
    LogEntry entry = LogParser::parseLine(rawData, portName_);
    if (!timestamp.isEmpty()) entry.timestamp = timestamp;
    if (entry.level.isEmpty())
        entry.level = QStringLiteral("RX");
    appendEntry(entry);
}

void SerialTabPage::appendTxEntry(const QByteArray& rawData)
{
    if (rawData.isEmpty()) return;
    LogEntry entry = LogParser::parseLine(rawData, portName_);
    entry.level = QStringLiteral("TX");
    appendEntry(entry);
}

void SerialTabPage::flushRemainder()
{
    remainderTimer_->stop();
    if (remainder_.isEmpty()) return;
    const QByteArray data = remainder_;
    remainder_.clear();
    appendRxEntry(data, remainderTimestamp_);
    remainderTimestamp_.clear();
}

void SerialTabPage::flushRawBurst()
{
    rawBurstTimer_->stop();
    if (rawBurst_.isEmpty()) return;
    const QByteArray data = rawBurst_;
    const QString timestamp = rawBurstTimestamp_.isEmpty()
        ? QDateTime::currentDateTime().toString("hh:mm:ss.zzz")
        : rawBurstTimestamp_;
    rawBurst_.clear();
    rawBurstTimestamp_.clear();

    emit rawDataReceived(data, portName_, timestamp);
    if (LogParser::displaysAsHex(data, displayMode_)) {
        flushRemainder();
        appendRxEntry(data, timestamp);
    } else {
        processData(data, timestamp);
    }
}

void SerialTabPage::flushPending()
{
    QVector<LogEntry> batch;
    {
        QMutexLocker lock(&pendingMutex_);
        if (pendingEntries_.empty()) return;
        batch.reserve(pendingEntries_.size());
        while (!pendingEntries_.empty()) {
            batch.append(pendingEntries_.front());
            pendingEntries_.pop_front();
        }
    }

    if (filter_.isEmpty()) {
        logModel_.appendBatch(batch);
    } else {
        // 带过滤: 只添加匹配的行
        QVector<LogEntry> filtered;
        for (const auto& e : batch) {
            if (e.text.contains(filter_, Qt::CaseInsensitive))
                filtered.append(e);
        }
        if (!filtered.isEmpty())
            logModel_.appendBatch(filtered);
    }
}

void SerialTabPage::rebuildModel()
{
    if (filter_.isEmpty()) {
        logModel_.rebuild(logBuffer_.getAll());
    } else {
        logModel_.rebuild(logBuffer_.getFiltered(filter_));
    }
}

QJsonArray SerialTabPage::getRecentLogs(int count) const
{
    QJsonArray arr;
    QVector<LogEntry> entries = logBuffer_.getRecent(count);
    for (const auto& e : entries) {
        QJsonObject obj;
        obj["timestamp"] = e.timestamp;
        obj["level"] = e.level;
        obj["text"] = e.text;
        obj["raw_hex"] = QString::fromLatin1(e.rawBytes.toHex(' ').toUpper());
        obj["port"] = e.portName;
        arr.append(obj);
    }
    return arr;
}
