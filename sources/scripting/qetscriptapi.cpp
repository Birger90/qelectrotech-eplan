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
#include "qetscriptapi.h"
#include "../revision/projectrevisions.h"
#include "../projectcheck.h"
#include "../plc/tiaplctags.h"
#include "../safety/iso13849.h"
#include "../plc/simaticml.h"
#include "../import/portals/manufacturerportals.h"
#include "../import/portals/partfetcher.h"

#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QEventLoop>
#include <QRegularExpression>
#include <optional>

#include "../ElementsCollection/elementslocation.h"
#include "../QPropertyUndoCommand/qpropertyundocommand.h"
#include "../cli_export.h"
#include "../dataBase/qetdbfile.h"
#include "../diagram.h"
#include "../bomexport.h"
#include "../marking/markingexport.h"
#include "../marking/thmjob.h"
#include "../marking/thmlayouts.h"
#include "../marking/thmprinters.h"
#include "../purchase/purchasefetch.h"
#include "../purchase/purchaselist.h"
#include "../marking/mprintpro.h"
#include "../cablelist/cablelistrows.h"
#include "../cablelist/cablequerywidget.h"
#include "../dataBase/ui/elementquerywidget.h"
#include "../dataBase/ui/summaryquerywidget.h"
#include "../diagramcontent.h"
#include "../diagramview.h"
#include "../factory/elementfactory.h"
#include "../TerminalStrip/drawnterminals.h"
#include "../imagedrop.h"
#include "../factory/qetgraphicstablefactory.h"
#include "../factory/ui/addtabledialog.h"
#include "../qet.h"
#include "../qetgraphicsitem/ViewItem/qetgraphicstableitem.h"
#include "../textclearance.h"
#include "../qetgraphicsitem/element.h"
#include "../qetmessagebox.h"
#include "../dataBase/projectdatabase.h"
#include "../qetapp.h"
#include "../qetproject.h"
#include "../projectlock.h"
#include "../qetresult.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/conductortextitem.h"
#include "../conductorsegment.h"
#include "../conductorrouter.h"
#include "../qetgraphicsitem/diagramimageitem.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../panel/panelcommands.h"
#include "../panel/paneldxf.h"
#include "../panel/panellayout.h"
#include "../panel/panelstep.h"
#include "../panel/panel3dview.h"
#include "../panel/panelassistant.h"
#include "../panel/panelclimate.h"
#include "../panel/panelwiring.h"
#include "../panel/panelimport.h"
#include "../panel/panelmenu.h"
#include "../import/eplandxf/eplanpartimporter.h"
#include "../import/eplandxf/dataportalclient.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include "../utils/qetsettings.h"
#include "assistantinfo.h"

// See diagrameventaddpdf.h: a missing QtPdf module (or Qt < 6.4) is not
// fatal at build time, so addPdfPage() is always declared -- a script
// asking qet.addPdfPage exists must never get "not a function" for a
// reason it has no way to discover -- and logs a clear refusal instead of
// failing to compile.
#ifdef QET_HAS_QTPDF
#include <QPdfDocument>
#include <QPainter>
#endif
#include <QPageSize>
#include <cmath>
#include <qetgraphicsitem/dynamicelementtextitem.h>
#include <qetgraphicsitem/independenttextitem.h>
#include <qetgraphicsitem/qetshapeitem.h>
#include <undocommand/mirrorselectioncommand.h>
#include <undocommand/promoteshapecommand.h>
#include <TerminalStrip/UndoCommand/addterminalstripcommand.h>
#include <TerminalStrip/UndoCommand/addterminaltostripcommand.h>
#include <TerminalStrip/UndoCommand/bridgeterminalscommand.h>
#include <TerminalStrip/UndoCommand/changeterminalstripdata.h>
#include <TerminalStrip/UndoCommand/groupterminalscommand.h>
#include <TerminalStrip/UndoCommand/sortterminalstripcommand.h>
#include <TerminalStrip/GraphicsItem/terminalstripitem.h>
#include <TerminalStrip/physicalterminal.h>
#include <TerminalStrip/realterminal.h>
#include <TerminalStrip/terminalstrip.h>
#include <TerminalStrip/terminalstripbridge.h>
#include <undocommand/changeelementdatacommand.h>
#include <autoNum/autonumschemecommand.h>
#include <autoNum/elementautonumschemecommand.h>
#include <autoNum/assignvariables.h>
#include <autoNum/numerotationcontext.h>
#include <borderproperties.h>
#include <titleblock/templatescollection.h>
#include <diagramcommands.h>
#include <placerename.h>
#include <symboltextplacement.h>
#include <qetgraphicsitem/terminal.h>
#include <qetgraphicsitem/terminalelement.h>
#include <qetinformation.h>
#include <titleblockproperties.h>
#include <undocommand/addgraphicsobjectcommand.h>
#include <undocommand/addelementtextcommand.h>
#include <undocommand/changeelementinformationcommand.h>
#include <undocommand/changetitleblockcommand.h>
#include <undocommand/deleteqgraphicsitemcommand.h>
#include <undocommand/linkelementcommand.h>
#include <undocommand/reportstarcommand.h>
#include <undocommand/pairrepresentation.h>
#include <projectcheck/checkfixes.h>
#include <autoNum/wirenumberpattern.h>
#include <plc/plcaddressing.h>
#include <QFile>
#include <network/networkaddresses.h>
#include <qetgraphicsitem/reportelement.h>
#include <undocommand/removediagramcommand.h>
#include <utils/conductorcreator.h>

#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QDir>
#include <QDomDocument>
#include <QFileInfo>
#include <cable/addcablecommand.h>
#include <cable/cable.h>
#include <cable/cablemanager.h>
#include <cable/cablepart.h>
#include <QFont>
#include <QImage>
#include <QPixmap>
#include <QTextStream>
#include <QUndoCommand>
#include "../functiontemplates/functiontemplate.h"
#include <QtMath>

QetScriptApi::QetScriptApi(QETProject *project, DiagramView *view, QObject *parent) :
	QObject(parent),
	m_project(project),
	m_view(view)
{
}

QString QetScriptApi::projectTitle() const
{
	return m_project ? m_project->title() : QString();
}

QString QetScriptApi::filePath() const
{
	return m_project ? m_project->filePath() : QString();
}

int QetScriptApi::folioCount() const
{
	return m_project ? m_project->folios().count() : 0;
}

/**
	@brief QetScriptApi::currentFolio
	The index of the folio on screen, so a script started from the editor
	acts where the user is looking. With no view (--run) there is no such
	folio, and the first one stands in for it so a script written for the
	editor can still be tried headless; -1 if the project has none.
*/
/**
	@brief QetScriptApi::apiSignatures
	Every call a script can make, as "returnType name(type param, ...)",
	read from the meta-object rather than written out by hand, so the list
	is the one this build has and cannot drift from it: for a person
	writing a script, and for an assistant that has to write one without
	the source at hand. A call with default arguments is listed once, with
	all of them.
*/
QStringList QetScriptApi::apiSignatures() const
{
	return signatures();
}

/**
	@brief QetScriptApi::signatures
	apiSignatures() without a script running: what qet-assistant.json lists
	for an assistant before it has run anything.
*/
QStringList QetScriptApi::signatures()
{
	QStringList list;
	const QMetaObject *meta = &staticMetaObject;
	for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
		const QMetaMethod method = meta->method(i);
		if (method.methodType() != QMetaMethod::Method
		    || method.access() != QMetaMethod::Public
		    || (method.attributes() & QMetaMethod::Cloned)) {
			continue;
		}
		const QList<QByteArray> types = method.parameterTypes();
		const QList<QByteArray> names = method.parameterNames();
		QStringList params;
		for (int p = 0; p < types.size(); ++p) {
			params << QString::fromLatin1(types.at(p) + ' ' + names.value(p));
		}
		list << QStringLiteral("%1 %2(%3)")
			.arg(QString::fromLatin1(method.typeName()),
			     QString::fromLatin1(method.name()),
			     params.join(QStringLiteral(", ")));
	}
	return list;
}

int QetScriptApi::currentFolio() const
{
	if (!m_project) return -1;
	const QList<Diagram *> diagrams = m_project->folios();
	if (m_view && m_view->diagram()) {
		return diagrams.indexOf(m_view->diagram());
	}
	return diagrams.isEmpty() ? -1 : 0;
}

QString QetScriptApi::folioTitle(int index) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (index < 0 || index >= diagrams.count()) return QString();
	return diagrams.at(index)->title();
}

/**
	@brief QetScriptApi::outsideSheet
	What lies wholly or partly outside the sheet (border and title block)
	of the folio at @p folioIndex, named as the "Outside the sheet"
	warning names it; empty when everything fits.
*/
QStringList QetScriptApi::outsideSheet(int folioIndex) const
{
	if (!m_project) return QStringList();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QStringList();
	return diagrams.at(folioIndex)->itemsOutsideSheet();
}

/**
	@brief QetScriptApi::setShapePanel
	Give shape @p shapeIndex of a folio its meaning in a cabinet layout:
	@p panelXml is a <panel role="surface|din_rail|duct|c_profile|cutout|keepout" ...>
	element (see PanelData), "" makes it an ordinary shape again.
	One undo step.
*/
bool QetScriptApi::setShapePanel(int folioIndex, int shapeIndex, const QString &panelXml)
{
	if (!m_project || m_project->isReadOnly()) return false;
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapePanel: folio %1 has no shape %2").arg(folioIndex).arg(shapeIndex));
		return false;
	}
	PanelData data;
	if (!panelXml.trimmed().isEmpty()) {
		QDomDocument doc;
		if (!doc.setContent(panelXml)) {
			log(QStringLiteral("qet.setShapePanel: not XML: %1").arg(panelXml.left(80)));
			return false;
		}
		data = PanelData::fromXml(doc.documentElement());
	}
	QetShapeItem *shape = list.at(shapeIndex);
	if (Diagram *d = qobject_cast<Diagram *>(shape->scene()))
		d->undoStack().push(new ChangePanelDataCommand(shape, data));
	else
		shape->setPanelData(data);
	return true;
}

/**
	@brief QetScriptApi::shapePanel
	@return the <panel> element of a shape as text, empty for an ordinary shape
*/
QString QetScriptApi::shapePanel(int folioIndex, int shapeIndex) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return QString();
	const PanelData data = list.at(shapeIndex)->panelData();
	if (data.isNull()) return QString();
	QDomDocument doc;
	doc.appendChild(data.toXml(doc));
	return doc.toString(-1);
}

/**
	@brief QetScriptApi::panelReport
	@return JSON: one entry per mounting surface of the folio with its size,
	the holes (type, size, x/y in mm from its zero point, what made them),
	the parts on it, the cut list and the warnings
*/
QString QetScriptApi::panelReport(int folioIndex) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	QJsonArray surfaces;
	for (QetShapeItem *surface : PanelLayout::surfaces(built(diagrams.at(folioIndex))))
	{
		const PanelLayout layout(surface);
		QJsonObject s;
		s[QStringLiteral("name")] = layout.name();
		s[QStringLiteral("width_mm")] = layout.widthMm();
		s[QStringLiteral("height_mm")] = layout.heightMm();
		QJsonArray holes;
		for (const PanelHole &h : layout.holes()) {
			QJsonObject o;
			o[QStringLiteral("kind")] = h.kindName();
			o[QStringLiteral("x")] = qRound(h.x * 10) / 10.0;
			o[QStringLiteral("y")] = qRound(h.y * 10) / 10.0;
			o[QStringLiteral("source")] = h.source;
			holes.append(o);
		}
		s[QStringLiteral("holes")] = holes;
		QJsonArray devices;
		for (const PanelDevice &d : layout.devices()) {
			QJsonObject o;
			o[QStringLiteral("designation")] = d.designation;
			o[QStringLiteral("variant")] = d.variant;
			o[QStringLiteral("on_rail")] = d.on_rail;
			o[QStringLiteral("x")] = qRound(d.pos_mm.x() * 10) / 10.0;
			o[QStringLiteral("y")] = qRound(d.pos_mm.y() * 10) / 10.0;
			devices.append(o);
		}
		s[QStringLiteral("devices")] = devices;
		s[QStringLiteral("cut_list")] = QJsonArray::fromStringList(layout.cutList());
		s[QStringLiteral("warnings")] = QJsonArray::fromStringList(layout.warnings());
		surfaces.append(s);
	}
	return QString::fromUtf8(QJsonDocument(surfaces).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::exportPanelDxf
	Write one manufacturing DXF per mounting surface of the folio into
	@p outDir, named after the surface.
	@return the files written
*/
QStringList QetScriptApi::exportPanelDxf(int folioIndex, const QString &outDir, bool labels)
{
	QStringList written;
	if (!m_project) return written;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return written;
	QDir().mkpath(outDir);
	PanelDxf::Options options;
	options.labels = labels;
	const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(built(diagrams.at(folioIndex)));
	QStringList surface_names;
	for (QetShapeItem *surface : surfaces) surface_names << PanelLayout(surface).name();
		// one file per surface: a name given twice (without case) gets "_2"
	const QStringList files = PanelDxf::fileNames(surface_names);
	for (int i = 0; i < surfaces.size(); ++i)
	{
		const PanelLayout layout(surfaces.at(i));
		const QString path = QDir(outDir).filePath(files.at(i));
		QString error;
		if (PanelDxf::write(layout, path, options, &error)) written << path;
		else log(QStringLiteral("qet.exportPanelDxf: %1: %2").arg(path, error));
	}
	return written;
}

/**
	@brief QetScriptApi::addPanelGrid
	Rails and ducts as a grid on the mounting plate of the folio, like the
	step "DIN rails and cable ducts" of "Build cabinet...": ducts on the
	edges and between the rows, one rail per row. @p rows 0: as many as fit.
	@return the number of parts added
*/
int QetScriptApi::addPanelGrid(int folioIndex, int rows, double ductMm)
{
	if (!m_project) return 0;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return 0;
	for (QetShapeItem *s : PanelLayout::surfaces(built(diagrams.at(folioIndex)))) {
		if (!s->panelData().face.isEmpty()) continue;
		const int n = rows > 0 ? rows : PanelAssistant::suggestedRows(PanelLayout(s).heightMm(), ductMm);
		return PanelAssistant::addGrid(s, n, ductMm);
	}
	return 0;
}

/**
	@brief QetScriptApi::panelClimate
	The climate of the enclosure around each mounting plate of the folio
	(Cabinet layout > Climate calculation): power loss, effective surface,
	inside temperature, the cooling needed. @p settingsJson may change the
	conditions for this call only: installation (1..7), ambient_c,
	inside_c, k, simultaneity, extra_w, width_mm, height_mm, depth_mm.
	@return JSON array, one object per plate
*/
QString QetScriptApi::panelClimate(int folioIndex, const QString &settingsJson) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	const QJsonObject o = QJsonDocument::fromJson(settingsJson.toUtf8()).object();
	QJsonArray out;
	for (QetShapeItem *s : PanelLayout::surfaces(built(diagrams.at(folioIndex)))) {
		if (!s->panelData().face.isEmpty()) continue;
		PanelClimateSettings c = s->panelData().climate;
		c.installation = qBound(1, o.value(QStringLiteral("installation")).toInt(c.installation), 7);
		c.ambient_c = o.value(QStringLiteral("ambient_c")).toDouble(c.ambient_c);
		c.inside_c = o.value(QStringLiteral("inside_c")).toDouble(c.inside_c);
		c.k = o.value(QStringLiteral("k")).toDouble(c.k);
		c.simultaneity = o.value(QStringLiteral("simultaneity")).toDouble(c.simultaneity);
		c.extra_w = o.value(QStringLiteral("extra_w")).toDouble(c.extra_w);
		c.width_mm = o.value(QStringLiteral("width_mm")).toDouble(c.width_mm);
		c.height_mm = o.value(QStringLiteral("height_mm")).toDouble(c.height_mm);
		c.depth_mm = o.value(QStringLiteral("depth_mm")).toDouble(c.depth_mm);
		out.append(PanelClimate::compute(s, c).toJson());
	}
	return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::panelDuctFill
	How full the cable ducts of each mounting plate of the folio get with
	the wires of the schematic between its devices (routed through the
	ducts, the shortest way): per duct the wires and the fill in percent,
	the warnings from 70 %.
	@return JSON array, one object per plate
*/
QString QetScriptApi::panelDuctFill(int folioIndex) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	QJsonArray out;
	for (QetShapeItem *s : PanelLayout::surfaces(built(diagrams.at(folioIndex)))) {
		if (!s->panelData().face.isEmpty()) continue;
		const PanelLayout layout(s);
		QJsonObject o = PanelWiring::route(layout).toJson();
		o.insert(QStringLiteral("surface"), layout.name());
		out.append(o);
	}
	return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::exportPanelWireList
	The wiring list of the mounting plates of the folio (PanelWiring::runs):
	one row per wire in the order of the wiring, ; separated, UTF-8.
*/
bool QetScriptApi::exportPanelWireList(int folioIndex, const QString &path, double reserveMm)
{
	if (!m_project) return false;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	QString text;
	for (QetShapeItem *s : PanelLayout::surfaces(built(diagrams.at(folioIndex)))) {
		if (!s->panelData().face.isEmpty()) continue;
		const QString csv = PanelWiring::route(PanelLayout(s)).wireListCsv(reserveMm);
		text += text.isEmpty() ? csv : csv.section(QStringLiteral("\r\n"), 1);
	}
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		log(QStringLiteral("qet.exportPanelWireList: %1").arg(file.errorString()));
		return false;
	}
	file.write("\xEF\xBB\xBF", 3);
	file.write(text.toUtf8());
	return true;
}

/**
	@brief QetScriptApi::exportPanel3D
	Write the 3D view of the cabinet layout of a folio as glTF (.glb):
	devices with the STEP model of their order number where there is one.
	@return what could not be shown, one line each; "ERROR: ..." when
	nothing was written
*/
QString QetScriptApi::exportPanel3D(int folioIndex, const QString &path, bool enclosure, double doorAngle)
{
	if (!m_project) return QStringLiteral("ERROR: no project");
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QStringLiteral("ERROR: no such folio");
	QStringList notes;
	const QList<Panel3DBody> bodies = Panel3DDialog::build(built(diagrams.at(folioIndex)), &notes, enclosure, doorAngle);
	if (bodies.isEmpty()) return QStringLiteral("ERROR: no mounting surface on this folio");
	int models = 0;
	for (const Panel3DBody &b : bodies) if (!b.mesh.isEmpty()) ++models;
	QString error;
	if (!Panel3DDialog::writeGlb(bodies, path, &error)) return QStringLiteral("ERROR: ") + error;
	notes.removeDuplicates();
	notes.prepend(QStringLiteral("%1 bodies, %2 with STEP model").arg(bodies.size()).arg(models));
	return notes.join(QLatin1Char('\n'));
}

/**
	@brief QetScriptApi::renderPanel3D
	Draw the 3D view of the cabinet layout of a folio into a picture
	(PNG, JPG) of @p width x @p height pixels, seen from @p view: "iso",
	"front", "top", "left" or "right"; @p doorAngle opens the door by so
	many degrees.
	@return empty when written, else "ERROR: ..."
*/
QString QetScriptApi::renderPanel3D(int folioIndex, const QString &path, int width, int height,
									const QString &view, bool enclosure, double doorAngle)
{
	if (!m_project) return QStringLiteral("ERROR: no project");
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QStringLiteral("ERROR: no such folio");
	const QList<Panel3DBody> bodies = Panel3DDialog::build(built(diagrams.at(folioIndex)), nullptr, enclosure, doorAngle);
	if (bodies.isEmpty()) return QStringLiteral("ERROR: no mounting surface on this folio");
	const QImage image = Panel3DWidget::render(bodies, QSize(qBound(64, width, 8000), qBound(64, height, 8000)), view);
	if (image.isNull()) return QStringLiteral("ERROR: nothing drawn (no OpenGL)");
	return image.save(path) ? QString() : QStringLiteral("ERROR: cannot write ") + path;
}

/**
	@brief QetScriptApi::setSurfaceTemplate
	Give the mounting surface @p shapeIndex the contour of the plate in
	@p dxfPath (holes, radii, notches), stretched to the surface's size.
	One undo step.
*/
bool QetScriptApi::setSurfaceTemplate(int folioIndex, int shapeIndex, const QString &dxfPath, bool machined)
{
	if (!m_project || m_project->isReadOnly()) return false;
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return false;
	QetShapeItem *shape = list.at(shapeIndex);
	PanelData data = shape->panelData();
	if (data.role != PanelData::Surface) {
		log(QStringLiteral("qet.setSurfaceTemplate: shape %1 is no mounting surface").arg(shapeIndex));
		return false;
	}
	QString error;
	data.outline = dxfPath.isEmpty() ? PanelOutline() : PanelImport::readDxfFile(dxfPath, &error);
	if (!dxfPath.isEmpty() && data.outline.isEmpty()) {
		log(QStringLiteral("qet.setSurfaceTemplate: %1").arg(error));
		return false;
	}
	data.outline_machined = machined;
	if (Diagram *d = qobject_cast<Diagram *>(shape->scene()))
		d->undoStack().push(new ChangePanelDataCommand(shape, data));
	else
		shape->setPanelData(data);
	return true;
}

QString QetScriptApi::resizePanelDevice(int folioIndex, const QString &elementUuid, double widthMm, double heightMm)
{
	if (!m_project || widthMm <= 0 || heightMm <= 0) return QString();
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return QString();
	DiagramContext info = element->elementInformations();
	info.addValue(QStringLiteral("width_mm"), QString::number(widthMm, 'f', 1).replace(QLatin1Char('.'), QLatin1Char(',')), false);
	info.addValue(QStringLiteral("height_mm"), QString::number(heightMm, 'f', 1).replace(QLatin1Char('.'), QLatin1Char(',')), false);
	Element *n = PanelMenu::replaceDevice(element, info);
	return n ? n->uuid().toString() : QString();
}

QString QetScriptApi::importPartFromDataPortal(const QString &orderNumber, const QString &manufacturer,
											 const QString &collectionDir, const QString &category,
											 bool manufacturerGraphics)
{
	QJsonObject result;
	auto finish = [&](const QString &error) {
		result.insert(QStringLiteral("ok"), error.isEmpty());
		if (!error.isEmpty()) result.insert(QStringLiteral("error"), error);
		return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
	};
	const QString order = orderNumber.trimmed();
	if (order.isEmpty() || collectionDir.trimmed().isEmpty()) return finish(QStringLiteral("no order number or folder"));
	const QString token = ManufacturerPortals::dataPortalToken();
	if (token.isEmpty()) return finish(QStringLiteral("no Data Portal token"));

	DataPortalClient client;
	client.setToken(token);
	QEventLoop loop;
	QTimer guard;
	guard.setSingleShot(true);
	QObject::connect(&guard, &QTimer::timeout, &loop, &QEventLoop::quit);
	QVector<DataPortalPart> found;
	QByteArray package;
	QString package_name, failure;
	QObject::connect(&client, &DataPortalClient::searchFinished, &loop,
					 [&](const QVector<DataPortalPart> &parts, int, int) {found = parts; loop.quit();});
	QObject::connect(&client, &DataPortalClient::downloadFinished, &loop,
					 [&](const QByteArray &data, const QString &name) {package = data; package_name = name; loop.quit();});
	QObject::connect(&client, &DataPortalClient::failed, &loop,
					 [&](const QString &message) {failure = message; loop.quit();});
	DataPortalQuery q;
	q.text = order;
	q.only_dxf = true;
	q.exact = true;
	q.limit = 20;
	client.search(q);
	guard.start(30000);
	loop.exec();
	DataPortalPart part;
	for (const DataPortalPart &p : std::as_const(found)) {
		if (p.order_number.compare(order, Qt::CaseInsensitive) != 0) continue;
		const bool same_maker = manufacturer.isEmpty()
				|| p.manufacturer.contains(manufacturer, Qt::CaseInsensitive)
				|| manufacturer.contains(p.manufacturer_short, Qt::CaseInsensitive);
		if (part.id.isEmpty() || same_maker) part = p;
		if (same_maker) break;
	}
	if (part.id.isEmpty())
		return finish(failure.isEmpty() ? QStringLiteral("not in the Data Portal (with DXF data)") : failure);
	result.insert(QStringLiteral("manufacturer"), part.manufacturer);
	result.insert(QStringLiteral("designation"), part.designation);
	client.downloadDxf(part.id);
	guard.start(90000);
	loop.exec();
	if (package.isEmpty()) return finish(failure.isEmpty() ? QStringLiteral("download failed") : failure);

	QTemporaryDir dir;
	const QString path = dir.filePath(package_name.isEmpty() ? QStringLiteral("part.zip") : package_name);
	QFile file(path);
	if (!dir.isValid() || !file.open(QIODevice::WriteOnly) || file.write(package) != package.size())
		return finish(QStringLiteral("the package cannot be stored"));
	file.close();
	EplanPartImporter importer;
	importer.setManufacturerGraphics(manufacturerGraphics);
	if (!importer.importPackage(path, category.trimmed().isEmpty() ? QStringLiteral("Allgemein") : category.trimmed(),
								collectionDir))
		return finish(importer.errorString());
	QJsonArray written;
	for (const QString &w : importer.writtenPaths()) written.append(w);
	result.insert(QStringLiteral("written"), written);
	return finish(QString());
}

namespace {
FetchOptions fetchOptions(const QString &json)
{
	FetchOptions o;
	const QJsonObject j = QJsonDocument::fromJson(json.toUtf8()).object();
	o.collection_dir = j.value(QStringLiteral("collection")).toString();
	o.raw_dir = j.value(QStringLiteral("raw_dir")).toString();
	o.model_dir = j.value(QStringLiteral("model_dir")).toString();
	const QJsonValue links = j.value(QStringLiteral("links"));
	if (links.isString()) o.link_files << links.toString();
	for (const QJsonValue &v : links.toArray()) o.link_files << v.toString();
	const QJsonValue makers = j.value(QStringLiteral("manufacturers"));
	if (makers.isString()) o.makers = makers.toString().split(QLatin1Char(','), Qt::SkipEmptyParts);
	for (const QJsonValue &v : makers.toArray()) o.makers << v.toString();
	for (QString &m : o.makers) m = m.trimmed();
	o.limit = j.value(QStringLiteral("limit")).toInt();
	o.pause_ms = j.value(QStringLiteral("pause_ms")).toInt(o.pause_ms);
	o.dry_run = j.value(QStringLiteral("dry_run")).toBool();
	o.force = j.value(QStringLiteral("force")).toBool();
	o.use_dataportal = j.value(QStringLiteral("use_dataportal")).toBool(true);
	o.manufacturer_graphics = j.value(QStringLiteral("manufacturer_graphics")).toBool();
	return o;
}
}

QString QetScriptApi::portalStatus() const
{
	return QString::fromUtf8(QJsonDocument(ManufacturerPortals::statusAll()).toJson(QJsonDocument::Compact));
}

bool QetScriptApi::portalLoggedIn(const QString &portal) const
{
	return ManufacturerPortals::loggedIn(portal);
}

int QetScriptApi::portalRequestsLeft(const QString &portal) const
{
	return ManufacturerPortals::requestsLeft(portal);
}

bool QetScriptApi::portalCountRequest(const QString &portal, const QString &orderNumber)
{
	QString error;
	if (ManufacturerPortals::registerRequest(portal, orderNumber, &error)) return true;
	log(QStringLiteral("qet.portalCountRequest: %1").arg(error));
	return false;
}

QString QetScriptApi::fetchParts(const QString &listPath, const QString &optionsJson)
{
	QString error;
	const QList<FetchItem> items = PartFetcher::readList(listPath, &error);
	if (items.isEmpty()) {
		QJsonObject o;
		o.insert(QStringLiteral("error"), error);
		return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
	}
	PartFetcher fetcher;
	const QList<FetchResult> results = fetcher.run(items, fetchOptions(optionsJson));
	return QString::fromUtf8(QJsonDocument(PartFetcher::toJson(results)).toJson(QJsonDocument::Compact));
}

QString QetScriptApi::fetchPart(const QString &orderNumber, const QString &manufacturer, const QString &optionsJson)
{
	FetchItem item;
	item.order = orderNumber.simplified();
	item.maker = manufacturer.trimmed();
	PartFetcher fetcher;
	const QList<FetchResult> results = fetcher.run({item}, fetchOptions(optionsJson));
	return QString::fromUtf8(QJsonDocument(PartFetcher::toJson(results)).toJson(QJsonDocument::Compact));
}

QString QetScriptApi::importEplanLayout(int folioIndex, const QString &eplanProject)
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	return PanelMenu::applyEplanLayout(built(diagrams.at(folioIndex)), eplanProject);
}

QString QetScriptApi::placePanelDevices(int folioIndex)
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	return PanelMenu::placeDevicesOn(built(diagrams.at(folioIndex)), nullptr, false);
}

/**
	@brief QetScriptApi::placeTerminalStrip
	A terminal strip of @p count terminals on the first DIN rail of the
	folio's mounting surface with room for it (see PanelMenu).
	@return what was placed, or why not
*/
QString QetScriptApi::placeTerminalStrip(int folioIndex, const QString &designation, int count,
										 const QString &order, const QString &manufacturer)
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	return PanelMenu::placeTerminalStrip(built(diagrams.at(folioIndex)), designation, count, order, manufacturer);
}

