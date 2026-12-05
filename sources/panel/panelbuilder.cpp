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
#include "panelbuilder.h"

#include "panelcommands.h"
#include "panellayout.h"
#include "../QPropertyUndoCommand/qpropertyundocommand.h"
#include "../ElementsCollection/elementslocation.h"
#include "../ElementsCollection/xmlelementcollection.h"
#include "../NameList/nameslist.h"
#include "../TerminalStrip/GraphicsItem/terminalstripdrawerhelpers.h"
#include "../TerminalStrip/physicalterminal.h"
#include "../TerminalStrip/realterminal.h"
#include "../TerminalStrip/terminalstrip.h"
#include "../diagram.h"
#include "../diagramcontext.h"
#include "../factory/elementfactory.h"
#include "../qet.h"
#include "../qetapp.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetproject.h"
#include "../qetversion.h"
#include "../undocommand/addgraphicsobjectcommand.h"
#include "../undocommand/promoteshapecommand.h"

#include <QHash>
#include <QMetaEnum>
#include <QSet>
#include <QUndoStack>
#include <QUuid>

#include <algorithm>

namespace {
QRectF sceneRectOf(QetShapeItem *shape)
{
	return shape->mapToScene(shape->rect().normalized()).boundingRect();
}

QString num(double v)
{
	return QString::number(v, 'f', 1);
}

	/// a drilled or a tapped hole: drawn as an ellipse
bool isRound(const PanelData &data)
{
	return data.role == PanelData::Cutout
			&& (data.cutout.type == PanelHole::Drill || data.cutout.type == PanelHole::Thread);
}

	/// width of a 35 mm DIN rail (EN 60715)
const double kRailWidthMm = 35;

	/// a horizontal DIN rail of a surface with the room it leaves
struct Rail
{
	QRectF r;          ///< scene
	double cursor = 0; ///< scene x where the next device goes
	double room = 0;   ///< scene height a device centred on it may have
};

	/// the horizontal DIN rails of @p layout, top to bottom, each with the
	/// free run after what lies on it already and the room between the
	/// parts above and below it
QList<Rail> railsOf(const PanelLayout &layout)
{
	const double k = layout.mmPerUnit();
	const QRectF plate = layout.sceneRect();
	QList<Rail> rails;
	for (const PanelProfile &p : layout.profiles()) {
		if (p.data.role != PanelData::DinRail || !p.shape) continue;
		const QRectF r = sceneRectOf(p.shape);
		if (r.width() < r.height()) continue;
		double above = r.top() - plate.top(), below = plate.bottom() - r.bottom();
		for (const PanelProfile &o : layout.profiles()) {
			if (!o.shape || o.shape == p.shape) continue;
			const QRectF q = sceneRectOf(o.shape);
			if (q.right() <= r.left() || q.left() >= r.right()) continue;
			if (q.bottom() <= r.top()) above = qMin(above, r.top() - q.bottom());
			else if (q.top() >= r.bottom()) below = qMin(below, q.top() - r.bottom());
		}
		Rail rail;
		rail.r = r;
		rail.room = r.height() + 2 * qMin(above, below);
		rail.cursor = r.left() + 5 / k;
		for (const PanelDevice &d : layout.devices()) {
			const QRectF dr = layout.toSceneRect(d.rect_mm);
			if (dr.intersects(r)) rail.cursor = qMax(rail.cursor, dr.right());
		}
		rails << rail;
	}
	std::sort(rails.begin(), rails.end(), [](const Rail &a, const Rail &b) {return a.r.top() < b.r.top();});
	return rails;
}

	/// the place of a device of ws x hs scene units on the first rail
	/// with room for it, centred on the rail
bool railSpot(QList<Rail> &rails, double ws, double hs, double k, QPointF *pos)
{
	for (Rail &rail : rails)
		if (rail.cursor + ws <= rail.r.right() - 2 / k && hs <= rail.room) {
			*pos = QPointF(rail.cursor, rail.r.center().y() - hs / 2);
			rail.cursor += ws;
			return true;
		}
	return false;
}
}

