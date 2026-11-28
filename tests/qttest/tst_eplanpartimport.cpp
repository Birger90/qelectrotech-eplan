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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "qetapptest.h"

#include "cli_export.h"
#include "container/miniz/miniz.h"
#include "container/qetzip.h"
#include "import/aasx/aasxpackage.h"
#include "ElementsCollection/elementscollectionwidget.h"
#include "import/edz/edzpart.h"
#include "import/macropackage/macropackage.h"
#include "import/macropackage/macropackagetree.h"
#include "import/eplandxf/eplandxfreader.h"
#include "import/eplandxf/eplanelementbuilder.h"
#include "import/eplandxf/eplanpartimporter.h"

#include <QDirIterator>
#include <QDomDocument>
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>

/**
	The part import of manufacturer EPLAN data against damaged or crafted
	input (the review of the upstream pull requests): folder names from
	the data that would leave the collection, drawings without size,
	arcs and block references without end, coordinates that are not
	numbers. All the data is made up here: a few lines of ASCII DXF and a
	commercialdata.csv.
*/
class TstEplanPartImport : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;

	/// one DXF group code and its value
	static QByteArray code(int c, const QByteArray &value)
	{
		return QByteArray::number(c) + "\n" + value + "\n";
	}

	static QByteArray line(double x1, double y1, double x2, double y2)
	{
		return code(0, "LINE") + code(8, "0")
			+ code(10, QByteArray::number(x1)) + code(20, QByteArray::number(y1))
			+ code(11, QByteArray::number(x2)) + code(21, QByteArray::number(y2));
	}

	static QByteArray attrib(const QByteArray &tag, const QByteArray &text)
	{
		return code(0, "ATTRIB") + code(2, tag) + code(1, text);
	}

	/// an EPLAN connection point: an INSERT with its designation and
	/// connection description
	static QByteArray pin(double x, double y, const QByteArray &name, const QByteArray &function)
	{
		return code(0, "INSERT") + code(2, "CP")
			+ code(10, QByteArray::number(x)) + code(20, QByteArray::number(y))
			+ attrib("Connection_Name", name) + attrib("Connection_Description", function)
			+ code(0, "SEQEND");
	}

	/**
		A device of 16 x 24 mm: its frame, the device tag -KF1 and three
		connection points on its left side, two PLC inputs and their
		reference, as EPLAN exports a schematic macro.
	*/
	static QByteArray deviceDxf()
	{
		QByteArray dxf;
		dxf += code(0, "SECTION") + code(2, "BLOCKS");
		dxf += code(0, "BLOCK") + code(2, "CP") + code(10, "0") + code(20, "0") + code(0, "ENDBLK");
		dxf += code(0, "ENDSEC");
		dxf += code(0, "SECTION") + code(2, "ENTITIES");
		dxf += line(0, 0, 16, 0) + line(16, 0, 16, 24) + line(16, 24, 0, 24) + line(0, 24, 0, 0);
		dxf += pin(0, 20, "1", "DI0") + pin(0, 12, "2", "DI1") + pin(0, 4, "3", "M");
		dxf += code(0, "INSERT") + code(2, "CP") + code(10, "8") + code(20, "28")
			+ attrib("DT_Name", "-KF1") + code(0, "SEQEND");
		dxf += code(0, "ENDSEC") + code(0, "EOF");
		return dxf;
	}

	/**
		An EPLAN window macro with one multi-line schematic variant: a
		black box of 16 x 24 mm with the letters KF and two connection
		points on its left side.
	*/
	static QByteArray smallMacro()
	{
		return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		       "<EplanPxfRoot Type=\"WindowMacro\" Description=\"en_US@Input module;\">\n"
		       " <MacroVariant MacroFuncType=\"1\" VariantId=\"0\">\n"
		       "  <O17><S40x1201 A762=\"0/0\"/><S89x5 A1651=\"0/0\" A1652=\"16/24\"/>"
		       "<P150 P20013=\"KF\"/></O17>\n"
		       "  <O17 A185=\"1\" A186=\"en_US@DI0;\"><S40x1201 A762=\"0/16\"/></O17>\n"
		       "  <O17 A185=\"2\" A186=\"en_US@DI1;\"><S40x1201 A762=\"0/8\"/></O17>\n"
		       " </MacroVariant>\n"
		       "</EplanPxfRoot>\n";
	}

	static QByteArray commercialData()
	{
		return "\"Order number\",\"Type number\",\"Manufacturer (full name)\","
		       "\"Description 1\",\"Product group\"\r\n"
		       "\"1234567\",\"TYPE-1\",\"Acme\",\"Input module, 2 channels\",\"PLC\"\r\n";
	}

	static QStringList terminalNames(const QDomDocument &element)
	{
		QStringList names;
		const QDomNodeList list = element.elementsByTagName(QStringLiteral("terminal"));
		for (int i = 0; i < list.size(); ++i) {
			const QDomElement t = list.at(i).toElement();
			if (t.hasAttribute(QStringLiteral("x")))
				names << t.attribute(QStringLiteral("name"));
		}
		return names;
	}

	QString writeFile(const QString &relative, const QByteArray &content)
	{
		const QString path = m_dir.filePath(relative);
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly))
			return QString();
		file.write(content);
		return path;
	}

	private slots:
		/// A function with one connection point keeps its description
		/// whole, also over several lines
		void edzMultiLineDescription()
		{
			const QString xml = writeFile(
				QStringLiteral("edz_descr/part.xml"),
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<partsmanagement type=\"EPLAN.PartsManagement\">\n"
				" <part P_ARTICLE_PARTNR=\"ACME.T1\" P_ARTICLE_MANUFACTURER=\"ACME\""
				" P_ARTICLE_ORDERNR=\"T1\" P_ARTICLE_TYPENR=\"TERM-1\">\n"
				"  <functiontemplate connectionDesignation=\"PE\""
				" connectiondescription=\"Protective&#10;earth\" terminalNr=\"X1\"/>\n"
				" </part>\n"
				"</partsmanagement>\n");
			QVERIFY(!xml.isEmpty());
			EdzPart part;
			QVERIFY2(part.parse(xml), qPrintable(part.errorString()));
			QCOMPARE(part.pins().size(), 1);
			QCOMPARE(part.pins().first().designation, QStringLiteral("PE"));
			QCOMPARE(part.pins().first().description, QStringLiteral("Protective\nearth"));
		}

		/// Folder names from the imported data or the command line that
		/// are "." or ".." would leave the collection: refused, and
		/// nothing is written, neither inside nor above it
		void dotFoldersRefused()
		{
			const QString jail = m_dir.filePath(QStringLiteral("dots/a/b"));
			QVERIFY(QDir().mkpath(jail));
			const QString collection = jail + QStringLiteral("/collection");

			const QString zip = m_dir.filePath(QStringLiteral("dots.zip"));
			const QByteArray csv =
				"\"Order number\",\"Type number\",\"Manufacturer (full name)\","
				"\"Description 1\",\"Product group\"\r\n"
				"\"1234567\",\"..\",\"..\",\"Input module\",\"..\"\r\n";
			QVERIFY(QetZip::write(zip, {{QStringLiteral("commercialdata.csv"), csv},
						    {QStringLiteral("dxf/1234567/1/1234567_A1.dxf"), deviceDxf()}}));
			EplanPartImporter importer;
			QVERIFY(!importer.importPackage(zip, QString(), collection));
			QVERIFY(!importer.errorString().isEmpty());
			QVERIFY(importer.writtenPaths().isEmpty());

			const QString dxf = writeFile(QStringLiteral("dots.dxf"), deviceDxf());
			for (const QStringList &levels : QList<QStringList>{
				     {QStringLiteral(".."), QStringLiteral("PLC"), QStringLiteral("DEV")},
				     {QStringLiteral("Acme"), QStringLiteral(".."), QStringLiteral("..")},
				     {QStringLiteral("Acme"), QStringLiteral("PLC"), QStringLiteral(".")},
				     {QStringLiteral("Acme"), QStringLiteral(" "), QStringLiteral("DEV")},
				     {QStringLiteral("..."), QStringLiteral("PLC"), QStringLiteral("DEV")}}) {
				QVERIFY2(!importer.importDxf(dxf, QString(), levels.at(0), levels.at(1),
							     levels.at(2), collection),
					 qPrintable(levels.join(QLatin1Char('|'))));
				QVERIFY(importer.writtenPaths().isEmpty());
			}
			QCOMPARE(CLIExport::run({QStringLiteral("--import-eplan"), dxf, collection,
						 QStringLiteral("--manufacturer"), QStringLiteral(".."),
						 QStringLiteral("--type"), QStringLiteral("..")}), 1);

			QStringList files;
			for (QDirIterator it(m_dir.filePath(QStringLiteral("dots")), QDir::Files | QDir::Hidden,
					     QDirIterator::Subdirectories);
			     it.hasNext();)
				files << it.next();
			QVERIFY2(files.isEmpty(), qPrintable(files.join(QLatin1Char(' '))));
		}

		/// A drawing of one zero-length line has no size: no element, no
		/// crash
		void zeroLengthLine()
		{
			const QByteArray dxf = code(0, "SECTION") + code(2, "ENTITIES") + line(5, 5, 5, 5)
					       + code(0, "ENDSEC") + code(0, "EOF");
			EplanDxfReader reader;
			QVERIFY2(reader.read(dxf), qPrintable(reader.errorString()));
			EplanSymbolData data;
			data.lines = reader.lines();
			QVERIFY(EplanElementBuilder::build(data, {{QStringLiteral("en"), QStringLiteral("x")}}, {})
					.documentElement().isNull());
			QVERIFY(EplanElementBuilder::build(EplanSymbolData(), {}, {}).documentElement().isNull());

			// as the panel layout of a Data Portal package
			const QString zip = m_dir.filePath(QStringLiteral("zero.zip"));
			QVERIFY(QetZip::write(zip, {{QStringLiteral("commercialdata.csv"), commercialData()},
						    {QStringLiteral("dxf/1234567/6/1234567_A6.dxf"), dxf}}));
			const QString collection = m_dir.filePath(QStringLiteral("zero"));
			EplanPartImporter importer;
			QVERIFY(!importer.importPackage(zip, QString(), collection));
			QVERIFY(importer.writtenPaths().isEmpty());
		}

		/// The sweep of an ARC is at most a full turn and its segments are
		/// bounded, whatever the angles and the radius in the file
		void hugeArc()
		{
			for (const QByteArray &radius : {QByteArrayLiteral("10"), QByteArrayLiteral("1e9")}) {
				const QByteArray dxf = code(0, "SECTION") + code(2, "ENTITIES")
					+ code(0, "ARC") + code(8, "0") + code(10, "0") + code(20, "0")
					+ code(40, radius) + code(50, "0") + code(51, "1e10")
					+ code(0, "ENDSEC") + code(0, "EOF");
				QElapsedTimer timer;
				timer.start();
				EplanDxfReader reader;
				QVERIFY2(reader.read(dxf), qPrintable(reader.errorString()));
				QVERIFY(!reader.lines().isEmpty());
				QVERIFY(reader.lines().size() <= 360);
				QVERIFY(timer.elapsed() < 5000);
			}
		}

		/// Block references nested deep and wide are cut off at a total
		/// budget instead of expanding without end
		void insertFanOut()
		{
			QByteArray dxf = code(0, "SECTION") + code(2, "BLOCKS");
			for (int level = 0; level < 8; ++level) {
				dxf += code(0, "BLOCK") + code(2, "B" + QByteArray::number(level))
					+ code(10, "0") + code(20, "0");
				for (int k = 0; k < 20; ++k)
					dxf += code(0, "INSERT") + code(2, "B" + QByteArray::number(level + 1))
						+ code(10, QByteArray::number(k)) + code(20, "0");
				dxf += code(0, "ENDBLK");
			}
			dxf += code(0, "BLOCK") + code(2, "B8") + code(10, "0") + code(20, "0")
				+ line(0, 0, 1, 1) + code(0, "ENDBLK");
			dxf += code(0, "ENDSEC") + code(0, "SECTION") + code(2, "ENTITIES")
				+ code(0, "INSERT") + code(2, "B0") + code(10, "0") + code(20, "0")
				+ code(0, "ENDSEC") + code(0, "EOF");
			QElapsedTimer timer;
			timer.start();
			EplanDxfReader reader;
			QVERIFY(!reader.read(dxf));
			QVERIFY(!reader.errorString().isEmpty());
			QVERIFY(timer.elapsed() < 30000);
		}

		/// Coordinates that are not finite numbers never reach the element
		void notFiniteCoordinates()
		{
			QByteArray dxf;
			dxf += code(0, "SECTION") + code(2, "BLOCKS");
			dxf += code(0, "BLOCK") + code(2, "CP") + code(10, "0") + code(20, "0") + code(0, "ENDBLK");
			dxf += code(0, "ENDSEC");
			dxf += code(0, "SECTION") + code(2, "ENTITIES");
			dxf += line(0, 0, 16, 0) + line(16, 0, 16, 24) + line(16, 24, 0, 24) + line(0, 24, 0, 0);
			dxf += code(0, "LINE") + code(8, "0") + code(10, "nan") + code(20, "0")
				+ code(11, "4") + code(21, "inf");
			dxf += code(0, "CIRCLE") + code(8, "0") + code(10, "8") + code(20, "-inf") + code(40, "2");
			dxf += code(0, "TEXT") + code(8, "0") + code(10, "nan") + code(20, "2") + code(40, "2.5")
				+ code(1, "LOST");
			dxf += pin(0, 20, "1", "DI0") + pin(0, 12, "2", "DI1");
			dxf += code(0, "INSERT") + code(2, "CP") + code(10, "nan") + code(20, "4")
				+ attrib("Connection_Name", "3") + code(0, "SEQEND");
			dxf += code(0, "ENDSEC") + code(0, "EOF");

			EplanDxfReader reader;
			QVERIFY2(reader.read(dxf), qPrintable(reader.errorString()));
			QCOMPARE(reader.lines().size(), 4);
			QVERIFY(reader.circles().isEmpty());
			QCOMPARE(reader.pins().size(), 2);
			for (const EplanDxfText &t : reader.texts())
				QVERIFY(t.text != QLatin1String("LOST"));

			const QString path = writeFile(QStringLiteral("nan.dxf"), dxf);
			const QString collection = m_dir.filePath(QStringLiteral("nan"));
			EplanPartImporter importer;
			QVERIFY2(importer.importDxf(path, QString(), QStringLiteral("Acme"), QStringLiteral("PLC"),
						    QStringLiteral("NAN-1"), collection),
				 qPrintable(importer.errorString()));
			QCOMPARE(importer.writtenPaths().size(), 1);
			QFile element(importer.writtenPaths().first());
			QVERIFY(element.open(QIODevice::ReadOnly));
			const QString xml = QString::fromUtf8(element.readAll());
			static const QRegularExpression not_finite(QStringLiteral("=\"[-+]?(nan|inf)"),
								   QRegularExpression::CaseInsensitiveOption);
			QVERIFY2(!xml.contains(not_finite), qPrintable(xml));

			// the builder drops them as well, whatever reader the data comes from
			EplanSymbolData data;
			data.lines = {QLineF(0, 0, 16, 0), QLineF(qQNaN(), 0, 1, 1)};
			data.circles = {{QPointF(qInf(), 0), 1.0}};
			EplanDxfPin good;
			good.pos = QPointF(0, 0);
			good.name = QStringLiteral("1");
			EplanDxfPin bad = good;
			bad.pos = QPointF(qQNaN(), 0);
			bad.name = QStringLiteral("2");
			data.pins = {good, bad};
			const QDomDocument doc = EplanElementBuilder::build(
				data, {{QStringLiteral("en"), QStringLiteral("x")}}, {});
			QVERIFY(!doc.documentElement().isNull());
			QVERIFY2(!doc.toString().contains(not_finite), qPrintable(doc.toString()));
			QCOMPARE(terminalNames(doc), QStringList{"1"});
		}

		/// The schematic of an EPLAN window macro (.ema, as an .edz
		/// carries it): its black box with identifying letters and its
		/// connection points with their descriptions
		/// The part data of a WSCAD Universe package (.wspak, "ws" in front
		/// of a ZIP): a part.json larger than any real one (5 MB of spaces,
		/// packed to a few KB) is refused by its declared size, not unpacked
		void wspakPartJsonTooLarge()
		{
			const QByteArray json =
				"{\"manufacturerName\": \"Acme\", \"number\": \"9876\", \"typeName\": \"REL-5\"}";
			auto wspak = [this](const QString &name, const QByteArray &content) {
				mz_zip_archive zip;
				mz_zip_zero_struct(&zip);
				if (!mz_zip_writer_init_heap(&zip, 2, 0)) return QString();
				if (!mz_zip_writer_add_mem(&zip, "Data\\part.json", content.constData(),
							   size_t(content.size()), MZ_DEFAULT_COMPRESSION))
					return QString();
				void *data = nullptr;
				size_t size = 0;
				if (!mz_zip_writer_finalize_heap_archive(&zip, &data, &size)) return QString();
				QByteArray bytes(static_cast<const char *>(data), qsizetype(size));
				mz_zip_writer_end(&zip);
				bytes.replace(0, 2, "ws");
				return writeFile(name, bytes);
			};
			const QString small = wspak(QStringLiteral("part.wspak"), json);
			QVERIFY(!small.isEmpty());
			QCOMPARE(EplanPartImporter::wspakPartInfo(small).value(QStringLiteral("order")),
				 QStringLiteral("9876"));

			QByteArray big = json;
			big.append(QByteArray(5 * 1024 * 1024, ' '));
			const QString bomb = wspak(QStringLiteral("big.wspak"), big);
			QVERIFY(!bomb.isEmpty());
			QVERIFY(QFileInfo(bomb).size() < 1024 * 1024);
			QVERIFY(EplanPartImporter::wspakPartInfo(bomb).isEmpty());
		}
		/// An Asset Administration Shell package whose Digital Nameplate
		/// names ".." as manufacturer or order number writes nothing
		/// outside the data folders: it is refused before anything
		void aasxDotsRefused()
		{
			EplanPartImporter importer;
			qunsetenv("QET_3D_DIR");
			for (const auto &names : {std::pair<const char *, const char *>{"..", "AX-100"},
						  std::pair<const char *, const char *>{"Acme", ".."}}) {
				const QByteArray crafted = QByteArray(
					"{\"submodels\": [{\"idShort\": \"Nameplate\", \"submodelElements\": ["
					"{\"modelType\": \"Property\", \"idShort\": \"ManufacturerName\", \"value\": \"")
					+ names.first + "\"},"
					"{\"modelType\": \"Property\", \"idShort\": \"OrderCodeOfManufacturer\", \"value\": \""
					+ names.second + "\"}]}]}";
				const QString root = m_dir.filePath(QStringLiteral("aasx_dots/%1_%2")
								    .arg(qstrlen(names.first)).arg(qstrlen(names.second)));
				QVERIFY(QDir().mkpath(root + QStringLiteral("/inner")));
				const QString evil = root + QStringLiteral("/evil.aasx");
				QVERIFY(QetZip::write(evil, {
					{QStringLiteral("aasx/json/content.json"), crafted},
					{QStringLiteral("aasx/files/AX-100.stp"), "ISO-10303-21;\nEND-ISO-10303-21;\n"},
					{QStringLiteral("aasx/files/manual.pdf"), "%PDF-1.4\n"}}));
				const QString inner = root + QStringLiteral("/inner/collection");
				QVERIFY(!importer.importAasx(evil, QStringLiteral("PLC"), inner));
				QVERIFY(!importer.errorString().isEmpty());
				QStringList files;
				QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
				while (it.hasNext()) files << it.next();
				QCOMPARE(files, QStringList{evil});
			}
		}

		/// A package whose manufacturer and type are ".." neither writes
		/// outside the collection nor removes a folder that was there
		void macroPackageDots()
		{
			const QByteArray parts =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<partsmanagement type=\"EPLAN.PartsManagement\">\n"
				" <part P_ARTICLE_PARTNR=\"X.Y\" P_ARTICLE_MANUFACTURER=\"..\""
				" P_ARTICLE_ORDERNR=\"..\" P_ARTICLE_TYPENR=\"..\""
				" P_ARTICLE_GROUPSYMBOLMACRO=\"$(MD_MACROS)\\Acme\\..\\x.ema\"/>\n"
				"</partsmanagement>\n";
			const QString root = m_dir.filePath(QStringLiteral("package_dots"));
			const QString collection = root + QStringLiteral("/inner/collection");
			QVERIFY(QDir().mkpath(collection));
			const QString keep = root + QStringLiteral("/inner/keep.txt");
			QVERIFY(!writeFile(QStringLiteral("package_dots/inner/keep.txt"), "kept").isEmpty());
			const QString zip = root + QStringLiteral("/dots.zip");
				// the ZIP itself is well-formed: the ".." come from the part data
			QVERIFY(QetZip::write(zip, {{QStringLiteral("Acme/Article_DB.xml"), parts},
						    {QStringLiteral("Acme/IO/x.ema"), smallMacro()}}));
			MacroPackage package;
			if (!package.open(zip) || package.articles().isEmpty())
				return;		// refused already when it is read: nothing to import
			EplanPartImporter importer;
			int dots = 0;
			for (const MacroPackageArticle &a : package.articles()) {
				if (a.type() != QLatin1String("..")) continue;	// the macro "x" on its own is harmless
				++dots;
				QVERIFY(EplanPartImporter::macroPackageFolder(package, a, QString(), collection).isEmpty());
				importer.importMacroPackage(package, {a.type()}, QString(), collection);
				QCOMPARE(importer.importedCount(), 0);
			}
			QCOMPARE(dots, 1);
			QVERIFY(QFile::exists(keep));
			QVERIFY(QFileInfo(collection).isDir());
			QStringList files;
			QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
			while (it.hasNext()) files << it.next();
			files.sort();
			QCOMPARE(files, (QStringList{zip, keep}));
		}

		/// The "Manufacturer packages" tab of the elements panel shows only
		/// once a macro package was chosen (setting macropackage/path)
		void macroPackageTabOnlyWhenUsed()
		{
			QETDiagramEditor *editor = QetAppTest::editor();
			QVERIFY(editor);
			auto *panel = editor->findChild<ElementsCollectionWidget *>();
			QVERIFY(panel);
			auto *tree = panel->findChild<MacroPackageTree *>();
			QVERIFY(tree);
			QTabWidget *tabs = nullptr;
			for (QTabWidget *t : panel->findChildren<QTabWidget *>())
				if (t->indexOf(tree) >= 0) tabs = t;
			QVERIFY(tabs);
			QSettings().remove(QStringLiteral("macropackage/path"));
			panel->updatePackageTab();
			QVERIFY(!tabs->isTabVisible(tabs->indexOf(tree)));
			QSettings().setValue(QStringLiteral("macropackage/path"), m_dir.filePath(QStringLiteral("p.zip")));
			panel->updatePackageTab();
			QVERIFY(tabs->isTabVisible(tabs->indexOf(tree)));
			QSettings().remove(QStringLiteral("macropackage/path"));
			panel->updatePackageTab();
		}
};

QET_APP_TEST_MAIN(TstEplanPartImport)
#include "tst_eplanpartimport.moc"
