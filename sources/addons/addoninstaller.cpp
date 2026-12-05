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
#include "addoninstaller.h"

#include "../container/qetzip.h"
#include "addonregistry.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSettings>
#include <QUrl>
#include <QUuid>

namespace {
	constexpr qint64 MaxArchive = 512LL * 1024 * 1024;	///< bytes, packed or unpacked
	constexpr int MaxEntries = 20000;

	bool safeName(const QString &name)
	{
		if (name.isEmpty() || name.startsWith(QLatin1Char('/'))) return false;
		if (name.contains(QLatin1Char('\\')) || name.contains(QLatin1Char(':'))) return false;
		for (const QString &p : name.split(QLatin1Char('/')))
			if (p == QLatin1String("..") || p == QLatin1String(".")) return false;
		return true;
	}

	/// the archive's entries, checked; @p prefix: the top folder, or empty
	bool readArchive(const QByteArray &zip, QList<QetZip::Entry> *entries, QString *prefix,
			 AddonManifest *manifest, QString *error)
	{
		if (zip.size() > MaxArchive) { *error = QObject::tr("The archive is larger than 512 MB."); return false; }
		QString zerr;
		QStringList skipped;
		if (!QetZip::fromBytes(zip, entries, &zerr, &skipped)) {
			*error = QObject::tr("Not a readable ZIP archive: %1").arg(zerr);
			return false;
		}
			// QetZip leaves out names it will not write; an add-on with
			// such a name is refused as a whole
		if (!skipped.isEmpty()) {
			*error = QObject::tr("Refused: the archive names a file outside its folder (%1).").arg(skipped.first());
			return false;
		}
		if (entries->size() > MaxEntries) { *error = QObject::tr("The archive has too many files."); return false; }
		qint64 total = 0;
		QStringList manifests;
		for (const QetZip::Entry &e : *entries) {
			if (!safeName(e.name)) {
				*error = QObject::tr("Refused: the archive names a file outside its folder (%1).").arg(e.name);
				return false;
			}
			total += e.data.size();
			if (e.name == QLatin1String("qet-addon.json")
			    || (e.name.count(QLatin1Char('/')) == 1 && e.name.endsWith(QLatin1String("/qet-addon.json"))))
				manifests << e.name;
		}
		if (total > MaxArchive) { *error = QObject::tr("The archive unpacks to more than 512 MB."); return false; }
		if (manifests.size() != 1) {
			*error = manifests.isEmpty() ? QObject::tr("The archive holds no qet-addon.json.")
						     : QObject::tr("The archive holds more than one add-on.");
			return false;
		}
		*prefix = manifests.first().left(manifests.first().size() - int(qstrlen("qet-addon.json")));
		for (const QetZip::Entry &e : *entries) {
			if (e.name == manifests.first()) {
				*manifest = AddonManifest::fromJson(e.data);
				break;
			}
		}
		if (!manifest->isValid()) {
			*error = QObject::tr("The manifest has errors:\n%1").arg(manifest->errors().join(QLatin1Char('\n')));
			return false;
		}
		return true;
	}
}

AddonInstaller::AddonInstaller(QObject *parent) :
	QObject(parent)
{}

AddonManifest AddonInstaller::inspect(const QByteArray &zip, QString *error)
{
	QList<QetZip::Entry> entries;
	QString prefix;
	AddonManifest m;
	readArchive(zip, &entries, &prefix, &m, error);
	return m;
}

QString AddonInstaller::previousVersion(const QString &id)
{
	QFile f(AddonRegistry::addonsDir() + QStringLiteral("/.previous/") + id + QStringLiteral("/qet-addon.json"));
	if (!f.open(QIODevice::ReadOnly)) return QString();
	const AddonManifest m = AddonManifest::fromJson(f.readAll());
	return m.id() == id ? m.version() : QString();
}

AddonInstaller::Result AddonInstaller::rollback(const QString &id)
{
	Result r;
	r.id = id;
	const QString base = AddonRegistry::addonsDir();
	const QString previous = base + QStringLiteral("/.previous/") + id;
	const QString target = base + QLatin1Char('/') + id;
	r.version = previousVersion(id);
	if (r.version.isEmpty()) {
		r.error = tr("There is no previous version of %1.").arg(id);
		return r;
	}
	const QString aside = base + QStringLiteral("/.old-") + QUuid::createUuid().toString(QUuid::Id128);
	const bool had = QFileInfo::exists(target);
	if (had && !QDir().rename(target, aside)) {
		r.error = tr("Could not replace %1.").arg(target);
		return r;
	}
	if (!QDir().rename(previous, target)) {
		if (had) QDir().rename(aside, target);
		r.error = tr("Could not move the previous version into %1.").arg(target);
		return r;
	}
	if (had && !QDir().rename(aside, previous)) QDir(aside).removeRecursively();
		// its packages may differ: AddonPython::environmentReady() compares
		// the requirements, the environment is made again when needed
	r.ok = true;
	r.updated = true;
	r.folder = target;
	AddonRegistry::instance().reload();
	return r;
}