/**
	@brief QetScriptApi::panelDeviceView
	The manufacturer's panel layout drawing of a part (EPLAN Data Portal,
	cached in panel-templates/devices).
	@return JSON: ok, width, height, lines, arcs, error
*/
QString QetScriptApi::panelDeviceView(const QString &orderNumber, const QString &manufacturer) const
{
	QString error;
	const PanelOutline o = PanelImport::fetchDeviceView(orderNumber, manufacturer, &error);
	QJsonObject j;
	j[QStringLiteral("ok")] = !o.isEmpty();
	if (!error.isEmpty()) j[QStringLiteral("error")] = error;
	j[QStringLiteral("width")] = o.width;
	j[QStringLiteral("height")] = o.height;
	j[QStringLiteral("lines")] = int(o.lines.size());
	j[QStringLiteral("arcs")] = int(o.arcs.size());
	return QString::fromUtf8(QJsonDocument(j).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::readPanelTemplate
	@return JSON: width, height, lines, arcs, circles (d, x, y) of a plate DXF
*/
QString QetScriptApi::readPanelTemplate(const QString &dxfPath) const
{
	QString error;
	const PanelOutline o = PanelImport::readDxfFile(dxfPath, &error);
	QJsonObject j;
	j[QStringLiteral("ok")] = !o.isEmpty();
	if (!error.isEmpty()) j[QStringLiteral("error")] = error;
	j[QStringLiteral("width")] = o.width;
	j[QStringLiteral("height")] = o.height;
	j[QStringLiteral("lines")] = int(o.lines.size());
	j[QStringLiteral("arcs")] = int(o.arcs.size() - o.circles().size());
	QJsonArray c;
	for (const PanelOutline::Arc &a : o.circles())
		c.append(QJsonObject{{QStringLiteral("d"), 2 * a.r}, {QStringLiteral("x"), a.centre.x()}, {QStringLiteral("y"), a.centre.y()}});
	j[QStringLiteral("circles")] = c;
	return QString::fromUtf8(QJsonDocument(j).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::stepInfo
	Read a STEP model as the 3D view of the cabinet layout does.
	@return JSON: ok, triangles, min/max of the bounding box in mm, error
*/
QString QetScriptApi::stepInfo(const QString &path) const
{
	QString error;
	const PanelMesh mesh = PanelStep::load(path, &error);
	QJsonObject o;
	o[QStringLiteral("ok")] = !mesh.isEmpty();
	o[QStringLiteral("triangles")] = int(mesh.vertices.size() / 3);
	o[QStringLiteral("min")] = QJsonArray{mesh.min.x(), mesh.min.y(), mesh.min.z()};
	o[QStringLiteral("max")] = QJsonArray{mesh.max.x(), mesh.max.y(), mesh.max.z()};
	if (!error.isEmpty()) o[QStringLiteral("error")] = error;
	return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::folioUuid
	The uuid of the folio at @p index, or an empty string.
	The uuid is what to hold across an edit; the index is what the other
	calls take, and it shifts when a folio is added, removed or moved.
*/
QString QetScriptApi::folioUuid(int index) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (index < 0 || index >= diagrams.count()) return QString();
	return diagrams.at(index)->uuid().toString();
}

/**
	@brief QetScriptApi::folioIndex
	The current index of the folio carrying @p uuid, or -1. No two folios
	of a project carry the same uuid: a clash is renewed on load.
*/
int QetScriptApi::folioIndex(const QString &uuid) const
{
	if (!m_project) return -1;
	const QUuid wanted(uuid);
	if (wanted.isNull()) return -1;
	const QList<Diagram *> diagrams = m_project->folios();
	for (int i = 0 ; i < diagrams.count() ; ++i) {
		if (diagrams.at(i)->uuid() == wanted) return i;
	}
	return -1;
}

int QetScriptApi::elementCount(int folioIndex) const
{
	if (!m_project) return 0;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return 0;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return content.m_elements.count();
}

int QetScriptApi::conductorCount(int folioIndex) const
{
	if (!m_project) return 0;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return 0;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return content.conductors(DiagramContent::AnyConductor).count();
}

/**
	@brief QetScriptApi::runFlag
	Build a CLIExport::run() argument list from this project's own file
	path plus @p args, and run it. Reopens the project from disk -- see the
	class comment for why that trade-off was made.
	@param flag one of the --export-* / --resave / --set-titleblock flags
	@param args the flag's own positional arguments (output path, etc.)
	@return true if CLIExport::run() returned 0 (success)
*/
bool QetScriptApi::runFlag(const QString &flag, const QStringList &args)
{
	if (!m_project) {
		log(QStringLiteral("qet.%1: no project").arg(flag));
		return false;
	}
	const QString path = m_project->filePath();
	if (path.isEmpty()) {
		log(QStringLiteral("qet.%1: project has no file path -- save it first").arg(flag));
		return false;
	}
	QStringList full_args;
	full_args << flag << path << args;
		//The project's own file, which this session has locked, is no conflict
	if (m_project->lock() && m_project->lock()->isHeld() && args.value(0) == path)
		full_args << QStringLiteral("--ignore-lock");

	if (m_view)
	{
		// Interactive "Run Script...": CLIExport::run() opens a second,
		// temporary QETProject on the same file the GUI already has open.
		// Backups are only disabled on the headless --run path (main.cpp);
		// here that second, short-lived project would otherwise manage its
		// own KAutoSaveFile for the same path as the user's real, already
		// open project, racing it and risking a stale-restore prompt next
		// launch. Disable backups for just this one export and restore
		// them right after -- the headless path must never see this
		// change, since it depends on backups staying off for the whole
		// run (see the crash note next to the other setBackupEnabled(false)
		// call in main.cpp).
		QETProject::setBackupEnabled(false);
		const int result = CLIExport::run(full_args);
		QETProject::setBackupEnabled(true);
		return result == 0;
	}

	return CLIExport::run(full_args) == 0;
}

bool QetScriptApi::exportPdf(const QString &output, bool showTerminals)
{
	QStringList args{output};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-pdf"), args);
}

bool QetScriptApi::exportPng(const QString &outDir, bool showTerminals)
{
	QStringList args{outDir};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-png"), args);
}

bool QetScriptApi::exportSvg(const QString &outDir, bool showTerminals)
{
	QStringList args{outDir};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-svg"), args);
}

bool QetScriptApi::exportDxf(const QString &outDir, bool showTerminals)
{
	QStringList args{outDir};
	if (showTerminals) args << QStringLiteral("--show-terminals");
	return runFlag(QStringLiteral("--export-dxf"), args);
}

bool QetScriptApi::exportCables(const QString &output)
{
	return runFlag(QStringLiteral("--export-cables"), {output});
}

bool QetScriptApi::exportWires(const QString &output)
{
	return runFlag(QStringLiteral("--export-wires"), {output});
}

bool QetScriptApi::exportBom(const QString &output, bool noSlaves,
							 bool noJunctions)
{
	QStringList args{output};
	if (noSlaves) args << QStringLiteral("--no-slaves");
	if (noJunctions) args << QStringLiteral("--no-junctions");
	return runFlag(QStringLiteral("--export-bom"), args);
}

/**
	@brief QetScriptApi::exportCableList
	Write the cable list of this project to @p output as CSV -- the same
	bytes the "Exporter la liste des câbles au format CSV" action writes,
	every column of CableList, every cable of the project. Written from
	the project in memory rather than through runFlag(): the rows are
	worked out from the cables themselves, there is no CLI flag and no
	reopening of the file to do it through.
	@param output path of the file to write
	@return true when the file was written
*/
bool QetScriptApi::exportCableList(const QString &output)
{
	if (!m_project) {
		log(QStringLiteral("qet.exportCableList: no project"));
		return false;
	}
	QString error;
	if (!BomExport::writeCsv(output, CableList::toCsv(m_project), &error)) {
		log(QStringLiteral("qet.exportCableList: %1").arg(error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::markingOptions
	The options of the marking export from a script's JSON:
	{"format": "phoenix"|"weidmueller"|"wago"|"neutral",
	 "kinds": "wires,terminals,devices,cables" (or "all"),
	 "folioFrom": 1, "folioTo": 3, "plant": "A1", "location": "S1",
	 "fullDesignation": true, "bothEnds": true}; every key may be left out.
	@return false, with the reason in @p error, for a key with a bad value
*/
static bool markingOptions(const QString &format, const QString &options_json,
						   MarkingExport::Options *o, QString *error)
{
	if (!format.isEmpty() && !MarkingExport::formatFromKey(format, &o->format)) {
		*error = QStringLiteral("unknown format '%1' (phoenix, weidmueller, wago, neutral)").arg(format);
		return false;
	}
	if (options_json.trimmed().isEmpty()) return true;
	QJsonParseError parse;
	const QJsonObject j = QJsonDocument::fromJson(options_json.toUtf8(), &parse).object();
	if (parse.error != QJsonParseError::NoError) {
		*error = QStringLiteral("options are not JSON: %1").arg(parse.errorString());
		return false;
	}
	if (j.contains(QLatin1String("format"))
			&& !MarkingExport::formatFromKey(j.value(QLatin1String("format")).toString(), &o->format)) {
		*error = QStringLiteral("unknown format");
		return false;
	}
	if (j.contains(QLatin1String("kinds"))
			&& !MarkingExport::kindsFromKeys(j.value(QLatin1String("kinds")).toString(), &o->kinds)) {
		*error = QStringLiteral("unknown kinds (wires, terminals, devices, cables, all)");
		return false;
	}
	o->folio_from = j.value(QLatin1String("folioFrom")).toInt(o->folio_from);
	o->folio_to = j.value(QLatin1String("folioTo")).toInt(o->folio_to);
	o->plant = j.value(QLatin1String("plant")).toString(o->plant);
	o->location = j.value(QLatin1String("location")).toString(o->location);
	o->full_designation = j.value(QLatin1String("fullDesignation")).toBool(o->full_designation);
	o->both_ends = j.value(QLatin1String("bothEnds")).toBool(o->both_ends);
	return true;
}

/**
	@brief QetScriptApi::exportTiaTags
	Write the PLC channels of this project as PLC tag table for Siemens
	TIA Portal: .xlsx (tag table editor > Import) or .xml (SimaticML, TIA
	Portal Openness), by the suffix of @p output. Same file as
	--export-tia-tags and Project > Export PLC tags for TIA Portal.
	@param table name of the tag table, default QET_EA
*/
bool QetScriptApi::exportTiaTags(const QString &output, const QString &table)
{
	if (!m_project) {
		log(QStringLiteral("qet.exportTiaTags: no project"));
		return false;
	}
	QStringList notes;
	const auto channels = TiaPlcTags::channels(m_project, &notes);
	for (const QString &note : notes) log(QStringLiteral("qet.exportTiaTags: ") + note);
	QString error;
	if (!TiaPlcTags::write(output, channels, table, QString(), &error)) {
		log(QStringLiteral("qet.exportTiaTags: %1").arg(error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::simaticMlToSt
	A block of TIA Portal in LAD or FBD, exported as SimaticML XML, as
	Structured Text the simulation runs (SimaticMl::toStructuredText);
	what is not translated is listed in "unsupported".
*/
QString QetScriptApi::simaticMlToSt(const QString &xmlPath) const
{
	const SimaticMl::Result r = SimaticMl::fileToStructuredText(xmlPath);
	QJsonObject o{{QStringLiteral("st"), r.st}, {QStringLiteral("block"), r.block},
				  {QStringLiteral("networks"), r.networks}, {QStringLiteral("translated"), r.translated},
				  {QStringLiteral("unsupported"), QJsonArray::fromStringList(r.unsupported)}};
	if (!r.error.isEmpty()) o.insert(QStringLiteral("error"), r.error);
	return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::safetyFunction
	The performance level of a safety function after ISO 13849-1, the
	simplified way (subsystems in series, category, MTTFd, DCavg, CCF),
	and the required PL of its risk graph. Input and output: see
	Iso13849::evaluate(). A planning estimate, not table K.1.
	@return the result as JSON, or {"error": ...}
*/
QString QetScriptApi::safetyFunction(const QString &functionJson) const
{
	QJsonParseError error;
	const QJsonDocument doc = QJsonDocument::fromJson(functionJson.toUtf8(), &error);
	if (!doc.isObject())
		return QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("error"), error.errorString()}})
									 .toJson(QJsonDocument::Compact));
	return QString::fromUtf8(QJsonDocument(Iso13849::evaluate(doc.object())).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::exportMarking
	Write the markers of this project for a marking software to @p output:
	the file Label printing > Export markers... writes (docs/beschriftung-export.md).
	@param format phoenix, weidmueller, wago or neutral
	@param optionsJson the choices, see markingOptions(); empty for all
	@return the number of markers written, -1 when nothing was written
*/
int QetScriptApi::exportMarking(const QString &output, const QString &format,
								const QString &optionsJson)
{
	if (!m_project) {
		log(QStringLiteral("qet.exportMarking: no project"));
		return -1;
	}
	MarkingExport::Options o;
	QString error;
	if (!markingOptions(format, optionsJson, &o, &error)) {
		log(QStringLiteral("qet.exportMarking: %1").arg(error));
		return -1;
	}
	int markers = 0;
	if (!MarkingExport::exportFile(m_project, output, o, &error, &markers)) {
		log(QStringLiteral("qet.exportMarking: %1").arg(error));
		return -1;
	}
	return markers;
}

/**
	@brief mprintJobsJson
	The files for M-Print PRO, one per material, of this project's markers.
	Besides the keys of markingOptions(), @p options_json takes "printer"
	(printjet, thm), "materials" ("Klemme=1609801044,Draht=..."), "print"
	(true: -p) and "exe" (MPrintPRO.exe); the rest comes from the settings
	the export dialog keeps.
*/
static QString mprintJobsJson(QETProject *project, const QString &dir,
							  const QString &options_json, bool open, QString *error)
{
	MarkingExport::Options o;
	if (!markingOptions(QString(), options_json, &o, error)) return QString();
	MPrintPro::Settings s = MPrintPro::load();
	const QJsonObject j = QJsonDocument::fromJson(options_json.toUtf8()).object();
	if (j.contains(QLatin1String("printer"))) {
		if (!MPrintPro::printerFromKey(j.value(QLatin1String("printer")).toString(), &s.printer)) {
			*error = QStringLiteral("unknown printer (printjet, thm)");
			return QString();
		}
		for (QString &m : s.materials) m.clear();
	}
	if (!MPrintPro::parseMaterials(j.value(QLatin1String("materials")).toString(), &s, error)) {
		return QString();
	}
	s.print = j.value(QLatin1String("print")).toBool(s.print);
	s.exe = j.value(QLatin1String("exe")).toString(s.exe);
	const QList<MPrintPro::Job> jobs = MPrintPro::writeJobs(
		MarkingExport::collect(project, o, error), s, dir,
		QFileInfo(project->filePath()).completeBaseName(), error);
	if (open && !jobs.isEmpty() && !MPrintPro::open(jobs, s, error)) return QString();
	QJsonArray rows;
	for (const MPrintPro::Job &job : jobs) {
		QJsonObject row;
		row.insert(QStringLiteral("file"), job.file);
		row.insert(QStringLiteral("material"), job.material);
		row.insert(QStringLiteral("name"), job.material_name);
		row.insert(QStringLiteral("markers"), job.markers);
		row.insert(QStringLiteral("arguments"), QJsonArray::fromStringList(MPrintPro::arguments(job, s.print)));
		rows.append(row);
	}
	return QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact));
}

QString QetScriptApi::mprintJobs(const QString &dir, const QString &optionsJson)
{
	QString error;
	const QString json = m_project ? mprintJobsJson(m_project, dir, optionsJson, false, &error) : QString();
	if (json.isEmpty()) log(QStringLiteral("qet.mprintJobs: %1").arg(m_project ? error : QStringLiteral("no project")));
	return json.isEmpty() ? QStringLiteral("[]") : json;
}

QString QetScriptApi::openInMPrintPro(const QString &dir, const QString &optionsJson)
{
	QString error;
	const QString json = m_project ? mprintJobsJson(m_project, dir, optionsJson, true, &error) : QString();
	if (json.isEmpty()) log(QStringLiteral("qet.openInMPrintPro: %1").arg(m_project ? error : QStringLiteral("no project")));
	return json.isEmpty() ? QStringLiteral("[]") : json;
}

/**
	@brief QetScriptApi::markings
	The markers export Marking would write, as JSON: an array of
	{kind, text, target, group, plant, location, folio, folioNumber,
	 manufacturer, article, reference, count}, for a script to check or
	print them its own way.
*/
QString QetScriptApi::markings(const QString &optionsJson) const
{
	MarkingExport::Options o;
	QString error;
	if (!m_project || !markingOptions(QString(), optionsJson, &o, &error)) {
		return QStringLiteral("[]");
	}
	QJsonArray rows;
	for (const MarkingExport::Item &i : MarkingExport::collect(m_project, o)) {
		QJsonObject row;
		row.insert(QStringLiteral("kind"), i.kind == MarkingExport::Wire ? QStringLiteral("wire")
					   : i.kind == MarkingExport::Terminal ? (i.strip_marker ? QStringLiteral("strip")
																			 : QStringLiteral("terminal"))
					   : i.kind == MarkingExport::Cable ? QStringLiteral("cable")
														: QStringLiteral("device"));
		row.insert(QStringLiteral("text"), i.text);
		row.insert(QStringLiteral("target"), i.target);
		row.insert(QStringLiteral("group"), i.group);
		row.insert(QStringLiteral("plant"), i.plant);
		row.insert(QStringLiteral("location"), i.location);
		row.insert(QStringLiteral("folio"), i.folio);
		row.insert(QStringLiteral("folioNumber"), i.folio_number);
		row.insert(QStringLiteral("manufacturer"), i.manufacturer);
		row.insert(QStringLiteral("article"), i.article);
		row.insert(QStringLiteral("reference"), MarkingExport::materialReference(i));
		row.insert(QStringLiteral("count"), i.count);
		rows.append(row);
	}
	return QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact));
}

/**
	@brief QetScriptApi::exportThmJob
	Write the markers of this project as a print job for a THM printer
	to @p output, the bytes Label printing > Print THM labels... sends
	(docs/beschriftung-export.md). Nothing is sent to a printer.
	@param optionsJson the choices of markingOptions() (kinds default to
	"wires" here), and "printer" (ID) or "material" (article loaded) for
	the profile of a printer set up, "layouts" (layout file; else the one
	of the settings: an article found there is printed with its layout),
	"family" ("mmp", "multimark"), "copies", "merge", and "profile":
	{"width", "height", "gap", "sensor", "columns", "pitch", "marginLeft",
	 "marginRight", "textSize", "font", "baseline", "rotate"} over it
	@return the number of labels, -1 when nothing was written
*/
int QetScriptApi::exportThmJob(const QString &output, const QString &optionsJson)
{
	if (!m_project) {
		log(QStringLiteral("qet.exportThmJob: no project"));
		return -1;
	}
	MarkingExport::Options o;
	o.kinds = MarkingExport::Wire;
	QString error;
	if (!markingOptions(QString(), optionsJson, &o, &error)) {
		log(QStringLiteral("qet.exportThmJob: %1").arg(error));
		return -1;
	}
	const QJsonObject j = QJsonDocument::fromJson(optionsJson.toUtf8()).object();
	ThmJob::Profile profile;
	const QList<ThmPrinter> printers = ThmPrinters::load();
	const QString id = j.value(QLatin1String("printer")).toString();
	const QString material = j.value(QLatin1String("material")).toString();
		//An article the layout file knows ("layouts", else the one of the
		//settings) is printed with its layout, for the printer's family
		//or "family"
	const QString layouts_file = j.value(QLatin1String("layouts")).toString();
	QList<ThmLayouts::Variant> layouts;
	if (!layouts_file.isEmpty()) layouts = ThmLayouts::read(layouts_file, &error);
	else {
		ThmPrinters::setDataDirs({QDir::cleanPath(QETApp::companyElementsDir() + QStringLiteral("../weidmueller")),
								  QDir::cleanPath(QETApp::configDir())});
		layouts = ThmLayouts::settingsLayouts(nullptr, &error);
	}
	if (!error.isEmpty()) {
		log(QStringLiteral("qet.exportThmJob: %1").arg(error));
		return -1;
	}
	const int named = id.isEmpty() ? -1 : ThmPrinters::indexOf(printers, id);
	const QString article = !material.isEmpty() ? material
						  : (named >= 0 ? printers.at(named).material_no : QString());
	if (!article.isEmpty() && ThmLayouts::best(layouts, article) >= 0) {
		ThmPrinter family_printer = named >= 0 ? printers.at(named) : ThmPrinter();
		ThmJob::Family family = family_printer.family();
		if (ThmJob::familyFromKey(j.value(QLatin1String("family")).toString(), &family))
			family_printer.model = family == ThmJob::Family::MultiMark ? QStringLiteral("THM MultiMark")
																		: QStringLiteral("THM MMP");
		if (!ThmLayouts::jobProfile(layouts, article, &family_printer, &profile, nullptr, &error)) {
			log(QStringLiteral("qet.exportThmJob: %1").arg(error));
			return -1;
		}
	} else if (!id.isEmpty()) {
		const int i = ThmPrinters::indexOf(printers, id);
		if (i < 0) {
			log(QStringLiteral("qet.exportThmJob: no THM printer with the ID '%1'").arg(id));
			return -1;
		}
		profile = printers.at(i).profile;
	} else if (!material.isEmpty()) {
		const ThmPrinters::Choice c = ThmPrinters::choose(printers, material);
		if (c.outcome != ThmPrinters::Choice::Unique) {
			log(QStringLiteral("qet.exportThmJob: ") + c.message);
			return -1;
		}
		profile = printers.at(c.matches.first()).profile;
	}
	const QJsonObject p = j.value(QLatin1String("profile")).toObject();
	profile.width = p.value(QLatin1String("width")).toDouble(profile.width);
	profile.height = p.value(QLatin1String("height")).toDouble(profile.height);
	profile.gap = p.value(QLatin1String("gap")).toDouble(profile.gap);
	if (p.contains(QLatin1String("sensor"))
			&& !ThmJob::sensorFromKey(p.value(QLatin1String("sensor")).toString(), &profile.sensor)) {
		log(QStringLiteral("qet.exportThmJob: unknown sensor (l1, e, l0, l2)"));
		return -1;
	}
	profile.columns = p.value(QLatin1String("columns")).toInt(profile.columns);
	profile.column_pitch = p.value(QLatin1String("pitch")).toDouble(profile.column_pitch);
	profile.margin_left = p.value(QLatin1String("marginLeft")).toDouble(profile.margin_left);
	profile.margin_right = p.value(QLatin1String("marginRight")).toDouble(profile.margin_right);
	profile.text_size = p.value(QLatin1String("textSize")).toDouble(profile.text_size);
	profile.font = p.value(QLatin1String("font")).toInt(profile.font);
	profile.baseline = p.value(QLatin1String("baseline")).toDouble(profile.baseline);
	profile.rotate = p.value(QLatin1String("rotate")).toBool(profile.rotate);

	const QList<ThmJob::Label> labels = ThmJob::toLabels(
				MarkingExport::collect(m_project, o, &error),
				j.value(QLatin1String("copies")).toInt(1),
				j.value(QLatin1String("merge")).toBool(true));
	if (!error.isEmpty()) {
		log(QStringLiteral("qet.exportThmJob: %1").arg(error));
		return -1;
	}
	const QByteArray job = ThmJob::build(labels, profile, &error);
	if (job.isEmpty()) {
		log(QStringLiteral("qet.exportThmJob: %1").arg(error));
		return -1;
	}
	QSaveFile file(output);
	if (!file.open(QIODevice::WriteOnly) || file.write(job) != job.size() || !file.commit()) {
		log(QStringLiteral("qet.exportThmJob: %1").arg(file.errorString()));
		return -1;
	}
	return ThmJob::labelCount(labels);
}

namespace {
QJsonObject purchaseItemJson(const PurchaseList::Item &item)
{
	QJsonObject o;
	o.insert(QStringLiteral("supplier"), item.supplier);
	o.insert(QStringLiteral("manufacturer"), item.manufacturer);
	o.insert(QStringLiteral("order_number"), item.part_number);
	o.insert(QStringLiteral("name"), item.name);
	o.insert(QStringLiteral("references"), QJsonArray::fromStringList(item.references));
	o.insert(QStringLiteral("unit"), item.unit);
	o.insert(QStringLiteral("quantity"), item.quantity);
	o.insert(QStringLiteral("order_quantity"), item.orderQuantity());
	if (item.packaging > 0) o.insert(QStringLiteral("packaging_unit"), item.packaging);
	if (item.price >= 0) {
		o.insert(QStringLiteral("price"), item.price);
		o.insert(QStringLiteral("price_unit"), item.price_unit);
		o.insert(QStringLiteral("currency"), item.currency);
		o.insert(QStringLiteral("total"), item.total());
		o.insert(QStringLiteral("price_source"), item.price_source);
	}
	if (!item.delivery_time.isEmpty()) o.insert(QStringLiteral("delivery_time"), item.delivery_time);
	if (!item.gtin.isEmpty()) o.insert(QStringLiteral("gtin"), item.gtin);
	if (!item.lifecycle.isEmpty()) o.insert(QStringLiteral("lifecycle"), item.lifecycle);
	o.insert(QStringLiteral("article_open"), item.open);
	return o;
}

QString compactJson(const QJsonObject &o)
{
	return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}
} // namespace

/**
	@brief QetScriptApi::purchaseList
	The purchase list of the project in memory (PurchaseList::collect()),
	from what the article data cache and the price list hold; no lookup.
	@return JSON {summary, items[]}, or {error}
*/
QString QetScriptApi::purchaseList()
{
	QJsonObject o;
	if (!m_project) {
		o.insert(QStringLiteral("error"), QStringLiteral("no project"));
		return compactJson(o);
	}
	QString error;
	const QList<PurchaseList::Item> items = PurchaseList::collect(m_project, &error);
	if (!error.isEmpty()) {
		o.insert(QStringLiteral("error"), error);
		return compactJson(o);
	}
	QJsonArray array;
	for (const PurchaseList::Item &item : items) array.append(purchaseItemJson(item));
	o.insert(QStringLiteral("summary"), PurchaseList::summarize(items).toJson());
	o.insert(QStringLiteral("items"), array);
	return compactJson(o);
}

/**
	@brief QetScriptApi::exportPurchaseList
	Write the purchase list of the project in memory to @p output: .xlsx
	as an Excel workbook, else CSV. Options JSON: {online: true asks the
	Data Portal for articles the cache does not know, erp: true writes
	<name>_ERP.csv beside it}. The EDZ packages of the data folder are
	always read.
	@return JSON {articles, open, priced, with_gtin, total, currencies,
	lookup, files[]}, or {error}
*/
QString QetScriptApi::exportPurchaseList(const QString &output, const QString &optionsJson)
{
	QJsonObject o;
	if (!m_project) {
		o.insert(QStringLiteral("error"), QStringLiteral("no project"));
		return compactJson(o);
	}
	const QJsonObject options = QJsonDocument::fromJson(optionsJson.toUtf8()).object();
	QString error;
	QList<PurchaseList::Item> items = PurchaseList::collect(m_project, &error);
	if (!error.isEmpty()) {
		o.insert(QStringLiteral("error"), error);
		return compactJson(o);
	}
	const PurchaseFetch::Result fetched =
			PurchaseFetch::fetch(items, options.value(QStringLiteral("online")).toBool(false));
	if (fetched.from_portal + fetched.from_edz + fetched.not_found > 0)
		items = PurchaseList::collect(m_project, &error);
	QStringList written;
	if (!PurchaseList::write(items, output, options.value(QStringLiteral("erp")).toBool(false),
							 &written, &error)) {
		o.insert(QStringLiteral("error"), error);
		log(QStringLiteral("qet.exportPurchaseList: %1").arg(error));
		return compactJson(o);
	}
	o = PurchaseList::summarize(items).toJson();
	o.insert(QStringLiteral("lookup"), fetched.toJson());
	o.insert(QStringLiteral("files"), QJsonArray::fromStringList(written));
	return compactJson(o);
}

/**
	@brief QetScriptApi::fetchCommercialData
	Fill the article data cache for the articles of the project: EDZ
	packages of the data folder, and the Data Portal when @p online.
	@return JSON {articles, cached, from_portal, from_edz, not_found, error?}
*/
QString QetScriptApi::fetchCommercialData(bool online)
{
	QJsonObject o;
	if (!m_project) {
		o.insert(QStringLiteral("error"), QStringLiteral("no project"));
		return compactJson(o);
	}
	QString error;
	const QList<PurchaseList::Item> items = PurchaseList::collect(m_project, &error);
	if (!error.isEmpty()) {
		o.insert(QStringLiteral("error"), error);
		return compactJson(o);
	}
	return compactJson(PurchaseFetch::fetch(items, online).toJson());
}

/**
	@return the company price list (Bestellnummer;Preis;Lieferzeit;Lieferant),
	empty when no company data folder is set up
*/
QString QetScriptApi::purchasePriceListPath() const
{
	return QDir::toNativeSeparators(PurchaseList::priceListPath());
}

/**
	@brief QetScriptApi::compareTiaTags
	Compare a TIA tag table (.xlsx or SimaticML .xml) with the PLC channels.
	@return CSV lines as --compare-tia-tags writes them, the header first:
	status;address_plan;address_tia;name_plan;name_tia;comment_plan;
	comment_tia;module;row;folio. Empty if the file cannot be read.
*/
QStringList QetScriptApi::compareTiaTags(const QString &tagFile)
{
	if (!m_project) return {};
	QString error;
	const auto tags = TiaPlcTags::read(tagFile, &error);
	if (!error.isEmpty()) {
		log(QStringLiteral("qet.compareTiaTags: %1").arg(error));
		if (tags.isEmpty()) return {};
	}
	QStringList lines = TiaPlcTags::reportCsv(
		TiaPlcTags::compare(TiaPlcTags::channels(m_project), tags)).split(QLatin1Char('\n'));
	while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
	return lines;
}

/**
	@brief QetScriptApi::applyTiaTags
	Take the names and comments of a TIA tag table into the IO tables of
	the PLC modules: for every channel with the same address the tag name
	becomes its symbolic address, the tag comment (if any) its function
	text. One undo step (qet.undo()).
	@return number of IO rows changed, -1 on error
*/
int QetScriptApi::applyTiaTags(const QString &tagFile)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.applyTiaTags: project is read-only"));
		return -1;
	}
	QString error;
	const auto tags = TiaPlcTags::read(tagFile, &error);
	if (tags.isEmpty()) {
		log(QStringLiteral("qet.applyTiaTags: %1").arg(error.isEmpty() ? QStringLiteral("no tags") : error));
		return -1;
	}
	const auto cmp = TiaPlcTags::compare(TiaPlcTags::channels(m_project), tags);
	auto *undo = new QUndoCommand(QObject::tr("Take over PLC tags from TIA Portal"));
	const int changed = TiaPlcTags::apply(cmp, undo);
	if (undo->childCount() > 0) m_project->undoStack()->push(undo);
	else delete undo;
	return changed;
}

bool QetScriptApi::exportWiring(const QString &output)
{
	return runFlag(QStringLiteral("--export-wiring"), {output});
}

bool QetScriptApi::exportNets(const QString &output)
{
	return runFlag(QStringLiteral("--export-nets"), {output});
}

bool QetScriptApi::exportLinks(const QString &output)
{
	return runFlag(QStringLiteral("--export-links"), {output});
}

bool QetScriptApi::exportInfo(const QString &output)
{
	return runFlag(QStringLiteral("--info"), output.isEmpty() ? QStringList{} : QStringList{output});
}

bool QetScriptApi::setTitleBlock(const QString &output, const QStringList &assignments)
{
	QStringList args{output};
	args << assignments;
	return runFlag(QStringLiteral("--set-titleblock"), args);
}

/**
	@brief QetScriptApi::saveFromDatabase
	Write @p output from the project database alone (QET-SQL-FORMAT S3z1).
	@return false if the database could not be copied or the file written
*/
bool QetScriptApi::saveFromDatabase(const QString &output)
{
	if (!m_project || output.isEmpty()) return false;
	QString error;
	if (!m_project->dataBase()->writeProjectFromDatabase(output, &error)) {
		log(QStringLiteral("qet.saveFromDatabase: %1").arg(error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::save
	Write this project's own current in-memory state -- unlike every export
	method above, this does NOT go through runFlag()/CLIExport::run(): that
	reopens the project fresh from its file on disk, which would never see
	any addElement()/setElementPosition()/moveElement()/deleteElement() this
	script made, only silently rewrite the file exactly as it already was.
	Caught by testing this against a script that added an element and
	called save(): the element counted correctly in memory but the saved
	file didn't have it, since the old implementation opened an unrelated,
	unmodified second copy of the project to write.

	With no output path, this goes through QETProject::write() -- the same
	path "Enregistrer" uses -- so it honours read-only mode the same way,
	updates saveddate/savedtime, and clears the modified flag. A plain
	QFile write used to skip all of that and could tear the file on an
	interruption, where write() goes through QET::writeXmlFile()'s
	QSaveFile. With an explicit output path this is a save to a different
	file, so it goes through QET::writeXmlFile() directly without touching
	the project's own filePath() or read-only state, the same way "Save As"
	targeting a writable location is allowed even for a project opened
	read-only.
	An output path ending in .qetdb is written as one, keeping the history
	the project's file keeps (QETProject::writeDatabaseFile()).
	@param output path to write to; the project's own file path if empty
	@return false if there is no output path to use, or the write failed
*/
bool QetScriptApi::save(const QString &output)
{
	if (!m_project) return false;

		//Not onto a file someone else has open (their lock beside it); the
		//lock this project holds itself is no conflict
	{
		const QString target = output.isEmpty() ? m_project->filePath() : output;
		const ProjectLock::Holder holder = target.isEmpty() ? ProjectLock::Holder()
			: ProjectLock::liveHolder(target, m_project->lock() ? m_project->lock()->session() : QString());
		if (holder.valid) {
			log(QStringLiteral("qet.save: %1 is open by %2 on %3 (lock file %4); not written -- pass another output path")
				.arg(target, holder.user, holder.host, ProjectLock::lockPathFor(target)));
			return false;
		}
	}

	if (output.isEmpty())
	{
		if (m_project->filePath().isEmpty()) {
			log(QStringLiteral("qet.save: no output path given and the project has none of its own -- pass one"));
			return false;
		}
		const QETResult result = m_project->write();
		if (!result.isOk()) {
			log(QStringLiteral("qet.save: %1").arg(result.errorMessage()));
			return false;
		}
		return true;
	}

	QString error_message;
	if (QetDbFile::isDatabasePath(output)
			? !m_project->writeDatabaseFile(output, &error_message)
			: QETProject::isContainerPath(output)
			? !m_project->writeContainerFile(output, &error_message)
			: ![&]() { QDomDocument xml_doc(m_project->toXml());
					   return QET::writeXmlFile(xml_doc, output, &error_message); }()) {
		log(QStringLiteral("qet.save: %1").arg(error_message));
		return false;
	}
	return true;
}

void QetScriptApi::log(const QString &message)
{
	QTextStream(stderr) << message << "\n";
	if (m_live_log) m_live_log->append(message);
}

/**
	@brief QetScriptApi::setLive
	A run asked for by an assistant (LiveServer): what the script logs is
	collected in @p log for the answer, and a message box -- which would
	wait for someone who did not ask for it -- is logged instead.
*/
void QetScriptApi::setLive(QStringList *log)
{
	m_live_log = log;
}

/**
	@brief QetScriptApi::unbuiltInformation
	@return the information of the symbol @p elementUuid on the folio
	@p folioIndex when that folio is not built (lazy folios) and the
	symbol's information can be read and changed through the project
	database alone (projectDataBase::canEditUnbuilt()); nothing otherwise,
	the folio to be built
*/
std::optional<DiagramContext> QetScriptApi::unbuiltInformation(int folioIndex, const QString &elementUuid) const
{
	if (!m_project || folioIndex < 0 || folioIndex >= m_project->folios().count()) return std::nullopt;
	Diagram *folio = m_project->folios().at(folioIndex);
	const QUuid uuid(elementUuid);
	projectDataBase *database = m_project->dataBase();
	if (folio->isLoaded() || !database->rowsFromDocument()
			|| !database->folioUuidsOfElements({uuid}).contains(folio->uuid())
			|| !database->canEditUnbuilt(uuid)) {
		return std::nullopt;
	}
	return database->elementInformation(uuid);
}

/**
	@brief QetScriptApi::built
	@return @p folio, built if it was not yet (lazy folios), as showing
	it builds it: what a call reading or changing its items needs. A
	folio's own data (title block, border, wire defaults) needs no build.
*/
Diagram *QetScriptApi::built(Diagram *folio) const
{
	if (folio && m_project)
		m_project->buildFolioToShow(folio);
	return folio;
}

/**
	@brief QetScriptApi::findElement
	@param folioIndex
	@param elementUuid as returned by addElement(), or read from the
	element's own uuid attribute
	@return the matching element on that folio, or nullptr
*/
Element *QetScriptApi::findElement(int folioIndex, const QString &elementUuid) const
{
	if (!m_project) return nullptr;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return nullptr;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Element *elmt : std::as_const(content.m_elements)) {
		if (elmt->uuid().toString() == elementUuid)
			return elmt;
	}
	return nullptr;
}

Terminal *QetScriptApi::findTerminal(int folioIndex, const QString &elementUuid,
									 int terminalIndex, const QString &caller)
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) {
		log(QStringLiteral("qet.%1: no element %2 on folio %3").arg(caller, elementUuid).arg(folioIndex));
		return nullptr;
	}
	const QList<Terminal *> terminals = element->terminals();
	if (terminalIndex < 0 || terminalIndex >= terminals.count()) {
		log(QStringLiteral("qet.%1: %2 has %3 terminal(s), no index %4")
			.arg(caller, element->name()).arg(terminals.count()).arg(terminalIndex));
		return nullptr;
	}
	return terminals.at(terminalIndex);
}

/**
	@brief QetScriptApi::findConductor
	The single conductor attached to a terminal, or nullptr.

	Conductors carry no persisted uuid, and the terminal1/terminal2 ids the
	file uses for their ends are folio-scoped integers QElectroTech
	renumbers on every save, so a conductor has no name that survives a
	save/load cycle. Naming one by a terminal it is attached to does, and
	it reads the way the question is usually asked ("the wire on A1 of
	KM1"). A terminal with several conductors on it does not name one, so
	refuse rather than silently take the first.
*/
Conductor *QetScriptApi::findConductor(int folioIndex, const QString &elementUuid,
									   int terminalIndex, const QString &caller)
{
	Terminal *terminal = findTerminal(folioIndex, elementUuid, terminalIndex, caller);
	if (!terminal) return nullptr;
	const QList<Conductor *> conductors = terminal->conductors();
	if (conductors.isEmpty()) {
		log(QStringLiteral("qet.%1: terminal %2 of %3 has no conductor on it")
			.arg(caller).arg(terminalIndex).arg(elementUuid));
		return nullptr;
	}
	if (conductors.count() > 1) {
		log(QStringLiteral("qet.%1: terminal %2 of %3 carries %4 conductors, so it does "
						   "not name one -- use a terminal with a single conductor")
			.arg(caller).arg(terminalIndex).arg(elementUuid).arg(conductors.count()));
		return nullptr;
	}
	return conductors.first();
}

namespace {

/**
	Read or write one named conductor property. The names are the ones the
	project file uses for the same fields (ConductorProperties::toXml), so
	that what a script sets is what a reader of the .qet sees, rather than
	a third spelling invented here.
*/
QString conductorPropertyValue(const ConductorProperties &p, const QString &name)
{
	if (name == QLatin1String("num"))               return p.text;
	if (name == QLatin1String("formula"))           return p.m_formula;
	if (name == QLatin1String("function"))          return p.m_function;
	if (name == QLatin1String("bus"))               return p.m_bus;
	if (name == QLatin1String("cable"))             return p.m_cable;
	if (name == QLatin1String("tension_protocol"))  return p.m_tension_protocol;
	if (name == QLatin1String("conductor_color"))   return p.m_wire_color;
	if (name == QLatin1String("conductor_section")) return p.m_wire_section;
	if (name == QLatin1String("length"))            return p.m_length;
	if (name == QLatin1String("conductor_type"))    return p.m_conductor_type;
	if (name == QLatin1String("manufacturer"))      return p.m_manufacturer;
	if (name == QLatin1String("manufacturer_reference")) return p.m_manufacturer_reference;
	if (name == QLatin1String("color"))             return p.color.name();
	if (name == QLatin1String("text_color"))        return p.text_color.name();
	if (name == QLatin1String("color2"))            return p.m_color_2.name();
	if (name == QLatin1String("bicolor"))           return p.m_bicolor ? QStringLiteral("true") : QStringLiteral("false");
	if (name == QLatin1String("dash-size"))         return QString::number(p.m_dash_size);
	if (name == QLatin1String("condsize"))          return QString::number(p.cond_size);
	if (name == QLatin1String("numsize"))           return QString::number(p.text_size);
	if (name == QLatin1String("displaytext"))       return p.m_show_text ? QStringLiteral("true") : QStringLiteral("false");
	if (name == QLatin1String("fluid_line"))        return Fluid::lineKindToString(p.m_fluid_line);
	if (name == QLatin1String("style")) {
		if (p.style == Qt::DashLine)    return QStringLiteral("dashed");
		if (p.style == Qt::DashDotLine) return QStringLiteral("dashdotted");
		return QStringLiteral("normal");
	}
	return QString();
}

bool setConductorPropertyValue(ConductorProperties &p, const QString &name, const QString &value)
{
	if (name == QLatin1String("num"))               { p.text = value; return true; }
	if (name == QLatin1String("formula"))           { p.m_formula = value; return true; }
	if (name == QLatin1String("function"))          { p.m_function = value; return true; }
	if (name == QLatin1String("bus"))               { p.m_bus = value; return true; }
	if (name == QLatin1String("cable"))             { p.m_cable = value; return true; }
	if (name == QLatin1String("tension_protocol"))  { p.m_tension_protocol = value; return true; }
	if (name == QLatin1String("conductor_color"))   { p.m_wire_color = value; return true; }
	if (name == QLatin1String("conductor_section")) { p.m_wire_section = value; return true; }
	if (name == QLatin1String("length"))            { p.m_length = value.trimmed(); return true; }
	if (name == QLatin1String("conductor_type"))    { p.m_conductor_type = value.trimmed(); return true; }
	if (name == QLatin1String("manufacturer"))      { p.m_manufacturer = value.trimmed(); return true; }
	if (name == QLatin1String("manufacturer_reference")) { p.m_manufacturer_reference = value.trimmed(); return true; }
	// The two real colours are QColor, not free text: an unparseable name
	// would otherwise be stored as an invalid colour and drawn as black.
	if (name == QLatin1String("color") || name == QLatin1String("text_color")
		|| name == QLatin1String("color2"))
	{
		const QColor c(value);
		if (!c.isValid()) return false;
		if (name == QLatin1String("color")) p.color = c;
		else if (name == QLatin1String("color2")) p.m_color_2 = c;
		else p.text_color = c;
		return true;
	}
	if (name == QLatin1String("bicolor") || name == QLatin1String("displaytext"))
	{
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) return false;
		(name == QLatin1String("bicolor") ? p.m_bicolor : p.m_show_text) = (v == QLatin1String("true"));
		return true;
	}
	if (name == QLatin1String("dash-size") || name == QLatin1String("numsize"))
	{
		bool ok = false;
		const int n = value.toInt(&ok);
		if (!ok || n < 1) return false;
		(name == QLatin1String("dash-size") ? p.m_dash_size : p.text_size) = n;
		return true;
	}
	if (name == QLatin1String("condsize"))
	{
		bool ok = false;
		const double d = value.toDouble(&ok);
		if (!ok || d <= 0) return false;
		p.cond_size = d;
		return true;
	}
	if (name == QLatin1String("style"))
	{
		// The three the file format can express (ConductorProperties::readStyle);
		// any other Qt pen style would be written back as a solid line.
		if (value == QLatin1String("normal"))          p.style = Qt::SolidLine;
		else if (value == QLatin1String("dashed"))     p.style = Qt::DashLine;
		else if (value == QLatin1String("dashdotted")) p.style = Qt::DashDotLine;
		else return false;
		return true;
	}
	if (name == QLatin1String("fluid_line"))
	{
		// What a fluid line is used for: none, working, pilot, exhaust.
		// As in the conductor panel, the kind also sets the pen: a
		// working line solid, a pilot or exhaust line dashed.
		const Fluid::LineKind kind = Fluid::lineKindFromString(value);
		if (kind == Fluid::LineKind::None && value != QLatin1String("none"))
			return false;
		p.m_fluid_line = kind;
		if (kind == Fluid::LineKind::Working)
			p.style = Qt::SolidLine;
		else if (kind != Fluid::LineKind::None)
			p.style = Qt::DashLine;
		return true;
	}
	return false;
}

const QStringList &conductorPropertyNames()
{
	static const QStringList names {
		QStringLiteral("num"), QStringLiteral("formula"), QStringLiteral("function"),
		QStringLiteral("bus"), QStringLiteral("cable"), QStringLiteral("tension_protocol"),
		QStringLiteral("conductor_color"), QStringLiteral("conductor_section"),
		QStringLiteral("color"), QStringLiteral("text_color"), QStringLiteral("color2"),
		QStringLiteral("bicolor"), QStringLiteral("style"), QStringLiteral("dash-size"),
		QStringLiteral("condsize"), QStringLiteral("numsize"), QStringLiteral("displaytext"),
		QStringLiteral("fluid_line"),
		QStringLiteral("length"),
			//what the wire is bought as
		QStringLiteral("conductor_type"), QStringLiteral("manufacturer"),
		QStringLiteral("manufacturer_reference")};
	return names;
}

} // namespace

bool QetScriptApi::setInfoKey(int folioIndex, const QString &elementUuid,
							  const QString &key, const QString &value, const QString &caller)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (key.isEmpty()) {
		log(QStringLiteral("qet.%1: empty information key").arg(caller));
		return false;
	}
	if (key == QETInformation::ELMT_FORMULA_ID) {
		log(QStringLiteral("qet.%1: \"%2\" is internal, follow a numbering with numberElement()")
				.arg(caller, key));
		return false;
	}
		//A symbol on a folio not built whose information nothing else
		//shows is changed through the project database, its folio left
		//unbuilt (stage D5)
	if (key != QETInformation::ELMT_FORMULA) {
		if (const auto stored = unbuiltInformation(folioIndex, elementUuid)) {
			if (stored->value(key).toString() == value) return true; // nothing to push
			DiagramContext new_info = *stored;
			new_info.addValue(key, value);
			m_project->undoStack()->push(new ChangeStoredElementInformationCommand(
											 m_project, QUuid(elementUuid), *stored, new_info));
			return true;
		}
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	const DiagramContext old_info = element->elementInformations();
	if (old_info.value(key).toString() == value) return true; // nothing to push
	DiagramContext new_info = old_info;
	new_info.addValue(key, value);
		// A formula written by hand follows no numbering scheme
	if (key == QETInformation::ELMT_FORMULA) {
		new_info.remove(QETInformation::ELMT_FORMULA_ID);
	}

	auto *cmd = new ChangeElementInformationCommand(element, old_info, new_info);
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::addElement
	Place a new element on a folio, through the same AddGraphicsObjectCommand
	the interactive drag-from-collection-panel path uses (see
	DiagramEventAddElement::addElement()) -- so Ctrl+Z undoes it exactly as
	it would a manually dropped element.

	Like that path, the element is first imported into the project's own
	embedded collection (QETProject::importElement()): building straight
	from a common://custom:// location without embedding it left the saved
	.qet referencing a definition outside the project, missing on any
	machine that doesn't have that same collection installed.

	importElement() can, on a name collision with a different, already
	embedded element, pop a modal dialog asking the user to choose -- with
	nobody there to answer it in a script, headless or interactive, that is
	exactly the hang class this whole API is built to avoid (see the class
	comment). Detected and refused before it can happen, rather than risked.

	@param folioIndex
	@param locationPath an element collection path, e.g.
	"embed://some/path.elmt" or "common://10_electric/...elmt"
	@param x @param y target position, in the diagram's own coordinates
	@return the new element's uuid (empty string on failure -- read-only
	project, bad folio index, an import collision, or the location could
	not be resolved/built)
*/
QString QetScriptApi::addElement(int folioIndex, const QString &locationPath, double x, double y)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addElement: project is read-only"));
		return QString();
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	Diagram *diagram = built(diagrams.at(folioIndex));

	// ElementsLocation::setPath() forces ANY path to embed:// as soon as a
	// non-null project is given, common://custom:// included -- passing
	// m_project unconditionally here (as the pre-fix code did) silently
	// turned every non-embed:: locationPath into a lookup for an embedded
	// element that was never there. Caught by actually running this
	// against a common:// path: "does not resolve to an element" even
	// though the file plainly exists.
	ElementsLocation location = locationPath.startsWith(QStringLiteral("embed://"))
			? ElementsLocation(locationPath, m_project)
			: ElementsLocation(locationPath);
	if (!location.isElement() || !location.exist()) {
		log(QStringLiteral("qet.addElement: '%1' does not resolve to an element").arg(locationPath));
		return QString();
	}

	ElementsLocation import_location = location;
	if (!(location.isProject() && location.project() == m_project))
	{
		const QString import_path = location.isFileSystem()
				? QStringLiteral("import/") + location.collectionPath(false)
				: location.collectionPath(false);
		// An element file that exists but cannot be read gives a null
		// uuid(), which the collision check below would misreport as "a
		// different element" -- say what actually went wrong instead.
		if (location.isFileSystem()
				&& location.pugiXml().document_element().empty()) {
			const QString file = QDir::toNativeSeparators(
						QFileInfo(location.fileSystemPath()).absoluteFilePath());
			log(QStringLiteral("qet.addElement: could not read element '%1' (file '%2', "
								"%3 characters)").arg(locationPath, file).arg(file.size()));
			return QString();
		}
		const ElementsLocation existing(import_path, m_project);
		if (existing.exist() && existing.uuid() != location.uuid()) {
			log(QStringLiteral("qet.addElement: '%1' would collide with a different element "
								"already embedded under the same name -- refusing rather than "
								"risk the interactive import-conflict dialog").arg(locationPath));
			return QString();
		}

		import_location = m_project->importElement(location);
		if (!import_location.exist()) {
			log(QStringLiteral("qet.addElement: could not import '%1' into the project").arg(locationPath));
			return QString();
		}
	}

	int state = 0;
	Element *element = ElementFactory::Instance()->createElement(import_location, nullptr, &state);
	if (state) {
		delete element;
		log(QStringLiteral("qet.addElement: could not build element from '%1'").arg(locationPath));
		return QString();
	}

	const QPointF pos(x, y);
	element->setPos(pos);
	diagram->addItem(element);

	auto *undo_group = new QUndoCommand(QObject::tr("insert %1").arg(element->name()));
	new AddGraphicsObjectCommand(element, diagram, pos, undo_group);
	diagram->undoStack().push(undo_group);

	return element->uuid().toString();
}

bool QetScriptApi::setElementPosition(int folioIndex, const QString &elementUuid, double x, double y)
{
	if (m_project && m_project->isReadOnly()) {
		log(QStringLiteral("qet.setElementPosition: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	const QVariant old_value = element->pos();
	const QVariant new_value = QPointF(x, y);
	if (old_value == new_value) return true; // already there; nothing to push

	auto *cmd = new QPropertyUndoCommand(element, "pos", old_value, new_value);
	cmd->setText(QObject::tr("Move %1").arg(element->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::moveElement(int folioIndex, const QString &elementUuid, double dx, double dy)
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	const QPointF p = element->pos();
	return setElementPosition(folioIndex, elementUuid, p.x() + dx, p.y() + dy);
}

/**
	@brief QetScriptApi::deleteElement
	Through DeleteQGraphicsItemCommand -- the same command the Delete key
	uses -- so any conductors attached to the element's terminals are
	cleaned up the same way, not left dangling.
*/
bool QetScriptApi::deleteElement(int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_elements << element;
		// The wires on its terminals go with it, as when the Delete key
		// removes a selected element (DiagramContent puts them in
		// m_conductors_to_update); without them they stay on the folio,
		// attached to an element that is no longer there.
	for (Terminal *terminal : element->terminals()) {
		for (Conductor *conductor : terminal->conductors()) {
			if (!content.m_conductors_to_update.contains(conductor))
				content.m_conductors_to_update << conductor;
		}
	}
	if (DeleteQGraphicsItemCommand::hasNonDeletableTerminal(content)) {
		log(QStringLiteral("qet.deleteElement: %1 has a non-deletable terminal (linked master/slave?), refusing").arg(elementUuid));
		return false;
	}

	auto *cmd = new DeleteQGraphicsItemCommand(diagram, content);
	diagram->undoStack().push(cmd);
	return true;
}

bool QetScriptApi::rotateElement(int folioIndex, const QString &elementUuid, double angle)
{
	if (m_project && m_project->isReadOnly()) {
		log(QStringLiteral("qet.rotateElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	// The same property command RotateSelectionCommand pushes for an
	// Element -- deliberately not RotateSelectionCommand itself, which
	// works on diagram->selectedItems() and would mean quietly rewriting
	// the user's selection to rotate one element by uuid. For a single
	// element the two are mechanically identical: that class special-cases
	// Element::Type to exactly this one command, and only adds a second,
	// positional one when rotating a multi-item selection as a group.
	auto *cmd = new QPropertyUndoCommand(element, "rotation",
										 QVariant(element->rotation()),
										 QVariant(element->rotation() + angle));
	cmd->setText(QObject::tr("Rotate %1").arg(element->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::mirrorElement
	Mirror an element in place, as "Miroir horizontal" (left and right
	swap) or, with @p vertical, "Miroir vertical" (top and bottom swap)
	do on a selection. Mirroring twice the same way puts it back.
	@return false if the element is not found or the project is read only
*/
bool QetScriptApi::mirrorElement(int folioIndex, const QString &elementUuid, bool vertical)
{
	if (m_project && m_project->isReadOnly()) {
		log(QStringLiteral("qet.mirrorElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	m_project->undoStack()->push(new MirrorSelectionCommand(
		{element}, vertical ? Qt::Vertical : Qt::Horizontal));
	return true;
}

/**
	@brief QetScriptApi::elementMirror
	@return the mirrors of the element about its own axes, as saved in the
	project (Element::setMirror()): "horizontal", "vertical", "both", or ""
	if it is not mirrored or not found. On a turned element, a horizontal
	mirror of the folio is a vertical mirror of the element.
*/
QString QetScriptApi::elementMirror(int folioIndex, const QString &elementUuid) const
{
	const Element *element = findElement(folioIndex, elementUuid);
	if (!element || !element->isMirrored()) return QString();
	if (!element->hasVerticalMirror()) return QStringLiteral("horizontal");
	if (!element->hasHorizontalMirror()) return QStringLiteral("vertical");
	return QStringLiteral("both");
}

QStringList QetScriptApi::elementUuids(int folioIndex) const
{
	QStringList uuids;
	if (!m_project) return uuids;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return uuids;
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Element *elmt : std::as_const(content.m_elements)) {
		uuids << elmt->uuid().toString();
	}
	return uuids;
}

QString QetScriptApi::elementName(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	return element ? element->name() : QString();
}

/**
	@brief QetScriptApi::elementTerminals
	The element's terminals, in the order addConductor() indexes them: one
	entry per terminal, "<index>: <name> (<n> conductor(s)) <uuid>".
	Descriptive rather than structured because its only job is to let a
	script -- or a human reading a script's output -- see which index is
	which before wiring anything to it.

	The calls take the index; the uuid is what to hold instead, and
	terminalIndex() turns it back into the index. It is Terminal::
	stableUuid(): the terminal's own uuid, which every terminal of an
	opened project has (TerminalUuids::fillMissing()), or for a symbol
	imported since the project was opened the value the next opening will
	give it. It comes from the symbol's definition, so it names a terminal
	only together with its element: two coils of one type placed side by
	side have the same terminal uuids.

	The index is the terminal's place in Element::terminals(), and that is
	@b not the order the .elmt lists them in. Element::parseTerminal()
	re-sorts the list on every insertion, top to bottom and then left to
	right on each terminal's local position, so index 0 is the topmost
	terminal. bobine_ka_a_remanence.elmt writes A2 (y=20) before A1 (y=-20)
	and index 0 is A1. Of the 837 shipped elements whose terminals all have
	distinct names, 619 list them in a different order than this. Two
	terminals at the same point tie, and the sort is not stable, so which
	of those is which is undefined -- read this listing rather than
	assuming.
*/
QStringList QetScriptApi::elementTerminals(int folioIndex, const QString &elementUuid) const
{
	QStringList list;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return list;
	const QList<Terminal *> terminals = element->terminals();
	for (int i = 0 ; i < terminals.count() ; ++i)
	{
		Terminal *t = terminals.at(i);
			//One multi-argument arg(): chained ones would also replace a
			//"%3" or "%4" inside the terminal's name
		list << QStringLiteral("%1: %2 (%3 conductor(s)) %4")
				.arg(QString::number(i),
					 t->name().isEmpty() ? QStringLiteral("-") : t->name(),
					 QString::number(t->conductorsCount()),
					 t->stableUuid().toString());
	}
	return list;
}

/**
	@brief QetScriptApi::terminalIndex
	The current index in elementTerminals() of the terminal of the element
	@p elementUuid whose uuid is @p terminalUuid, or -1 -- also when two of
	its terminals carry that uuid, since the index would then be a guess.
	The index is what addConductor() and the conductor calls take; unlike
	the uuid, it is undefined between two terminals at the same point.
*/
int QetScriptApi::terminalIndex(int folioIndex, const QString &elementUuid,
								const QString &terminalUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	const QUuid wanted(terminalUuid);
	if (!element || wanted.isNull()) return -1;

	int found = -1;
	const QList<Terminal *> terminals = element->terminals();
	for (int i = 0 ; i < terminals.count() ; ++i) {
		if (terminals.at(i)->stableUuid() != wanted) continue;
		if (found >= 0) return -1;
		found = i;
	}
	return found;
}

QString QetScriptApi::elementInfo(int folioIndex, const QString &elementUuid, const QString &key) const
{
	if (const auto stored = unbuiltInformation(folioIndex, elementUuid))
		return stored->value(key).toString();
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return QString();
	return element->elementInformations().value(key).toString();
}

bool QetScriptApi::setElementInfo(int folioIndex, const QString &elementUuid,
								  const QString &key, const QString &value)
{
	return setInfoKey(folioIndex, elementUuid, key, value, QStringLiteral("setElementInfo"));
}

QString QetScriptApi::elementLabel(int folioIndex, const QString &elementUuid) const
{
	return elementInfo(folioIndex, elementUuid, QETInformation::ELMT_LABEL);
}

bool QetScriptApi::setElementLabel(int folioIndex, const QString &elementUuid, const QString &label)
{
	return setInfoKey(folioIndex, elementUuid, QETInformation::ELMT_LABEL, label,
					  QStringLiteral("setElementLabel"));
}

/**
	@brief QetScriptApi::addConductor
	Wire terminal terminalIndexA of one element to terminalIndexB of
	another, on the same folio, through ConductorCreator -- the same class
	the "draw a selection rectangle over terminals" GUI path uses. Going
	through it rather than constructing a Conductor directly is what makes
	the new conductor inherit an existing potential's properties and take
	part in conductor auto-numbering; a hand-built one would be silently
	outside both.

	Refuses, rather than creating anything, when the two terminals sit on
	two different existing potentials: ConductorCreator then has to ask
	which one's properties the new conductor should inherit, and it asks
	with a plain modal QDialog that QET::QetMessageBox's non-interactive
	mode does not cover -- so under headless --run there would be nobody to
	answer it and the script would hang forever. Same reasoning, and the
	same choice, as addElement() makes about the import-conflict dialog.
	@return true if a conductor was created
*/
bool QetScriptApi::addConductor(int folioIndex,
								const QString &elementUuidA, int terminalIndexA,
								const QString &elementUuidB, int terminalIndexB)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addConductor: project is read-only"));
		return false;
	}
	const QString caller = QStringLiteral("addConductor");
	Terminal *t1 = findTerminal(folioIndex, elementUuidA, terminalIndexA, caller);
	Terminal *t2 = findTerminal(folioIndex, elementUuidB, terminalIndexB, caller);
	if (!t1 || !t2) return false;

	if (t1 == t2) {
		log(QStringLiteral("qet.addConductor: both ends are the same terminal"));
		return false;
	}
	if (t1->isLinkedTo(t2)) {
		log(QStringLiteral("qet.addConductor: those two terminals are already wired together"));
		return false;
	}
	if (!t1->hasRoomForWire() || !t2->hasRoomForWire()) {
		log(QStringLiteral("qet.addConductor: a terminal already has as many wires as the "
						   "project's wires-per-terminal limit allows"));
		return false;
	}
	if (!t1->canBeLinkedTo(t2)) {
		log(QStringLiteral("qet.addConductor: those two terminals cannot be linked"));
		return false;
	}

	const QList<Terminal *> terminals {t1, t2};
	if (ConductorCreator::needsPotentialChoice(terminals)) {
		log(QStringLiteral("qet.addConductor: those terminals are on two different existing "
						   "potentials, so creating a conductor would ask which one to inherit "
						   "-- refusing rather than open a dialog no script can answer"));
		return false;
	}

	Diagram *diagram = built(m_project->folios().at(folioIndex));
	ConductorCreator creator(diagram, terminals);
	Q_UNUSED(creator)

	// ConductorCreator has no return value and several ways to decline
	// quietly, so report what actually happened rather than that it ran.
	return t1->isLinkedTo(t2);
}

namespace {
/// "{element uuid} terminal N", the form conductors() prints an end in and
/// the conductor calls take as element uuid + terminal index.
QString describeEnd(Terminal *t)
{
	if (!t || !t->parentElement()) return QStringLiteral("?");
	return QStringLiteral("%1 terminal %2")
			.arg(t->parentElement()->uuid().toString())
			.arg(t->parentElement()->terminals().indexOf(t));
}
} // namespace

/**
	@brief QetScriptApi::conductors
	One line per conductor on the folio: which terminals it joins and its
	number, in the form setConductorProperty() addresses them. Descriptive
	rather than structured for the same reason elementTerminals() is -- it
	exists so a script, or a person reading its output, can see what is
	there before changing it.
*/
QStringList QetScriptApi::conductors(int folioIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return list;

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	const QList<Conductor *> all = content.conductors(DiagramContent::AnyConductor);
	for (Conductor *c : all)
	{
		list << QStringLiteral("%1 -- %2 : num='%3'")
				.arg(describeEnd(c->terminal1), describeEnd(c->terminal2), c->properties().text);
	}
	return list;
}

/**
	@brief QetScriptApi::conductorUuids
	The uuid of every conductor on the folio, in the order conductors()
	lists them.
*/
QStringList QetScriptApi::conductorUuids(int folioIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return list;

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Conductor *c : content.conductors(DiagramContent::AnyConductor))
		list << c->uuid().toString();
	return list;
}

/**
	@brief QetScriptApi::conductorEnds
	The two ends of the conductor carrying @p uuid, each as
	"{element uuid} terminal N" -- the element uuid and terminal index the
	conductor calls take -- or an empty list if the folio has no such
	conductor. A uuid names one conductor even where two meet at a terminal,
	which an element uuid + terminal index cannot.
*/
QStringList QetScriptApi::conductorEnds(int folioIndex, const QString &uuid) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	const QUuid wanted(uuid);
	if (wanted.isNull()) return {};

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Conductor *c : content.conductors(DiagramContent::AnyConductor))
		if (c->uuid() == wanted)
			return {describeEnd(c->terminal1), describeEnd(c->terminal2)};
	return {};
}

QString QetScriptApi::conductorProperty(int folioIndex, const QString &elementUuid,
										int terminalIndex, const QString &property) const
{
	// const_cast: findConductor logs, and log() writes to stderr, which is
	// not a const operation on this object. The lookup itself changes
	// nothing.
	auto *self = const_cast<QetScriptApi *>(this);
	Conductor *conductor = self->findConductor(folioIndex, elementUuid, terminalIndex,
											   QStringLiteral("conductorProperty"));
	if (!conductor) return QString();
	return conductorPropertyValue(conductor->properties(), property);
}

/**
	@brief QetScriptApi::setConductorProperty
	Set one property on the conductor attached to a terminal -- and on
	every other conductor of the same electrical potential.

	That is not a convenience, it is the rule the application already
	follows: SearchAndReplaceWorker does exactly this, pushing one
	QPropertyUndoCommand per conductor of relatedPotentialConductors()
	inside a single macro, because a wire number, colour or section
	describes a potential and not one drawn segment. Setting it on one
	conductor and leaving the rest of the potential disagreeing would
	produce a file no GUI action could have produced.

	One thing stops at a terminal element with its function separation
	enabled: every property but what the node itself describes -- the
	voltage / protocol and the drawing of the wire -- which still
	crosses it (@see Conductor::functionSeparatedConductors).
	@return true if anything was changed, or if it already held that value
*/
bool QetScriptApi::setConductorProperty(int folioIndex, const QString &elementUuid,
										int terminalIndex, const QString &property,
										const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setConductorProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!conductorPropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, conductorPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex, caller);
	if (!conductor) return false;

	ConductorProperties properties = conductor->properties();
	if (!setConductorPropertyValue(properties, property, value)) {
		log(QStringLiteral("qet.%1: '%2' is not a valid value for %3")
			.arg(caller, value, property));
		return false;
	}
	return applyConductorProperties(conductor, properties);
}

/**
	@brief QetScriptApi::applyConductorProperties
	Give @p conductor and every wire at its potential the properties
	@p properties, one undo step. The length is the one exception: only
	@p conductor takes it, the other wires keep their own.
*/
bool QetScriptApi::applyConductorProperties(Conductor *conductor, const ConductorProperties &properties)
{
	//Captured before the pushes below: QPropertyUndoCommand applies on
	//push, so reading the properties afterwards would already give back
	//@a properties.
	const ConductorProperties before = conductor->properties();
	if (properties == before) return true; // already so

	QSet<Conductor *> potential = conductor->relatedPotentialConductors(true);
	potential << conductor;

	m_project->undoStack()->beginMacro(QObject::tr("Edit the conductor properties"));
	for (Conductor *c : std::as_const(potential))
	{
		QVariant old_value, new_value;
		old_value.setValue(c->properties());
			//A length belongs to one drawn line (a hose), not to the
			//potential: the other conductors keep their own
		ConductorProperties c_properties = properties;
		if (c != conductor)
			c_properties.m_length = c->properties().m_length;
		new_value.setValue(c_properties);
		m_project->undoStack()->push(new QPropertyUndoCommand(c, "properties", old_value, new_value));
	}
		//The other side of a function separated terminal element gets
		//only what the separation lets through -- the voltage / protocol
		//and the drawing of the wire, the properties of the node rather
		//than of one side of it. And they only arrive when this call
		//really changed them -- before / after is the edit, not the far
		//wire's own value, which differs from it just as often as not and
		//would then be overwritten by every call, colour included.
	for (Conductor *c : conductor->functionSeparatedConductors(true))
	{
		ConductorProperties separated_properties = c->properties();
		separated_properties.applyNodePropertiesChange(before, properties);
		if (separated_properties == c->properties())
			continue;

		QVariant old_value, new_value;
		old_value.setValue(c->properties());
		new_value.setValue(separated_properties);
		m_project->undoStack()->push(new QPropertyUndoCommand(c, "properties", old_value, new_value));
	}
	m_project->undoStack()->endMacro();
	return true;
}

namespace {
	//The wire properties a .qetz's database holds in its own columns, which
	//nothing on a folio computes from but a wire's number formula
const QStringList &storedConductorPropertyNames()
{
	static const QStringList names {
		QStringLiteral("num"), QStringLiteral("function"), QStringLiteral("bus"),
		QStringLiteral("cable"), QStringLiteral("tension_protocol"),
		QStringLiteral("conductor_color"), QStringLiteral("conductor_section")};
	return names;
}

	//true if @p a and @p b differ only in storedConductorPropertyNames()
bool differOnlyInStored(const ConductorProperties &a, const ConductorProperties &b)
{
	QHash<QString, QString> left, right;
	for (const auto &attribute : a.attributes()) left.insert(attribute.first, attribute.second);
	for (const auto &attribute : b.attributes()) right.insert(attribute.first, attribute.second);
	QSet<QString> names(left.keyBegin(), left.keyEnd());
	for (const QString &name : right.keys()) names.insert(name);
	for (const QString &name : std::as_const(names))
		if (left.value(name) != right.value(name) && !storedConductorPropertyNames().contains(name))
			return false;
	return true;
}

	//Wires given their properties by uuid, built or not (lazy folios):
	//projectDataBase::setPlacedConductorProperties()
class ChangeStoredConductorPropertiesCommand : public QUndoCommand
{
	public:
		ChangeStoredConductorPropertiesCommand(QETProject *project,
											   const QHash<QUuid, std::pair<ConductorProperties, ConductorProperties>> &changes) :
			m_project(project), m_changes(changes)
		{ setText(QObject::tr("Edit the conductor properties")); }
		void undo() override { apply(false); }
		void redo() override { apply(true); }
	private:
		void apply(bool forward) {
			if (!m_project) return;
			for (auto it = m_changes.cbegin() ; it != m_changes.cend() ; ++it)
				m_project->dataBase()->setPlacedConductorProperties(
							it.key(), forward ? it->second : it->first);
		}
		QPointer<QETProject> m_project;
		QHash<QUuid, std::pair<ConductorProperties, ConductorProperties>> m_changes;
};
}

/**
	@brief QetScriptApi::findConductorByUuid
	@return the wire @p conductorUuid of the folio @p folioIndex, the folio
	built, or nullptr (said in the log)
*/
Conductor *QetScriptApi::findConductorByUuid(int folioIndex, const QString &conductorUuid,
											 const QString &caller)
{
	if (!m_project || folioIndex < 0 || folioIndex >= m_project->folios().count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return nullptr;
	}
	const QUuid wanted(conductorUuid);
	for (Conductor *c : built(m_project->folios().at(folioIndex))->conductors())
		if (c->uuid() == wanted) return c;
	log(QStringLiteral("qet.%1: no conductor %2 on folio %3").arg(caller, conductorUuid).arg(folioIndex));
	return nullptr;
}

/**
	@brief QetScriptApi::unbuiltConductorChange
	Change the property @p property of the wire @p wire, on the folio
	@p folioIndex not built (lazy folios), and of every wire at its potential,
	through the project database, as applyConductorProperties() would: when
	they are all on folios not built, none is numbered by a formula, and what
	changes in each is only what the .qetz database holds
	(storedConductorPropertyNames()) -- nothing then is computed from it.
	@return true if done; false for the folio to be built, @p refused set when
	the value itself is not one
*/
bool QetScriptApi::unbuiltConductorChange(int folioIndex, const QUuid &wire, const QString &property,
										  const QString &value, bool *refused)
{
	*refused = false;
	projectDataBase *database = m_project->dataBase();
	Diagram *folio = m_project->folios().at(folioIndex);
	QUuid on;
	if (folio->isLoaded() || !database->rowsFromDocument() || !storedConductorPropertyNames().contains(property)
			|| !database->unbuiltWire(wire, &on) || on != folio->uuid()) {
		return false;
	}
	ConductorProperties properties = database->conductorProperties(wire);
	if (!setConductorPropertyValue(properties, property, value)) {
		*refused = true;
		return false;
	}
	if (!properties.m_formula.isEmpty()) {
		return false;
	}
	const auto potential = database->potentialWires(wire);
	if (!potential) {
		return false;
	}
	QHash<QUuid, std::pair<ConductorProperties, ConductorProperties>> changes;
	for (const QUuid &other : *potential) {
		if (!database->unbuiltWire(other)) return false;
		const ConductorProperties old = database->conductorProperties(other);
		if (!differOnlyInStored(old, properties)) return false;
		if (!(old == properties)) changes.insert(other, {old, properties});
	}
	if (!changes.isEmpty())
		m_project->undoStack()->push(new ChangeStoredConductorPropertiesCommand(m_project, changes));
	return true;
}

QString QetScriptApi::conductorPropertyByUuid(int folioIndex, const QString &conductorUuid,
											  const QString &property) const
{
	if (!m_project || folioIndex < 0 || folioIndex >= m_project->folios().count()) return QString();
	Diagram *folio = m_project->folios().at(folioIndex);
	projectDataBase *database = m_project->dataBase();
	QUuid on;
	if (!folio->isLoaded() && database->rowsFromDocument()
			&& database->unbuiltWire(QUuid(conductorUuid), &on) && on == folio->uuid())
		return conductorPropertyValue(database->conductorProperties(QUuid(conductorUuid)), property);
	auto *self = const_cast<QetScriptApi *>(this);
	Conductor *conductor = self->findConductorByUuid(folioIndex, conductorUuid,
													 QStringLiteral("conductorPropertyByUuid"));
	return conductor ? conductorPropertyValue(conductor->properties(), property) : QString();
}

bool QetScriptApi::setConductorPropertyByUuid(int folioIndex, const QString &conductorUuid,
											  const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setConductorPropertyByUuid");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!conductorPropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, conductorPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	if (folioIndex < 0 || folioIndex >= m_project->folios().count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return false;
	}
		//The folio left unbuilt when the change can go through the project
		//database (stage D5)
	bool refused = false;
	if (unbuiltConductorChange(folioIndex, QUuid(conductorUuid), property, value, &refused))
		return true;
	if (refused) {
		log(QStringLiteral("qet.%1: '%2' is not a valid value for %3").arg(caller, value, property));
		return false;
	}
	Conductor *conductor = findConductorByUuid(folioIndex, conductorUuid, caller);
	if (!conductor) return false;
	ConductorProperties properties = conductor->properties();
	if (!setConductorPropertyValue(properties, property, value)) {
		log(QStringLiteral("qet.%1: '%2' is not a valid value for %3")
			.arg(caller, value, property));
		return false;
	}
	return applyConductorProperties(conductor, properties);
}

/**
	@brief QetScriptApi::conductorSegments
	List the drawn path of the conductor on a terminal, one line per
	segment: "index: (x1,y1)-(x2,y2) horizontal|vertical static|movable".
	static marks a segment anchored to a terminal (moveConductorSegment()
	on it is a no-op, the same as dragging its handle would be -- there is
	no handle on it in the GUI). Points are in scene coordinates, matching
	element_geometry().
*/
QStringList QetScriptApi::conductorSegments(int folioIndex, const QString &elementUuid,
											int terminalIndex) const
{
	// const_cast: findConductor logs, and log() writes to stderr, which is
	// not a const operation on this object. The lookup itself changes
	// nothing.
	auto *self = const_cast<QetScriptApi *>(this);
	Conductor *conductor = self->findConductor(folioIndex, elementUuid, terminalIndex,
											   QStringLiteral("conductorSegments"));
	if (!conductor) return {};

	QStringList result;
	const QList<ConductorSegment *> segs = conductor->segmentsList();
	for (int i = 0; i < segs.count(); ++i) {
		ConductorSegment *seg = segs.at(i);
		const QPointF p1 = conductor->mapToScene(seg->firstPoint());
		const QPointF p2 = conductor->mapToScene(seg->secondPoint());
		result << QStringLiteral("%1: (%2,%3)-(%4,%5) %6 %7")
			.arg(i)
			.arg(p1.x()).arg(p1.y()).arg(p2.x()).arg(p2.y())
			.arg(seg->isHorizontal() ? QStringLiteral("horizontal") : QStringLiteral("vertical"),
				 seg->isStatic() ? QStringLiteral("static") : QStringLiteral("movable"));
	}
	return result;
}

/**
	@brief QetScriptApi::moveConductorSegment
	Move one segment of the conductor on a terminal by (dx, dy) and push
	one undo step for the whole move -- Conductor::moveSegment(), the same
	primitive a manual handle drag applies. A segment only moves
	perpendicular to its own direction, the same as dragging its handle:
	dx moves a vertical segment, dy moves a horizontal one, and the other
	of the pair is ignored (ConductorSegment::moveX()/moveY() each silently
	no-op on the wrong axis) -- check conductorSegments() for which one
	applies before calling this. dx/dy are in scene coordinates; a
	translation-only item (every conductor) makes a scene-space delta equal
	to a local one, so no conversion is needed. A static segment or an
	out-of-range index is refused.
*/
bool QetScriptApi::moveConductorSegment(int folioIndex, const QString &elementUuid,
										int terminalIndex, int segmentIndex,
										double dx, double dy)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.moveConductorSegment: project is read-only"));
		return false;
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex,
										 QStringLiteral("moveConductorSegment"));
	if (!conductor) return false;

	const QList<ConductorSegment *> segs = conductor->segmentsList();
	if (segmentIndex < 0 || segmentIndex >= segs.count()) {
		log(QStringLiteral("qet.moveConductorSegment: terminal %1 of %2 has %3 "
						   "segment(s), no index %4")
			.arg(terminalIndex).arg(elementUuid).arg(segs.count()).arg(segmentIndex));
		return false;
	}
	if (segs.at(segmentIndex)->isStatic()) {
		log(QStringLiteral("qet.moveConductorSegment: segment %1 is anchored to a "
						   "terminal and cannot be moved").arg(segmentIndex));
		return false;
	}

	return conductor->moveSegment(segmentIndex, dx, dy);
}

namespace {
ConductorRouter::Direction routerDirection(Qet::Orientation o)
{
	switch (o) {
		case Qet::North: return ConductorRouter::Direction::North;
		case Qet::East:  return ConductorRouter::Direction::East;
		case Qet::South: return ConductorRouter::Direction::South;
		case Qet::West:  return ConductorRouter::Direction::West;
	}
	return ConductorRouter::Direction::North;
}
} // namespace

/**
	@brief QetScriptApi::applyRoute
	Redraw @p conductor around the symbols on its folio (ConductorRouter),
	as one undo step through Conductor::setPathPoints() -- the same
	ChangeConductorCommand a handle drag pushes, so the path is saved and
	survives a reload. Obstacles are every element's own rectangle, its
	texts left out, except one drawn around either end's own symbol (a
	frame); the other conductors are not obstacles but cost extra to run
	along or cross.
	@return "routed", or "no-route" with the reason logged when there is
	no such path -- the conductor then keeps the path it had. Not a
	failure: the wire exists and joins the right terminals either way.
*/
QString QetScriptApi::applyRoute(Conductor *conductor, const QString &caller)
{
	Diagram *diagram = conductor->diagram();
	if (!diagram) return QString();

	ConductorRouter::Request request;
	request.start = conductor->terminal1->dockConductor();
	request.start_direction = routerDirection(conductor->terminal1->orientation());
	request.end = conductor->terminal2->dockConductor();
	request.end_direction = routerDirection(conductor->terminal2->orientation());
	request.grid = Diagram::xGrid;
	request.bounds = diagram->border_and_titleblock.insideBorderRect();
	for (Element *e : diagram->elements())
		request.obstacles << e->mapRectToScene(e->boundingRect());
	if (Element *e = conductor->terminal1->parentElement())
		request.start_symbol = e->mapRectToScene(e->boundingRect());
	if (Element *e = conductor->terminal2->parentElement())
		request.end_symbol = e->mapRectToScene(e->boundingRect());
	for (Conductor *other : diagram->conductors()) {
		if (other == conductor) continue;
		QVector<QPointF> wire;
		const QList<ConductorSegment *> segs = other->segmentsList();
		for (ConductorSegment *seg : segs) {
			if (wire.isEmpty()) wire << other->mapToScene(seg->firstPoint());
			wire << other->mapToScene(seg->secondPoint());
		}
		request.wires << wire;
	}

	const ConductorRouter::Result route = ConductorRouter::route(request);
	if (route.points.isEmpty()) {
		log(QStringLiteral("qet.%1: %2; the conductor keeps its path")
			.arg(caller, route.error));
		return QStringLiteral("no-route");
	}
	if (!conductor->setPathPoints(route.points)) {
			// ConductorRouter always gives at least the two terminals and an
			// exit point between them, so this is a route that is not a run
			// of horizontal and vertical segments from one terminal to the
			// other -- a bug in the router, not something the folio did.
		log(QStringLiteral("qet.%1: the route found was refused (it must run in "
						   "horizontal and vertical segments from one terminal to "
						   "the other); the conductor keeps its path").arg(caller));
		return QStringLiteral("no-route");
	}
	return QStringLiteral("routed");
}

/**
	@brief QetScriptApi::routeConductor
	Redraw the conductor on a terminal so it goes around the symbols in
	its way instead of through them -- see applyRoute(). Addressed as the
	other conductor calls address one.
	@return "routed", "no-route" (path unchanged, reason logged), or an
	empty string if there is no such conductor or the project is read-only
*/
QString QetScriptApi::routeConductor(int folioIndex, const QString &elementUuid,
									 int terminalIndex)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.routeConductor: project is read-only"));
		return QString();
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex,
										 QStringLiteral("routeConductor"));
	if (!conductor) return QString();
	return applyRoute(conductor, QStringLiteral("routeConductor"));
}

/**
	@brief QetScriptApi::routeConductorBetween
	routeConductor() for the conductor joining two given terminals, which
	names it even where either terminal carries other conductors too --
	the case just after addConductor() onto a terminal already wired.
*/
QString QetScriptApi::routeConductorBetween(int folioIndex,
											const QString &elementUuidA, int terminalIndexA,
											const QString &elementUuidB, int terminalIndexB)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.routeConductorBetween: project is read-only"));
		return QString();
	}
	const QString caller = QStringLiteral("routeConductorBetween");
	Terminal *a = findTerminal(folioIndex, elementUuidA, terminalIndexA, caller);
	Terminal *b = findTerminal(folioIndex, elementUuidB, terminalIndexB, caller);
	if (!a || !b) return QString();
	for (Conductor *c : a->conductors()) {
		if (c->terminal1 == b || c->terminal2 == b)
			return applyRoute(c, caller);
	}
	log(QStringLiteral("qet.%1: no conductor joins those two terminals").arg(caller));
	return QString();
}

/**
	@brief QetScriptApi::setConductorPathBetween
	Give the conductor joining two terminals the path through @p corners
	("x,y;x,y;…", scene coordinates, from terminal A's side), as one
	ChangeConductorCommand through Conductor::setPathPoints() -- the path
	a hand drag would leave, saved and kept on reload. An importer uses it
	to draw a wire where the source drawing had it (EPLAN export: the
	corners of the connection line). A corner within one unit of the
	previous point's x or y is put exactly on it, so that coordinates
	rounded on the way still give horizontal and vertical segments.
	@return "set"; "kept", the conductor keeping its path, when the
	corners do not make a run of horizontal and vertical segments from one
	terminal to the other (a note, not a failure: the wire is there); empty
	when there is no such conductor or a corner is not x,y
*/
QString QetScriptApi::setConductorPathBetween(int folioIndex,
											  const QString &elementUuidA, int terminalIndexA,
											  const QString &elementUuidB, int terminalIndexB,
											  const QString &corners)
{
	if (!m_project) return QString();
	const QString caller = QStringLiteral("setConductorPathBetween");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return QString();
	}
	Terminal *a = findTerminal(folioIndex, elementUuidA, terminalIndexA, caller);
	Terminal *b = findTerminal(folioIndex, elementUuidB, terminalIndexB, caller);
	if (!a || !b) return QString();
	Conductor *conductor = nullptr;
	for (Conductor *c : a->conductors()) {
		if (c->terminal1 == b || c->terminal2 == b) {
			conductor = c;
			break;
		}
	}
	if (!conductor) {
		log(QStringLiteral("qet.%1: no conductor joins those two terminals").arg(caller));
		return QString();
	}
	QList<QPointF> points{a->dockConductor()};
	for (const QString &pair : corners.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
		const QStringList xy = pair.split(QLatin1Char(','));
		bool okx = false, oky = false;
		const qreal x = xy.value(0).toDouble(&okx), y = xy.value(1).toDouble(&oky);
		if (xy.size() != 2 || !okx || !oky || !qIsFinite(x) || !qIsFinite(y)) {
			log(QStringLiteral("qet.%1: '%2' is not a corner x,y").arg(caller, pair));
			return QString();
		}
		points << QPointF(x, y);
	}
	points << b->dockConductor();
		//Snap: each corner onto the previous point's x or y when within
		//one unit; the last corner also onto the far terminal. The far
		//terminal's dock itself never moves: setPathPoints() wants it
		//exactly there.
	for (int i = 1; i < points.size() - 1; ++i) {
		QPointF &p = points[i];
		const QPointF &q = points.at(i - 1);
		if (qAbs(p.x() - q.x()) <= 1.0) p.setX(q.x());
		else if (qAbs(p.y() - q.y()) <= 1.0) p.setY(q.y());
	}
	if (points.size() > 2) {
		QPointF &last = points[points.size() - 2];
		const QPointF end = points.last();
		if (qAbs(last.x() - end.x()) <= 1.0) last.setX(end.x());
		else if (qAbs(last.y() - end.y()) <= 1.0) last.setY(end.y());
	}
		//No zero-length steps
	QList<QPointF> path;
	for (const QPointF &p : std::as_const(points)) {
		if (path.isEmpty() || qAbs(path.last().x() - p.x()) > 0.01
				|| qAbs(path.last().y() - p.y()) > 0.01)
			path << p;
	}
	if (path.size() < 2) path << b->dockConductor();
	if (conductor->terminal1 != a) std::reverse(path.begin(), path.end());
	if (!conductor->setPathPoints(path)) {
		log(QStringLiteral("qet.%1: the corners do not make horizontal and vertical "
						   "segments from one terminal to the other; the conductor "
						   "keeps its path").arg(caller));
		return QStringLiteral("kept");
	}
	return QStringLiteral("set");
}

QString QetScriptApi::elementLinkType(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return QString();
	switch (element->linkType())
	{
		case Element::Simple:         return QStringLiteral("simple");
		case Element::NextReport:     return QStringLiteral("next_report");
		case Element::PreviousReport: return QStringLiteral("previous_report");
		case Element::Master:         return QStringLiteral("master");
		case Element::Slave:          return QStringLiteral("slave");
		case Element::Terminale:      return QStringLiteral("terminal");
		case Element::Junction:       return QStringLiteral("junction");
		default:                      return QStringLiteral("unknown");
	}
}

QStringList QetScriptApi::linkedElements(int folioIndex, const QString &elementUuid) const
{
	QStringList list;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return list;
	const QList<Element *> linked = element->linkedElements();
	for (Element *e : linked) {
		list << e->uuid().toString();
	}
	return list;
}

/**
	@brief QetScriptApi::linkElements
	Link two elements -- a master to a slave, or one report to its
	counterpart. Two folio indices because a master and its slave normally
	sit on different folios; that is the usual case, not the exception.

	Whether a given pair may be linked is not decided here.
	LinkElementCommand::isLinkable() already holds those rules -- that a
	master takes a slave and not another master, that a PLC master pairs
	only with a PLC slave, that a next-report pairs only with a
	previous-report, and that the target is free -- and asking it rather
	than re-deriving them is what keeps a script from producing a link the
	GUI would refuse to make.
*/
bool QetScriptApi::linkElements(int folioIndexA, const QString &elementUuidA,
								int folioIndexB, const QString &elementUuidB,
								int groupIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.linkElements: project is read-only"));
		return false;
	}
	Element *a = findElement(folioIndexA, elementUuidA);
	Element *b = findElement(folioIndexB, elementUuidB);
	if (!a || !b) {
		log(QStringLiteral("qet.linkElements: %1 does not resolve to an element")
			.arg(a ? elementUuidB : elementUuidA));
		return false;
	}
	if (a == b) {
		log(QStringLiteral("qet.linkElements: an element cannot be linked to itself"));
		return false;
	}
	if (!LinkElementCommand::isLinkable(a, b)) {
		log(QStringLiteral("qet.linkElements: %1 (%2) cannot be linked to %3 (%4) -- "
						   "check the two link types, and that the target is still free")
			.arg(elementUuidA, elementLinkType(folioIndexA, elementUuidA),
				 elementUuidB, elementLinkType(folioIndexB, elementUuidB)));
		return false;
	}
	// Linking two report elements (next_report/previous_report) that each
	// already carry a conductor with differing properties (colour, line
	// style, text, function or tension protocol) makes
	// LinkElementCommand::redo() open PotentialSelectorDialog -- a plain
	// QDialog::exec(), not routed through QET::QetMessageBox, so headless
	// --run has nobody to answer it and hangs until killed. Measured:
	// confirmed hanging with the fix below NOT in place, confirmed clean
	// (no hang, false returned) with it in place. Same reasoning and the
	// same choice addConductor() already makes about ConductorCreator's
	// own ambiguous-potential dialog. Only reports ask (the same condition
	// LinkElementCommand::redo() checks): a coil and its contact, or a
	// terminal and its bridge, never do, whatever their conductors carry,
	// and refusing them here left an importer unable to link a master to
	// a slave whose wires differ in colour or section.
	if ((a->linkType() & Element::AllReport)
		&& LinkElementCommand::reportLinkNeedsPotentialChoice(a, b)) {
		log(QStringLiteral("qet.linkElements: %1 and %2 already carry conductors whose "
						   "colour, style, text, function or tension protocol disagree -- "
						   "linking them would open a dialog asking which to keep, and "
						   "nobody is there to answer it under --run. Use "
						   "qet.checkContinuity() to see the mismatch, resolve it with "
						   "setConductorProperty() on one side, then link")
			.arg(elementUuidA, elementUuidB));
		return false;
	}
	auto isPlcMaster = [](Element *e) {
		return e->elementData().m_type == ElementData::Master
			&& e->elementData().m_master_type == ElementData::PLC;
	};
	if (groupIndex >= 0 && !isPlcMaster(a) && !isPlcMaster(b)) {
		log(QStringLiteral("qet.linkElements: groupIndex only applies to a PLC "
						   "master/slave pair -- neither %1 nor %2 is a PLC master")
			.arg(elementUuidA, elementUuidB));
		return false;
	}

	// LinkElementCommand only reads m_group_index when the command's OWN
	// element is the Slave -- when it is the Master it looks in a
	// per-slave m_group_indices map this call never populates, and
	// setGroupIndex() is silently a no-op. Build the command from the
	// slave's side instead, exactly as PlcLinkWidget does (m_element is
	// always the slave being edited there).
	//
	// Fork: the same for every master/slave pair, not only a PLC one. Built
	// from the master's side, setLink() gives the master this one slave in
	// place of the ones it had: linking a coil to its second contact undid
	// the link to the first.
	Element *slave = (b->linkType() & Element::Slave) ? b : a;
	Element *master = (slave == a) ? b : a;

	auto *cmd = new LinkElementCommand(slave);
		//A star keeps the reports it has and takes the new one too
	if (slave->isReportStar())
		cmd->setLink(slave->linkedElements() << master);
	else
		cmd->setLink(master);
	if (groupIndex >= 0)
		cmd->setGroupIndex(groupIndex);
	m_project->undoStack()->push(cmd);
	return a->linkedElements().contains(b);
}

