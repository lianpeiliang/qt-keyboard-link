#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>

// One compact UTF-8 JSON object per line: TCP may split or combine writes.
namespace Protocol {
inline bool validKey(const QString &key)
{
    if (key.size() != 1) return false;
    const QChar c = key.at(0);
    return (c >= 'a' && c <= 'z') || (c >= '1' && c <= '9');
}
inline QByteArray encode(const QString &key, qint64 sequence)
{
    QJsonObject object;
    object["type"] = "key";
    object["key"] = key;
    object["sequence"] = double(sequence);
    object["time"] = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}
inline bool decode(const QByteArray &line, QString *key)
{
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(line, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) return false;
    const auto object = doc.object();
    *key = object.value("key").toString();
    return object.value("type").toString() == "key" && validKey(*key);
}
}
