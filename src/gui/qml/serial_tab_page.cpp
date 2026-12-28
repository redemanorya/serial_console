#include "hci_h4.h"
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
    traceTimer_.setSingleShot(true);
    connect(&traceTimer_,&QTimer::timeout,this,&LogListModel::scanTrace);
}

void LogListModel::restartTrace()
{
    traceTimer_.stop();
    frames_.clear(); expanded_.clear();
    cursor_=base_=0;
    pendingFrom_=-1;
    if(traceEnabled_ && rowCount()) traceTimer_.start(0);
}

void LogListModel::setTraceEnabled(bool enabled)
{
    if(traceEnabled_==enabled) return;
    traceEnabled_=enabled;
    restartTrace();
    emit traceEnabledChanged();
    if(!enabled && rowCount()) emit dataChanged(index(0),index(rowCount()-1),{TraceRole});
}

void LogListModel::toggleTraceRow(int row)
{
    const auto key=base_+row;
    if(!frames_.contains(key)) return;
    if(!expanded_.remove(key)) expanded_.insert(key);
    emit dataChanged(index(row),index(row),{TraceRole});
}

QVariantList LogListModel::analyzeSelection(const QString& text, int first, int last) const
{
    if (first < 0 || last < first || last >= rowCount()) return BtLog::selection(text);
    return BtLog::selection(text, [&](int i) -> const LogEntry& { return entries_[first + i]; },
                            last - first + 1);
}

void LogListModel::removeOldest(int count)
{
    if (count <= 0) return;
    beginRemoveRows({}, 0, count - 1);
    if (traceEnabled_) {
        base_+=count;
        cursor_=qMax(cursor_,base_);
        if(pendingFrom_<base_) pendingFrom_=-1;
        // Drop any annotation whose first line has rolled out of the log.
        while(!frames_.isEmpty() && frames_.firstKey()-frames_.first().lines+1<base_) {
            expanded_.remove(frames_.firstKey());
            frames_.erase(frames_.begin());
        }
    }
    entries_.erase(entries_.begin(), entries_.begin() + count);
    endRemoveRows();
    // Surviving rows near the new head may have lost their supporting request.
    if (!frames_.isEmpty() && frames_.firstKey() < base_ + BtLog::contextRows)
        emit dataChanged(index(0), index(qMin(rowCount(), BtLog::contextRows) - 1), {TraceRole});
}

void LogListModel::retryTail(bool replaced)
{
    if(!traceEnabled_) return;
    const auto last=base_+rowCount()-1;
    if(pendingFrom_>=base_) {
        cursor_=qMin(cursor_,pendingFrom_);
        pendingFrom_=-1;
        auto it=frames_.lowerBound(cursor_);
        if(it!=frames_.end()) {
            while(it!=frames_.end()) {
                expanded_.remove(it.key());
                it=frames_.erase(it);
            }
            emit dataChanged(index(cursor_-base_),index(rowCount()-1),{TraceRole});
        }
    }
    if(cursor_>last) {
        if(replaced) cursor_=last;
        // A partial continuation can end in half a hex byte. Revisit the
        // preceding unfinished frame when the serial reader completes it.
        const qint64 begin=replaced ? last-1 : last;
        for(auto it=frames_.lowerBound(begin);it!=frames_.end();) {
            if((it->incomplete() && !it->mixedLog) || (replaced && it.key()==last)) {
                cursor_=qMin(cursor_,it.key()-it->lines+1);
                const int row=int(it.key()-base_);
                expanded_.remove(it.key());
                it=frames_.erase(it);
                emit dataChanged(index(row),index(row),{TraceRole});
            } else ++it;
        }
    }
    if(!traceTimer_.isActive()) traceTimer_.start(0);
}

