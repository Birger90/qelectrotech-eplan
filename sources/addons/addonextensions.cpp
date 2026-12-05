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
#include "addonextensions.h"

#include "addonapi.h"
#include "addonmanifest.h"

#include <QCoreApplication>
#include <QJsonArray>

namespace {
	QList<AddonExtensions::Api> &apiList()
	{
		static QList<AddonExtensions::Api> l;
		return l;
	}
	QList<AddonExtensions::Rpc> &rpcList()
	{
		static QList<AddonExtensions::Rpc> l;
		return l;
	}
	QList<AddonExtensions::Permission> &permissionList()
	{
		static QList<AddonExtensions::Permission> l;
		return l;
	}

		/// the messages of the protocol itself (dev_doc/addons/protocol.md)
	const QStringList &coreMessages()
	{
		static const QStringList l{
			QStringLiteral("session.hello"), QStringLiteral("session.bye"),
			QStringLiteral("api.version"), QStringLiteral("api.methods"),
			QStringLiteral("api.capabilities"), QStringLiteral("api.call"),
			QStringLiteral("api.batch"), QStringLiteral("project.list"),
			QStringLiteral("project.current"), QStringLiteral("context.get"),
			QStringLiteral("transaction.begin"), QStringLiteral("transaction.commit"),
			QStringLiteral("transaction.rollback"), QStringLiteral("events.subscribe"),
			QStringLiteral("events.unsubscribe"), QStringLiteral("settings.get"),
			QStringLiteral("settings.set"),
			QStringLiteral("log.write"), QStringLiteral("ui.notify"),
			QStringLiteral("ui.status"), QStringLiteral("ui.progress"),
			QStringLiteral("ui.dialog"), QStringLiteral("ui.message"),
			QStringLiteral("ui.chooseFile"), QStringLiteral("ui.dock"),
			QStringLiteral("ui.openProject"), QStringLiteral("ui.reloadCollection")};
		return l;
	}

	bool usable(const QString &permission)
	{
		return !permission.isEmpty() && permission != QLatin1String("blocked");
	}

	QString tr(const char *text)
	{
		return QCoreApplication::translate("AddonExtensions", text);
	}
}

