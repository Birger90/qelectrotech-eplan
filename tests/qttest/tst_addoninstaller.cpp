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
#include "addons/addonextensions.h"
#include "addons/addonregistry.h"
#include "container/qetzip.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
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

	void repositoryAddresses()
	{
			// Settings > Add-ons: "https://… or a local file"
		QCOMPARE(AddonInstaller::repositoryUrl(QStringLiteral("https://example.org/i.json")),
			 QUrl(QStringLiteral("https://example.org/i.json")));
		QCOMPARE(AddonInstaller::repositoryUrl(QStringLiteral("file:///srv/i.json")).toLocalFile(),
			 QStringLiteral("/srv/i.json"));
		QCOMPARE(AddonInstaller::repositoryUrl(QStringLiteral(" /srv/repo/index.json ")).toLocalFile(),
			 QStringLiteral("/srv/repo/index.json"));
		QVERIFY(AddonInstaller::repositoryUrl(QStringLiteral("C:\\repo\\index.json")).isLocalFile());
		QVERIFY(AddonInstaller::repositoryUrl(QStringLiteral("C:/repo/index.json")).isLocalFile());
		QCOMPARE(AddonInstaller::repositoryUrl(QStringLiteral("http://example.org/i.json")).scheme(),
			 QStringLiteral("http"));   // refused later: not https
	}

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

	void rollbackAndCompatibility()
	{
		const QString id = QStringLiteral("org.example.roll");
		const QString folder = AddonRegistry::addonsDir() + QLatin1Char('/') + id;
		const auto version = [](const QString &v, const QByteArray &code, const QString &api = QStringLiteral("1.0")) {
			QByteArray m = manifest(QStringLiteral("org.example.roll"), v);
			m.replace("\"api\": \"1.0\"", "\"api\": \"" + api.toUtf8() + "\"");
			return zip({{QStringLiteral("qet-addon.json"), m}, {QStringLiteral("main.py"), code}});
		};
		const auto code = [&folder]() {
			QFile f(folder + QStringLiteral("/main.py"));
			return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
		};
		QVERIFY(AddonInstaller::installZip(version(QStringLiteral("1.0"), "v1\n")).ok);
		QVERIFY(AddonInstaller::previousVersion(id).isEmpty());
		QVERIFY(!AddonInstaller::rollback(id).ok);
		QVERIFY(AddonInstaller::installZip(version(QStringLiteral("2.0"), "v2\n")).ok);
		QCOMPARE(AddonInstaller::previousVersion(id), QStringLiteral("1.0"));
			// back to 1.0, and once more forward to 2.0
		AddonInstaller::Result r = AddonInstaller::rollback(id);
		QVERIFY2(r.ok, qPrintable(r.error));
		QCOMPARE(r.version, QStringLiteral("1.0"));
		QCOMPARE(code(), QByteArray("v1\n"));
		QCOMPARE(AddonRegistry::instance().find(id)->manifest.version(), QStringLiteral("1.0"));
		QCOMPARE(AddonInstaller::previousVersion(id), QStringLiteral("2.0"));
		QVERIFY(AddonInstaller::rollback(id).ok);
		QCOMPARE(code(), QByteArray("v2\n"));
			// an API this QElectroTech does not have: refused, nothing changed
		r = AddonInstaller::installZip(version(QStringLiteral("3.0"), "v3\n", QStringLiteral("9.0")));
		QVERIFY(!r.ok);
		QVERIFY2(r.error.contains(QStringLiteral("9.0")), qPrintable(r.error));
		QCOMPARE(code(), QByteArray("v2\n"));
		QCOMPARE(AddonInstaller::previousVersion(id), QStringLiteral("1.0"));
			// the installer's own folders are never read as add-ons (on
			// Windows a dot does not make a folder hidden)
		const QString leftover = AddonRegistry::addonsDir() + QStringLiteral("/.installing-left");
		QVERIFY(QDir().mkpath(leftover));
		QFile m(leftover + QStringLiteral("/qet-addon.json"));
		QVERIFY(m.open(QIODevice::WriteOnly));
		m.write(manifest(QStringLiteral("org.example.leftover"), QStringLiteral("1.0")));
		m.close();
		AddonRegistry::instance().reload();
		QVERIFY(!AddonRegistry::instance().find(QStringLiteral("org.example.leftover")));
		QDir(leftover).removeRecursively();
			// uninstall takes the kept version with it
		QString error;
		QVERIFY2(AddonRegistry::instance().uninstall(id, &error), qPrintable(error));
		QVERIFY(AddonInstaller::previousVersion(id).isEmpty());
		QVERIFY(!QFileInfo::exists(AddonRegistry::addonsDir() + QStringLiteral("/.previous/") + id));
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

	void missingCapabilitiesBeforeStart()
	{
			// what an add-on needs and this build lacks is said before
			// it is started, and it is not runnable; an extension
			// registered at start (AddonExtensions) makes it runnable
		AddonRegistry &reg = AddonRegistry::instance();
		QVERIFY(AddonInstaller::installZip(zip({{QStringLiteral("qet-addon.json"), manifest(QStringLiteral("org.example.needs"), QStringLiteral("1"),
			QStringLiteral(R"(, "api": "2.0", "requires": ["api:folioCount", "org.example.ext@1.0"])"))}, {QStringLiteral("main.py"), "\n"}})).ok);
		const QString problem = reg.find(QStringLiteral("org.example.needs"))->problem;
		QVERIFY2(problem.contains(QStringLiteral("org.example.ext")), qPrintable(problem));
		QVERIFY(!problem.contains(QStringLiteral("folioCount")));
		QVERIFY(!reg.find(QStringLiteral("org.example.needs"))->runnable());

		AddonExtensions::Rpc ext;
		ext.name = QStringLiteral("org.example.ext");
		ext.version = QStringLiteral("1.1");
		ext.prefix = QStringLiteral("ext.");
		ext.handler = [](const QString &, const QString &, const QJsonObject &, int *, QString *) { return QJsonValue(true); };
		QVERIFY(AddonExtensions::registerRpc(ext));
		reg.reload();
		QVERIFY2(reg.find(QStringLiteral("org.example.needs"))->problem.isEmpty(),
			 qPrintable(reg.find(QStringLiteral("org.example.needs"))->problem));
		AddonExtensions::clear();
		QString error;
		QVERIFY2(reg.uninstall(QStringLiteral("org.example.needs"), &error), qPrintable(error));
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
