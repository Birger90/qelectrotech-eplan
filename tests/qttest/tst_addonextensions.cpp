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
// What a build adds to the add-on API (AddonExtensions) and how add-ons
// written for API 1 keep running on API 2 (AddonApiCompat).
#include "addons/addonapi.h"
#include "addons/addonapicompat.h"
#include "addons/addonextensions.h"
#include "addons/addonmanifest.h"

#include <QJsonArray>
#include <QObject>
#include <QTest>

	/// the object of a test extension: what an edition would register
class TestExtensionApi : public QObject
{
	Q_OBJECT
	public:
		explicit TestExtensionApi(QStringList *log) : m_log(log) {}
		Q_INVOKABLE int twice(int value) const { return 2 * value; }
		Q_INVOKABLE QString note(const QString &text)
		{
			if (m_log) *m_log << text;
			return text.toUpper();
		}
		Q_INVOKABLE void secret() {}
	private:
		QStringList *m_log = nullptr;
};

namespace {
	AddonExtensions::Api testApi()
	{
		AddonExtensions::Api a;
		a.name = QStringLiteral("org.example.test");
		a.version = QStringLiteral("1.3");
		a.title = QStringLiteral("Test extension");
		a.meta = &TestExtensionApi::staticMetaObject;
		a.permissions = {{QStringLiteral("twice"), QStringLiteral("project.read")},
				 {QStringLiteral("note"), QStringLiteral("project.write")},
				 {QStringLiteral("secret"), QStringLiteral("blocked")}};
		a.make = [](QETProject *, DiagramView *, QStringList *log, bool) -> QObject * {
			return new TestExtensionApi(log);
		};
		return a;
	}

	AddonExtensions::Rpc testRpc()
	{
		AddonExtensions::Rpc r;
		r.name = QStringLiteral("cad");
		r.version = QStringLiteral("1.0");
		r.title = QStringLiteral("CAD exchange");
		r.prefix = QStringLiteral("cad.");
		r.permission = QStringLiteral("cad");
		r.methods = {QStringLiteral("cad.info")};
		r.handler = [](const QString &addon, const QString &method, const QJsonObject &,
			       int *, QString *) -> QJsonValue {
			return QJsonObject{{QStringLiteral("addon"), addon}, {QStringLiteral("method"), method}};
		};
		return r;
	}

	AddonManifest manifest(const QJsonArray &permissions, const QJsonArray &requires,
			       const QString &api = QStringLiteral("2.0"))
	{
		QJsonObject o{
			{QStringLiteral("manifestVersion"), 1},
			{QStringLiteral("id"), QStringLiteral("org.example.needs")},
			{QStringLiteral("name"), QStringLiteral("Needs")},
			{QStringLiteral("author"), QStringLiteral("A")},
			{QStringLiteral("license"), QStringLiteral("MIT")},
			{QStringLiteral("version"), QStringLiteral("1.0.0")},
			{QStringLiteral("api"), api},
			{QStringLiteral("runtime"), QJsonObject{{QStringLiteral("type"), QStringLiteral("python")},
								{QStringLiteral("entry"), QStringLiteral("main.py")}}},
			{QStringLiteral("permissions"), permissions},
			{QStringLiteral("requires"), requires}};
		return AddonManifest::fromObject(o);
	}
}

class TestAddonExtensions : public QObject
{
	Q_OBJECT
	private slots:
	void cleanup() { AddonExtensions::clear(); }

	void registerApi()
	{
		QString why;
		QVERIFY(AddonExtensions::registerApi(testApi(), &why));
		QVERIFY(!AddonExtensions::registerApi(testApi(), &why));
		QVERIFY(why.contains(QStringLiteral("registered already")));
			// a method of the core cannot be taken over
		AddonExtensions::Api core = testApi();
		core.name = QStringLiteral("org.example.other");
		core.permissions = {{QStringLiteral("addFolio"), QStringLiteral("project.write")}};
		QVERIFY(!AddonExtensions::registerApi(core, &why));
		QVERIFY(why.contains(QStringLiteral("core API")));
			// nor one of another extension
		core.permissions = {{QStringLiteral("twice"), QStringLiteral("project.read")}};
		QVERIFY(!AddonExtensions::registerApi(core, &why));

		QVERIFY(AddonExtensions::apiFor(QStringLiteral("twice")));
		QVERIFY(!AddonExtensions::apiFor(QStringLiteral("secret")));	// blocked
		QVERIFY(!AddonExtensions::apiFor(QStringLiteral("addFolio")));	// core
	}

