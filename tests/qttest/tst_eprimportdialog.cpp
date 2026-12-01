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
// File > Import Elektroplanung project: the sPlan import dialog in its
// Elektroplanung kind. The program gets the .epr, the target and --pdf (no
// comparison PDF); the target is <folder>/QET/<name>.qet; its progress steps
// read as text; the box that keeps the elements in the company collection is
// off by default; the notice comes before the import; the menu has the
// command. The translation itself (tools/epr_import) has its own tests.

#include "import/importconsent.h"
#include "import/splan/splanimportdialog.h"
#include "qetapptest.h"

#include <QCheckBox>
#include <QDialog>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>

#include <memory>

class TestEprImportDialog : public QObject
{
	Q_OBJECT

	QTemporaryDir m_dir;
	QString m_project;	///< an .epr file with a space in its name

	static QCheckBox *collectionBox(const QDialog &dialog)
	{
		for (QCheckBox *b : dialog.findChildren<QCheckBox *>())
			if (b->text().contains(QStringLiteral("company collection")))
				return b;
		return nullptr;
	}

	private slots:
		void initTestCase()
		{
			QVERIFY(m_dir.isValid());
			m_project = QDir(m_dir.path()).filePath(QStringLiteral("Versuch 1.epr"));
			QFile f(m_project);
			QVERIFY(f.open(QIODevice::WriteOnly));
			f.write("EP11");
			f.close();
		}

		void targetAndArguments()
		{
			using D = SplanImportDialog;
			const QString target = D::defaultTarget(m_project, D::Kind::Epr);
			QCOMPARE(target, QDir(m_dir.path()).filePath(QStringLiteral("QET/Versuch_1.qet")));
			const QStringList args = D::arguments(QStringLiteral("C:/t/epr_nach_qet.py"), m_project, target,
							      true, D::Kind::Epr);
			QCOMPARE(args, (QStringList{QStringLiteral("-u"),
						    QDir::toNativeSeparators(QStringLiteral("C:/t/epr_nach_qet.py")),
						    QDir::toNativeSeparators(m_project), QDir::toNativeSeparators(target),
						    QStringLiteral("--pdf")}));
				// no comparison with an original PDF, even when one lies next to the project
			QFile pdf(QDir(m_dir.path()).filePath(QStringLiteral("Versuch 1.pdf")));
			QVERIFY(pdf.open(QIODevice::WriteOnly));
			pdf.close();
			QVERIFY(!D::arguments(QStringLiteral("s.py"), m_project, target, true, D::Kind::Epr)
					 .contains(QStringLiteral("--vergleich")));
			QVERIFY(!D::arguments(QStringLiteral("s.py"), m_project, target, false, D::Kind::Epr)
					 .contains(QStringLiteral("--pdf")));
			QCOMPARE(D::arguments(QStringLiteral("s.py"), m_project, target, false, D::Kind::Epr, true).last(),
				 QStringLiteral("--collection"));
		}

		void progressSteps()
		{
			using D = SplanImportDialog;
			int percent = 0;
			const QString read = D::progressText(QStringLiteral("FORTSCHRITT 2 lesen"), &percent, D::Kind::Epr);
			QCOMPARE(percent, 2);
			QVERIFY(read.contains(QStringLiteral("Elektroplanung")));
			QVERIFY(!D::progressText(QStringLiteral("FORTSCHRITT 40 blatt"), &percent, D::Kind::Epr).isEmpty());
			QVERIFY(D::progressText(QStringLiteral("FORTSCHRITT 40 blatt"), nullptr, D::Kind::Epr)
				!= D::progressText(QStringLiteral("FORTSCHRITT 40 blatt"), nullptr, D::Kind::Splan));
			QVERIFY(D::progressText(QStringLiteral("Blätter 13, Symbole 109"), &percent, D::Kind::Epr).isEmpty());
			QCOMPARE(D::resultFromOutput(QStringLiteral("FORTSCHRITT 100 fertig\nfertig: C:/a/b.qet\n")),
				 QStringLiteral("C:/a/b.qet"));
		}

