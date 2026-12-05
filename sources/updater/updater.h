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
#ifndef UPDATER_H
#define UPDATER_H

#include "updatemanifest.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>

class QWidget;

/**
	@brief The program updater: new builds of this QElectroTech from the
	GitHub releases of the repository it was built for
	(dev_doc/updater.md).

	The repository and the build number are fixed when QElectroTech is
	built (CMake QET_UPDATE_REPOSITORY, QET_UPDATE_BUILD): a build updates
	only from where it came from, and a build without a repository has no
	updater at all (available() false, no menu entry, no check).

	@li check: GitHub's latest release, its qet-update.json, the package
	for this computer; newer means a higher build number;
	@li the user sees the build and the changes and decides (install,
	skip this build, later);
	@li download with progress, size and SHA-256 checked;
	@li modified projects: QElectroTech asks to save them, as when it
	quits; cancelled, nothing is installed;
	@li the helper qet-updater (no Qt, run from a copy) waits for
	QElectroTech to end, puts the new version in place, keeps the old
	one, starts the new one with the projects that were open and puts
	the old one back if it fails; the next start says what happened.

	Projects, settings and add-ons are in the user's folders, not in
	the program's, and are not touched.
*/
class Updater : public QObject
{
	Q_OBJECT
	public:
		static Updater &instance();

		static QString repository();
		static int build();
		static bool available();

		static bool checkAtStart();
		static void setCheckAtStart(bool on);

			/// at start: report the last update, then check (quietly)
			/// when that is switched on
		void startup(QWidget *parent);
			/// Help > Check for updates: @p quiet false says also
			/// "up to date" and errors
		void check(QWidget *parent, bool quiet = false);

			/// where downloads, the helper copy and the result go
		static QString workDir();

	signals:
			/// for tests: the check ended (release invalid: none or an error)
		void checked(const UpdateRelease &release, const QString &error);

	private:
		Updater() = default;
		void offer(const UpdateRelease &release, QWidget *parent);
		void download(const UpdateRelease &release, QWidget *parent);
		bool startHelper(const UpdateRelease &release, const QString &package,
				 const QStringList &projects, QString *why);
		void showLastResult(QWidget *parent);
		QUrl apiUrl() const;

		QNetworkAccessManager m_net;
		bool m_busy = false;
};

#endif // UPDATER_H
