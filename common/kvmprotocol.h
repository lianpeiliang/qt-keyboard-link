#pragma once
#include <QJsonDocument>
#include <QJsonObject>

namespace KvmProtocol {
struct Event {
    QString kind;
    int x = 0;
    int y = 0;
    int value = 0;
    bool down = false;
    bool extended = false;
};
inline QByteArray encode(const Event &event)
{
    QJsonObject o;
    o["type"] = "kvm";
    o["kind"] = event.kind;
    o["x"] = event.x; o["y"] = event.y; o["value"] = event.value;
    o["down"] = event.down; o["extended"] = event.extended;
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}
inline bool decode(const QJsonObject &o, Event *e)
{
    if (o.value("type").toString() != "kvm") return false;
    e->kind = o.value("kind").toString();
    const auto integer = [&o](const char *key, int *out) {
        auto v = o.value(QLatin1String(key));
        if (!v.isDouble()) return false;
        *out = v.toInt();
        return double(*out) == v.toDouble();
    };
    if (!integer("x", &e->x) || !integer("y", &e->y) || !integer("value", &e->value) ||
        !o.value("down").isBool() || !o.value("extended").isBool()) return false;
    e->down = o.value("down").toBool(); e->extended = o.value("extended").toBool();
    if (e->kind == "move") return e->x >= -32767 && e->x <= 32767 && e->y >= -32767 && e->y <= 32767;
    if (e->kind == "key") return e->value >= 1 && e->value <= 254;
    if (e->kind == "button") return e->value >= 1 && e->value <= 3;
    if (e->kind == "wheel") return e->value == 1 || e->value == -1;
    if (e->kind == "enter") return (e->value == 1 || e->value == -1) && e->y >= 0 && e->y <= 10000;
    return e->kind == "stop";
}
}