		void findsTheProgram()
		{
			qputenv("QET_EPR_IMPORT", QByteArray(QET_EPR_SCRIPT));
			const QString found = SplanImportDialog::findScript(QCoreApplication::applicationDirPath(),
									    SplanImportDialog::Kind::Epr);
			QCOMPARE(QFileInfo(found).fileName(), QStringLiteral("epr_nach_qet.py"));
			QVERIFY(QFileInfo(found).isFile());
		}

		void dialogTakesTheFile()
		{
			qputenv("QET_EPR_IMPORT", QByteArray(QET_EPR_SCRIPT));
			SplanImportDialog dialog(QetAppTest::editor(), SplanImportDialog::Kind::Epr);
			QCOMPARE(dialog.windowTitle(), QStringLiteral("Import an Elektroplanung project"));
			const QList<QLineEdit *> edits = dialog.findChildren<QLineEdit *>();
			QVERIFY(edits.size() >= 2);
			dialog.setSource(m_project);
			QCOMPARE(QDir::fromNativeSeparators(edits.at(1)->text()),
				 SplanImportDialog::defaultTarget(m_project, SplanImportDialog::Kind::Epr));
			QPushButton *start = nullptr;
			for (QPushButton *b : dialog.findChildren<QPushButton *>())
				if (b->text() == QStringLiteral("Import")) start = b;
			QVERIFY(start);
			QVERIFY(start->isEnabled());
			dialog.setSource(QDir(m_dir.path()).filePath(QStringLiteral("fehlt.epr")));
			QVERIFY(!start->isEnabled());

			const QString shot = qEnvironmentVariable("QET_EPR_SCREENSHOT");
			if (!shot.isEmpty()) {
				dialog.setSource(m_project);
				dialog.show();
				QCoreApplication::processEvents();
				QVERIFY(dialog.grab().save(shot));
			}
		}

		void elementsOnlyInTheProjectByDefault()
		{
			QSettings().remove(QStringLiteral("eprimport/keep_elements"));
			{
				SplanImportDialog dialog(QetAppTest::editor(), SplanImportDialog::Kind::Epr);
				QCheckBox *keep = collectionBox(dialog);
				QVERIFY(keep);
				QVERIFY(keep->text().contains(QStringLiteral("Elektroplanung")));
				QVERIFY(!keep->isChecked());
			}
			QSettings().setValue(QStringLiteral("eprimport/keep_elements"), true);
			{
				SplanImportDialog dialog(QetAppTest::editor(), SplanImportDialog::Kind::Epr);
				QVERIFY(collectionBox(dialog)->isChecked());
			}
			QSettings().remove(QStringLiteral("eprimport/keep_elements"));
		}

		void consentNotice()
		{
			std::unique_ptr<QDialog> notice(ImportConsent::dialog(
						QetAppTest::editor(), ImportConsent::Source::Epr));
			QVERIFY(notice->windowTitle().contains(QStringLiteral("Elektroplanung")));
			QVERIFY(ImportConsent::text(ImportConsent::Source::Epr).contains(QStringLiteral(".epr")));
			QPushButton *import = notice->findChild<QPushButton *>(
						QStringLiteral("import_consent_accept"));
			QVERIFY(import);
			QVERIFY(!import->isEnabled());
			const QList<QCheckBox *> boxes = notice->findChildren<QCheckBox *>();
			QCOMPARE(boxes.size(), 1);
			boxes.first()->setChecked(true);
			QVERIFY(import->isEnabled());
		}

		void menuHasTheCommand()
		{
			QETDiagramEditor *e = QetAppTest::editor();
			QVERIFY(e);
			QAction *a = e->findChild<QAction *>(QStringLiteral("import_epr"));
			QVERIFY(a);
			QVERIFY(a->text().contains(QStringLiteral(".epr")));
		}
};

int main(int argc, char **argv)
{
	return QetAppTest::run<TestEprImportDialog>(argc, argv);
}
#include "tst_eprimportdialog.moc"
