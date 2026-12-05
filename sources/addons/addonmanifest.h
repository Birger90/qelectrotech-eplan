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
#ifndef ADDONMANIFEST_H
#define ADDONMANIFEST_H

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariant>

/**
	@brief The version of the add-on protocol and API this QElectroTech
	speaks. An add-on names the oldest API it needs ("api": "2.0"); it runs
	when the major number is the same and the minor number is not newer
	than this one. Add-ons written for API 1 (1.0 to 1.2) still run: the
	methods of 1.x this build has are there with their 1.x behaviour
	(AddonApiCompat), a method it does not have is reported as missing.
	See dev_doc/addons/protocol.md and dev_doc/addons/capabilities.md.
*/
namespace AddonApiVersion {
	constexpr int Major = 2;
	constexpr int Minor = 0;	///< 2.0: api.capabilities, extensions, "requires"; see dev_doc/addons/api-snapshot.txt
	constexpr int LegacyMajor = 1;
	constexpr int LegacyMinor = 2;	///< the newest API 1 an add-on can ask for
	constexpr int Protocol = 1;	///< JSON-RPC message set, "protocol" of session.hello
	inline QString text() { return QStringLiteral("%1.%2").arg(Major).arg(Minor); }
		/// whether an add-on asking for @p major.@p minor runs here
	inline bool accepts(int major, int minor)
	{
		if (minor < 0) return false;
		if (major == Major) return minor <= Minor;
		if (major == LegacyMajor) return minor <= LegacyMinor;
		return false;
	}
		/// every version accepted, oldest first: "1.0" ... "2.0"
	inline QStringList accepted()
	{
		QStringList l;
		for (int m = 0; m <= LegacyMinor; ++m) l << QStringLiteral("%1.%2").arg(LegacyMajor).arg(m);
		for (int m = 0; m <= Minor; ++m) l << QStringLiteral("%1.%2").arg(Major).arg(m);
		return l;
	}
}

/**
	@brief A dotted version "1.2.3" (missing parts are 0) that compares by
	number, not by text: 1.10 is newer than 1.9.
*/
struct AddonVersion
{
	QList<int> parts;
	bool valid = false;

	static AddonVersion parse(const QString &text);
	int compare(const AddonVersion &other) const;
	QString toString() const;
	bool operator<(const AddonVersion &o) const { return compare(o) < 0; }
	bool operator==(const AddonVersion &o) const { return compare(o) == 0; }
	/**
		@brief Whether this version meets @p requirement: ">=1.2", ">1",
		"<=2", "<3", "=1.4", "1.4" (same as "=") or several of them
		separated by spaces or commas (">=1.2 <2"). Empty: always.
	*/
	bool satisfies(const QString &requirement, QString *error = nullptr) const;
};

/**
	@brief One command an add-on offers: what QElectroTech shows in menus,
	tool bars, context menus and the shortcut settings, and what it sends
	the add-on when the user triggers it.
*/
struct AddonCommand
{
	QString id;          ///< unique in the add-on: [a-z0-9_.-]
	QString title;
	QString tooltip;
	QString icon;        ///< file in the add-on folder, or builtin:<theme icon>
	QString shortcut;    ///< default, the user can change it
	QString context;     ///< always, project, canvas, selection, element, conductor
};

/**
	@brief Where a command appears: a place QElectroTech names (see
	AddonManifest::menuIds()) and an optional group within it.
*/
struct AddonMenuEntry
{
	QString menu;
	QString command;
	QString group;
};

/**
	@brief A file format an add-on reads (importer) or writes (exporter),
	or, for "cadFormats", a 3D/2D format it turns into a mesh QElectroTech
	can show.
*/
struct AddonFileFormat
{
	QString id;
	QString title;
	QStringList extensions;	///< without the dot, lower case
	QString command;	///< command sent, see dev_doc/addons/protocol.md
};

/**
	@brief A setting of the add-on the user can change in the settings
	dialog; also the type of a field in a declarative dialog.
*/
struct AddonSetting
{
	QString key;
	QString type;		///< string, text, int, double, bool, choice, file, folder, color
	QString label;
	QVariant defaultValue;
	QStringList choices;
	double min = 0, max = 0;
	bool hasRange = false;
};