bool PanelBuilder::railSpot(QetShapeItem *surface, double w_mm, double h_mm, QPointF *pos,
							double middle_offset_mm)
{
	if (!surface || !pos) return false;
	const PanelLayout layout(surface);
	const double k = layout.mmPerUnit() > 0 ? layout.mmPerUnit() : 1;
	QList<Rail> rails = railsOf(layout);
	if (!::railSpot(rails, w_mm / k, h_mm / k, k, pos)) return false;
	pos->ry() -= middle_offset_mm / k;
	return true;
}

QetShapeItem *PanelBuilder::addPart(Diagram *d, const QRectF &r, const PanelData &data,
									const QString &undo_text)
{
	return addPart(d, r, data, undo_text, isRound(data));
}

QetShapeItem *PanelBuilder::addPart(Diagram *d, const QRectF &r, const PanelData &data,
									const QString &undo_text, bool ellipse)
{
	if (!d || r.isEmpty()) return nullptr;
	auto *shape = new QetShapeItem(r.topLeft(), r.bottomRight(),
								   ellipse ? QetShapeItem::Ellipse : QetShapeItem::Rectangle);
	QPen pen = shape->pen();
	if (data.role == PanelData::Keepout) pen.setStyle(Qt::DashDotLine);
	shape->setPen(pen);
		// colours of the EPLAN Pro Panel mounting layout: ducts teal, DIN
		// rails orange, the plate light grey
	if (data.role == PanelData::Surface)
		shape->setBrush(QColor(228, 228, 228));
	else if (data.role == PanelData::Duct)
		shape->setBrush(QColor(72, 160, 160));
	else if (data.role == PanelData::DinRail)
		shape->setBrush(QColor(240, 140, 50));
	else if (data.role == PanelData::CProfile)
		shape->setBrush(QColor(170, 170, 170));
	else if (data.role == PanelData::Keepout)
		shape->setBrush(QBrush(QColor(200, 0, 0), Qt::DiagCrossPattern));
	else if (data.role == PanelData::Cutout)
		shape->setBrush(QColor(255, 255, 255));
	shape->setPanelData(data);
	d->addItem(shape);
	auto *cmd = new QUndoCommand(undo_text);
	new AddGraphicsObjectCommand(shape, d, QPointF(), cmd);
	d->undoStack().push(cmd);
	d->clearSelection();
	shape->setSelected(true);
	return shape;
}

double PanelBuilder::fittingScale(Diagram *d, double w, double h)
{
	const QRectF area = d ? d->border_and_titleblock.insideBorderRect().adjusted(20, 20, -20, -20) : QRectF();
	const QList<double> scales = {0.25, 0.5, 1, 2, 2.5, 5, 10, 20};
	if (area.isEmpty()) return 1;
	for (double k : scales)
		if (w / k <= area.width() && h / k <= area.height()) return k;
	return scales.last();
}

QetShapeItem *PanelBuilder::addSurface(Diagram *d, double w, double h, PanelData data)
{
	if (!d || w <= 0 || h <= 0) return nullptr;
	data.role = PanelData::Surface;
	if (data.mm_per_unit <= 0) data.mm_per_unit = fittingScale(d, w, h);
	const QPointF at = d->border_and_titleblock.insideBorderRect().topLeft() + QPointF(20, 20);
	const QRectF r(at, QSizeF(w / data.mm_per_unit, h / data.mm_per_unit));
	return addPart(d, r, data, tr("insert mounting surface %1").arg(data.designation).trimmed());
}

QetShapeItem *PanelBuilder::addProfile(QetShapeItem *surface, const PanelData &data, bool horizontal,
									   double length, double width, double centre)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || !data.isLengthPart() || length <= 0 || width <= 0) return nullptr;
	const PanelLayout layout(surface);
	QPointF a, b;
	if (horizontal) {
		const double x0 = (layout.widthMm() - length) / 2;
		a = QPointF(x0, centre - width / 2);
		b = QPointF(x0 + length, centre + width / 2);
	} else {
		const double y0 = (layout.heightMm() - length) / 2;
		a = QPointF(centre - width / 2, y0);
		b = QPointF(centre + width / 2, y0 + length);
	}
	const QString what = data.role == PanelData::DinRail ? tr("insert DIN rail") : tr("insert cable duct");
	return addPart(d, layout.toSceneRect(QRectF(a, b)), data, what);
}

int PanelBuilder::suggestedRows(double height_mm, double duct_mm)
{
		// a row of devices needs about 220 mm between two ducts
	return qMax(1, int((height_mm - duct_mm) / (duct_mm + 220)));
}

