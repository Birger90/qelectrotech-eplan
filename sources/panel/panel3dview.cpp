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
#include "panel3dview.h"

#include "panellayout.h"
#include "../diagram.h"
#include "../qetproject.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QFileInfo>
#include <QGraphicsView>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSurfaceFormat>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>

#ifdef QET_WITH_OPENGL
#include <QOpenGLContext>
#include <QOpenGLFunctions_1_1>
#include <QOpenGLVersionFunctionsFactory>
#endif

#include <algorithm>
#include <cmath>
#include <array>

namespace {

QMatrix4x4 projection(int w, int h, float distance)
{
	QMatrix4x4 m;
	m.perspective(35.0f, h > 0 ? float(w) / float(h) : 1.0f,
				  qMax(1.0f, distance / 100.0f), distance * 20.0f);
	return m;
}

QMatrix4x4 modelView(const QVector3D &centre, const QVector3D &pan,
					 float distance, float yaw, float pitch)
{
	QMatrix4x4 m;
	m.translate(0, 0, -distance);
	m.rotate(pitch, 1, 0, 0);
	m.rotate(yaw, 0, 1, 0);
		// model: x right, y up, z out of the surface (towards the viewer)
	m.translate(-(centre + pan));
	return m;
}

	/// ray / box test (slab method), returns the distance or -1
float hitBox(const QVector3D &o, const QVector3D &d, const QVector3D &lo, const QVector3D &hi)
{
	float t0 = -1e30f, t1 = 1e30f;
	for (int i = 0; i < 3; ++i) {
		if (qAbs(d[i]) < 1e-9f) {
			if (o[i] < lo[i] || o[i] > hi[i]) return -1;
			continue;
		}
		float a = (lo[i] - o[i]) / d[i], b = (hi[i] - o[i]) / d[i];
		if (a > b) std::swap(a, b);
		t0 = qMax(t0, a);
		t1 = qMin(t1, b);
		if (t0 > t1) return -1;
	}
	return t1 < 0 ? -1 : qMax(t0, 0.0f);
}
} // namespace

Panel3DWidget::Panel3DWidget(QWidget *parent) :
	Panel3DBase(parent)
{
	setMinimumSize(480, 360);
	setFocusPolicy(Qt::StrongFocus);
#ifdef QET_WITH_OPENGL
		// smooth edges where the driver can (it falls back to none)
	QSurfaceFormat f = format();
	f.setSamples(4);
	f.setDepthBufferSize(24);
	setFormat(f);
#endif
		// the standard views on top, how to move below, over the picture
	auto *bar = new QHBoxLayout;
	bar->setSpacing(4);
	bar->addStretch();
	auto view = [&](const QString &text, const QString &tip, void (Panel3DWidget::*slot)()) {
		auto *b = new QToolButton(this);
		b->setText(text);
		b->setToolTip(tip);
		b->setCursor(Qt::PointingHandCursor);
		b->setFocusPolicy(Qt::NoFocus);
		connect(b, &QToolButton::clicked, this, slot);
		bar->addWidget(b);
	};
	view(tr("Iso"), tr("Isometric view"), &Panel3DWidget::viewIso);
	view(tr("Front"), tr("View from the front"), &Panel3DWidget::viewFront);
	view(tr("Top"), tr("View from above"), &Panel3DWidget::viewTop);
	view(tr("Left"), tr("View from the left"), &Panel3DWidget::viewLeft);
	view(tr("Right"), tr("View from the right"), &Panel3DWidget::viewRight);
	view(tr("Fit"), tr("Show the whole scene"), &Panel3DWidget::viewFit);
	auto *hint = new QLabel(tr("Drag: turn · right drag: move · wheel: zoom · click: select"), this);
	hint->setAttribute(Qt::WA_TransparentForMouseEvents);
	auto *box = new QVBoxLayout(this);
	box->setContentsMargins(10, 8, 10, 8);
	box->addLayout(bar);
	box->addStretch();
	box->addWidget(hint, 0, Qt::AlignLeft);
	setStyleSheet(QStringLiteral(
		"QToolButton {color: #e6e8eb; background: rgba(255, 255, 255, 22); border: 1px solid rgba(255, 255, 255, 45);"
		" border-radius: 4px; padding: 3px 9px;}"
		"QToolButton:hover {background: rgba(255, 255, 255, 55);}"
		"QToolButton:pressed {background: rgba(255, 255, 255, 80);}"
		"QLabel {color: rgba(225, 228, 232, 165); background: transparent;}"));
}

Panel3DWidget::~Panel3DWidget()
{
#ifdef QET_WITH_OPENGL
	if (m_lists && context()) {
		makeCurrent();
		if (auto *gl = QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_1_1>(context()))
			gl->glDeleteLists(m_lists, m_list_count);
		doneCurrent();
	}
#endif
}

