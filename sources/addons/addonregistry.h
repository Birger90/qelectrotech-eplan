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
#ifndef ADDONREGISTRY_H
#define ADDONREGISTRY_H

#include "addonmanifest.h"

#include <QObject>
#include <QVariant>

/**
	@brief The add-ons QElectroTech knows: the installed ones (one folder
	each under addonsDir()) and, in developer mode, the folders the user
	pointed at. Reads every qet-addon.json; an add-on whose manifest is
	wrong is listed with its errors and never started, and nothing it
	contains can stop QElectroTech from starting.

	Keeps, per add-on, whether it is enabled, what the user agreed to
	(the permissions, by AddonManifest::consentDigest(): a new version
	asking for more is asked again) and the values of its settings.
	Install and uninstall work on folders and ZIP files; see
	AddonInstaller for archives and repositories.
*/
class AddonRegistry : public QObject
{
	Q_OBJECT
	public:
		struct Entry
		{
			AddonManifest manifest;
			QString folder;
			bool development = false;	///< from a developer folder, not installed
			bool enabled = false;
			bool consented = false;		///< permissions agreed for this digest
			QString problem;		///< why it cannot run: errors, API, platform, dependency
			bool runnable() const { return enabled && consented && problem.isEmpty(); }
		};

		static AddonRegistry &instance();

			/// <data folder>/addons
		static QString addonsDir();
			/// <cache folder>/addons: Python environments, meshes
		static QString cacheDir();
			/// <data folder>/addon-data/<id>: the add-on's own files
		static QString dataDirOf(const QString &id);
		static QString logFileOf(const QString &id);

			/// Read all manifests again
		void reload();
		QList<Entry> entries() const { return m_entries; }
		const Entry *find(const QString &id) const;

		void setEnabled(const QString &id, bool enabled);
		void setConsent(const QString &id, bool given);
		bool hasDependencyConsent(const QString &id) const;
		void setDependencyConsent(const QString &id, const QByteArray &digest);
		QByteArray dependencyDigest(const QString &id) const;

			/// A setting of the add-on: the stored value or the
			/// manifest's default
		QVariant setting(const QString &id, const QString &key) const;
		void setSetting(const QString &id, const QString &key, const QVariant &value);
		QVariantMap settings(const QString &id) const;

			/// developer mode: extra folders, each an add-on or a
			/// folder of add-ons; also QET_ADDONS_DEV_PATH
		static bool developerMode();
		static void setDeveloperMode(bool on);
		static QStringList developerFolders();
		static void setDeveloperFolders(const QStringList &folders);

			/// Remove an installed add-on's folder (not a developer one)
		bool uninstall(const QString &id, QString *error);

	signals:
		void changed();
		void settingChanged(const QString &id, const QString &key, const QVariant &value);

	private:
		AddonRegistry() = default;
		void scan(const QString &folder, bool development, QStringList *seen);
		void checkDependencies();
		QList<Entry> m_entries;
};

#endif // ADDONREGISTRY_H