	void callExtension()
	{
		QVERIFY(AddonExtensions::registerApi(testApi()));
		const AddonExtensions::Api *x = AddonExtensions::apiFor(QStringLiteral("note"));
		QVERIFY(x);
		QStringList log;
		std::unique_ptr<QObject> o(x->make(nullptr, nullptr, &log, false));
		QJsonValue r;
		QString why;
		QCOMPARE(AddonApi::call(o.get(), QStringLiteral("twice"), QJsonArray{21},
					{QStringLiteral("project.read")}, &r, &why, &x->permissions),
			 AddonApi::CallError::None);
		QCOMPARE(r.toInt(), 42);
			// the permission of the extension's table counts
		QCOMPARE(AddonApi::call(o.get(), QStringLiteral("note"), QJsonArray{QStringLiteral("a")},
					{QStringLiteral("project.read")}, &r, &why, &x->permissions),
			 AddonApi::CallError::NoPermission);
		QCOMPARE(AddonApi::call(o.get(), QStringLiteral("note"), QJsonArray{QStringLiteral("a")},
					{QStringLiteral("project.write")}, &r, &why, &x->permissions),
			 AddonApi::CallError::None);
		QCOMPARE(r.toString(), QStringLiteral("A"));
		QCOMPARE(log, QStringList{QStringLiteral("a")});
		QCOMPARE(AddonApi::call(o.get(), QStringLiteral("secret"), QJsonArray(),
					{QStringLiteral("project.write")}, &r, &why, &x->permissions),
			 AddonApi::CallError::UnknownMethod);
			// the core table does not know the extension's methods
		QCOMPARE(AddonApi::call(o.get(), QStringLiteral("twice"), QJsonArray{1},
					{QStringLiteral("project.read")}, &r, &why),
			 AddonApi::CallError::UnknownMethod);
		const QList<AddonApi::Method> m = AddonApi::methods(x->meta, x->permissions);
		QCOMPARE(m.size(), 3);
	}

	void registerRpc()
	{
		QString why;
		AddonExtensions::Rpc bad = testRpc();
		bad.prefix = QStringLiteral("api.");
		QVERIFY(!AddonExtensions::registerRpc(bad, &why));
		QVERIFY(why.contains(QStringLiteral("protocol")));
		bad.prefix = QStringLiteral("cad");
		QVERIFY(!AddonExtensions::registerRpc(bad));
		QVERIFY(AddonExtensions::registerRpc(testRpc()));
		AddonExtensions::Rpc same = testRpc();
		same.name = QStringLiteral("cad2");
		same.prefix = QStringLiteral("cad.x.");
		QVERIFY(!AddonExtensions::registerRpc(same));
		const AddonExtensions::Rpc *r = AddonExtensions::rpcFor(QStringLiteral("cad.info"));
		QVERIFY(r);
		int code = 0;
		QString message;
		const QJsonObject o = r->handler(QStringLiteral("a.b"), QStringLiteral("cad.info"), QJsonObject(),
						 &code, &message).toObject();
		QCOMPARE(o.value(QStringLiteral("addon")).toString(), QStringLiteral("a.b"));
		QVERIFY(!AddonExtensions::rpcFor(QStringLiteral("cadx.info")));
	}

	void capabilities()
	{
		QStringList ids = AddonExtensions::capabilityIds();
		QVERIFY(ids.contains(QStringLiteral("api:addFolio")));
		QVERIFY(ids.contains(QStringLiteral("api-version:1.0")));
		QVERIFY(ids.contains(QStringLiteral("api-version:1.2")));
		QVERIFY(ids.contains(QStringLiteral("api-version:2.0")));
		QVERIFY(ids.contains(QStringLiteral("message:api.capabilities")));
		QVERIFY(ids.contains(QStringLiteral("permission:project.write")));
		QVERIFY(!ids.contains(QStringLiteral("cad")));
		QVERIFY(!ids.contains(QStringLiteral("api:twice")));

		QVERIFY(AddonExtensions::registerApi(testApi()));
		QVERIFY(AddonExtensions::registerRpc(testRpc()));
		QVERIFY(AddonExtensions::registerPermission({QStringLiteral("cad"), QStringLiteral("CAD files")}));
		QVERIFY(!AddonExtensions::registerPermission({QStringLiteral("ui"), QString()}));
		ids = AddonExtensions::capabilityIds();
		QVERIFY(ids.contains(QStringLiteral("api:twice")));
		QVERIFY(!ids.contains(QStringLiteral("api:secret")));
		QVERIFY(ids.contains(QStringLiteral("org.example.test@1.3")));
		QVERIFY(ids.contains(QStringLiteral("cad")));
		QVERIFY(ids.contains(QStringLiteral("message:cad.info")));
		QVERIFY(ids.contains(QStringLiteral("permission:cad")));

		const QJsonObject c = AddonExtensions::capabilities();
		QCOMPARE(c.value(QStringLiteral("api")).toString(), AddonApiVersion::text());
		QVERIFY(c.value(QStringLiteral("methods")).toArray().contains(QStringLiteral("addFolio")));
		QVERIFY(!c.value(QStringLiteral("methods")).toArray().contains(QStringLiteral("twice")));
		const QJsonObject x = c.value(QStringLiteral("extensions")).toObject();
		QCOMPARE(x.value(QStringLiteral("org.example.test")).toObject().value(QStringLiteral("methods")).toArray(),
			 (QJsonArray{QStringLiteral("note"), QStringLiteral("twice")}));
		QCOMPARE(x.value(QStringLiteral("cad")).toObject().value(QStringLiteral("kind")).toString(),
			 QStringLiteral("messages"));
	}

