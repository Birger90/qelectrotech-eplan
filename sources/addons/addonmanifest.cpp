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
#include "addonmanifest.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

namespace {
	const QRegularExpression &idPattern()
	{
		// reverse domain style, like org.example.labels
		static const QRegularExpression re(
			QStringLiteral("^[a-z0-9][a-z0-9_-]*(\\.[a-z0-9][a-z0-9_-]*)+$"));
		return re;
	}
	const QRegularExpression &commandPattern()
	{
		static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9_.-]{0,63}$"));
		return re;
	}

	/// a path inside the add-on folder: relative, no "..", no drive
	bool safeRelative(const QString &path)
	{
		if (path.isEmpty()) return false;
		if (QDir::isAbsolutePath(path)) return false;
		if (path.contains(QLatin1Char(':')) || path.contains(QLatin1Char('\\'))) return false;
		const QStringList parts = path.split(QLatin1Char('/'));
		for (const QString &p : parts)
			if (p == QLatin1String("..")) return false;
		return true;
	}
}

AddonVersion AddonVersion::parse(const QString &text)
{
	AddonVersion v;
	QString t = text.trimmed();
	if (t.startsWith(QLatin1Char('v'))) t.remove(0, 1);
		// a pre-release or build suffix is ignored for ordering: 1.2.0-rc1 = 1.2.0
	const int dash = t.indexOf(QRegularExpression(QStringLiteral("[-+]")));
	if (dash > 0) t.truncate(dash);
	if (t.isEmpty()) return v;
	const QStringList parts = t.split(QLatin1Char('.'));
	if (parts.size() > 4) return v;
	for (const QString &p : parts) {
		bool ok = false;
		const int n = p.toInt(&ok);
		if (!ok || n < 0) return AddonVersion();
		v.parts << n;
	}
	v.valid = true;
	return v;
}

int AddonVersion::compare(const AddonVersion &other) const
{
	const int n = qMax(parts.size(), other.parts.size());
	for (int i = 0; i < n; ++i) {
		const int a = i < parts.size() ? parts.at(i) : 0;
		const int b = i < other.parts.size() ? other.parts.at(i) : 0;
		if (a != b) return a < b ? -1 : 1;
	}
	return 0;
}

QString AddonVersion::toString() const
{
	QStringList s;
	for (int p : parts) s << QString::number(p);
	return s.join(QLatin1Char('.'));
}

bool AddonVersion::satisfies(const QString &requirement, QString *error) const
{
	const QStringList terms = requirement.split(QRegularExpression(QStringLiteral("[\\s,]+")),
						    Qt::SkipEmptyParts);
	static const QRegularExpression term(QStringLiteral("^(>=|<=|>|<|=|==)?\\s*(.+)$"));
	for (const QString &t : terms) {
		const QRegularExpressionMatch m = term.match(t);
		const AddonVersion v = AddonVersion::parse(m.captured(2));
		if (!m.hasMatch() || !v.valid) {
			if (error) *error = QStringLiteral("not a version requirement: %1").arg(t);
			return false;
		}
		const QString op = m.captured(1);
		const int c = compare(v);
		bool ok = true;
		if (op == QLatin1String(">=")) ok = c >= 0;
		else if (op == QLatin1String("<=")) ok = c <= 0;
		else if (op == QLatin1String(">")) ok = c > 0;
		else if (op == QLatin1String("<")) ok = c < 0;
		else ok = c == 0;
		if (!ok) return false;
	}
	return true;
}

QStringList AddonManifest::menuIds()
{
	return {QStringLiteral("file"), QStringLiteral("file/import"), QStringLiteral("file/export"),
		QStringLiteral("edit"), QStringLiteral("project"), QStringLiteral("numbering"),
		QStringLiteral("lists"), QStringLiteral("display"), QStringLiteral("cabinet"),
		QStringLiteral("labels"), QStringLiteral("part-import"), QStringLiteral("settings"),
		QStringLiteral("windows"), QStringLiteral("help"), QStringLiteral("addons")};
}

QStringList AddonManifest::contexts()
{
	return {QStringLiteral("always"), QStringLiteral("project"), QStringLiteral("canvas"),
		QStringLiteral("selection"), QStringLiteral("element"), QStringLiteral("conductor")};
}

