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
#include "panellayout.h"
#include "panelstep.h"

#include "../diagramcontext.h"

#include <QTransform>

#include "../diagram.h"
#include "../ElementsCollection/elementslocation.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetapp.h"
#include "../qetproject.h"
#include "../TerminalStrip/terminalstrip.h"
#include "../TerminalStrip/physicalterminal.h"
#include "../TerminalStrip/realterminal.h"
#include "../properties/elementdata.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <cmath>

#include <QLineF>
#include <QMap>
#include <QtMath>

#include <algorithm>

namespace {
QRectF sceneRectOf(QetShapeItem *shape)
{
	return shape->mapToScene(shape->rect().normalized()).boundingRect();
}

QString fmt(double v)
{
	return QString::number(v, 'f', 1).replace(QLatin1Char('.'), QLatin1Char(','));
}

double infoNumber(const DiagramContext &info, const QString &key)
{
	return info.value(key).toString().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
}

	/// a device this close (mm) to a free edge of a neighbour goes flush against it
const double kFlushCatchMm = 4;

	/// the outline of a device on the folio as the layout sees it: its real
	/// size from the insertion point, turned with it; its drawing when it
	/// has no size
QRectF footprintOf(Element *e, double k)
{
	const DiagramContext i = e->elementInformations();
	const double w = infoNumber(i, QStringLiteral("width_mm")), h = infoNumber(i, QStringLiteral("height_mm"));
	if (w <= 0 || h <= 0 || k <= 0) return e->sceneBoundingRect();
	QTransform t;
	t.translate(e->scenePos().x(), e->scenePos().y());
	t.rotate(e->rotation());
	return t.mapRect(QRectF(0, 0, w / k, h / k));
}
}

/**
	@brief PanelLayout::PanelLayout
	@param surface a shape whose role is PanelData::Surface
*/
PanelLayout::PanelLayout(QetShapeItem *surface) :
	m_surface(surface)
{
	if (!m_surface) return;
	m_data = m_surface->panelData();
	if (m_data.mm_per_unit <= 0) m_data.mm_per_unit = 0.4;
	m_scene_rect = sceneRectOf(m_surface);
	m_width = m_scene_rect.width() * m_data.mm_per_unit;
	m_height = m_scene_rect.height() * m_data.mm_per_unit;
	collect();
}

/**
	@brief PanelLayout::surfaces
	@return the mounting surfaces (doors, walls, plates) of @p diagram,
	from top left to bottom right
*/
QList<QetShapeItem *> PanelLayout::surfaces(Diagram *diagram)
{
	QList<QetShapeItem *> out;
	if (!diagram) return out;
	for (QGraphicsItem *item : diagram->items())
		if (auto *shape = dynamic_cast<QetShapeItem *>(item))
			if (shape->panelData().role == PanelData::Surface)
				out << shape;
	std::sort(out.begin(), out.end(), [](QetShapeItem *a, QetShapeItem *b) {
		const QRectF ra = sceneRectOf(a), rb = sceneRectOf(b);
		return qFuzzyCompare(ra.top(), rb.top()) ? ra.left() < rb.left() : ra.top() < rb.top();
	});
	return out;
}

/**
	@brief PanelLayout::patternsOf
	@return the drilling patterns (mounting variants) the definition of
	@p element declares: <drillingpatterns><pattern variant=...> in the
	.elmt, written by the part import from the manufacturer's data or by
	hand in the element editor.
*/
QList<PanelPattern> PanelLayout::patternsOf(Element *element)
{
	QList<PanelPattern> out;
	if (!element) return out;
	const QDomElement definition = element->location().xml();
	const QDomElement patterns = definition.firstChildElement(QStringLiteral("drillingpatterns"));
	for (QDomElement p = patterns.firstChildElement(QStringLiteral("pattern")); !p.isNull();
		 p = p.nextSiblingElement(QStringLiteral("pattern")))
		out << PanelPattern::fromXml(p);
	return out;
}

/**
	The device combinations a cabinet layout allows: geraetekombinationen.csv
	in the company and the user collection, read again when it changes.
	A line: main device;added device;side;x mm;y mm;link part;source --
	order numbers with * and ? as wildcards.
*/
/**
	Drilling patterns and cut-outs from bohrbilder.csv in the company and
	the user collection, for parts whose element holds none (no EDZ data):
	order number;variant;kind;size 1;size 2;x;y;source -- kind Loch (drill,
	size 1 = diameter), Gewinde (thread M<size 1>), Rechteck (cut-out
	size 1 x size 2), Langloch (slot); x and y in mm from the centre of the
	device, y up. Order numbers may use * and ?. Read again when changed.
*/
QList<PanelPattern> PanelLayout::tablePatterns(const QString &order_number)
{
	struct Row {QRegularExpression ref; QString variant; PanelHole hole;};
	static QList<Row> rows;
	static QMap<QString, QDateTime> stamps;
	const QStringList files = {QETApp::companyElementsDir() + QStringLiteral("bohrbilder.csv"),
							   QETApp::customElementsDir() + QStringLiteral("bohrbilder.csv")};
	bool changed = stamps.isEmpty();
	for (const QString &f : files)
		if (stamps.value(f) != QFileInfo(f).lastModified()) changed = true;
	if (changed) {
		rows.clear();
		stamps.clear();
		for (const QString &f : files) {
			stamps.insert(f, QFileInfo(f).lastModified());
			QFile file(f);
			if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
			QTextStream in(&file);
			while (!in.atEnd()) {
				const QString line = in.readLine().trimmed();
				if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
				const QStringList p = line.split(QLatin1Char(';'));
				if (p.size() < 7) continue;
				auto num = [&](int i) {return p.value(i).trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();};
				Row r;
				const QString rx = QRegularExpression::wildcardToRegularExpression(p.at(0).trimmed(), QRegularExpression::UnanchoredWildcardConversion);
				r.ref = QRegularExpression(QLatin1Char('^') + rx + QLatin1Char('$'), QRegularExpression::CaseInsensitiveOption);
				r.variant = p.at(1).trimmed();
				const QString kind = p.at(2).trimmed().toLower();
				r.hole.type = kind.startsWith(QLatin1String("gew")) ? PanelHole::Thread
							: kind.startsWith(QLatin1String("rech")) ? PanelHole::Rectangle
							: kind.startsWith(QLatin1String("lang")) ? PanelHole::Slot : PanelHole::Drill;
				r.hole.d1 = num(3);
				r.hole.d2 = num(4);
				r.hole.x = num(5);
				r.hole.y = num(6);
				if (r.ref.isValid() && r.hole.d1 > 0) rows << r;
			}
		}
	}
	QList<PanelPattern> out;
	for (const Row &r : std::as_const(rows)) {
		if (!r.ref.match(order_number.trimmed()).hasMatch()) continue;
		int at = -1;
		for (int i = 0; i < out.size(); ++i) if (out.at(i).variant == r.variant) at = i;
		if (at < 0) {
			PanelPattern p;
			p.variant = r.variant;
			p.centred = true;
			out << p;
			at = out.size() - 1;
		}
		out[at].holes << r.hole;
	}
	return out;
}