	void missingBeforeStart()
	{
		const AddonManifest m = manifest(
			QJsonArray{QStringLiteral("project.read"), QStringLiteral("cad")},
			QJsonArray{QStringLiteral("cad@1.0"), QStringLiteral("api:addFolio"),
				   QStringLiteral("api:noSuchMethod"), QStringLiteral("org.example.test@1.2")});
		QVERIFY2(m.isValid(), qPrintable(m.errors().join('\n')));
		QStringList need = AddonExtensions::missing(m);
		QCOMPARE(need.size(), 4);	// permission cad, cad, noSuchMethod, test
		QVERIFY(need.join('\n').contains(QStringLiteral("\"cad\"")));
		QVERIFY(need.join('\n').contains(QStringLiteral("noSuchMethod")));

		QVERIFY(AddonExtensions::registerRpc(testRpc()));
		QVERIFY(AddonExtensions::registerPermission({QStringLiteral("cad"), QString()}));
		QVERIFY(AddonExtensions::registerApi(testApi()));
		need = AddonExtensions::missing(m);
		QCOMPARE(need, QStringList{QStringLiteral("the API method \"noSuchMethod\"")});

			// a newer version of the same major is enough, an older or
			// another major is not
		QVERIFY(AddonExtensions::missing(manifest(QJsonArray(), QJsonArray{QStringLiteral("org.example.test@1.3")})).isEmpty());
		QCOMPARE(AddonExtensions::missing(manifest(QJsonArray(), QJsonArray{QStringLiteral("org.example.test@1.4")})).size(), 1);
		QCOMPARE(AddonExtensions::missing(manifest(QJsonArray(), QJsonArray{QStringLiteral("org.example.test@2.0")})).size(), 1);
	}

	void api1Compatibility()
	{
		QVERIFY(AddonApiCompat::inApi1(QStringLiteral("addCable")));
		QVERIFY(AddonApiCompat::inApi1(QStringLiteral("revisions")));	// gone in API 2
		QVERIFY(!AddonApiCompat::inApi1(QStringLiteral("noSuchMethod")));
		QVERIFY(AddonApiCompat::missingMessage(QStringLiteral("revisions")).contains(QStringLiteral("api:revisions")));

		QJsonArray args{0};
		QString note, why;
			// addPanelGrid(folio): rows 0 = as many as fit, not in API 2
		QVERIFY(!AddonApiCompat::adaptArguments(QStringLiteral("addPanelGrid"), &args, &note, &why));
		QVERIFY(why.contains(QStringLiteral("rows")));
		args = QJsonArray{0, 3};
		QVERIFY(AddonApiCompat::adaptArguments(QStringLiteral("addPanelGrid"), &args, &note, &why));
		QCOMPARE(args, (QJsonArray{0, 3, 60.0}));	// the duct width of API 1
		args = QJsonArray{0, 3, 50.0};
		QVERIFY(AddonApiCompat::adaptArguments(QStringLiteral("addPanelGrid"), &args, &note, &why));
		QCOMPARE(args, (QJsonArray{0, 3, 50.0}));

		args = QJsonArray{0, QStringLiteral("/tmp/x.glb")};
		QVERIFY(AddonApiCompat::adaptArguments(QStringLiteral("exportPanel3D"), &args, &note, &why));
		QCOMPARE(args.size(), 2);
		QVERIFY(note.contains(QStringLiteral("enclosure")));
		QCOMPARE(AddonApiCompat::adaptResult(QStringLiteral("exportPanel3D"), true, note).toString(), note);
		QVERIFY(AddonApiCompat::adaptResult(QStringLiteral("exportPanel3D"), false, note).toString()
			.startsWith(QStringLiteral("ERROR:")));
		note.clear();
		args = QJsonArray{0, QStringLiteral("/tmp/x.glb"), false, 0};
		QVERIFY(AddonApiCompat::adaptArguments(QStringLiteral("exportPanel3D"), &args, &note, &why));
		QVERIFY(note.isEmpty());
		QCOMPARE(AddonApiCompat::adaptResult(QStringLiteral("exportPanel3D"), true, note).toString(), QString());

		QCOMPARE(AddonApiCompat::adaptResult(QStringLiteral("placePanelDevices"), 3, QString()).toString(),
			 QStringLiteral("3 devices placed"));
		QCOMPARE(AddonApiCompat::adaptResult(QStringLiteral("addFolio"), true, QString()), QJsonValue(true));

			// an edition keeping the API 1 form under another name
		QVERIFY(AddonApiCompat::replacement(QStringLiteral("exportPanel3D")).isEmpty());
		AddonApiCompat::setReplacement(QStringLiteral("exportPanel3D"), QStringLiteral("exportPanel3DReport"));
		QCOMPARE(AddonApiCompat::replacement(QStringLiteral("exportPanel3D")), QStringLiteral("exportPanel3DReport"));
		AddonApiCompat::setReplacement(QStringLiteral("exportPanel3D"), QString());
		QVERIFY(AddonApiCompat::replacement(QStringLiteral("exportPanel3D")).isEmpty());
	}
};

QTEST_GUILESS_MAIN(TestAddonExtensions)
#include "tst_addonextensions.moc"
