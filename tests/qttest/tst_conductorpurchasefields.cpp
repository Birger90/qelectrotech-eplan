// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QDomDocument>
#include <QSettings>
#include <QTemporaryDir>

#include "conductorproperties.h"
#include "qetapp.h"

	// qet.cpp needs it; the application is not linked
QString QETApp::m_interface_language;

// What a wire is bought as: its approximate length, its manufacturer and
// the number it is ordered by. Three free text fields of the conductor's
// properties, written only when they are set, read back the way they were
// written, and kept by an edit of several wires only where they all agree.
class tst_conductorpurchasefields : public QObject
{
	Q_OBJECT

	static QDomElement written(QDomDocument &document,
							   const ConductorProperties &properties)
	{
		QDomElement element = document.createElement(
					QStringLiteral("conductor"));
		document.appendChild(element);
		properties.toXml(element);
		return element;
	}

	static ConductorProperties bought(const QString &length,
									  const QString &manufacturer,
									  const QString &reference)
	{
		ConductorProperties properties;
		properties.m_length = length;
		properties.m_manufacturer = manufacturer;
		properties.m_manufacturer_reference = reference;
		return properties;
	}

	private slots:
		void nothingIsWrittenWhenNotSet()
		{
			QDomDocument document;
			const QDomElement element = written(document,
												ConductorProperties());
			for (const char *name : {"length", "manufacturer",
									 "manufacturer_reference"})
				QVERIFY2(!element.hasAttribute(QLatin1String(name)), name);
		}

		void theValuesComeBack()
		{
			QDomDocument document;
			QDomElement element = written(document, bought(
				QStringLiteral("0.5 m"), QStringLiteral("TE Connectivity"),
				QStringLiteral("55A0811-18-9")));
			QCOMPARE(element.attribute(QStringLiteral("length")),
					 QStringLiteral("0.5 m"));
			QCOMPARE(element.attribute(QStringLiteral("manufacturer")),
					 QStringLiteral("TE Connectivity"));
			QCOMPARE(element.attribute(QStringLiteral("manufacturer_reference")),
					 QStringLiteral("55A0811-18-9"));

			ConductorProperties read_back;
			read_back.fromXml(element);
			QCOMPARE(read_back.m_length, QStringLiteral("0.5 m"));
			QCOMPARE(read_back.m_manufacturer,
					 QStringLiteral("TE Connectivity"));
			QCOMPARE(read_back.m_manufacturer_reference,
					 QStringLiteral("55A0811-18-9"));
		}

		void aFileWithoutTheFieldsReadsAsEmpty()
		{
			//A file written before these fields existed: no attribute,
			//and everything else still read as it was
			QDomDocument document;
			QDomElement element = document.createElement(
						QStringLiteral("conductor"));
			element.setAttribute(QStringLiteral("conductor_type"),
								 QStringLiteral("H05V-K"));
			document.appendChild(element);
			ConductorProperties read_back;
			read_back.fromXml(element);
			QVERIFY(read_back.m_length.isEmpty());
			QVERIFY(read_back.m_manufacturer.isEmpty());
			QVERIFY(read_back.m_manufacturer_reference.isEmpty());
			QCOMPARE(read_back.m_conductor_type, QStringLiteral("H05V-K"));
		}

		void aLengthWrittenAsWireLengthIsRead()
		{
			//The fork these fields come from writes the length as
			//"wire_length"; this one as "length", like a fluid line
			QDomDocument document;
			QDomElement element = document.createElement(
						QStringLiteral("conductor"));
			element.setAttribute(QStringLiteral("wire_length"),
								 QStringLiteral("0.5 m"));
			document.appendChild(element);
			ConductorProperties read_back;
			read_back.fromXml(element);
			QCOMPARE(read_back.m_length, QStringLiteral("0.5 m"));
		}

		void theyMakeTwoWiresDifferent()
		{
			QVERIFY(bought(QStringLiteral("0.5 m"), QString(), QString())
					!= bought(QStringLiteral("0.6 m"), QString(), QString()));
			QVERIFY(bought(QString(), QStringLiteral("TE"), QString())
					!= ConductorProperties());
			QVERIFY(bought(QString(), QString(), QStringLiteral("55A0811"))
					!= ConductorProperties());
		}

		void severalWiresKeepOnlyWhatTheyShare()
		{
			ConductorProperties result;
			result.applyForEqualAttributes({
				bought(QStringLiteral("0.5 m"), QStringLiteral("TE"),
					   QStringLiteral("55A0811-18-9")),
				bought(QStringLiteral("0.7 m"), QStringLiteral("TE"),
					   QStringLiteral("55A0811-18-9"))});
			QVERIFY(result.m_length.isEmpty());
			QCOMPARE(result.m_manufacturer, QStringLiteral("TE"));
			QCOMPARE(result.m_manufacturer_reference,
					 QStringLiteral("55A0811-18-9"));
		}

		void anEditOfSeveralWiresAppliesThem()
		{
			//The Selection properties panel applies only what the user
			//changed: each wire keeps its own length when only the part
			//number is edited, and takes the length when it is
			const ConductorProperties before;
			ConductorProperties after = before;
			after.m_manufacturer = QStringLiteral("TE");
			after.m_manufacturer_reference = QStringLiteral("55A0811-18-9");
			ConductorProperties wire = bought(QStringLiteral("0.4 m"),
											  QString(), QString());
			wire.applyChanges(before, after);
			QCOMPARE(wire.m_length, QStringLiteral("0.4 m"));
			QCOMPARE(wire.m_manufacturer, QStringLiteral("TE"));
			QCOMPARE(wire.m_manufacturer_reference,
					 QStringLiteral("55A0811-18-9"));

			after.m_length = QStringLiteral("0.6 m");
			wire.applyChanges(before, after);
			QCOMPARE(wire.m_length, QStringLiteral("0.6 m"));
		}

		void theDefaultWireKeepsThem()
		{
			//The properties of new wires, saved in the settings
			QTemporaryDir dir;
			QVERIFY(dir.isValid());
			QSettings settings(dir.filePath(QStringLiteral("qet.ini")),
							   QSettings::IniFormat);
			bought(QStringLiteral("1 m"), QStringLiteral("TE"),
				   QStringLiteral("55A0111-18-0")).toSettings(settings,
					QStringLiteral("conductor"));
			ConductorProperties read_back;
			read_back.fromSettings(settings, QStringLiteral("conductor"));
				//The length belongs to the drawn line, not to the
				//default wire: it is not kept
			QVERIFY(read_back.m_length.isEmpty());
			QCOMPARE(read_back.m_manufacturer, QStringLiteral("TE"));
			QCOMPARE(read_back.m_manufacturer_reference,
					 QStringLiteral("55A0111-18-0"));
		}
};

QTEST_GUILESS_MAIN(tst_conductorpurchasefields)
#include "tst_conductorpurchasefields.moc"