void LogListModel::scanTrace()
{
    if(!traceEnabled_) return;
    const BtLog::Reader row=[this](int i)->const LogEntry&{return entries_[i];};
    int first=-1,last=-1;
    QElapsedTimer budget;
    budget.start();
    while(cursor_<base_+rowCount() && budget.elapsed()<5) {
        bool pending=false;
        auto f=BtLog::read(row,int(cursor_-base_),rowCount(),false,&pending);
        if(pending && pendingFrom_<0) pendingFrom_=cursor_;
        cursor_+=f.lines;
        if(f.bytes.isEmpty()) continue;
        frames_.insert(cursor_-1,f);
        last=int(cursor_-1-base_);
        if(first<0) first=last;
    }
    if(first>=0) emit dataChanged(index(first),index(last),{TraceRole});
    if(cursor_<base_+rowCount()) traceTimer_.start(1);
    else if(first>=0) emit traceCaughtUp();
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
    case TraceRole: {
        const auto key=base_+index.row();
        auto it=frames_.constFind(key);
        if(it==frames_.cend()) return QVariantMap{};
        const BtLog::Reader row = [this](int i) -> const LogEntry& { return entries_[i]; };
        auto result=it->describe(row, index.row() - it->lines + 1, rowCount());
        result["expanded"]=expanded_.contains(key);
        return result;
    }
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
        {PlainDisplayRole, "plainDisplay"},
        {TraceRole, "btFrame"}
    };
}

void LogListModel::refreshMixedRows(int changedRow)
{
    // A late or provisional HEX tail can add or withdraw a candidate.
    if (!traceEnabled_) return;
    for (int i = qMax(0, changedRow - BtLog::contextRows); i < changedRow; ++i) {
        const auto frame = frames_.constFind(base_ + i);
        if (frame != frames_.cend() && frame->mixedLog)
            emit dataChanged(index(i), index(i), {TraceRole});
    }
}

void LogListModel::appendBatch(const QVector<LogEntry>& entries)
{
    if (entries.isEmpty()) return;

    retryTail(false);
    const int incoming = qMin(maxEntries_, static_cast<int>(entries.size()));
    removeOldest(rowCount() + incoming - maxEntries_);

    const int oldCount = rowCount();
    beginInsertRows({}, oldCount, oldCount + incoming - 1);
    entries_.insert(entries_.end(), entries.cend() - incoming, entries.cend());
    endInsertRows();
    refreshMixedRows(oldCount);
}

void LogListModel::replaceLast(const LogEntry& entry)
{
    if (entries_.empty()) return;
    entries_.back() = entry;
    retryTail(true);
    refreshMixedRows(rowCount() - 1);
    const auto last = index(rowCount() - 1);
    emit dataChanged(last, last);
}

void LogListModel::rebuild(const QVector<LogEntry>& entries)
{
    beginResetModel();
    const int count = qMin(maxEntries_, static_cast<int>(entries.size()));
    entries_.assign(entries.cend() - count, entries.cend());
    restartTrace();
    endResetModel();
}

void LogListModel::clear()
{
    beginResetModel();
    entries_.clear();
    restartTrace();
    endResetModel();
}

QString LogListModel::getText(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    return displayText(entries_[row]);
}

void LogListModel::setTimeColor(QString s)
{
    const QColor c(s);
    s=c.isValid()?c.name():QString();
    if (timeColor_==s) return;
    timeColor_=s;
    emit timeColorChanged();
    if (rowCount()) emit dataChanged(index(0),index(rowCount()-1),{HtmlDisplayRole});
}

QVariantMap LogListModel::hciDetail(int row) const
{
    if (row<0 || row>=rowCount()) return {};
    return Hci::decode(entries_[row].rawBytes);
}

