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
// AddonApi::call: calling invokable methods by name with JSON arguments,
// type checks, overloads, default arguments, permissions. Uses a stand-in
// object whose method names are in the generated permission table, so
// addonapi.cpp and addonapitable.cpp are tested without the rest of QET.
#include "addons/addonapi.h"

#include <QTest>

class Target : public QObject
{
	Q_OBJECT
	public:
		QStringList log;
			// names taken from the table: their permissions are real
		Q_INVOKABLE int folioCount() const { return 7; }
		Q_INVOKABLE QString folioTitle(int index) const { return QStringLiteral("F%1").arg(index); }
		Q_INVOKABLE bool setElementLabel(int folio, const QString &uuid, const QString &label)
		{ log << QStringLiteral("%1 %2 %3").arg(folio).arg(uuid, label); return true; }
		Q_INVOKABLE QStringList tables() const { return {QStringLiteral("all")}; }
		Q_INVOKABLE QStringList tables(int folio) const { return {QStringLiteral("f%1").arg(folio)}; }
		Q_INVOKABLE bool exportPdf(const QString &output, bool showTerminals = false)
		{ log << output + (showTerminals ? QStringLiteral("+t") : QString()); return true; }
		Q_INVOKABLE int addPolygon(int folio, const QVariantList &points, bool closed)
		{ Q_UNUSED(folio) Q_UNUSED(closed) return int(points.size()); }
		Q_INVOKABLE QVariantMap elementGeometry(int, const QString &) const
		{ return {{QStringLiteral("x"), 1.5}}; }
		Q_INVOKABLE void log2(const QString &) {}
		Q_INVOKABLE bool fetchPart(const QString &, const QString &, const QString &) { return true; }
};

