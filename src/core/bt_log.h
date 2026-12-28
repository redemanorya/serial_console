#pragma once
#include "log_buffer.h"
#include <QVariantMap>
#include <functional>

// Row numbers are relative to the caller's immutable snapshot. Only the
// lightweight frame is cached. Detailed fields are created on demand.
namespace BtLog {
using Reader = std::function<const LogEntry&(int)>;
inline constexpr int contextRows = 4;
struct Frame {
    QByteArray bytes;
    QString direction;
    int lines = 1;
    int expected = 0;
    bool lmp = false;
    bool binary = false;
    bool mixedLog = false;
    bool incomplete() const { return expected > bytes.size(); }
    QVariantMap describe(const Reader& row = {}, int first = 0, int count = 0) const;
};
Frame read(const Reader& row, int first, int count, bool manual = false,
           bool* pending = nullptr);
QVariantList selection(const QString& text, const Reader& source = {}, int count = 0);
}
