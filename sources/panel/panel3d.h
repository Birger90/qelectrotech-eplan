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
#ifndef PANEL3D_H
#define PANEL3D_H

#include "panelstep.h"

#include <QByteArray>
#include <QColor>
#include <QCoreApplication>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QVector3D>

class Diagram;
class Element;

/**
	@brief One body of the 3D scene: a box or a STEP mesh placed in
	millimetres (x right, y up, z out of the mounting surface), with the
	drawing item it stands for so a click selects that item on the folio.
*/
struct Panel3DBody
{
		/// what the body stands for; new kinds go at the end
	enum Kind {Surface, DinRail, Duct, Device, CProfile, Enclosure, Other};

	Kind kind = Other;
	QVector3D min, max;             ///< box, or where the mesh is fitted
	QColor colour;
	float opacity = 1.0f;           ///< below 1: drawn see-through (an enclosure)
	PanelMesh mesh;                 ///< empty: draw the box
	QVector3D mesh_offset;          ///< added to the mesh vertices
	QList<QVector3D> holes;         ///< hole centres on the top face of a surface
	QList<float> hole_radius;
	QPointer<QObject> item;         ///< the QetShapeItem or Element
	QString name;
	bool door = false;              ///< on the door: turns with it about its hinge
};

/**
	@brief The 3D scene of the cabinet layout of a folio and its export as
	glTF: the bodies made from the sizes of the surfaces, rails, ducts and
	devices, a STEP model where the layout names one (information
	step_file of a device, or the part's model), and the enclosure.
	Panel3DDialog shows them.
*/
class Panel3D
{
	Q_DECLARE_TR_FUNCTIONS(Panel3D)

	public:
			/// the element information holding the path of a device's STEP model
		static QString modelKey();
			/// the depth a device without one is shown with
		static constexpr double kDefaultDepthMm = 60;

			/// the bodies of every mounting surface of @p diagram, side by
			/// side; @p notes collects what could not be shown as it is.
			/// @p enclosure: with the enclosure around the mounting plate
			/// (the 3D view and the script API show it; upstream's build has
			/// none, so the default is without);
			/// @p door_angle: its door open by so many degrees (0 closed),
			/// turned outwards about its hinge on the left edge
		static QList<Panel3DBody> build(Diagram *diagram, QStringList *notes = nullptr,
										bool enclosure = false, double door_angle = 0);
			/// the STEP file of @p element, made absolute against the
			/// folder of its project; empty if it has none
		static QString modelPath(Element *element);

			/// the twelve triangles of a box
		static PanelMesh boxMesh(const QVector3D &lo, const QVector3D &hi);
			/// @p mesh turned so its extents match the box best and moved into
			/// it: centred in x and y, its back on the bottom of the box (a
			/// box without depth keeps the depth of the mesh)
		static PanelMesh fitMesh(const PanelMesh &mesh, const QVector3D &lo, const QVector3D &hi);

			/// the scene as binary glTF 2.0, in metres with y up
		static QByteArray glb(const QList<Panel3DBody> &bodies);
		static bool writeGlb(const QList<Panel3DBody> &bodies, const QString &path,
							 QString *error = nullptr);
};

#endif // PANEL3D_H
