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
// Installing add-ons from ZIP archives and reading repository indexes:
// path checks, checksum, update in place, uninstall, the registry's view
// An add-on installed from a repository the way the manager does it
// (AddonInstaller::refresh(), install()): listed from an index, downloaded,
// checked against its SHA-256, updated from a second index, rolled back,
// and refused with a wrong checksum.
//
// QET_ADDONS_TEST_REPO is the folder of tests/addons/repo as a URL: in CI
// the https address of the commit under test on raw.githubusercontent.com,
// so the download goes over the network; without it the files are read
// from the source tree (file://), the same code without the network.
#include "addons/addoninstaller.h"
#include "addons/addonregistry.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

class QETApp { public: static QString dataDir(); };
static QTemporaryDir *g_data = nullptr;
QString QETApp::dataDir() { return g_data->path(); }

class TestAddonRepository : public QObject
{
	Q_OBJECT
	QString m_base;
	const QString m_id = QStringLiteral("org.qet.itest.repo");

	QList<AddonInstaller::Offer> offers(AddonInstaller &installer, const QString &index, QStringList *errors)
	{
		AddonInstaller::setRepositories({m_base + index});
		QSignalSpy spy(&installer, &AddonInstaller::offersReady);
		installer.refresh();
		if (spy.isEmpty() && !spy.wait(60000)) return {};
		*errors = spy.first().at(1).toStringList();
		return spy.first().at(0).value<QList<AddonInstaller::Offer>>();
	}
	AddonInstaller::Result install(AddonInstaller &installer, const AddonInstaller::Offer &offer)
	{
		QSignalSpy spy(&installer, &AddonInstaller::installed);
		installer.install(offer);
		if (spy.isEmpty() && !spy.wait(60000)) return {};
		return spy.first().at(0).value<AddonInstaller::Result>();
	}

private slots:
	void initTestCase()
	{
		g_data = new QTemporaryDir;
		QCoreApplication::setOrganizationName(QStringLiteral("QETTest"));
		QCoreApplication::setApplicationName(QStringLiteral("tst_addonrepository"));
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, g_data->path());
		QSettings().clear();
		qputenv("QET_ADDONS_CACHE", (g_data->path() + QStringLiteral("/cache")).toUtf8());
		qRegisterMetaType<QList<AddonInstaller::Offer>>();
		qRegisterMetaType<AddonInstaller::Result>();
		m_base = qEnvironmentVariable("QET_ADDONS_TEST_REPO");
		if (m_base.isEmpty())
			m_base = QUrl::fromLocalFile(QStringLiteral(QET_SOURCE_DIR "/tests/addons/repo")).toString();
		if (!m_base.endsWith(QLatin1Char('/'))) m_base += QLatin1Char('/');
		qInfo("repository: %s", qPrintable(m_base));
	}
	void cleanupTestCase() { delete g_data; }

	void installUpdateRollBack()
	{
		AddonInstaller installer;
		QStringList errors;
		QList<AddonInstaller::Offer> list = offers(installer, QStringLiteral("index-1.json"), &errors);
		QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
		QCOMPARE(list.size(), 1);
		QCOMPARE(list.first().id, m_id);
		QCOMPARE(list.first().version, QStringLiteral("1.0.0"));
		AddonInstaller::Result r = install(installer, list.first());
		QVERIFY2(r.ok, qPrintable(r.error));
		QVERIFY(!r.updated);
		QCOMPARE(AddonRegistry::instance().find(m_id)->manifest.version(), QStringLiteral("1.0.0"));

		list = offers(installer, QStringLiteral("index-2.json"), &errors);
		QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
		QCOMPARE(list.first().version, QStringLiteral("1.1.0"));
		r = install(installer, list.first());
		QVERIFY2(r.ok, qPrintable(r.error));
		QVERIFY(r.updated);
		QCOMPARE(AddonRegistry::instance().find(m_id)->manifest.version(), QStringLiteral("1.1.0"));
		QCOMPARE(AddonInstaller::previousVersion(m_id), QStringLiteral("1.0.0"));

		r = AddonInstaller::rollback(m_id);
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(AddonRegistry::instance().find(m_id)->manifest.version(), QStringLiteral("1.0.0"));
	}

	void wrongChecksumRefused()
	{
		AddonInstaller installer;
		QStringList errors;
		const QList<AddonInstaller::Offer> list = offers(installer, QStringLiteral("index-bad.json"), &errors);
		QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
		QCOMPARE(list.size(), 1);
		const AddonInstaller::Result r = install(installer, list.first());
		QVERIFY(!r.ok);
		QVERIFY2(r.error.contains(QStringLiteral("checksum")), qPrintable(r.error));
			// what was installed stays
		QCOMPARE(AddonRegistry::instance().find(m_id)->manifest.version(), QStringLiteral("1.0.0"));
	}

	void uninstall()
	{
		QString error;
		QVERIFY2(AddonRegistry::instance().uninstall(m_id, &error), qPrintable(error));
		QVERIFY(!AddonRegistry::instance().find(m_id));
		QVERIFY(AddonInstaller::previousVersion(m_id).isEmpty());
	}
};

QTEST_GUILESS_MAIN(TestAddonRepository)
#include "tst_addonrepository.moc"
