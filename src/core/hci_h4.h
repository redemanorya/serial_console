#pragma once
#include <QByteArrayView>
#include <QVariantMap>
#include <QHash>
#include <algorithm>

// H4 contains no sync word. Preserve undecodable bytes as raw rows.
namespace Hci {
inline int length(QByteArrayView b)
{
    if (b.isEmpty()) return 0;
    auto u = [&](int i){ return quint8(b[i]); };
    switch (u(0)) {
    case 1: case 3: return b.size() < 4 ? 0 : 4 + u(3);
    case 2: case 5: return b.size() < 5 ? 0 : 5 + u(3) + 256 * (u(4) & (u(0)==5 ? 63 : 255));
    case 4: return b.size() < 3 ? 0 : 3 + u(2);
    default: return -1;
    }
}

inline QString hex(int n, int digits = 2)
{
    return "0x" + QString::number(n,16).rightJustified(digits,'0').toUpper();
}

inline const QHash<int, QString> commands = {
        {0x0401,"Inquiry"}, {0x0405,"Create Connection"}, {0x0406,"Disconnect"},
        {0x0C01,"Set Event Mask"}, {0x0C03,"Reset"}, {0x0C13,"Write Local Name"},
        {0x0C14,"Read Local Name"}, {0x1001,"Read Local Version Information"},
        {0x0409,"Accept Connection Request"}, {0x0419,"Remote Name Request"},
        {0x041B,"Read Remote Supported Features"}, {0x041C,"Read Remote Extended Features"},
        {0x0803,"Sniff Mode"}, {0x0809,"Role Discovery"}, {0x080F,"Write Default Link Policy Settings"},
        {0x0C1A,"Write Scan Enable"}, {0x0C24,"Write Class Of Device"},
        {0x0C52,"Write Extended Inquiry Response"}, {0x1002,"Read Local Supported Commands"},
        {0x1003,"Read Local Supported Features"}, {0x1004,"Read Local Extended Features"},
        {0x1005,"Read Buffer Size"}, {0x1403,"Read Link Quality"},
        {0x2003,"LE Read Local Supported Features"}, {0x2018,"LE Rand"},
        {0x2041,"LE Set Extended Scan Parameters"}, {0x2042,"LE Set Extended Scan Enable"},
        {0x1009,"Read BD_ADDR"}, {0x1405,"Read RSSI"}, {0x2001,"LE Set Event Mask"},
        {0x2006,"LE Set Advertising Parameters"}, {0x200A,"LE Set Advertising Enable"},
        {0x200B,"LE Set Scan Parameters"}, {0x200C,"LE Set Scan Enable"},
        {0x200D,"LE Create Connection"}};
inline const QHash<int, QString> events = {
        {2,"Inquiry Result"},{7,"Remote Name Request Complete"},{12,"Read Remote Version Information Complete"},
        {18,"Role Change"},{20,"Mode Change"},{34,"Inquiry Result with RSSI"},
        {47,"Extended Inquiry Result"},{54,"Simple Pairing Complete"},{1,"Inquiry Complete"},{3,"Connection Complete"},{4,"Connection Request"},
        {5,"Disconnection Complete"},{6,"Authentication Complete"},{8,"Encryption Change"},
        {14,"Command Complete"},{15,"Command Status"},{16,"Hardware Error"},
        {19,"Number Of Completed Packets"},{62,"LE Meta"},{255,"Vendor Specific"}};

inline QVariantMap decode(const QByteArray& b, bool detail = true)
{
    const int len = length(b);
    const auto u = [&](int i) { return int(quint8(b.at(i))); };
    const auto word = [&](int i) { return u(i) + 256*u(i+1); };
    static const QHash<int, QString> status = {
        {0,"成功"},{1,"未知命令"},{2,"未知连接"},{5,"认证失败"},{8,"连接超时"},
        {12,"命令不允许"},{18,"参数无效"},{19,"远端用户主动断开"},{22,"本地主动断开"},
        {62,"连接建立失败"}};

    QVariantMap result;
    QVariantList fields;
    int i = 0;
    QString title;
    auto take = [&](QString label, int n, QString value) {
        if (detail)
            fields.append(QVariantMap{{"label",label},{"value",value},{"offset",i},{"size",n},
                {"hex",QString::fromLatin1(b.mid(i,n).toHex(' ').toUpper())}});
        i += n;
    };
    auto address = [&](QString label) {
        QByteArray a=b.mid(i,6);
        std::reverse(a.begin(),a.end());
        take(label,6,QString::fromLatin1(a.toHex(':').toUpper()));
    };
    auto state = [&](QString label) {
        if (label=="状态") result["status"]=u(i);
        QString s = hex(u(i)) + " " + status.value(u(i));
        if (u(i)) title += " · " + s;
        take(label,1,s);
    };
    auto handle = [&] { result["handle"]=word(i)&4095; take("连接句柄",2,hex(word(i)&4095,4)); };
    auto opcode = [&] {
        const int op=word(i);
        result["opcode"]=op;
        result["ogf"]=op>>10;
        result["ocf"]=op&1023;
        QString name=commands.value(op,hex(op,4));
        title += " · " + name;
        take("Opcode",2,hex(op,4)+" "+name+" · OGF "+hex(op>>10)+" / OCF "+hex(op&1023,4));
        return op;
    };
    auto count = [&] { take("命令额度",1,QString::number(u(i))); };
    if (len<=0 || len!=b.size()) {
        title = "RAW · 非完整 H4 帧";
    } else {
        const int type=u(0);
        static const QStringList kinds={"","CMD","ACL","SCO","EVT","ISO"};
        title=kinds[type];
        result["type"]=title;
        take("类型",1,hex(type)+" "+title);
        if (type==1) {
            const int op=opcode();
            take("参数长度",1,QString::number(u(3))+" B");
            if ((op==0x1403 || op==0x1405 || op==0x0406) && u(3)>=2) {
                title+=" · "+hex(word(i)&4095,4);
                handle();
            }
            if(op==0x0C1A && u(3)==1) take("扫描使能",1,hex(u(i)));
        } else if (type==4) {
            const int ev=u(1), n=u(2);
            result["event_code"]=ev;
            const QString event=events.value(ev,hex(ev));
            title+=" · "+event;
            take("事件",1,hex(ev)+" "+event);
            take("参数长度",1,QString::number(n)+" B");
            if (ev==14 && n>=3) {
                count();
                const int op=opcode();
                if (n>=4 && commands.contains(op)) {
                    state("状态");
                    if ((op==0x1403 || op==0x1405) && n>=7 && u(6)==0) {
                        handle();
                        const int value=op==0x1403 ? u(i) : int(qint8(u(i)));
                        result[op==0x1403?"link_quality":"rssi"]=value;
                        QString label=op==0x1403?"链路质量":"RSSI";
                        title+=" · 成功 · "+label+" "+QString::number(value);
                        take(label,1,QString::number(value));
                    }
                    if (op==0x1009 && n>=10 && u(6)==0) address("本机地址");
                }
            } else if (ev==15 && n>=4) {
                state("状态"); count(); opcode();
            } else if (ev==3 && n>=11) {
                state("状态"); handle(); address("对端地址");
                take("链路",1,u(i)==1?"ACL":u(i)==0?"SCO":u(i)==2?"eSCO":hex(u(i)));
                take("加密",1,u(i)?"开启":"关闭");
            } else if (ev==5 && n>=4) {
                state("状态"); handle(); state("断开原因");
            } else if (ev==62 && n>=1) {
                const int sub=u(i);
                const QString name=QHash<int,QString>{{1,"Connection Complete"},{2,"Advertising Report"},
                    {3,"Connection Update"},{10,"Enhanced Connection Complete"},{13,"Extended Advertising Report"}}.value(sub,hex(sub));
                title+=" · "+name;
                take("子事件",1,hex(sub)+" "+name);
                if ((sub==1 || sub==10) && n>=12) {
                    state("状态"); handle();
                    take("角色",1,u(i)?"Peripheral":"Central");
                    take("地址类型",1,hex(u(i))); address("对端地址");
                }
            }
        } else {
            const int h=word(1);
            result["handle"]=h&4095;
            const auto id=hex(h&4095,4);
            title+=" · Handle "+id;
            QString flags=type==2?QString("PB %1 · BC %2").arg((h>>12)&3).arg(h>>14):hex(h>>12);
            take("句柄 / 标志",2,id+" · "+flags);
            take("数据长度",type==3?1:2,QString::number(len-(type==3?4:5))+" B");
            if(type==2) {
                int pb=(h>>12)&3;
                result["pb"]=pb; result["bc"]=h>>14;
                if(pb==1) title+=" · 续片";
                else if(len>=9) {
                    int size=word(5), cid=word(7);
                    result["cid"]=cid;
                    take("L2CAP 长度",2,QString::number(size)+" B");
                    take("CID",2,hex(cid,4)+(cid==1?" · 信令":""));
                    title+=" · L2CAP "+hex(cid,4);
                    if(size>len-9) title+=" · 分片";
                    if(cid==1 && size==len-9) {
                        static const QHash<int,QString> signalsByCode={
                            {1,"Command Reject"},{2,"Connection Request"},{3,"Connection Response"},
                            {4,"Configuration Request"},{5,"Configuration Response"},
                            {6,"Disconnection Request"},{7,"Disconnection Response"},
                            {8,"Echo Request"},{9,"Echo Response"},{10,"Information Request"},{11,"Information Response"}};
                        while(i+4<=len) {
                            const int code=u(i), n=word(i+2), end=i+4+n;
                            const auto name=signalsByCode.value(code,hex(code));
                            title+=" · "+name;
                            take("信令代码",1,name);
                            take("标识符",1,hex(u(i)));
                            take("指令长度",2,QString::number(n)+" B");
                            if(end>len) { title+=" · 信令长度异常"; break; }
                            if(code==2 && n>=4) {
                                result["psm"]=word(i);
                                take("PSM",2,hex(word(i),4)+(word(i)==1?" · SDP":""));
                            }
                            if((code==3||code==6||code==7) && n>=4) take("DCID",2,hex(word(i),4));
                            if((code==2||code==3||code==6||code==7) && n>=4) take("SCID",2,hex(word(i),4));
                            if(code==3 && n>=8) {
                                take("连接结果",2,word(i)?hex(word(i),4):"成功");
                                take("状态码",2,hex(word(i),4));
                            }
                            if((code==4||code==5) && n>=2) take(code==4?"DCID":"SCID",2,hex(word(i),4));
                            if(i<end) take("信令参数",end-i,QString::number(end-i)+" B");
                        }
                    }
                }
            }
        }
    }
    if (i<b.size()) take("载荷",b.size()-i,QString::number(b.size()-i)+" B");
    result["title"]=title;
    result["size"]=b.size();
    if (detail) {
        result["fields"]=fields;
        result["raw"]=QString::fromLatin1(b.toHex(' ').toUpper());
    }
    return result;
}
}