/**
	@brief QetScriptApi::elementLinkGroupIndex
	The PLC IO row a linked slave is attached to -- the index passed as
	linkElements()'s groupIndex when the link was made, or -1 if the pair
	is not linked or the link carries no group index (an ordinary
	master/slave or report pair, not a PLC one).
*/
int QetScriptApi::elementLinkGroupIndex(int folioIndex, const QString &elementUuid,
										int otherFolioIndex, const QString &otherElementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	Element *other = findElement(otherFolioIndex, otherElementUuid);
	if (!element || !other) return -1;
	return element->groupIndexForElement(other);
}

bool QetScriptApi::unlinkElement(int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.unlinkElement: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	if (element->linkedElements().isEmpty()) return true; // nothing to undo

	auto *cmd = new LinkElementCommand(element);
	cmd->unlinkAll();
	m_project->undoStack()->push(cmd);
	return element->linkedElements().isEmpty();
}

/**
	@brief QetScriptApi::addPairRepresentation
	Show the contact once more on folio @p targetFolioIndex at (@p x, @p y)
	as a pair cross-reference (@sa PairRepresentation): a drawing only, it
	follows the contact's label and terminals, the master's contact mirror
	leaves it out, and the two point at each other. One undo step.
	@return the uuid of the representation, empty on error (logged)
*/
QString QetScriptApi::addPairRepresentation(int folioIndex, const QString &contactUuid,
											int targetFolioIndex, double x, double y)
{
	if (!m_project) return QString();
	Element *real = findElement(folioIndex, contactUuid);
	const QList<Diagram *> diagrams = m_project->folios();
	if (!real || targetFolioIndex < 0 || targetFolioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.addPairRepresentation: no contact %1 on folio %2, or no folio %3")
			.arg(contactUuid).arg(folioIndex).arg(targetFolioIndex));
		return QString();
	}
	QString problem;
	Element *rep = PairRepresentation::create(real, built(diagrams.at(targetFolioIndex)),
											  QPointF(x, y), &problem);
	if (!rep) {
		log(QStringLiteral("qet.addPairRepresentation: %1").arg(problem));
		return QString();
	}
	return rep->uuid().toString();
}