void Panel3DWidget::setBodies(const QList<Panel3DBody> &bodies, bool keep_view)
{
	m_bodies = bodies;
	m_selected = -1;
	m_lists_dirty = true;
	if (!keep_view) fit();
	update();
}

void Panel3DWidget::fit()
{
	QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
	for (const Panel3DBody &b : m_bodies)
		for (int k = 0; k < 3; ++k) {lo[k] = qMin(lo[k], b.min[k]); hi[k] = qMax(hi[k], b.max[k]);}
	if (m_bodies.isEmpty()) {lo = QVector3D(0, 0, 0); hi = QVector3D(600, 400, 100);}
	m_lo = lo;
	m_hi = hi;
	m_centre = (lo + hi) / 2;
	m_pan = QVector3D();
	m_distance = qMax(200.0f, (hi - lo).length() * 1.6f);
}

void Panel3DWidget::viewFit()   {fit(); update();}

void Panel3DWidget::viewFront() {m_yaw = 0; m_pitch = 0; fit(); update();}
void Panel3DWidget::viewTop()   {m_yaw = 0; m_pitch = 89; fit(); update();}
void Panel3DWidget::viewIso()   {m_yaw = -25; m_pitch = 20; fit(); update();}
void Panel3DWidget::viewLeft()  {m_yaw = 90; m_pitch = 0; fit(); update();}
void Panel3DWidget::viewRight() {m_yaw = -90; m_pitch = 0; fit(); update();}

QImage Panel3DWidget::render(const QList<Panel3DBody> &bodies, const QSize &size, const QString &view)
{
		// without OpenGL (a server, the offscreen platform): painted the
		// way upstream's view paints, so a picture is there all the same
	bool gl = false;
#ifdef QET_WITH_OPENGL
	{
		QOpenGLContext context;
		gl = context.create();
	}
#endif
	if (!gl) return paintedPicture(bodies, size, view);
	Panel3DWidget w;
	w.setAttribute(Qt::WA_DontShowOnScreen);
	w.setMinimumSize(1, 1);
	w.resize(size);
	w.setBodies(bodies);
	if (view == QLatin1String("front")) w.viewFront();
	else if (view == QLatin1String("top")) w.viewTop();
	else if (view == QLatin1String("left")) w.viewLeft();
	else if (view == QLatin1String("right")) w.viewRight();
	else w.viewIso();
	w.show();
	QCoreApplication::processEvents();
	const QImage image = w.grab().toImage();
	w.hide();
		// a context, but nothing drawn (a virtual X server): one colour
		// all over -- then the painted picture
	const QRgb first = image.isNull() ? 0 : image.pixel(0, 0);
	bool plain = !image.isNull();
	for (int y = 0; plain && y < image.height(); y += qMax(1, image.height() / 16))
		for (int x = 0; plain && x < image.width(); x += qMax(1, image.width() / 16))
			plain = image.pixel(x, y) == first;
		// both pictures have a dark background: a light corner is the
		// empty widget, OpenGL drew nothing
	const bool light_corner = !image.isNull() && QColor(first).lightness() > 160;
	bool valid = true;
#ifdef QET_WITH_OPENGL
	valid = w.isValid();
#endif
	return plain || light_corner || !valid || image.isNull() ? paintedPicture(bodies, size, view) : image;
}

QImage Panel3DWidget::paintedPicture(const QList<Panel3DBody> &bodies, const QSize &size, const QString &view)
{
	Panel3DWidget w;
	w.resize(size);
	w.setBodies(bodies);
	if (view == QLatin1String("front")) w.viewFront();
	else if (view == QLatin1String("top")) w.viewTop();
	else if (view == QLatin1String("left")) w.viewLeft();
	else if (view == QLatin1String("right")) w.viewRight();
	else w.viewIso();
	QImage image(size, QImage::Format_ARGB32_Premultiplied);
	QPainter painter(&image);
	w.paintScene(painter, size);
	return image;
}

void Panel3DWidget::mousePressEvent(QMouseEvent *event)
{
	m_last = m_press = event->position().toPoint();
}

void Panel3DWidget::mouseMoveEvent(QMouseEvent *event)
{
	const QPoint p = event->position().toPoint();
	const QPoint d = p - m_last;
	m_last = p;
	if (event->buttons() & Qt::LeftButton) {
		m_yaw += d.x() * 0.4f;
		m_pitch = qBound(-89.0f, m_pitch + d.y() * 0.4f, 89.0f);
		update();
	} else if (event->buttons() & (Qt::RightButton | Qt::MiddleButton)) {
			// move in the view plane: undo the view rotation
		QMatrix4x4 r;
		r.rotate(-m_yaw, 0, 1, 0);
		r.rotate(-m_pitch, 1, 0, 0);
		const float s = m_distance / qMax(1, height()) * 0.7f;
		m_pan += r.map(QVector3D(-d.x() * s, d.y() * s, 0));
		update();
	}
}

