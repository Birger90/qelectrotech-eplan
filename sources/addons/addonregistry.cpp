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
#include "addonregistry.h"
#include "addonextensions.h"

#include "../qetapp.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

namespace {
	QString key(const QString &id, const char *what)
	{
		// a dot is a group separator for neither QSettings nor INI,
		// but keep the id readable in the file
		return QStringLiteral("addons/%1/%2").arg(id, QLatin1String(what));
	}
}

AddonRegistry &AddonRegistry::instance()
{
	static AddonRegistry registry;
	return registry;
}

QString AddonRegistry::addonsDir()
{
	const QString env = qEnvironmentVariable("QET_ADDONS_DIR");
	if (!env.isEmpty()) return QDir::fromNativeSeparators(env);
	return QETApp::dataDir() + QStringLiteral("/addons");
}

QString AddonRegistry::cacheDir()
{
	const QString env = qEnvironmentVariable("QET_ADDONS_CACHE");
	if (!env.isEmpty()) return QDir::fromNativeSeparators(env);
	QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
	if (base.isEmpty()) base = QETApp::dataDir() + QStringLiteral("/cache");
	return base + QStringLiteral("/addons");
}

QString AddonRegistry::dataDirOf(const QString &id)
{
	return QETApp::dataDir() + QStringLiteral("/addon-data/") + id;
}

QString AddonRegistry::logFileOf(const QString &id)
{
	return QETApp::dataDir() + QStringLiteral("/addon-logs/") + id + QStringLiteral(".log");
}

bool AddonRegistry::developerMode()
{
	if (!qEnvironmentVariable("QET_ADDONS_DEV_PATH").isEmpty()) return true;
	return QSettings().value(QStringLiteral("addons/developer_mode"), false).toBool();
}

void AddonRegistry::setDeveloperMode(bool on)
{
	QSettings().setValue(QStringLiteral("addons/developer_mode"), on);
}

QStringList AddonRegistry::developerFolders()
{
	QStringList folders = QSettings().value(QStringLiteral("addons/developer_folders")).toStringList();
	const QString env = qEnvironmentVariable("QET_ADDONS_DEV_PATH");
	if (!env.isEmpty()) folders << env.split(QDir::listSeparator(), Qt::SkipEmptyParts);
	return folders;
}

void AddonRegistry::setDeveloperFolders(const QStringList &folders)
{
	QSettings().setValue(QStringLiteral("addons/developer_folders"), folders);
}

void AddonRegistry::reload()
{
	m_entries.clear();
	QStringList seen;
	scan(addonsDir(), false, &seen);
	if (developerMode())
		for (const QString &f : developerFolders()) scan(QDir::fromNativeSeparators(f), true, &seen);
	checkDependencies();
	emit changed();
}

void AddonRegistry::scan(const QString &folder, bool development, QStringList *seen)
{
	QDir dir(folder);
	if (!dir.exists()) return;
	QStringList candidates;
		// the folder itself is one add-on, or it holds one per sub-folder
	if (QFileInfo::exists(dir.filePath(QStringLiteral("qet-addon.json")))) candidates << dir.absolutePath();
	else
		for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
				// .installing-*, .old-*, .previous: the installer's own
				// folders (not hidden on Windows, where hidden is an attribute)
			if (!sub.startsWith(QLatin1Char('.')) && QFileInfo::exists(dir.filePath(sub + QStringLiteral("/qet-addon.json"))))
				candidates << dir.absoluteFilePath(sub);

	QSettings s;
	for (const QString &path : candidates) {
		Entry e;
		e.folder = path;
		e.development = development;
		e.manifest = AddonManifest::fromFile(path + QStringLiteral("/qet-addon.json"));
		const QString id = e.manifest.id();
		if (!e.manifest.isValid()) {
			e.problem = e.manifest.errors().join(QLatin1Char('\n'));
		} else if (seen->contains(id)) {
			e.problem = tr("Another add-on with the id %1 was found first.").arg(id);
		} else {
			QString why;
			if (!e.manifest.isCompatible(&why)) e.problem = why;
				// what it needs that this build does not have
				// (AddonExtensions): said before it is started
			else if (const QStringList need = AddonExtensions::missing(e.manifest); !need.isEmpty())
				e.problem = tr("Needs what this QElectroTech does not have: %1").arg(need.join(QStringLiteral("; ")));
			*seen << id;
		}
		if (!id.isEmpty()) {
				// a developer folder is on until switched off: that is
				// why it was added
			e.enabled = s.value(key(id, "enabled"), development).toBool();
			e.consented = s.value(key(id, "consent")).toByteArray() == e.manifest.consentDigest();
		}
		m_entries << e;
	}
}

