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
// AddonManifest: reading and checking qet-addon.json, versions, API
// compatibility. Compiles addonmanifest.cpp alone.
#include "addons/addonmanifest.h"

#include <QJsonDocument>
#include <QTest>

class TestAddonManifest : public QObject
{
	Q_OBJECT

	static QJsonObject valid()
	{
		return QJsonDocument::fromJson(R"({
			"manifestVersion": 1,
			"id": "org.example.labels",
			"name": {"en": "Labels", "de": "Etiketten"},
			"description": "Prints labels",
			"author": "Example",
			"license": "GPL-2.0-or-later",
			"version": "1.2.0",
			"api": "1.0",
			"runtime": {"type": "python", "entry": "main.py", "requirements": "requirements.txt"},
			"mode": "action",
			"permissions": ["project.read", "ui", "settings", "events"],
			"events": ["project.saved"],
			"commands": [{"id": "print", "title": "Print labels…", "shortcut": "Ctrl+Alt+L", "context": "project"}],
			"contributes": {
				"menus": [{"menu": "labels", "command": "print"}],
				"contextMenus": [{"context": "selection", "command": "print"}],
				"toolbars": [{"id": "lbl", "title": "Labels", "commands": ["print"]}],
				"exporters": [{"id": "csv", "title": "Labels CSV", "extensions": [".CSV"], "command": "print"}],
				"settingsPages": [{"id": "page", "title": "Labels", "fields": [{"key": "w", "type": "double", "default": 9}]}]
			},
			"settings": [{"key": "printer", "type": "choice", "choices": ["PDF", "System"], "default": "PDF"}]
		})").object();
	}