void Panel3DWidget::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() != Qt::LeftButton) return;
	if ((event->position().toPoint() - m_press).manhattanLength() > 3) return;
	m_selected = pick(event->position().toPoint());
	update();
	emit picked(m_selected >= 0 ? m_bodies.at(m_selected).item.data() : nullptr);
}

void Panel3DWidget::wheelEvent(QWheelEvent *event)
{
	const float steps = event->angleDelta().y() / 120.0f;
	m_distance = qBound(20.0f, m_distance * float(qPow(0.85, steps)), 50000.0f);
	update();
}

int Panel3DWidget::pick(const QPoint &pos) const
{
	const QMatrix4x4 mvp = projection(width(), height(), m_distance)
						   * modelView(m_centre, m_pan, m_distance, m_yaw, m_pitch);
	const QMatrix4x4 inv = mvp.inverted();
	const float x = 2.0f * pos.x() / qMax(1, width()) - 1.0f;
	const float y = 1.0f - 2.0f * pos.y() / qMax(1, height());
	const QVector3D a = inv.map(QVector3D(x, y, -1));
	const QVector3D b = inv.map(QVector3D(x, y, 1));
	const QVector3D dir = (b - a).normalized();
	int best = -1;
	float best_t = 1e30f;
	for (int i = 0; i < m_bodies.size(); ++i) {
		if (!m_bodies.at(i).item) continue;
		const float t = hitBox(a, dir, m_bodies.at(i).min, m_bodies.at(i).max);
			// the surface lies under everything: only pick it when nothing else is hit
		const float bias = m_bodies.at(i).holes.isEmpty() ? 0 : 1e6f;
		if (t >= 0 && t + bias < best_t) {best_t = t + bias; best = i;}
	}
	return best;
}

#ifdef QET_WITH_OPENGL

	// not in every gl.h of OpenGL 1.1; drivers that lack them ignore them
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif
#ifndef GL_LIGHT_MODEL_COLOR_CONTROL
#define GL_LIGHT_MODEL_COLOR_CONTROL 0x81F8
#endif
#ifndef GL_SEPARATE_SPECULAR_COLOR
#define GL_SEPARATE_SPECULAR_COLOR 0x81FA
#endif

namespace {

	/// the faces of a body: its mesh, or its box
void drawGeometry(QOpenGLFunctions_1_1 *gl, const Panel3DBody &b)
{
	if (!b.mesh.isEmpty()) {
			// per-vertex colours from a glTF mesh (materials); the
			// body's colour, set before, where a vertex has none
		const bool coloured = b.mesh.colors.size() == b.mesh.vertices.size();
		gl->glBegin(GL_TRIANGLES);
		for (int k = 0; k < b.mesh.vertices.size(); ++k) {
			const QVector3D n = b.mesh.normals.value(k);
			const QVector3D v = b.mesh.vertices.at(k) + b.mesh_offset;
			if (coloured) {
				const QColor c = b.mesh.colors.at(k).isValid() ? b.mesh.colors.at(k) : b.colour;
				gl->glColor4f(float(c.redF()), float(c.greenF()), float(c.blueF()), b.opacity);
			}
			gl->glNormal3f(n.x(), n.y(), n.z());
			gl->glVertex3f(v.x(), v.y(), v.z());
		}
		gl->glEnd();
		return;
	}
	const QVector3D lo = b.min, hi = b.max;
	gl->glBegin(GL_QUADS);
	gl->glNormal3f(0, 0, 1);
	gl->glVertex3f(lo.x(), lo.y(), hi.z()); gl->glVertex3f(hi.x(), lo.y(), hi.z());
	gl->glVertex3f(hi.x(), hi.y(), hi.z()); gl->glVertex3f(lo.x(), hi.y(), hi.z());
	gl->glNormal3f(0, 0, -1);
	gl->glVertex3f(lo.x(), lo.y(), lo.z()); gl->glVertex3f(lo.x(), hi.y(), lo.z());
	gl->glVertex3f(hi.x(), hi.y(), lo.z()); gl->glVertex3f(hi.x(), lo.y(), lo.z());
	gl->glNormal3f(1, 0, 0);
	gl->glVertex3f(hi.x(), lo.y(), lo.z()); gl->glVertex3f(hi.x(), hi.y(), lo.z());
	gl->glVertex3f(hi.x(), hi.y(), hi.z()); gl->glVertex3f(hi.x(), lo.y(), hi.z());
	gl->glNormal3f(-1, 0, 0);
	gl->glVertex3f(lo.x(), lo.y(), lo.z()); gl->glVertex3f(lo.x(), lo.y(), hi.z());
	gl->glVertex3f(lo.x(), hi.y(), hi.z()); gl->glVertex3f(lo.x(), hi.y(), lo.z());
	gl->glNormal3f(0, 1, 0);
	gl->glVertex3f(lo.x(), hi.y(), lo.z()); gl->glVertex3f(lo.x(), hi.y(), hi.z());
	gl->glVertex3f(hi.x(), hi.y(), hi.z()); gl->glVertex3f(hi.x(), hi.y(), lo.z());
	gl->glNormal3f(0, -1, 0);
	gl->glVertex3f(lo.x(), lo.y(), lo.z()); gl->glVertex3f(hi.x(), lo.y(), lo.z());
	gl->glVertex3f(hi.x(), lo.y(), hi.z()); gl->glVertex3f(lo.x(), lo.y(), hi.z());
	gl->glEnd();
}