const QList<PanelLayout::DeviceCombination> &PanelLayout::deviceCombinations()
{
	static QList<DeviceCombination> list;
	static QMap<QString, QDateTime> stamps;
	const QStringList files = {QETApp::companyElementsDir() + QStringLiteral("geraetekombinationen.csv"),
							   QETApp::customElementsDir() + QStringLiteral("geraetekombinationen.csv")};
	bool changed = stamps.isEmpty();
	for (const QString &f : files)
		if (stamps.value(f) != QFileInfo(f).lastModified()) changed = true;
	if (!changed) return list;
	list.clear();
	stamps.clear();
	for (const QString &f : files) {
		stamps.insert(f, QFileInfo(f).lastModified());
		QFile file(f);
		if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
		QTextStream in(&file);
		while (!in.atEnd()) {
			const QString line = in.readLine().trimmed();
			if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
			const QStringList p = line.split(QLatin1Char(';'));
			if (p.size() < 3) continue;
			DeviceCombination c;
			auto pattern = [](const QString &w) {
				QString rx = QRegularExpression::wildcardToRegularExpression(w.trimmed(), QRegularExpression::UnanchoredWildcardConversion);
				return QRegularExpression(QLatin1Char('^') + rx + QLatin1Char('$'), QRegularExpression::CaseInsensitiveOption);
			};
			c.main = pattern(p.at(0));
			c.added = pattern(p.at(1));
			c.side = p.at(2).trimmed().toLower();
			c.dx_mm = p.value(3).trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
			c.dy_mm = p.value(4).trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
			c.link = p.value(5).trimmed();
			if (c.main.isValid() && c.added.isValid()) list << c;
		}
	}
	return list;
}