QString QetScriptApi::pairRepresentationOf(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	return element && element->isPairRepresentation() ? element->pairOf().toString() : QString();
}

/**
	@brief QetScriptApi::isReportStar
	Whether the folio report is a star (@sa Element::isReportStar()).
*/
bool QetScriptApi::isReportStar(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	return element && (element->linkType() & Element::AllReport) && element->isReportStar();
}

/**
	@brief QetScriptApi::setReportStar
	Make the folio report a star, which also links it to every free report
	of the other kind with its name on another folio, or (star false) a
	report with one partner again, which keeps the first. One undo step.
	@return the number of reports the report is linked to afterwards, -1
	when it is not a folio report
*/
int QetScriptApi::setReportStar(int folioIndex, const QString &elementUuid, bool star)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setReportStar: project is read-only"));
		return -1;
	}
	auto *report = dynamic_cast<ReportElement *>(findElement(folioIndex, elementUuid));
	if (!report) {
		log(QStringLiteral("qet.setReportStar: %1 is not a folio report").arg(elementUuid));
		return -1;
	}
	if (QUndoCommand *cmd = ReportStar::command(report, star))
		m_project->undoStack()->push(cmd);
	return report->linkedElements().size();
}

namespace {
bool isPlcMaster(Element *element)
{
	return element
		&& element->elementData().m_type == ElementData::Master
		&& element->elementData().m_master_type == ElementData::PLC;
}
}

/**
	@brief QetScriptApi::plcIOs
	List a PLC master's IO table, one line per row: "index: type address
	'functionText' 'comment' -> crossRef". crossRef is empty until a slave
	is linked onto that row (linkElements()'s groupIndex).
*/
QStringList QetScriptApi::plcIOs(int folioIndex, const QString &elementUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) return {};

	QStringList result;
	const auto ios = element->elementData().plcMasterData().ios;
	for (int i = 0; i < ios.count(); ++i) {
		const auto &io = ios.at(i);
		result << QStringLiteral("%1: %2 %3 '%4' '%5' -> %6")
			.arg(i)
			.arg(ElementData::plcIOTypeToString(io.type), io.address,
				 io.functionText, io.comment, io.crossRef);
	}
	return result;
}

/**
	@brief QetScriptApi::addPlcIO
	Append a row to a PLC master's IO table. type is one of
	entree_digitale, sortie_digitale, entree_analogique, sortie_analogique,
	entree_universelle, sortie_universelle. Returns the new row's index, or
	-1 if elementUuid is not a PLC master.

	This edits ElementData directly through setElementData(), the same as
	MasterPropertiesWidget's own PLC IO table -- which, like it, is NOT
	undoable: MasterPropertiesWidget::associatedUndo() deliberately returns
	nullptr for PLC masters (their linking is managed through the IO table,
	not the link-tree widget it would otherwise build an unlink-all command
	from), so qet.undo() cannot revert an addPlcIO/setPlcIO/removePlcIO call
	any more than the GUI's own PLC IO editor can.
*/
int QetScriptApi::addPlcIO(int folioIndex, const QString &elementUuid, const QString &type,
						   const QString &address, const QString &functionText,
						   const QString &comment)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPlcIO: project is read-only"));
		return -1;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) {
		log(QStringLiteral("qet.addPlcIO: %1 is not a PLC master").arg(elementUuid));
		return -1;
	}

	ElementData ed = element->elementData();
	ElementData::PlcMasterData plc_data = ed.plcMasterData();
	ElementData::PlcIO io;
	io.type = ElementData::plcIOTypeFromString(type);
	io.address = address;
	io.functionText = functionText;
	io.comment = comment;
	plc_data.ios.append(io);
	ed.setPlcMasterData(plc_data);
	element->setElementData(ed);
	if (element->scene()) element->update();

	return plc_data.ios.count() - 1;
}

/**
	@brief QetScriptApi::setPlcIO
	Change one field of a PLC master IO row: type, address, function
	(functionText) or comment. See addPlcIO() for the undo caveat this
	shares.
*/
bool QetScriptApi::setPlcIO(int folioIndex, const QString &elementUuid, int ioIndex,
							const QString &property, const QString &value)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setPlcIO: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) {
		log(QStringLiteral("qet.setPlcIO: %1 is not a PLC master").arg(elementUuid));
		return false;
	}

	ElementData ed = element->elementData();
	ElementData::PlcMasterData plc_data = ed.plcMasterData();
	if (ioIndex < 0 || ioIndex >= plc_data.ios.count()) {
		log(QStringLiteral("qet.setPlcIO: %1 has %2 IO row(s), no index %3")
			.arg(elementUuid).arg(plc_data.ios.count()).arg(ioIndex));
		return false;
	}

	ElementData::PlcIO &io = plc_data.ios[ioIndex];
	if (property == QLatin1String("type")) {
		io.type = ElementData::plcIOTypeFromString(value);
	} else if (property == QLatin1String("address")) {
		io.address = value;
	} else if (property == QLatin1String("function")) {
		io.functionText = value;
	} else if (property == QLatin1String("comment")) {
		io.comment = value;
	} else {
		log(QStringLiteral("qet.setPlcIO: unknown property '%1'; expected type, "
						   "address, function or comment").arg(property));
		return false;
	}

	ed.setPlcMasterData(plc_data);
	element->setElementData(ed);
	if (element->scene()) element->update();
	return true;
}

/**
	@brief QetScriptApi::removePlcIO
	Remove one row from a PLC master's IO table. See addPlcIO() for the
	undo caveat this shares. Indexes shift afterwards.
*/
bool QetScriptApi::removePlcIO(int folioIndex, const QString &elementUuid, int ioIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removePlcIO: project is read-only"));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!isPlcMaster(element)) {
		log(QStringLiteral("qet.removePlcIO: %1 is not a PLC master").arg(elementUuid));
		return false;
	}

	ElementData ed = element->elementData();
	ElementData::PlcMasterData plc_data = ed.plcMasterData();
	if (ioIndex < 0 || ioIndex >= plc_data.ios.count()) {
		log(QStringLiteral("qet.removePlcIO: %1 has %2 IO row(s), no index %3")
			.arg(elementUuid).arg(plc_data.ios.count()).arg(ioIndex));
		return false;
	}

	plc_data.ios.removeAt(ioIndex);
	ed.setPlcMasterData(plc_data);
	element->setElementData(ed);
	if (element->scene()) element->update();
	return true;
}

namespace {

/**
	Reading order for items that have no identity but their position:
	top to bottom, then left to right.

	On sceneBoundingRect(), not pos(): a QetShapeItem keeps its geometry in
	its line/rect/polygon, and its pos() stays at the origin, so three
	shapes drawn in different places all sort as (0, 0) and the ordering
	collapses -- which is exactly what the first version of this did, and
	it made every shape index refer to whichever one the set happened to
	yield first. The scene bounding rect reflects where the item actually
	is for both kinds.
*/
template <typename T>
QList<T *> sortedByPosition(const QList<T *> &items_in)
{
	QList<T *> list = items_in;
	std::sort(list.begin(), list.end(), [](T *a, T *b) {
		const QPointF pa = a->sceneBoundingRect().topLeft();
		const QPointF pb = b->sceneBoundingRect().topLeft();
		if (pa.y() != pb.y()) return pa.y() < pb.y();
		if (pa.x() != pb.x()) return pa.x() < pb.x();
		// Two items genuinely at the same point still need a total order,
		// or std::sort's result depends on the set's iteration order.
		return a < b;
	});
	return list;
}

template <typename T>
QList<T *> sortedByPosition(const QSet<T *> &items)
{
	// Qt 6 makes QVector an alias of QList, so this one overload also
	// serves m_tables (a QVector<QetGraphicsTableItem *>) without a
	// separate one -- adding one was a redefinition error, not a second
	// overload, on this Qt version.
	return sortedByPosition(QList<T *>(items.cbegin(), items.cend()));
}

} // namespace

QList<IndependentTextItem *> QetScriptApi::sortedTexts(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_text_fields);
}

QList<QetShapeItem *> QetScriptApi::sortedShapes(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_shapes);
}

IndependentTextItem *QetScriptApi::findText(int folioIndex, int textIndex, const QString &caller)
{
	const QList<IndependentTextItem *> list = sortedTexts(folioIndex);
	if (textIndex < 0 || textIndex >= list.count()) {
		log(QStringLiteral("qet.%1: folio %2 has %3 independent text(s), no index %4")
			.arg(caller).arg(folioIndex).arg(list.count()).arg(textIndex));
		return nullptr;
	}
	return list.at(textIndex);
}

QStringList QetScriptApi::texts(int folioIndex) const
{
	QStringList out;
	const QList<IndependentTextItem *> list = sortedTexts(folioIndex);
	for (int i = 0 ; i < list.count() ; ++i)
	{
		IndependentTextItem *t = list.at(i);
		const QPointF at = t->sceneBoundingRect().topLeft();
		out << QStringLiteral("%1: '%2' at (%3, %4) %5")
				.arg(i)
				.arg(t->toPlainText())
				.arg(at.x())
				.arg(at.y())
				.arg(t->uuid().toString());
	}
	return out;
}

/**
	@brief QetScriptApi::addText
	Place a free-standing text, as the "add text" tool does.
	@return its index in texts(), or -1
*/
int QetScriptApi::addText(int folioIndex, const QString &text, double x, double y)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addText: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	Diagram *diagram = built(diagrams.at(folioIndex));

	auto *item = new IndependentTextItem();
	item->setPlainText(text);
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return sortedTexts(folioIndex).indexOf(item);
}

QString QetScriptApi::textContent(int folioIndex, int textIndex) const
{
	auto *self = const_cast<QetScriptApi *>(this);
	IndependentTextItem *item = self->findText(folioIndex, textIndex, QStringLiteral("textContent"));
	if (!item) return QString();
	return item->toPlainText();
}

bool QetScriptApi::setTextContent(int folioIndex, int textIndex, const QString &text)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTextContent: project is read-only"));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("setTextContent"));
	if (!item) return false;
	if (item->toPlainText() == text) return true;

	auto *cmd = new QPropertyUndoCommand(item, "plainText",
										 QVariant(item->toPlainText()), QVariant(text));
	cmd->setText(QObject::tr("Edit a text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::setTextColor(int folioIndex, int textIndex, const QString &color)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTextColor: project is read-only"));
		return false;
	}
	const QColor new_color(color);
	if (!new_color.isValid()) {
		log(QStringLiteral("qet.setTextColor: '%1' is not a valid colour").arg(color));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("setTextColor"));
	if (!item) return false;
	if (item->color() == new_color) return true;

	auto *cmd = new QPropertyUndoCommand(item, "color",
										 QVariant(item->color()), QVariant(new_color));
	cmd->setText(QObject::tr("Change the color of a text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::setTextRotation(int folioIndex, int textIndex, double angle)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTextRotation: project is read-only"));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("setTextRotation"));
	if (!item) return false;

	auto *cmd = new QPropertyUndoCommand(item, "rotation",
										 QVariant(item->rotation()),
										 QVariant(item->rotation() + angle));
	cmd->setText(QObject::tr("Rotate a text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::deleteText(int folioIndex, int textIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteText: project is read-only"));
		return false;
	}
	IndependentTextItem *item = findText(folioIndex, textIndex, QStringLiteral("deleteText"));
	if (!item) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_text_fields << item;
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

QStringList QetScriptApi::shapes(int folioIndex) const
{
	QStringList out;
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	for (int i = 0 ; i < list.count() ; ++i)
	{
		QetShapeItem *shape = list.at(i);
		const QRectF r = shape->sceneBoundingRect();
		out << QStringLiteral("%1: %2 (%3, %4) to (%5, %6) %7")
				.arg(i)
				.arg(shape->name())
				.arg(r.left()).arg(r.top()).arg(r.right()).arg(r.bottom())
				.arg(shape->uuid().toString());
	}
	return out;
}

/**
	@brief QetScriptApi::addShape
	Draw a line, rectangle, ellipse or polygon, as the shape tools do.
	Path is deliberately absent: it is built by successive clicks and has
	no two-point form to give here.
	@return the shape's index in shapes(), or -1
*/
int QetScriptApi::addShape(int folioIndex, const QString &type,
						   double x1, double y1, double x2, double y2)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addShape: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;

	QetShapeItem::ShapeType shape_type;
	const QString t = type.toLower();
	if (t == QLatin1String("line"))           shape_type = QetShapeItem::Line;
	else if (t == QLatin1String("rectangle")) shape_type = QetShapeItem::Rectangle;
	else if (t == QLatin1String("ellipse"))   shape_type = QetShapeItem::Ellipse;
	else if (t == QLatin1String("polygon"))   shape_type = QetShapeItem::Polygon;
	else {
		log(QStringLiteral("qet.addShape: unknown shape '%1'; expected line, "
						   "rectangle, ellipse or polygon").arg(type));
		return -1;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *shape = new QetShapeItem(QPointF(x1, y1), QPointF(x2, y2), shape_type);
	diagram->undoStack().push(new AddGraphicsObjectCommand(shape, diagram, QPointF(0, 0)));
	return sortedShapes(folioIndex).indexOf(shape);
}

/**
	@brief QetScriptApi::addCable
	Draw a cable across conductors, as the cable tool does: the line from
	(x1, y1) to (x2, y2) on the folio becomes the cable's trunk, every
	conductor it crosses gets the next core, in order along the line, and
	with it the colour @p coreColors lists at that place. The cable is a
	new one, named @p designation (the next free name when empty), of
	type @p type, as long as @p length says. One undo step, through the
	same AddCableCommand the tool pushes.
	A conductor another cable already holds is not taken away from it:
	the call is refused instead, since a script cannot be asked, as the
	tool's dialog asks, whether to move it.
	@return the cable's uuid, or an empty string
*/
QString QetScriptApi::addCable(int folioIndex, const QString &designation,
							   const QString &type, const QStringList &coreColors,
							   const QString &length,
							   double x1, double y1, double x2, double y2)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addCable: project is read-only"));
		return QString();
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	Diagram *diagram = built(diagrams.at(folioIndex));

	const QLineF line(QPointF(x1, y1), QPointF(x2, y2));
	const QList<CableCrossing> crossings = CableManager::crossedConductors(diagram, line);
	if (crossings.isEmpty()) {
		log(QStringLiteral("qet.addCable: the line crosses no conductor"));
		return QString();
	}
	for (const CableCrossing &crossing : crossings) {
		if (crossing.conductor && !crossing.conductor->properties().m_cable_uuid.isNull()) {
			log(QStringLiteral("qet.addCable: a crossed conductor already belongs to a cable"));
			return QString();
		}
	}

	Cable *cable = m_project->newCable();
	cable->setType(type);
	cable->setCoreCount(qMax(int(coreColors.size()), int(crossings.size())));
	cable->setCoreColors(coreColors);
	cable->setLength(length);
	if (designation.trimmed().isEmpty()) {
		cable->setDesignation(CableManager::nextDesignation(m_project, diagram));
	} else {
		cable->setDesignation(designation.trimmed());
		cable->setDesignationByHand(true);
	}

	CablePartData part;
	part.uuid = QUuid::createUuid();
	part.diagram = diagram->uuid();
	part.p1 = line.p1();
	part.p2 = line.p2();
	cable->addPart(part);

	int core_number = 0;
	for (const CableCrossing &crossing : crossings)
	{
		Conductor *conductor = crossing.conductor;
		if (!conductor) continue;
		CableManager::claimConductor(m_project, conductor, cable);
			//A cable binds a conductor by its identity (@see
			//CableCreateDialog::assignCrossings)
		conductor->setUuid(conductor->uuid());
		CableCore core;
		core.core = core_number++;
		core.part = part.uuid;
		core.conductor = conductor->uuid();
		core.position = crossing.position;
		cable->setCore(core);
	}

	auto *item = new CablePart(part);
	item->setCable(cable);
	diagram->addItem(item);
	m_project->undoStack()->push(new AddCableCommand(cable, item, diagram, true));
	return cable->uuid().toString();
}

/**
	@brief QetScriptApi::addTerminals
	Draw a terminal strip across conductors, as the "draw terminal strip"
	tool does: every conductor the line from (x1, y1) to (x2, y2) crosses
	gets a terminal at the crossing, the wire runs through it, and the
	terminal is labelled "<strip>:<n>", counted from @p firstNumber in the
	direction the line runs. Wires which look like PE (potential, number
	or colour) get @p peArticle instead of @p article. An empty @p strip
	takes the next free name, a @p firstNumber below 1 the number after
	the strip's highest, an empty @p elementPath the plain terminal
	symbol. The terminals are filed into the strip straight away. One
	undo step.
	@return how many terminals were placed, -1 when nothing was
*/
int QetScriptApi::addTerminals(int folioIndex, const QString &strip, int firstNumber,
							   const QString &elementPath, const QString &article,
							   const QString &peArticle,
							   double x1, double y1, double x2, double y2)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addTerminals: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	Diagram *diagram = built(diagrams.at(folioIndex));

	const QLineF line(QPointF(x1, y1), QPointF(x2, y2));
	QList<DrawnTerminals::Row> rows = DrawnTerminals::rowsFor(diagram, line);
	if (rows.isEmpty()) {
		log(QStringLiteral("qet.addTerminals: the line crosses no conductor"));
		return -1;
	}

	DrawnTerminals::Settings settings;
	settings.strip = strip.trimmed().isEmpty() ? DrawnTerminals::nextFreeStrip(m_project)
											   : strip.trimmed();
	settings.element_path = elementPath.trimmed();
	settings.article = article.trimmed();
	settings.pe_article = peArticle.trimmed();
	for (auto &row : rows) {
		row.strip = settings.strip;
		row.article = DrawnTerminals::defaultArticle(row, settings);
	}
	QHash<QString, int> first;
	if (firstNumber >= 1) {
		first.insert(settings.strip, firstNumber);
	}
	DrawnTerminals::numberRows(m_project, rows, first);

	const auto result = DrawnTerminals::place(diagram, line, rows, settings);
	for (const auto &problem : result.problems) {
		log(QStringLiteral("qet.addTerminals: ") + problem);
	}
	return result.placed > 0 ? result.placed : -1;
}

/**
	@brief QetScriptApi::cables
	@return one line per cable of the project: designation, type, cores
	used of cores, length and uuid
*/
QStringList QetScriptApi::cables() const
{
	QStringList out;
	if (!m_project) return out;
	for (Cable *cable : m_project->cables()) {
		out << QStringLiteral("%1: %2, %3/%4 cores, %5 %6")
				.arg(cable->designation(), cable->type())
				.arg(cable->usedCoreCount()).arg(cable->coreCount())
				.arg(cable->length(), cable->uuid().toString());
	}
	return out;
}

namespace {
const QStringList &shapePropertyNames()
{
	static const QStringList n{QStringLiteral("color"), QStringLiteral("fill"),
		QStringLiteral("width"), QStringLiteral("line-style"), QStringLiteral("rotation")};
	return n;
}
} // namespace

QString QetScriptApi::shapeProperty(int folioIndex, int shapeIndex, const QString &property) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return QString();
	QetShapeItem *shape = list.at(shapeIndex);
	if (property == QLatin1String("color"))  return shape->pen().color().name();
	if (property == QLatin1String("width"))  return QString::number(shape->pen().widthF());
	if (property == QLatin1String("fill"))
		return shape->brush().style() == Qt::NoBrush ? QStringLiteral("none") : shape->brush().color().name();
	if (property == QLatin1String("rotation")) return QString::number(shape->rotation());
	if (property == QLatin1String("line-style")) {
		switch (shape->pen().style()) {
			case Qt::DashLine:    return QStringLiteral("dashed");
			case Qt::DotLine:     return QStringLiteral("dotted");
			case Qt::DashDotLine: return QStringLiteral("dashdot");
			default:              return QStringLiteral("solid");
		}
	}
	return QString();
}

/**
	@brief QetScriptApi::setShapeProperty
	Change one aspect of a shape's look through QPropertyUndoCommand on the
	"pen", "brush" or "rotation" property, the properties the shape's own
	style editor publishes. Values are validated and refused rather than
	stored: a colour that does not parse, a non-positive width, a line
	style outside solid/dashed/dotted/dashdot.
*/
bool QetScriptApi::setShapeProperty(int folioIndex, int shapeIndex,
									const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setShapeProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!shapePropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, shapePropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.%1: folio %2 has %3 shape(s), no index %4")
			.arg(caller).arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);

	QString what;
	QVariant old_value, new_value;
	const char *qt_property = nullptr;
	if (property == QLatin1String("color") || property == QLatin1String("width")
		|| property == QLatin1String("line-style"))
	{
		QPen pen = shape->pen();
		if (property == QLatin1String("color")) {
			const QColor c(value);
			if (!c.isValid()) { log(QStringLiteral("qet.%1: '%2' is not a valid colour").arg(caller, value)); return false; }
			pen.setColor(c);
		} else if (property == QLatin1String("width")) {
			bool ok = false;
			const double w = value.toDouble(&ok);
			if (!ok || w <= 0) { log(QStringLiteral("qet.%1: '%2' is not a positive width").arg(caller, value)); return false; }
			pen.setWidthF(w);
		} else {
			if (value == QLatin1String("solid"))        pen.setStyle(Qt::SolidLine);
			else if (value == QLatin1String("dashed"))  pen.setStyle(Qt::DashLine);
			else if (value == QLatin1String("dotted"))  pen.setStyle(Qt::DotLine);
			else if (value == QLatin1String("dashdot")) pen.setStyle(Qt::DashDotLine);
			else { log(QStringLiteral("qet.%1: unknown line-style '%2'").arg(caller, value)); return false; }
		}
		if (pen == shape->pen()) return true;
		old_value = shape->pen(); new_value = pen; qt_property = "pen"; what = QObject::tr("Edit line of a form");
	}
	else if (property == QLatin1String("fill"))
	{
		QBrush brush = shape->brush();
		if (value == QLatin1String("none")) brush.setStyle(Qt::NoBrush);
		else {
			const QColor c(value);
			if (!c.isValid()) { log(QStringLiteral("qet.%1: '%2' is not a valid colour").arg(caller, value)); return false; }
			brush.setStyle(Qt::SolidPattern); brush.setColor(c);
		}
		if (brush == shape->brush()) return true;
		old_value = shape->brush(); new_value = brush; qt_property = "brush"; what = QObject::tr("Edit filling a form");
	}
	else
	{
		bool ok = false;
		const double angle = value.toDouble(&ok);
		if (!ok) { log(QStringLiteral("qet.%1: '%2' is not an angle").arg(caller, value)); return false; }
		if (angle == shape->rotation()) return true;
		old_value = shape->rotation(); new_value = angle; qt_property = "rotation"; what = QObject::tr("Rotate a shape");
	}

	auto *cmd = new QPropertyUndoCommand(shape, qt_property, old_value, new_value);
	cmd->setText(what);
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::deleteShape(int folioIndex, int shapeIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteShape: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.deleteShape: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_shapes << list.at(shapeIndex);
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

namespace {

bool variantToPointF(const QVariant &v, QPointF &out)
{
	const QVariantMap m = v.toMap();
	if (!m.contains(QStringLiteral("x")) || !m.contains(QStringLiteral("y"))) return false;
	bool okx = false, oky = false;
	const double x = m.value(QStringLiteral("x")).toDouble(&okx);
	const double y = m.value(QStringLiteral("y")).toDouble(&oky);
	if (!okx || !oky) return false;
	out = QPointF(x, y);
	return true;
}

QPolygonF variantToPolygon(const QVariantList &points, bool *ok)
{
	QPolygonF poly;
	for (const QVariant &v : points) {
		QPointF p;
		if (!variantToPointF(v, p)) { *ok = false; return {}; }
		poly << p;
	}
	*ok = true;
	return poly;
}

QVariantMap pointFToVariant(const QPointF &p)
{
	QVariantMap m;
	m.insert(QStringLiteral("x"), p.x());
	m.insert(QStringLiteral("y"), p.y());
	return m;
}

QetShapeItem::NodeKind nodeKindFromString(const QString &s)
{
	if (s == QLatin1String("smooth")) return QetShapeItem::NodeKind::Smooth;
	if (s == QLatin1String("symmetric")) return QetShapeItem::NodeKind::Symmetric;
	return QetShapeItem::NodeKind::Corner;
}

QString nodeKindToString(QetShapeItem::NodeKind k)
{
	switch (k) {
		case QetShapeItem::NodeKind::Smooth:    return QStringLiteral("smooth");
		case QetShapeItem::NodeKind::Symmetric: return QStringLiteral("symmetric");
		default:                                return QStringLiteral("corner");
	}
}

// Node format: {x, y, kind: "corner"|"smooth"|"symmetric", inHandle:
// {x,y}, outHandle: {x,y}} -- inHandle/outHandle are omitted (not merely
// null) when a node has none, matching PathNode's std::optional.
bool variantToPathNode(const QVariant &v, QetShapeItem::PathNode &out)
{
	const QVariantMap m = v.toMap();
	QPointF anchor;
	if (!variantToPointF(v, anchor)) return false;
	out.anchor = anchor;
	out.kind = nodeKindFromString(m.value(QStringLiteral("kind")).toString());
	if (m.contains(QStringLiteral("inHandle"))) {
		QPointF h;
		if (!variantToPointF(m.value(QStringLiteral("inHandle")), h)) return false;
		out.inHandle = h;
	}
	if (m.contains(QStringLiteral("outHandle"))) {
		QPointF h;
		if (!variantToPointF(m.value(QStringLiteral("outHandle")), h)) return false;
		out.outHandle = h;
	}
	return true;
}

QVariantMap pathNodeToVariant(const QetShapeItem::PathNode &n)
{
	QVariantMap m = pointFToVariant(n.anchor);
	m.insert(QStringLiteral("kind"), nodeKindToString(n.kind));
	if (n.inHandle) m.insert(QStringLiteral("inHandle"), pointFToVariant(*n.inHandle));
	if (n.outHandle) m.insert(QStringLiteral("outHandle"), pointFToVariant(*n.outHandle));
	return m;
}

} // namespace

/**
	@brief QetScriptApi::addPolygon
	Place a Polygon shape with as many points as given -- addShape()'s
	"polygon" only ever produces the degenerate two-point form, since it
	shares addShape()'s p1/p2 constructor and nothing else. Points are in
	scene coordinates, as [{x,y}, ...]. Returns the new shape's index, or
	-1 (at least 2 points are required).
*/
int QetScriptApi::addPolygon(int folioIndex, const QVariantList &points, bool closed)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPolygon: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	if (points.count() < 2) {
		log(QStringLiteral("qet.addPolygon: at least 2 points are required, got %1")
			.arg(points.count()));
		return -1;
	}
	bool ok = false;
	const QPolygonF poly = variantToPolygon(points, &ok);
	if (!ok) {
		log(QStringLiteral("qet.addPolygon: every point must be an {x, y} object"));
		return -1;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *shape = new QetShapeItem(poly.first(), poly.last(), QetShapeItem::Polygon);
	shape->setPolygon(poly);
	shape->setClosed(closed);
	diagram->undoStack().push(new AddGraphicsObjectCommand(shape, diagram, QPointF(0, 0)));
	return sortedShapes(folioIndex).indexOf(shape);
}

/**
	@brief QetScriptApi::shapePolygon
	A Polygon shape's own points, in scene coordinates, as [{x,y}, ...].
	Empty for any other shape type or an out-of-range index.
*/
QVariantList QetScriptApi::shapePolygon(int folioIndex, int shapeIndex) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return {};
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Polygon) return {};
	QVariantList result;
	for (const QPointF &p : shape->polygon())
		result << pointFToVariant(shape->mapToScene(p));
	return result;
}