	/// the twelve edges of a box
void drawEdges(QOpenGLFunctions_1_1 *gl, const QVector3D &lo, const QVector3D &hi)
{
	const QVector3D p[8] = {
		{lo.x(), lo.y(), lo.z()}, {hi.x(), lo.y(), lo.z()}, {hi.x(), hi.y(), lo.z()}, {lo.x(), hi.y(), lo.z()},
		{lo.x(), lo.y(), hi.z()}, {hi.x(), lo.y(), hi.z()}, {hi.x(), hi.y(), hi.z()}, {lo.x(), hi.y(), hi.z()}};
	static const int e[24] = {0,1, 1,2, 2,3, 3,0, 4,5, 5,6, 6,7, 7,4, 0,4, 1,5, 2,6, 3,7};
	gl->glBegin(GL_LINES);
	for (int k = 0; k < 24; ++k) gl->glVertex3f(p[e[k]].x(), p[e[k]].y(), p[e[k]].z());
	gl->glEnd();
}

void setColour(QOpenGLFunctions_1_1 *gl, const QColor &c, float alpha)
{
	gl->glColor4f(float(c.redF()), float(c.greenF()), float(c.blueF()), alpha);
}

} // namespace

void Panel3DWidget::initializeGL()
{
}

void Panel3DWidget::resizeGL(int, int)
{
}