QPointF PanelLayout::railSnap(Diagram *diagram, Element *element)
{
	if (!diagram || !element) return QPointF();
	QRectF box = element->sceneBoundingRect();
	for (QetShapeItem *surface : surfaces(diagram))
	{
		const QRectF plate = sceneRectOf(surface);
		if (!plate.contains(box.center())) continue;
		const PanelData data = surface->panelData();
		const double k = data.mm_per_unit > 0 ? data.mm_per_unit : 1;
			//the footprint from the device's size, as the layout sees it
		const DiagramContext info = element->elementInformations();
		box = footprintOf(element, k);
		const double near = 25 / k, catch_start = 15 / k, flush = kFlushCatchMm / k;
			//the other devices on this surface, by their footprint
		QList<QRectF> others;
		for (QGraphicsItem *item : diagram->items()) {
			auto *other = dynamic_cast<Element *>(item);
			if (!other || other == element || other->parentItem()) continue;
			const QRectF ob = footprintOf(other, k);
			if (plate.contains(ob.center())) others << ob;
		}
			//the rail: horizontal, under the device or just beside it
		QRectF rail;
		double best = 1e300;
		for (QGraphicsItem *item : diagram->items()) {
			auto *shape = dynamic_cast<QetShapeItem *>(item);
			if (!shape || shape->panelData().role != PanelData::DinRail) continue;
			const QRectF r = sceneRectOf(shape);
			if (r.width() < r.height() || !plate.contains(r.center())) continue;
			if (r.right() < box.left() || r.left() > box.right()) continue;
				// caught when the device's middle is near the rail: pulled
				// further away it comes free again
			if (qAbs(box.center().y() - r.center().y()) > r.height() / 2 + near) continue;
			const double d = qAbs(box.center().y() - r.center().y());
			if (d < best) {best = d; rail = r;}
		}
		if (rail.isNull()) {
				// no rail: a device hung onto another one (a contactor under its
				// motor starter) -- only a pair the combination list allows,
				// at the place the list gives
			const QString own = info.value(QStringLiteral("manufacturer_reference")).toString().trimmed();
			const double catch_place = 20 / k;
			QPointF best_move;
			double best_d = 1e300;
			for (QGraphicsItem *item : diagram->items()) {
				if (own.isEmpty()) break;
				auto *other = dynamic_cast<Element *>(item);
				if (!other || other == element || other->parentItem()) continue;
				const QString theirs = other->elementInformations().value(QStringLiteral("manufacturer_reference")).toString().trimmed();
				if (theirs.isEmpty()) continue;
				const QRectF ob = footprintOf(other, k);
				for (const DeviceCombination &c : deviceCombinations()) {
					QPointF target;   // the top left corner the moved device goes to
					const double dx = c.dx_mm / k, dy = c.dy_mm / k;
					if (c.main.match(theirs).hasMatch() && c.added.match(own).hasMatch()) {
							// moved: the added device, onto the main one
						if (c.side == QLatin1String("unten")) target = QPointF(ob.left() + dx, ob.bottom() + dy);
						else if (c.side == QLatin1String("oben")) target = QPointF(ob.left() + dx, ob.top() - box.height() - dy);
						else if (c.side == QLatin1String("links")) target = QPointF(ob.left() - box.width() - dx, ob.top() + dy);
						else target = QPointF(ob.right() + dx, ob.top() + dy);
					} else if (c.main.match(own).hasMatch() && c.added.match(theirs).hasMatch()) {
							// moved: the main device, onto the added one
						if (c.side == QLatin1String("unten")) target = QPointF(ob.left() - dx, ob.top() - box.height() - dy);
						else if (c.side == QLatin1String("oben")) target = QPointF(ob.left() - dx, ob.bottom() + dy);
						else if (c.side == QLatin1String("links")) target = QPointF(ob.right() + dx, ob.top() - dy);
						else target = QPointF(ob.left() - box.width() - dx, ob.top() - dy);
					} else continue;
					const QPointF move = target - box.topLeft();
					const double d = std::hypot(move.x(), move.y());
					if (d <= catch_place && d < best_d) {best_d = d; best_move = move;}
				}
			}
			if (best_d < 1e300) return best_move;
				// free on the surface: within 4 mm of a free edge of a
				// neighbouring device or a duct it goes flush against it,
				// and lines up with a device when their edges are that close too
			QList<QRectF> blocks = others;
			for (QGraphicsItem *item : diagram->items())
				if (auto *shape = dynamic_cast<QetShapeItem *>(item)) {
					const PanelData::Role role = shape->panelData().role;
					const QRectF r = sceneRectOf(shape);
					if ((role == PanelData::Duct || role == PanelData::CProfile) && plate.contains(r.center()))
						blocks << r;
				}
			double fx = 0, fy = 0, nx = flush, ny = flush;
			bool abut_x = false, abut_y = false;
			auto take = [](double d, double &out, double &nearest) {
				if (qAbs(d) > nearest) return false;
				nearest = qAbs(d);
				out = d;
				return true;
			};
			for (const QRectF &ob : std::as_const(blocks)) {
				const bool beside = box.top() < ob.bottom() && box.bottom() > ob.top();
				const bool above = box.left() < ob.right() && box.right() > ob.left();
				if (beside) {
					abut_x |= take(ob.right() - box.left(), fx, nx);
					abut_x |= take(ob.left() - box.right(), fx, nx);
				}
				if (above) {
					abut_y |= take(ob.bottom() - box.top(), fy, ny);
					abut_y |= take(ob.top() - box.bottom(), fy, ny);
				}
			}
				// beside a device: its top or bottom edge as well; above or
				// below it: its left or right side
			const auto same = [](double a, double b) {return qAbs(a - b) < 1e-6;};
			for (const QRectF &ob : std::as_const(others)) {
				const QRectF moved = box.translated(fx, fy);
				if (abut_x && !abut_y && (same(moved.left(), ob.right()) || same(moved.right(), ob.left()))) {
					take(ob.top() - box.top(), fy, ny);
					take(ob.bottom() - box.bottom(), fy, ny);
				}
				if (abut_y && !abut_x && (same(moved.top(), ob.bottom()) || same(moved.bottom(), ob.top()))) {
					take(ob.left() - box.left(), fx, nx);
					take(ob.right() - box.right(), fx, nx);
				}
			}
				// never onto another part: then it stays where it was dropped
			const QRectF placed = box.translated(fx, fy).adjusted(0.01, 0.01, -0.01, -0.01);
			for (const QRectF &ob : std::as_const(blocks))
				if (placed.intersects(ob)) return QPointF();
			return QPointF(fx, fy);
		}
			//across the rail: the device's clip on the rail's centre line --
			//EPLAN's middle offset says how far the rail centre lies below
			//the device centre; without it the device centre
		const double offset = infoNumber(info, QStringLiteral("middle_offset_mm")) / k;
		const double dy = rail.center().y() - offset - box.center().y();
			//along the rail: flush against a neighbour on the rail within
			//4 mm, or onto the rail's start
		double dx = 0, nearest = 1e300;
		auto consider = [&](double target_edge, double own_edge, double within) {
			const double d = target_edge - own_edge;
			if (qAbs(d) <= within && qAbs(d) < nearest) {nearest = qAbs(d); dx = d;}
		};
		consider(rail.left() + 5 / k, box.left(), catch_start);
		QList<QRectF> neighbours;
		for (const QRectF &ob : std::as_const(others)) {
			if (!ob.intersects(rail)) continue;
			neighbours << ob;
			consider(ob.right(), box.left(), flush);    // to the right of it
			consider(ob.left(), box.right(), flush);    // to the left of it
		}
			// never on top of a neighbour: to the nearer free side of it
		for (int round = 0; round < 8; ++round) {
			const QRectF placed = box.translated(dx, 0).adjusted(0.01, 0, -0.01, 0);
			const QRectF *hit = nullptr;
			for (const QRectF &ob : std::as_const(neighbours))
				if (placed.left() < ob.right() && placed.right() > ob.left()) {hit = &ob; break;}
			if (!hit) break;
			const double to_right = hit->right() - box.left(), to_left = hit->left() - box.right();
			dx = qAbs(to_right - dx) <= qAbs(to_left - dx) ? to_right : to_left;
		}
		return QPointF(dx, dy);
	}
	return QPointF();
}