QString LogListModel::displayText(const LogEntry& entry) const
{
    if (displayMode_==LogDisplayMode::Hci && !entry.rawBytes.isEmpty()) {
        const QString prefix=showTimestamp_ ? "["+entry.timestamp+"] " : "";
        return prefix+entry.level+"  "+Hci::decode(entry.rawBytes,false)["title"].toString()
            +" · "+QString::number(entry.rawBytes.size())+" B";
    }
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
    if (!timeColor_.isEmpty()) return timeColor_;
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

    if (displayMode_==LogDisplayMode::Hci || !highlightRules_.isEmpty() || LogParser::displaysAsHex(entry.rawBytes, displayMode_))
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
    removeOldest(rowCount() - maxEntries_);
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
    packetTimeout_.setSingleShot(true);
    packetTimeout_.setTimerType(Qt::PreciseTimer);
    timed_.setTimerType(Qt::PreciseTimer);
    connect(&packetTimeout_, &QTimer::timeout, this, &SerialTabPage::flushPacket);
    connect(&timed_, &QTimer::timeout, this, &SerialTabPage::tick);
    flushTimer_ = new QTimer(this);
    flushTimer_->setInterval(24);
    flushTimer_->setSingleShot(true);
    connect(flushTimer_, &QTimer::timeout, this, &SerialTabPage::onFlushTimer);

    remainderTimer_ = new QTimer(this);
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
    timed_.stop();
    disconnect(&engine_,nullptr,this,nullptr);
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
    cfg.flowcontrol = static_cast<QSerialPort::FlowControl>(params["flow_control"].toInt());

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
    stopTimed();
    flushRawBurst();
    flushPacket();
    flushRemainder();
    flushPending();
    ++logSequence_;
    engine_.close();
    uptimeTimer_.invalidate();
    connected_ = false;
    emit connectedChanged();
    emit statusChanged(false);
}

void SerialTabPage::clearContent()
{
    packetTimeout_.stop();
    packet_.clear();
    emit waitingChanged();
    QMutexLocker lock(&pendingMutex_);
    pendingEntries_.clear();
    logBuffer_.clear();
    logModel_.clear();
    remainder_.clear();
    publishedBytes_ = 0;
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
    cfg.flowcontrol = static_cast<QSerialPort::FlowControl>(lastConnParams_["flow_control"].toInt());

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

    const qint64 sent = writeBytes(data);
    if (sent > 0) {
        txBytes_ += sent;
        emit txBytesChanged(txBytes_);
        appendTxEntry(data.left(sent));
    }
    return sent;
}

void SerialTabPage::setFilter(const QString& keyword)
{
    flushPending();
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
        mode > static_cast<int>(LogDisplayMode::Hci))
        return;
    const auto next = static_cast<LogDisplayMode>(mode);
    if (displayMode_ == next) return;
    flushRawBurst();
    flushPacket();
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
    if (portName_ != name) ++logSequence_;
    portName_ = name;
    emit portNameChanged();
    emit tabTitleChanged();
}

