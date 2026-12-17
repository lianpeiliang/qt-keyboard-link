#pragma once
#include <QJsonDocument>
#include <QJsonObject>

namespace MouseProtocol {
struct Event {
    QString kind;
    int x = 0;
    int y = 0;
    int value = 0;
};

inline QByteArray encode(const Event &event)
{
    QJsonObject object;
    object["type"] = "mouse";
    object["kind"] = event.kind;
    object["x"] = event.x;
    object["y"] = event.y;
    object["value"] = event.value;
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}

inline QByteArray authorization(const QString &token)
{
    QJsonObject object;
    object["type"] = "mouse_auth";
    object["token"] = token;
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}

inline bool decode(const QJsonObject &object, Event *event)
{
    if (object.value("type").toString() != "mouse") return false;
    event->kind = object.value("kind").toString();
    const auto integer = [&object](const char *name, int *out) {
        const auto value = object.value(QLatin1String(name));
        if (!value.isDouble()) return false;
        *out = value.toInt(-1);
        return double(*out) == value.toDouble();
    };
    if (!integer("x", &event->x) || !integer("y", &event->y) ||
        !integer("value", &event->value)) return false;
    if (event->x < 0 || event->x > 10000 || event->y < 0 || event->y > 10000) return false;
    if (event->kind == "move") return event->value == 0;
    if (event->kind == "stop") return event->value == 0;
    if (event->kind == "down" || event->kind == "up") return event->value >= 1 && event->value <= 3;
    if (event->kind == "wheel") return event->value == 1 || event->value == -1;
    return false;
}
}