PanelLayout::DeviceTag PanelLayout::deviceTag(Element *element)
{
	DeviceTag t;
	if (!element) return t;
	if (Diagram *folio = element->diagram()) {
		t.plant = folio->border_and_titleblock.plant().trimmed();
		t.location = folio->border_and_titleblock.locmach().trimmed();
	}
	if (t.plant.startsWith(QLatin1Char('='))) t.plant.remove(0, 1);
	if (t.location.startsWith(QLatin1Char('+'))) t.location.remove(0, 1);
	static const QRegularExpression re(QStringLiteral("^(?:=([^+\\-]+))?(?:\\+([^\\-]+))?(-.*)?$"));
	const QString label = element->actualLabel().trimmed();
	const QRegularExpressionMatch m = re.match(label);
	if (!m.hasMatch()) {t.bmk = label; return t;}
	if (!m.captured(1).isEmpty()) t.plant = m.captured(1);
	if (!m.captured(2).isEmpty()) t.location = m.captured(2);
	t.bmk = m.captured(3);
	return t;
}

QString PanelLayout::name() const
{
	return m_data.designation.isEmpty() ? QStringLiteral("Montageflaeche") : m_data.designation;
}

/**
	@brief PanelLayout::toMm
	Scene point -> millimetres from the zero point of the surface (x to
	the right, y away from the zero edge, like EPLAN's mounting surface).
*/
QPointF PanelLayout::toMm(const QPointF &scene) const
{
	const double k = m_data.mm_per_unit;
	const QRectF r = m_scene_rect;
	switch (m_data.origin) {
		case 1:  return QPointF((scene.x() - r.left()) * k, (scene.y() - r.top()) * k);
		case 2:  return QPointF((r.right() - scene.x()) * k, (scene.y() - r.top()) * k);
		case 3:  return QPointF((r.right() - scene.x()) * k, (r.bottom() - scene.y()) * k);
		default: return QPointF((scene.x() - r.left()) * k, (r.bottom() - scene.y()) * k);
	}
}

QPointF PanelLayout::toScene(const QPointF &mm) const
{
	const double k = m_data.mm_per_unit;
	const QRectF r = m_scene_rect;
	switch (m_data.origin) {
		case 1:  return QPointF(r.left() + mm.x() / k, r.top() + mm.y() / k);
		case 2:  return QPointF(r.right() - mm.x() / k, r.top() + mm.y() / k);
		case 3:  return QPointF(r.right() - mm.x() / k, r.bottom() - mm.y() / k);
		default: return QPointF(r.left() + mm.x() / k, r.bottom() - mm.y() / k);
	}
}