AddonInstaller::Result AddonInstaller::installZip(const QByteArray &zip, const QString &expected_sha256)
{
	Result r;
	if (!expected_sha256.isEmpty()) {
		const QString got = QString::fromLatin1(QCryptographicHash::hash(zip, QCryptographicHash::Sha256).toHex());
		if (got.compare(expected_sha256.trimmed(), Qt::CaseInsensitive) != 0) {
			r.error = tr("The download does not match its checksum: refused.");
			return r;
		}
	}
	QList<QetZip::Entry> entries;
	QString prefix;
	AddonManifest manifest;
	if (!readArchive(zip, &entries, &prefix, &manifest, &r.error)) return r;
	r.id = manifest.id();
	r.version = manifest.version();
	{
		QString why;
		if (!manifest.isCompatible(&why)) {
			r.error = tr("%1 %2 cannot run in this QElectroTech: %3.").arg(r.id, r.version, why);
			return r;
		}
	}

	const QString base = AddonRegistry::addonsDir();
	QDir().mkpath(base);
	const QString temp = base + QStringLiteral("/.installing-") + QUuid::createUuid().toString(QUuid::Id128);
	const QString target = base + QLatin1Char('/') + r.id;
	auto fail = [&](const QString &e) {
		QDir(temp).removeRecursively();
		r.error = e;
		return r;
	};
	for (const QetZip::Entry &e : entries) {
		if (!prefix.isEmpty() && !e.name.startsWith(prefix)) continue;
		const QString rel = e.name.mid(prefix.size());
		if (rel.isEmpty() || rel.endsWith(QLatin1Char('/'))) continue;
		const QString path = temp + QLatin1Char('/') + rel;
			// once more, against the real path, after joining
		if (!QDir::cleanPath(path).startsWith(QDir::cleanPath(temp) + QLatin1Char('/')))
			return fail(tr("Refused: %1 leaves the add-on folder.").arg(e.name));
		QDir().mkpath(QFileInfo(path).absolutePath());
		QSaveFile f(path);
		if (!f.open(QIODevice::WriteOnly) || f.write(e.data) != e.data.size() || !f.commit())
			return fail(tr("Could not write %1.").arg(path));
	}
	const bool had = QFileInfo::exists(target);
	const QString old = base + QStringLiteral("/.old-") + QUuid::createUuid().toString(QUuid::Id128);
	if (had && !QDir().rename(target, old)) return fail(tr("Could not replace %1.").arg(target));
	if (!QDir().rename(temp, target)) {
		if (had) QDir().rename(old, target);
		return fail(tr("Could not move the add-on into %1.").arg(target));
	}
		// the version replaced stays as the one to roll back to
	if (had) {
		const QString previous = base + QStringLiteral("/.previous/") + r.id;
		QDir(previous).removeRecursively();
		QDir().mkpath(base + QStringLiteral("/.previous"));
		if (!QDir().rename(old, previous)) QDir(old).removeRecursively();
	}
	r.ok = true;
	r.updated = had;
	r.folder = target;
	AddonRegistry::instance().reload();
	return r;
}

AddonInstaller::Result AddonInstaller::installFile(const QString &path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) {
		Result r;
		r.error = tr("Cannot read %1.").arg(path);
		return r;
	}
	if (f.size() > MaxArchive) {
		Result r;
		r.error = tr("The archive is larger than 512 MB.");
		return r;
	}
	return installZip(f.readAll());
}

QList<AddonInstaller::Offer> AddonInstaller::parseIndex(const QByteArray &json, const QString &url, QString *error)
{
	QList<Offer> offers;
	QJsonParseError pe;
	const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
	if (!doc.isObject() || doc.object().value(QStringLiteral("indexVersion")).toInt() != 1) {
		if (error) *error = tr("%1 is not an add-on index (indexVersion 1).").arg(url);
		return offers;
	}
	const QJsonArray list = doc.object().value(QStringLiteral("addons")).toArray();
	for (const QJsonValue &v : list) {
		const QJsonObject o = v.toObject();
		Offer offer;
		offer.id = o.value(QStringLiteral("id")).toString();
		offer.name = o.value(QStringLiteral("name")).toString(offer.id);
		offer.description = o.value(QStringLiteral("description")).toString();
		offer.version = o.value(QStringLiteral("version")).toString();
		offer.api = o.value(QStringLiteral("api")).toString();
		offer.url = o.value(QStringLiteral("url")).toString();
		offer.sha256 = o.value(QStringLiteral("sha256")).toString();
		offer.homepage = o.value(QStringLiteral("homepage")).toString();
		offer.license = o.value(QStringLiteral("license")).toString();
		offer.author = o.value(QStringLiteral("author")).toString();
		offer.size = qint64(o.value(QStringLiteral("size")).toDouble());
		for (const QJsonValue &p : o.value(QStringLiteral("platforms")).toArray()) offer.platforms << p.toString();
		for (const QJsonValue &d : o.value(QStringLiteral("dependencies")).toArray())
			offer.dependencies << qMakePair(d.toObject().value(QStringLiteral("id")).toString(),
							d.toObject().value(QStringLiteral("version")).toString());
		offer.repository = url;
			// an entry without a checksum is never offered
		if (offer.id.isEmpty() || offer.url.isEmpty() || offer.sha256.size() != 64
		    || !AddonVersion::parse(offer.version).valid)
			continue;
			// relative to the index
		offer.url = QUrl(url).resolved(QUrl(offer.url)).toString();
		offers << offer;
	}
	return offers;
}