int PanelBuilder::addGrid(QetShapeItem *surface, int rows, double duct_mm)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || rows < 1 || duct_mm <= 0) return 0;
	const PanelLayout layout(surface);
	const double W = layout.widthMm(), H = layout.heightMm(), dw = duct_mm;
	const double row_h = (H - 2 * dw - (rows - 1) * dw) / rows;
	if (row_h < 60 || W < 3 * dw) return 0;

	int added = 0, duct_no = 0, rail_no = 0;
	auto add = [&](PanelData::Role role, double x0, double y0, double x1, double y1, const QString &name) {
		PanelData data = PanelData::defaults(role);
		data.designation = name;
		const QRectF r = layout.toSceneRect(QRectF(QPointF(x0, y0), QPointF(x1, y1)));
		if (addPart(d, r, data, name, false)) ++added;
	};
	d->undoStack().beginMacro(tr("insert DIN rails and cable ducts"));
		// ducts on the left and right edge over the full height
	add(PanelData::Duct, 0, 0, dw, H, QStringLiteral("-KK%1").arg(++duct_no));
	add(PanelData::Duct, W - dw, 0, W, H, QStringLiteral("-KK%1").arg(++duct_no));
		// ducts across: bottom, between the rows, top
	for (int i = 0; i <= rows; ++i) {
		const double y = i == 0 ? 0 : i == rows ? H - dw : dw + i * row_h + (i - 1) * dw;
		add(PanelData::Duct, dw, y, W - dw, y + dw, QStringLiteral("-KK%1").arg(++duct_no));
	}
		// one DIN rail (35 mm, EN 60715) in the middle of each row
	for (int i = 0; i < rows; ++i) {
		const double c = dw + i * (row_h + dw) + row_h / 2;
		add(PanelData::DinRail, dw + 10, c - kRailWidthMm / 2, W - dw - 10, c + kRailWidthMm / 2,
			QStringLiteral("-HS%1").arg(++rail_no));
	}
	d->undoStack().endMacro();
	return added;
}

QetShapeItem *PanelBuilder::addCutout(QetShapeItem *surface, const PanelHole &hole, const QString &designation)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || hole.d1 <= 0) return nullptr;
	const PanelLayout layout(surface);
	PanelData data = PanelData::defaults(PanelData::Cutout);
	data.designation = designation;
	data.cutout = hole;
	data.cutout.x = data.cutout.y = 0;
	const bool long_kind = hole.type == PanelHole::Rectangle || hole.type == PanelHole::Slot;
	if (long_kind && data.cutout.d2 <= 0) data.cutout.d2 = data.cutout.d1;
	const double w = data.cutout.d1, h = long_kind ? data.cutout.d2 : data.cutout.d1;
	const QRectF mm(hole.x - w / 2, hole.y - h / 2, w, h);
	return addPart(d, layout.toSceneRect(mm), data, tr("insert cut-out"));
}

QetShapeItem *PanelBuilder::addKeepout(QetShapeItem *surface, const QRectF &rect_mm)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || rect_mm.isEmpty()) return nullptr;
	const PanelLayout layout(surface);
	return addPart(d, layout.toSceneRect(rect_mm), PanelData::defaults(PanelData::Keepout),
				   tr("insert keep-out area"));
}