/**
	@brief QetScriptApi::setShapePolygon
	Replace a Polygon shape's points through QPropertyUndoCommand on its
	"polygon" Q_PROPERTY, the same as dragging one of its point handles.
*/
bool QetScriptApi::setShapePolygon(int folioIndex, int shapeIndex, const QVariantList &points)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setShapePolygon: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapePolygon: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Polygon) {
		log(QStringLiteral("qet.setShapePolygon: shape %1 is not a polygon").arg(shapeIndex));
		return false;
	}
	if (points.count() < 2) {
		log(QStringLiteral("qet.setShapePolygon: at least 2 points are required, got %1")
			.arg(points.count()));
		return false;
	}
	bool ok = false;
	const QPolygonF poly = variantToPolygon(points, &ok);
	if (!ok) {
		log(QStringLiteral("qet.setShapePolygon: every point must be an {x, y} object"));
		return false;
	}

	const QVariant old_value = QVariant::fromValue(shape->polygon());
	const QVariant new_value = QVariant::fromValue(poly);
	if (shape->polygon() == poly) return true;
	auto *cmd = new QPropertyUndoCommand(shape, "polygon", old_value, new_value);
	cmd->setText(QObject::tr("Change the shape of %1").arg(shape->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::addPath
	Place a Path shape -- a Polygon's points plus, per node, a kind
	(corner/smooth/symmetric) and optional bezier in/out handles, the same
	model the pen tool and node-edit mode build. See variantToPathNode()
	for the node format. Returns the new shape's index, or -1 (at least 2
	nodes are required).
*/
int QetScriptApi::addPath(int folioIndex, const QVariantList &nodes, bool closed)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPath: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	if (nodes.count() < 2) {
		log(QStringLiteral("qet.addPath: at least 2 nodes are required, got %1").arg(nodes.count()));
		return -1;
	}
	QVector<QetShapeItem::PathNode> path_nodes;
	for (const QVariant &v : nodes) {
		QetShapeItem::PathNode node;
		if (!variantToPathNode(v, node)) {
			log(QStringLiteral("qet.addPath: every node must be an {x, y} object, "
							   "optionally with kind/inHandle/outHandle"));
			return -1;
		}
		path_nodes << node;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *shape = new QetShapeItem(path_nodes.first().anchor, path_nodes.last().anchor,
								   QetShapeItem::Path);
	shape->setPathNodes(path_nodes);
	shape->setClosed(closed);
	diagram->undoStack().push(new AddGraphicsObjectCommand(shape, diagram, QPointF(0, 0)));
	return sortedShapes(folioIndex).indexOf(shape);
}

/**
	@brief QetScriptApi::shapePathNodes
	A Path shape's own nodes, in scene coordinates -- see
	variantToPathNode()/pathNodeToVariant() for the format. Empty for any
	other shape type or an out-of-range index.
*/
QVariantList QetScriptApi::shapePathNodes(int folioIndex, int shapeIndex) const
{
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) return {};
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Path) return {};
	QVariantList result;
	for (const QetShapeItem::PathNode &n : shape->pathNodes()) {
		QetShapeItem::PathNode scene_node = n;
		scene_node.anchor = shape->mapToScene(n.anchor);
		if (n.inHandle) scene_node.inHandle = shape->mapToScene(*n.inHandle);
		if (n.outHandle) scene_node.outHandle = shape->mapToScene(*n.outHandle);
		result << pathNodeToVariant(scene_node);
	}
	return result;
}

/**
	@brief QetScriptApi::setShapePathNodes
	Replace a Path shape's nodes. PathNode/QVector<PathNode> is not a
	Q_PROPERTY-friendly type (it holds std::optional<QPointF> members), so
	this reuses PromoteShapeCommand's generic before/after XML snapshot
	mechanism instead -- the same one the node-edit handle drag itself
	falls back to, and for the identical reason (see the PathAnchor case
	in QetShapeItem::associatedUndoCommand()).
*/
bool QetScriptApi::setShapePathNodes(int folioIndex, int shapeIndex, const QVariantList &nodes)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setShapePathNodes: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapePathNodes: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->shapeType() != QetShapeItem::Path) {
		log(QStringLiteral("qet.setShapePathNodes: shape %1 is not a path").arg(shapeIndex));
		return false;
	}
	if (nodes.count() < 2) {
		log(QStringLiteral("qet.setShapePathNodes: at least 2 nodes are required, got %1")
			.arg(nodes.count()));
		return false;
	}
	QVector<QetShapeItem::PathNode> path_nodes;
	for (const QVariant &v : nodes) {
		QetShapeItem::PathNode node;
		if (!variantToPathNode(v, node)) {
			log(QStringLiteral("qet.setShapePathNodes: every node must be an {x, y} "
							   "object, optionally with kind/inHandle/outHandle"));
			return false;
		}
		path_nodes << node;
	}
	if (path_nodes == shape->pathNodes()) return true;

	const QDomElement before = shape->snapshotXml();
	shape->setPathNodes(path_nodes);
	const QDomElement after = shape->snapshotXml();

	auto *cmd = new PromoteShapeCommand(shape, before, after);
	cmd->setText(QObject::tr("Change the shape of %1").arg(shape->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::setShapeClosed
	Open or close a Polygon or Path shape through QPropertyUndoCommand on
	its "close" Q_PROPERTY. A no-op (returns true) on any other shape type,
	the same as QetShapeItem::setClosed() itself.
*/
bool QetScriptApi::setShapeClosed(int folioIndex, int shapeIndex, bool closed)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setShapeClosed: project is read-only"));
		return false;
	}
	const QList<QetShapeItem *> list = sortedShapes(folioIndex);
	if (shapeIndex < 0 || shapeIndex >= list.count()) {
		log(QStringLiteral("qet.setShapeClosed: folio %1 has %2 shape(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(shapeIndex));
		return false;
	}
	QetShapeItem *shape = list.at(shapeIndex);
	if (shape->isClosed() == closed) return true;

	auto *cmd = new QPropertyUndoCommand(shape, "close", shape->isClosed(), closed);
	cmd->setText(QObject::tr("Close/Open %1").arg(shape->name()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::tables
	The tables and views the project database holds, as "name (type)".

	Worth reading before writing a query against them: the three *_view
	entries are the queryable surface and are named for it; the tables are
	how the cache is arranged today.
*/
QStringList QetScriptApi::tables() const
{
	QStringList list;
	if (!m_project || !m_project->dataBase()) return list;

	QSqlQuery q = m_project->dataBase()->newQuery(QStringLiteral(
		"SELECT name, type FROM sqlite_master WHERE type IN ('table','view') "
		"ORDER BY type, name"));
	while (q.next()) {
		list << QStringLiteral("%1 (%2)").arg(q.value(0).toString(), q.value(1).toString());
	}
	return list;
}

/**
	@brief QetScriptApi::query
	Run a read-only SELECT against the project database and return its rows
	as objects, one property per column.

	Goes through projectDataBase::newQuery(), which applies
	isReadOnlySelect() itself -- the same rule, and the same rejection
	message, that the "Requête SQL personnalisée" box in the element-query
	dialog shows a user. Nothing here can write: a statement that is not a
	single SELECT or WITH...SELECT is refused before it reaches SQLite.

	No updateDB() first, deliberately. A script that has just edited
	something is the expected caller, so querying a stale cache was the
	obvious hazard -- but projectDataBase maintains itself incrementally
	through addElement()/elementInfoChanged()/addConductor() and the rest,
	which the undo commands behind every edit here already call. Tested
	both ways on the cases most likely to be stale: an element added and
	labelled, and a conductor property changed, each queried immediately
	afterwards through both the table and the view. The counts are the
	same with the rebuild and without it. Since updateDB() is a full
	repopulation of every table, calling it per query would have been a
	real cost for no observable benefit -- so it is not called, and this
	note exists so it is not added back on the assumption that it must be
	needed.

	@return the rows; empty on refusal or SQL error, with queryError()
	saying which. An empty result and a failure are not the same thing.
	A result that ran past projectDataBase::MaxResultRows is cut there and
	queryError() says so, so a truncated list is never mistaken for a
	complete one.
*/
QVariantList QetScriptApi::query(const QString &sql)
{
	m_query_error.clear();
	QVariantList rows;
	if (!m_project || !m_project->dataBase()) {
		m_query_error = QStringLiteral("no project database");
		return rows;
	}

	QString rejection;
	QSqlQuery q = m_project->dataBase()->newQuery(sql, &rejection);
	if (!rejection.isEmpty()) {
		m_query_error = rejection;
		log(QStringLiteral("qet.query: %1").arg(rejection));
		return rows;
	}
	if (q.lastError().isValid()) {
		m_query_error = q.lastError().text();
		log(QStringLiteral("qet.query: %1").arg(m_query_error));
		return rows;
	}

	const QSqlRecord record = q.record();
	while (q.next())
	{
		//SQLite produces rows lazily, so a query that never stops
		//producing them makes this loop never stop either -- "WITH
		//RECURSIVE c(n) AS (SELECT 1 UNION ALL SELECT n+1 FROM c) SELECT n
		//FROM c" is one line and runs until memory is gone. The script
		//engine's own 30 s interrupt does not reach here: that aborts
		//JavaScript execution, and this is C++ inside a single call.
		//@see projectDataBase::MaxResultRows.
		if (rows.size() >= projectDataBase::MaxResultRows) {
			m_query_error = QStringLiteral(
						"result truncated at %1 rows; add a LIMIT or a "
						"WHERE clause")
					.arg(projectDataBase::MaxResultRows);
			log(QStringLiteral("qet.query: %1").arg(m_query_error));
			break;
		}

		QVariantMap row;
		for (int i = 0 ; i < record.count() ; ++i) {
			row.insert(record.fieldName(i), q.value(i));
		}
		rows << row;
	}
	return rows;
}

QString QetScriptApi::queryError() const
{
	return m_query_error;
}

/**
	@brief QetScriptApi::deleteConductor
	Delete the single conductor attached to a terminal (same addressing as
	setConductorProperty()). Unlike a property change this removes only that
	conductor: DeleteQGraphicsItemCommand itself rebuilds the remaining
	conductors of the potential so it stays connected, exactly as when a user
	selects one conductor and presses Delete.
*/
bool QetScriptApi::deleteConductor(int folioIndex, const QString &elementUuid, int terminalIndex)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("deleteConductor");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Conductor *conductor = findConductor(folioIndex, elementUuid, terminalIndex, caller);
	if (!conductor) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));

	DiagramContent content;
	content.m_conductors_to_move << conductor;
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

/**
	@brief QetScriptApi::removeFolio
	Remove a folio through RemoveDiagramCommand, the command the GUI's
	"delete folio" pushes (minus its confirmation box, which nobody could
	answer headlessly). Undoable. Later folio indexes shift down by one.
*/
bool QetScriptApi::removeFolio(int folioIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removeFolio: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	m_project->undoStack()->push(new RemoveDiagramCommand(m_project, diagrams.at(folioIndex)));
	return m_project->folios().count() == diagrams.count() - 1;
}

namespace {
QString *titleBlockField(TitleBlockProperties &p, const QString &name)
{
	if (name == QLatin1String("title"))     return &p.title;
	if (name == QLatin1String("author"))    return &p.author;
	if (name == QLatin1String("filename"))  return &p.filename;
	if (name == QLatin1String("plant"))     return &p.plant;
	if (name == QLatin1String("locmach"))   return &p.locmach;
	if (name == QLatin1String("indexrev"))  return &p.indexrev;
	// Not "version": TitleBlockProperties::version is the file-format stamp
	// QElectroTech writes on every save, so a value set here reports success
	// and is overwritten -- measured: set "V9-USER", read back "0.200.1-dev".
	if (name == QLatin1String("folio"))     return &p.folio;
	// Not "template" either: template_name resolves against the project's
	// embedded collection, not free text, so it goes through
	// setFolioProperty()'s own branch (embedTitleBlockTemplate() first)
	// rather than this direct field lookup.
	return nullptr;
}
const QStringList &titleBlockFieldNames()
{
	static const QStringList n{QStringLiteral("title"), QStringLiteral("author"),
		QStringLiteral("filename"), QStringLiteral("plant"), QStringLiteral("locmach"),
		QStringLiteral("indexrev"), QStringLiteral("folio"), QStringLiteral("template")};
	return n;
}
} // namespace

QString QetScriptApi::folioProperty(int folioIndex, const QString &property) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	Diagram *diagram = diagrams.at(folioIndex);
	if (property == QLatin1String("template"))
		return diagram->border_and_titleblock.titleBlockTemplateName();
	TitleBlockProperties p = diagram->border_and_titleblock.exportTitleBlock();
	QString *field = titleBlockField(p, property);
	return field ? *field : QString();
}

/**
	@brief QetScriptApi::setFolioProperty
	Set one text field of a folio's title block (title, author, filename,
	plant, locmach, indexrev, folio) via ChangeTitleBlockCommand,
	like setFolioTitle() which this generalises. The date and the template are
	not offered: the date has a use-current-date mode that a plain string
	cannot express honestly.
*/
bool QetScriptApi::setFolioProperty(int folioIndex, const QString &property, const QString &value)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setFolioProperty: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = diagrams.at(folioIndex);

	// Not a TitleBlockProperties field like the others below: the template
	// is named by whatever the project's embedded collection calls it, not
	// by a value stored on this folio's own properties, so it has to be
	// embedded (or already present) before Diagram::setTitleBlockTemplate()
	// -- the same public slot BorderTitleBlock's own needTitleBlockTemplate
	// signal calls -- can find it.
	if (property == QLatin1String("template")) {
		// BorderTitleBlock::titleBlockTemplateName() normalises a template
		// literally named "default" back to "" -- indistinguishable, once
		// set, from no override at all (a template named "default" ships
		// in the common collection and is genuinely what "no override"
		// renders with). Compare against that same normalised form, or a
		// script setting "default" would see this report failure although
		// the application applied it correctly -- measured: it did.
		const QString normalised = (value == QLatin1String("default")) ? QString() : value;
		if (diagram->border_and_titleblock.titleBlockTemplateName() == normalised) return true;
		if (!embedTitleBlockTemplate(value)) return false;
		diagram->setTitleBlockTemplate(value);
		return diagram->border_and_titleblock.titleBlockTemplateName() == normalised;
	}

	TitleBlockProperties old_p = diagram->border_and_titleblock.exportTitleBlock();
	TitleBlockProperties new_p = old_p;
	QString *field = titleBlockField(new_p, property);
	if (!field) {
		log(QStringLiteral("qet.setFolioProperty: unknown property '%1'; expected one of %2")
			.arg(property, titleBlockFieldNames().join(QStringLiteral(", "))));
		return false;
	}
	if (*field == value) return true;
	*field = value;
	m_project->undoStack()->push(new ChangeTitleBlockCommand(diagram, old_p, new_p));
	return true;
}

/**
	@brief QetScriptApi::closeRevision
	Close revision @p index with @p text: the index in every title block,
	the row of the revision table (%{rev1_index} ...), with @p pdf a PDF of
	the changes since the last revision marked, a snapshot beside the
	project, and the project saved.
	@return the snapshot's path, or "" when it was not closed (logged)
*/
QString QetScriptApi::closeRevision(const QString &index, const QString &text, bool pdf)
{
	if (!m_project) return QString();
	const ProjectRevisions::CloseResult r = m_project->revisionManager()->closeRevision(index, text, pdf, true);
	if (!r.ok) {
		log(QStringLiteral("qet.closeRevision: %1").arg(r.error));
		return QString();
	}
	return r.snapshot;
}

/// The revision table, oldest first: "A<tab>2026-11-20<tab>author<tab>text"
QStringList QetScriptApi::revisions() const
{
	QStringList lines;
	if (!m_project) return lines;
	for (const ProjectRevisions::Entry &e : m_project->revisionManager()->entries())
		lines << QStringList{e.index, e.date, e.author, e.text}.join(QLatin1Char('\t'));
	return lines;
}

namespace {
/// The fingerprint of @p since: "" the last revision, else a revision index or a project file
QetRevision::Fingerprint stateSince(QETProject *project, const QString &since, QString *error)
{
	ProjectRevisions *revisions = project->revisionManager();
	if (since.isEmpty() || since == revisions->lastIndex()) return revisions->baseline();
	for (const ProjectRevisions::Entry &e : revisions->entries())
		if (e.index == since) return QetRevision::fingerprintOfFile(revisions->snapshotPath(e), error);
	return QetRevision::fingerprintOfFile(since, error);
}
}

/**
	@brief QetScriptApi::revisionChanges
	What changed since the last revision, or since revision or project
	file @p since: one line each, "Folio 3 - Title: Symbol -K1 changed"
*/
QStringList QetScriptApi::revisionChanges(const QString &since) const
{
	if (!m_project) return {};
	QString error;
	const QetRevision::Fingerprint before = stateSince(m_project, since, &error);
	if (!error.isEmpty()) {
		const_cast<QetScriptApi *>(this)->log(QStringLiteral("qet.revisionChanges: %1").arg(error));
		return {};
	}
	if (before.isEmpty()) return {};
	const QetRevision::Fingerprint now = QetRevision::fingerprint(m_project);
	return QetRevision::describe(QetRevision::compare(before, now), now, before);
}

QString QetScriptApi::nextRevisionIndex() const
{
	return m_project ? m_project->revisionManager()->proposedIndex() : QString();
}

bool QetScriptApi::revisionMarks() const
{
	return m_project && m_project->revisionManager()->marksShown();
}

/// Show the marks of what changed since the last revision, or not (saved with the project)
bool QetScriptApi::setRevisionMarks(bool on)
{
	if (!m_project || m_project->isReadOnly()) return false;
	m_project->revisionManager()->setMarksShown(on);
	return true;
}

/**
	@brief QetScriptApi::exportRevisionPdf
	A PDF of the project with what changed since @p since (the last
	revision, a revision index or a project file) marked
*/
bool QetScriptApi::exportRevisionPdf(const QString &output, const QString &since)
{
	if (!m_project) return false;
	QString error;
	const QetRevision::Fingerprint before = stateSince(m_project, since, &error);
	if (!error.isEmpty() || before.isEmpty()) {
		log(QStringLiteral("qet.exportRevisionPdf: %1").arg(error.isEmpty()
				? QStringLiteral("no revision to compare with") : error));
		return false;
	}
	ProjectRevisions *revisions = m_project->revisionManager();
	revisions->beginComparison(before, revisions->proposedIndex());
	const bool ok = ProjectRevisions::exportPdf(m_project, output, &error);
	revisions->endComparison();
	if (!ok) log(QStringLiteral("qet.exportRevisionPdf: %1").arg(error));
	return ok;
}

/**
	@brief QetScriptApi::renamePlant
	Rename a plant in the whole project, in one undo step, as Project >
	Plants and locations > Rename plant does.
	@param merge : the new name may already be a plant, the two becoming
	one; false refuses that, as the screen asks before it merges
	@param counters : when both plants have wire counters, which to keep:
	"higher" (the higher number of each), "new" or "old"
	@return false, with the reason logged, when nothing was renamed
*/
bool QetScriptApi::renamePlant(const QString &plant, const QString &newName,
							   bool merge, const QString &counters)
{
	PlaceRename::Request request;
	request.plant = plant;
	request.new_name = newName;
	PlaceRename::CounterPolicy policy = PlaceRename::CounterPolicy::MergeHigher;
	if (counters == QLatin1String("new")) {
		policy = PlaceRename::CounterPolicy::KeepNew;
	} else if (counters == QLatin1String("old")) {
		policy = PlaceRename::CounterPolicy::KeepOld;
	} else if (counters != QLatin1String("higher")) {
		log(QStringLiteral("qet.renamePlant: counters must be \"higher\", \"new\" or \"old\", not '%1'")
			.arg(counters));
		return false;
	}
	return rename(QStringLiteral("renamePlant"), request, merge, policy);
}

/**
	@brief QetScriptApi::renameLocation
	Rename the location @p location of @p plant in the whole project, in one
	undo step. @p merge is as for renamePlant().
*/
bool QetScriptApi::renameLocation(const QString &plant, const QString &location,
								  const QString &newName, bool merge)
{
	PlaceRename::Request request;
	request.plant = plant;
	request.location = location;
	request.new_name = newName;
	request.rename_location = true;
	return rename(QStringLiteral("renameLocation"), request, merge,
				  PlaceRename::CounterPolicy::MergeHigher);
}

/**
	@brief QetScriptApi::rename
	What renamePlant() and renameLocation() share. Every folio is built
	first: a structure box exists only on a built folio.
*/
bool QetScriptApi::rename(const QString &name, const PlaceRename::Request &request,
						  bool merge, PlaceRename::CounterPolicy policy)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(name));
		return false;
	}
	QString why;
	if (!PlaceRename::isValid(request, &why)) {
		log(QStringLiteral("qet.%1: %2").arg(name, why));
		return false;
	}
	m_project->diagrams();
	if (!merge && PlaceRename::targetExists(m_project, request)) {
		log(QStringLiteral("qet.%1: '%2' already exists; pass merge true to make the two one")
			.arg(name, request.new_name));
		return false;
	}
	QUndoCommand *command = PlaceRename::command(m_project, request, policy);
	if (!command) {
		log(QStringLiteral("qet.%1: the project stores no such name").arg(name));
		return false;
	}
	m_project->undoStack()->push(command);
	return true;
}

QStringList QetScriptApi::terminalStrips() const
{
	QStringList list;
	if (!m_project) return list;
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	for (int i = 0 ; i < strips.count() ; ++i)
	{
		TerminalStrip *t = strips.at(i);
		list << QStringLiteral("%1: installation='%2' location='%3' name='%4' (%5 terminal(s))")
				.arg(i).arg(t->installation(), t->location(), t->name())
				.arg(t->realTerminals().count());
	}
	return list;
}

/**
	@brief QetScriptApi::addTerminalStrip
	Create an empty terminal strip through AddTerminalStripCommand, as the
	editor's creation dialog does after it is accepted.
	@return its index in terminalStrips(), or -1
*/
int QetScriptApi::addTerminalStrip(const QString &installation, const QString &location,
								   const QString &name)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addTerminalStrip: project is read-only"));
		return -1;
	}
	auto *strip = new TerminalStrip(installation, location, name, m_project);
	m_project->undoStack()->push(new AddTerminalStripCommand(strip, m_project));
	return m_project->terminalStrip().indexOf(strip);
}

bool QetScriptApi::removeTerminalStrip(int stripIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removeTerminalStrip: project is read-only"));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.removeTerminalStrip: no strip at index %1").arg(stripIndex));
		return false;
	}
	m_project->undoStack()->push(new RemoveTerminalStripCommand(strips.at(stripIndex), m_project));
	return m_project->terminalStrip().count() == strips.count() - 1;
}

bool QetScriptApi::addTerminalToStrip(int stripIndex, int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("addTerminalToStrip");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	auto *terminal_element = qobject_cast<TerminalElement *>(element);
	if (!terminal_element) {
		log(QStringLiteral("qet.%1: %2 is not a terminal-type element").arg(caller, elementUuid));
		return false;
	}
	QSharedPointer<RealTerminal> real = terminal_element->realTerminal();
	if (!real) return false;
	if (real->parentStrip()) {
		log(QStringLiteral("qet.%1: %2 already belongs to a strip").arg(caller, elementUuid));
		return false;
	}
	m_project->undoStack()->push(new AddTerminalToStripCommand(real, strips.at(stripIndex)));
	return real->parentStrip() == strips.at(stripIndex);
}

/**
	@brief QetScriptApi::stripRealTerminals
	The strip's real terminals -- the wire-ends added by addTerminalToStrip()
	-- one line per index: the owning element's uuid, the terminal's own
	name, and which physical position (clamp) it currently sits on, by that
	position's own index (so several real terminals reporting the same
	physical index are already grouped together).
*/
QStringList QetScriptApi::stripRealTerminals(int stripIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) return list;
	TerminalStrip *strip = strips.at(stripIndex);

	const QVector<QSharedPointer<PhysicalTerminal>> physical = strip->physicalTerminal();
	const QVector<QSharedPointer<RealTerminal>> real = strip->realTerminals();
	for (int i = 0 ; i < real.count() ; ++i)
	{
		QSharedPointer<RealTerminal> rt = real.at(i);
		QSharedPointer<PhysicalTerminal> pt = rt->physicalTerminal();
		const int physical_index = pt ? physical.indexOf(pt) : -1;
		list << QStringLiteral("%1: %2 terminal '%3', physical position %4 (%5 terminal(s) there)")
				.arg(i)
				.arg(rt->element() ? rt->element()->uuid().toString() : QStringLiteral("?"))
				.arg(rt->label())
				.arg(physical_index)
				.arg(pt ? pt->realTerminalCount() : 0);
	}
	return list;
}

namespace {
/**
	Resolve a list of indices into stripRealTerminals() to the RealTerminal
	objects the group and bridge operations need, or an empty (and
	therefore refusable) list if any index is out of range or the list has
	fewer than @a minimum terminals: two to group or bridge, one to
	ungroup or unbridge.
*/
QVector<QSharedPointer<RealTerminal>> resolveRealTerminals(
		TerminalStrip *strip, const QVariantList &indices, const QString &caller,
		QetScriptApi *api, int minimum = 2)
{
	QVector<QSharedPointer<RealTerminal>> out;
	const QVector<QSharedPointer<RealTerminal>> all = strip->realTerminals();
	if (indices.count() < minimum) {
		api->log(minimum == 1
				 ? QStringLiteral("qet.%1: at least one real terminal is required").arg(caller)
				 : QStringLiteral("qet.%1: at least two real terminals are required").arg(caller));
		return {};
	}
	for (const QVariant &v : indices) {
		bool ok = false;
		const int i = v.toInt(&ok);
		if (!ok || i < 0 || i >= all.count()) {
			api->log(QStringLiteral("qet.%1: %2 is not a valid real terminal index (strip has %3)")
				.arg(caller, v.toString()).arg(all.count()));
			return {};
		}
		out << all.at(i);
	}
	return out;
}
} // namespace

/**
	@brief QetScriptApi::groupTerminals
	Merge several real terminals onto one physical position, through
	GroupTerminalsCommand exactly as the terminal strip editor's "group"
	button does -- including which position receives the others: the one
	among those named that already carries the most real terminals, the
	same heuristic the editor applies, not necessarily the first one given.
*/
bool QetScriptApi::groupTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("groupTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return false;
	}
	TerminalStrip *strip = strips.at(stripIndex);
	const QVector<QSharedPointer<RealTerminal>> chosen = resolveRealTerminals(strip, realTerminalIndices, caller, this);
	if (chosen.isEmpty()) return false;

	QSharedPointer<PhysicalTerminal> receiver = chosen.first()->physicalTerminal();
	int best_count = 0;
	for (const QSharedPointer<RealTerminal> &rt : chosen) {
		QSharedPointer<PhysicalTerminal> pt = rt->physicalTerminal();
		const int count = pt ? pt->realTerminalCount() : 0;
		if (count > 1 && count > best_count) {
			best_count = count;
			receiver = pt;
		}
	}
	if (!receiver) {
		log(QStringLiteral("qet.%1: no physical position to receive the group").arg(caller));
		return false;
	}

	QVector<QSharedPointer<RealTerminal>> to_group = chosen;
	for (const QSharedPointer<RealTerminal> &rt : receiver->realTerminals()) {
		to_group.removeOne(rt);
	}
	if (to_group.isEmpty()) {
		log(QStringLiteral("qet.%1: every named terminal is already on the receiving position").arg(caller));
		return true;
	}
	const int before = strip->physicalTerminalCount();
	m_project->undoStack()->push(new GroupTerminalsCommand(strip, receiver, to_group));
	return strip->physicalTerminalCount() < before;
}

/**
	@brief QetScriptApi::bridgeTerminals
	Wire several real terminals together electrically, through
	BridgeTerminalsCommand as the editor's "bridge" button does. Refused,
	via TerminalStrip::isBridgeable(), when they are not all at the same
	level -- the editor's own check, not a rule reimplemented here.
*/
bool QetScriptApi::bridgeTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("bridgeTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return false;
	}
	TerminalStrip *strip = strips.at(stripIndex);
	const QVector<QSharedPointer<RealTerminal>> chosen = resolveRealTerminals(strip, realTerminalIndices, caller, this);
	if (chosen.isEmpty()) return false;

	if (!strip->isBridgeable(chosen)) {
		log(QStringLiteral("qet.%1: these terminals cannot be bridged -- they are not all at the same level")
			.arg(caller));
		return false;
	}
	m_project->undoStack()->push(new BridgeTerminalsCommand(strip, chosen));
	return true;
}

/**
	@brief QetScriptApi::sortTerminalStrip
	Reorder a strip's physical positions into the order the plan is
	drawn in -- folio by folio, then left to right -- the same
	SortTerminalStripCommand the editor's own "sort" button pushes.
*/
bool QetScriptApi::sortTerminalStrip(int stripIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.sortTerminalStrip: project is read-only"));
		return false;
	}
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		log(QStringLiteral("qet.sortTerminalStrip: no strip at index %1").arg(stripIndex));
		return false;
	}
	m_project->undoStack()->push(new SortTerminalStripCommand(strips.at(stripIndex)));
	return true;
}

namespace {
/**
	The strip at @a stripIndex, or nullptr, said in the log, when there is
	none.
*/
TerminalStrip *scriptStrip(QETProject *project, int stripIndex, const QString &caller,
						   QetScriptApi *api)
{
	const QVector<TerminalStrip *> strips = project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) {
		api->log(QStringLiteral("qet.%1: no strip at index %2").arg(caller).arg(stripIndex));
		return nullptr;
	}
	return strips.at(stripIndex);
}

/**
	The real terminal at @a index in stripRealTerminals() order, or a null
	pointer, said in the log, when there is none.
*/
QSharedPointer<RealTerminal> scriptRealTerminal(TerminalStrip *strip, int index,
												const QString &caller, QetScriptApi *api)
{
	const QVector<QSharedPointer<RealTerminal>> all = strip->realTerminals();
	if (index < 0 || index >= all.count()) {
		api->log(QStringLiteral("qet.%1: %2 is not a valid real terminal index (strip has %3)")
			.arg(caller).arg(index).arg(all.count()));
		return {};
	}
	return all.at(index);
}
} // namespace

/**
	@brief QetScriptApi::terminalStripProperty
	One of the properties the terminal strip editor shows for a strip:
	installation, location, name, comment or description. An empty string,
	said in the log, for any other property or a strip that does not exist.
*/
QString QetScriptApi::terminalStripProperty(int stripIndex, const QString &property) const
{
	if (!m_project) return QString();
	const QString caller = QStringLiteral("terminalStripProperty");
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller,
									   const_cast<QetScriptApi *>(this));
	if (!strip) return QString();

	if (property == QLatin1String("installation")) return strip->installation();
	if (property == QLatin1String("location"))     return strip->location();
	if (property == QLatin1String("name"))         return strip->name();
	if (property == QLatin1String("comment"))      return strip->comment();
	if (property == QLatin1String("description"))  return strip->description();
	const_cast<QetScriptApi *>(this)->log(
		QStringLiteral("qet.%1: unknown property '%2' (installation, location, name, "
					   "comment, description)").arg(caller, property));
	return QString();
}

/**
	@brief QetScriptApi::setTerminalStripProperty
	Rename a strip, or change its installation, location, comment or
	description, through ChangeTerminalStripData -- the undo step the
	terminal strip editor's Apply button pushes. Setting the value a strip
	already has is a success that pushes nothing.
*/
bool QetScriptApi::setTerminalStripProperty(int stripIndex, const QString &property,
											const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setTerminalStripProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;

		//Start from the current data: keep the uuid of the strip
	TerminalStripData data = strip->data();
	QString *field = nullptr;
	if (property == QLatin1String("installation"))     field = &data.m_installation;
	else if (property == QLatin1String("location"))    field = &data.m_location;
	else if (property == QLatin1String("name"))        field = &data.m_name;
	else if (property == QLatin1String("comment"))     field = &data.m_comment;
	else if (property == QLatin1String("description")) field = &data.m_description;
	if (!field) {
		log(QStringLiteral("qet.%1: unknown property '%2' (installation, location, name, "
						   "comment, description)").arg(caller, property));
		return false;
	}
	if (*field == value) return true;
	*field = value;
	m_project->undoStack()->push(new ChangeTerminalStripData(strip, data));
	return true;
}

/**
	@brief QetScriptApi::removeTerminalFromStrip
	Take a terminal out of its strip, so that it is a free terminal again,
	through RemoveTerminalFromStripCommand as the editor's move to
	"Independent terminals" does. Like the editor, it removes the whole physical
	position the terminal sits on: the terminals grouped with it leave the
	strip too. Ungroup it first (ungroupTerminals()) to take out only one.
	Refused for a spare terminal, which exists only in its strip, and for a
	terminal on a bridge: taking it out would drop it from the bridge, and
	undo would not put it back. Unbridge it first (unbridgeTerminals()).
	Undo puts the position back at the end of the strip, as it does in the
	editor; sortTerminalStrip() puts it back in drawing order.
*/
bool QetScriptApi::removeTerminalFromStrip(int stripIndex, int realTerminalIndex)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("removeTerminalFromStrip");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	QSharedPointer<RealTerminal> real = scriptRealTerminal(strip, realTerminalIndex, caller, this);
	if (!real) return false;
	if (real->isSpare()) {
		log(QStringLiteral("qet.%1: terminal %2 is a spare terminal, it has no folio to go back to")
			.arg(caller).arg(realTerminalIndex));
		return false;
	}
	QSharedPointer<PhysicalTerminal> physical = real->physicalTerminal();
	if (!physical) return false;
	for (const QSharedPointer<RealTerminal> &rt : physical->realTerminals()) {
		if (rt->isSpare()) {
			log(QStringLiteral("qet.%1: terminal %2 is grouped with a spare terminal; ungroup it first")
				.arg(caller).arg(realTerminalIndex));
			return false;
		}
		if (strip->isBridged(rt)) {
			log(QStringLiteral("qet.%1: terminal %2, or one grouped with it, is on a bridge; "
							   "unbridge it first").arg(caller).arg(realTerminalIndex));
			return false;
		}
	}
	m_project->undoStack()->push(new RemoveTerminalFromStripCommand(physical, strip));
	return real->parentStrip() == nullptr;
}

/**
	@brief QetScriptApi::stripTerminals
	The strip's real terminals, in the same order and with the same indices
	as stripRealTerminals(), one object each:
	- index, element (its uuid, empty for a spare terminal), spare, label
	- position: the index of the physical position (clamp) it sits on,
	  terminalsAtPosition: how many real terminals share that position,
	  level: its level within that position
	- type and function, as the symbol editor writes them ("generic",
	  "fuse", ... and "generic", "phase", "neutral")
	- bridge: the uuid of the bridge it is on, empty when none, and
	  automaticBridge: true when that bridge comes from the drawing, which
	  the strip cannot unbridge
*/
QVariantList QetScriptApi::stripTerminals(int stripIndex) const
{
	QVariantList list;
	if (!m_project) return list;
	const QVector<TerminalStrip *> strips = m_project->terminalStrip();
	if (stripIndex < 0 || stripIndex >= strips.count()) return list;
	TerminalStrip *strip = strips.at(stripIndex);

	const QVector<QSharedPointer<PhysicalTerminal>> physical = strip->physicalTerminal();
	const QVector<QSharedPointer<RealTerminal>> real = strip->realTerminals();
	for (int i = 0 ; i < real.count() ; ++i)
	{
		const QSharedPointer<RealTerminal> rt = real.at(i);
		const QSharedPointer<PhysicalTerminal> pt = rt->physicalTerminal();
		const QSharedPointer<TerminalStripBridge> bridge = strip->isBridged(rt);
		const ElementData data = rt->terminalData();

		QVariantMap map;
		map.insert(QStringLiteral("index"), i);
		map.insert(QStringLiteral("element"), rt->element() ? rt->element()->uuid().toString()
														   : QString());
		map.insert(QStringLiteral("spare"), rt->isSpare());
		map.insert(QStringLiteral("label"), rt->label());
		map.insert(QStringLiteral("position"), pt ? physical.indexOf(pt) : -1);
		map.insert(QStringLiteral("terminalsAtPosition"), pt ? pt->realTerminalCount() : 0);
		map.insert(QStringLiteral("level"), rt->level());
		map.insert(QStringLiteral("type"), ElementData::terminalTypeToString(data.terminalType()));
		map.insert(QStringLiteral("function"),
				   ElementData::terminalFunctionToString(data.terminalFunction()));
		map.insert(QStringLiteral("bridge"), bridge ? bridge->uuid().toString() : QString());
		map.insert(QStringLiteral("automaticBridge"), bridge ? bridge->automatic() : false);
		list << map;
	}
	return list;
}

