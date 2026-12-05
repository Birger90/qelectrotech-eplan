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
#ifndef ADDONINSTALLER_H
#define ADDONINSTALLER_H

#include "addonmanifest.h"

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QUrl>
#include <QString>

class QNetworkAccessManager;

/**
	@brief Installs add-ons from ZIP archives and lists the ones offered by
	repositories.

	An archive is checked before anything is written: every entry name
	must be a relative path without "..", drive letter or backslash, the
	uncompressed total and the count are limited, and it must hold exactly
	one qet-addon.json (at the top or in one top folder) that is valid.
	It is unpacked into a temporary folder next to the add-ons folder and
	moved into place only when complete, so a failed install leaves the
	previous version as it was.

	A repository is any HTTPS (or local file) URL of an index file, as
	documented in dev_doc/addons/repository.md; several can be set, none
	is built in. An archive from a repository is installed only when its
	SHA-256 matches the one in the index.
*/
class AddonInstaller : public QObject
{
	Q_OBJECT
	public:
		struct Offer
		{
			QString id, name, description, version, api, url, sha256, homepage, license, author;
			QStringList platforms;
			qint64 size = 0;
			QString repository;	///< the index it came from
			QList<QPair<QString, QString>> dependencies;
		};

		struct Result
		{
			bool ok = false;
			QString id, version, folder, error;
			bool updated = false;	///< replaced an older version
		};

		explicit AddonInstaller(QObject *parent = nullptr);

			/// Check @p zip and say what it holds, without installing
		static AddonManifest inspect(const QByteArray &zip, QString *error);
			/// Install from archive bytes; @p expected_sha256 empty: no check
		static Result installZip(const QByteArray &zip, const QString &expected_sha256 = QString());
		static Result installFile(const QString &path);
			/// The version an update replaced, kept in <add-ons>/.previous/<id>;
			/// empty when there is none
		static QString previousVersion(const QString &id);
			/// Put the previous version back (and the current one aside,
			/// so a second roll back undoes the first)
		static Result rollback(const QString &id);

			/// read an index document
		static QList<Offer> parseIndex(const QByteArray &json, const QString &url, QString *error);

		static QStringList repositories();
		static QUrl repositoryUrl(const QString &text);
		static void setRepositories(const QStringList &urls);

			/// Fetch all repositories; offersReady() when done
		void refresh();
			/// Download @p offer, check it and install it; installed()
		void install(const Offer &offer);
		QList<Offer> offers() const { return m_offers; }

	signals:
		void offersReady(const QList<AddonInstaller::Offer> &offers, const QStringList &errors);
		void installed(const AddonInstaller::Result &result);

	private:
		QNetworkAccessManager *m_net = nullptr;
		QList<Offer> m_offers;
};

Q_DECLARE_METATYPE(AddonInstaller::Offer)
Q_DECLARE_METATYPE(AddonInstaller::Result)

#endif // ADDONINSTALLER_H
