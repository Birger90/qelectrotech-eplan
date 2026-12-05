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
#ifndef ADDONAPI_H
#define ADDONAPI_H

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QMetaType>
#include <QString>
#include <QStringList>

class QObject;
class QMetaObject;

/**
	@brief The project API an add-on calls with "api.call": the methods of
	the script API (QetScriptApi, the object a script sees as `qet` and the
	MCP server drives through scripts), called by name through Qt's meta
	object system. One API for scripts, the MCP server and add-ons, so a
	method added for one is there for all; each caller has its own way in
	and its own permissions.

	Every method needs one permission (permissionTable(), generated from
	the header by tools/addons/gen_api_table.py). A method without an entry
	is refused. Arguments are checked against the C++ parameter types:
	a string where a number is expected is an error, never a silent 0.
	Elements, conductors and folios are named by their uuid (or a folio by
	its index), never by a pointer.
*/
namespace AddonApi
{
	struct Parameter
	{
		QString name;
		QString type;	///< JSON type: string, integer, number, boolean, array, object
	};
	struct Method
	{
		QString name;
		QString permission;
		QList<Parameter> parameters;
		QString returns;
		int index = -1;		///< in the meta object
	};

	/// method name -> permission (addonapitable.cpp, generated)
	const QHash<QString, QString> &permissionTable();

		/// An edition's own script API methods (sources/addons/
		/// edition-api.txt, addonapieditiontable.cpp, generated): its API
		/// extension. Only in a build with QET_ADDON_EDITION_API.
	QString editionName();
	QString editionVersion();
	QString editionTitle();
	const QHash<QString, QString> &editionTable();

	/// every invokable method of @p meta (QetScriptApi::staticMetaObject),
	/// overloads and default-argument variants each once
	QList<Method> methods(const QMetaObject *meta);

	/// the JSON type name of a C++ parameter type
	QString jsonType(QMetaType type);

	/// convert @p value to @p type; false when it does not fit
	bool fromJson(const QJsonValue &value, QMetaType type, QVariant *out, QString *why);
	QJsonValue toJson(const QVariant &value);

	enum class CallError { None, UnknownMethod, BadArguments, NoPermission, Failed };

	/**
		@brief Call @p method on @p target with @p args.
		@param permissions what the caller was granted
		@param result the return value as JSON (null for void)
		@param message why it failed
		@param table method -> permission of @p target: the core API's
		(permissionTable()) when null, else an extension's
		(AddonExtensions::Api::permissions)
	*/
	CallError call(QObject *target, const QString &method, const QJsonArray &args,
		       const QStringList &permissions, QJsonValue *result, QString *message,
		       const QHash<QString, QString> *table = nullptr);

		/// methods() with the permissions of @p table instead of the core's
	QList<Method> methods(const QMetaObject *meta, const QHash<QString, QString> &table);
}

#endif // ADDONAPI_H