/**
	@brief QetScriptApi::setStripTerminalProperty
	Set the type ("generic", "fuse", "sectional", "diode", "ground",
	"antiparallel_diodes", "resistor", "varistor", "test_socket",
	"diode_reversed") or the function ("generic", "phase", "neutral") of one
	terminal of a strip, the two columns the terminal strip editor edits,
	through the same undo step: ChangeElementDataCommand for a drawn
	terminal, ChangeSpareTerminalDataCommand for a spare one.
*/
bool QetScriptApi::setStripTerminalProperty(int stripIndex, int realTerminalIndex,
											const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setStripTerminalProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	QSharedPointer<RealTerminal> real = scriptRealTerminal(strip, realTerminalIndex, caller, this);
	if (!real) return false;

	const ElementData old_data = real->terminalData();
	ElementData new_data = old_data;
		//The parsers fall back to "generic" on a word they do not know:
		//a value is only taken when it reads back the same
	if (property == QLatin1String("type")) {
		const ElementData::TerminalType type = ElementData::terminalTypeFromString(value);
		if (ElementData::terminalTypeToString(type) != value) {
			log(QStringLiteral("qet.%1: unknown terminal type '%2'").arg(caller, value));
			return false;
		}
		new_data.setTerminalType(type);
	} else if (property == QLatin1String("function")) {
		const ElementData::TerminalFunction function = ElementData::terminalFunctionFromString(value);
		if (ElementData::terminalFunctionToString(function) != value) {
			log(QStringLiteral("qet.%1: unknown terminal function '%2'").arg(caller, value));
			return false;
		}
		new_data.setTerminalFunction(function);
	} else {
		log(QStringLiteral("qet.%1: unknown property '%2' (type, function)").arg(caller, property));
		return false;
	}

	if (new_data == old_data) return true;
	if (Element *element = real->element()) {
		m_project->undoStack()->push(new ChangeElementDataCommand(element, new_data));
	} else if (real->isSpare()) {
		m_project->undoStack()->push(new ChangeSpareTerminalDataCommand(real, new_data));
	} else {
		log(QStringLiteral("qet.%1: terminal %2 has no symbol and is no spare terminal")
			.arg(caller).arg(realTerminalIndex));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::ungroupTerminals
	Give each named real terminal a physical position of its own again,
	through UnGroupTerminalsCommand as the editor's "ungroup" button does.
	Refused when none of them shares its position with another terminal.
*/
bool QetScriptApi::ungroupTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("ungroupTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	const QVector<QSharedPointer<RealTerminal>> chosen =
			resolveRealTerminals(strip, realTerminalIndices, caller, this, 1);
	if (chosen.isEmpty()) return false;

	const bool any_grouped = std::any_of(chosen.cbegin(), chosen.cend(),
		[](const QSharedPointer<RealTerminal> &rt) {
			return rt->physicalTerminal() && rt->physicalTerminal()->realTerminalCount() > 1;
		});
	if (!any_grouped) {
		log(QStringLiteral("qet.%1: none of these terminals is grouped with another").arg(caller));
		return false;
	}
	const int before = strip->physicalTerminalCount();
	m_project->undoStack()->push(new UnGroupTerminalsCommand(strip, chosen));
	return strip->physicalTerminalCount() > before;
}

/**
	@brief QetScriptApi::unbridgeTerminals
	Take terminals off their bridge, through UnBridgeTerminalsCommand as
	the editor's "unbridge" button does. Refused, via
	TerminalStrip::canUnBridge() -- the editor's own check --, unless they
	are all on the same bridge, next to each other, at one or both ends of
	it, and the bridge was made in the strip, not brought by the drawing.
*/
bool QetScriptApi::unbridgeTerminals(int stripIndex, const QVariantList &realTerminalIndices)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("unbridgeTerminals");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;
	const QVector<QSharedPointer<RealTerminal>> chosen =
			resolveRealTerminals(strip, realTerminalIndices, caller, this, 1);
	if (chosen.isEmpty()) return false;

	if (!strip->canUnBridge(chosen)) {
		log(QStringLiteral("qet.%1: these terminals cannot be unbridged -- they must be on one "
						   "bridge made in the strip, next to each other, at an end of it")
			.arg(caller));
		return false;
	}
	m_project->undoStack()->push(new UnBridgeTerminalsCommand(strip, chosen));
	return true;
}

/**
	@brief QetScriptApi::addTerminalStripDrawing
	Place the drawing of a terminal strip on a folio, its top left corner
	at @a x, @a y, as "Add a terminal plan" does after its dialog: the
	same TerminalStripItem, in its default style, pushed as one undo step.
*/
bool QetScriptApi::addTerminalStripDrawing(int folioIndex, int stripIndex, double x, double y)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("addTerminalStripDrawing");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return false;
	}
	TerminalStrip *strip = scriptStrip(m_project, stripIndex, caller, this);
	if (!strip) return false;

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *item = new TerminalStripItem(strip);
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return item->scene() == diagram;
}

QList<QetGraphicsTableItem *> QetScriptApi::sortedTables(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_tables);
}

QStringList QetScriptApi::tables(int folioIndex) const
{
	QStringList list;
	const QList<QetGraphicsTableItem *> all = sortedTables(folioIndex);
	for (int i = 0 ; i < all.count() ; ++i)
	{
		QetGraphicsTableItem *t = all.at(i);
		list << QStringLiteral("%1: '%2' at (%3, %4), %5 row(s)")
				.arg(i).arg(t->tableName()).arg(t->pos().x()).arg(t->pos().y())
				.arg(t->model() ? t->model()->rowCount() : 0);
	}
	return list;
}

/**
	@brief QetScriptApi::addTable
	Place a BOM/nomenclature or summary (table of contents) table, through
	QetGraphicsTableFactory::create() -- the same factory call the "add
	table" menu action makes, minus the modal AddTableDialog it collects
	its settings from first. That dialog is built here too, off-screen and
	never shown or exec'd: create() reads the table's name and the query
	widget's identifier/query string from it rather than taking them as
	plain arguments, so the dialog exists only to be read from, and its two
	checkboxes -- "adjust to folio" and "add a new folio if the table
	overflows" -- are forced off despite defaulting to checked in the .ui
	file, so one call creates exactly the one table asked for. A script
	that wants either behaviour can resize the result or add a folio itself.

	kind is "nomenclature" (an ElementQueryWidget, over placed elements),
	"summary" (a SummaryQueryWidget, over folios) or "cable_list" (a
	CableQueryWidget, over the cables of the project); query is required
	for the first two, since
	both widgets otherwise build their own from a set of checkboxes that
	default to none checked, and "SELECT with no columns" is not a useful
	table -- query() against element_nomenclature_view or
	project_summary_view is the way to find one that is. For
	"cable_list" the query is comma-joined column keys of CableList, and
	empty means the default columns.

	Undoable: newTable(), which create() calls, puts each table on the
	sheet through an AddGraphicsObjectCommand, in the stock action as much
	as here. Which of the (possibly several) tables
	create() left in the diagram is the new one is found by set difference
	against the folio's table listing taken just before the call, since
	create()'s return type is void and newTable() itself is private.
	@return the table's index in tables(), or -1
*/
int QetScriptApi::addTable(int folioIndex, const QString &kind, const QString &name,
						   const QString &query)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("addTable");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.%1: no folio at index %2").arg(caller).arg(folioIndex));
		return -1;
	}
	if (query.isEmpty() && kind != QLatin1String("cable_list")) {
		// Both widgets build their query from a set of checkboxes that
		// default to none checked, so "no query" is not "the sensible
		// default" here the way it might look -- it is SELECT with no
		// columns. Measured: a table left to that default reports 0 rows
		// against a folio that plainly has some. A real SELECT is required
		// instead, over query() -- the same project database and the same
		// two views this project already exposes, element_nomenclature_view
		// for a nomenclature table and project_summary_view for a summary.
		// A cable list is not read from that database (its rows come
		// straight from the cables of the project), so for that kind an
		// empty query is allowed and simply means "the default columns".
		log(QStringLiteral("qet.%1: a query is required -- try qet.query() against "
						   "element_nomenclature_view or project_summary_view first "
						   "to find one that returns what is wanted").arg(caller));
		return -1;
	}

	QWidget *content = nullptr;
	if (kind == QLatin1String("nomenclature")) {
		auto *w = new ElementQueryWidget();
		w->setQuery(query);
		content = w;
	} else if (kind == QLatin1String("summary")) {
		auto *w = new SummaryQueryWidget();
		w->setQuery(query);
		content = w;
	} else if (kind == QLatin1String("cable_list")) {
		auto *w = new CableQueryWidget();
		if (!query.isEmpty()) {
			// Comma-joined column keys; keys the list does not know are
			// ignored by setFields(), and an empty list of usable keys
			// leaves the default columns rather than a blank table.
			const QStringList fields = query.split(QLatin1Char(','), Qt::SkipEmptyParts);
			w->setFields(fields);
			if (w->selectedKeys().isEmpty()) {
				w->setFields(CableList::defaultKeys());
			}
		} else {
			// No query for this kind means the default columns, as
			// promised above. The dialog a user opens leaves an empty
			// table when nothing is picked, but a script asking for
			// "a cable list" asks for the columns everybody gets.
			w->setFields(CableList::defaultKeys());
		}
		content = w;
	} else {
		log(QStringLiteral("qet.%1: unknown kind '%2'; expected nomenclature, summary or cable_list").arg(caller, kind));
		return -1;
	}

	AddTableDialog dialog(content);
	dialog.setTableName(name);
	// QetGraphicsTableFactory::newTable() is private -- only create() (its
	// own class) may call it -- and create()'s own two checkboxes both
	// default to checked in the .ui file: "adjust to folio" and "add a new
	// folio if the table overflows". Forced off here rather than left at
	// that default, since a script calling addTable() once should create
	// exactly the one table it asked for, not possibly several across
	// folios it never asked to add.
	dialog.setAdjustTableToFolio(false);
	dialog.setAddNewTableToNewDiagram(false);

	const QList<QetGraphicsTableItem *> before = sortedTables(folioIndex);
	QetGraphicsTableFactory::create(built(diagrams.at(folioIndex)), &dialog);
	const QList<QetGraphicsTableItem *> after = sortedTables(folioIndex);
	for (QetGraphicsTableItem *t : after) {
		if (!before.contains(t)) return after.indexOf(t);
	}
	log(QStringLiteral("qet.%1: the table could not be created").arg(caller));
	return -1;
}

bool QetScriptApi::deleteTable(int folioIndex, int tableIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteTable: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = built(diagrams.at(folioIndex));

	const QList<QetGraphicsTableItem *> all = sortedTables(folioIndex);
	if (tableIndex < 0 || tableIndex >= all.count()) {
		log(QStringLiteral("qet.deleteTable: folio %1 has %2 table(s), no index %3")
			.arg(folioIndex).arg(all.count()).arg(tableIndex));
		return false;
	}
	DiagramContent to_remove;
	to_remove.m_tables << all.at(tableIndex);
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, to_remove));
	return true;
}

/**
	@brief QetScriptApi::setTablePosition
	Move a table on its folio through QPropertyUndoCommand, the same
	mechanism setElementPosition() uses -- QetGraphicsTableFactory::newTable()
	places every new table at a fixed (50, 50), so a script adding more than
	one table must reposition all but the first itself or they stack exactly
	on top of each other.
*/
bool QetScriptApi::setTablePosition(int folioIndex, int tableIndex, double x, double y)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setTablePosition: project is read-only"));
		return false;
	}
	const QList<QetGraphicsTableItem *> all = sortedTables(folioIndex);
	if (tableIndex < 0 || tableIndex >= all.count()) {
		log(QStringLiteral("qet.setTablePosition: folio %1 has %2 table(s), no index %3")
			.arg(folioIndex).arg(all.count()).arg(tableIndex));
		return false;
	}
	QetGraphicsTableItem *table = all.at(tableIndex);

	const QVariant old_value = table->pos();
	const QVariant new_value = QPointF(x, y);
	if (old_value == new_value) return true; // already there; nothing to push

	auto *cmd = new QPropertyUndoCommand(table, "pos", old_value, new_value);
	cmd->setText(QObject::tr("Move %1").arg(table->tableName()));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::clearTextsFromWires
	Move the texts of a folio that sit on a wire off it, the shortest way
	that leaves distance between the text and the wire, as the "Keep texts
	clear of wires" command does. One undo step.
	@return the number of texts moved, or -1
*/
int QetScriptApi::clearTextsFromWires(int folioIndex, double distance, double maxMove)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.clearTextsFromWires: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.clearTextsFromWires: no folio at index %1").arg(folioIndex));
		return -1;
	}
	TextClearance::Settings settings;
	settings.distance = qBound(0.0, distance, 100.0);
	settings.maxMove = qBound(1.0, maxMove, 300.0);
	const TextClearance::Plan plan = TextClearance::plan(diagrams.at(folioIndex), settings, false);
	if (QUndoCommand *undo = TextClearance::command(plan))
		m_project->undoStack()->push(undo);
	return plan.moves.size();
}

namespace {
QHash<QString, NumerotationContext> autoNumTable(QETProject *project, const QString &kind, bool *ok)
{
	*ok = true;
	if (kind == QLatin1String("conductor")) return project->conductorAutoNum();
	if (kind == QLatin1String("element"))   return project->elementAutoNum();
	if (kind == QLatin1String("folio"))     return project->folioAutoNum();
	*ok = false;
	return {};
}
} // namespace

QStringList QetScriptApi::autoNums(const QString &kind) const
{
	QStringList list;
	if (!m_project) return list;
	bool ok;
	const QHash<QString, NumerotationContext> table = autoNumTable(m_project, kind, &ok);
	if (!ok) return list;
	const QStringList names = table.keys();
	for (const QString &name : names) {
		list << QStringLiteral("%1: formula='%2'")
				.arg(name, autonum::numerotationContextToFormula(table.value(name)));
	}
	list.sort();
	return list;
}

/**
	@brief QetScriptApi::addAutoNum
	Define (or replace) a named numbering context. Each part is
	"type[:value[:increase]]"; a numeric type takes its starting value and
	how much it advances by, a text type its text. Anything the
	NumerotationContext rejects -- an unknown type, a non-numeric value for
	a numeric type -- is refused rather than dropped.
*/
bool QetScriptApi::addAutoNum(const QString &kind, const QString &name, const QStringList &parts)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addAutoNum: project is read-only"));
		return false;
	}
	bool ok;
	autoNumTable(m_project, kind, &ok);
	if (!ok) {
		log(QStringLiteral("qet.addAutoNum: unknown kind '%1'; expected conductor, element or folio").arg(kind));
		return false;
	}
	if (name.isEmpty() || parts.isEmpty()) {
		log(QStringLiteral("qet.addAutoNum: a name and at least one part are required"));
		return false;
	}

	NumerotationContext context;
	for (const QString &part : parts)
	{
		const QStringList f = part.split(QLatin1Char(':'));
		const QString type = f.value(0);
		const QVariant value = f.size() > 1 ? QVariant(f.at(1)) : QVariant(1);
		bool inc_ok = true;
		const int increase = f.size() > 2 ? f.at(2).toInt(&inc_ok) : 1;
		if (!context.keyIsAcceptable(type) || !inc_ok || !context.addValue(type, value, increase)) {
			log(QStringLiteral("qet.addAutoNum: cannot use part '%1'").arg(part));
			return false;
		}
	}

	if (kind == QLatin1String("element")) {
			// Through the undo stack, and an existing scheme is edited
			// rather than replaced: the elements following it follow
			// the new definition (see ElementAutoNumSchemeCommand)
		ElementAutoNumSchemeCommand *cmd = nullptr;
		if (m_project->elementAutoNum().contains(name)) {
			const int frozen = ElementAutoNumSchemeCommand::editBlockedBy(m_project, name, context).size();
			if (frozen) {
				log(QStringLiteral("qet.addAutoNum: %1 element(s) with a frozen label follow '%2', "
								   "its formula cannot change").arg(frozen).arg(name));
				return false;
			}
			if (const auto conflict = ElementAutoNumSchemeCommand::counterConflict(m_project, name, context)) {
				log(QStringLiteral("qet.addAutoNum: the counter %1 of '%2' is at or below %3 number(s) in use "
								   "(up to %4); new elements will skip them")
						.arg(conflict->counter).arg(name).arg(conflict->count).arg(conflict->highest));
			}
			cmd = ElementAutoNumSchemeCommand::edit(m_project, name, name, context, false);
		} else {
			const QString problem = ElementAutoNumSchemeCommand::nameProblem(m_project, name);
			if (!problem.isEmpty()) {
				log(QStringLiteral("qet.addAutoNum: %1").arg(problem));
				return false;
			}
			cmd = ElementAutoNumSchemeCommand::create(m_project, name, context, QUuid(), false);
		}
		if (cmd) m_project->undoStack()->push(cmd);
		return true;
	}
		// Conductor and folio numberings: undoable too, an existing one is
		// edited, and a new name is unique and not empty
	const auto scheme_kind = kind == QLatin1String("conductor")
			? AutoNumSchemeCommand::Kind::Conductor
			: AutoNumSchemeCommand::Kind::Folio;
	AutoNumSchemeCommand *cmd = nullptr;
	if (AutoNumSchemeCommand::contains(m_project, scheme_kind, name)) {
		cmd = AutoNumSchemeCommand::edit(m_project, scheme_kind, name, name, context);
	} else {
		const QString problem = AutoNumSchemeCommand::nameProblem(m_project, scheme_kind, name);
		if (!problem.isEmpty()) {
			log(QStringLiteral("qet.addAutoNum: %1").arg(problem));
			return false;
		}
		cmd = AutoNumSchemeCommand::create(m_project, scheme_kind, name, context);
	}
	if (cmd) m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::renameAutoNum
	Rename a numbering context. What follows it follows it under its new
	name: the elements for an element numbering, the folios for a conductor
	or folio numbering. Undoable.
*/
bool QetScriptApi::renameAutoNum(const QString &kind, const QString &name, const QString &newName)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.renameAutoNum: project is read-only"));
		return false;
	}
	if (kind != QLatin1String("element") && kind != QLatin1String("conductor")
			&& kind != QLatin1String("folio")) {
		log(QStringLiteral("qet.renameAutoNum: unknown kind '%1'; expected conductor, element or folio").arg(kind));
		return false;
	}

	if (kind != QLatin1String("element"))
	{
			// The folios which follow it follow it under its new name
		const auto scheme_kind = kind == QLatin1String("conductor")
				? AutoNumSchemeCommand::Kind::Conductor
				: AutoNumSchemeCommand::Kind::Folio;
		if (!AutoNumSchemeCommand::contains(m_project, scheme_kind, name)) {
			log(QStringLiteral("qet.renameAutoNum: no %1 auto-numbering named '%2'").arg(kind, name));
			return false;
		}
		const QString problem = AutoNumSchemeCommand::nameProblem(m_project, scheme_kind, newName, name);
		if (!problem.isEmpty()) {
			log(QStringLiteral("qet.renameAutoNum: %1").arg(problem));
			return false;
		}
		auto *cmd = AutoNumSchemeCommand::edit(
					m_project, scheme_kind, name, newName,
					AutoNumSchemeCommand::contextOf(m_project, scheme_kind, name));
		if (cmd) m_project->undoStack()->push(cmd);
		return true;
	}

	if (!m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.renameAutoNum: no element auto-numbering named '%1'").arg(name));
		return false;
	}
	const QString problem = ElementAutoNumSchemeCommand::nameProblem(m_project, newName, name);
	if (!problem.isEmpty()) {
		log(QStringLiteral("qet.renameAutoNum: %1").arg(problem));
		return false;
	}
	auto *cmd = ElementAutoNumSchemeCommand::edit(
				m_project, name, newName, m_project->elementAutoNum(name), false);
	if (cmd) m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::removeAutoNum(const QString &kind, const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.removeAutoNum: project is read-only"));
		return false;
	}
	bool ok;
	const QHash<QString, NumerotationContext> table = autoNumTable(m_project, kind, &ok);
	if (!ok || !table.contains(name)) {
		log(QStringLiteral("qet.removeAutoNum: no %1 auto-numbering named '%2'").arg(kind, name));
		return false;
	}
	if (kind == QLatin1String("element")) {
		const int used = m_project->elementsUsingElementAutoNum(name).size();
		if (used) {
			log(QStringLiteral("qet.removeAutoNum: %1 element(s) follow '%2', it cannot be removed")
					.arg(used).arg(name));
			return false;
		}
		if (auto *cmd = ElementAutoNumSchemeCommand::remove(m_project, name)) {
			m_project->undoStack()->push(cmd);
		}
		return true;
	}
	const auto scheme_kind = kind == QLatin1String("conductor")
			? AutoNumSchemeCommand::Kind::Conductor
			: AutoNumSchemeCommand::Kind::Folio;
	const int used = AutoNumSchemeCommand::usersOf(m_project, scheme_kind, name).size();
	if (used) {
		log(QStringLiteral("qet.removeAutoNum: %1 folio(s) follow '%2', it cannot be removed")
				.arg(used).arg(name));
		return false;
	}
	if (auto *cmd = AutoNumSchemeCommand::remove(m_project, scheme_kind, name)) {
		m_project->undoStack()->push(cmd);
	}
	return true;
}

/**
	@brief QetScriptApi::useConductorAutoNum
	Make new conductors on a folio take their number from a named context.
	Sets both what the folio reads and the project's current name, because
	ConductorAutoNumerotation reads the context by the former and writes the
	advanced counter back under the latter.
*/
bool QetScriptApi::useConductorAutoNum(int folioIndex, const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.useConductorAutoNum: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	if (!name.isEmpty() && !m_project->conductorAutoNum().contains(name)) {
		log(QStringLiteral("qet.useConductorAutoNum: no conductor auto-numbering named '%1'").arg(name));
		return false;
	}
	diagrams.at(folioIndex)->setConductorsAutonumName(name);
	m_project->setCurrentConductorAutoNum(name);
	return true;
}

QList<DiagramImageItem *> QetScriptApi::sortedImages(int folioIndex) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	DiagramContent content(built(diagrams.at(folioIndex)), false);
	return sortedByPosition(content.m_images);
}

QStringList QetScriptApi::images(int folioIndex) const
{
	QStringList out;
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	for (int i = 0 ; i < list.count() ; ++i)
	{
		DiagramImageItem *item = list.at(i);
		const QPixmap px = item->pixmap();
		const QPointF at = item->sceneBoundingRect().topLeft();
		out << QStringLiteral("%1: %2x%3 px at (%4, %5) scale=%6 rotation=%7 %8")
				.arg(i).arg(px.width()).arg(px.height()).arg(at.x()).arg(at.y())
				.arg(item->scaleFactorX()).arg(item->rotationAngle())
				.arg(item->uuid().toString());
	}
	return out;
}

namespace {

template <typename T>
int indexOfUuid(const QList<T *> &sorted, const QString &uuid)
{
	const QUuid wanted(uuid);
	if (wanted.isNull()) return -1;
	for (int i = 0 ; i < sorted.count() ; ++i) {
		if (sorted.at(i)->uuid() == wanted) return i;
	}
	return -1;
}

} // namespace

/**
	@brief QetScriptApi::textIndex
	The current index in texts() of the text carrying @p uuid, or -1.
	The uuid is what to hold across an edit; the index is what the other
	text calls take, and it shifts when a text is added or removed.
*/
int QetScriptApi::textIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedTexts(folioIndex), uuid);
}

/// @brief QetScriptApi::shapeIndex as textIndex(), for shapes().
int QetScriptApi::shapeIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedShapes(folioIndex), uuid);
}

/// @brief QetScriptApi::imageIndex as textIndex(), for images().
int QetScriptApi::imageIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedImages(folioIndex), uuid);
}

/// @brief QetScriptApi::tableIndex as textIndex(), for tables(folioIndex).
int QetScriptApi::tableIndex(int folioIndex, const QString &uuid) const
{
	return indexOfUuid(sortedTables(folioIndex), uuid);
}

/**
	@brief QetScriptApi::elementTextIndex
	The current index in elementTexts() of the text field carrying
	@p textUuid, on the element @p elementUuid, or -1.
	A field's uuid is unique only within its element: copying an element
	keeps its fields' uuids, so the element is part of the address.
*/
int QetScriptApi::elementTextIndex(int folioIndex, const QString &elementUuid,
				   const QString &textUuid) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return -1;
	return indexOfUuid(element->dynamicTextItems(), textUuid);
}

/**
	@brief QetScriptApi::addImage
	Place a picture from a file, as the "add image" tool does after its file
	dialog. The pixels are copied into the project (DiagramImageItem::toXml
	writes them inline), so the file need not exist afterwards.
	@return the image's index in images(), or -1
*/
int QetScriptApi::addImage(int folioIndex, const QString &filePath, double x, double y)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addImage: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;

	// Same checks as a picture dropped on a folio: a regular file of at
	// most 10 MB (it is embedded in the project) and a bounded pixel count.
	QString error;
	const QImage image = ImageDrop::load(filePath, &error);
	if (image.isNull()) {
		log(QStringLiteral("qet.addImage: '%1': %2").arg(filePath, error));
		return -1;
	}

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *item = new DiagramImageItem(QPixmap::fromImage(image));
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return sortedImages(folioIndex).indexOf(item);
}

bool QetScriptApi::setImageScale(int folioIndex, int imageIndex, double factor)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setImageScale: project is read-only"));
		return false;
	}
	if (factor <= 0) {
		log(QStringLiteral("qet.setImageScale: the factor must be positive"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.setImageScale: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	DiagramImageItem *item = list.at(imageIndex);
	if (item->scaleFactorX() == factor && item->scaleFactorY() == factor) return true;

	// Both axes, one undo step: a script that scales an image means the
	// image, not one axis of it.
	m_project->undoStack()->beginMacro(QObject::tr("Resize an image"));
	m_project->undoStack()->push(new QPropertyUndoCommand(item, "scaleFactorX",
								 QVariant(item->scaleFactorX()), QVariant(factor)));
	m_project->undoStack()->push(new QPropertyUndoCommand(item, "scaleFactorY",
								 QVariant(item->scaleFactorY()), QVariant(factor)));
	m_project->undoStack()->endMacro();
	return true;
}

bool QetScriptApi::setImageRotation(int folioIndex, int imageIndex, double angle)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setImageRotation: project is read-only"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.setImageRotation: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	DiagramImageItem *item = list.at(imageIndex);
	if (item->rotationAngle() == angle) return true;
	auto *cmd = new QPropertyUndoCommand(item, "rotationAngle",
										 QVariant(item->rotationAngle()), QVariant(angle));
	cmd->setText(QObject::tr("Rotate an image"));
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::cropImage
	Show only the rectangle (x, y, width, height) of the image's original,
	in the original's own pixels, as the crop tool does: one undo step,
	the kept region staying where it is on the folio.
	@return false if nothing was cropped: no such image, read-only
	project, or a rectangle that is empty, outside the original, or the
	current crop.
*/
bool QetScriptApi::cropImage(int folioIndex, int imageIndex, int x, int y, int width, int height)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.cropImage: project is read-only"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.cropImage: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	return list.at(imageIndex)->applyCrop(QRect(x, y, width, height));
}

/**
	@brief QetScriptApi::imageCrop
	@return the image's crop rectangle in its original's pixels, as
	{x, y, width, height} like elementGeometry(), or an empty map for no
	such image.
*/
QVariantMap QetScriptApi::imageCrop(int folioIndex, int imageIndex) const
{
	QVariantMap crop;
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) return crop;
	const QRect r = list.at(imageIndex)->cropRect();
	crop.insert(QStringLiteral("x"), r.x());
	crop.insert(QStringLiteral("y"), r.y());
	crop.insert(QStringLiteral("width"), r.width());
	crop.insert(QStringLiteral("height"), r.height());
	return crop;
}

bool QetScriptApi::deleteImage(int folioIndex, int imageIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteImage: project is read-only"));
		return false;
	}
	const QList<DiagramImageItem *> list = sortedImages(folioIndex);
	if (imageIndex < 0 || imageIndex >= list.count()) {
		log(QStringLiteral("qet.deleteImage: folio %1 has %2 image(s), no index %3")
			.arg(folioIndex).arg(list.count()).arg(imageIndex));
		return false;
	}
	Diagram *diagram = built(m_project->folios().at(folioIndex));
	DiagramContent content;
	content.m_images << list.at(imageIndex);
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

/**
	@brief QetScriptApi::elementTextGeometry
	Where one of a symbol's text fields is drawn on the folio, in folio
	coordinates: left, top, right, bottom of the text as shown. A label
	that sits on a wire is visible here, not from x/y alone (x/y are
	relative to the symbol and say nothing about the text's size).
	@return an empty map when the text does not exist
*/
QVariantMap QetScriptApi::elementTextGeometry(int folioIndex, const QString &elementUuid,
											  int textIndex) const
{
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex,
												QStringLiteral("elementTextGeometry"));
	if (!t) return {};
	const QRectF r = t->sceneBoundingRect();
	return {{QStringLiteral("left"), r.left()}, {QStringLiteral("top"), r.top()},
			{QStringLiteral("right"), r.right()}, {QStringLiteral("bottom"), r.bottom()}};
}

/**
	@brief QetScriptApi::addPdfPage
	Render one page of a PDF file to an image and place it, as the "add
	PDF" toolbar action does after its file and page-selection dialogs --
	same QPdfDocument::render() call, same white-background compositing
	for a transparent PDF, same DiagramImageItem/AddGraphicsObjectCommand
	underneath addImage() itself. Only reachable in a build with the
	QtPdf module (Qt >= 6.4); refused with a clear reason otherwise, since
	a missing module or a too-old Qt is a real possibility this project
	ships around (see diagrameventaddpdf.h) rather than something a script
	should read as "no such method".
	@param pageNumber 1-based, as PdfPagesDialog shows it
	@param dpi resolution to render at; the GUI dialog defaults to 150
	@return the new image's index in images(), or -1
*/
int QetScriptApi::addPdfPage(int folioIndex, const QString &pdfPath, int pageNumber,
							 int dpi, double x, double y)
{
#ifndef QET_HAS_QTPDF
	Q_UNUSED(folioIndex) Q_UNUSED(pdfPath) Q_UNUSED(pageNumber)
	Q_UNUSED(dpi) Q_UNUSED(x) Q_UNUSED(y)
	log(QStringLiteral("qet.addPdfPage: this build has no QtPdf module (or Qt < 6.4); "
					   "PDF page import is unavailable"));
	return -1;
#else
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addPdfPage: project is read-only"));
		return -1;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return -1;
	if (dpi <= 0) {
		log(QStringLiteral("qet.addPdfPage: dpi must be positive, got %1").arg(dpi));
		return -1;
	}
	const QFileInfo info(pdfPath);
	if (!info.isFile()) {
		log(QStringLiteral("qet.addPdfPage: '%1' is not a file").arg(pdfPath));
		return -1;
	}

	QPdfDocument document;
	document.load(pdfPath);
	if (document.status() != QPdfDocument::Status::Ready) {
		log(QStringLiteral("qet.addPdfPage: '%1' could not be loaded as a PDF").arg(pdfPath));
		return -1;
	}
	const int pageCount = document.pageCount();
	if (pageNumber < 1 || pageNumber > pageCount) {
		log(QStringLiteral("qet.addPdfPage: '%1' has %2 page(s), no page %3")
			.arg(pdfPath).arg(pageCount).arg(pageNumber));
		return -1;
	}
	const int pageIndex = pageNumber - 1;

	// PDF point = 1/72 inch, same conversion PdfPagesDialog applies.
	const QSizeF pageSize = document.pagePointSize(pageIndex);
	const int pixelWidth = qRound((pageSize.width() / 72.0) * dpi);
	const int pixelHeight = qRound((pageSize.height() / 72.0) * dpi);
	if (pixelWidth <= 0 || pixelHeight <= 0) {
		log(QStringLiteral("qet.addPdfPage: could not determine page %1's size").arg(pageNumber));
		return -1;
	}

	const QImage rendered = document.render(pageIndex, QSize(pixelWidth, pixelHeight));
	if (rendered.isNull()) {
		log(QStringLiteral("qet.addPdfPage: page %1 could not be rendered").arg(pageNumber));
		return -1;
	}

	// A transparent PDF page would otherwise composite onto whatever is
	// under it on the folio, unlike every other placed image.
	QImage background(rendered.size(), QImage::Format_ARGB32_Premultiplied);
	background.fill(Qt::white);
	QPainter painter(&background);
	painter.drawImage(0, 0, rendered);
	painter.end();

	Diagram *diagram = built(diagrams.at(folioIndex));
	auto *item = new DiagramImageItem(QPixmap::fromImage(background));
	diagram->undoStack().push(new AddGraphicsObjectCommand(item, diagram, QPointF(x, y)));
	return sortedImages(folioIndex).indexOf(item);
#endif
}

namespace {
QString textSourceName(DynamicElementTextItem::TextFrom from)
{
	switch (from) {
		case DynamicElementTextItem::ElementInfo:   return QStringLiteral("info");
		case DynamicElementTextItem::CompositeText: return QStringLiteral("composite");
		default:                                    return QStringLiteral("text");
	}
}

const QStringList &elementTextPropertyNames()
{
	static const QStringList n{QStringLiteral("text"), QStringLiteral("source"), QStringLiteral("info"),
		QStringLiteral("composite"), QStringLiteral("frame"), QStringLiteral("size"),
		QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("rotation"), QStringLiteral("width")};
	return n;
}
} // namespace

DynamicElementTextItem *QetScriptApi::findElementText(int folioIndex, const QString &elementUuid,
													  int textIndex, const QString &caller) const
{
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return nullptr;
	const QList<DynamicElementTextItem *> list = element->dynamicTextItems();
	if (textIndex < 0 || textIndex >= list.count()) {
		const_cast<QetScriptApi *>(this)->log(
			QStringLiteral("qet.%1: %2 has %3 text field(s), no index %4")
				.arg(caller, element->name()).arg(list.count()).arg(textIndex));
		return nullptr;
	}
	return list.at(textIndex);
}

QStringList QetScriptApi::elementTexts(int folioIndex, const QString &elementUuid) const
{
	QStringList out;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return out;
	const QList<DynamicElementTextItem *> list = element->dynamicTextItems();
	for (int i = 0 ; i < list.count() ; ++i)
	{
		DynamicElementTextItem *t = list.at(i);
		const QString source = textSourceName(t->textFrom());
		QString what;
		if (t->textFrom() == DynamicElementTextItem::ElementInfo) what = QStringLiteral(" info='%1'").arg(t->infoName());
		else if (t->textFrom() == DynamicElementTextItem::CompositeText) what = QStringLiteral(" composite='%1'").arg(t->compositeText());
		out << QStringLiteral("%1: source=%2%3 shows='%4' at (%5, %6) size=%7")
				.arg(i).arg(source, what, t->toPlainText())
				.arg(t->pos().x()).arg(t->pos().y()).arg(t->font().pointSizeF());
	}
	return out;
}

QString QetScriptApi::elementTextProperty(int folioIndex, const QString &elementUuid,
										  int textIndex, const QString &property) const
{
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex,
												QStringLiteral("elementTextProperty"));
	if (!t) return QString();
	if (property == QLatin1String("text"))      return t->text();
	if (property == QLatin1String("shows"))     return t->toPlainText();
	if (property == QLatin1String("source"))    return textSourceName(t->textFrom());
	if (property == QLatin1String("info"))      return t->infoName();
	if (property == QLatin1String("composite")) return t->compositeText();
	if (property == QLatin1String("frame"))     return t->frame() ? QStringLiteral("true") : QStringLiteral("false");
	if (property == QLatin1String("size"))      return QString::number(t->font().pointSizeF());
	if (property == QLatin1String("x"))         return QString::number(t->pos().x());
	if (property == QLatin1String("y"))         return QString::number(t->pos().y());
	if (property == QLatin1String("rotation"))  return QString::number(t->rotation());
	if (property == QLatin1String("width"))     return QString::number(t->textWidth());
	return QString();
}

/**
	@brief QetScriptApi::addElementText
	Add a text field to a symbol, through AddElementTextCommand as the
	element-texts editor does.
	@param source "text" (value is the string shown), "info" (value is an
	information key such as "label", and the field then follows that key) or
	"composite" (value is a formula)
	@return the field's index in elementTexts(), or -1
*/
int QetScriptApi::addElementText(int folioIndex, const QString &elementUuid,
								 const QString &source, const QString &value,
								 double x, double y)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("addElementText");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return -1;

	auto *item = new DynamicElementTextItem(element);
	if (source == QLatin1String("text")) {
		item->setTextFrom(DynamicElementTextItem::UserText);
		item->setText(value);
	} else if (source == QLatin1String("info")) {
		if (!QETInformation::elementInfoKeys().contains(value)) {
			log(QStringLiteral("qet.%1: '%2' is not an element information key").arg(caller, value));
			delete item;
			return -1;
		}
		item->setTextFrom(DynamicElementTextItem::ElementInfo);
		item->setInfoName(value);
	} else if (source == QLatin1String("composite")) {
		item->setTextFrom(DynamicElementTextItem::CompositeText);
		item->setCompositeText(value);
	} else {
		log(QStringLiteral("qet.%1: unknown source '%2'; expected text, info or composite").arg(caller, source));
		delete item;
		return -1;
	}
	item->setPos(x, y);
	m_project->undoStack()->push(new AddElementTextCommand(element, item));
	return element->dynamicTextItems().indexOf(item);
}