QUndoCommand *PanelBuilder::changeData(QetShapeItem *shape, const PanelData &data, double k)
{
	if (!shape) return nullptr;
	const PanelData old = shape->panelData();
	const QRectF r = shape->rect().normalized();
	QRectF n = r;
	if (data.role == PanelData::Cutout && data.cutout.d1 > 0 && k > 0) {
		const bool long_cut = data.cutout.type == PanelHole::Rectangle || data.cutout.type == PanelHole::Slot;
		const double w = data.cutout.d1 / k;
		const double h = (long_cut && data.cutout.d2 > 0 ? data.cutout.d2 : data.cutout.d1) / k;
		n = QRectF(r.center() - QPointF(w / 2, h / 2), QSizeF(w, h));
	}
	const QetShapeItem::ShapeType type = isRound(data) ? QetShapeItem::Ellipse : QetShapeItem::Rectangle;
	const bool new_type = data.role == PanelData::Cutout && shape->shapeType() != type
						  && (shape->shapeType() == QetShapeItem::Rectangle
							  || shape->shapeType() == QetShapeItem::Ellipse);
	if (data == old && n == r && !new_type) return nullptr;

	const QString text = QCoreApplication::translate("ChangePanelDataCommand", "edit cabinet layout data");
	if (new_type) {
			// round <-> rectangular: another kind of shape, so the whole
			// state of the shape (kind, geometry, data) in one snapshot
		const QDomElement before = shape->snapshotXml();
		QDomDocument doc;
		QDomElement after = doc.importNode(before, true).toElement();
		doc.appendChild(after);
		const QMetaEnum me = QMetaEnum::fromType<QetShapeItem::ShapeType>();
		after.setAttribute(QStringLiteral("type"), QString::fromLatin1(me.valueToKey(type)));
		after.setAttribute(QStringLiteral("x1"), n.left());
		after.setAttribute(QStringLiteral("y1"), n.top());
		after.setAttribute(QStringLiteral("x2"), n.right());
		after.setAttribute(QStringLiteral("y2"), n.bottom());
		after.removeAttribute(QStringLiteral("rx"));
		after.removeAttribute(QStringLiteral("ry"));
		const QDomElement arc = after.firstChildElement(QStringLiteral("arc"));
		if (!arc.isNull()) after.removeChild(arc);
		const QDomElement panel = after.firstChildElement(QStringLiteral("panel"));
		if (!panel.isNull()) after.replaceChild(data.toXml(doc), panel);
		else after.appendChild(data.toXml(doc));
		auto *cmd = new PromoteShapeCommand(shape, before, after);
		cmd->setText(text);
		return cmd;
	}
	auto *cmd = new ChangePanelDataCommand(shape, data);
	if (n != r) new QPropertyUndoCommand(shape, "rect", QVariant(r), QVariant(n), cmd);
	return cmd;
}

QList<PanelBuilder::Candidate> PanelBuilder::candidates(Diagram *diagram)
{
	QList<Candidate> out;
	QETProject *project = diagram ? diagram->project() : nullptr;
	if (!project) return out;
	const QList<Diagram *> folios = project->diagrams();
	QSet<QString> placed;
	for (Diagram *folio : folios)
		if (!PanelLayout::surfaces(folio).isEmpty())
			for (Element *e : folio->elements()) {
				const QString of = e->elementInformations().value(QStringLiteral("panel_of")).toString();
				if (!of.isEmpty()) placed << of;
			}
	QSet<QString> seen;
	for (Diagram *folio : folios) {
		if (!PanelLayout::surfaces(folio).isEmpty()) continue;
		for (Element *e : folio->elements()) {
			const int t = e->linkType();
			if (t != Element::Simple && t != Element::Master) continue;
			const QString label = e->actualLabel().trimmed();
			if (label.isEmpty() || seen.contains(label)) continue;
			seen << label;
			Candidate c;
			c.element = e;
			c.label = label;
			c.width_mm = PanelLayout::infoNumber(e, QStringLiteral("width_mm"));
			c.height_mm = PanelLayout::infoNumber(e, QStringLiteral("height_mm"));
			c.depth_mm = PanelLayout::infoNumber(e, QStringLiteral("depth_mm"));
			c.key = PanelLayout::deviceTag(e).key();
			c.placed = placed.contains(c.key) || placed.contains(label);
			out << c;
		}
	}
	std::sort(out.begin(), out.end(), [](const Candidate &a, const Candidate &b) {
		return QString::localeAwareCompare(a.label, b.label) < 0;
	});
	return out;
}