void Panel3DWidget::paintGL()
{
	auto *gl = QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_1_1>(context());
	if (!gl) {
		QPainter p(this);
		p.fillRect(rect(), palette().window());
		p.drawText(rect(), Qt::AlignCenter, tr("OpenGL is not available on this computer."));
		return;
	}
	const qreal dpr = devicePixelRatioF();
	gl->glViewport(0, 0, int(width() * dpr), int(height() * dpr));
	gl->glClearColor(0.10f, 0.11f, 0.12f, 1.0f);
	gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	gl->glEnable(GL_MULTISAMPLE);
	gl->glDisable(GL_CULL_FACE);

		// background: dark, a little lighter at the top
	gl->glDisable(GL_DEPTH_TEST);
	gl->glDisable(GL_LIGHTING);
	gl->glMatrixMode(GL_PROJECTION);
	gl->glLoadIdentity();
	gl->glMatrixMode(GL_MODELVIEW);
	gl->glLoadIdentity();
	gl->glBegin(GL_QUADS);
	gl->glColor3f(0.075f, 0.082f, 0.094f);
	gl->glVertex2f(-1, -1); gl->glVertex2f(1, -1);
	gl->glColor3f(0.215f, 0.232f, 0.258f);
	gl->glVertex2f(1, 1); gl->glVertex2f(-1, 1);
	gl->glEnd();

	gl->glEnable(GL_DEPTH_TEST);
	gl->glDepthFunc(GL_LEQUAL);
	gl->glEnable(GL_NORMALIZE);
	gl->glShadeModel(GL_SMOOTH);
	gl->glMatrixMode(GL_PROJECTION);
	gl->glLoadMatrixf(projection(width(), height(), m_distance).constData());
	gl->glMatrixMode(GL_MODELVIEW);
	gl->glLoadIdentity();

		// lights fixed to the camera: a warm key light from above left, a
		// cool fill light from the right below, a soft gloss
	const GLfloat key_pos[4] = {-0.45f, 0.75f, 0.85f, 0.0f};
	const GLfloat key_diffuse[4] = {0.80f, 0.78f, 0.74f, 1.0f};
	const GLfloat key_specular[4] = {0.55f, 0.55f, 0.52f, 1.0f};
	const GLfloat fill_pos[4] = {0.75f, -0.25f, 0.6f, 0.0f};
	const GLfloat fill_diffuse[4] = {0.26f, 0.30f, 0.36f, 1.0f};
	const GLfloat none[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	const GLfloat ambient[4] = {0.30f, 0.31f, 0.33f, 1.0f};
	gl->glLightfv(GL_LIGHT0, GL_POSITION, key_pos);
	gl->glLightfv(GL_LIGHT0, GL_AMBIENT, none);
	gl->glLightfv(GL_LIGHT0, GL_DIFFUSE, key_diffuse);
	gl->glLightfv(GL_LIGHT0, GL_SPECULAR, key_specular);
	gl->glLightfv(GL_LIGHT1, GL_POSITION, fill_pos);
	gl->glLightfv(GL_LIGHT1, GL_AMBIENT, none);
	gl->glLightfv(GL_LIGHT1, GL_DIFFUSE, fill_diffuse);
	gl->glLightfv(GL_LIGHT1, GL_SPECULAR, none);
	gl->glEnable(GL_LIGHT0);
	gl->glEnable(GL_LIGHT1);
	gl->glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
	gl->glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
	if (context()->format().version() >= qMakePair(1, 2))
		gl->glLightModeli(GL_LIGHT_MODEL_COLOR_CONTROL, GL_SEPARATE_SPECULAR_COLOR);
	gl->glEnable(GL_COLOR_MATERIAL);
	gl->glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	const GLfloat gloss[4] = {0.30f, 0.30f, 0.30f, 1.0f};
	gl->glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, gloss);
	gl->glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 40.0f);

	const QMatrix4x4 view = modelView(m_centre, m_pan, m_distance, m_yaw, m_pitch);
	gl->glLoadMatrixf(view.constData());

		// the floor under the scene, fading into the background, and a
		// soft contact shadow under the enclosure (layers growing outwards)
	if (!m_bodies.isEmpty() && m_pitch > -3) {
		const float y = m_lo.y() - 0.5f;
		const float cx = (m_lo.x() + m_hi.x()) / 2, cz = (m_lo.z() + m_hi.z()) / 2;
		const float span = qMax(m_hi.x() - m_lo.x(), m_hi.z() - m_lo.z());
		const float r = qMax(600.0f, span * 2.2f);
		gl->glDisable(GL_LIGHTING);
		gl->glEnable(GL_BLEND);
		gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		gl->glDepthMask(GL_FALSE);
		gl->glBegin(GL_TRIANGLE_FAN);
		gl->glColor4f(0.36f, 0.38f, 0.42f, 0.75f);
		gl->glVertex3f(cx, y, cz);
		gl->glColor4f(0.36f, 0.38f, 0.42f, 0.0f);
		for (int s = 0; s <= 48; ++s) {
			const float a = float(s) * float(M_PI) / 24.0f;
			gl->glVertex3f(cx + r * qCos(a), y, cz + r * qSin(a));
		}
		gl->glEnd();
		const float spread = 20.0f + 0.10f * span;
		const int layers = 10;
		gl->glColor4f(0.0f, 0.0f, 0.0f, 0.075f);
		gl->glBegin(GL_QUADS);
		for (int i = 0; i < layers; ++i) {
			const float g = spread * (float(i) / layers - 0.25f);
			const float x0 = m_lo.x() - g, x1 = m_hi.x() + g, z0 = m_lo.z() - g, z1 = m_hi.z() + g;
			gl->glVertex3f(x0, y + 0.1f, z0); gl->glVertex3f(x0, y + 0.1f, z1);
			gl->glVertex3f(x1, y + 0.1f, z1); gl->glVertex3f(x1, y + 0.1f, z0);
		}
		gl->glEnd();
		gl->glDepthMask(GL_TRUE);
		gl->glDisable(GL_BLEND);
	}

		// every body compiled once; drawn from its list afterwards
	if (m_lists_dirty) {
		if (m_lists) gl->glDeleteLists(m_lists, m_list_count);
		m_list_count = int(m_bodies.size());
		m_lists = m_list_count ? gl->glGenLists(m_list_count) : 0;
		for (int i = 0; m_lists && i < m_list_count; ++i) {
			gl->glNewList(m_lists + i, GL_COMPILE);
			drawGeometry(gl, m_bodies.at(i));
			gl->glEndList();
		}
		m_lists_dirty = false;
	}
	auto draw = [&](int i) {
		if (m_lists) gl->glCallList(m_lists + i);
		else drawGeometry(gl, m_bodies.at(i));
	};
	auto colourOf = [&](int i) {
			// the selection lights up everything of the same item: a whole
			// terminal strip, a device with its BaseUnit
		const Panel3DBody &b = m_bodies.at(i);
		if (i == m_selected || (m_selected >= 0 && b.item && b.item == m_bodies.at(m_selected).item))
			return QColor(240, 130, 40);
		return b.colour;
	};

		// solid bodies with their edges
	for (int i = 0; i < m_bodies.size(); ++i) {
		const Panel3DBody &b = m_bodies.at(i);
		if (b.opacity < 1.0f) continue;
		const QColor c = colourOf(i);
		gl->glEnable(GL_LIGHTING);
		gl->glEnable(GL_POLYGON_OFFSET_FILL);
		gl->glPolygonOffset(1.0f, 1.0f);
		setColour(gl, c, 1.0f);
		draw(i);
		gl->glDisable(GL_POLYGON_OFFSET_FILL);
		gl->glDisable(GL_LIGHTING);
		if (b.mesh.isEmpty()) {
			setColour(gl, c.darker(185), 1.0f);
			drawEdges(gl, b.min, b.max);
		}
			// holes: dark discs just above the top face of the plate
		if (!b.holes.isEmpty()) {
			gl->glColor3f(0.10f, 0.10f, 0.12f);
			const float z = b.max.z() + 0.05f;
			for (int h = 0; h < b.holes.size(); ++h) {
				const QVector3D c0 = b.holes.at(h);
				const float r = qMax(0.5f, b.hole_radius.value(h, 2.5f));
				gl->glBegin(GL_TRIANGLE_FAN);
				gl->glVertex3f(c0.x(), c0.y(), z);
				for (int s = 0; s <= 16; ++s) {
					const float a = float(s) * float(M_PI) / 8.0f;
					gl->glVertex3f(c0.x() + r * qCos(a), c0.y() + r * qSin(a), z);
				}
				gl->glEnd();
			}
		}
	}

		// see-through bodies (the enclosure) from the back to the front,
		// each with its far faces first, with a light rim on the boxes
	const QVector3D eye = view.inverted().map(QVector3D(0, 0, 0));
	QList<int> glass;
	for (int i = 0; i < m_bodies.size(); ++i) if (m_bodies.at(i).opacity < 1.0f) glass << i;
	std::sort(glass.begin(), glass.end(), [&](int a, int b) {
		const QVector3D ca = (m_bodies.at(a).min + m_bodies.at(a).max) / 2;
		const QVector3D cb = (m_bodies.at(b).min + m_bodies.at(b).max) / 2;
		return (ca - eye).lengthSquared() > (cb - eye).lengthSquared();
	});
	gl->glEnable(GL_BLEND);
	gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	gl->glDepthMask(GL_FALSE);
	gl->glEnable(GL_CULL_FACE);
	const GLfloat shine[4] = {0.60f, 0.60f, 0.60f, 1.0f};
	gl->glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, shine);
	gl->glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 80.0f);
	for (int i : std::as_const(glass)) {
		const Panel3DBody &b = m_bodies.at(i);
		const QColor c = colourOf(i);
		gl->glEnable(GL_LIGHTING);
		setColour(gl, c, b.opacity);
		for (GLenum face : {GLenum(GL_FRONT), GLenum(GL_BACK)}) {
			gl->glCullFace(face);
			draw(i);
		}
		gl->glDisable(GL_LIGHTING);
		if (b.mesh.isEmpty()) {
			gl->glDisable(GL_CULL_FACE);
			gl->glColor4f(0.85f, 0.88f, 0.92f, qMin(1.0f, b.opacity * 2.5f));
			drawEdges(gl, b.min, b.max);
			gl->glEnable(GL_CULL_FACE);
		}
	}
	gl->glDisable(GL_CULL_FACE);
	gl->glDepthMask(GL_TRUE);
	gl->glDisable(GL_BLEND);
	gl->glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, gloss);
		// blending left the alpha of the picture below 1, and the widget
		// is composed with it: make it opaque again
	gl->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
	gl->glClearColor(0, 0, 0, 1);
	gl->glClear(GL_COLOR_BUFFER_BIT);
	gl->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