namespace AddonExtensions {

bool registerApi(const Api &api, QString *why)
{
	auto fail = [why](const QString &w) { if (why) *why = w; return false; };
	if (api.name.isEmpty() || !api.meta || !api.make)
		return fail(QStringLiteral("an API extension needs a name, a meta object and a factory"));
	for (const Api &a : std::as_const(apiList()))
		if (a.name == api.name) return fail(QStringLiteral("extension %1 is registered already").arg(api.name));
	for (auto it = api.permissions.begin(); it != api.permissions.end(); ++it) {
		if (!usable(it.value())) continue;
		if (usable(AddonApi::permissionTable().value(it.key())))
			return fail(QStringLiteral("%1 is a method of the core API").arg(it.key()));
		if (apiFor(it.key()))
			return fail(QStringLiteral("%1 is a method of another extension").arg(it.key()));
	}
	apiList() << api;
	return true;
}

bool registerRpc(const Rpc &rpc, QString *why)
{
	auto fail = [why](const QString &w) { if (why) *why = w; return false; };
	if (rpc.name.isEmpty() || !rpc.prefix.endsWith(QLatin1Char('.')) || !rpc.handler)
		return fail(QStringLiteral("a message extension needs a name, a prefix ending in \".\" and a handler"));
	for (const QString &m : coreMessages())
		if (m.startsWith(rpc.prefix))
			return fail(QStringLiteral("the prefix %1 is used by the protocol").arg(rpc.prefix));
	for (const Rpc &r : std::as_const(rpcList()))
		if (r.name == rpc.name || r.prefix.startsWith(rpc.prefix) || rpc.prefix.startsWith(r.prefix))
			return fail(QStringLiteral("%1 or %2 is registered already").arg(rpc.name, rpc.prefix));
	rpcList() << rpc;
	return true;
}

bool registerPermission(const Permission &permission)
{
	if (permission.id.isEmpty() || permissionIds().contains(permission.id)) return false;
	permissionList() << permission;
	return true;
}

void clear()
{
	apiList().clear();
	rpcList().clear();
	permissionList().clear();
}

const QList<Api> &apis() { return apiList(); }
const QList<Rpc> &rpcs() { return rpcList(); }
const QList<Permission> &permissions() { return permissionList(); }

const Api *apiFor(const QString &method)
{
	for (const Api &a : std::as_const(apiList()))
		if (usable(a.permissions.value(method))) return &a;
	return nullptr;
}

const Rpc *rpcFor(const QString &method)
{
	for (const Rpc &r : std::as_const(rpcList()))
		if (method.startsWith(r.prefix)) return &r;
	return nullptr;
}

QStringList permissionIds()
{
	QStringList l = AddonManifest::permissionIds();
	for (const Permission &p : std::as_const(permissionList())) l << p.id;
	return l;
}

QStringList capabilityIds()
{
	QStringList l;
	l << QStringLiteral("protocol:%1").arg(AddonApiVersion::Protocol);
	for (const QString &v : AddonApiVersion::accepted()) l << QStringLiteral("api-version:") + v;
	const QHash<QString, QString> &table = AddonApi::permissionTable();
	for (auto it = table.begin(); it != table.end(); ++it)
		if (usable(it.value())) l << QStringLiteral("api:") + it.key();
	for (const QString &m : coreMessages()) l << QStringLiteral("message:") + m;
	for (const Api &a : std::as_const(apiList())) {
		l << a.name << a.name + QLatin1Char('@') + a.version;
		for (auto it = a.permissions.begin(); it != a.permissions.end(); ++it)
			if (usable(it.value())) l << QStringLiteral("api:") + it.key();
	}
	for (const Rpc &r : std::as_const(rpcList())) {
		l << r.name << r.name + QLatin1Char('@') + r.version;
		for (const QString &m : r.methods) l << QStringLiteral("message:") + m;
	}
	for (const QString &p : permissionIds()) l << QStringLiteral("permission:") + p;
	l.removeDuplicates();
	l.sort();
	return l;
}

QJsonObject capabilities()
{
	QJsonArray core;
	const QHash<QString, QString> &table = AddonApi::permissionTable();
	QStringList names;
	for (auto it = table.begin(); it != table.end(); ++it)
		if (usable(it.value())) names << it.key();
	names.sort();
	for (const QString &n : std::as_const(names)) core << n;

	QJsonObject extensions;
	for (const Api &a : std::as_const(apiList())) {
		QStringList m;
		for (auto it = a.permissions.begin(); it != a.permissions.end(); ++it)
			if (usable(it.value())) m << it.key();
		m.sort();
		extensions.insert(a.name, QJsonObject{
			{QStringLiteral("kind"), QStringLiteral("api")},
			{QStringLiteral("version"), a.version},
			{QStringLiteral("title"), a.title},
			{QStringLiteral("methods"), QJsonArray::fromStringList(m)}});
	}
	for (const Rpc &r : std::as_const(rpcList())) {
		extensions.insert(r.name, QJsonObject{
			{QStringLiteral("kind"), QStringLiteral("messages")},
			{QStringLiteral("version"), r.version},
			{QStringLiteral("title"), r.title},
			{QStringLiteral("prefix"), r.prefix},
			{QStringLiteral("permission"), r.permission},
			{QStringLiteral("methods"), QJsonArray::fromStringList(r.methods)}});
	}
	return QJsonObject{
		{QStringLiteral("api"), AddonApiVersion::text()},
		{QStringLiteral("accepted"), QJsonArray::fromStringList(AddonApiVersion::accepted())},
		{QStringLiteral("protocol"), AddonApiVersion::Protocol},
		{QStringLiteral("methods"), core},
		{QStringLiteral("messages"), QJsonArray::fromStringList(coreMessages())},
		{QStringLiteral("permissions"), QJsonArray::fromStringList(permissionIds())},
		{QStringLiteral("events"), QJsonArray::fromStringList(AddonManifest::eventIds())},
		{QStringLiteral("menus"), QJsonArray::fromStringList(AddonManifest::menuIds())},
		{QStringLiteral("extensions"), extensions},
		{QStringLiteral("ids"), QJsonArray::fromStringList(capabilityIds())}};
}

QStringList missing(const AddonManifest &manifest)
{
	QStringList l;
	const QStringList have_permissions = permissionIds();
	for (const QString &p : manifest.permissions())
		if (!have_permissions.contains(p))
			l << tr("the permission \"%1\"").arg(p);

	const QStringList have = capabilityIds();
	for (const QString &r : manifest.requirements()) {
		if (have.contains(r)) continue;
			// "name@1.2": that extension, at least that version
		const int at = r.indexOf(QLatin1Char('@'));
		if (at > 0) {
			const QString name = r.left(at);
			const AddonVersion need = AddonVersion::parse(r.mid(at + 1));
			QString version;
			for (const Api &a : std::as_const(apiList())) if (a.name == name) version = a.version;
			for (const Rpc &x : std::as_const(rpcList())) if (x.name == name) version = x.version;
			const AddonVersion got = AddonVersion::parse(version);
			if (need.valid && got.valid && got.parts.value(0) == need.parts.value(0) && !(got < need))
				continue;
			l << (version.isEmpty() ? tr("the extension \"%1\"").arg(name)
					       : tr("the extension \"%1\" %2 (here: %3)").arg(name, r.mid(at + 1), version));
		} else if (r.startsWith(QLatin1String("api:"))) {
			l << tr("the API method \"%1\"").arg(r.mid(4));
		} else if (r.startsWith(QLatin1String("message:"))) {
			l << tr("the message \"%1\"").arg(r.mid(8));
		} else {
			l << tr("\"%1\"").arg(r);
		}
	}
	return l;
}

} // namespace AddonExtensions
