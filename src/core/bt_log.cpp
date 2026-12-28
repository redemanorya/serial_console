#include "bt_log.h"
#include "hci_h4.h"
#include <QRegularExpression>
#include <QStringList>
#include <QTime>
#include <QtEndian>

namespace {
using Hci::hex;
struct LmpInfo { const char *name; int length; };
// Length includes the transaction ID/opcode and any escape octet.
const QHash<int,LmpInfo> lmpNames {
    {1,{"NAME_REQ",2}}, {2,{"NAME_RES",17}}, {3,{"ACCEPTED",2}},
    {4,{"NOT_ACCEPTED",3}}, {5,{"CLKOFFSET_REQ",1}}, {6,{"CLKOFFSET_RES",3}},
    {7,{"DETACH",2}}, {11,{"AU_RAND",17}}, {12,{"SRES",5}},
    {15,{"ENCRYPTION_MODE_REQ",2}}, {16,{"ENCRYPTION_KEY_SIZE_REQ",2}},
    {17,{"START_ENCRYPTION_REQ",17}}, {18,{"STOP_ENCRYPTION_REQ",1}},
    {23,{"SNIFF_REQ",10}}, {24,{"UNSNIFF_REQ",1}}, {35,{"AUTO_RATE",1}},
    {36,{"PREFERRED_RATE",2}}, {37,{"VERSION_REQ",6}}, {38,{"VERSION_RES",6}},
    {39,{"FEATURES_REQ",9}}, {40,{"FEATURES_RES",9}}, {42,{"QUALITY_OF_SERVICE_REQ",4}},
    {45,{"MAX_SLOT",2}}, {46,{"MAX_SLOT_REQ",2}}, {47,{"TIMING_ACCURACY_REQ",1}},
    {48,{"TIMING_ACCURACY_RES",3}}, {49,{"SETUP_COMPLETE",1}},
    {51,{"HOST_CONNECTION_REQ",1}}, {55,{"SUPERVISION_TIMEOUT",3}},
    {60,{"SET_AFH",16}}, {61,{"ENCAPSULATED_HEADER",4}}, {62,{"ENCAPSULATED_PAYLOAD",17}},
    {63,{"SIMPLE_PAIRING_CONFIRM",17}}, {64,{"SIMPLE_PAIRING_NUMBER",17}},
    {65,{"DHKEY_CHECK",17}},
    {257,{"ACCEPTED_EXT",4}}, {258,{"NOT_ACCEPTED_EXT",5}},
    {259,{"FEATURES_REQ_EXT",12}}, {260,{"FEATURES_RES_EXT",12}},
    {267,{"PACKET_TYPE_TABLE_REQ",3}}, {272,{"CHANNEL_CLASSIFICATION_REQ",7}},
    {273,{"CHANNEL_CLASSIFICATION",12}}, {281,{"IO_CAPABILITY_REQ",5}},
    {282,{"IO_CAPABILITY_RES",5}}, {287,{"POWER_CONTROL_REQ",3}}, {288,{"POWER_CONTROL_RES",3}}
};

int lmpCode(const QByteArray& b) {
    const int op=quint8(b[0])>>1;
    return op==127 && b.size()>1 ? 256+quint8(b[1]) : op;
}

QString stripTime(QString s) {
    static const QRegularExpression stamp(R"(^\[\d{2}:\d{2}:\d{2}(?:[.,]\d+)?\]\s*)");
    s=s.trimmed();
    if(s.startsWith('[')) s.remove(stamp);
    return s;
}

// QByteArray::fromHex silently discards invalid characters. Validate each
// token before decoding so ordinary words and odd nibbles cannot form a frame.
QByteArray parseHex(QStringView input) {
    QByteArray out;
    int digits=0, value=0;
    bool prefixed=false;
    for(qsizetype i=0;i<input.size();++i) {
        const auto ch=input[i];
        if(ch.isSpace() || ch==',') {
            if(digits%2 || (prefixed && digits!=2)) return {};
            digits=0; prefixed=false; continue;
        }
        if(!digits && !prefixed && ch=='0' && i+1<input.size() && input[i+1].toLower()=='x') {
            prefixed=true; ++i; continue;
        }
        const ushort c=ch.toLower().unicode();
        const int d=c>='0'&&c<='9'? c-'0' : c>='a'&&c<='f'? c-'a'+10 : -1;
        if(d<0 || (prefixed && digits>=2)) return {};
        if(++digits%2) value=d*16;
        else out.append(char(value+d));
    }
    return digits%2 || (prefixed && digits!=2) ? QByteArray() : out;
}

bool plausible(const QByteArray& b) {
    const int n=Hci::length(b);
    if(n<=0) return false;
    const int second=quint8(b[1]);
    if(b[0]==1) {
        const int op=second+256*quint8(b[2]), group=op>>10;
        return (group>=1 && group<=8 && group!=7) && Hci::commands.contains(op);
    }
    if(b[0]==4) {
        if(second==14) return n>=6;
        if(second==15) return n==7;
        return Hci::events.contains(second) && n>3;
    }
    return b[0]==2 && b.size()>=9 && n==9+quint8(b[5])+256*quint8(b[6])
        && (quint8(b[7])||quint8(b[8]));
}

// Only the observed controller format identifies the link. The two bytes
// alone cannot establish the lost header or its TID. Never change the frame.
QString powerReplyHint(const BtLog::Reader& row, int first) {
    if (!row || first < 1) return {};
    const auto& reply = row(first);
    if (reply.portName.isEmpty() || !reply.sequence || reply.level != "RX") return {};
    static const QRegularExpression linkTag(R"(^<CT-I>\s*(\d+)\s+LM(TX|RX)\s*:)",
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression debug(R"(^<CT-I>\s+(?:(cur|rst):(\d{1,6})|(INC|DEC))$)");
    const auto tx = linkTag.match(stripTime(reply.text));
    if (!tx.hasMatch() || tx.captured(2).toUpper() != "TX") return {};
    const auto end = QTime::fromString(reply.timestamp, "HH:mm:ss.zzz");
    if (!end.isValid()) return {};
    int current = -1, result = -1;
    QString operation;
    for (int i = first - 1; i >= qMax(0, first - BtLog::contextRows); --i) {
        const auto& prior = row(i);
        if (prior.portName != reply.portName || prior.level != "RX" || !prior.sequence ||
            prior.sequence + (first - i) != reply.sequence) return {};
        const auto stamp = QTime::fromString(prior.timestamp, "HH:mm:ss.zzz");
        if (!stamp.isValid() || stamp > end || stamp.msecsTo(end) > 250) return {};
        const auto text = stripTime(prior.text);
        const auto detail = debug.match(text);
        if (detail.hasMatch()) {
            // Walking backwards, only accept a subsequence of rst, INC/DEC, cur.
            if (detail.captured(1) == "rst" && i == first - 1)
                result = detail.captured(2).toInt();
            else if (!detail.captured(3).isEmpty() && operation.isEmpty() && current < 0)
                operation = detail.captured(3);
            else if (detail.captured(1) == "cur" && current < 0)
                current = detail.captured(2).toInt();
            else return {};
            continue;
        }
        const auto rx = linkTag.match(text);
        if (!rx.hasMatch() || rx.captured(1) != tx.captured(1) ||
            rx.captured(2).toUpper() != "RX") return {};
        const auto request = BtLog::read(row, i, i + 1);
        if (!request.lmp || request.incomplete() || request.mixedLog ||
            !request.bytes.startsWith(QByteArray::fromHex("fe1f"))) return {};
        const int adjustment = quint8(request.bytes[2]);
        if (adjustment > 1) return {};
        const bool up = adjustment == 1;
        if (!operation.isEmpty() && operation != (up ? "INC" : "DEC")) return {};
        if (current >= 0 && result >= 0 && (up ? result <= current : result >= current)) return {};
        return QString("链路 %1 刚收到%2请求（%3），疑似缺少 FE，可能为功率控制回复。")
            .arg(rx.captured(1), up ? "升功率" : "降功率",
                 QString::fromLatin1(request.bytes.toHex(' ').toUpper()));
    }
    return {};
}

// Bluetooth Core 7.0, Vol 2, Part C Table 5.2 and Part B §2.3.1.
// These checks only use fields on the wire, not a guessed controller clock.
struct AfhMap {
    quint32 instant;
    int mode;
    QStringList unused;
    QStringList warnings;

    explicit AfhMap(const QByteArray& bytes)
        : instant(qFromLittleEndian<quint32>(bytes.constData() + 1)), mode(quint8(bytes[5])) {
        if (instant & 1) warnings << "AFH_Instant 应为偶数。";
        if (instant >> 27) warnings << "AFH_Instant 超出 27 位时钟范围。";
        if (mode > 1) warnings << QString("AFH_Mode 为保留值 %1，仅允许 0 或 1。").arg(mode);
        if (mode != 1) return; // The map has no meaning while AFH is disabled.
        for (int k = 0; k < 79; ++k)
            if (!(quint8(bytes[6 + k/8]) & (1 << (k%8)))) unused << QString::number(k);
        if (quint8(bytes[15]) & 0x80) warnings << "AFH_Channel_Map 第 79 位为保留位，应为 0。";
        if (used() < 20)
            warnings << QString("AFH 仅启用 %1 个信道，至少需要 20 个。").arg(used());
    }
    int used() const { return 79 - int(unused.size()); }
};

const QRegularExpression packetTag(R"((?:^|[^a-z0-9_]|\\x[0-9a-f]{2})(LMRX|LMTX|TX|RX|H4|HCI|LMP)(?:\s*[:=]\s*|\s+(?=(?:0x)?[0-9a-f]{2})))",
                                   QRegularExpression::CaseInsensitiveOption);
const QRegularExpression diagnostic(R"(^\[[\w.-]+\]\s+\[(?:INF|DBG|WRN|ERR)\]\s+)");

int word(const QByteArray& b, int offset) {
    return qFromLittleEndian<quint16>(b.constData() + offset);
}

// Require the identifying part of the header, even if the length byte(s)
// were interrupted. A lone H4 type in a diagnostic is too ambiguous.
bool mixedHciPrefix(const QByteArray& b) {
    if (b.size() < 2) return false;
    switch (b[0]) {
    case 1: return b.size() >= 3 && Hci::commands.contains(word(b, 1));
    case 4: return Hci::events.contains(quint8(b[1]));
    case 2: return b.size() >= 3 && (word(b, 1) & 0xfff) <= 0xeff;
    default: return false;
    }
}

bool linkRead(int opcode) { return opcode == 0x1403 || opcode == 0x1405; }

bool hciCandidate(const QByteArray& b) {
    if (Hci::length(b) != b.size() || !plausible(b)) return false;
    if (b[0] == 1) {
        const int op = word(b, 1);
        if (linkRead(op)) return b.size() == 6 && word(b, 4) <= 0xeff;
        if (op == 0x0c03) return b.size() == 4;
        if (op == 0x0406) return b.size() == 7 && word(b, 4) <= 0xeff;
    } else if (b[0] == 4 && b[1] == 0x0e) {
        const int op = word(b, 4);
        if (b.size() < 7 || !Hci::commands.contains(op)) return false;
        if (linkRead(op)) return b.size() == 10 && word(b, 7) <= 0xeff;
        if (op == 0x0c03) return b.size() == 7;
    } else if (b[0] == 2) {
        // plausible() checks a whole L2CAP PDU and a nonzero CID. Never
        // interpret a continuation fragment as a new L2CAP header.
        const int flags = word(b, 1) >> 12;
        return (flags & 3) != 1 && (flags & 3) != 3 && (flags >> 2) <= 1;
    }
    return true;
}

bool sameBurst(const LogEntry& head, const LogEntry& next, int distance) {
    return head.sequence && head.level != "TX" && head.level != "SYS" &&
           next.portName == head.portName && next.sequence == head.sequence + distance &&
           next.timestamp == head.timestamp && next.level != "TX" && next.level != "SYS";
}

// Only corroborate a candidate with an adjacent, independently complete
// peer. Never borrow its bytes or match two tentative reconstructions.
bool checkLinkPair(const QByteArray& bytes, const QString& direction, const BtLog::Reader& row,
                   int first, int tail, int count, QString& evidence) {
    const bool request = bytes[0] == 1 && direction == "TX" && linkRead(word(bytes, 1));
    const bool response = bytes[0] == 4 && direction == "RX" && bytes[1] == 0x0e &&
                          linkRead(word(bytes, 4));
    if (!request && !response) return true;
    const int peer = request ? tail + 1 : first - 1;
    if (peer < 0 || peer >= count || peer - first > BtLog::contextRows) return true;
    const int start = qMin(first, peer), end = qMax(first, peer);
    if (!sameBurst(row(start), row(end), end - start)) return true;
    const auto other = BtLog::read(row, peer, peer + 1);
    if (other.lmp || other.mixedLog || other.incomplete() ||
        other.direction != (request ? "RX" : "TX")) return true;
    const auto& cmd = request ? bytes : other.bytes;
    const auto& evt = request ? other.bytes : bytes;
    if (cmd.size() < 4 || cmd[0] != 1 || evt.size() < 7 || evt[0] != 4 || evt[1] != 0x0e) return true;
    if (word(evt, 4) != word(cmd, 1)) return false;
    if (evt[6] != 0 || evt.size() != 10 || cmd.size() != 6) return true;
    if (word(evt, 7) != word(cmd, 4)) return false;
    evidence = QString("。与%1的 Opcode %2、连接句柄 %3 一致。")
                   .arg(request ? "下一条命令完成事件" : "上一条请求",
                        hex(word(evt, 4), 4), hex(word(evt, 7), 4));
    return true;
}

// Mixed lines always occupy one row. Only inspect a single, strictly HEX
// tail, skipping known diagnostics within the same contiguous receive burst.
void addMixedCandidate(QVariantMap& result, const BtLog::Frame& frame,
                       const BtLog::Reader& row, int first, int count) {
    if (!row || first >= count || (frame.lmp && lmpCode(frame.bytes) != 60)) return;
    const auto& head = row(first);
    if (head.portName.isEmpty() || head.timestamp.isEmpty()) return;
    static const QRegularExpression controller(R"(^<CT-I>\s*\d+\s+LM(?:RX|TX)\s*:)",
                                                QRegularExpression::CaseInsensitiveOption);
    const auto text = stripTime(head.text);
    const auto tag = (frame.lmp ? controller : packetTag).match(text);
    if (!tag.hasMatch() || packetTag.match(text, tag.capturedEnd()).hasMatch()) return;
    for (int i = first + 1; i < count && i <= first + BtLog::contextRows; ++i) {
        const auto& next = row(i);
        if (!sameBurst(head, next, i - first)) return;
        const auto line = stripTime(next.text);
        if (diagnostic.match(line).hasMatch() && !packetTag.match(line).hasMatch()) continue;
        if (line.size() > 262164) return;
        const auto tail = parseHex(line);
        if (tail.isEmpty() || frame.bytes.size() + tail.size() > 65540) return;
        const auto bytes = frame.bytes + tail;
        QString evidence;
        if (frame.lmp) {
            if (bytes.size() != frame.expected || !AfhMap(bytes).warnings.isEmpty()) return;
        } else {
            if (Hci::length(tail) == tail.size() || !hciCandidate(bytes)) return;
            if (!checkLinkPair(bytes, frame.direction, row, first, i, count, evidence)) {
                result["context_hint"] = "续行与相邻记录的操作码或连接句柄不符，未给出拼接候选。";
                return;
            }
        }
        const auto candidate = QString::fromLatin1(bytes.toHex(' ').toUpper());
        result["candidate_raw"] = candidate;
        result["context_hint"] = "同一时间有匹配的续行，候选拼接（未合并）：" + candidate + evidence;
        return;
    }
}
}

BtLog::Frame BtLog::read(const Reader& row,int first,int count,bool manual,bool* pending) {
    if(pending) *pending=false;
    Frame f;
    const auto& entry=row(first);
    if(entry.level=="SYS") return {};
    const int rawLength=Hci::length(entry.rawBytes);
    if(rawLength>0 && rawLength==entry.rawBytes.size()) {
        f.bytes=entry.rawBytes; f.direction=entry.level; f.expected=rawLength;
        f.binary=true;
        return f;
    }
    auto s=stripTime(entry.text);
    if(s.isEmpty() || s.size()>262164) return {};
    static const QRegularExpression exclude(R"(\b(?:(?:le|br)_afh_map|HFP\s+(?:RX|TX))\s*:)",QRegularExpression::CaseInsensitiveOption);
    if(exclude.match(s).hasMatch()) return {};
    auto match=packetTag.match(s);
    QString marker=match.captured(1).toUpper();
    int at=match.hasMatch()?match.capturedEnd():0;
    if(!at) {
        // A custom prefix needs stronger evidence than a device HCI tag.
        at=qMax(s.lastIndexOf(':'),s.lastIndexOf('='))+1;
        if(!at && s.startsWith('[')) at=s.lastIndexOf(']')+1;
    }
    const auto payload = QStringView(s).mid(at);
    f.bytes=parseHex(payload);
    if(marker.endsWith('X')) f.direction=marker.right(2);
    f.lmp=marker.startsWith("LM");
    if (!marker.isEmpty() && f.bytes.isEmpty()) {
        // Only an explicit tagged log after a strict HEX prefix is evidence
        // of interleaving. Never scavenge bytes from the diagnostic itself.
        static const QRegularExpression logTag(R"(\[[\w.-]+\]|<[\w.-]+>)");
        const int split = payload.indexOf(logTag);
        if (split <= 0) return {};
        f.bytes = parseHex(payload.left(split));
        if (!f.lmp && !mixedHciPrefix(f.bytes)) return {};
        f.mixedLog = true;
    }
    if(f.bytes.isEmpty()) return {};
    // Bare HEX is useful in a selection. A diagnostic like "cur:62" must
    // not become LMP_SETUP_COMPLETE just because its value fits that opcode.
    if(manual && !at && Hci::length(f.bytes)<0 &&
       lmpNames.value(lmpCode(f.bytes)).length==f.bytes.size()) f.lmp=true;
    if(f.lmp) {
        int n=lmpNames.value(lmpCode(f.bytes)).length;
        // With just the escape byte, even the extended opcode is missing.
        if (f.mixedLog && lmpCode(f.bytes) == 127) n = 2;
        if(!n || f.bytes.size()>n) return {};
        f.expected=n;
        if (f.mixedLog) return f;
    } else if(Hci::length(f.bytes)<0) return {};
    // Join only immediately following, purely hexadecimal records. A bad length
    // must never hold up delivery, consume a new tagged row or span a new port.
    for(;;) {
        if(!f.lmp) f.expected=Hci::length(f.bytes);
        if(f.mixedLog || (f.expected && f.bytes.size()>=f.expected)) break;
        if(first+f.lines>=count || f.lines>=64) break;
        const auto& next=row(first+f.lines);
        if(next.portName!=entry.portName || next.level=="SYS" ||
           (entry.sequence && next.sequence != entry.sequence + f.lines) ||
           (entry.level=="TX")!=(next.level=="TX")) break;
        const auto more=parseHex(stripTime(next.text));
        if(more.isEmpty() || more.size()+f.bytes.size()>65540) break;
        int n=f.expected?f.expected:Hci::length(f.bytes+more);
        if(n>0 && f.bytes.size()+more.size()>n) break;
        f.bytes+=more; ++f.lines;
    }
    if(f.expected==0) f.expected=f.bytes[0]==4?3:(f.bytes[0]==2||f.bytes[0]==5?5:4);
    // A manual selection may contain back-to-back H4 frames on one line.
    // Never insert a partial match from a longer arbitrary string in automatic mode.
    if(f.bytes.size()>f.expected && (!manual || f.mixedLog)) return {};
    if(marker.isEmpty() && (!manual || (at && f.incomplete()))) {
        // Untagged partial packets must stay invisible, but the GUI should
        // reconsider this candidate if the next batch completes it.
        if(pending && f.incomplete() && first+f.lines==count && f.lines<64)
            *pending=true;
        if(f.incomplete() || !plausible(f.bytes)) return {};
    }
    return f;
}

QVariantList BtLog::selection(const QString& text, const Reader& source, int count) {
    QVector<LogEntry> entries;
    for(const QString& line:text.split('\n')) {
        LogEntry e; e.text=line; entries.append(e);
    }
    // Selection may start/end mid-line. Only intact rows can support a
    // contextual hint, and the selected text alone supplies the protocol bytes.
    if (source && count == entries.size()) {
        for (int i = 0; i < count; ++i) {
            auto& e = entries[i];
            const auto& original = source(i);
            e.level = original.level;
            e.portName = original.portName;
            e.timestamp = original.timestamp;
            e.sequence = original.sequence;
            if ((i == 0 || i == count - 1) && stripTime(e.text) != original.text)
                e.timestamp.clear();
        }
    }
    QVariantList data;
    const Reader row=[&](int i)->const LogEntry&{return entries[i];};
    int mixedAt = -contextRows - 1;
    for(int i=0;i<entries.size();) {
        // A possible continuation such as "02 00 08" is not a second ACL
        // just because the selection parser accepts incomplete bare HEX.
        bool manual = true;
        if (i - mixedAt <= contextRows) {
            const auto line = stripTime(entries[i].text);
            if (!diagnostic.match(line).hasMatch() || packetTag.match(line).hasMatch()) {
                const auto tail = parseHex(line);
                const int n = Hci::length(tail);
                manual = tail.isEmpty() || (n > 0 && n <= tail.size());
                mixedAt = -contextRows - 1;
            }
        }
        auto frame=read(row,i,entries.size(),manual);
        if (frame.mixedLog && !frame.lmp && frame.incomplete()) mixedAt = i;
        if(frame.bytes.size()>frame.expected) {
            // Require exact exhaustion, even if the first header looks valid.
            QVariantList adjacent;
            const QByteArrayView bytes(frame.bytes);
            for(qsizetype off=0;off<bytes.size();) {
                const int n=Hci::length(bytes.sliced(off));
                if(n<=0 || n>bytes.size()-off) { adjacent.clear(); break; }
                auto single=frame;
                single.bytes=frame.bytes.mid(off,n);
                single.expected=n;
                adjacent.append(single.describe());
                off+=n;
            }
            data+=adjacent;
        } else if(!frame.bytes.isEmpty()) data.append(frame.describe(row, i, entries.size()));
        i+=frame.lines;
    }
    return data;
}

QVariantMap BtLog::Frame::describe(const Reader& row, int first, int count) const {
    if(bytes.isEmpty()) return {};
    QVariantMap m;
    // Bluetooth Core 7.0, Vol 2, Part C, LMP parameter definitions.
    // "complete" is strictly structural. Validate only covered parameters.
    QString validation = incomplete() ? "incomplete" : "unchecked";
    QStringList warnings;
    if(!lmp && !incomplete()) m=Hci::decode(bytes);
    else {
        QVariantList fields;
        auto field=[&](QString label,QString value,int pos,int count){
            fields.append(QVariantMap{{"label",label},{"value",value},{"offset",pos},{"size",count},
                {"hex",QString::fromLatin1(bytes.mid(pos,count).toHex(' ').toUpper())}});
        };
        QString title;
        if(lmp) {
            const int code=lmpCode(bytes);
            const int header=code>=256?2:1;
            m["type"]="LMP";
            m["lmp_opcode"]=quint8(bytes[0])>>1;
            m["tid"]=bytes[0]&1;
            if(header==2) m["extended_opcode"]=code-256;
            title = code == 127 ? QString("LMP · 缺少扩展操作码")
                                : "LMP_" + QString::fromLatin1(lmpNames.value(code).name);
            field("Opcode",header==2?"127/"+QString::number(code-256):QString::number(code),0,header);
            field("TID",QString::number(bytes[0]&1),0,1);
            if(code==60 && !incomplete()) {
                const AfhMap map(bytes);
                validation = "valid";
                warnings = map.warnings;
                m["afh_instant"] = map.instant;
                m["afh_mode"] = map.mode;
                field("AFH Instant", QString::number(map.instant), 1, 4);
                field("AFH 模式", hex(map.mode), 5, 1);
                if (map.mode == 1) {
                    m["used_channels"] = map.used();
                    title += QString(" · %1 个使用信道").arg(map.used());
                    field("未用信道", map.unused.isEmpty() ? "无" : map.unused.join(", "), 6, 10);
                } else {
                    if (!map.mode) title += " · AFH 已关闭";
                    field("信道图", "当前模式下不适用", 6, 10);
                }
            } else if (code == 273 && !incomplete()) {
                // 40 two-bit groups. The final group covers only channel 78.
                validation = "valid";
                int channels[4] = {};
                QStringList reserved;
                for (int group = 0; group < 40; ++group) {
                    const int state = (quint8(bytes[2 + group/4]) >> (2*(group%4))) & 3;
                    channels[state] += group == 39 ? 1 : 2;
                    if (state == 2)
                        reserved << (group == 39 ? QString("78")
                            : QString("%1–%2").arg(group*2).arg(group*2+1));
                }
                m["unknown_channels"] = channels[0];
                m["good_channels"] = channels[1];
                m["reserved_channels"] = channels[2];
                m["bad_channels"] = channels[3];
                field("信道分类", QString("良好 %1 · 差 %2 · 未知 %3 · 保留 %4")
                      .arg(channels[1]).arg(channels[3]).arg(channels[0]).arg(channels[2]), 2, 10);
                if (!reserved.isEmpty())
                    warnings << QString("信道 %1 使用了保留分类值 2。").arg(reserved.join("、"));
            } else if (code == 16 && !incomplete()) {
                const int keySize = quint8(bytes[1]);
                m["key_size"] = keySize;
                field("Key_Size", QString("%1 字节（%2）").arg(keySize).arg(hex(keySize)), 1, 1);
                validation = "valid";
                if (keySize < 7 || keySize > 16) {
                    warnings << QString("Key_Size 参数越界，实际为 %1 字节，允许范围为 7–16 字节。").arg(keySize);
                    // Only suggest the observed one-line reply shape with
                    // extended opcode 0x20 and three modulation status pairs.
                    if (!mixedLog && lines == 1 && bytes[0] == 0x20 && keySize > 16 && keySize < 64) {
                        const auto hint = powerReplyHint(row, first);
                        if (!hint.isEmpty()) m["context_hint"] = hint;
                    }
                }
            } else if (code == 287 && !incomplete()) {
                const int adjustment = quint8(bytes[2]);
                static const QStringList actions{"降功率一级", "升功率一级", "升至最大功率"};
                field("Power_Adj_Req", adjustment < actions.size()
                      ? hex(adjustment) + " · " + actions[adjustment] : hex(adjustment), 2, 1);
                validation = "valid";
                if (adjustment > 2)
                    warnings << QString("Power_Adj_Req 为保留值 %1，允许值为 0、1 或 2。").arg(adjustment);
            } else if (code == 288 && !incomplete()) {
                // All four states of each modulation are defined. Do not
                // infer a bad reply solely from the reserved top pair.
                const int status = quint8(bytes[2]);
                static const QStringList modes{"GFSK", "π/4-DQPSK", "8DPSK"};
                static const QStringList states{"不支持", "已调整一级", "最大功率", "最小功率"};
                for (int i = 0; i < modes.size(); ++i)
                    field(modes[i], states[(status >> (2 * i)) & 3], 2, 1);
                if (status & 0xc0)
                    field("保留位 [7:6]", QString::number(status >> 6), 2, 1);
            } else if(bytes.size()>header) {
                const auto value=QString::fromLatin1(bytes.mid(header).toHex(' ').toUpper());
                field(code==45?"最大时隙":code==3?"接受的操作码":"参数",value,header,bytes.size()-header);
            }
        } else {
            static const QStringList names={"","CMD","ACL","SCO","EVT","ISO"};
            m["type"]=names.value(quint8(bytes[0]));
            title=m["type"].toString();
            if (mixedLog) {
                if (bytes[0] == 1) {
                    const int op = word(bytes, 1);
                    m["opcode"] = op;
                    title += " · " + Hci::commands.value(op);
                    field("Opcode", hex(op, 4), 1, 2);
                } else if (bytes[0] == 4) {
                    const int code = quint8(bytes[1]);
                    m["event_code"] = code;
                    title += " · " + Hci::events.value(code);
                    field("事件", hex(code), 1, 1);
                } else if (bytes[0] == 2) {
                    const int handle = word(bytes, 1) & 0xfff;
                    m["handle"] = handle;
                    title += " · Handle " + hex(handle, 4);
                    field("连接句柄", hex(handle, 4), 1, 2);
                }
            }
        }
        if(incomplete()) {
            const bool shortHeader = !lmp && Hci::length(bytes) == 0;
            if (shortHeader) m["header_incomplete"] = true;
            title += (shortHeader ? QString(" · 帧头不完整 · %1 / %2 B")
                                  : QString(" · 数据不完整 · %1 / %2 B")).arg(bytes.size()).arg(expected);
            field(shortHeader ? "帧头还需字节" : "还需字节",QString::number(expected-bytes.size()),0,bytes.size());
        }
        m["fields"]=fields;
        m["title"]=title;
        m["size"]=bytes.size();
        m["raw"]=QString::fromLatin1(bytes.toHex(' ').toUpper());
    }
    m["complete"]=!incomplete();
    m["validation"] = warnings.isEmpty() ? validation : QString("invalid");
    if (mixedLog) {
        m["mixed_log"] = true;
        warnings.prepend("疑似日志混入，仅解析日志标记前的连续字节。");
        if (incomplete()) addMixedCandidate(m, *this, row, first, count);
    }
    m["warnings"] = warnings;
    m["expected_size"]=expected;
    m["line_count"]=lines;
    m["direction"]=direction;
    m["source"]=binary?"binary":"text";
    m["protocol"]=lmp?"LMP":"HCI";
    return m;
}