/**
	@brief QetScriptApi::setElementTextProperty
	Change one aspect of a symbol's text field through QPropertyUndoCommand on
	the item's own properties, the way the element-texts editor does.
	Properties: text, source (text|info|composite), info, composite, frame
	(true|false), size (points), x, y (in the element's coordinates),
	rotation, width.
*/
bool QetScriptApi::setElementTextProperty(int folioIndex, const QString &elementUuid,
										  int textIndex, const QString &property,
										  const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setElementTextProperty");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!elementTextPropertyNames().contains(property)) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3")
			.arg(caller, property, elementTextPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex, caller);
	if (!t) return false;

	auto number = [&](double &out, bool positive) {
		bool ok = false;
		out = value.toDouble(&ok);
		if (!ok || (positive && out <= 0)) {
			log(QStringLiteral("qet.%1: '%2' is not a valid %3").arg(caller, value, property));
			return false;
		}
		return true;
	};

	const char *qt_property = nullptr;
	QVariant old_value, new_value;
	double d = 0;

	if (property == QLatin1String("text"))            { qt_property = "text"; old_value = t->text(); new_value = value; }
	else if (property == QLatin1String("info")) {
		if (!QETInformation::elementInfoKeys().contains(value)) {
			log(QStringLiteral("qet.%1: '%2' is not an element information key").arg(caller, value));
			return false;
		}
		qt_property = "infoName"; old_value = t->infoName(); new_value = value;
	}
	else if (property == QLatin1String("composite"))  { qt_property = "compositeText"; old_value = t->compositeText(); new_value = value; }
	else if (property == QLatin1String("source")) {
		DynamicElementTextItem::TextFrom from;
		if (value == QLatin1String("text"))           from = DynamicElementTextItem::UserText;
		else if (value == QLatin1String("info"))      from = DynamicElementTextItem::ElementInfo;
		else if (value == QLatin1String("composite")) from = DynamicElementTextItem::CompositeText;
		else { log(QStringLiteral("qet.%1: unknown source '%2'").arg(caller, value)); return false; }
		qt_property = "textFrom"; old_value = QVariant::fromValue(t->textFrom()); new_value = QVariant::fromValue(from);
	}
	else if (property == QLatin1String("frame")) {
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) {
			log(QStringLiteral("qet.%1: frame is true or false, not '%2'").arg(caller, value));
			return false;
		}
		qt_property = "frame"; old_value = t->frame(); new_value = (v == QLatin1String("true"));
	}
	else if (property == QLatin1String("size")) {
		if (!number(d, true)) return false;
		QFont f = t->font(); f.setPointSizeF(d);
		qt_property = "font"; old_value = t->font(); new_value = f;
	}
	else if (property == QLatin1String("x") || property == QLatin1String("y")) {
		if (!number(d, false)) return false;
		QPointF p = t->pos();
		(property == QLatin1String("x") ? p.rx() : p.ry()) = d;
		qt_property = "pos"; old_value = t->pos(); new_value = p;
	}
	else if (property == QLatin1String("rotation")) { if (!number(d, false)) return false; qt_property = "rotation"; old_value = t->rotation(); new_value = d; }
	else { if (!number(d, false)) return false; qt_property = "textWidth"; old_value = t->textWidth(); new_value = d; }

	if (old_value == new_value) return true;
	auto *cmd = new QPropertyUndoCommand(t, qt_property, old_value, new_value);
	cmd->setText(QObject::tr("Edit element text"));
	m_project->undoStack()->push(cmd);
	return true;
}

bool QetScriptApi::deleteElementText(int folioIndex, const QString &elementUuid, int textIndex)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.deleteElementText: project is read-only"));
		return false;
	}
	DynamicElementTextItem *t = findElementText(folioIndex, elementUuid, textIndex,
												QStringLiteral("deleteElementText"));
	if (!t) return false;
	Diagram *diagram = built(m_project->folios().at(folioIndex));
	DiagramContent content;
	content.m_element_texts << t;
	diagram->undoStack().push(new DeleteQGraphicsItemCommand(diagram, content));
	return true;
}

/**
	@brief QetScriptApi::placeElementTexts
	Place the texts of symbols -- the label and the notes beside it -- as
	one block at one of nine points around each symbol, as Edit > Place
	symbol texts does for the selection (SymbolTextPlacement): left of the
	symbol the lines are aligned right, right of it left, else centred.
	@param elementUuids : the symbols, all on folio @a folioIndex
	@param where : top-left, top, top-right, left, center, right,
	bottom-left, bottom or bottom-right
	@return true when the texts of at least one symbol were placed, in
	one undo step
*/
bool QetScriptApi::placeElementTexts(int folioIndex, const QStringList &elementUuids,
				     const QString &where)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.placeElementTexts: project is read-only"));
		return false;
	}
	static const QHash<QString, Qt::Alignment> points {
		{QStringLiteral("top-left"),     Qt::AlignLeft    | Qt::AlignTop},
		{QStringLiteral("top"),          Qt::AlignHCenter | Qt::AlignTop},
		{QStringLiteral("top-right"),    Qt::AlignRight   | Qt::AlignTop},
		{QStringLiteral("left"),         Qt::AlignLeft    | Qt::AlignVCenter},
		{QStringLiteral("center"),       Qt::AlignCenter},
		{QStringLiteral("right"),        Qt::AlignRight   | Qt::AlignVCenter},
		{QStringLiteral("bottom-left"),  Qt::AlignLeft    | Qt::AlignBottom},
		{QStringLiteral("bottom"),       Qt::AlignHCenter | Qt::AlignBottom},
		{QStringLiteral("bottom-right"), Qt::AlignRight   | Qt::AlignBottom}};
	if (!points.contains(where)) {
		log(QStringLiteral("qet.placeElementTexts: unknown point '%1'").arg(where));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.placeElementTexts: no folio %1").arg(folioIndex));
		return false;
	}
		//The folio's symbols looked up once, not once per uuid
	QHash<QString, Element *> on_folio;
	const DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Element *elmt : std::as_const(content.m_elements))
		on_folio.insert(elmt->uuid().toString(), elmt);
	QList<Element *> elements;
	for (const QString &uuid : elementUuids) {
		Element *element = on_folio.value(uuid);
		if (!element) {
			log(QStringLiteral("qet.placeElementTexts: no symbol %1 on folio %2")
				.arg(uuid).arg(folioIndex));
			return false;
		}
		elements << element;
	}
	QUndoCommand *cmd = SymbolTextPlacement::place(elements, points.value(where));
	if (!cmd) {
		log(QStringLiteral("qet.placeElementTexts: none of the symbols has a text"));
		return false;
	}
	built(m_project->folios().at(folioIndex))->undoStack().push(cmd);
	return true;
}

/**
	@brief QetScriptApi::useElementAutoNum
	Make an element numbering context the project's current one, as choosing
	it in the auto-numbering panel does. An empty name clears the selection.
*/
bool QetScriptApi::useElementAutoNum(const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.useElementAutoNum: project is read-only"));
		return false;
	}
	if (!name.isEmpty() && !m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.useElementAutoNum: no element auto-numbering named '%1'").arg(name));
		return false;
	}
	m_project->setCurrrentElementAutonum(name);
	return true;
}

/**
	@brief QetScriptApi::numberElement
	Give one element its label from the current element numbering context,
	through Element::setUpFormula() -- the call the "add element" tool makes
	right after placing one.

	Refused where setUpFormula() would do nothing, rather than reporting
	success: a slave or a report takes its label from its master, a
	conductor definition labels a wire rather than naming an item, and
	with no current context there is no formula to apply.
*/
bool QetScriptApi::numberElement(int folioIndex, const QString &elementUuid)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("numberElement");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;
	if (!element->takesSchemeNumber()) {
		log(QStringLiteral("qet.%1: a slave, a report or a conductor definition takes no number from a scheme").arg(caller));
		return false;
	}
	if (m_project->elementAutoNumCurrentFormula().isEmpty()) {
		log(QStringLiteral("qet.%1: no element auto-numbering is selected (see useElementAutoNum)").arg(caller));
		return false;
	}

	// setUpFormula() writes the label straight into the element's
	// information and pushes only the counter's advance onto the undo stack.
	// For a new element that is fine -- undoing the placement removes it --
	// but for one already on the folio, one undo rolled the counter back and
	// left the label behind (measured: c3 stayed "K3" while the counter went
	// back to expecting K3), so the next numbering would repeat a label the
	// counter had forgotten. So take the label it computed, put the
	// information back, and push the change as a command of its own inside
	// the same macro as the counter, making both one step.
	const DiagramContext old_info = element->elementInformations();
	QUndoStack *stack = m_project->undoStack();
	stack->beginMacro(QObject::tr("Automatically number an element"));
	element->setUpFormula(true);
	const DiagramContext new_info = element->elementInformations();
	if (new_info.value(QETInformation::ELMT_LABEL) == old_info.value(QETInformation::ELMT_LABEL)
		&& new_info.value(QStringLiteral("formula")) == old_info.value(QStringLiteral("formula"))
		&& new_info.value(QETInformation::ELMT_FORMULA_ID) == old_info.value(QETInformation::ELMT_FORMULA_ID)) {
		stack->endMacro();
		return false;
	}
	element->setElementInformations(old_info);
	stack->push(new ChangeElementInformationCommand(element, old_info, new_info));
	stack->endMacro();
	return true;
}

/**
	@brief QetScriptApi::renumberElementAutoNum
	Number again, from the first number, the elements following the
	element auto-numbering @p name, in folio and position order, as the
	"Renumber" button of the project's numberings does. Undoable, one
	step.

	An element whose label is frozen is left as it is, and its label is
	not given to another element.
	@return how many elements were left as they are because their label
	is frozen, -1 if there is no such numbering or the project is read-only
*/
int QetScriptApi::renumberElementAutoNum(const QString &name)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("renumberElementAutoNum");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	if (!m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.%1: no element auto-numbering named '%2'").arg(caller, name));
		return -1;
	}
	QVector<Element *> frozen;
	if (auto *cmd = ElementAutoNumSchemeCommand::renumber(
				m_project, name, &frozen,
				QObject::tr("Renumber elements (%1)").arg(name))) {
		m_project->undoStack()->push(cmd);
	}
	return static_cast<int>(frozen.size());
}

/**
	@brief QetScriptApi::freeElementNumbers
	The numbers an element which follows an element auto-numbering may be
	given by hand with assignElementNumber(): from 1 to a few past the
	highest in use, those no other element of the numbering carries and which
	would not give it the label of another element. Empty if the element
	follows no auto-numbering, or one whose numbers are not a single sequence
	(a folio number, a cycle or letters in the definition).
*/
QVariantList QetScriptApi::freeElementNumbers(int folioIndex, const QString &elementUuid)
{
	QVariantList list;
	if (!m_project) return list;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return list;
	const QString title = m_project->elementAutoNumTitle(
				QUuid(element->elementInformations().value(QETInformation::ELMT_FORMULA_ID).toString()));
	for (int n : ElementAutoNumSchemeCommand::freeNumbers(m_project, title, element)) {
		list << n;
	}
	return list;
}

/**
	@brief QetScriptApi::assignElementNumber
	Give an element which follows an element auto-numbering the number
	@p number of it, which must be free (see freeElementNumbers()): its label
	is the formula worked out with that number and it keeps following the
	numbering. If the counter of the numbering is at or below @p number it
	moves past it. Undoable, one step.
*/
bool QetScriptApi::assignElementNumber(int folioIndex, const QString &elementUuid, int number)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("assignElementNumber");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	QString problem;
	auto *cmd = ElementAutoNumSchemeCommand::assignNumber(m_project, element, number, &problem);
	if (!cmd) {
		log(QStringLiteral("qet.%1: %2").arg(caller, problem));
		return false;
	}
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::assignElementAutoNum
	Make an element follow the element auto-numbering @p name: it gets
	the formula and the next number of that numbering, which moves on.
	The same command as picking the numbering in the element's
	information window. Undoable, one step.

	The element is left alone, and false returned, when it follows that
	numbering already, is a slave or a report, or when something would be
	lost: a frozen label, or a formula it follows or holds already, unless
	@p overwrite is true. A label typed by hand, with no formula, is
	replaced.
*/
bool QetScriptApi::assignElementAutoNum(const QString &name, int folioIndex,
										const QString &elementUuid, bool overwrite)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("assignElementAutoNum");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!m_project->elementAutoNum().contains(name)) {
		log(QStringLiteral("qet.%1: no element auto-numbering named '%2'").arg(caller, name));
		return false;
	}
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return false;

	auto *cmd = ElementAutoNumSchemeCommand::assign(m_project, name, {element}, overwrite);
	if (!cmd) {
		log(QStringLiteral("qet.%1: the element was left as it is").arg(caller));
		return false;
	}
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::duplicateElements
	Copy elements, and the conductors between them, to another place.

	Mirrors DiagramView::copy() and DiagramView::paste(): the copy is
	Diagram::toXml(false, true) of the diagram's @em selection, so the named
	elements are selected for the moment and the previous selection restored
	before returning; the paste is Diagram::fromXml() at the position,
	followed by one PasteDiagramCommand so it is a single undo step.

	As for a paste in the editor, the copies of elements which follow an
	element numbering get the next numbers of it (the preference "number
	pasted elements"), and the numbering moves on; undoing gives them back.
	@return the uuids of the new elements, or an empty list on failure
*/
QStringList QetScriptApi::duplicateElements(int fromFolioIndex, const QStringList &elementUuids,
											int toFolioIndex, double x, double y)
{
	QStringList created;
	if (!m_project) return created;
	const QString caller = QStringLiteral("duplicateElements");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return created;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (fromFolioIndex < 0 || fromFolioIndex >= diagrams.count()
		|| toFolioIndex < 0 || toFolioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.%1: folio index out of range").arg(caller));
		return created;
	}
	if (elementUuids.isEmpty()) {
		log(QStringLiteral("qet.%1: no elements named").arg(caller));
		return created;
	}
	Diagram *source = built(diagrams.at(fromFolioIndex));
	Diagram *target = built(diagrams.at(toFolioIndex));

	QList<Element *> chosen;
	for (const QString &uuid : elementUuids) {
		Element *e = findElement(fromFolioIndex, uuid);
		if (!e) {
			log(QStringLiteral("qet.%1: no element %2 on folio %3").arg(caller, uuid).arg(fromFolioIndex));
			return created;
		}
		chosen << e;
	}

	// Copying works on the selection, so borrow it and give it back.
	const QList<QGraphicsItem *> previous = source->selectedItems();
	source->clearSelection();
	for (Element *e : std::as_const(chosen)) e->setSelected(true);
	const QDomDocument document = source->toXml(false, true);
	source->clearSelection();
	for (QGraphicsItem *item : previous) item->setSelected(true);

	DiagramContent pasted;
	QDomDocument copy = document;
	target->fromXml(copy, QPointF(x, y), false, &pasted);
	if (!pasted.count()) {
		log(QStringLiteral("qet.%1: nothing was pasted").arg(caller));
		return created;
	}
	target->clearSelection();
	target->undoStack().push(new PasteDiagramCommand(target, pasted));

	// The pasted list comes back in the scene's order, not the order the
	// caller asked in: requesting the elements at x = 700, 100, 900 returned
	// the copies of 100, 700, 900. A caller pairing copies with sources by
	// index would be wired to the wrong ones with no error. A paste is a pure
	// translation, so sorting sources and copies by position pairs them
	// correctly, and the result can be returned in the request's order.
	auto by_position = [](Element *a, Element *b) {
		const QPointF pa = a->pos(), pb = b->pos();
		if (pa.y() != pb.y()) return pa.y() < pb.y();
		return pa.x() < pb.x();
	};
	QList<Element *> sources_sorted = chosen;
	std::stable_sort(sources_sorted.begin(), sources_sorted.end(), by_position);
	QList<Element *> copies_sorted = pasted.m_elements;
	std::stable_sort(copies_sorted.begin(), copies_sorted.end(), by_position);
	if (copies_sorted.count() != sources_sorted.count()) {
		// A paste that produced a different number of elements than were
		// copied cannot be paired, and a wrong pairing is worse than none.
		log(QStringLiteral("qet.%1: %2 element(s) were copied but %3 pasted; "
						   "cannot say which copy is which").arg(caller)
			.arg(sources_sorted.count()).arg(copies_sorted.count()));
		for (Element *e : std::as_const(copies_sorted)) created << e->uuid().toString();
		return created;
	}
	for (Element *source_element : std::as_const(chosen)) {
		created << copies_sorted.at(sources_sorted.indexOf(source_element))->uuid().toString();
	}
	return created;
}

bool QetScriptApi::setProjectTitle(const QString &title)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setProjectTitle: project is read-only"));
		return false;
	}
	m_project->setTitle(title);
	return m_project->title() == title;
}

namespace {
const QStringList &folioBorderNames()
{
	static const QStringList n{QStringLiteral("columns"), QStringLiteral("column-width"),
		QStringLiteral("display-columns"), QStringLiteral("rows"), QStringLiteral("row-height"),
		QStringLiteral("display-rows")};
	return n;
}
} // namespace

QString QetScriptApi::folioBorder(int folioIndex, const QString &property) const
{
	if (!m_project) return QString();
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
	const BorderProperties b = diagrams.at(folioIndex)->border_and_titleblock.exportBorder();
	if (property == QLatin1String("columns"))         return QString::number(b.columns_count);
	if (property == QLatin1String("column-width"))    return QString::number(b.columns_width);
	if (property == QLatin1String("display-columns")) return b.display_columns ? QStringLiteral("true") : QStringLiteral("false");
	if (property == QLatin1String("rows"))            return QString::number(b.rows_count);
	if (property == QLatin1String("row-height"))      return QString::number(b.rows_height);
	if (property == QLatin1String("display-rows"))    return b.display_rows ? QStringLiteral("true") : QStringLiteral("false");
	const QRectF r = diagrams.at(folioIndex)->border_and_titleblock.borderAndTitleBlockRect();
	if (property == QLatin1String("width"))           return QString::number(r.width());
	if (property == QLatin1String("height"))          return QString::number(r.height());
	return QString();
}

namespace {
/// The sheets "preset" knows, by the name it takes before -portrait or
/// -landscape. Tabloid and ledger are the same 11 x 17 in sheet.
const QList<QPair<QString, QPageSize::PageSizeId>> &folioPaper()
{
	static const QList<QPair<QString, QPageSize::PageSizeId>> p{
		{QStringLiteral("a0"), QPageSize::A0}, {QStringLiteral("a1"), QPageSize::A1},
		{QStringLiteral("a2"), QPageSize::A2}, {QStringLiteral("a3"), QPageSize::A3},
		{QStringLiteral("a4"), QPageSize::A4}, {QStringLiteral("a5"), QPageSize::A5},
		{QStringLiteral("letter"), QPageSize::Letter}, {QStringLiteral("legal"), QPageSize::Legal},
		{QStringLiteral("tabloid"), QPageSize::Tabloid}, {QStringLiteral("ledger"), QPageSize::Tabloid}};
	return p;
}

/**
	The count (1-99) and whole size (20-200) of cells that fill @p available
	without going over it. Any fill within two units of it will do -- a PDF
	export rounds a page that close to a standard sheet up to the sheet
	(QPageSize's fuzzy match allows 3 pt, and two units are 1.5 pt) -- and
	among those the size nearest @p current wins, so the grid keeps the
	look it had rather than turning into nine huge columns that happen to
	divide the sheet exactly. Failing that, the fullest fill. False if not
	even one cell of the smallest size fits.
*/
bool fitCells(qreal available, qreal current, int &count, qreal &size)
{
	constexpr qreal slack = 2.0;
	int best_n = 0, best_s = 0, best_fill = 0;
	bool best_close = false;
	for (int s = 20; s <= 200; ++s) {
		const int n = qMin(99, int(std::floor(available / s + 1e-9)));
		if (n < 1) continue;
		const int fill = n * s;
		const bool close = fill >= available - slack;
		bool better;
		if (close != best_close)
			better = close;
		else if (close && qAbs(s - current) != qAbs(best_s - current))
			better = qAbs(s - current) < qAbs(best_s - current);
		else
			better = fill > best_fill;
		if (!best_n || better) {
			best_n = n;
			best_s = s;
			best_fill = fill;
			best_close = close;
		}
	}
	if (!best_n) return false;
	count = best_n;
	size = best_s;
	return true;
}
} // namespace

/**
	@brief QetScriptApi::folioPresets
	The values setFolioBorder() takes for "preset".
*/
QStringList QetScriptApi::folioPresets() const
{
	QStringList names;
	for (const auto &paper : folioPaper())
		names << paper.first + QStringLiteral("-portrait")
			  << paper.first + QStringLiteral("-landscape");
	return names;
}

/**
	@brief QetScriptApi::houseStyle
	This installation's drawing conventions (grid, flow direction, routing,
	tagging, grouping, ...), as free text the user wrote once. Empty when
	nobody has set any. Not project-scoped: the same text for every
	project this QElectroTech opens, same as liveAssistantEnabled().
	@return the text
*/
QString QetScriptApi::houseStyle() const
{
	return QetSettings::houseStyle();
}

/**
	@brief QetScriptApi::setHouseStyle
	Write the installation's drawing conventions. Always succeeds (a plain
	setting, not project data, so there is nothing here to refuse); @return
	is for a consistent call shape with the rest of the API.
	@param text
*/
bool QetScriptApi::setHouseStyle(const QString &text)
{
	QetSettings::setHouseStyle(text);
		//qet-assistant.json carries it: an assistant reading the file
		//now must see the new text, not the one from the last start
	AssistantInfo::refresh();
	return true;
}

/**
	@brief QetScriptApi::setFolioBorder
	Change one field of a folio's frame through ChangeBorderCommand, as the
	folio properties panel does. Counts are whole numbers from 1 to 99 and
	sizes are from 1 to 1000. The panel's own upper limits are 99 and 1000;
	its lower limit is 0, which is deliberately not offered -- a grid with
	no columns, or columns of no width, has no use here and 0 was not
	tested, so it is left refused rather than assumed safe. The extremes
	that are offered (99 x 99 cells, widths from 1 to 1000) were exported to
	PNG and did not hang or crash.

	"preset" sets all four at once for a sheet of paper, as one command:
	see the class comment.
*/
bool QetScriptApi::setFolioBorder(int folioIndex, const QString &property, const QString &value)
{
	if (!m_project) return false;
	const QString caller = QStringLiteral("setFolioBorder");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return false;
	}
	if (!folioBorderNames().contains(property) && property != QLatin1String("preset")) {
		log(QStringLiteral("qet.%1: unknown property '%2'; expected one of %3, preset")
			.arg(caller, property, folioBorderNames().join(QStringLiteral(", "))));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = diagrams.at(folioIndex);

	const BorderProperties old_b = diagram->border_and_titleblock.exportBorder();
	BorderProperties new_b = old_b;
	bool ok = false;
	if (property == QLatin1String("preset")) {
		const QString v = value.toLower();
		const int dash = v.lastIndexOf(QLatin1Char('-'));
		const QString orientation = v.mid(dash + 1);
		bool known = dash > 0 && (orientation == QLatin1String("portrait")
								  || orientation == QLatin1String("landscape"));
		QSizeF mm;
		if (known) {
			known = false;
			for (const auto &paper : folioPaper()) {
				if (paper.first != v.left(dash)) continue;
				mm = QPageSize(paper.second).size(QPageSize::Millimeter);
				known = true;
			}
		}
		if (!known) {
			log(QStringLiteral("qet.%1: unknown preset '%2'; expected one of %3")
				.arg(caller, value, folioPresets().join(QStringLiteral(", "))));
			return false;
		}
		if ((orientation == QLatin1String("landscape")) != (mm.width() > mm.height()))
			mm.transpose();
		// Scene units are pixels at 96 per inch, as the PDF export draws
		// them; the export adds one for the frame's own line.
		const qreal page_w = std::floor(mm.width()  / 25.4 * 96.0 + 1e-6) - 1;
		const qreal page_h = std::floor(mm.height() / 25.4 * 96.0 + 1e-6) - 1;
		// Whatever is not columns or rows -- the headers, and the title
		// block on whichever edge it sits -- measured rather than assumed,
		// since it depends on the template.
		const QRectF r = diagram->border_and_titleblock.borderAndTitleBlockRect();
		const qreal extra_w = r.width()  - old_b.columns_count * old_b.columns_width;
		const qreal extra_h = r.height() - old_b.rows_count * old_b.rows_height;
		if (!fitCells(page_w - extra_w, old_b.columns_width, new_b.columns_count, new_b.columns_width)
			|| !fitCells(page_h - extra_h, old_b.rows_height, new_b.rows_count, new_b.rows_height)) {
			log(QStringLiteral("qet.%1: preset '%2' leaves no room for a column or a row "
							   "beside this folio's title block").arg(caller, value));
			return false;
		}
	} else if (property == QLatin1String("columns") || property == QLatin1String("rows")) {
		const int n = value.toInt(&ok);
		if (!ok || n < 1 || n > 99) {
			log(QStringLiteral("qet.%1: %2 must be a whole number from 1 to 99, not '%3'").arg(caller, property, value));
			return false;
		}
		(property == QLatin1String("columns") ? new_b.columns_count : new_b.rows_count) = n;
	} else if (property == QLatin1String("column-width") || property == QLatin1String("row-height")) {
		const double d = value.toDouble(&ok);
		if (!ok || d < 1 || d > 1000) {
			log(QStringLiteral("qet.%1: %2 must be a number from 1 to 1000, not '%3'").arg(caller, property, value));
			return false;
		}
		(property == QLatin1String("column-width") ? new_b.columns_width : new_b.rows_height) = d;
	} else {
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) {
			log(QStringLiteral("qet.%1: %2 is true or false, not '%3'").arg(caller, property, value));
			return false;
		}
		(property == QLatin1String("display-columns") ? new_b.display_columns : new_b.display_rows) = (v == QLatin1String("true"));
	}
	if (new_b == old_b) return true;
	m_project->undoStack()->push(new ChangeBorderCommand(diagram, old_b, new_b));
	return true;
}

/**
	@brief QetScriptApi::conductorDefault
	One property of the conductor defaults: a folio's (what its new
	conductors start from, and where "one text per potential" lives), or
	with folioIndex -1, the project's, which each new folio copies.
	Empty if the folio or the property does not exist.
*/
QString QetScriptApi::conductorDefault(int folioIndex, const QString &property) const
{
	if (!m_project) return QString();
	ConductorProperties p;
	if (folioIndex == -1) {
		p = m_project->defaultConductorProperties();
	} else {
		const QList<Diagram *> diagrams = m_project->folios();
		if (folioIndex < 0 || folioIndex >= diagrams.count()) return QString();
		p = diagrams.at(folioIndex)->defaultConductorProperties;
	}
	if (property == QLatin1String("onetextperfolio"))
		return p.m_one_text_per_folio ? QStringLiteral("true") : QStringLiteral("false");
	return conductorPropertyValue(p, property);
}

/**
	@brief QetScriptApi::setConductorDefault
	Set one property of the conductor defaults, under the names
	setConductorProperty() takes plus "onetextperfolio" (true/false: one
	number per potential on each folio). Like the Folio properties and
	Project properties dialogs, this is not on the undo stack: neither
	dialog has an undo command for it.
*/
bool QetScriptApi::setConductorDefault(int folioIndex, const QString &property, const QString &value)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setConductorDefault: project is read-only"));
		return false;
	}
	Diagram *diagram = nullptr;
	if (folioIndex != -1) {
		const QList<Diagram *> diagrams = m_project->folios();
		if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
		diagram = diagrams.at(folioIndex);
	}
	const ConductorProperties old_p = diagram ? diagram->defaultConductorProperties
											  : m_project->defaultConductorProperties();
	ConductorProperties new_p = old_p;
	if (property == QLatin1String("onetextperfolio")) {
		const QString v = value.toLower();
		if (v != QLatin1String("true") && v != QLatin1String("false")) {
			log(QStringLiteral("qet.setConductorDefault: onetextperfolio is true or false, not '%1'").arg(value));
			return false;
		}
		new_p.m_one_text_per_folio = (v == QLatin1String("true"));
	} else if (!setConductorPropertyValue(new_p, property, value)) {
		log(QStringLiteral("qet.setConductorDefault: cannot set '%1' to '%2'; properties are onetextperfolio, %3")
			.arg(property, value, conductorPropertyNames().join(QStringLiteral(", "))));
		return false;
	}
	if (new_p == old_p) return true;

	if (!diagram) {
		m_project->setDefaultConductorProperties(new_p);
		return true;
	}
	diagram->defaultConductorProperties = new_p;
	diagram->queueValuesStore();
	// Show or hide the conductor texts now, as the Folio properties dialog
	// does (DiagramPropertiesDialog), or an export later in this run would
	// draw them as they were.
	if (new_p.m_one_text_per_folio != old_p.m_one_text_per_folio)
	{
		const QList<Conductor *> conductor_list = diagram->conductors();
		for (Conductor *c : conductor_list)
			c->updateTextVisibility();
		for (Conductor *c : conductor_list)
			c->calculateTextItemPosition();
	}
	return true;
}

/**
	@brief QetScriptApi::elementGeometry
	Where an element is: x and y are its origin (what setElementPosition()
	sets), rotation is in degrees, and left/top/right/bottom are the box it
	occupies on the folio, its drawn extent rather than its origin -- which
	differs from it by the hotspot and, for a rotated element, is the
	rotated extent. Empty if the element is not found.
*/
QVariantMap QetScriptApi::elementGeometry(int folioIndex, const QString &elementUuid) const
{
	QVariantMap g;
	Element *element = findElement(folioIndex, elementUuid);
	if (!element) return g;
	const QRectF box = element->sceneBoundingRect();
	g.insert(QStringLiteral("x"), element->pos().x());
	g.insert(QStringLiteral("y"), element->pos().y());
	g.insert(QStringLiteral("rotation"), element->rotation());
	g.insert(QStringLiteral("left"), box.left());
	g.insert(QStringLiteral("top"), box.top());
	g.insert(QStringLiteral("right"), box.right());
	g.insert(QStringLiteral("bottom"), box.bottom());
	return g;
}

/**
	@brief QetScriptApi::terminalPosition
	Where a wire docks on terminal @p terminalIndex of the element, in folio
	coordinates (Terminal::dockConductor(), the point conductorSegments()
	and conductorPath() start or end at), and which way the terminal sends
	its wire on the folio, the element's rotation included: "n", "e", "s"
	or "w". Two terminals facing each other are joined by a straight wire
	exactly when their x (n/s) or y (e/w) are equal, which is what a
	script needs to place a symbol in line with another before wiring it.
	Empty if the element or terminal is not found.
*/
QVariantMap QetScriptApi::terminalPosition(int folioIndex, const QString &elementUuid,
										   int terminalIndex) const
{
	// const_cast: findTerminal logs, and log() writes to stderr, which is
	// not a const operation on this object. The lookup itself changes
	// nothing.
	auto *self = const_cast<QetScriptApi *>(this);
	Terminal *terminal = self->findTerminal(folioIndex, elementUuid, terminalIndex,
											QStringLiteral("terminalPosition"));
	if (!terminal) return {};
	const QPointF p = terminal->dockConductor();
	static const char *const facing[] = {"n", "e", "s", "w"};
	const int o = static_cast<int>(terminal->orientation());
	QVariantMap m;
	m.insert(QStringLiteral("x"), p.x());
	m.insert(QStringLiteral("y"), p.y());
	m.insert(QStringLiteral("facing"),
			 QString::fromLatin1(o >= 0 && o < 4 ? facing[o] : "?"));
	return m;
}

/**
	@brief QetScriptApi::conductorPath
	The drawn path of the conductor carrying @p conductorUuid on the folio,
	as a list of {x, y} points in folio coordinates: the first is where it
	docks on its first terminal (conductorEnds()[0]), the last where it
	docks on its second, and every point between is a corner or a segment
	end. The same points conductorSegments() lists, but for any conductor
	-- conductorSegments() names one by a terminal and so refuses a
	terminal that carries two. Empty if there is no such conductor.
*/
QVariantList QetScriptApi::conductorPath(int folioIndex, const QString &conductorUuid) const
{
	if (!m_project) return {};
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return {};
	const QUuid wanted(conductorUuid);
	if (wanted.isNull()) return {};

	DiagramContent content(built(diagrams.at(folioIndex)), false);
	for (Conductor *c : content.conductors(DiagramContent::AnyConductor)) {
		if (c->uuid() != wanted) continue;
		QVariantList points;
		auto add = [&points](const QPointF &p) {
			QVariantMap m;
			m.insert(QStringLiteral("x"), p.x());
			m.insert(QStringLiteral("y"), p.y());
			points << m;
		};
		const QList<ConductorSegment *> segs = c->segmentsList();
		for (int i = 0; i < segs.count(); ++i) {
			if (i == 0) add(c->mapToScene(segs.at(i)->firstPoint()));
			add(c->mapToScene(segs.at(i)->secondPoint()));
		}
		return points;
	}
	return {};
}

/**
	@brief QetScriptApi::insertFolio
	Add a folio at a position (0 is first, folioCount() is last) through
	QETProject::addNewDiagram(pos) -- undoable. The position is checked
	here: QETProject::addDiagram() hands it straight to QList::insert(),
	which is undefined past the end.
	@return the new folio's index, or -1
*/
int QetScriptApi::insertFolio(int position)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.insertFolio: project is read-only"));
		return -1;
	}
	if (position < 0 || position > m_project->folios().count()) {
		log(QStringLiteral("qet.insertFolio: position %1 is outside 0..%2")
			.arg(position).arg(m_project->folios().count()));
		return -1;
	}
	Diagram *diagram = m_project->addNewDiagram(position);
	if (!diagram) return -1;
	return m_project->folios().indexOf(diagram);
}

/**
	@brief QetScriptApi::titleBlockTemplates
	Every title block template this project can use right now (embedded)
	or could embed and then use (common, company, custom), each name
	suffixed with which. A name can appear more than once, under different
	sources -- embedding does not remove it from where it came from, and a
	project can have its own embedded copy of a name the common collection
	also has, which then shadows it (Diagram::setTitleBlockTemplate() only
	ever looks in the embedded one).
*/
QStringList QetScriptApi::titleBlockTemplates() const
{
	QStringList list;
	if (!m_project) return list;
	auto describe = [&list](TitleBlockTemplatesCollection *c, const QString &source) {
		if (!c) return;
		const QStringList names = c->templates();
		for (const QString &n : names) {
			list << QStringLiteral("%1 (%2)").arg(n, source);
		}
	};
	describe(m_project->embeddedTitleBlockTemplatesCollection(), QStringLiteral("embedded"));
	describe(QETApp::commonTitleBlockTemplatesCollection(), QStringLiteral("common"));
	describe(QETApp::companyTitleBlockTemplatesCollection(), QStringLiteral("company"));
	describe(QETApp::customTitleBlockTemplatesCollection(), QStringLiteral("custom"));
	return list;
}

/**
	@brief QetScriptApi::embedTitleBlockTemplate
	Copy a template's XML into the project's own embedded collection, from
	the first of common/company/custom that has it -- the same
	get/setTemplateXmlDescription() round trip the template editor itself
	uses to save one, not scripting-specific code. A no-op, reporting
	success, if the project already has an embedded copy of that name: the
	embedded one is what Diagram::setTitleBlockTemplate() will use either
	way, so re-embedding would only discard a project-specific edit to it
	for no reason.
*/
bool QetScriptApi::embedTitleBlockTemplate(const QString &name)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.embedTitleBlockTemplate: project is read-only"));
		return false;
	}
	if (name.isEmpty()) {
		log(QStringLiteral("qet.embedTitleBlockTemplate: empty name"));
		return false;
	}
	auto *embedded = m_project->embeddedTitleBlockTemplatesCollection();
	if (embedded->templates().contains(name)) return true;

	const QList<TitleBlockTemplatesCollection *> sources{
		QETApp::commonTitleBlockTemplatesCollection(),
		QETApp::companyTitleBlockTemplatesCollection(),
		QETApp::customTitleBlockTemplatesCollection()};
	for (TitleBlockTemplatesCollection *source : sources)
	{
		if (!source || !source->templates().contains(name)) continue;
		const QDomElement xml = source->getTemplateXmlDescription(name);
		if (xml.isNull()) continue;
		return embedded->setTemplateXmlDescription(name, xml);
	}
	log(QStringLiteral("qet.embedTitleBlockTemplate: no collection has a template named '%1'").arg(name));
	return false;
}

int QetScriptApi::addFolio()
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.addFolio: project is read-only"));
		return -1;
	}
	Diagram *diagram = m_project->addNewDiagram();
	if (!diagram) return -1;
	return m_project->folios().indexOf(diagram);
}

bool QetScriptApi::setFolioTitle(int folioIndex, const QString &title)
{
	if (!m_project) return false;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.setFolioTitle: project is read-only"));
		return false;
	}
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return false;
	Diagram *diagram = diagrams.at(folioIndex);

	// The folio title is one field of the title block properties, so it
	// changes the way the title block dialog changes it: read the whole
	// struct, set one member, push the command with both versions.
	const TitleBlockProperties old_properties = diagram->border_and_titleblock.exportTitleBlock();
	if (old_properties.title == title) return true;
	TitleBlockProperties new_properties = old_properties;
	new_properties.title = title;

	auto *cmd = new ChangeTitleBlockCommand(diagram, old_properties, new_properties);
	m_project->undoStack()->push(cmd);
	return true;
}

/**
	@brief QetScriptApi::setUndoGrouped
	Set by QetScripting::runOnProject() while the whole run is one undo
	macro. QUndoStack cannot undo or redo inside a macro: it prints a
	warning and does nothing, so undo() and redo() say so instead.
*/
void QetScriptApi::setUndoGrouped(bool grouped)
{
	m_undo_grouped = grouped;
}

bool QetScriptApi::undo()
{
	if (m_undo_grouped) {
		log(QStringLiteral("qet.undo: not available here -- this run is one "
				   "undo step; press Ctrl+Z after it to undo it"));
		return false;
	}
	if (!m_project || !m_project->undoStack()->canUndo()) return false;
	m_project->undoStack()->undo();
	return true;
}

bool QetScriptApi::redo()
{
	if (m_undo_grouped) {
		log(QStringLiteral("qet.redo: not available while this run is one undo step"));
		return false;
	}
	if (!m_project || !m_project->undoStack()->canRedo()) return false;
	m_project->undoStack()->redo();
	return true;
}

bool QetScriptApi::canUndo() const
{
	return m_project && m_project->undoStack()->canUndo();
}

bool QetScriptApi::canRedo() const
{
	return m_project && m_project->undoStack()->canRedo();
}