QStringList AddonInstaller::repositories()
{
	return QSettings().value(QStringLiteral("addons/repositories")).toStringList();
}

void AddonInstaller::setRepositories(const QStringList &urls)
{
	QSettings().setValue(QStringLiteral("addons/repositories"), urls);
}

/**
	@brief AddonInstaller::repositoryUrl
	@return the address of an index as set in Settings > Add-ons: an
	https:// address, a file:// address, or a plain path (/home/…,
	C:\… or C:/…), which becomes a file:// address
*/
QUrl AddonInstaller::repositoryUrl(const QString &text)
{
	const QString t = text.trimmed();
	const QUrl url(t);
		// "C:/…" reads as the scheme "c"
	if (url.scheme().isEmpty() || (url.scheme().size() == 1 && t.size() > 2
				       && (t.at(2) == QLatin1Char('/') || t.at(2) == QLatin1Char('\\'))))
		return QUrl::fromLocalFile(QDir::fromNativeSeparators(t));
	return url;
}

void AddonInstaller::refresh()
{
	m_offers.clear();
	const QStringList urls = repositories();
	if (urls.isEmpty()) {
		emit offersReady(m_offers, {});
		return;
	}
	if (!m_net) m_net = new QNetworkAccessManager(this);
	auto *pending = new int(int(urls.size()));
	auto *errors = new QStringList;
	for (const QString &text : urls) {
		const QUrl url = repositoryUrl(text);
		const QString u = url.toString();
		auto finish = [this, pending, errors]() {
			if (--*pending == 0) {
				emit offersReady(m_offers, *errors);
				delete pending;
				delete errors;
			}
		};
		if (url.isLocalFile()) {
			QFile f(url.toLocalFile());
			QString e;
			if (f.open(QIODevice::ReadOnly)) m_offers << parseIndex(f.readAll(), u, &e);
			else e = tr("Cannot read %1.").arg(u);
			if (!e.isEmpty()) *errors << e;
			finish();
			continue;
		}
		if (url.scheme() != QLatin1String("https")) {
			*errors << tr("%1: only https:// and local files are used.").arg(u);
			finish();
			continue;
		}
		QNetworkReply *reply = m_net->get(QNetworkRequest(url));
		connect(reply, &QNetworkReply::finished, this, [this, reply, u, errors, finish]() {
			reply->deleteLater();
			QString e;
			if (reply->error() != QNetworkReply::NoError) e = QStringLiteral("%1: %2").arg(u, reply->errorString());
			else m_offers << parseIndex(reply->readAll(), u, &e);
			if (!e.isEmpty()) *errors << e;
			finish();
		});
	}
}

void AddonInstaller::install(const Offer &offer)
{
	const QUrl url(offer.url);
	if (url.isLocalFile()) {
		QFile f(url.toLocalFile());
		Result r;
		if (!f.open(QIODevice::ReadOnly)) r.error = tr("Cannot read %1.").arg(offer.url);
		else r = installZip(f.readAll(), offer.sha256);
		emit installed(r);
		return;
	}
	if (url.scheme() != QLatin1String("https")) {
		Result r;
		r.error = tr("%1: only https:// and local files are used.").arg(offer.url);
		emit installed(r);
		return;
	}
	if (!m_net) m_net = new QNetworkAccessManager(this);
	QNetworkReply *reply = m_net->get(QNetworkRequest(url));
	reply->setReadBufferSize(0);
	connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
		if (received > MaxArchive) reply->abort();
	});
	connect(reply, &QNetworkReply::finished, this, [this, reply, offer]() {
		reply->deleteLater();
		Result r;
		if (reply->error() != QNetworkReply::NoError) r.error = reply->errorString();
		else r = installZip(reply->readAll(), offer.sha256);
		emit installed(r);
	});
}
