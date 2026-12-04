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
// of what is installed (enabled, consent, dependencies, settings).
#include "addons/addoninstaller.h"
#include "addons/addonregistry.h"
#include "container/qetzip.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

	// the one QETApp function the registry needs, for this test only
	// (declared here: qetapp.h pulls in the whole application)
class QETApp { public: static QString dataDir(); };
static QTemporaryDir *g_data = nullptr;
QString QETApp::dataDir() { return g_data->path(); }

namespace {
	QByteArray manifest(const QString &id, const QString &version, const QString &extra = QString())
	{
		return QStringLiteral(R"({"manifestVersion": 1, "id": "%1", "name": "T", "author": "A",
			"license": "MIT", "version": "%2", "api": "1.0",
			"runtime": {"type": "python", "entry": "main.py"}, "permissions": ["ui"] %3})")
			.arg(id, version, extra).toUtf8();
	}
	QByteArray zip(const QList<QetZip::Entry> &entries)
	{
		QString e;
		const QByteArray z = QetZip::toBytes(entries, &e);
		return z;
	}
}

class TestAddonInstaller : public QObject
{
	Q_OBJECT
private slots:
	void initTestCase()
	{
		g_data = new QTemporaryDir;
		QCoreApplication::setOrganizationName(QStringLiteral("QETTest"));
		QCoreApplication::setApplicationName(QStringLiteral("tst_addoninstaller"));
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, g_data->path());
		QSettings().clear();
		qputenv("QET_ADDONS_CACHE", (g_data->path() + QStringLiteral("/cache")).toUtf8());
	}
	void cleanupTestCase() { delete g_data; }

	void installAndUpdate()
	{
		AddonInstaller::Result r = AddonInstaller::installZip(zip({
			{QStringLiteral("hello/qet-addon.json"), manifest(QStringLiteral("org.example.hello"), QStringLiteral("1.0"))},
			{QStringLiteral("hello/main.py"), "print(1)\n"},
			{QStringLiteral("hello/lib/util.py"), "x = 1\n"}}));
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(r.id, QStringLiteral("org.example.hello"));
		QVERIFY(QFileInfo::exists(AddonRegistry::addonsDir() + QStringLiteral("/org.example.hello/lib/util.py")));
		QVERIFY(!r.updated);
		const AddonRegistry::Entry *e = AddonRegistry::instance().find(QStringLiteral("org.example.hello"));
		QVERIFY(e);
		QVERIFY(e->problem.isEmpty());
		QVERIFY(!e->enabled);
		QVERIFY(!e->consented);

			// a new version replaces the old one completely
		r = AddonInstaller::installZip(zip({
			{QStringLiteral("qet-addon.json"), manifest(QStringLiteral("org.example.hello"), QStringLiteral("1.1"))},
			{QStringLiteral("main.py"), "print(2)\n"}}));
		QVERIFY2(r.ok, qPrintable(r.error));
		QVERIFY(r.updated);
		QVERIFY(!QFileInfo::exists(AddonRegistry::addonsDir() + QStringLiteral("/org.example.hello/lib/util.py")));
		QCOMPARE(AddonRegistry::instance().find(QStringLiteral("org.example.hello"))->manifest.version(), QStringLiteral("1.1"));
	}

	void consentFollowsPermissions()
	{
		AddonRegistry &reg = AddonRegistry::instance();
		reg.setEnabled(QStringLiteral("org.example.hello"), true);
		reg.setConsent(QStringLiteral("org.example.hello"), true);
		QVERIFY(reg.find(QStringLiteral("org.example.hello"))->runnable());
			// same add-on, more permissions: asked again
		QVERIFY(AddonInstaller::installZip(zip({
			{QStringLiteral("qet-addon.json"), manifest(QStringLiteral("org.example.hello"), QStringLiteral("1.2"),
				QStringLiteral(R"(, "permissions": ["ui", "project.write"])"))},
			{QStringLiteral("main.py"), "\n"}})).ok);
		QVERIFY(reg.find(QStringLiteral("org.example.hello"))->enabled);
		QVERIFY(!reg.find(QStringLiteral("org.example.hello"))->consented);
	}

	void refusesUnsafeArchives_data()
	{
		QTest::addColumn<QByteArray>("archive");
		QTest::addColumn<QString>("expected");
		QTest::newRow("no manifest") << zip({{QStringLiteral("main.py"), "x"}}) << "no qet-addon.json";
		QTest::newRow("two add-ons") << zip({{QStringLiteral("a/qet-addon.json"), manifest(QStringLiteral("org.a.a"), QStringLiteral("1"))},
						      {QStringLiteral("b/qet-addon.json"), manifest(QStringLiteral("org.b.b"), QStringLiteral("1"))}})
					  << "more than one";
		QTest::newRow("bad manifest") << zip({{QStringLiteral("qet-addon.json"), "{}"}}) << "manifest has errors";
		QTest::newRow("not a zip") << QByteArray("hello") << "Not a readable ZIP";
	}
	void refusesUnsafeArchives()
	{
		QFETCH(QByteArray, archive);
		QFETCH(QString, expected);
		const AddonInstaller::Result r = AddonInstaller::installZip(archive);
		QVERIFY(!r.ok);
		QVERIFY2(r.error.contains(expected), qPrintable(r.error));
	}

	void refusesTraversal()
	{
			// written by hand: QetZip::toBytes() would refuse the name itself
		QByteArray good = zip({{QStringLiteral("qet-addon.json"), manifest(QStringLiteral("org.example.evil"), QStringLiteral("1"))},
				       {QStringLiteral("aa/x.py"), "evil"}});
		good.replace("aa/x.py", "../x.py");
		const AddonInstaller::Result r = AddonInstaller::installZip(good);
		QVERIFY(!r.ok);
		QVERIFY2(r.error.contains(QStringLiteral("Refused")) || r.error.contains(QStringLiteral("readable")), qPrintable(r.error));
		QVERIFY(!QFileInfo::exists(AddonRegistry::addonsDir() + QStringLiteral("/../x.py")));
		QVERIFY(!QFileInfo::exists(AddonRegistry::addonsDir() + QStringLiteral("/org.example.evil")));
	}

	void checksum()
	{
		const QByteArray z = zip({{QStringLiteral("qet-addon.json"), manifest(QStringLiteral("org.example.sum"), QStringLiteral("1"))},
					  {QStringLiteral("main.py"), "\n"}});
		const QString sum = QString::fromLatin1(QCryptographicHash::hash(z, QCryptographicHash::Sha256).toHex());
		QVERIFY(!AddonInstaller::installZip(z, QString(64, QLatin1Char('0'))).ok);
		QVERIFY(!QFileInfo::exists(AddonRegistry::addonsDir() + QStringLiteral("/org.example.sum")));
		QVERIFY(AddonInstaller::installZip(z, sum.toUpper()).ok);
	}

	void dependencies()
	{
		AddonRegistry &reg = AddonRegistry::instance();
		QVERIFY(AddonInstaller::installZip(zip({{QStringLiteral("qet-addon.json"), manifest(QStringLiteral("org.example.user"), QStringLiteral("1"),
			QStringLiteral(R"(, "dependencies": [{"id": "org.example.hello", "version": ">=2"}])"))}, {QStringLiteral("main.py"), "\n"}})).ok);
		QVERIFY(reg.find(QStringLiteral("org.example.user"))->problem.contains(QStringLiteral("Needs org.example.hello >=2")));
		QVERIFY(AddonInstaller::installZip(zip({{QStringLiteral("qet-addon.json"), manifest(QStringLiteral("org.example.user"), QStringLiteral("1"),
			QStringLiteral(R"(, "dependencies": [{"id": "org.example.hello", "version": ">=1"}])"))}, {QStringLiteral("main.py"), "\n"}})).ok);
		QVERIFY2(reg.find(QStringLiteral("org.example.user"))->problem.isEmpty(), qPrintable(reg.find(QStringLiteral("org.example.user"))->problem));
		reg.setEnabled(QStringLiteral("org.example.hello"), false);
		QVERIFY(reg.find(QStringLiteral("org.example.user"))->problem.contains(QStringLiteral("switched off")));
	}

	void settingsAndUninstall()
	{
		AddonRegistry &reg = AddonRegistry::instance();
		reg.setSetting(QStringLiteral("org.example.hello"), QStringLiteral("w"), 12.5);
		QCOMPARE(reg.setting(QStringLiteral("org.example.hello"), QStringLiteral("w")).toDouble(), 12.5);
		QString error;
		QVERIFY2(reg.uninstall(QStringLiteral("org.example.hello"), &error), qPrintable(error));
		QVERIFY(!reg.find(QStringLiteral("org.example.hello")));
		QVERIFY(!QFileInfo::exists(AddonRegistry::addonsDir() + QStringLiteral("/org.example.hello")));
		QVERIFY(!reg.setting(QStringLiteral("org.example.hello"), QStringLiteral("w")).isValid());
		QVERIFY(!reg.uninstall(QStringLiteral("org.example.none"), &error));
	}

	void brokenManifestDoesNotStopOthers()
	{
		QDir(AddonRegistry::addonsDir()).mkpath(QStringLiteral("broken"));
		QFile f(AddonRegistry::addonsDir() + QStringLiteral("/broken/qet-addon.json"));
		QVERIFY(f.open(QIODevice::WriteOnly));
		f.write("{ broken");
		f.close();
		AddonRegistry::instance().reload();
		bool broken = false, sum = false;
		for (const AddonRegistry::Entry &e : AddonRegistry::instance().entries()) {
			if (e.folder.endsWith(QLatin1String("/broken"))) broken = !e.problem.isEmpty();
			if (e.manifest.id() == QLatin1String("org.example.sum")) sum = e.problem.isEmpty();
		}
		QVERIFY(broken);
		QVERIFY(sum);
	}

	void index()
	{
		const QByteArray json = R"({"indexVersion": 1, "addons": [
			{"id": "org.example.a", "name": "A", "version": "1.0", "api": "1.0",
			 "url": "a-1.0.zip", "sha256": "0000000000000000000000000000000000000000000000000000000000000000"},
			{"id": "org.example.nosum", "version": "1.0", "url": "b.zip"},
			{"id": "org.example.badver", "version": "x", "url": "c.zip", "sha256": "0000000000000000000000000000000000000000000000000000000000000000"}
		]})";
		QString e;
		const QList<AddonInstaller::Offer> offers = AddonInstaller::parseIndex(json, QStringLiteral("https://example.org/qet/index.json"), &e);
		QCOMPARE(offers.size(), 1);
		QCOMPARE(offers.first().url, QStringLiteral("https://example.org/qet/a-1.0.zip"));
		QVERIFY(AddonInstaller::parseIndex("{}", QStringLiteral("x"), &e).isEmpty());
		QVERIFY(!e.isEmpty());
	}
};

QTEST_GUILESS_MAIN(TestAddonInstaller)
#include "tst_addoninstaller.moc"
