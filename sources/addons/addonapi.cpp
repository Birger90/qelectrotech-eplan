/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech.  If not, see <http://www.gnu.org/licenses/>.
*/
#include "addonapi.h"

#include <QJsonDocument>
#include <QMetaMethod>
#include <QMetaObject>
#include <QObject>
#include <QVariant>
#include <cmath>
#include <vector>

namespace AddonApi {

QString jsonType(QMetaType type)
{
	switch (type.id()) {
		case QMetaType::QString: return QStringLiteral("string");
		case QMetaType::Int:
		case QMetaType::LongLong:
		case QMetaType::UInt: return QStringLiteral("integer");
		case QMetaType::Double:
		case QMetaType::Float: return QStringLiteral("number");
		case QMetaType::Bool: return QStringLiteral("boolean");
		case QMetaType::QStringList:
		case QMetaType::QVariantList: return QStringLiteral("array");
		case QMetaType::QVariantMap: return QStringLiteral("object");
		case QMetaType::Void: return QStringLiteral("null");
		default: return QString::fromLatin1(type.name());
	}
}

QList<Method> methods(const QMetaObject *meta)
{
	return methods(meta, permissionTable());
}

QList<Method> methods(const QMetaObject *meta, const QHash<QString, QString> &table)
{
	QList<Method> list;
	for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
		const QMetaMethod m = meta->method(i);
		if (m.methodType() != QMetaMethod::Method || m.access() != QMetaMethod::Public) continue;
		Method d;
		d.name = QString::fromLatin1(m.name());
		d.permission = table.value(d.name);
		d.index = i;
		d.returns = jsonType(m.returnMetaType());
		const QList<QByteArray> names = m.parameterNames();
		for (int p = 0; p < m.parameterCount(); ++p)
			d.parameters << Parameter{QString::fromLatin1(names.value(p)), jsonType(m.parameterMetaType(p))};
		list << d;
	}
	return list;
}

bool fromJson(const QJsonValue &value, QMetaType type, QVariant *out, QString *why)
{
	switch (type.id()) {
		case QMetaType::QString:
			if (!value.isString()) { *why = QStringLiteral("a string"); return false; }
			*out = value.toString();
			return true;
		case QMetaType::Int: {
			const double d = value.toDouble();
			if (!value.isDouble() || std::floor(d) != d || d < -2147483648.0 || d > 2147483647.0) {
				*why = QStringLiteral("an integer");
				return false;
			}
			*out = int(d);
			return true;
		}
		case QMetaType::Double:
			if (!value.isDouble()) { *why = QStringLiteral("a number"); return false; }
			*out = value.toDouble();
			return true;
		case QMetaType::Bool:
			if (!value.isBool()) { *why = QStringLiteral("true or false"); return false; }
			*out = value.toBool();
			return true;
		case QMetaType::QStringList: {
			if (!value.isArray()) { *why = QStringLiteral("an array of strings"); return false; }
			QStringList l;
			for (const QJsonValue &v : value.toArray()) {
				if (!v.isString()) { *why = QStringLiteral("an array of strings"); return false; }
				l << v.toString();
			}
			*out = l;
			return true;
		}
		case QMetaType::QVariantList:
			if (!value.isArray()) { *why = QStringLiteral("an array"); return false; }
			*out = value.toArray().toVariantList();
			return true;
		case QMetaType::QVariantMap:
			if (!value.isObject()) { *why = QStringLiteral("an object"); return false; }
			*out = value.toObject().toVariantMap();
			return true;
		default:
			*why = QStringLiteral("a %1, which add-ons cannot pass").arg(QString::fromLatin1(type.name()));
			return false;
	}
}

QJsonValue toJson(const QVariant &value)
{
	if (!value.isValid()) return QJsonValue();
	switch (value.metaType().id()) {
		case QMetaType::QStringList: return QJsonArray::fromStringList(value.toStringList());
		case QMetaType::QVariantList: return QJsonArray::fromVariantList(value.toList());
		case QMetaType::QVariantMap: return QJsonObject::fromVariantMap(value.toMap());
		case QMetaType::Double: {
			const double d = value.toDouble();
			return std::isfinite(d) ? QJsonValue(d) : QJsonValue();
		}
		default: return QJsonValue::fromVariant(value);
	}
}

CallError call(QObject *target, const QString &method, const QJsonArray &args,
	       const QStringList &permissions, QJsonValue *result, QString *message,
	       const QHash<QString, QString> *table)
{
	const QString permission = (table ? *table : permissionTable()).value(method);
	if (permission.isEmpty() || permission == QLatin1String("blocked")) {
		*message = QStringLiteral("no API method \"%1\"").arg(method);
		return CallError::UnknownMethod;
	}
		// "a+b": every one of them (a method that writes files and goes online)
	for (const QString &one : permission.split(QLatin1Char('+'))) {
		if (permissions.contains(one)) continue;
		*message = QStringLiteral("\"%1\" needs the permission \"%2\"").arg(method, one);
		return CallError::NoPermission;
	}
	if (args.size() > 10) {
		*message = QStringLiteral("at most 10 arguments");
		return CallError::BadArguments;
	}

	const QMetaObject *meta = target->metaObject();
	QString last_why;
	bool name_found = false;
	bool type_error = false;
	for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
		const QMetaMethod m = meta->method(i);
		if (m.methodType() != QMetaMethod::Method || m.access() != QMetaMethod::Public) continue;
		if (QString::fromLatin1(m.name()) != method) continue;
		name_found = true;
		if (m.parameterCount() != args.size()) {
				// a type error of an overload that has this count says more
			if (!type_error)
				last_why = QStringLiteral("\"%1\" does not take %2 arguments").arg(method).arg(args.size());
			continue;
		}
		std::vector<QVariant> values(size_t(args.size()));
		bool fits = true;
		for (int p = 0; p < args.size() && fits; ++p) {
			QString why;
			if (!fromJson(args.at(p), m.parameterMetaType(p), &values[size_t(p)], &why)) {
				last_why = QStringLiteral("argument %1 (%2) of \"%3\" must be %4")
						.arg(p + 1).arg(QString::fromLatin1(m.parameterNames().value(p)), method, why);
				type_error = true;
				fits = false;
			}
		}
		if (!fits) continue;

		QGenericArgument a[10];
		for (int p = 0; p < args.size(); ++p)
			a[p] = QGenericArgument(values[size_t(p)].metaType().name(), values[size_t(p)].constData());
		QVariant ret;
		bool ok;
		if (m.returnMetaType().id() == QMetaType::Void) {
			ok = m.invoke(target, Qt::DirectConnection,
				      a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]);
		} else {
			ret = QVariant(m.returnMetaType());
			ok = m.invoke(target, Qt::DirectConnection,
				      QGenericReturnArgument(m.returnMetaType().name(), ret.data()),
				      a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]);
		}
		if (!ok) {
			*message = QStringLiteral("\"%1\" could not be called").arg(method);
			return CallError::Failed;
		}
		*result = toJson(ret);
		return CallError::None;
	}
	*message = name_found ? last_why : QStringLiteral("no API method \"%1\"").arg(method);
	return name_found ? CallError::BadArguments : CallError::UnknownMethod;
}

} // namespace AddonApi