/**
	@brief PanelLayout::collect
	Gather what lies on the surface -- a part belongs to the surface its
	centre is on -- and work out the holes.
*/
void PanelLayout::collect()
{
	Diagram *diagram = qobject_cast<Diagram *>(m_surface->scene());
	if (!diagram) return;
	const double k = m_data.mm_per_unit;

	QList<QetShapeItem *> cutouts;
	for (QGraphicsItem *item : diagram->items())
	{
		auto *shape = dynamic_cast<QetShapeItem *>(item);
		if (!shape || shape == m_surface) continue;
		const PanelData data = shape->panelData();
		if (data.isNull() || data.role == PanelData::Surface) continue;
		const QRectF r = sceneRectOf(shape);
		if (!m_scene_rect.contains(r.center())) continue;

		switch (data.role) {
			case PanelData::DinRail:
			case PanelData::Duct:
			case PanelData::CProfile: {
				PanelProfile p;
				p.shape = shape;
				p.data = data;
				const bool horizontal = r.width() >= r.height();
				const QPointF a = horizontal ? QPointF(r.left(), r.center().y()) : QPointF(r.center().x(), r.bottom());
				const QPointF b = horizontal ? QPointF(r.right(), r.center().y()) : QPointF(r.center().x(), r.top());
				p.start_mm = toMm(a);
				p.end_mm = toMm(b);
				p.length_mm = QLineF(p.start_mm, p.end_mm).length();
				p.width_mm = (horizontal ? r.height() : r.width()) * k;
				m_profiles << p;
				break;
			}
			case PanelData::Cutout:
				cutouts << shape;
				break;
			case PanelData::Keepout: {
				const QPointF p1 = toMm(r.topLeft()), p2 = toMm(r.bottomRight());
				m_keepouts << QRectF(p1, p2).normalized();
				break;
			}
			default:
				break;
		}
	}

		// Parts mounted with a device and the terminals of a strip come from
		// the project itself when the layout element does not name them:
		// the schematic element with the same order number and device tag
		// (its "accessories" and "artikel_N" informations) and QElectroTech's
		// terminal strip of the same name, terminal by terminal.
	const auto orderKey = [](const QString &s) {
		static const QRegularExpression other(QStringLiteral("[^A-Z0-9]"));
		return s.toUpper().remove(other);
	};
	const auto tagOf = [](const QString &label) {
		const int i = label.lastIndexOf(QLatin1Char('-'));
		return i < 0 ? label.trimmed() : label.mid(i).trimmed();
	};
	QHash<QString, QStringList> project_accessories;   // order key | device tag -> order numbers
	bool accessories_read = false;
	auto readAccessories = [&]() {
		accessories_read = true;
		if (!diagram->project()) return;
		static const QRegularExpression artikel(QStringLiteral("^artikel_[0-9]+$"));
		for (Diagram *d : diagram->project()->diagrams()) {
			for (QGraphicsItem *it : d->items()) {
				auto *e = dynamic_cast<Element *>(it);
				if (!e) continue;
				const DiagramContext ci = e->elementInformations();
				const QString own = ci.value(QStringLiteral("manufacturer_reference")).toString();
				if (own.isEmpty()) continue;
				QStringList extra;
				for (const QString &k : ci.keys()) {
					if (k == QLatin1String("accessories")) {
						for (const QString &a : ci.value(k).toString().split(QRegularExpression(QStringLiteral("[;,\n]")), Qt::SkipEmptyParts))
							extra << a.trimmed();
					} else if (artikel.match(k).hasMatch()) {
						extra << ci.value(k).toString().trimmed();
					}
				}
				extra.removeAll(QString());
				if (extra.isEmpty()) continue;
				const QString key = orderKey(own) + QLatin1Char('|') + tagOf(e->actualLabel().isEmpty() ? ci.value(QStringLiteral("label")).toString() : e->actualLabel());
				QStringList &list = project_accessories[key];
				for (const QString &a : extra)
					if (orderKey(a) != orderKey(own) && !list.contains(a)) list << a;
			}
		}
	};
	auto stripTerminals = [&](const QString &strip_name) {
		QStringList list;
		if (!diagram->project()) return list;
		QString name = strip_name.trimmed();
		while (name.startsWith(QLatin1Char('-'))) name.remove(0, 1);
		for (TerminalStrip *strip : diagram->project()->terminalStrip()) {
			if (!strip || strip->name().trimmed() != name) continue;
			for (const auto &physical : strip->physicalTerminal()) {
				QString ref;
				for (const auto &real : physical->realTerminals()) {
					ref = real->terminalData().m_informations.value(QStringLiteral("manufacturer_reference")).toString().trimmed();
					if (!ref.isEmpty()) break;
				}
				list << (ref.isEmpty() ? QStringLiteral("-") : ref);
			}
			break;
		}
		return list;
	};

	QList<int> loose;   // devices free on the surface without holes
	for (QGraphicsItem *item : diagram->items())
	{
		auto *element = dynamic_cast<Element *>(item);
		if (!element || element->parentItem()) continue;
		QRectF r = element->sceneBoundingRect();
		if (!m_scene_rect.contains(r.center())) continue;

		PanelDevice d;
		d.element = element;
		d.designation = element->actualLabel();
		d.pos_mm = toMm(element->scenePos());
		d.angle = element->rotation();
		const DiagramContext info = element->elementInformations();
		d.width_mm = infoNumber(info, QStringLiteral("width_mm"));
		d.height_mm = infoNumber(info, QStringLiteral("height_mm"));
		d.depth_mm = infoNumber(info, QStringLiteral("depth_mm"));
		d.snap_height_mm = infoNumber(info, QStringLiteral("snap_height_mm"));
		d.step_file = info.value(QStringLiteral("step_file")).toString();
			// no model named: the one of its order number in the 3D folder
		for (const QString &a : info.value(QStringLiteral("accessories")).toString().split(QRegularExpression(QStringLiteral("[;,\n]")), Qt::SkipEmptyParts))
			if (!a.trimmed().isEmpty()) d.accessories << a.trimmed();
		for (const QString &t : info.value(QStringLiteral("terminals")).toString().split(QLatin1Char(';'), Qt::SkipEmptyParts))
			if (!t.trimmed().isEmpty()) d.terminals << t.trimmed();
		const QString panel_of = info.value(QStringLiteral("panel_of")).toString();
		if (d.terminals.isEmpty() && panel_of.startsWith(QLatin1String("strip:")))
			d.terminals = stripTerminals(panel_of.mid(6));
		if (d.accessories.isEmpty()) {
			const QString own = info.value(QStringLiteral("manufacturer_reference")).toString();
			if (!own.isEmpty()) {
				if (!accessories_read) readAccessories();
				d.accessories = project_accessories.value(orderKey(own) + QLatin1Char('|') + tagOf(panel_of.isEmpty() ? d.designation : panel_of));
			}
		}
		if (d.step_file.isEmpty())
			d.step_file = PanelStep::findModel(info.value(QStringLiteral("manufacturer_reference")).toString(),
											   info.value(QStringLiteral("manufacturer")).toString());
			//The outline: the real size from the insertion point (top left
			//corner of the device, like EPLAN's placement point), turned with
			//the element; without a size the drawn symbol
		if (d.width_mm > 0 && d.height_mm > 0) {
			QTransform t;
			t.translate(element->scenePos().x(), element->scenePos().y());
			t.rotate(element->rotation());
			r = t.mapRect(QRectF(0, 0, d.width_mm / k, d.height_mm / k));
		} else if (!d.step_file.isEmpty()) {
				// no size given: the manufacturer's model gives the real
				// outline, centred on the drawn symbol -- the two sides of the
				// model that fit the drawing best (the third is its depth)
			const QVector3D s = PanelStep::size(d.step_file);
			if (!s.isNull()) {
				const double dw = r.width() * k, dh = r.height() * k;
				double best = 1e300, bw = 0, bh = 0;
				for (int a = 0; a < 3; ++a)
					for (int b = 0; b < 3; ++b) {
						if (a == b) continue;
						const double e = qAbs(s[a] - dw) + qAbs(s[b] - dh);
						if (e < best) {best = e; bw = s[a]; bh = s[b];}
					}
				const QPointF c = r.center();
				r = QRectF(c.x() - bw / k / 2, c.y() - bh / k / 2, bw / k, bh / k);
			}
		}
		d.rect_mm = QRectF(toMm(r.topLeft()), toMm(r.bottomRight())).normalized();
		if (d.width_mm <= 0) d.width_mm = d.rect_mm.width();
		if (d.height_mm <= 0) d.height_mm = d.rect_mm.height();
		d.patterns = patternsOf(element);
		if (d.patterns.isEmpty())
			d.patterns = tablePatterns(info.value(QStringLiteral("manufacturer_reference")).toString());

			//On a DIN rail when the rail runs through the device
		for (const PanelProfile &p : std::as_const(m_profiles)) {
			if (p.data.role != PanelData::DinRail) continue;
			if (sceneRectOf(p.shape).intersects(r)) {d.on_rail = true; break;}
		}

			//The mounting variant: chosen by hand (info mount_variant), else
			//the DIN rail one on a rail, else the first one with holes
		const QString chosen = info.value(QStringLiteral("mount_variant")).toString();
		int use = -1;
		for (int i = 0; i < d.patterns.size(); ++i)
			if (!chosen.isEmpty() && d.patterns.at(i).variant == chosen) use = i;
		if (use < 0)
			for (int i = 0; i < d.patterns.size(); ++i)
				if (d.patterns.at(i).din_rail == d.on_rail) {use = i; break;}
		bool has_rail_variant = false;
		for (const PanelPattern &p : std::as_const(d.patterns)) has_rail_variant |= p.din_rail;
		if (d.on_rail && !d.patterns.isEmpty() && !has_rail_variant)
			m_warnings << QStringLiteral("%1: liegt auf einer Hutschiene, hat aber keine Hutschienen-Variante")
							  .arg(d.designation);
		const bool touches_rail = d.on_rail;
		if (use >= 0) {
			d.variant = d.patterns.at(use).variant;
			d.on_rail = d.patterns.at(use).din_rail;
			if (touches_rail && !d.on_rail)
				m_warnings << QStringLiteral("%1: geschraubt (\"%2\"), liegt aber auf einer Hutschiene")
								  .arg(d.designation, d.variant);
			if (!d.on_rail && d.patterns.at(use).holes.isEmpty())
				m_warnings << QStringLiteral("%1: frei auf der Fläche, Variante \"%2\" ohne Bohrbild")
								  .arg(d.designation, d.variant);
		} else if (!d.on_rail && !d.designation.isEmpty()) {
			loose << m_devices.size();   // decided below: it may hang on another device
		}
		m_devices << d;
	}
		//A device without holes next to a partner it may hang on
		//(geraetekombinationen.csv, e.g. a contactor under its motor
		//starter) is held by that partner
	for (int i : std::as_const(loose)) {
		const PanelDevice &d = m_devices.at(i);
		const QString own = d.element ? d.element->elementInformations().value(QStringLiteral("manufacturer_reference")).toString().trimmed() : QString();
		bool held = false;
		for (int j = 0; j < m_devices.size() && !held; ++j) {
			if (j == i) continue;
			const PanelDevice &o = m_devices.at(j);
			if (!d.rect_mm.normalized().adjusted(-1.5, -1.5, 1.5, 1.5).intersects(o.rect_mm.normalized())) continue;
				// a part of the same device (a module in its frame)
			if (!d.designation.isEmpty() && o.designation == d.designation) {held = true; break;}
			const QString theirs = o.element ? o.element->elementInformations().value(QStringLiteral("manufacturer_reference")).toString().trimmed() : QString();
			for (const DeviceCombination &c : deviceCombinations())
				if ((c.main.match(theirs).hasMatch() && c.added.match(own).hasMatch())
					|| (c.main.match(own).hasMatch() && c.added.match(theirs).hasMatch())) {held = true; break;}
		}
		if (!held)
			m_warnings << QStringLiteral("%1: frei auf der Fläche, aber kein Bohrbild im Bauteil").arg(d.designation);
	}

		//devices in reading order: top to bottom, left to right
	std::sort(m_devices.begin(), m_devices.end(), [](const PanelDevice &a, const PanelDevice &b) {
		if (qAbs(a.rect_mm.top() - b.rect_mm.top()) > 1) return a.rect_mm.top() > b.rect_mm.top();
		return a.rect_mm.left() < b.rect_mm.left();
	});

		//Layout check, like EPLAN's collision check: parts lying on each
		//other or in a cable duct, parts beyond the surface, terminal
		//strips too short for their terminals (widths from the models)
	{
		const auto clash = [](const QRectF &a, const QRectF &b) {
			const QRectF i = a.normalized().intersected(b.normalized());
			return i.width() > 0.5 && i.height() > 0.5;
		};
		const auto nameOf = [](const PanelDevice &d) {
			return d.designation.isEmpty() ? QStringLiteral("(ohne Kennzeichen)") : d.designation;
		};
		const QRectF area(0, 0, m_width, m_height);
		QList<QRectF> ducts;
		QStringList duct_names;
		for (const PanelProfile &p : std::as_const(m_profiles)) {
			if (p.data.role != PanelData::Duct) continue;
			const double half = p.width_mm / 2;
			const QPointF s = p.start_mm, e = p.end_mm;
			const bool horizontal = qAbs(e.x() - s.x()) >= qAbs(e.y() - s.y());
			ducts << (horizontal ? QRectF(QPointF(qMin(s.x(), e.x()), s.y() - half), QPointF(qMax(s.x(), e.x()), s.y() + half))
								 : QRectF(QPointF(s.x() - half, qMin(s.y(), e.y())), QPointF(s.x() + half, qMax(s.y(), e.y()))));
			duct_names << (p.data.designation.isEmpty() ? QStringLiteral("Kabelkanal") : p.data.designation);
		}
		for (int i = 0; i < m_devices.size(); ++i) {
			const PanelDevice &a = m_devices.at(i);
			const QRectF ra = a.rect_mm.normalized();
			if (ra.isEmpty()) continue;
			if (!area.adjusted(-0.5, -0.5, 0.5, 0.5).contains(ra))
				m_warnings << QStringLiteral("%1: ragt über die Montagefläche hinaus").arg(nameOf(a));
			const auto by = [](const QRectF &x, const QRectF &y) {
				const QRectF i = x.normalized().intersected(y.normalized());
				return QStringLiteral("%1 × %2 mm").arg(i.width(), 0, 'f', 1).arg(i.height(), 0, 'f', 1);
			};
				// parts of one device (same tag, e.g. a frame and the module
				// in it) belong together and may overlap
			for (int j = i + 1; j < m_devices.size(); ++j)
				if (!(a.designation.size() && a.designation == m_devices.at(j).designation)
					&& clash(ra, m_devices.at(j).rect_mm))
					m_warnings << QStringLiteral("%1: überschneidet sich mit %2 (%3)")
									  .arg(nameOf(a), nameOf(m_devices.at(j)), by(ra, m_devices.at(j).rect_mm));
			for (int k = 0; k < ducts.size(); ++k)
				if (clash(ra, ducts.at(k)))
					m_warnings << QStringLiteral("%1: liegt im %2 (%3)").arg(nameOf(a), duct_names.at(k), by(ra, ducts.at(k)));
			if (!a.terminals.isEmpty()) {
				double need = 0;
				int unknown = 0;
				for (const QString &t : a.terminals) {
					const QString file = PanelStep::findModel(t);
					const double w = file.isEmpty() ? 0 : PanelStep::thinnestSide(file);
					if (w > 0) need += w; else ++unknown;
				}
				const double room = qMax(ra.width(), ra.height());
				if (need > room + 0.5)
					m_warnings << QStringLiteral("%1: Klemmenleiste zu kurz – %2 Klemmen brauchen %3 mm, Platz %4 mm%5")
									  .arg(nameOf(a)).arg(a.terminals.size())
									  .arg(need, 0, 'f', 1).arg(room, 0, 'f', 1)
									  .arg(unknown ? QStringLiteral(" (%1 ohne Modell nicht mitgezählt)").arg(unknown) : QString());
			}
		}
	}
		//The contour of a template plate: its round holes are drilled with
		//the rest when the plate is made in house, or are there already
		//and keep everything else away from them
	if (!m_data.outline.isEmpty()) {
		const PanelOutline o = m_data.outline.stretched(m_width, m_height);
		const double W = m_width, H = m_height;
		const int origin = m_data.origin;
		auto map = [&](const QPointF &p) {
			switch (origin) {
				case 1:  return QPointF(p.x(), H - p.y());
				case 2:  return QPointF(W - p.x(), H - p.y());
				case 3:  return QPointF(W - p.x(), p.y());
				default: return p;
			}
		};
		m_outline.width = W;
		m_outline.height = H;
		m_outline.name = o.name;
		for (const QLineF &l : o.lines) m_outline.lines << QLineF(map(l.p1()), map(l.p2()));
		const QString source = o.name.isEmpty() ? QStringLiteral("Vorlage") : o.name;
		for (const PanelOutline::Arc &a : o.arcs) {
			PanelOutline::Arc b = a;
			b.centre = map(a.centre);
			if (a.isCircle()) {
				if (m_data.outline_machined) {
					PanelHole h;
					h.type = PanelHole::Drill;
					h.d1 = 2 * a.r;
					h.x = b.centre.x();
					h.y = b.centre.y();
					h.source = source;
					addHole(h);
				} else {
					m_keepouts << QRectF(b.centre - QPointF(a.r + 2, a.r + 2), QSizeF(2 * a.r + 4, 2 * a.r + 4));
				}
				continue;
			}
				//mirroring turns an arc round: new angles, the other way
			switch (origin) {
				case 1: b.a0 = -a.a1; b.a1 = -a.a0; break;
				case 2: b.a0 = a.a0 + 180; b.a1 = a.a1 + 180; break;
				case 3: b.a0 = 180 - a.a1; b.a1 = 180 - a.a0; break;
				default: break;
			}
			m_outline.arcs << b;
		}
	}

	for (const PanelProfile &p : std::as_const(m_profiles)) addProfileHoles(p);
	for (const PanelDevice &d : std::as_const(m_devices)) addDeviceHoles(d);
	for (QetShapeItem *shape : std::as_const(cutouts))
	{
		const PanelData data = shape->panelData();
		const QRectF r = sceneRectOf(shape);
		PanelHole h = data.cutout;
		const QPointF c = toMm(r.center());
		h.x = c.x();
		h.y = c.y();
		if ((h.type == PanelHole::Rectangle || h.type == PanelHole::Slot) && h.d1 <= 0) {
			h.d1 = r.width() * k;
			h.d2 = r.height() * k;
		}
		if (h.d1 <= 0) h.d1 = qMin(r.width(), r.height()) * k;
		h.source = data.designation.isEmpty() ? QStringLiteral("Durchbruch") : data.designation;
		addHole(h);
	}
}