#endif // QET_WITH_OPENGL

/* ------------------------------------------------------------------ */

Panel3DDialog::Panel3DDialog(Diagram *diagram, QWidget *parent) :
	QDialog(parent),
	m_diagram(diagram)
{
	setWindowTitle(tr("3D view of the cabinet layout"));
	setAttribute(Qt::WA_DeleteOnClose);
	resize(1000, 720);

	m_view = new Panel3DWidget(this);
	m_status = new QLabel(this);
	m_status->setWordWrap(true);

	auto *refresh = new QPushButton(tr("Refresh"), this);
	auto *save = new QPushButton(tr("Export..."), this);
	save->setToolTip(tr("Save the scene as glTF (.glb) for a 3D viewer, a browser or a CAD program"));
	connect(save, &QPushButton::clicked, this, [this]() {
		const QList<Panel3DBody> bodies =
			Panel3D::build(m_diagram, nullptr, !m_enclosure || m_enclosure->isChecked(), m_door->value());
			// like qet.exportPanel3D: a folio without a mounting surface gives
			// no file (glTF does not allow a scene without nodes)
		if (bodies.isEmpty()) {
			QMessageBox::information(this, tr("Export 3D view"),
									 tr("This folio has no mounting surface: there is nothing to export."));
			return;
		}
		const QString path = QFileDialog::getSaveFileName(this, tr("Export 3D view"), QString(),
														  tr("glTF binary (*.glb)"));
		if (path.isEmpty()) return;
		QString error;
		if (!Panel3D::writeGlb(bodies, path, &error))
			QMessageBox::warning(this, tr("Export 3D view"), error);
	});
	m_enclosure = new QCheckBox(tr("Enclosure"), this);
	m_enclosure->setChecked(true);
	connect(m_enclosure, &QCheckBox::toggled, this, &Panel3DDialog::reload);
		// open the door (a door surface of the enclosure) by an angle
	m_door = new QSlider(Qt::Horizontal, this);
	m_door->setRange(0, 120);
	m_door->setSingleStep(5);
	m_door->setPageStep(30);
	m_door->setMaximumWidth(160);
	m_door->setToolTip(tr("Open the door of the enclosure (needs a door surface)"));
	m_door_label = new QLabel(this);
	auto show_angle = [this](int v) {m_door_label->setText(tr("Door %1°").arg(v));};
	show_angle(0);
	connect(m_door, &QSlider::valueChanged, this, show_angle);
	connect(m_door, &QSlider::valueChanged, this, [this]() {
		const QList<Panel3DBody> bodies = Panel3D::build(m_diagram, nullptr, !m_enclosure || m_enclosure->isChecked(), m_door->value());
		m_view->setBodies(bodies, true);
	});
	connect(refresh, &QPushButton::clicked, this, &Panel3DDialog::reload);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);

	auto *row = new QHBoxLayout;
	row->addWidget(refresh);
	row->addWidget(save);
	row->addWidget(m_enclosure);
	row->addWidget(m_door_label);
	row->addWidget(m_door);
	row->addStretch();
	row->addWidget(buttons);

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(m_view, 1);
	layout->addWidget(m_status);
	layout->addLayout(row);

		// a click on a body selects its item on the folio
	connect(m_view, &Panel3DWidget::picked, this, [this](QObject *object) {
		if (!m_diagram) return;
		auto *item = dynamic_cast<QGraphicsItem *>(object);
		if (!item) return;
		m_diagram->clearSelection();
		item->setSelected(true);
		for (QGraphicsView *view : m_diagram->views()) view->ensureVisible(item);
	});
	reload();
}