QStringList AddonManifest::permissionIds()
{
	return {QStringLiteral("project.read"), QStringLiteral("project.write"),
		QStringLiteral("files.write"), QStringLiteral("network"), QStringLiteral("ui"),
		QStringLiteral("events"), QStringLiteral("settings")};
}

QStringList AddonManifest::eventIds()
{
	return {QStringLiteral("project.opened"), QStringLiteral("project.closed"),
		QStringLiteral("project.saved"), QStringLiteral("project.changed"),
		QStringLiteral("project.activated"), QStringLiteral("folio.activated"),
		QStringLiteral("element.added"), QStringLiteral("element.changed"),
		QStringLiteral("element.removed"), QStringLiteral("conductor.added"),
		QStringLiteral("conductor.changed"), QStringLiteral("conductor.removed"),
		QStringLiteral("selection.changed"), QStringLiteral("simulation.started"),
		QStringLiteral("simulation.stopped"), QStringLiteral("settings.changed")};
}

QStringList AddonManifest::settingTypes()
{
	return {QStringLiteral("string"), QStringLiteral("text"), QStringLiteral("int"),
		QStringLiteral("double"), QStringLiteral("bool"), QStringLiteral("choice"),
		QStringLiteral("file"), QStringLiteral("folder"), QStringLiteral("color"),
		QStringLiteral("label"), QStringLiteral("image"), QStringLiteral("list")};
}

QStringList AddonManifest::contributionKinds()
{
	return {QStringLiteral("checks"), QStringLiteral("generators"),
		QStringLiteral("simulation"), QStringLiteral("devices"),
		QStringLiteral("catalogs"), QStringLiteral("docks"),
		QStringLiteral("settingsPages"), QStringLiteral("statusItems")};
}

QString AddonManifest::currentPlatform()
{
#if defined(Q_OS_WIN)
	return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
	return QStringLiteral("macos");
#else
	return QStringLiteral("linux");
#endif
}

AddonManifest AddonManifest::fromFile(const QString &path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		AddonManifest m;
		m.m_folder = QFileInfo(path).absolutePath();
		m.error(QStringLiteral("cannot read %1").arg(path));
		return m;
	}
		// a manifest is a few kilobytes; refuse something that is not one
	if (file.size() > 1024 * 1024) {
		AddonManifest m;
		m.m_folder = QFileInfo(path).absolutePath();
		m.error(QStringLiteral("qet-addon.json is larger than 1 MB"));
		return m;
	}
	return fromJson(file.readAll(), QFileInfo(path).absolutePath());
}

AddonManifest AddonManifest::fromJson(const QByteArray &json, const QString &folder)
{
	QJsonParseError pe;
	const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
	if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
		AddonManifest m;
		m.m_folder = folder;
		m.error(pe.error != QJsonParseError::NoError
				? QStringLiteral("not valid JSON at offset %1: %2").arg(pe.offset).arg(pe.errorString())
				: QStringLiteral("the manifest must be a JSON object"));
		return m;
	}
	return fromObject(doc.object(), folder);
}

AddonManifest AddonManifest::fromObject(const QJsonObject &object, const QString &folder)
{
	AddonManifest m;
	m.m_folder = folder;
	m.m_json = object;
	m.read(object);
	return m;
}

QList<AddonSetting> AddonManifest::parseFields(const QJsonArray &array, const QString &where,
					       QStringList *errors)
{
	QList<AddonSetting> list;
	QStringList keys;
	for (int i = 0; i < array.size(); ++i) {
		const QJsonObject o = array.at(i).toObject();
		const QString at = QStringLiteral("%1[%2]").arg(where).arg(i);
		AddonSetting s;
		s.key = o.value(QStringLiteral("key")).toString();
		s.type = o.value(QStringLiteral("type")).toString(QStringLiteral("string"));
		s.label = o.value(QStringLiteral("label")).toString(s.key);
		s.defaultValue = o.value(QStringLiteral("default")).toVariant();
		for (const QJsonValue &c : o.value(QStringLiteral("choices")).toArray())
			s.choices << c.toString();
		if (o.contains(QStringLiteral("min")) || o.contains(QStringLiteral("max"))) {
			s.hasRange = true;
			s.min = o.value(QStringLiteral("min")).toDouble(-1e12);
			s.max = o.value(QStringLiteral("max")).toDouble(1e12);
		}
		if (s.key.isEmpty() && s.type != QLatin1String("label") && s.type != QLatin1String("image")) {
			if (errors) *errors << QStringLiteral("%1: no key").arg(at);
			continue;
		}
		if (!settingTypes().contains(s.type)) {
			if (errors) *errors << QStringLiteral("%1: unknown type \"%2\"").arg(at, s.type);
			continue;
		}
		if (s.type == QLatin1String("choice") && s.choices.isEmpty()) {
			if (errors) *errors << QStringLiteral("%1: a choice needs \"choices\"").arg(at);
			continue;
		}
		if (!s.key.isEmpty() && keys.contains(s.key)) {
			if (errors) *errors << QStringLiteral("%1: key \"%2\" twice").arg(at, s.key);
			continue;
		}
		keys << s.key;
		list << s;
	}
	return list;
}