class TestAddonApi : public QObject
{
	Q_OBJECT
	const QStringList all{QStringLiteral("project.read"), QStringLiteral("project.write"),
			      QStringLiteral("files.write"), QStringLiteral("network"), QStringLiteral("ui")};

private slots:
	void callsByName()
	{
		Target t;
		QJsonValue r;
		QString m;
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("folioCount"), {}, all, &r, &m)), int(AddonApi::CallError::None));
		QCOMPARE(r.toInt(), 7);
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("folioTitle"), {3}, all, &r, &m)), int(AddonApi::CallError::None));
		QCOMPARE(r.toString(), QStringLiteral("F3"));
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("setElementLabel"), {0, QStringLiteral("{u}"), QStringLiteral("-K1")}, all, &r, &m)),
			 int(AddonApi::CallError::None));
		QCOMPARE(t.log.last(), QStringLiteral("0 {u} -K1"));
		QCOMPARE(r.toBool(), true);
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("elementGeometry"), {0, QStringLiteral("u")}, all, &r, &m)),
			 int(AddonApi::CallError::None));
		QCOMPARE(r.toObject().value(QStringLiteral("x")).toDouble(), 1.5);
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("addPolygon"), {0, QJsonArray{1, 2, 3}, true}, all, &r, &m)),
			 int(AddonApi::CallError::None));
		QCOMPARE(r.toInt(), 3);
	}

	void overloadsAndDefaults()
	{
		Target t;
		QJsonValue r;
		QString m;
		AddonApi::call(&t, QStringLiteral("tables"), {}, all, &r, &m);
		QCOMPARE(r.toArray().first().toString(), QStringLiteral("all"));
		AddonApi::call(&t, QStringLiteral("tables"), {2}, all, &r, &m);
		QCOMPARE(r.toArray().first().toString(), QStringLiteral("f2"));
		AddonApi::call(&t, QStringLiteral("exportPdf"), {QStringLiteral("/tmp/a.pdf")}, all, &r, &m);
		QCOMPARE(t.log.last(), QStringLiteral("/tmp/a.pdf"));
		AddonApi::call(&t, QStringLiteral("exportPdf"), {QStringLiteral("/tmp/a.pdf"), true}, all, &r, &m);
		QCOMPARE(t.log.last(), QStringLiteral("/tmp/a.pdf+t"));
	}

	void typesAreChecked()
	{
		Target t;
		QJsonValue r;
		QString m;
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("folioTitle"), {QStringLiteral("3")}, all, &r, &m)),
			 int(AddonApi::CallError::BadArguments));
		QVERIFY(m.contains(QStringLiteral("must be an integer")));
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("folioTitle"), {1.5}, all, &r, &m)),
			 int(AddonApi::CallError::BadArguments));
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("folioTitle"), {}, all, &r, &m)),
			 int(AddonApi::CallError::BadArguments));
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("exportPdf"), {QStringLiteral("a"), 1}, all, &r, &m)),
			 int(AddonApi::CallError::BadArguments));
		QVERIFY(m.contains(QStringLiteral("true or false")));
	}

	void permissions()
	{
		Target t;
		QJsonValue r;
		QString m;
		const QStringList read_only{QStringLiteral("project.read")};
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("folioCount"), {}, read_only, &r, &m)), int(AddonApi::CallError::None));
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("setElementLabel"), {0, QStringLiteral("u"), QStringLiteral("l")}, read_only, &r, &m)),
			 int(AddonApi::CallError::NoPermission));
		QVERIFY(m.contains(QStringLiteral("project.write")));
		QVERIFY(t.log.isEmpty());
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("exportPdf"), {QStringLiteral("a")}, read_only, &r, &m)),
			 int(AddonApi::CallError::NoPermission));
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("fetchPart"), {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}, read_only, &r, &m)),
			 int(AddonApi::CallError::NoPermission));
		QVERIFY(m.contains(QStringLiteral("network")));
	}

	void unknownMethodsAreRefused()
	{
		Target t;
		QJsonValue r;
		QString m;
			// invokable, but not in the table: never callable
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("log2"), {QStringLiteral("x")}, all, &r, &m)),
			 int(AddonApi::CallError::UnknownMethod));
		QCOMPARE(int(AddonApi::call(&t, QStringLiteral("deleteLater"), {}, all, &r, &m)),
			 int(AddonApi::CallError::UnknownMethod));
	}

	void tableCoversAKnownSet()
	{
		const auto &table = AddonApi::permissionTable();
		QCOMPARE(table.value(QStringLiteral("elementUuids")), QStringLiteral("project.read"));
		QCOMPARE(table.value(QStringLiteral("addElement")), QStringLiteral("project.write"));
		QCOMPARE(table.value(QStringLiteral("exportPdf")), QStringLiteral("files.write"));
		QCOMPARE(table.value(QStringLiteral("importPartFromDataPortal")), QStringLiteral("network+files.write"));
		QCOMPARE(table.value(QStringLiteral("exportPurchaseList")), QStringLiteral("files.write+network"));
		QCOMPARE(table.value(QStringLiteral("refreshDatabase")), QStringLiteral("project.read"));
		QCOMPARE(table.value(QStringLiteral("showMessage")), QStringLiteral("ui"));
		QCOMPARE(table.value(QStringLiteral("query")), QStringLiteral("project.read"));
		for (auto it = table.begin(); it != table.end(); ++it)
			for (const QString &one : it.value().split(QLatin1Char('+')))
				QVERIFY2(QStringList({QStringLiteral("project.read"), QStringLiteral("project.write"), QStringLiteral("files.write"),
						      QStringLiteral("network"), QStringLiteral("ui"), QStringLiteral("blocked")}).contains(one),
					 qPrintable(it.key()));
	}

	void everyMethodNeedsItsPermissions()
	{
			// for each of the methods: refused while one of its
			// permissions is missing, before the call is even looked
			// up; with all of them it gets past the permission check
		const QStringList all{QStringLiteral("project.read"), QStringLiteral("project.write"),
				      QStringLiteral("files.write"), QStringLiteral("network"), QStringLiteral("ui"),
				      QStringLiteral("events"), QStringLiteral("settings"), QStringLiteral("cad")};
		Target target;
		int checked = 0;
		const auto &table = AddonApi::permissionTable();
		for (auto it = table.begin(); it != table.end(); ++it) {
			if (it.value() == QLatin1String("blocked")) continue;
			for (const QString &needed : it.value().split(QLatin1Char('+'))) {
				QStringList granted = all;
				granted.removeAll(needed);
				QJsonValue result;
				QString message;
				QCOMPARE(int(AddonApi::call(&target, it.key(), {}, granted, &result, &message)),
					 int(AddonApi::CallError::NoPermission));
				QVERIFY2(message.contains(needed), qPrintable(message));
				++checked;
			}
			QJsonValue result;
			QString message;
			QVERIFY2(AddonApi::call(&target, it.key(), {}, all, &result, &message) != AddonApi::CallError::NoPermission,
				 qPrintable(it.key()));
		}
		QVERIFY(table.size() >= 240);
		QVERIFY(checked >= table.size());
	}

	void describesMethods()
	{
		const QList<AddonApi::Method> list = AddonApi::methods(&Target::staticMetaObject);
		bool found = false;
		for (const AddonApi::Method &m : list) {
			if (m.name != QLatin1String("setElementLabel")) continue;
			found = true;
			QCOMPARE(m.permission, QStringLiteral("project.write"));
			QCOMPARE(m.parameters.size(), 3);
			QCOMPARE(m.parameters.at(0).type, QStringLiteral("integer"));
			QCOMPARE(m.parameters.at(1).name, QStringLiteral("uuid"));
			QCOMPARE(m.returns, QStringLiteral("boolean"));
		}
		QVERIFY(found);
	}
};

QTEST_GUILESS_MAIN(TestAddonApi)
#include "tst_addonapi.moc"
