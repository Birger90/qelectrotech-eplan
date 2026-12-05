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
#ifndef ADDONEXTENSIONS_H
#define ADDONEXTENSIONS_H

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

class QObject;
class QMetaObject;
class QETProject;
class DiagramView;
class AddonManifest;

/**
	@brief What a build of QElectroTech adds to the add-on API beyond the
	core (dev_doc/addons/capabilities.md).

	The core API is the script API (QetScriptApi) and the fixed message
	set of the protocol. An edition of QElectroTech that has more (an
	in-house build, a distribution) registers it here at start, before
	the add-ons run, instead of changing the core:

	@li an API extension: an object of its own whose invokable methods
	add-ons call with api.call, like the methods of the core;
	@li a message extension: messages with a prefix of their own
	("cad.info"), answered by a function;
	@li a permission the user grants for them.

	Add-ons ask what is there with api.capabilities and name what they
	need in their manifest ("requires"); an add-on whose needs are not
	met is not started, and the manager says what is missing.
*/
namespace AddonExtensions
{
		/// project, view, log of the call, whether it joins an open undo step
	using ApiFactory = std::function<QObject *(QETProject *, DiagramView *,
						   QStringList *, bool)>;

	struct Api
	{
		QString name;		///< capability id, e.g. "org.example.tools"
		QString version;	///< "1.0"
		QString title;		///< shown to the user when it is missing
		const QMetaObject *meta = nullptr;
			/// method -> permission ("project.read", "a+b", "blocked")
		QHash<QString, QString> permissions;
		ApiFactory make;
	};

		/// addon id, method, params; code and message on failure
	using RpcHandler = std::function<QJsonValue(const QString &,
		const QString &, const QJsonObject &, int *, QString *)>;

	struct Rpc
	{
		QString name;		///< capability id, e.g. "cad"
		QString version;
		QString title;
		QString prefix;		///< "cad." : every message starting with it
		QString permission;	///< needed for each of them ("" : none)
		QStringList methods;	///< listed in api.capabilities
		RpcHandler handler;
	};

	struct Permission
	{
		QString id;
		QString title;		///< what the user agrees to, in the consent
	};

		/// false when the name, a method or a prefix is taken already
	bool registerApi(const Api &api, QString *why = nullptr);
	bool registerRpc(const Rpc &rpc, QString *why = nullptr);
	bool registerPermission(const Permission &permission);
		/// for tests: forget every extension
	void clear();

	const QList<Api> &apis();
	const QList<Rpc> &rpcs();
	const QList<Permission> &permissions();

		/// the API extension that has @p method, or nullptr
	const Api *apiFor(const QString &method);
		/// the message extension whose prefix @p method has, or nullptr
	const Rpc *rpcFor(const QString &method);

		/// the core permissions and those of the extensions
	QStringList permissionIds();

		/**
			@brief Every capability id of this build: "api:<method>"
			for each core API method, "<name>" and "<name>@<version>"
			for each extension, "permission:<id>", "protocol:<n>",
			"api-version:<major>.<minor>" for each API version
			accepted.
		*/
	QStringList capabilityIds();

		/// api.capabilities: the API versions, methods, extensions
	QJsonObject capabilities();

		/**
			@brief What @p manifest needs that this build does not
			have: its "requires" and its permissions, as sentences
			for the user. Empty: it can run.
		*/
	QStringList missing(const AddonManifest &manifest);
}

#endif // ADDONEXTENSIONS_H
