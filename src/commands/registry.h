#pragma once
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
namespace cad {
using Obj = QJsonObject;
using Arr = QJsonArray;
using Value = QJsonValue;
inline QByteArray compact(Obj value) { return QJsonDocument(value).toJson(QJsonDocument::Compact); }
struct Failure {
    QString code, field;
    int step = -1;
};
inline void require(bool valid, QString field = {}, QString code = "INVALID_ARGUMENT") {
    if (!valid)
        throw Failure{code, field};
}
Obj object(Obj properties = {}, Arr required = {});
Obj choice(QStringList options);
Obj type(QString name);
Obj schema(QString name);
Obj commands();
Obj tools();
Obj resources();
Obj error(Failure reason);
void validate(Value value, Obj rule, QString path = {});
QString guide();
} // namespace cad