int PanelBuilder::placeDevices(QetShapeItem *surface, const QList<Candidate> &devices, QStringList *report)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || !d->project()) return 0;
	const PanelLayout layout(surface);
	const double k = layout.mmPerUnit();
	const QRectF plate = layout.sceneRect();
	QList<Rail> rails = railsOf(layout);
	QPointF free_pos = plate.topLeft() + QPointF(20 / k, 20 / k);
	double free_row_h = 0;

	auto *macro = new QUndoCommand(tr("place devices on %1").arg(layout.name()));
	int created = 0;
	QStringList no_size, too_big;
	for (const Candidate &c : devices)
	{
		if (c.width_mm <= 0 || c.height_mm <= 0) {no_size << c.label; continue;}
		if (c.width_mm > layout.widthMm() || c.height_mm > layout.heightMm()) {
			too_big << QStringLiteral("%1 (%2 x %3 mm)").arg(c.label, num(c.width_mm), num(c.height_mm));
			continue;
		}
		QDomDocument doc;
		const QDomElement patterns = c.element
				? c.element->location().xml().firstChildElement(QStringLiteral("drillingpatterns"))
				: QDomElement();
		DiagramContext info = c.info;
		info.addValue(QStringLiteral("panel_of"), c.key.isEmpty() ? c.label : c.key, false);
		const QDomElement def = deviceDefinition(doc, c.label, c.title.isEmpty() ? c.label : c.title,
												 c.width_mm, c.height_mm, c.depth_mm, k, info, patterns,
												 c.graphic);
		const double ws = c.width_mm / k, hs = c.height_mm / k;
		QPointF pos;
		if (::railSpot(rails, ws, hs, k, &pos)) {
				// EPLAN's middle offset: the device centre above the rail centre line
			pos.ry() -= PanelLayout::infoNumber(c.element, QStringLiteral("middle_offset_mm")) / k;
		} else {
			if (free_pos.x() + ws > plate.right() - 20 / k) {
				free_pos = QPointF(plate.left() + 20 / k, free_pos.y() + free_row_h + 10 / k);
				free_row_h = 0;
			}
			pos = free_pos;
			free_pos.rx() += ws + 10 / k;
			free_row_h = qMax(free_row_h, hs);
		}
		if (addDevice(d, def, c.label, pos, macro)) ++created;
	}
	if (created) d->undoStack().push(macro);
	else delete macro;
	if (report) {
		if (!no_size.isEmpty())
			*report << tr("Without a size, not placed: %1").arg(no_size.join(QStringLiteral(", ")));
		if (!too_big.isEmpty())
			*report << tr("Larger than the mounting surface, not placed: %1").arg(too_big.join(QStringLiteral(", ")));
	}
	return created;
}

QList<double> PanelBuilder::terminalWidths(TerminalStrip *strip)
{
	QList<double> out;
	if (!strip) return out;
	for (const QSharedPointer<PhysicalTerminal> &phy : strip->physicalTerminal()) {
		double w = 0;
		for (const QSharedPointer<RealTerminal> &real : phy->realTerminals())
			w = qMax(w, double(real->widthMm()));
		out << (w > 0 ? w : double(TerminalStripDrawer::Helpers::referenceTerminalWidthMm()));
	}
	return out;
}

Element *PanelBuilder::placeTerminalStrip(QetShapeItem *surface, const QString &name,
										  const QList<double> &widths, double height_mm)
{
	auto *d = surface ? qobject_cast<Diagram *>(surface->scene()) : nullptr;
	if (!d || !d->project() || widths.isEmpty() || height_mm <= 0) return nullptr;
	const PanelLayout layout(surface);
	const double k = layout.mmPerUnit();
	double length = 0;
	QList<double> dividers;
	for (double w : widths) {
		length += w;
		dividers << length;
	}
	dividers.removeLast();
	QList<Rail> rails = railsOf(layout);
	QPointF pos;
	if (!::railSpot(rails, length / k, height_mm / k, k, &pos)) return nullptr;
	QDomDocument doc;
	const QString key = QStringLiteral("strip:") + name;
	const QDomElement def = deviceDefinition(doc, name, tr("Terminal strip %1").arg(name), length, height_mm,
											 0, k, key, QDomElement(), dividers);
	auto *cmd = new QUndoCommand(tr("place terminal strip %1").arg(name));
	Element *e = addDevice(d, def, name, pos, cmd);
	if (e) d->undoStack().push(cmd);
	else delete cmd;
	return e;
}

QDomElement PanelBuilder::deviceDefinition(QDomDocument &doc, const QString &label, const QString &title,
										   double w_mm, double h_mm, double d_mm, double k,
										   const QString &panel_of, const QDomElement &patterns,
										   const QList<double> &dividers_mm)
{
	DiagramContext info;
	info.addValue(QStringLiteral("panel_of"), panel_of, false);
	return deviceDefinition(doc, label, title, w_mm, h_mm, d_mm, k, info, patterns, PanelOutline(),
							dividers_mm);
}

