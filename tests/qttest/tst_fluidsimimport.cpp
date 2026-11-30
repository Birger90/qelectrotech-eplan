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
#include "import/fluidsim/fluidsimimport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

/**
	File > Import FluidSIM circuit runs the Python program next to
	QElectroTech (fluidsim_plan.py): what it is given and how its answer is
	read. The import itself has its own tests
	(tools/fluidsim_import/test_fluidsim_import.py).
*/
class tst_FluidSimImport : public QObject
{
	Q_OBJECT

	private slots:
		void scriptInTheSourceTree()
		{
			qunsetenv("QET_FLUIDSIM_IMPORT");
			QTemporaryDir dir;
			QVERIFY(dir.isValid());
			const QString script = dir.filePath("tools/fluidsim_import/fluidsim_plan.py");
			QDir().mkpath(QFileInfo(script).absolutePath());
			QFile f(script);
			QVERIFY(f.open(QIODevice::WriteOnly));
			f.close();
			QDir(dir.path()).mkpath("build");
			QCOMPARE(FluidSimImport::findScript(dir.filePath("build")), QDir::cleanPath(script));
		}

			/// --stop-on-eof: Cancel closes the program's input, which ends it
			/// with its QElectroTech runs and temporary folders
		void arguments()
		{
			const QStringList args = FluidSimImport::arguments(
				"/opt/qet/fluidsim_import/fluidsim_plan.py",
				{"/data/a.circ", "/data/b.circ"}, "/data/out.qet", "/opt/qet/qelectrotech");
			QCOMPARE(args.size(), 8);
			QCOMPARE(args.at(0), QStringLiteral("-u"));
			QCOMPARE(QDir::fromNativeSeparators(args.at(1)),
				 QStringLiteral("/opt/qet/fluidsim_import/fluidsim_plan.py"));
			QCOMPARE(QDir::fromNativeSeparators(args.at(2)), QStringLiteral("/data/a.circ"));
			QCOMPARE(QDir::fromNativeSeparators(args.at(4)), QStringLiteral("/data/out.qet"));
			QCOMPARE(args.at(5), QStringLiteral("--qet"));
			QCOMPARE(QDir::fromNativeSeparators(args.at(6)), QStringLiteral("/opt/qet/qelectrotech"));
			QCOMPARE(args.at(7), QStringLiteral("--stop-on-eof"));
		}

		void resultIsTheLastDoneLine()
		{
			const QString out = QStringLiteral(
				"/data/out.qet: 1 Blatt/Blätter, 6 Bauteile\n"
				"fertig: /data/first.qet\n"
				"fertig: /data/out.qet  \r\n");
			QCOMPARE(FluidSimImport::resultFromOutput(out), QStringLiteral("/data/out.qet"));
			QVERIFY(FluidSimImport::resultFromOutput("abgebrochen").isEmpty());
		}
};

QTEST_MAIN(tst_FluidSimImport)
#include "tst_fluidsimimport.moc"