/**
	@brief PanelLayout::addProfileHoles
	The fixing row of a length-variable part: from the zero end at the end
	distance, then every spacing, and always one at the end distance of the
	other end (EPLAN: repeat spacing, end distance, zero cut). Two rows sit
	symmetric to the centre line.
*/
void PanelLayout::addProfileHoles(const PanelProfile &p)
{
	const double L = p.length_mm;
	if (L <= 0) return;
	const double e = qMax(0.0, p.data.end_distance);
	double s = p.data.spacing;
		// a spacing below 1 mm (from a file or a script) counts as 0: the
		// end holes only, not a hole every hair's breadth
	if (s > 0 && s < kMinSpacingMm) {
		m_warnings << QStringLiteral("%1: Lochabstand %2 mm ist zu klein, nur die Endlöcher werden gebohrt")
					  .arg(p.data.designation.isEmpty() ? QStringLiteral("Profil") : p.data.designation,
						   QString::number(s, 'g', 6));
		s = 0;
	}
	QList<double> ts;
	if (L <= 2 * e + 1e-6) {
		ts << L / 2;
	} else {
		for (double t = e; t <= L - e + 1e-6; t += (s > 0 ? s : L)) ts << t;
		if (ts.isEmpty() || ts.last() < L - e - 1.0) ts << L - e;
	}
	if (p.data.zero_from_end)
		for (double &t : ts) t = L - t;

	const QPointF dir = (p.end_mm - p.start_mm) / L;
	const QPointF normal(-dir.y(), dir.x());
	QList<double> offsets;
	if (p.data.rows >= 2) {
		const double o = p.data.row_offset > 0 ? p.data.row_offset : p.width_mm / 4;
		offsets << -o << o;
	} else {
		offsets << 0;
	}
	const QString source = p.data.designation.isEmpty()
			? (p.data.role == PanelData::DinRail ? QStringLiteral("Hutschiene")
			   : p.data.role == PanelData::Duct ? QStringLiteral("Kanal") : QStringLiteral("Profil"))
			: p.data.designation;
	for (double t : std::as_const(ts))
		for (double o : std::as_const(offsets)) {
			PanelHole h = p.data.fixing;
			const QPointF c = p.start_mm + dir * t + normal * o;
			h.x = c.x();
			h.y = c.y();
			h.source = source;
			addHole(h);
		}
}

