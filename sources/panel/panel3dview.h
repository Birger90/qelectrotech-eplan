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
#ifndef PANEL3DVIEW_H
#define PANEL3DVIEW_H

#include "panel3d.h"

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QPointer>
#include <QVector3D>

#ifdef QET_WITH_OPENGL
#include <QOpenGLWidget>
#else
#include <QWidget>
#endif

class Diagram;
class QLabel;
class QPainter;

#ifdef QET_WITH_OPENGL
using Panel3DBase = QOpenGLWidget;
#else
using Panel3DBase = QWidget;
#endif

/**
	@brief The 3D view of the cabinet layout of one folio: surfaces as
	plates with their holes, DIN rails, ducts and devices as boxes from
	their sizes -- or the manufacturer's STEP model when the part names
	one. Drag to turn, right drag to move, wheel to zoom.

	Drawn with OpenGL 1.1 (any Windows graphics driver): a dark, slightly
	graded background, a key and a fill light with a soft gloss, a floor
	with a soft contact shadow under the enclosure, edges on the boxes,
	the see-through enclosure from back to front, 4x multisampling when
	the driver has it. Each body is compiled once into a display list.
*/
class Panel3DWidget : public Panel3DBase
{
	Q_OBJECT

	public:
		explicit Panel3DWidget(QWidget *parent = nullptr);
		~Panel3DWidget() override;
			/// @p keep_view: leave the camera where it is (door turned)
		void setBodies(const QList<Panel3DBody> &bodies, bool keep_view = false);
		QList<Panel3DBody> bodies() const {return m_bodies;}
		void viewFit();
		void viewFront();
		void viewTop();
		void viewIso();
		void viewLeft();
		void viewRight();
			/// the scene drawn into a picture of @p size, seen from @p view
			/// ("iso", "front", "top", "left", "right"), without a window
		static QImage render(const QList<Panel3DBody> &bodies, const QSize &size,
							 const QString &view = QStringLiteral("iso"));

	signals:
		void picked(QObject *item);

	protected:
#ifdef QET_WITH_OPENGL
		void initializeGL() override;
		void resizeGL(int w, int h) override;
		void paintGL() override;
#endif
		void mousePressEvent(QMouseEvent *event) override;
		void mouseMoveEvent(QMouseEvent *event) override;
		void mouseReleaseEvent(QMouseEvent *event) override;
		void wheelEvent(QWheelEvent *event) override;

	private:
		void fit();
		int pick(const QPoint &pos) const;
			/// the scene painted with QPainter (upstream's way, no OpenGL):
			/// for pictures where OpenGL is not there (a server, a test)
		void paintScene(QPainter &painter, const QSize &size) const;
		static QImage paintedPicture(const QList<Panel3DBody> &bodies, const QSize &size, const QString &view);

		QList<Panel3DBody> m_bodies;
		QVector3D m_centre;
		float m_distance = 2000, m_yaw = -25, m_pitch = 20;
		QVector3D m_pan;
		QPoint m_last, m_press;
		int m_selected = -1;
		QVector3D m_lo, m_hi;            ///< extent of the scene
		unsigned int m_lists = 0;        ///< display lists, one per body (GLuint)
		int m_list_count = 0;
		bool m_lists_dirty = true;
};

/**
	@brief The window around the 3D view, with the standard view points
	and a line saying what was read.
*/
class Panel3DDialog : public QDialog
{
	Q_OBJECT

	public:
		explicit Panel3DDialog(Diagram *diagram, QWidget *parent = nullptr);
		Panel3DWidget *view() const {return m_view;}

	private:
		void reload();

		QPointer<Diagram> m_diagram;
		Panel3DWidget *m_view = nullptr;
		QLabel *m_status = nullptr;
		class QCheckBox *m_enclosure = nullptr;
		class QSlider *m_door = nullptr;
		QLabel *m_door_label = nullptr;
};

#endif // PANEL3DVIEW_H