/**
	@brief QetScriptApi::searchAndReplace
	Find and replace a pattern within one text field, across every folio,
	as a single undo step -- the project-wide, single-action counterpart
	to reading a value with elementInfo()/conductorProperty()/
	textContent(), computing a new one in the script itself, and writing
	it back one item at a time (each of those pushes its own undo step; a
	JS loop doing that across hundreds of items would leave hundreds of
	entries on the undo stack instead of one).

	This is NOT QET's own "Search and replace" panel, whose replace model
	is a batch overwrite-with-sentinel template (each field left empty
	keeps the original, a magic string clears it, anything else replaces
	it outright) built for picking items from a tree interactively -- a
	poor fit for a script, which can already express "which items"
	precisely without a GUI tree. This does what the name plainly says
	instead: an actual substring or regex replace within the field's
	current value, changing only the items where the pattern is found.

	@param kind "element_info" (field is an information key, e.g.
	"label"), "conductor" (field is one of setConductorProperty()'s
	property names -- replacing on one conductor of a potential updates
	the whole potential, the same as setConductorProperty() always does),
	or "text" (independent texts; field is ignored)
	@param field the information key or conductor property; ignored for
	"text"
	@param pattern the text (or, if useRegex, the regular expression) to
	search for; never matches an empty field, so nothing already blank
	is ever touched
	@param replacement the replacement text; with useRegex, \1 etc. in
	it refer to pattern's capturing groups, the same as
	QString::replace(QRegularExpression, QString)
	@return the number of items actually changed, or -1 on a usage error
	(nothing was touched)
*/
int QetScriptApi::searchAndReplace(const QString &kind, const QString &field,
								   const QString &pattern, const QString &replacement,
								   bool useRegex, bool caseSensitive)
{
	if (!m_project) return -1;
	const QString caller = QStringLiteral("searchAndReplace");
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.%1: project is read-only").arg(caller));
		return -1;
	}
	if (pattern.isEmpty()) {
		log(QStringLiteral("qet.%1: pattern must not be empty").arg(caller));
		return -1;
	}
	if (kind != QLatin1String("element_info") && kind != QLatin1String("conductor")
		&& kind != QLatin1String("text"))
	{
		log(QStringLiteral("qet.%1: unknown kind '%2'; expected element_info, "
						   "conductor or text").arg(caller, kind));
		return -1;
	}
	if (kind == QLatin1String("element_info") && field.isEmpty()) {
		log(QStringLiteral("qet.%1: element_info needs a field (information key)").arg(caller));
		return -1;
	}
	if (kind == QLatin1String("conductor") && !conductorPropertyNames().contains(field)) {
		log(QStringLiteral("qet.%1: unknown conductor property '%2'; expected one of %3")
			.arg(caller, field, conductorPropertyNames().join(QStringLiteral(", "))));
		return -1;
	}

	QRegularExpression re;
	if (useRegex) {
		const auto opts = caseSensitive ? QRegularExpression::NoPatternOption
										: QRegularExpression::CaseInsensitiveOption;
		re = QRegularExpression(pattern, opts);
		if (!re.isValid()) {
			log(QStringLiteral("qet.%1: '%2' is not a valid regular expression: %3")
				.arg(caller, pattern, re.errorString()));
			return -1;
		}
	}
	const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;

	// nullopt when the pattern is not found -- distinguishes "no match"
	// from "matched but happened to produce the same text".
	auto replaced = [&](const QString &current) -> std::optional<QString> {
		if (current.isEmpty()) return std::nullopt;
		if (useRegex) {
			if (!current.contains(re)) return std::nullopt;
			QString updated = current;
			updated.replace(re, replacement);
			return updated;
		}
		if (!current.contains(pattern, cs)) return std::nullopt;
		QString updated = current;
		updated.replace(pattern, replacement, cs);
		return updated;
	};

	const QList<Diagram *> diagrams = m_project->diagrams();

	// Applies the search across every folio, either just counting matches
	// (dryRun) or actually writing them back. Run twice rather than
	// tracked with a flag on every write call: QUndoStack::endMacro()
	// still pushes an empty macro when nothing was added to it (it does
	// not silently discard one the way an empty QUndoCommand child list
	// might suggest), which would leave a no-op "Rechercher et remplacer"
	// entry on the undo stack for a run that changed nothing -- easy to
	// trigger (any search with zero matches) and confusing once there
	// (undoing it visibly does nothing). Counting matches first, and
	// never touching the undo stack at all when that count is zero, is
	// simpler than adding an after-the-fact "was anything pushed" check.
	auto apply = [&](bool dryRun) -> int {
		int count = 0;
		for (int f = 0; f < diagrams.count(); ++f) {
			if (kind == QLatin1String("element_info")) {
				DiagramContent content(diagrams.at(f), false);
				for (Element *elmt : std::as_const(content.m_elements)) {
					const QString current = elmt->elementInformations().value(field).toString();
					const auto updated = replaced(current);
					if (!updated) continue;
					if (dryRun || setInfoKey(f, elmt->uuid().toString(), field, *updated, caller))
						++count;
				}
			} else if (kind == QLatin1String("conductor")) {
				DiagramContent content(diagrams.at(f), false);
				const QList<Conductor *> all = content.conductors(DiagramContent::AnyConductor);
				for (Conductor *c : all) {
					const QString current = conductorPropertyValue(c->properties(), field);
					const auto updated = replaced(current);
					if (!updated) continue;
					// setConductorProperty() applies to the whole potential, so a
					// sibling conductor processed later in this same loop will
					// already read the new value above and find no more match --
					// each potential is touched once, not once per conductor in
					// it. On the dry run nothing is written, so this dedup
					// does not happen there; the dry run's count is only ever
					// used as a nonzero/zero test, not compared to the real one.
					// Prefer whichever terminal carries exactly this one
					// conductor: a hub terminal (several conductors meeting
					// at one point, as in a star topology) is ambiguous --
					// findConductor() (via setConductorProperty()) refuses
					// to address a conductor through it, the same as
					// conductorProperty()/setConductorProperty() called
					// directly would. Skip only if genuinely neither end is
					// addressable; the rest of the potential is still
					// covered by whichever other conductor in it has an
					// unambiguous terminal.
					Terminal *t = c->terminal1;
					if (!t || t->conductors().count() != 1) t = c->terminal2;
					if (!t || t->conductors().count() != 1 || !t->parentElement()) continue;
					Element *elmt = t->parentElement();
					const int terminal_index = elmt->terminals().indexOf(t);
					if (dryRun || setConductorProperty(f, elmt->uuid().toString(),
													   terminal_index, field, *updated))
						++count;
				}
			} else {
				const QList<IndependentTextItem *> list = sortedTexts(f);
				for (int i = 0; i < list.count(); ++i) {
					const auto updated = replaced(list.at(i)->toPlainText());
					if (!updated) continue;
					if (dryRun || setTextContent(f, i, *updated)) ++count;
				}
			}
		}
		return count;
	};

	if (apply(/*dryRun=*/true) == 0) return 0;

	m_project->undoStack()->beginMacro(QObject::tr("Search and replace"));
	const int changed = apply(/*dryRun=*/false);
	m_project->undoStack()->endMacro();
	return changed;
}

/**
	@brief QetScriptApi::checkProject
	"Check project" for scripts: every check of the Check panel
	(ProjectCheck::runAll()) -- duplicate labels and wire numbers,
	potential types, open wire ends, symbols with no wire, device types,
	wires per terminal, terminal names, and the fork's rules: contacts,
	coils and folio reports without their partner, PLC channels without an
	address, cables without a target, terminals without a strip, devices
	without a label or part, open terminals and fluid ports, the cabinet
	layout -- as a list of {severity ("error", "warning", "info"), check
	(the rule), category, categoryTitle, eplan (EPLAN's message number, may
	be empty), folio (from 0, -1 if none), folioTitle, label, text, items
	(uuids of the elements or conductors)}. Read only.
	@param folioIndex a single folio, or -1 (the default) for the project
*/
QVariantList QetScriptApi::checkProject(int folioIndex)
{
	QVariantList list;
	if (!m_project) return list;
	if (folioIndex >= m_project->diagrams().count()) {
		log(QStringLiteral("qet.checkProject: folio %1 does not exist (%2 folio(s))")
			.arg(folioIndex).arg(m_project->diagrams().count()));
		return list;
	}
	return ProjectCheck::toVariantList(ProjectCheck::runAll(m_project), m_project, folioIndex);
}

/**
	@brief QetScriptApi::checkFixes
	The findings of checkProject() that the Check panel can put right in
	one click (CheckFixes), each as checkProject() gives it plus "index"
	(for applyCheckFix()) and "fix" (what the correction does). Read only.
*/
QVariantList QetScriptApi::checkFixes()
{
	QVariantList list;
	if (!m_project) return list;
	const QVector<ProjectCheck::Result> results = ProjectCheck::runAll(m_project);
	int index = 0;
	for (const ProjectCheck::Result &result : results)
		for (const ProjectCheck::Finding &finding : result.findings) {
			const QString fix = CheckFixes::label(m_project, finding);
			if (!fix.isEmpty()) {
				QVariantMap m = ProjectCheck::toVariant(result, finding, m_project);
				m.insert(QStringLiteral("index"), index);
				m.insert(QStringLiteral("fix"), fix);
				list << m;
			}
			++index;
		}
	return list;
}

/**
	@brief QetScriptApi::wireNumberPattern
	The wire number pattern of the project (WireNumberPattern::toMap()).
*/
QVariantMap QetScriptApi::wireNumberPattern() const
{
	return WireNumberPattern::toMap(WireNumberPattern::settings(m_project));
}

/**
	@brief QetScriptApi::setWireNumberPattern
	Keep @p settings as the project's wire number pattern; a key left out
	stays as it is. With "active" true new wires take their number from it.
	@return false when the pattern is wrong (logged) or the project read-only
*/
bool QetScriptApi::setWireNumberPattern(const QVariantMap &settings)
{
	if (!m_project || m_project->isReadOnly()) return false;
	const WireNumberPattern::Settings s =
			WireNumberPattern::fromMap(settings, WireNumberPattern::settings(m_project));
	const QString problem = WireNumberPattern::problem(s.pattern);
	if (!problem.isEmpty()) {
		log(QStringLiteral("qet.setWireNumberPattern: %1").arg(problem));
		return false;
	}
	WireNumberPattern::setSettings(m_project, s);
	return true;
}

/**
	@brief QetScriptApi::previewWireNumbers
	What numberWires() with @p settings (over the project's) would change,
	one {old, new, wires} per potential. Changes nothing.
*/
QVariantList QetScriptApi::previewWireNumbers(const QVariantMap &settings)
{
	QVariantList list;
	if (!m_project) return list;
	const WireNumberPattern::Settings s =
			WireNumberPattern::fromMap(settings, WireNumberPattern::settings(m_project));
	const QString problem = WireNumberPattern::problem(s.pattern);
	if (!problem.isEmpty()) {
		log(QStringLiteral("qet.previewWireNumbers: %1").arg(problem));
		return list;
	}
	for (const WireNumberPattern::Change &c : WireNumberPattern::plan(m_project, s).changes) {
		QVariantMap m;
		m.insert(QStringLiteral("old"), c.old_text);
		m.insert(QStringLiteral("new"), c.new_text);
		m.insert(QStringLiteral("wires"), int(c.wires.size()));
		list << m;
	}
	return list;
}

/**
	@brief QetScriptApi::numberWires
	Number the wires of the project by the pattern, @p settings over the
	project's: fixed gives the wires without a number the first free one,
	recalculate numbers all anew (hand-typed numbers and frozen wires
	stay). One undo step.
	@return the number of potentials that got a new number, -1 on error
*/
int QetScriptApi::numberWires(const QVariantMap &settings)
{
	if (!m_project) return -1;
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.numberWires: project is read-only"));
		return -1;
	}
	const WireNumberPattern::Settings s =
			WireNumberPattern::fromMap(settings, WireNumberPattern::settings(m_project));
	const QString problem = WireNumberPattern::problem(s.pattern);
	if (!problem.isEmpty()) {
		log(QStringLiteral("qet.numberWires: %1").arg(problem));
		return -1;
	}
	const WireNumberPattern::Plan plan = WireNumberPattern::plan(m_project, s);
	if (QUndoCommand *cmd = WireNumberPattern::command(plan))
		m_project->undoStack()->push(cmd);
	return int(plan.changes.size());
}

/**
	@brief QetScriptApi::plcStations
	The PLC stations of the project: the element information plc_station
	of its PLC modules, "" for the modules without one.
*/
QStringList QetScriptApi::plcStations()
{
	return PlcAddressing::stations(m_project);
}

QVariantMap QetScriptApi::plcStation(const QString &name) const
{
	return PlcAddressing::toMap(PlcAddressing::station(m_project, name));
}

/**
	@brief QetScriptApi::setPlcStation
	Keep @p settings for the station @p name; a key left out stays.
*/
bool QetScriptApi::setPlcStation(const QString &name, const QVariantMap &settings)
{
	if (!m_project || m_project->isReadOnly()) return false;
	PlcAddressing::setStation(m_project, PlcAddressing::fromMap(settings,
							  PlcAddressing::station(m_project, name)));
	return true;
}

/**
	@brief QetScriptApi::assignPlcAddresses
	Give the PLC modules their addresses in the format of their station
	(PlcAddressing), one undo step. @p all numbers every module anew, else
	the modules with an address of their format keep it. @p preview
	changes nothing.
	@return one {module, row, old, new} per changed row
*/
QVariantList QetScriptApi::assignPlcAddresses(bool all, bool preview)
{
	QVariantList list;
	if (!m_project) return list;
	if (!preview && m_project->isReadOnly()) {
		log(QStringLiteral("qet.assignPlcAddresses: project is read-only"));
		return list;
	}
	const QList<PlcAddressing::Change> changes = PlcAddressing::plan(m_project, all);
	for (const PlcAddressing::Change &c : changes) {
		QVariantMap m;
		m.insert(QStringLiteral("module"), c.module->actualLabel());
		m.insert(QStringLiteral("row"), c.row);
		m.insert(QStringLiteral("old"), c.oldAddress);
		m.insert(QStringLiteral("new"), c.newAddress);
		list << m;
	}
	if (!preview)
		if (QUndoCommand *cmd = PlcAddressing::command(changes))
			m_project->undoStack()->push(cmd);
	return list;
}

/**
	@brief QetScriptApi::networkAddresses
	The network address table: one {label, location, folio (from 0), ip,
	mask, network, profinet, station, problems} per device.
*/
QVariantList QetScriptApi::networkAddresses()
{
	QVariantList list;
	for (const NetworkAddresses::Row &r : NetworkAddresses::rows(m_project)) {
		QVariantMap m;
		m.insert(QStringLiteral("label"), r.label);
		m.insert(QStringLiteral("location"), r.location);
		m.insert(QStringLiteral("folio"), r.folio);
		m.insert(QStringLiteral("ip"), r.ip);
		m.insert(QStringLiteral("mask"), r.mask);
		m.insert(QStringLiteral("network"), r.network);
		m.insert(QStringLiteral("profinet"), r.profinet);
		m.insert(QStringLiteral("station"), r.station);
		m.insert(QStringLiteral("problems"), r.problems);
		m.insert(QStringLiteral("uuid"), r.element ? r.element->uuid().toString() : QString());
		list << m;
	}
	return list;
}

bool QetScriptApi::setIpNetworks(const QString &networks)
{
	if (!m_project || m_project->isReadOnly()) return false;
	QList<NetworkAddresses::Network> list;
	for (const QString &part : networks.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
		NetworkAddresses::Network n;
		if (!NetworkAddresses::parseNetwork(part, &n)) {
			log(QStringLiteral("qet.setIpNetworks: \"%1\" is no network (name = 10.0.0.0/24, "
							   "gw 10.0.0.1, from 10)").arg(part.trimmed()));
			return false;
		}
		list << n;
	}
	NetworkAddresses::setNetworks(m_project, list);
	return true;
}

int QetScriptApi::assignIpAddresses()
{
	if (!m_project || m_project->isReadOnly()) return -1;
	int count = 0;
	if (QUndoCommand *cmd = NetworkAddresses::assignIpCommand(m_project, &count))
		m_project->undoStack()->push(cmd);
	return count;
}

int QetScriptApi::assignProfinetNames()
{
	if (!m_project || m_project->isReadOnly()) return -1;
	int count = 0;
	if (QUndoCommand *cmd = NetworkAddresses::profinetNamesCommand(m_project, &count))
		m_project->undoStack()->push(cmd);
	return count;
}

bool QetScriptApi::exportNetworkAddresses(const QString &path)
{
	QString error;
	if (!NetworkAddresses::exportCsv(m_project, path, &error)) {
		log(QStringLiteral("qet.exportNetworkAddresses: %1").arg(error));
		return false;
	}
	return true;
}

/**
	@brief QetScriptApi::applyCheckFix
	Put right the finding @p index of checkFixes() (counted over every
	finding of the project), one undo step.
	@return what was done, empty when that finding has no correction
*/
QString QetScriptApi::applyCheckFix(int index)
{
	if (!m_project) return QString();
	if (m_project->isReadOnly()) {
		log(QStringLiteral("qet.applyCheckFix: project is read-only"));
		return QString();
	}
	const QVector<ProjectCheck::Result> results = ProjectCheck::runAll(m_project);
	int i = 0;
	for (const ProjectCheck::Result &result : results)
		for (const ProjectCheck::Finding &finding : result.findings) {
			if (i++ != index) continue;
			const QString done = CheckFixes::apply(m_project, finding);
			if (done.isEmpty())
				log(QStringLiteral("qet.applyCheckFix: finding %1 has no correction").arg(index));
			return done;
		}
	log(QStringLiteral("qet.applyCheckFix: there is no finding %1").arg(index));
	return QString();
}

/**
	@brief QetScriptApi::checkContinuity
	Structural electrical checks against the live scene graph -- Terminal/
	Conductor/relatedPotentialConductors() -- rather than a heuristic read
	of the saved XML the way qet_check's Python side works. Two checks:

	1. unconnected_terminal (severity "info"): a terminal with no
	   conductor at all. Reported at low confidence deliberately -- an
	   unconnected terminal is routine (a spare relay contact, an unused
	   optional pin), not necessarily a mistake, so this is a prompt to
	   look, not a claim that something is wrong.

	2. potential_mismatch (severity "error"): two conductors that
	   electrically belong to the same potential (connected transitively
	   through shared terminals, following bridged terminal strips and
	   linked report elements the same way setConductorProperty() does)
	   but disagree on num, conductor_color, conductor_section, function,
	   bus or cable. QElectroTech's own setConductorProperty() always
	   writes every member of a potential identically, so any divergence
	   found here did not come from this API or the GUI's equivalent
	   action -- it came from hand-edited XML, a legacy file, or an
	   external tool, and it is a real defect: two wire numbers on what
	   is electrically one node is exactly the kind of thing a human
	   reading the schematic would get wrong from.

	What this deliberately does NOT check, because QElectroTech's own
	terminal data model does not carry the information a real check would
	need: pin electrical direction/power conflicts (no terminal in this
	model is marked input/output/power the way a KiCad pin is -- only
	Generic/Inner/Outer/No/Nc/Common, which describe contact role within
	one relay/switch, not signal direction), and short circuits between a
	contact's No and Nc terminals sharing a Common (would need per-
	contact-group semantics this does not attempt). Treat this as
	continuity/consistency checking, not full ERC.

	@param folioIndex a single folio, or -1 for the whole project
	@return a list of {kind, severity, folio, message, ...} objects;
	kind-specific keys: unconnected_terminal has element/elementLabel/
	terminal/terminalName, potential_mismatch has property/values
*/
QVariantList QetScriptApi::checkContinuity(int folioIndex)
{
	QVariantList findings;
	if (!m_project) return findings;
	const QList<Diagram *> diagrams = m_project->diagrams();
	if (folioIndex >= diagrams.count()) {
		log(QStringLiteral("qet.checkContinuity: folio %1 does not exist (%2 folio(s))")
			.arg(folioIndex).arg(diagrams.count()));
		return findings;
	}

	for (int f = 0; f < diagrams.count(); ++f) {
		if (folioIndex >= 0 && f != folioIndex) continue;
		DiagramContent content(diagrams.at(f), false);
		for (Element *elmt : std::as_const(content.m_elements)) {
			const QList<Terminal *> terminals = elmt->terminals();
			for (int ti = 0; ti < terminals.count(); ++ti) {
				Terminal *t = terminals.at(ti);
				if (!t->conductors().isEmpty()) continue;
				QVariantMap finding;
				finding.insert(QStringLiteral("kind"), QStringLiteral("unconnected_terminal"));
				finding.insert(QStringLiteral("severity"), QStringLiteral("info"));
				finding.insert(QStringLiteral("folio"), f);
				finding.insert(QStringLiteral("element"), elmt->uuid().toString());
				finding.insert(QStringLiteral("elementLabel"), elmt->actualLabel());
				finding.insert(QStringLiteral("terminal"), ti);
				finding.insert(QStringLiteral("terminalName"), t->name());
				finding.insert(QStringLiteral("message"),
					QStringLiteral("terminal %1 ('%2') of %3 has no conductor")
						.arg(ti).arg(t->name(), elmt->actualLabel()));
				findings << finding;
			}
		}
	}

	// "color"/"style" are the rendered pen -- what a person actually sees
	// as "this wire is blue" -- distinct from "conductor_color"
	// (ConductorProperties::m_wire_color), a separate free-text
	// documentation field that is typically empty and says nothing about
	// how the wire is drawn. A mismatch check that only covered the
	// documentation field would miss exactly the visible kind of
	// inconsistency a person would report (issue #974: the two halves of
	// one folio-link conductor drawn in different colours).
	static const QStringList checked_properties = {
		QStringLiteral("num"), QStringLiteral("color"), QStringLiteral("style"),
		QStringLiteral("conductor_color"), QStringLiteral("conductor_section"),
		QStringLiteral("function"), QStringLiteral("bus"), QStringLiteral("cable")};

	QSet<Conductor *> visited;
	for (int f = 0; f < diagrams.count(); ++f) {
		if (folioIndex >= 0 && f != folioIndex) continue;
		DiagramContent content(diagrams.at(f), false);
		const QList<Conductor *> all = content.conductors(DiagramContent::AnyConductor);
		for (Conductor *c : all) {
			if (visited.contains(c)) continue;
			QSet<Conductor *> potential = c->relatedPotentialConductors(true);
			potential << c;
			visited += potential;
			if (potential.count() < 2) continue;

			QHash<QString, QSet<QString>> distinct_values;
			for (Conductor *pc : std::as_const(potential)) {
				for (const QString &prop : checked_properties) {
						//A conductor held by a cable carries its core's label
						//(15W1:BN) in the cable field, written by CableManager:
						//one conductor, one core. Two conductors of a potential
						//running in two cables are the normal case, not a
						//divergence.
					if (prop == QLatin1String("cable")
							&& !pc->properties().m_cable_uuid.isNull()) {
						continue;
					}
					distinct_values[prop].insert(conductorPropertyValue(pc->properties(), prop));
				}
			}
			for (const QString &prop : checked_properties) {
				if (distinct_values.value(prop).count() <= 1) continue;
				QStringList values(distinct_values.value(prop).begin(),
								   distinct_values.value(prop).end());
				values.sort();
				QVariantMap finding;
				finding.insert(QStringLiteral("kind"), QStringLiteral("potential_mismatch"));
				finding.insert(QStringLiteral("severity"), QStringLiteral("error"));
				finding.insert(QStringLiteral("folio"), f);
				finding.insert(QStringLiteral("property"), prop);
				finding.insert(QStringLiteral("values"), values);
				finding.insert(QStringLiteral("message"),
					QStringLiteral("conductors on the same electrical potential disagree "
								   "on %1: %2").arg(prop, values.join(QStringLiteral(", "))));
				findings << finding;
			}
		}
	}

	// report_link_mismatch (warning, not error): a next_report/
	// previous_report pair -- QElectroTech's folio-jump-arrow links,
	// e.g. "Folio suivant"/"Folio précédent" -- is meant to represent one
	// wire continuing across a folio boundary, but LinkElementCommand::
	// isLinkable() only ever checks type and freedom (see its own doc
	// comment), never conductor properties. Nothing in QElectroTech
	// copies one side's colour/style/num onto the other when the link is
	// made, or keeps them in sync afterwards, so this is a real,
	// unenforced gap rather than something a script or the GUI could
	// have broken -- hence "warning", not "error" the way
	// potential_mismatch is (which the app's own edits can never
	// produce, so any occurrence there is definitely external tampering).
	// Terminals are matched by index between the two linked elements: a
	// report pair is authored as matching symbols carrying the same set
	// of wires in the same declared order, the same convention terminal
	// indexing already follows everywhere else in this API.
	QSet<Element *> visited_report;
	for (int f = 0; f < diagrams.count(); ++f) {
		if (folioIndex >= 0 && f != folioIndex) continue;
		DiagramContent content(diagrams.at(f), false);
		for (Element *elmt : std::as_const(content.m_elements)) {
			if (elmt->linkType() != Element::NextReport
				&& elmt->linkType() != Element::PreviousReport) continue;
			if (visited_report.contains(elmt)) continue;

			const QList<Element *> linked = elmt->linkedElements();
			for (Element *other : linked) {
				if (visited_report.contains(other)) continue;
				visited_report << elmt << other;

				const QList<Terminal *> ta = elmt->terminals();
				const QList<Terminal *> tb = other->terminals();
				const int n = qMin(ta.count(), tb.count());
				auto *other_diagram = qobject_cast<Diagram *>(other->scene());
				const int other_folio = other_diagram ? diagrams.indexOf(other_diagram) : -1;

				for (int i = 0; i < n; ++i) {
					const QList<Conductor *> ca = ta.at(i)->conductors();
					const QList<Conductor *> cb = tb.at(i)->conductors();
					// ambiguous (>1) or unconnected (0) on either side:
					// nothing to meaningfully compare
					if (ca.count() != 1 || cb.count() != 1) continue;

					for (const QString &prop : checked_properties) {
						const QString va = conductorPropertyValue(ca.first()->properties(), prop);
						const QString vb = conductorPropertyValue(cb.first()->properties(), prop);
						if (va == vb) continue;
						QVariantMap finding;
						finding.insert(QStringLiteral("kind"), QStringLiteral("report_link_mismatch"));
						finding.insert(QStringLiteral("severity"), QStringLiteral("warning"));
						finding.insert(QStringLiteral("folio"), f);
						finding.insert(QStringLiteral("element"), elmt->uuid().toString());
						finding.insert(QStringLiteral("otherFolio"), other_folio);
						finding.insert(QStringLiteral("otherElement"), other->uuid().toString());
						finding.insert(QStringLiteral("terminal"), i);
						finding.insert(QStringLiteral("property"), prop);
						finding.insert(QStringLiteral("values"), QStringList{va, vb});
						finding.insert(QStringLiteral("message"),
							QStringLiteral("folio-link conductor disagrees on %1 across the "
										   "link: '%2' vs '%3'").arg(prop, va, vb));
						findings << finding;
					}
				}
			}
		}
	}

	return findings;
}

bool QetScriptApi::selectElement(const QString &elementUuid)
{
	if (!m_project) return false;
		//The folio the project database places it on, built; every folio
		//when it places it on none
	QList<Diagram *> folios;
	const QSet<QUuid> on = m_project->dataBase()->folioUuidsOfElements({QUuid(elementUuid)});
	for (Diagram *diagram : m_project->folios())
		if (on.contains(diagram->uuid())) folios << built(diagram);
	if (folios.isEmpty())
		folios = m_project->diagrams();
	for (Diagram *diagram : std::as_const(folios)) {
		DiagramContent content(diagram, false);
		for (Element *elmt : std::as_const(content.m_elements)) {
			if (elmt->uuid().toString() == elementUuid) {
				elmt->setSelected(true);
				return true;
			}
		}
	}
	return false;
}

QStringList QetScriptApi::selectedElements(int folioIndex) const
{
	QStringList list;
	if (!m_project) return list;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return list;
	for (QGraphicsItem *item : diagrams.at(folioIndex)->selectedItems()) {
		if (item->type() == Element::Type) {
			list << static_cast<Element *>(item)->uuid().toString();
		}
	}
	list.sort();
	return list;
}

void QetScriptApi::deselectAll(int folioIndex)
{
	if (!m_project) return;
	const QList<Diagram *> diagrams = m_project->folios();
	if (folioIndex < 0 || folioIndex >= diagrams.count()) return;
	diagrams.at(folioIndex)->clearSelection();
}

bool QetScriptApi::zoomFit()
{
	if (!m_view) return false;
	m_view->zoomFit();
	return true;
}

bool QetScriptApi::zoomToContent()
{
	if (!m_view) return false;
	m_view->zoomContent();
	return true;
}

bool QetScriptApi::zoomReset()
{
	if (!m_view) return false;
	m_view->zoomReset();
	return true;
}

/**
	@brief QetScriptApi::showMessage
	A modal QET::QetMessageBox::information() -- safe to call headless
	because non-interactive mode is already set for the whole process
	before any script runs (main.cpp), which is exactly the mechanism
	that keeps --export-* and --resave from hanging on a warning dialog.
	Interactively, a real person is there to see and dismiss it.
*/
void QetScriptApi::showMessage(const QString &text)
{
	if (m_live_log) {
		log(QStringLiteral("qet.showMessage: ") + text);
		return;
	}
	QET::QetMessageBox::information(nullptr, QObject::tr("Script"), text);
}

// ---------------------------------------------------------------------------
// Function templates
// ---------------------------------------------------------------------------

namespace
{
	QVariantMap templateMap(const FunctionTemplate &tpl, bool with_tables)
	{
		QVariantMap map;
		map.insert(QStringLiteral("name"), tpl.name());
		map.insert(QStringLiteral("category"), tpl.category());
		map.insert(QStringLiteral("description"), tpl.description());
		map.insert(QStringLiteral("path"), tpl.path());
		map.insert(QStringLiteral("example"), tpl.isExample());
		QVariantList parameters;
		for (const FunctionTemplate::Parameter &p : tpl.parameters()) {
			QVariantMap parameter;
			parameter.insert(QStringLiteral("name"), p.name);
			parameter.insert(QStringLiteral("label"), p.label);
			parameter.insert(QStringLiteral("kind"), p.kind);
			parameter.insert(QStringLiteral("default"), p.defaultValue);
			if (!p.unit.isEmpty()) parameter.insert(QStringLiteral("unit"), p.unit);
			if (!p.of.isEmpty()) parameter.insert(QStringLiteral("of"), p.of);
			if (!p.io.isEmpty()) parameter.insert(QStringLiteral("io"), p.io);
			if (p.count > 1) parameter.insert(QStringLiteral("count"), p.count);
			const QStringList choices = tpl.choicesFor(p);
			if (!choices.isEmpty()) parameter.insert(QStringLiteral("choices"), choices);
			parameters << parameter;
		}
		map.insert(QStringLiteral("parameters"), parameters);
		QVariantList variants;
		for (const FunctionTemplate::Variant &v : tpl.variants()) {
			QVariantMap variant;
			variant.insert(QStringLiteral("name"), v.name);
			variant.insert(QStringLiteral("when"), v.condition);
			variant.insert(QStringLiteral("template"), v.target);
			variants << variant;
		}
		if (!variants.isEmpty()) map.insert(QStringLiteral("variants"), variants);
		QVariantList formulas;
		for (const FunctionTemplate::Formula &f : tpl.formulas())
			formulas << QVariantMap{{QStringLiteral("name"), f.name}, {QStringLiteral("expr"), f.expression}};
		if (!formulas.isEmpty()) map.insert(QStringLiteral("formulas"), formulas);
		map.insert(QStringLiteral("drawing"), tpl.hasDrawing());
		if (with_tables) {
			QVariantList tables;
			for (const FunctionTemplate::Table &t : tpl.tables()) {
				QVariantMap table;
				table.insert(QStringLiteral("key"), t.key);
				table.insert(QStringLiteral("columns"), t.columns);
				QVariantList rows;
				for (const auto &row : t.rows) {
					QVariantMap r;
					for (auto it = row.cbegin() ; it != row.cend() ; ++it) r.insert(it.key(), it.value());
					rows << r;
				}
				table.insert(QStringLiteral("rows"), rows);
				tables << table;
			}
			map.insert(QStringLiteral("tables"), tables);
			map.insert(QStringLiteral("placeholders"),
					   FunctionTemplate::placeholdersIn(tpl.document().documentElement()));
		}
		return map;
	}
}

QVariantList QetScriptApi::listTemplates() const
{
	QVariantList list;
	for (const FunctionTemplate &tpl : FunctionTemplate::available())
		list << templateMap(tpl, false);
	return list;
}

QVariantMap QetScriptApi::templateInfo(const QString &templateName) const
{
	const FunctionTemplate tpl = FunctionTemplate::find(templateName);
	if (!tpl.isValid()) return QVariantMap();
	return templateMap(tpl, true);
}

QVariantMap QetScriptApi::insertTemplate(int folioIndex, const QString &templateName,
										 const QVariantMap &values, double x, double y)
{
	QVariantMap result;
	result.insert(QStringLiteral("ok"), false);
	const auto fail = [&](const QString &error) {
		result.insert(QStringLiteral("error"), error);
		log(QStringLiteral("qet.insertTemplate: ") + error);
		return result;
	};
	if (!m_project) return fail(QStringLiteral("no project"));
	if (m_project->isReadOnly()) return fail(QStringLiteral("project is read-only"));
	const FunctionTemplate tpl = FunctionTemplate::find(templateName);
	if (!tpl.isValid())
		return fail(QStringLiteral("'%1' is no template (qet.listTemplates() lists them)").arg(templateName));

	QMap<QString, QString> given;
	for (auto it = values.cbegin() ; it != values.cend() ; ++it)
		given.insert(it.key(), it.value().toString());

	FunctionTemplate::Placed placed;
	if (folioIndex < 0) {
		placed = tpl.placeOnNewFolio(m_project, given);
	} else {
		const QList<Diagram *> folios = m_project->folios();
		if (folioIndex >= folios.count())
			return fail(QStringLiteral("there is no folio %1").arg(folioIndex));
		QPointF pos;
		if (!qIsNaN(x) && !qIsNaN(y)) {
			pos = QPointF(x, y);
				//A null position keeps the places it was saved at
			if (pos.isNull()) pos = QPointF(0.1, 0.1);
		}
		placed = tpl.place(built(folios.at(folioIndex)), given, pos);
	}
	if (!placed.ok) return fail(placed.error);

	QStringList uuids;
	for (Element *element : std::as_const(placed.elements)) uuids << element->uuid().toString();
	QVariantMap filled;
	for (auto it = placed.values.cbegin() ; it != placed.values.cend() ; ++it)
		filled.insert(it.key(), it.value());
	result.insert(QStringLiteral("ok"), true);
	result.insert(QStringLiteral("folio"), m_project->folioIndex(placed.folio));
	result.insert(QStringLiteral("elements"), uuids);
	result.insert(QStringLiteral("values"), filled);
	result.insert(QStringLiteral("notes"), placed.notes);
	if (!placed.variant.isEmpty()) result.insert(QStringLiteral("variant"), placed.variant);
	return result;
}

QString QetScriptApi::saveTemplate(int folioIndex, const QString &name, const QVariantMap &options)
{
	if (!m_project) return QString();
	const QList<Diagram *> folios = m_project->folios();
	if (folioIndex < 0 || folioIndex >= folios.count()) {
		log(QStringLiteral("qet.saveTemplate: there is no folio %1").arg(folioIndex));
		return QString();
	}
	Diagram *folio = built(folios.at(folioIndex));

	FunctionTemplate::SaveOptions save;
	save.name = name;
	save.category = options.value(QStringLiteral("category")).toString();
	save.description = options.value(QStringLiteral("description")).toString();
	save.path = options.value(QStringLiteral("path")).toString();
	for (const QVariant &v : options.value(QStringLiteral("parameters")).toList()) {
		const QVariantMap m = v.toMap();
		FunctionTemplate::Parameter p;
		p.name = m.value(QStringLiteral("name")).toString();
		if (p.name.isEmpty()) continue;
		p.label = m.value(QStringLiteral("label")).toString();
		p.kind = m.value(QStringLiteral("kind"), QStringLiteral("text")).toString();
		p.defaultValue = m.value(QStringLiteral("default")).toString();
		p.unit = m.value(QStringLiteral("unit")).toString();
		p.of = m.value(QStringLiteral("of")).toString();
		p.help = m.value(QStringLiteral("help")).toString();
		p.choices = m.value(QStringLiteral("choices")).toStringList();
		p.io = m.value(QStringLiteral("io")).toString().trimmed().toUpper();
		p.count = qMax(1, m.value(QStringLiteral("count"), 1).toInt());
		save.parameters << p;
	}
	for (const QVariant &v : options.value(QStringLiteral("tables")).toList()) {
		const QVariantMap m = v.toMap();
		FunctionTemplate::Table t;
		t.name = m.value(QStringLiteral("name")).toString();
		t.key = m.value(QStringLiteral("key")).toString();
		t.columns = m.value(QStringLiteral("columns")).toStringList();
		for (const QVariant &r : m.value(QStringLiteral("rows")).toList()) {
			QMap<QString, QString> row;
			const QVariantMap rm = r.toMap();
			for (auto it = rm.cbegin() ; it != rm.cend() ; ++it) row.insert(it.key(), it.value().toString());
			t.rows << row;
		}
		if (!t.key.isEmpty()) save.tables << t;
	}

	QList<QGraphicsItem *> items;
	for (const QVariant &v : options.value(QStringLiteral("elements")).toList())
		if (Element *element = findElement(folioIndex, v.toString())) items << element;
	if (!items.isEmpty()) {
			//The wires between the elements chosen go with them
		for (QGraphicsItem *item : folio->items())
			if (auto *conductor = qgraphicsitem_cast<Conductor *>(item))
				if (items.contains(conductor->terminal1->parentElement())
						&& items.contains(conductor->terminal2->parentElement()))
					items << conductor;
	}

	QString error;
	const QString path = FunctionTemplate::save(folio, items, save, &error);
	if (path.isEmpty()) log(QStringLiteral("qet.saveTemplate: ") + error);
	return path;
}