void Panel3DDialog::reload()
{
	QStringList notes;
	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	const QList<Panel3DBody> bodies = Panel3D::build(m_diagram, &notes, !m_enclosure || m_enclosure->isChecked(),
											m_door ? m_door->value() : 0);
	QGuiApplication::restoreOverrideCursor();
	m_view->setBodies(bodies);
	bool door = false;
	for (const Panel3DBody &b : bodies) door = door || b.door;
	m_door->setEnabled(door);
	m_door_label->setEnabled(door);
	QString text;
	if (bodies.isEmpty())
		text = tr("This folio has no mounting surface. Draw a rectangle and give it the role "
				  "\"Mounting surface\" (Cabinet layout > Manufacturing data).");
	else
		text = tr("%n bodies; a click selects the part on the folio.", nullptr, int(bodies.size()));
	if (!PanelStep::available())
		text += QStringLiteral("  ") + tr("(built without STEP support)");
	notes.removeDuplicates();
	if (!notes.isEmpty()) text += QStringLiteral("\n") + notes.mid(0, 6).join(QStringLiteral("\n"));
	m_status->setText(text);
}

namespace {
	/// a face ready to be painted
struct PaintedFace
{
	QPolygonF outline;
	QColor fill;
	float depth = 0;   ///< distance from the eye, larger is farther
};

	/// the light of a face with the normal @p n (in view space)
QColor shaded(const QColor &c, const QVector3D &n)
{
	static const QVector3D key = QVector3D(-0.45f, 0.75f, 0.85f).normalized();
	static const QVector3D fill = QVector3D(0.75f, -0.25f, 0.6f).normalized();
		// both sides lit: STEP faces may point either way
	const float d = qAbs(QVector3D::dotProduct(n, key));
	const float f = qAbs(QVector3D::dotProduct(n, fill));
	const float l = qBound(0.0f, 0.38f + 0.62f * d + 0.18f * f, 1.25f);
	return QColor::fromRgbF(qMin(1.0f, float(c.redF()) * l), qMin(1.0f, float(c.greenF()) * l),
							qMin(1.0f, float(c.blueF()) * l), float(c.alphaF()));
}
} // namespace

