#include "log_exporter.h"
#include "log_parser.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <spdlog/spdlog.h>

bool LogExporter::exportToJson(
    const QVector<LogEntry>& entries,
    const QString& sourcePort,
    const QString& filePath)
{
    QString json = generateJson(entries, sourcePort);

    QFileInfo fi(filePath);
    QDir().mkpath(fi.absolutePath());

    spdlog::info("Export: target path=\"{}\", absPath=\"{}\", dir=\"{}\"",
                 filePath.toStdString(), fi.absoluteFilePath().toStdString(),
                 fi.absolutePath().toStdString());

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        spdlog::error("Cannot open export file: {} (error: {})",
                      filePath.toStdString(), file.errorString().toStdString());
        return false;
    }

    QByteArray utf8json = json.toUtf8();
    qint64 written = file.write(utf8json);
    file.flush();
    file.close();

    if (written != utf8json.size()) {
        spdlog::error("Failed to write all data to export file: {} (written {} / expected {})",
                      filePath.toStdString(), written, utf8json.size());
        return false;
    }

    // 验证文件确实存在
    if (!QFileInfo::exists(filePath)) {
        spdlog::error("Export file not found after write: {}", filePath.toStdString());
        return false;
    }

    spdlog::info("Exported {} entries to {} ({} bytes)",
                 entries.size(), filePath.toStdString(), written);
    return true;
}

QString LogExporter::generateJson(
    const QVector<LogEntry>& entries,
    const QString& sourcePort)
{
    QJsonObject root;
    root["export_time"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    root["source"] = sourcePort;
    root["entry_count"] = entries.size();

    QJsonArray entriesArr;
    for (const auto& entry : entries) {
        QJsonObject obj;
        obj["timestamp"] = entry.timestamp;
        obj["level"] = entry.level;
        obj["text"] = entry.text;
        obj["raw_hex"] = QString::fromLatin1(entry.rawBytes.toHex());
        obj["port"] = entry.portName;
        entriesArr.append(obj);
    }
    root["entries"] = entriesArr;

    QJsonDocument doc(root);
    return QString::fromUtf8(doc.toJson(QJsonDocument::Indented));
}

bool LogExporter::exportToText(
    const QVector<LogEntry>& entries,
    const QString& sourcePort,
    const QString& filePath,
    LogDisplayMode mode)
{
    QString text = generateText(entries, sourcePort, mode);

    QFileInfo fi(filePath);
    QDir().mkpath(fi.absolutePath());

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        spdlog::error("Cannot open export file: {} (error: {})",
                      filePath.toStdString(), file.errorString().toStdString());
        return false;
    }

    QByteArray utf8text = text.toUtf8();
    qint64 written = file.write(utf8text);
    file.flush();
    file.close();

    if (written != utf8text.size()) {
        spdlog::error("Failed to write all data: {} (written {} / expected {})",
                      filePath.toStdString(), written, utf8text.size());
        return false;
    }

    spdlog::info("Exported {} entries to {} (text, {} bytes)",
                 entries.size(), filePath.toStdString(), written);
    return true;
}

QString LogExporter::generateText(
    const QVector<LogEntry>& entries,
    const QString& sourcePort,
    LogDisplayMode mode)
{
    QStringList lines;
    lines << QString("Export Time: %1").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    lines << QString("Source: %1").arg(sourcePort);
    lines << QString("Entry Count: %1").arg(entries.size());
    lines << "";

    for (const auto& entry : entries) {
        QString line;
        if (!entry.timestamp.isEmpty())
            line += QString("[%1] ").arg(entry.timestamp);
        if (!entry.level.isEmpty())
            line += QString("<%1> ").arg(entry.level);
        // 二进制帧禁止按 UTF-8 强行解码，避免出现控制字符和替换符号。
        if (LogParser::displaysAsHex(entry.rawBytes, mode))
            line += LogParser::formatCompactHex(entry.rawBytes);
        else
            line += LogParser::stripAnsi(entry.text);
        lines << line;
    }

    return lines.join("\n") + "\n";
}