/**
	@brief The definition of the 2D panel representation of a device: a
	rectangle of the device's real size at the drawing scale, with its
	designation, and the device's drilling patterns, sizes and STEP model.
	A thumbnail element: it stays out of the bill of materials, the
	schematic device is the one that is ordered.
*/
QDomElement PanelBuilder::deviceDefinition(QDomDocument &doc, const QString &label, const QString &title,
										   double w_mm, double h_mm, double d_mm, double k,
										   const DiagramContext &source_info, const QDomElement &patterns,
										   const PanelOutline &graphic, const QList<double> &dividers_mm)
{
	const int w = qMax(4, qRound(w_mm / k));
	const int h = qMax(4, qRound(h_mm / k));
	QDomElement definition = doc.createElement(QStringLiteral("definition"));
	definition.setAttribute(QStringLiteral("version"), QetVersion::currentVersion().toString());
	definition.setAttribute(QStringLiteral("type"), QStringLiteral("element"));
	definition.setAttribute(QStringLiteral("link_type"), QStringLiteral("thumbnail"));
	definition.setAttribute(QStringLiteral("width"), w);
	definition.setAttribute(QStringLiteral("height"), h);
	definition.setAttribute(QStringLiteral("hotspot_x"), 0);
	definition.setAttribute(QStringLiteral("hotspot_y"), 0);
	doc.appendChild(definition);

	QDomElement uuid = doc.createElement(QStringLiteral("uuid"));
	uuid.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
	definition.appendChild(uuid);

	NamesList names;
	names.addName(QStringLiteral("en"), title);
	names.addName(QStringLiteral("de"), title);
	definition.appendChild(names.toXml(doc));

	DiagramContext infos;
	infos.addValue(QStringLiteral("label"), label);
	for (const QString &key : {QStringLiteral("manufacturer"), QStringLiteral("manufacturer_reference"),
							   QStringLiteral("designation"), QStringLiteral("description"),
							   QStringLiteral("step_file"), QStringLiteral("mount_variant"),
							   QStringLiteral("snap_height_mm"), QStringLiteral("middle_offset_mm"),
							   QStringLiteral("power_loss_w"), QStringLiteral("clearance_mm"),
							   QStringLiteral("terminal_count"), QStringLiteral("panel_of")})
		if (!source_info.value(key).toString().isEmpty())
			infos.addValue(key, source_info.value(key), false);
	infos.addValue(QStringLiteral("width_mm"), QString::number(w_mm, 'f', 1), false);
	infos.addValue(QStringLiteral("height_mm"), QString::number(h_mm, 'f', 1), false);
	infos.addValue(QStringLiteral("depth_mm"), QString::number(d_mm, 'f', 1), false);
	QDomElement informations = doc.createElement(QStringLiteral("elementInformations"));
	infos.toXml(informations, QStringLiteral("elementInformation"));
	definition.appendChild(informations);

	if (!patterns.isNull()) definition.appendChild(doc.importNode(patterns, true));

	QDomElement description = doc.createElement(QStringLiteral("description"));
	QDomElement rect = doc.createElement(QStringLiteral("rect"));
	rect.setAttribute(QStringLiteral("x"), 0);
	rect.setAttribute(QStringLiteral("y"), 0);
	rect.setAttribute(QStringLiteral("width"), w);
	rect.setAttribute(QStringLiteral("height"), h);
	rect.setAttribute(QStringLiteral("rx"), 0);
	rect.setAttribute(QStringLiteral("ry"), 0);
	rect.setAttribute(QStringLiteral("style"), graphic.isEmpty()
					  ? QStringLiteral("line-style:normal;line-weight:normal;filling:white;color:black")
					  : QStringLiteral("line-style:normal;line-weight:none;filling:white;color:white"));
	rect.setAttribute(QStringLiteral("antialias"), QStringLiteral("false"));
	description.appendChild(rect);
		// the terminals of a strip: a line between two of them
	for (double x_mm : dividers_mm) {
		const QString x = QString::number(x_mm / k, 'f', 2);
		QDomElement line = doc.createElement(QStringLiteral("line"));
		line.setAttribute(QStringLiteral("x1"), x);
		line.setAttribute(QStringLiteral("y1"), 0);
		line.setAttribute(QStringLiteral("x2"), x);
		line.setAttribute(QStringLiteral("y2"), h);
		line.setAttribute(QStringLiteral("end1"), QStringLiteral("none"));
		line.setAttribute(QStringLiteral("end2"), QStringLiteral("none"));
		line.setAttribute(QStringLiteral("length1"), 1.5);
		line.setAttribute(QStringLiteral("length2"), 1.5);
		line.setAttribute(QStringLiteral("style"), QStringLiteral("line-style:normal;line-weight:thin;filling:none;color:black"));
		line.setAttribute(QStringLiteral("antialias"), QStringLiteral("false"));
		description.appendChild(line);
	}

		// the manufacturer's panel layout drawing, fitted into the outline
	if (!graphic.isEmpty() && graphic.width > 0 && graphic.height > 0) {
		const double sx = w / graphic.width, sy = h / graphic.height;
		auto px = [&](const QPointF &p) {return QPointF(p.x() * sx, (graphic.height - p.y()) * sy);};
		const QString style = QStringLiteral("line-style:normal;line-weight:thin;filling:none;color:black");
		int count = 0;
		for (const QLineF &l : graphic.lines) {
			const QPointF a = px(l.p1()), b = px(l.p2());
				// what is too small to see at this scale is left out
			if (QLineF(a, b).length() < 0.3) continue;
			if (++count > 12000) break;
			QDomElement e = doc.createElement(QStringLiteral("line"));
			e.setAttribute(QStringLiteral("x1"), QString::number(a.x(), 'f', 2));
			e.setAttribute(QStringLiteral("y1"), QString::number(a.y(), 'f', 2));
			e.setAttribute(QStringLiteral("x2"), QString::number(b.x(), 'f', 2));
			e.setAttribute(QStringLiteral("y2"), QString::number(b.y(), 'f', 2));
			e.setAttribute(QStringLiteral("end1"), QStringLiteral("none"));
			e.setAttribute(QStringLiteral("end2"), QStringLiteral("none"));
			e.setAttribute(QStringLiteral("length1"), 1.5);
			e.setAttribute(QStringLiteral("length2"), 1.5);
			e.setAttribute(QStringLiteral("style"), style);
			e.setAttribute(QStringLiteral("antialias"), QStringLiteral("true"));
			description.appendChild(e);
		}
		for (const PanelOutline::Arc &a : graphic.arcs) {
			if (a.r * sx < 0.15) continue;
			if (++count > 12000) break;
			const QPointF c = px(a.centre);
			const double rx = a.r * sx, ry = a.r * sy;
			QDomElement e = doc.createElement(a.isCircle() ? QStringLiteral("ellipse") : QStringLiteral("arc"));
			e.setAttribute(QStringLiteral("x"), QString::number(c.x() - rx, 'f', 2));
			e.setAttribute(QStringLiteral("y"), QString::number(c.y() - ry, 'f', 2));
			e.setAttribute(QStringLiteral("width"), QString::number(2 * rx, 'f', 2));
			e.setAttribute(QStringLiteral("height"), QString::number(2 * ry, 'f', 2));
			if (!a.isCircle()) {
				double span = a.a1 - a.a0;
				while (span <= 0) span += 360;
				e.setAttribute(QStringLiteral("start"), QString::number(a.a0, 'f', 2));
				e.setAttribute(QStringLiteral("angle"), QString::number(span, 'f', 2));
			}
			e.setAttribute(QStringLiteral("style"), style);
			e.setAttribute(QStringLiteral("antialias"), QStringLiteral("true"));
			description.appendChild(e);
		}
	}

		// the designation, turned upright when the device is narrow like
		// a terminal or a circuit breaker
	const bool upright = graphic.isEmpty() && h > w * 1.5 && label.size() * 6 + 4 > w;
		// with the manufacturer's drawing the designation stands above the
		// device, like in EPLAN's mounting layout; over a narrow device it
		// stands upright so neighbours do not run into each other
	const bool above = !graphic.isEmpty();
	const bool above_up = above && label.size() * 4 > w;
	QDomElement text = doc.createElement(QStringLiteral("dynamic_text"));
	text.setAttribute(QStringLiteral("x"), upright ? w / 2 + 4 : (above_up ? w / 2 - 4 : (above ? 0 : 2)));
	text.setAttribute(QStringLiteral("y"), upright ? 2 : (above_up ? -2 : (above ? -13 : h / 2 - 6)));
	text.setAttribute(QStringLiteral("z"), 1);
	text.setAttribute(QStringLiteral("rotation"), upright ? 90 : (above_up ? 270 : 0));
	text.setAttribute(QStringLiteral("text_width"), -1);
	text.setAttribute(QStringLiteral("Halignment"), QStringLiteral("AlignLeft"));
	text.setAttribute(QStringLiteral("Valignment"), QStringLiteral("AlignTop"));
	text.setAttribute(QStringLiteral("frame"), QStringLiteral("false"));
	text.setAttribute(QStringLiteral("keep_visual_rotation"), QStringLiteral("false"));
	text.setAttribute(QStringLiteral("text_from"), QStringLiteral("ElementInfo"));
	text.setAttribute(QStringLiteral("uuid"), QUuid::createUuid().toString());
		// above a device the text is no larger than the device is wide
		// (upright) or than fits its width (across), at most 6, at least 3
	int font_size = qBound(5, qMin(w, h) / 4, 9);
	if (above_up) font_size = qBound(3, int(w * 0.9), 6);
	else if (above) font_size = qBound(3, int(w / qMax(1.0, label.size() * 0.6)), 6);
	text.setAttribute(QStringLiteral("font"), QETApp::dynamicTextsItemFont(font_size).toString());
	QDomElement cache = doc.createElement(QStringLiteral("text"));
	cache.appendChild(doc.createTextNode(label));
	text.appendChild(cache);
	QDomElement info_name = doc.createElement(QStringLiteral("info_name"));
	info_name.appendChild(doc.createTextNode(QStringLiteral("label")));
	text.appendChild(info_name);
	description.appendChild(text);
	definition.appendChild(description);
	return definition;
}