/**
	@brief Panel3DWidget::paintScene
	The bodies from the farthest to the nearest, each with its own faces
	from the back to the front; a mounting surface under everything on it
	(upstream QElectroTech's painting).
*/
void Panel3DWidget::paintScene(QPainter &painter, const QSize &size) const
{
	QLinearGradient background(0, 0, 0, size.height());
	background.setColorAt(0, QColor(55, 59, 66));
	background.setColorAt(1, QColor(19, 21, 24));
	painter.fillRect(QRect(QPoint(0, 0), size), background);

	const QMatrix4x4 view = modelView(m_centre, m_pan, m_distance, m_yaw, m_pitch);
	const QMatrix4x4 proj = projection(size.width(), size.height(), m_distance);
	const QVector3D eye = view.inverted().map(QVector3D(0, 0, 0));
	const float near_z = -qMax(1.0f, m_distance / 100.0f);
	const float sw = float(size.width()), sh = float(size.height());
	auto project = [&](const QVector3D &v, QPointF *p) {
		if (v.z() > near_z) return false;
		const QVector4D c = proj * QVector4D(v, 1.0f);
		if (qFuzzyIsNull(c.w())) return false;
		*p = QPointF((c.x() / c.w() + 1.0f) * 0.5f * sw, (1.0f - c.y() / c.w()) * 0.5f * sh);
		return true;
	};

	QList<int> order;
	for (int i = 0; i < m_bodies.size(); ++i) order << i;
	const bool from_front = eye.z() >= 0;
	std::sort(order.begin(), order.end(), [&](int a, int b) {
		const Panel3DBody &ba = m_bodies.at(a), &bb = m_bodies.at(b);
		const bool sa = ba.kind == Panel3DBody::Surface, sb = bb.kind == Panel3DBody::Surface;
		if (sa != sb) return from_front ? sa : sb;
		const float da = (((ba.min + ba.max) / 2) - eye).lengthSquared();
		const float db = (((bb.min + bb.max) / 2) - eye).lengthSquared();
		return da > db;
	});

	for (int i : std::as_const(order))
	{
		const Panel3DBody &b = m_bodies.at(i);
		QColor colour = b.colour.isValid() ? b.colour : QColor(128, 128, 128);
		if (i == m_selected) colour = QColor(240, 130, 40);
		colour.setAlphaF(qBound(0.0f, b.opacity, 1.0f));
		const bool box = b.mesh.isEmpty();
		PanelMesh mesh = box ? Panel3D::boxMesh(b.min, b.max) : b.mesh;
		if (!box && !b.mesh_offset.isNull())
			for (QVector3D &v : mesh.vertices) v += b.mesh_offset;

		QList<PaintedFace> faces;
		faces.reserve(int(mesh.vertices.size() / 3));
			// a box as six quads (two triangles each), a mesh as triangles
		const int step = box ? 6 : 3;
		for (int t = 0; t + step - 1 < mesh.vertices.size(); t += step)
		{
			QVector3D v[4];
			const int corners = box ? 4 : 3;
			if (box) {
				v[0] = view.map(mesh.vertices.at(t));
				v[1] = view.map(mesh.vertices.at(t + 1));
				v[2] = view.map(mesh.vertices.at(t + 2));
				v[3] = view.map(mesh.vertices.at(t + 5));
			} else {
				for (int k = 0; k < 3; ++k) v[k] = view.map(mesh.vertices.at(t + k));
			}
			const QVector3D n = QVector3D::normal(v[0], v[1], v[2]);
				// a box is closed: its faces turned away are hidden
			if (box && QVector3D::dotProduct(n, v[0]) >= 0) continue;
			PaintedFace f;
			bool visible = true;
			float depth = 0;
			for (int k = 0; k < corners && visible; ++k) {
				QPointF p;
				visible = project(v[k], &p);
				f.outline << p;
				depth -= v[k].z();
			}
			if (!visible) continue;
			f.depth = depth / corners;
			f.fill = shaded(colour, n);
			faces << f;
		}
		if (!box)
			std::sort(faces.begin(), faces.end(), [](const PaintedFace &a, const PaintedFace &c) {
				return a.depth > c.depth;
			});

		painter.setRenderHint(QPainter::Antialiasing, box);
		for (const PaintedFace &f : std::as_const(faces)) {
			painter.setPen(box ? QPen(colour.darker(185), 0) : QPen(f.fill, 0));
			painter.setBrush(f.fill);
			painter.drawPolygon(f.outline);
		}

			// the holes, on the face of the surface
		if (b.kind == Panel3DBody::Surface && from_front && !b.holes.isEmpty()) {
			painter.setRenderHint(QPainter::Antialiasing, true);
			painter.setPen(Qt::NoPen);
			painter.setBrush(QColor(26, 26, 31));
			for (int h = 0; h < b.holes.size(); ++h) {
				const QVector3D c = b.holes.at(h);
				const float r = b.hole_radius.value(h, 1.0f);
				QPolygonF outline;
				bool visible = true;
				for (int k = 0; k < 16 && visible; ++k) {
					const float a = float(k) * 6.2831853f / 16;
					QPointF q;
					visible = project(view.map(QVector3D(c.x() + r * std::cos(a), c.y() + r * std::sin(a),
														 b.max.z() + 0.05f)), &q);
					outline << q;
				}
				if (visible) painter.drawPolygon(outline);
			}
		}
	}
}
