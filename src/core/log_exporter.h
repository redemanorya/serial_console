#ifndef LOG_EXPORTER_H
#define LOG_EXPORTER_H

#include <QString>
#include <QVector>
#include "log_parser.h"

class LogExporter {
public:
    static bool exportToJson(
        const QVector<LogEntry>& entries,
        const QString& sourcePort,
        const QString& filePath);

    static QString generateJson(
        const QVector<LogEntry>& entries,
        const QString& sourcePort);

    static bool exportToText(
        const QVector<LogEntry>& entries,
        const QString& sourcePort,
        const QString& filePath,
        LogDisplayMode mode = LogDisplayMode::Auto);

    static QString generateText(
        const QVector<LogEntry>& entries,
        const QString& sourcePort,
        LogDisplayMode mode = LogDisplayMode::Auto);

private:
    LogExporter() = default;
};

#endif
