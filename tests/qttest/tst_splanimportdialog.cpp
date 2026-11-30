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
// File > Import sPlan schematic: the notice before the import (ImportConsent)
// and the box that keeps the device boxes in the company collection; without
// it the elements live only in the project. The translation itself
// (tools/splan_import) has its own tests.

#include "import/importconsent.h"
#include "import/splan/splanimportdialog.h"
#include "qetapptest.h"

#include <QCheckBox>
#include <QDialog>
#include <QPushButton>

#include <memory>

class TestSplanImportDialog : public QObject
{
	Q_OBJECT

	/// the "Keep the elements … in the company collection" box of @p dialog
	static QCheckBox *collectionBox(const QDialog &dialog)
	{
		for (QCheckBox *b : dialog.findChildren<QCheckBox *>())
			if (b->text().contains(QStringLiteral("company collection")))
				return b;
		return nullptr;
	}

	private slots:
		void elementsOnlyInTheProjectByDefault()
		{
			using D = SplanImportDialog;
			const QString schematic = QStringLiteral("plan.spl8");
			const QStringList plain = D::arguments(QStringLiteral("s.py"), schematic,
							       QStringLiteral("t.qet"), false, D::Kind::Splan);
			QVERIFY(!plain.contains(QStringLiteral("--collection")));
			QCOMPARE(D::arguments(QStringLiteral("s.py"), schematic, QStringLiteral("t.qet"), false,
					      D::Kind::Splan, true).last(),
				 QStringLiteral("--collection"));

				// the box is off unless it was ticked last time
			QSettings().remove(QStringLiteral("splanimport/keep_elements"));
			{
				SplanImportDialog dialog(QetAppTest::editor());
				QCheckBox *keep = collectionBox(dialog);
				QVERIFY(keep);
				QVERIFY(!keep->isChecked());
			}
			QSettings().setValue(QStringLiteral("splanimport/keep_elements"), true);
			{
				SplanImportDialog dialog(QetAppTest::editor());
				QVERIFY(collectionBox(dialog)->isChecked());
			}
			QSettings().remove(QStringLiteral("splanimport/keep_elements"));
		}

		void consentNotice()
		{
				// built, not shown: Import only after the box is ticked
			std::unique_ptr<QDialog> notice(ImportConsent::dialog(
						QetAppTest::editor(), ImportConsent::Source::Splan));
			QCOMPARE(notice->windowTitle(), ImportConsent::title(ImportConsent::Source::Splan));
			QVERIFY(notice->windowTitle().contains(QStringLiteral("sPlan")));
			QVERIFY(ImportConsent::text(ImportConsent::Source::Splan)
				.contains(QStringLiteral("publish or redistribute")));
			QPushButton *import = nullptr;
			for (QPushButton *b : notice->findChildren<QPushButton *>())
				if (b->text() == QStringLiteral("Import")) import = b;
			QVERIFY(import);
			QVERIFY(!import->isEnabled());
			const QList<QCheckBox *> boxes = notice->findChildren<QCheckBox *>();
			QCOMPARE(boxes.size(), 1);
			boxes.first()->setChecked(true);
			QVERIFY(import->isEnabled());
			boxes.first()->setChecked(false);
			QVERIFY(!import->isEnabled());
		}

		void menuHasTheCommand()
		{
			QETDiagramEditor *e = QetAppTest::editor();
			QVERIFY(e);
			QAction *a = e->findChild<QAction *>(QStringLiteral("import_splan"));
			QVERIFY(a);
			QVERIFY(a->text().contains(QStringLiteral("sPlan")));
		}
};

int main(int argc, char **argv)
{
	return QetAppTest::run<TestSplanImportDialog>(argc, argv);
}
#include "tst_splanimportdialog.moc"
