#ifndef LOG_PARSER_H
#define LOG_PARSER_H

#include <QString>
#include <QStringList>
#include <QByteArray>
#include "log_buffer.h"

enum class LogDisplayMode {
    Auto,
    Text,
    Hex,
    Hci
};

class LogParser {
public:
    static QStringList extractLines(const QByteArray& data, QByteArray& remainder);

    static QString detectLevel(const QString& line);

    static LogEntry parseLine(const QByteArray& rawData, const QString& portName);

    static QString formatDisplay(const LogEntry& entry, bool showTimestamp);

    /// 将 ANSI 转义码转为 HTML <span> 颜色标签 (用于 QML RichText)
    static QString ansiToHtml(const QString& text);

    /// 剥离 ANSI 转义码 (纯文本)
    static QString stripAnsi(const QString& text);

    static QString formatHex(const QByteArray& data, int baseOffset = 0);

    /// 单行紧凑 HEX，用于协议帧主视图与二进制文本兜底显示。
    static QString formatCompactHex(const QByteArray& data);

    /// 判断数据是否不适合作为普通 UTF-8 文本显示。
    static bool isBinaryData(const QByteArray& data);
    static bool displaysAsHex(const QByteArray& data, LogDisplayMode mode);
    static bool isTextContinuation(const QByteArray& prefix, const QByteArray& tail);
    static QString decodeEscapedText(const QByteArray& data);

    static QString levelColorHex(const QString& level);

    /// 判断日志行是否为 Zephyr 格式 (含 <inf>/<wrn>/<err>/<dbg>/<trc> 级别标签)
    static bool isZephyrLine(const QString& text);

    /// Zephyr 级别规范色 (inf=绿, wrn=黄, err=红, dbg=青, trc=灰)
    static QString zephyrColorHex(const QString& level);

private:
    LogParser() = default;
};

#endif