/**
	@brief The contents of an add-on's qet-addon.json, read and checked.
	Reading never throws and never stops QElectroTech: what is wrong is
	collected in errors(), and an add-on with errors is listed but not run.
	Has no dependency on the rest of QElectroTech, so it is tested on its
	own (tests/qttest/tst_addonmanifest.cpp). The format is documented in
	dev_doc/addons/manifest.md, and as a JSON schema in
	misc/qet-addon-sdk/schema/qet-addon.schema.json.
*/
class AddonManifest
{
	public:
		static AddonManifest fromFile(const QString &path);
		static AddonManifest fromJson(const QByteArray &json, const QString &folder = QString());
		static AddonManifest fromObject(const QJsonObject &object, const QString &folder = QString());

			/// the places in the editor an add-on can put a command
		static QStringList menuIds();
		static QStringList contexts();
		static QStringList permissionIds();
		static QStringList eventIds();
		static QStringList settingTypes();
		static QStringList contributionKinds();
			/// this computer: linux, windows or macos
		static QString currentPlatform();

		bool isValid() const { return m_errors.isEmpty(); }
		QStringList errors() const { return m_errors; }
		QStringList warnings() const { return m_warnings; }

			/// whether this QElectroTech can run it (API, platform)
		bool isCompatible(QString *why = nullptr) const;

		QString id() const { return m_id; }
		QString name(const QString &lang = QString()) const;
		QString description(const QString &lang = QString()) const;
		QString author() const { return m_author; }
		QString license() const { return m_license; }
		QString version() const { return m_version; }
		QString apiRequirement() const { return m_api; }
		QStringList platforms() const { return m_platforms; }
		QString folder() const { return m_folder; }
		QString icon() const { return m_icon; }
		QString translations() const { return m_translations; }

		QString runtimeType() const { return m_runtime_type; }	///< python or executable
		QString entry() const;	///< for this platform, relative to the folder
		QStringList arguments() const { return m_arguments; }
		QString pythonRequirement() const { return m_python; }
		QString requirementsFile() const { return m_requirements; }
		QString mode() const { return m_mode; }			///< action or service

		QList<QPair<QString, QString>> dependencies() const { return m_dependencies; }
		QStringList permissions() const { return m_permissions; }
			/// capability ids it needs to run ("requires"), see
			/// AddonExtensions::capabilityIds()
		QStringList requirements() const { return m_requires; }
			/// the major number of the API it asks for (1 or 2)
		int apiMajor() const;
		QList<AddonCommand> commands() const { return m_commands; }
		AddonCommand command(const QString &id) const;
		QList<AddonMenuEntry> menus() const { return m_menus; }
		QList<AddonMenuEntry> contextMenus() const { return m_context_menus; }
		QList<QPair<QString, QPair<QString, QStringList>>> toolbars() const { return m_toolbars; }
		QList<AddonFileFormat> importers() const { return m_importers; }
		QList<AddonFileFormat> exporters() const { return m_exporters; }
		QList<AddonFileFormat> cadFormats() const { return m_cad_formats; }
			/// the other kinds of contribution, by kind: checks,
			/// generators, simulation, devices, catalogs, docks,
			/// settingsPages, statusItems
		QJsonArray contributions(const QString &kind) const { return m_contributions.value(kind).toArray(); }
		QStringList events() const { return m_events; }
		QList<AddonSetting> settings() const { return m_settings; }
		QJsonObject repository() const { return m_repository; }
		QJsonObject json() const { return m_json; }

			/// a stable digest of what the user agreed to: permissions
			/// and entry point. A change means asking again.
		QByteArray consentDigest() const;

			/// read a setting list as a declarative dialog reads it
		static QList<AddonSetting> parseFields(const QJsonArray &array, const QString &where,
						       QStringList *errors);

	private:
		void read(const QJsonObject &o);
		QString text(const QJsonValue &v, const QString &lang) const;
		void error(const QString &e) { m_errors << e; }

		QJsonObject m_json;
		QString m_folder;
		QStringList m_errors, m_warnings;
		QString m_id, m_author, m_license, m_version, m_api, m_icon, m_translations;
		QJsonValue m_name, m_description;
		QStringList m_platforms;
		QString m_runtime_type, m_python, m_requirements, m_mode;
		QJsonValue m_entry;
		QStringList m_arguments;
		QList<QPair<QString, QString>> m_dependencies;
		QStringList m_permissions, m_events, m_requires;
		QList<AddonCommand> m_commands;
		QList<AddonMenuEntry> m_menus, m_context_menus;
		QList<QPair<QString, QPair<QString, QStringList>>> m_toolbars;
		QList<AddonFileFormat> m_importers, m_exporters, m_cad_formats;
		QJsonObject m_contributions;
		QList<AddonSetting> m_settings;
		QJsonObject m_repository;
};

#endif // ADDONMANIFEST_H