void AddonManifest::read(const QJsonObject &o)
{
	static const QStringList known{
		QStringLiteral("$schema"), QStringLiteral("manifestVersion"), QStringLiteral("id"),
		QStringLiteral("name"), QStringLiteral("description"), QStringLiteral("author"),
		QStringLiteral("license"), QStringLiteral("version"), QStringLiteral("api"),
		QStringLiteral("platforms"), QStringLiteral("runtime"), QStringLiteral("mode"),
		QStringLiteral("dependencies"), QStringLiteral("permissions"), QStringLiteral("icon"),
		QStringLiteral("translations"), QStringLiteral("commands"), QStringLiteral("contributes"),
		QStringLiteral("events"), QStringLiteral("settings"), QStringLiteral("repository"),
		QStringLiteral("requires")};
	for (const QString &k : o.keys())
		if (!known.contains(k)) m_warnings << QStringLiteral("unknown key \"%1\" ignored").arg(k);

	const int mv = o.value(QStringLiteral("manifestVersion")).toInt(0);
	if (mv != 1) error(QStringLiteral("manifestVersion must be 1"));

	m_id = o.value(QStringLiteral("id")).toString();
	if (!idPattern().match(m_id).hasMatch() || m_id.size() > 100)
		error(QStringLiteral("id \"%1\" is not a reverse domain name such as org.example.labels").arg(m_id));

	m_name = o.value(QStringLiteral("name"));
	if (text(m_name, QString()).isEmpty()) error(QStringLiteral("no name"));
	m_description = o.value(QStringLiteral("description"));
	m_author = o.value(QStringLiteral("author")).toString();
	if (m_author.isEmpty()) error(QStringLiteral("no author"));
	m_license = o.value(QStringLiteral("license")).toString();
	if (m_license.isEmpty()) error(QStringLiteral("no license (an SPDX identifier, such as GPL-2.0-or-later)"));
	m_version = o.value(QStringLiteral("version")).toString();
	if (!AddonVersion::parse(m_version).valid) error(QStringLiteral("version \"%1\" is not a version").arg(m_version));
	m_api = o.value(QStringLiteral("api")).toString();
	{
		const AddonVersion a = AddonVersion::parse(m_api);
		if (!a.valid || a.parts.size() > 2)
			error(QStringLiteral("api \"%1\" must be the API version needed, such as \"1.0\"").arg(m_api));
	}
	for (const QJsonValue &p : o.value(QStringLiteral("platforms")).toArray()) {
		const QString s = p.toString();
		if (s != QLatin1String("linux") && s != QLatin1String("windows") && s != QLatin1String("macos"))
			error(QStringLiteral("platform \"%1\" unknown (linux, windows, macos)").arg(s));
		else m_platforms << s;
	}
	m_icon = o.value(QStringLiteral("icon")).toString();
	if (!m_icon.isEmpty() && !safeRelative(m_icon)) error(QStringLiteral("icon must be a path inside the add-on folder"));
	m_translations = o.value(QStringLiteral("translations")).toString();
	if (!m_translations.isEmpty() && !safeRelative(m_translations))
		error(QStringLiteral("translations must be a folder inside the add-on folder"));

	const QJsonObject runtime = o.value(QStringLiteral("runtime")).toObject();
	m_runtime_type = runtime.value(QStringLiteral("type")).toString();
	if (m_runtime_type != QLatin1String("python") && m_runtime_type != QLatin1String("executable"))
		error(QStringLiteral("runtime.type must be \"python\" or \"executable\""));
	m_entry = runtime.value(QStringLiteral("entry"));
	if (m_entry.isObject()) {
		for (const QString &k : m_entry.toObject().keys())
			if (!safeRelative(m_entry.toObject().value(k).toString()))
				error(QStringLiteral("runtime.entry.%1 must be a path inside the add-on folder").arg(k));
	} else if (!safeRelative(m_entry.toString())) {
		error(QStringLiteral("runtime.entry must be a path inside the add-on folder"));
	}
	for (const QJsonValue &a : runtime.value(QStringLiteral("args")).toArray()) m_arguments << a.toString();
	m_python = runtime.value(QStringLiteral("python")).toString();
	m_requirements = runtime.value(QStringLiteral("requirements")).toString();
	if (!m_requirements.isEmpty() && !safeRelative(m_requirements))
		error(QStringLiteral("runtime.requirements must be a file inside the add-on folder"));
	if (m_runtime_type == QLatin1String("executable") && !m_requirements.isEmpty())
		m_warnings << QStringLiteral("runtime.requirements is for Python add-ons only");

	m_mode = o.value(QStringLiteral("mode")).toString(QStringLiteral("action"));
	if (m_mode != QLatin1String("action") && m_mode != QLatin1String("service"))
		error(QStringLiteral("mode must be \"action\" or \"service\""));

	for (const QJsonValue &d : o.value(QStringLiteral("dependencies")).toArray()) {
		const QJsonObject dep = d.toObject();
		const QString id = dep.value(QStringLiteral("id")).toString();
		const QString ver = dep.value(QStringLiteral("version")).toString();
		QString e;
		if (!idPattern().match(id).hasMatch()) error(QStringLiteral("dependency id \"%1\" is not an add-on id").arg(id));
		else if (!ver.isEmpty() && !AddonVersion::parse(QStringLiteral("0")).satisfies(ver, &e) && !e.isEmpty())
			error(QStringLiteral("dependency %1: %2").arg(id, e));
		else m_dependencies << qMakePair(id, ver);
	}

	for (const QJsonValue &p : o.value(QStringLiteral("permissions")).toArray()) {
		const QString s = p.toString();
			// a permission of an extension this build may not have
			// (AddonExtensions): kept, and named when it is missing
		static const QRegularExpression permission_id(QStringLiteral("^[a-z][a-z0-9]*([.-][a-z0-9]+)*$"));
		if (!permission_id.match(s).hasMatch()) error(QStringLiteral("permission \"%1\" unknown").arg(s));
		else if (!m_permissions.contains(s)) m_permissions << s;
	}
	m_permissions.sort();
	for (const QJsonValue &r : o.value(QStringLiteral("requires")).toArray()) {
		const QString s = r.toString().trimmed();
		if (s.isEmpty()) error(QStringLiteral("an empty entry in \"requires\""));
		else if (!m_requires.contains(s)) m_requires << s;
	}

	QStringList command_ids;
	const QJsonArray commands = o.value(QStringLiteral("commands")).toArray();
	for (int i = 0; i < commands.size(); ++i) {
		const QJsonObject c = commands.at(i).toObject();
		AddonCommand cmd;
		cmd.id = c.value(QStringLiteral("id")).toString();
		cmd.title = text(c.value(QStringLiteral("title")), QString());
		cmd.tooltip = text(c.value(QStringLiteral("tooltip")), QString());
		cmd.icon = c.value(QStringLiteral("icon")).toString();
		cmd.shortcut = c.value(QStringLiteral("shortcut")).toString();
		cmd.context = c.value(QStringLiteral("context")).toString(QStringLiteral("always"));
		if (!commandPattern().match(cmd.id).hasMatch()) { error(QStringLiteral("commands[%1]: id \"%2\" invalid").arg(i).arg(cmd.id)); continue; }
		if (command_ids.contains(cmd.id)) { error(QStringLiteral("command \"%1\" twice").arg(cmd.id)); continue; }
		if (cmd.title.isEmpty()) error(QStringLiteral("command \"%1\": no title").arg(cmd.id));
		if (!contexts().contains(cmd.context)) error(QStringLiteral("command \"%1\": context \"%2\" unknown").arg(cmd.id, cmd.context));
		if (!cmd.icon.isEmpty() && !cmd.icon.startsWith(QLatin1String("builtin:")) && !safeRelative(cmd.icon))
			error(QStringLiteral("command \"%1\": icon must be inside the add-on folder").arg(cmd.id));
		command_ids << cmd.id;
		m_commands << cmd;
	}
	auto checkCommand = [&](const QString &where, const QString &id) {
		if (!command_ids.contains(id)) error(QStringLiteral("%1: no command \"%2\"").arg(where, id));
	};

	const QJsonObject contributes = o.value(QStringLiteral("contributes")).toObject();
	for (const QString &k : contributes.keys()) {
		static const QStringList own{QStringLiteral("menus"), QStringLiteral("contextMenus"),
			QStringLiteral("toolbars"), QStringLiteral("importers"), QStringLiteral("exporters"),
			QStringLiteral("cadFormats")};
		if (!own.contains(k) && !contributionKinds().contains(k))
			m_warnings << QStringLiteral("contributes.%1 unknown, ignored").arg(k);
	}
	for (const QJsonValue &v : contributes.value(QStringLiteral("menus")).toArray()) {
		const QJsonObject m = v.toObject();
		AddonMenuEntry e{m.value(QStringLiteral("menu")).toString(),
				 m.value(QStringLiteral("command")).toString(),
				 m.value(QStringLiteral("group")).toString()};
		if (!menuIds().contains(e.menu)) { error(QStringLiteral("menu \"%1\" unknown").arg(e.menu)); continue; }
		checkCommand(QStringLiteral("menus"), e.command);
		m_menus << e;
	}
	for (const QJsonValue &v : contributes.value(QStringLiteral("contextMenus")).toArray()) {
		const QJsonObject m = v.toObject();
		AddonMenuEntry e{m.value(QStringLiteral("context")).toString(QStringLiteral("canvas")),
				 m.value(QStringLiteral("command")).toString(), QString()};
		if (!contexts().contains(e.menu)) { error(QStringLiteral("context menu \"%1\" unknown").arg(e.menu)); continue; }
		checkCommand(QStringLiteral("contextMenus"), e.command);
		m_context_menus << e;
	}
	for (const QJsonValue &v : contributes.value(QStringLiteral("toolbars")).toArray()) {
		const QJsonObject t = v.toObject();
		const QString id = t.value(QStringLiteral("id")).toString();
		QStringList cmds;
		for (const QJsonValue &c : t.value(QStringLiteral("commands")).toArray()) {
			checkCommand(QStringLiteral("toolbars"), c.toString());
			cmds << c.toString();
		}
		if (!commandPattern().match(id).hasMatch()) { error(QStringLiteral("toolbar id \"%1\" invalid").arg(id)); continue; }
		m_toolbars << qMakePair(id, qMakePair(text(t.value(QStringLiteral("title")), QString()), cmds));
	}
	auto formats = [&](const QString &kind, QList<AddonFileFormat> *out) {
		for (const QJsonValue &v : contributes.value(kind).toArray()) {
			const QJsonObject f = v.toObject();
			AddonFileFormat ff;
			ff.id = f.value(QStringLiteral("id")).toString();
			ff.title = text(f.value(QStringLiteral("title")), QString());
			ff.command = f.value(QStringLiteral("command")).toString();
			for (const QJsonValue &e : f.value(QStringLiteral("extensions")).toArray()) {
				QString x = e.toString().toLower();
				if (x.startsWith(QLatin1Char('.'))) x.remove(0, 1);
				if (!x.isEmpty()) ff.extensions << x;
			}
			if (!commandPattern().match(ff.id).hasMatch()) { error(QStringLiteral("%1: id \"%2\" invalid").arg(kind, ff.id)); continue; }
			if (ff.extensions.isEmpty()) { error(QStringLiteral("%1 \"%2\": no extensions").arg(kind, ff.id)); continue; }
			if (!ff.command.isEmpty()) checkCommand(kind, ff.command);
			*out << ff;
		}
	};
	formats(QStringLiteral("importers"), &m_importers);
	formats(QStringLiteral("exporters"), &m_exporters);
	formats(QStringLiteral("cadFormats"), &m_cad_formats);
	for (const QString &kind : contributionKinds()) {
		const QJsonArray a = contributes.value(kind).toArray();
		for (int i = 0; i < a.size(); ++i) {
			const QJsonObject c = a.at(i).toObject();
			if (!commandPattern().match(c.value(QStringLiteral("id")).toString()).hasMatch())
				error(QStringLiteral("contributes.%1[%2]: no valid id").arg(kind).arg(i));
			if (kind == QLatin1String("settingsPages") || kind == QLatin1String("docks")) {
				QStringList e;
				parseFields(c.value(QStringLiteral("fields")).toArray(),
					    QStringLiteral("contributes.%1[%2].fields").arg(kind).arg(i), &e);
				m_errors << e;
			}
		}
		if (!a.isEmpty()) m_contributions.insert(kind, a);
	}

	for (const QJsonValue &e : o.value(QStringLiteral("events")).toArray()) {
		const QString s = e.toString();
		if (!eventIds().contains(s)) error(QStringLiteral("event \"%1\" unknown").arg(s));
		else m_events << s;
	}
	if (!m_events.isEmpty() && !m_permissions.contains(QStringLiteral("events")))
		error(QStringLiteral("events need the \"events\" permission"));
	{
		QStringList e;
		m_settings = parseFields(o.value(QStringLiteral("settings")).toArray(), QStringLiteral("settings"), &e);
		m_errors << e;
	}
	m_repository = o.value(QStringLiteral("repository")).toObject();
}