void AddonRegistry::checkDependencies()
{
	for (Entry &e : m_entries) {
		if (!e.problem.isEmpty()) continue;
		for (const auto &dep : e.manifest.dependencies()) {
			const Entry *d = find(dep.first);
			if (!d || !d->problem.isEmpty()) {
				e.problem = tr("Needs the add-on %1, which is not installed.").arg(dep.first);
				break;
			}
			if (!AddonVersion::parse(d->manifest.version()).satisfies(dep.second)) {
				e.problem = tr("Needs %1 %2, version %3 is installed.")
						.arg(dep.first, dep.second, d->manifest.version());
				break;
			}
			if (!d->enabled) {
				e.problem = tr("Needs the add-on %1, which is switched off.").arg(dep.first);
				break;
			}
		}
	}
}

const AddonRegistry::Entry *AddonRegistry::find(const QString &id) const
{
	for (const Entry &e : m_entries)
		if (e.manifest.id() == id && e.problem != tr("Another add-on with the id %1 was found first.").arg(id))
			return &e;
	return nullptr;
}

void AddonRegistry::setEnabled(const QString &id, bool enabled)
{
	QSettings().setValue(key(id, "enabled"), enabled);
	reload();
}

void AddonRegistry::setConsent(const QString &id, bool given)
{
	const Entry *e = find(id);
	if (!e) return;
	QSettings s;
	if (given) s.setValue(key(id, "consent"), e->manifest.consentDigest());
	else s.remove(key(id, "consent"));
	reload();
}

QByteArray AddonRegistry::dependencyDigest(const QString &id) const
{
	const Entry *e = find(id);
	if (!e || e->manifest.requirementsFile().isEmpty()) return QByteArray();
	QFile f(e->folder + QLatin1Char('/') + e->manifest.requirementsFile());
	if (!f.open(QIODevice::ReadOnly)) return QByteArray();
	return QCryptographicHash::hash(f.readAll(), QCryptographicHash::Sha256).toHex();
}

bool AddonRegistry::hasDependencyConsent(const QString &id) const
{
	const QByteArray d = dependencyDigest(id);
	return d.isEmpty() || QSettings().value(key(id, "dependency_consent")).toByteArray() == d;
}

void AddonRegistry::setDependencyConsent(const QString &id, const QByteArray &digest)
{
	QSettings().setValue(key(id, "dependency_consent"), digest);
}

QVariant AddonRegistry::setting(const QString &id, const QString &k) const
{
	QSettings s;
	const QString full = QStringLiteral("addons/%1/settings/%2").arg(id, k);
	if (s.contains(full)) return s.value(full);
	if (const Entry *e = find(id))
		for (const AddonSetting &d : e->manifest.settings())
			if (d.key == k) return d.defaultValue;
	return QVariant();
}

QVariantMap AddonRegistry::settings(const QString &id) const
{
	QVariantMap map;
	if (const Entry *e = find(id)) {
		for (const AddonSetting &d : e->manifest.settings()) map.insert(d.key, setting(id, d.key));
		for (const QJsonValue &page : e->manifest.contributions(QStringLiteral("settingsPages")))
			for (const AddonSetting &d : AddonManifest::parseFields(
				     page.toObject().value(QStringLiteral("fields")).toArray(), QString(), nullptr))
				if (!d.key.isEmpty()) map.insert(d.key, setting(id, d.key).isValid() ? setting(id, d.key) : d.defaultValue);
	}
	QSettings s;
	s.beginGroup(QStringLiteral("addons/%1/settings").arg(id));
	for (const QString &k : s.childKeys()) map.insert(k, s.value(k));
	return map;
}

void AddonRegistry::setSetting(const QString &id, const QString &k, const QVariant &value)
{
	QSettings().setValue(QStringLiteral("addons/%1/settings/%2").arg(id, k), value);
	emit settingChanged(id, k, value);
}

bool AddonRegistry::uninstall(const QString &id, QString *error)
{
	const Entry *e = find(id);
	if (!e) {
		if (error) *error = tr("No add-on %1.").arg(id);
		return false;
	}
	if (e->development) {
		if (error) *error = tr("%1 is a developer folder: remove it from the list instead.").arg(id);
		return false;
	}
		// only ever a folder directly inside addonsDir()
	const QFileInfo folder(e->folder);
	if (QDir(folder.absolutePath()).absolutePath() != QDir(addonsDir()).absolutePath()) {
		if (error) *error = tr("%1 is not inside the add-ons folder.").arg(e->folder);
		return false;
	}
	if (!QDir(e->folder).removeRecursively()) {
		if (error) *error = tr("Could not remove %1.").arg(e->folder);
		return false;
	}
	QDir(cacheDir() + QStringLiteral("/python-environments/") + id).removeRecursively();
	QDir(addonsDir() + QStringLiteral("/.previous/") + id).removeRecursively();
	QSettings s;
	s.remove(QStringLiteral("addons/%1").arg(id));
	reload();
	return true;
}