/**
	@brief PanelBuilder::addDevice
	The element of @p definition in the project's embedded collection
	(folder import/cabinet_layout), placed at @p pos. The definition
	belongs to the undo step (EmbedPanelElementCommand): undoing the
	placement leaves no unused element behind in the project.
*/
Element *PanelBuilder::addDevice(Diagram *d, const QDomElement &definition, const QString &label,
								 const QPointF &pos, QUndoCommand *parent)
{
	XmlElementCollection *collection = d->project()->embeddedElementCollection();
	if (!collection) return nullptr;
		// the folder the fork always used, so a project keeps one folder
	const QString dir_name = QStringLiteral("Cabinet layout");
	const QString dir_path = QStringLiteral("import/") + dir_name;
	const bool made_dir = !collection->exist(dir_path);
	if (made_dir) {
		NamesList names;
		names.addName(QStringLiteral("en"), dir_name);
		names.addName(QStringLiteral("de"), QStringLiteral("Schaltschrankaufbau"));
		if (!collection->createDir(QStringLiteral("import"), dir_name, names)) return nullptr;
	}
	QString base = QET::stringToFileName(label);
	if (base.isEmpty()) base = QStringLiteral("device");
	const QString file_name = base + QLatin1Char('-') + QUuid::createUuid().toString(QUuid::Id128).left(8)
							  + QStringLiteral(".elmt");
	const QString path = dir_path + QLatin1Char('/') + file_name;
	if (!collection->addElementDefinition(dir_path, file_name, definition)) return nullptr;
	int state = 0;
	Element *element = ElementFactory::Instance()->createElement(
				ElementsLocation(path, d->project()), nullptr, &state);
	if (state || !element) {
		delete element;
		collection->removeElement(path);
		if (made_dir) collection->removeDir(dir_path);
		return nullptr;
	}
	element->setPos(pos);
	d->addItem(element);
	QUndoCommand *cmd = parent ? parent : new QUndoCommand(tr("place %1").arg(label));
		// children are redone in order and undone in reverse: the
		// definition comes before the element and goes after it
	new EmbedPanelElementCommand(d->project(), dir_path, file_name, definition, made_dir, cmd);
	new AddGraphicsObjectCommand(element, d, pos, cmd);
	if (!parent) d->undoStack().push(cmd);
	d->project()->setModified(true);
	return element;
}