private slots:
	void validManifest()
	{
		const AddonManifest m = AddonManifest::fromObject(valid(), QStringLiteral("/x"));
		QVERIFY2(m.isValid(), qPrintable(m.errors().join('\n')));
		QCOMPARE(m.id(), QStringLiteral("org.example.labels"));
		QCOMPARE(m.name(QStringLiteral("de")), QStringLiteral("Etiketten"));
		QCOMPARE(m.name(QStringLiteral("fr")), QStringLiteral("Labels"));
		QCOMPARE(m.commands().size(), 1);
		QCOMPARE(m.menus().first().menu, QStringLiteral("labels"));
		QCOMPARE(m.exporters().first().extensions, QStringList{QStringLiteral("csv")});
		QCOMPARE(m.settings().first().choices.size(), 2);
		QVERIFY(m.isCompatible());
		QCOMPARE(m.consentDigest().size(), 64);
	}

	void errorsAreCollected_data()
	{
		QTest::addColumn<QString>("key");
		QTest::addColumn<QString>("json");
		QTest::addColumn<QString>("expected");
		QTest::newRow("id") << "id" << R"("Labels")" << "reverse domain";
		QTest::newRow("version") << "version" << R"("one")" << "is not a version";
		QTest::newRow("api") << "api" << R"("x")" << "api";
		QTest::newRow("runtime") << "runtime" << R"({"type": "lua", "entry": "a.lua"})" << "runtime.type";
		QTest::newRow("entry outside") << "runtime" << R"({"type": "python", "entry": "../evil.py"})" << "inside the add-on folder";
		QTest::newRow("entry absolute") << "runtime" << R"({"type": "python", "entry": "/usr/bin/x"})" << "inside the add-on folder";
		QTest::newRow("permission") << "permissions" << R"(["Root Access"])" << "permission \"Root Access\" unknown";
		QTest::newRow("event") << "events" << R"(["boom"])" << "event \"boom\" unknown";
		QTest::newRow("mode") << "mode" << R"("daemon")" << "mode must be";
		QTest::newRow("platform") << "platforms" << R"(["amiga"])" << "platform \"amiga\"";
	}
	void errorsAreCollected()
	{
		QFETCH(QString, key);
		QFETCH(QString, json);
		QFETCH(QString, expected);
		QJsonObject o = valid();
		o.insert(key, QJsonDocument::fromJson(QStringLiteral("{\"v\": %1}").arg(json).toUtf8()).object().value(QStringLiteral("v")));
		const AddonManifest m = AddonManifest::fromObject(o);
		QVERIFY(!m.isValid());
		QVERIFY2(m.errors().join('\n').contains(expected), qPrintable(m.errors().join('\n')));
	}

	void unknownCommandInMenu()
	{
		QJsonObject o = valid();
		QJsonObject c = o.value(QStringLiteral("contributes")).toObject();
		c.insert(QStringLiteral("menus"), QJsonArray{QJsonObject{{QStringLiteral("menu"), QStringLiteral("file")},
							   {QStringLiteral("command"), QStringLiteral("nope")}}});
		o.insert(QStringLiteral("contributes"), c);
		const AddonManifest m = AddonManifest::fromObject(o);
		QVERIFY(m.errors().join('\n').contains(QStringLiteral("no command \"nope\"")));
	}

	void eventsNeedPermission()
	{
		QJsonObject o = valid();
		o.insert(QStringLiteral("permissions"), QJsonArray{QStringLiteral("ui")});
		QVERIFY(AddonManifest::fromObject(o).errors().join('\n').contains(QStringLiteral("\"events\" permission")));
	}

	void brokenJsonDoesNotThrow()
	{
		const AddonManifest m = AddonManifest::fromJson("{ not json");
		QVERIFY(!m.isValid());
		QVERIFY(m.errors().first().contains(QStringLiteral("not valid JSON")));
		QVERIFY(!AddonManifest::fromJson("[]").isValid());
	}

	void unknownKeysAreWarningsOnly()
	{
		QJsonObject o = valid();
		o.insert(QStringLiteral("futureThing"), true);
		const AddonManifest m = AddonManifest::fromObject(o);
		QVERIFY(m.isValid());
		QVERIFY(m.warnings().join('\n').contains(QStringLiteral("futureThing")));
	}

	void apiCompatibility()
	{
		QJsonObject o = valid();
		o.insert(QStringLiteral("api"), QStringLiteral("3.0"));
		QString why;
		QVERIFY(!AddonManifest::fromObject(o).isCompatible(&why));
		QVERIFY(why.contains(QStringLiteral("needs API 3.0")));
		o.insert(QStringLiteral("api"), QStringLiteral("2.%1").arg(AddonApiVersion::Minor + 1));
		QVERIFY(!AddonManifest::fromObject(o).isCompatible());
		o.insert(QStringLiteral("api"), QStringLiteral("1.%1").arg(AddonApiVersion::LegacyMinor + 1));
		QVERIFY(!AddonManifest::fromObject(o).isCompatible());
		o.insert(QStringLiteral("api"), QStringLiteral("1"));
		QVERIFY(AddonManifest::fromObject(o).isCompatible());
		o.insert(QStringLiteral("api"), QStringLiteral("2"));
		QVERIFY(AddonManifest::fromObject(o).isCompatible());
			// every released version still runs: 1.0 to 1.2 and 2.x
			// (the methods themselves: tools/addons/check_api_compat.py,
			// test addon_api_compat; what changed: AddonApiCompat)
		const QStringList accepted = AddonApiVersion::accepted();
		QCOMPARE(accepted.first(), QStringLiteral("1.0"));
		QVERIFY(accepted.contains(QStringLiteral("1.2")));
		QVERIFY(accepted.contains(QStringLiteral("2.0")));
		for (const QString &v : accepted) {
			o.insert(QStringLiteral("api"), v);
			const AddonManifest m = AddonManifest::fromObject(o);
			QVERIFY2(m.isCompatible(), qPrintable(v));
			QCOMPARE(m.apiMajor(), v.section(QLatin1Char('.'), 0, 0).toInt());
		}
	}

	void requiresAndExtensionPermissions()
	{
			// a permission of an extension is kept, not refused: the
			// registry names it when this build lacks it
		QJsonObject o = valid();
		o.insert(QStringLiteral("permissions"), QJsonArray{QStringLiteral("project.read"), QStringLiteral("events"), QStringLiteral("cad")});
		o.insert(QStringLiteral("requires"), QJsonArray{QStringLiteral("cad@1.0"), QStringLiteral("api:addFolio")});
		const AddonManifest m = AddonManifest::fromObject(o);
		QVERIFY2(m.isValid(), qPrintable(m.errors().join('\n')));
		QCOMPARE(m.permissions(), (QStringList{QStringLiteral("cad"), QStringLiteral("events"), QStringLiteral("project.read")}));
		QCOMPARE(m.requirements(), (QStringList{QStringLiteral("cad@1.0"), QStringLiteral("api:addFolio")}));
		QVERIFY(!m.warnings().join('\n').contains(QStringLiteral("requires")));
	}

	void platformEntry()
	{
		QJsonObject o = valid();
		o.insert(QStringLiteral("runtime"), QJsonObject{{QStringLiteral("type"), QStringLiteral("executable")},
			{QStringLiteral("entry"), QJsonObject{{QStringLiteral("windows"), QStringLiteral("bin/x.exe")}}}});
		const AddonManifest m = AddonManifest::fromObject(o);
		QVERIFY(m.isValid());
		QCOMPARE(m.isCompatible(), AddonManifest::currentPlatform() == QLatin1String("windows"));
	}

	void consentChangesWithPermissions()
	{
		QJsonObject o = valid();
		const QByteArray before = AddonManifest::fromObject(o).consentDigest();
		o.insert(QStringLiteral("permissions"), QJsonArray{QStringLiteral("project.read"), QStringLiteral("ui"),
			QStringLiteral("settings"), QStringLiteral("events"), QStringLiteral("project.write")});
		QVERIFY(AddonManifest::fromObject(o).consentDigest() != before);
		// order does not matter
		o.insert(QStringLiteral("permissions"), QJsonArray{QStringLiteral("ui"), QStringLiteral("events"),
			QStringLiteral("settings"), QStringLiteral("project.read")});
		QCOMPARE(AddonManifest::fromObject(o).consentDigest(), before);
	}

	void versions()
	{
		QVERIFY(AddonVersion::parse(QStringLiteral("1.10")).compare(AddonVersion::parse(QStringLiteral("1.9"))) > 0);
		QVERIFY(AddonVersion::parse(QStringLiteral("1.0")) == AddonVersion::parse(QStringLiteral("1.0.0")));
		QVERIFY(AddonVersion::parse(QStringLiteral("v2.0.1-rc1")).valid);
		QVERIFY(!AddonVersion::parse(QStringLiteral("1.a")).valid);
		const AddonVersion v = AddonVersion::parse(QStringLiteral("1.4.2"));
		QVERIFY(v.satisfies(QStringLiteral(">=1.2 <2")));
		QVERIFY(v.satisfies(QStringLiteral("1.4.2")));
		QVERIFY(!v.satisfies(QStringLiteral(">1.4.2")));
		QVERIFY(v.satisfies(QString()));
		QString e;
		QVERIFY(!v.satisfies(QStringLiteral(">=x"), &e));
		QVERIFY(!e.isEmpty());
	}

	void fields()
	{
		QStringList errors;
		const QJsonArray f = QJsonDocument::fromJson(R"([
			{"key": "a", "type": "string"},
			{"key": "a", "type": "int"},
			{"key": "c", "type": "choice"},
			{"key": "d", "type": "magic"},
			{"type": "label", "label": "just text"}
		])").array();
		const QList<AddonSetting> list = AddonManifest::parseFields(f, QStringLiteral("f"), &errors);
		QCOMPARE(list.size(), 2);
		QCOMPARE(errors.size(), 3);
	}
};

QTEST_GUILESS_MAIN(TestAddonManifest)
#include "tst_addonmanifest.moc"
