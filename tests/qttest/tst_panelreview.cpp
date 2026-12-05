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
#include "qetapptest.h"

#include "panel/panel3dview.h"
#include "panel/panelclimate.h"
#include "panel/paneldata.h"
#include "qetgraphicsitem/element.h"
#include "qetproject.h"
#include "scripting/qetscriptapi.h"

#include <QDomDocument>
#include <QFile>
#include <QTemporaryDir>
#include <QVector3D>

/**
	The cabinet layout fixes taken over from the review of its upstream
	pull requests: a power loss of 0 W is a value, a glTF export without
	a mounting surface is refused, and a model fitted into its box keeps
	its triangles facing outwards.
*/
class TstPanelReview : public QObject
{
	Q_OBJECT

	private slots:
			/// k = 3.85 is the default now (EN ISO 6946, as upstream); a
			/// surface the fork saved before keeps the 5.5 it had then
		void climateDefaultAndOldProjects()
		{
			QCOMPARE(PanelClimateSettings().k, 3.85);
			auto read = [](const char *xml) {
				QDomDocument doc;
				doc.setContent(QByteArray(xml));
				return PanelData::fromXml(doc.documentElement());
			};
				// the fork before: "machined", no <climate> (default 5.5)
			QCOMPARE(read("<panel role=\"surface\" mm_per_unit=\"1\" machined=\"1\"/>").climate.k, 5.5);
				// upstream: no "machined", no <climate> (default 3.85)
			QCOMPARE(read("<panel role=\"surface\" mm_per_unit=\"1\"/>").climate.k, 3.85);
				// a value saved is kept
			QCOMPARE(read("<panel role=\"surface\" machined=\"1\"><climate k=\"4.5\"/></panel>").climate.k, 4.5);
				// written now: always with <climate>, so it reads back the same
			PanelData d = PanelData::defaults(PanelData::Surface);
			QDomDocument doc;
			const QDomElement e = d.toXml(doc);
			QVERIFY(!e.firstChildElement(QStringLiteral("climate")).isNull());
			QCOMPARE(PanelData::fromXml(e).climate.k, 3.85);
		}

		/// power_loss_w "0" is a value of its own, an empty one is none
		void zeroPowerLossIsAValue()
		{
			QETProject project(QFINDTESTDATA("fixtures/qet_bug_repro_resaved.qet"));
			QCOMPARE(project.state(), QETProject::Ok);
			QetScriptApi api(&project);
			const QString uuid = api.addElement(0, QStringLiteral("embed://import/probe/v2_fuse.elmt"), 400, 300);
			QVERIFY(!uuid.isEmpty());
			Element *element = nullptr;
			for (Element *e : project.diagrams().at(0)->elements())
				if (e->uuid().toString() == uuid || e->uuid().toString(QUuid::WithoutBraces) == uuid) element = e;
			QVERIFY(element);

			double watts = -1;
			QVERIFY(!PanelClimate::powerLoss(element, false, &watts));
			QVERIFY(api.setElementInfo(0, uuid, QStringLiteral("power_loss_w"), QStringLiteral("0")));
			QVERIFY(PanelClimate::powerLoss(element, false, &watts));
			QCOMPARE(watts, 0.0);
			QVERIFY(api.setElementInfo(0, uuid, QStringLiteral("power_loss_w"), QStringLiteral("2,5")));
			QVERIFY(PanelClimate::powerLoss(element, false, &watts));
			QCOMPARE(watts, 2.5);

				// a device with 0 W of its own counts as known
			PanelClimate c;
			PanelClimate::Device known;
			known.own = true;
			known.watts = 0;
			known.source = QStringLiteral("layout");
			PanelClimate::Device unknown;
			c.devices << known << unknown;
			c.evaluate();
			QCOMPARE(c.without_loss, 1);
			QCOMPARE(c.device_w, 0.0);
		}

		/// glTF 2.0 does not allow a scene without nodes: no file
		void emptyGlbRefused()
		{
			QTemporaryDir dir;
			QVERIFY(dir.isValid());
			const QString path = dir.filePath(QStringLiteral("empty.glb"));
			QString error;
			QVERIFY(!Panel3D::writeGlb({}, path, &error));
			QVERIFY(!error.isEmpty());
			QVERIFY(!QFile::exists(path));
		}

		/// a model whose axes are swapped to fit its box (an odd order
		/// together with the x flip: a rotation) keeps its winding
		void fitMeshKeepsWinding()
		{
			PanelMesh in;
			in.vertices = {QVector3D(0, 0, 0), QVector3D(10, 0, 0), QVector3D(0, 20, 0)};
			in.normals = {QVector3D(0, 0, 1), QVector3D(0, 0, 1), QVector3D(0, 0, 1)};
			in.min = QVector3D(0, 0, 0);
			in.max = QVector3D(10, 20, 0);
				// 20 wide and 10 high: x and y change places
			const PanelMesh out = Panel3D::fitMesh(in, QVector3D(0, 0, 0), QVector3D(20, 10, 0));
			QCOMPARE(out.vertices.size(), 3);
			QCOMPARE(out.normals.size(), 3);
			QVERIFY(qAbs((out.max - out.min).x() - 20) < 0.01f);
			const QVector3D face = QVector3D::crossProduct(out.vertices.at(1) - out.vertices.at(0),
														   out.vertices.at(2) - out.vertices.at(0));
				// the triangle still turns the way its normal points
			QVERIFY(QVector3D::dotProduct(face, out.normals.at(0)) > 0);
		}

		/// upstream bebf4fd64: when another axis order fits only about as
		/// well, the order of the file wins -- a motor protection breaker,
		/// 45 x 97.4 x 96.9 in its file, laid out as 45 x 96.9, stays
		/// upright instead of tipping onto its back for 0.5 mm
		void fitMeshKeepsTheFileOrderOnANearTie()
		{
			PanelMesh in;
			in.vertices = {QVector3D(0, 0, 0), QVector3D(45, 0, 0), QVector3D(45, 97.4f, 96.9f)};
			in.normals = {QVector3D(0, 0, 1), QVector3D(0, 0, 1), QVector3D(0, 0, 1)};
			in.min = QVector3D(0, 0, 0);
			in.max = QVector3D(45, 97.4f, 96.9f);
			const PanelMesh out = Panel3D::fitMesh(in, QVector3D(0, 0, 0), QVector3D(45, 96.9f, 0));
			const QVector3D got = out.max - out.min;
			QVERIFY(qAbs(got.x() - 45) < 0.01f);
			QVERIFY(qAbs(got.y() - 97.4f) < 0.01f);
			QVERIFY(qAbs(got.z() - 96.9f) < 0.01f);
		}
};

QET_APP_TEST_MAIN(TstPanelReview)
#include "tst_panelreview.moc"