void SerialTabPage::insertSeparator(const QString& text)
{
    flushRawBurst();
    flushRemainder();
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
    if ((!portName_.isEmpty() && port!=portName_) || data.isEmpty()) return;

    rxBytes_ += data.size();
    emit rxBytesChanged(rxBytes_);

    constexpr qsizetype maxBurstBytes = 4096;
    const QString received = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");
    // Deliver RX to IPC before any display buffering, packet deadlines or pause.
    for (qsizetype i=0;i<data.size();i+=maxBurstBytes)
        emit rawDataReceived(data.mid(i,maxBurstBytes), portName_, received);
    if (displayMode_ == LogDisplayMode::Hci || splitMode_) {
        acceptPacketBytes(data, received);
        return;
    }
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

static QByteArray strictHex(QString s)
{
    s.remove(QRegularExpression("\\s+"));
    if (s.isEmpty() || s.size()%2 || s.contains(QRegularExpression("[^0-9a-fA-F]"))) return {};
    return QByteArray::fromHex(s.toLatin1());
}

int SerialTabPage::payloadSize(QString text,bool hex,QString ending) const
{
    return hex ? strictHex(text).size() : SerialEngine::textPayload(text,ending).size();
}

bool SerialTabPage::setSplit(int mode, const QString& arg)
{
    const auto delimiter = mode==3 ? strictHex(arg) : QByteArray();
    if (mode<0 || mode>3 || (mode==3 && (delimiter.isEmpty() || delimiter.size()>64))
        || ((mode==1 || mode==2) && (arg.toInt()<1 || arg.toInt()>65536))) return false;
    flushRawBurst();
    flushPacket();
    flushRemainder();
    splitMode_=mode;
    splitArg_=arg;
    delimiter_=delimiter;
    emit splitChanged();
    return true;
}

void SerialTabPage::flushPacket()
{
    packetTimeout_.stop();
    if (!packet_.isEmpty()) appendRxEntry(packet_,packetTimestamp_);
    packet_.clear();
    emit waitingChanged();
}

void SerialTabPage::acceptPacketBytes(const QByteArray& data,const QString& timestamp)
{
    const bool hci=displayMode_==LogDisplayMode::Hci;
    if (packet_.isEmpty()) packetTimestamp_=timestamp;
    const int previous=packet_.size();
    packet_.append(data);
    qsizetype start=0;
    while (start<packet_.size()) {
        const auto tail=QByteArrayView(packet_).sliced(start);
        qsizetype n=0;
        if (hci) {
            n=Hci::length(tail);
            if (n<0) {
                n=1;
                while (n<tail.size() && Hci::length(tail.sliced(n))<0) ++n;
            }
        } else if (splitMode_==2) n=splitArg_.toInt();
        else if (splitMode_==3) {
            const auto at=tail.indexOf(delimiter_,start?0:qMax<qsizetype>(0,previous-delimiter_.size()+1));
            if (at>=0) n=at+delimiter_.size();
        }
        if (!hci && (!n || n>65536) && tail.size()>=65536) n=65536;
        if (n<=0 || n>tail.size()) break;
        appendRxEntry(packet_.mid(start,n),packetTimestamp_);
        packetTimestamp_=timestamp;
        start+=n;
    }
    packet_.remove(0,start);
    if (previous || !packet_.isEmpty()) emit waitingChanged();
    packetTimeout_.stop();
    if (!packet_.isEmpty() && (hci || splitMode_==1))
        packetTimeout_.start(hci?2000:splitArg_.toInt());
}

bool SerialTabPage::startTimed(QString text,bool hex,QString ending,int period,int count)
{
    if (sending() || !connected_ || period<20 || period>3600000 ||
        count<0 || count>99999 || text.isEmpty()) return false;
    ending=hex?"NONE":SerialEngine::normalizeAppend(ending);
    snapshot_=hex?strictHex(text):SerialEngine::textPayload(text,ending);
    if (snapshot_.isEmpty() || snapshot_.size()>65536) return false;
    sentCount_=0;
    sendError_.clear();
    repeat_=count;
    timed_.start(period);
    tick();
    if (!sentCount_) return false;
    emit commandSent({{"format",hex?"hex":"text"},{"payload",text},{"ending",ending},
                      {"source","GUI"},{"name","定时发送"}});
    return true;
}

void SerialTabPage::tick()
{
    if (sendRaw(snapshot_)!=snapshot_.size()) {
        sendError_="写入失败，已停止";
        stopTimed();
        return;
    }
    if (++sentCount_==repeat_) stopTimed();
    else emit timingChanged();
}

void SerialTabPage::stopTimed()
{
    timed_.stop();
    snapshot_.clear();
    emit timingChanged();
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
        publishLine(combined.mid(start, end - start), start == 0 ? previousTimestamp : timestamp);
        start = end;
    }
    remainder_ = combined.mid(start);
    remainderTimestamp_ = start == 0 ? previousTimestamp : timestamp;
    if (remainder_.size() >= 65536) {
        const QByteArray bounded = remainder_;
        remainder_.clear();
        publishLine(bounded, remainderTimestamp_);
    } else if (!remainder_.isEmpty()) {
        remainderTimer_->start(50);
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
    if (!connected) { stopTimed(); flushRawBurst(); flushPacket(); flushRemainder(); }
    // Keep history visible across reconnects, but never join the two sessions.
    if (!connected || !connected_) ++logSequence_;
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
    // Display partial text after 50 ms, then update the same row on continuation.
    // Limit the join window so separate, unterminated messages stay independent.
    if (remainder_.isEmpty() || publishedBytes_ == remainder_.size()) {
        flushRemainder();
        return;
    }
    publishLine(remainder_, remainderTimestamp_);
    publishedBytes_ = remainder_.size();
    remainderTimer_->start(450);
}

void SerialTabPage::onRawBurstTimeout()
{
    flushRawBurst();
}

void SerialTabPage::appendEntry(LogEntry entry)
{
    entry.sequence = ++logSequence_;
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
    if (entry.level.isEmpty() || displayMode_==LogDisplayMode::Hci)
        entry.level = QStringLiteral("RX");
    appendEntry(entry);
}

void SerialTabPage::appendTxEntry(const QByteArray& rawData)
{
    if (rawData.isEmpty()) return;
    LogEntry entry = LogParser::parseLine(rawData, portName_);
    entry.level = QStringLiteral("TX");
    if (displayMode_ == LogDisplayMode::Auto || displayMode_ == LogDisplayMode::Text) {
        flushRawBurst();
        flushRemainder();
    }
    appendEntry(entry);
}

// Only the tail can be provisional. TX, SYS, disconnect and display-mode
// changes finalize it before another entry can take its place.
void SerialTabPage::publishLine(const QByteArray& data, const QString& stamp)
{
    if (!publishedBytes_) {
        appendRxEntry(data, stamp);
        return;
    }

    const qsizetype prefix = publishedBytes_;
    publishedBytes_ = 0;
    if (prefix == data.size()) return;

    auto line = LogParser::parseLine(data, portName_);
    line.sequence = logSequence_;
    line.timestamp = stamp;
    if (line.level.isEmpty()) line.level = QStringLiteral("RX");
    logBuffer_.replaceLast(line);
    if (!paused_) {
        if (!filter_.isEmpty()) {
            flushPending();
            rebuildModel();
        } else if (!pendingEntries_.empty()) {
            pendingEntries_.back() = line;
        } else {
            logModel_.replaceLast(line);
        }
    }
    // Legacy streaming subscribers already received the prefix. Raw IPC is
    // emitted once at receipt and is independent of the display path.
    auto delta = LogParser::parseLine(data.mid(prefix), portName_);
    if (delta.level.isEmpty()) delta.level = QStringLiteral("RX");
    delta.timestamp = stamp;
    emit logEntryCreated(delta);
}

void SerialTabPage::flushRemainder()
{
    remainderTimer_->stop();
    if (remainder_.isEmpty()) return;
    const QByteArray data = remainder_;
    remainder_.clear();
    publishLine(data, remainderTimestamp_);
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

    if (LogParser::displaysAsHex(data, displayMode_) &&
        !(displayMode_ == LogDisplayMode::Auto && LogParser::isTextContinuation(remainder_, data))) {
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

QJsonObject SerialTabPage::recentHci(int count) const
{
    // A CLI read is independent of the display filter, pause, and overlay.
    const auto entries=logBuffer_.getRecent(qBound(1,count,500));
    const BtLog::Reader row=[&](int i)->const LogEntry&{return entries[i];};
    QJsonArray frames;
    for(int i=0;i<entries.size();) {
        auto f=BtLog::read(row,i,entries.size());
        if(!f.bytes.isEmpty()) {
            auto obj=QJsonObject::fromVariantMap(f.describe(row, i, entries.size()));
            obj["timestamp"]=entries[i].timestamp;
            obj["row"]=i;
            obj["serial_level"]=entries[i].level;
            frames.append(obj);
        }
        i+=f.lines;
    }
    return {{"port",portName_},{"scanned_count",entries.size()},
            {"frame_count",frames.size()},{"frames",frames}};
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
        if (displayMode_==LogDisplayMode::Hci && !e.rawBytes.isEmpty())
            obj["hci"]=QJsonObject::fromVariantMap(Hci::decode(e.rawBytes,false));
        arr.append(obj);
    }
    return arr;
}
