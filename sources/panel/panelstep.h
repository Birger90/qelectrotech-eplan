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
#ifndef PANELSTEP_H
#define PANELSTEP_H

#include <QColor>
#include <QString>
#include <QStringList>
#include <functional>
#include <QVector>
#include <QVector3D>

/**
	@brief A triangle mesh in millimetres, read from a STEP file, for the
	3D view of a cabinet layout (manufacturer models of enclosures,
	mounting plates and devices).
*/
struct PanelMesh
{
	QVector<QVector3D> vertices;   ///< three per triangle
	QVector<QVector3D> normals;    ///< one per vertex
	QVector<QColor> colors;        ///< one per vertex, or empty: the body's colour
	QVector3D min, max;            ///< bounding box
	bool isEmpty() const {return vertices.isEmpty();}
};

/**
	@brief Reads STEP files with Open CASCADE (when QElectroTech is built
	with it) and keeps the meshes it made, so a model used ten times is
	read once.
*/
class PanelStep
{
	public:
		static bool available();
		static PanelMesh load(const QString &path, QString *error = nullptr);
		static QString findModel(const QString &reference, const QString &manufacturer = QString());
		static QStringList modelDirs();
		static double thinnestSide(const QString &path);
		static QVector3D size(const QString &path);

			/// Mesh files the viewer reads besides STEP and .e3d: binary
			/// or text STL and binary glTF 2.0 (.glb), in millimetres
		static QStringList meshSuffixes();
		static PanelMesh readStl(const QByteArray &data, QString *error = nullptr);
		static PanelMesh readGlb(const QByteArray &data, QString *error = nullptr);

			/// Where a simplified mesh made for @p path is kept (the
			/// add-on mesh cache): asked before a model is read, so a
			/// STEP file keeps its place and its mesh is not made again
		using MeshResolver = std::function<QString(const QString &path)>;
		static void setMeshResolver(MeshResolver resolver);
			/// forget the mesh kept for @p path (a new one was made)
		static void forget(const QString &path);
};

#endif // PANELSTEP_H