QString AddonManifest::text(const QJsonValue &v, const QString &lang) const
{
	if (v.isString()) return v.toString();
	if (!v.isObject()) return QString();
	const QJsonObject o = v.toObject();
	if (!lang.isEmpty() && o.contains(lang)) return o.value(lang).toString();
	if (!lang.isEmpty() && o.contains(lang.left(2))) return o.value(lang.left(2)).toString();
	if (o.contains(QStringLiteral("en"))) return o.value(QStringLiteral("en")).toString();
	return o.isEmpty() ? QString() : o.begin().value().toString();
}

QString AddonManifest::name(const QString &lang) const
{
	return text(m_name, lang);
}

QString AddonManifest::description(const QString &lang) const
{
	return text(m_description, lang);
}

QString AddonManifest::entry() const
{
	if (m_entry.isObject()) return m_entry.toObject().value(currentPlatform()).toString();
	return m_entry.toString();
}

AddonCommand AddonManifest::command(const QString &id) const
{
	for (const AddonCommand &c : m_commands)
		if (c.id == id) return c;
	return AddonCommand();
}

int AddonManifest::apiMajor() const
{
	return AddonVersion::parse(m_api).parts.value(0);
}

bool AddonManifest::isCompatible(QString *why) const
{
	const AddonVersion need = AddonVersion::parse(m_api);
	if (!need.valid) {
		if (why) *why = QStringLiteral("no valid api version");
		return false;
	}
	const int major = need.parts.value(0);
	const int minor = need.parts.value(1);
	if (!AddonApiVersion::accepts(major, minor)) {
		if (why) *why = QStringLiteral("needs API %1, this QElectroTech has API %2")
				.arg(m_api, AddonApiVersion::accepted().join(QStringLiteral(", ")));
		return false;
	}
	if (!m_platforms.isEmpty() && !m_platforms.contains(currentPlatform())) {
		if (why) *why = QStringLiteral("not made for %1").arg(currentPlatform());
		return false;
	}
	if (entry().isEmpty()) {
		if (why) *why = QStringLiteral("no entry point for %1").arg(currentPlatform());
		return false;
	}
	return true;
}

QByteArray AddonManifest::consentDigest() const
{
	QCryptographicHash h(QCryptographicHash::Sha256);
	h.addData(m_id.toUtf8());
	h.addData(QByteArrayLiteral("\n"));
	h.addData(m_permissions.join(QLatin1Char(',')).toUtf8());
	h.addData(QByteArrayLiteral("\n"));
	h.addData(m_runtime_type.toUtf8());
	h.addData(entry().toUtf8());
	return h.result().toHex();
}