/**
	@brief PanelLayout::addDeviceHoles
	The drilling pattern of the mounting variant in use, turned with the
	device. Pattern coordinates: millimetres from the insertion point,
	x to the right, y upwards, as in EPLAN's drilling pattern.
*/
void PanelLayout::addDeviceHoles(const PanelDevice &d)
{
	if (d.on_rail) return;
	for (const PanelPattern &p : d.patterns)
	{
		if (p.variant != d.variant) continue;
		const double rad = qDegreesToRadians(d.angle);
		const double c = qCos(rad), s = qSin(rad);
		if (p.centred) {
				//table patterns: from the centre of the outline, y up
			const QPointF centre = d.rect_mm.normalized().center();
			for (PanelHole h : p.holes) {
				const double x = h.x, y = h.y;
				h.x = centre.x() + x * c + y * s;
				h.y = centre.y() - x * s + y * c;
				h.angle += d.angle;
				h.source = d.designation;
				addHole(h);
			}
			return;
		}
		for (PanelHole h : p.holes)
		{
				//scene: y down, rotation clockwise; pattern: y up
			const double lx = h.x / m_data.mm_per_unit, ly = -h.y / m_data.mm_per_unit;
			const QPointF scene = d.element->scenePos() + QPointF(lx * c - ly * s, lx * s + ly * c);
			const QPointF mm = toMm(scene);
			h.x = mm.x();
			h.y = mm.y();
			h.angle += d.angle;
			h.source = d.designation;
			addHole(h);
		}
		return;
	}
}

void PanelLayout::addHole(PanelHole hole)
{
	if (hole.x < 0 || hole.y < 0 || hole.x > m_width || hole.y > m_height) {
		m_warnings << QStringLiteral("%1: Loch %2 bei (%3 | %4) liegt außerhalb der Fläche")
						  .arg(hole.source, hole.kindName(), fmt(hole.x), fmt(hole.y));
		return;
	}
	if (insideKeepout(QPointF(hole.x, hole.y))) {
		m_warnings << QStringLiteral("%1: Loch %2 bei (%3 | %4) liegt in einer Sperrfläche – nicht gebohrt")
						  .arg(hole.source, hole.kindName(), fmt(hole.x), fmt(hole.y));
		return;
	}
	for (const PanelHole &other : std::as_const(m_holes))
		if (QLineF(other.x, other.y, hole.x, hole.y).length() < (other.d1 + hole.d1) / 2) {
			m_warnings << QStringLiteral("%1: Loch %2 bei (%3 | %4) überschneidet sich mit %5")
							  .arg(hole.source, hole.kindName(), fmt(hole.x), fmt(hole.y), other.source);
			break;
		}
	m_holes << hole;
}

bool PanelLayout::insideKeepout(const QPointF &mm) const
{
	for (const QRectF &r : m_keepouts)
		if (r.contains(mm)) return true;
	return false;
}

/**
	@brief PanelLayout::cutList
	One line per article of length-variable parts: how many pieces of
	which length (rounded to the millimetre), like EPLAN's mounting list.
*/
QStringList PanelLayout::cutList() const
{
	QMap<QString, QList<int>> pieces;
	for (const PanelProfile &p : m_profiles)
	{
		const QString kind = p.data.role == PanelData::DinRail ? QStringLiteral("Hutschiene")
							 : p.data.role == PanelData::Duct ? QStringLiteral("Kanal %1 mm").arg(qRound(p.width_mm))
							 : QStringLiteral("C-Profil");
		const QString key = p.data.article.isEmpty() ? kind : QStringLiteral("%1 %2").arg(kind, p.data.article);
		pieces[key] << qRound(p.length_mm);
	}
	QStringList out;
	for (auto it = pieces.cbegin(); it != pieces.cend(); ++it)
	{
		QList<int> lengths = it.value();
		std::sort(lengths.begin(), lengths.end(), std::greater<int>());
		QStringList parts;
		int total = 0;
		for (int l : lengths) {parts << QStringLiteral("%1 mm").arg(l); total += l;}
		out << QStringLiteral("%1: %2 Stück (%3), gesamt %4 mm")
				   .arg(it.key()).arg(lengths.size()).arg(parts.join(QStringLiteral(", "))).arg(total);
	}
	return out;
}
