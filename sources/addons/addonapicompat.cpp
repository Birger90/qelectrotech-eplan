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
#include "addonapicompat.h"

#include <QHash>
#include <QSet>
#include <QStringList>

namespace {
		/// the method names of dev_doc/addons/api-history/1.2.txt
	const QSet<QString> &api1()
	{
		static const QSet<QString> s{
			"addAutoNum", "addCable", "addConductor", "addElement",
			"addElementText", "addFolio", "addImage",
			"addPairRepresentation", "addPanelGrid", "addPanelSurface",
			"addPath", "addPdfPage", "addPlcIO", "addPolygon",
			"addShape", "addTable", "addTerminalStrip",
			"addTerminalStripDrawing", "addTerminalToStrip",
			"addTerminals", "addText", "apiSignatures", "applyCheckFix",
			"applyTiaTags", "assignElementAutoNum",
			"assignElementNumber", "assignIpAddresses",
			"assignPlcAddresses", "assignProfinetNames", "autoNums",
			"bridgeTerminals", "cables", "canRedo", "canUndo",
			"checkContinuity", "checkFixes", "checkProject",
			"clearTextsFromWires", "closeRevision", "compareTiaTags",
			"conductorCount", "conductorDefault", "conductorEnds",
			"conductorPath", "conductorProperty",
			"conductorPropertyByUuid", "conductorSegments",
			"conductorUuids", "conductors", "cropImage", "currentFolio",
			"deleteConductor", "deleteElement", "deleteElementText",
			"deleteImage", "deleteShape", "deleteTable", "deleteText",
			"deselectAll", "duplicateElements", "elementCount",
			"elementGeometry", "elementInfo", "elementLabel",
			"elementLinkGroupIndex", "elementLinkType", "elementMirror",
			"elementName", "elementTerminals", "elementTextGeometry",
			"elementTextIndex", "elementTextProperty", "elementTexts",
			"elementUuids", "embedTitleBlockTemplate", "exportBom",
			"exportCableList", "exportCables", "exportDxf", "exportInfo",
			"exportLinks", "exportNets", "exportNetworkAddresses",
			"exportPanel3D", "exportPanelDxf", "exportPanelWireList",
			"exportPdf", "exportPng", "exportPurchaseList",
			"exportRevisionPdf", "exportSvg", "exportTiaTags",
			"exportWires", "exportWiring", "fetchCommercialData",
			"fetchPart", "fetchParts", "filePath", "folioBorder",
			"folioCount", "folioIndex", "folioPresets", "folioProperty",
			"folioTitle", "folioUuid", "freeElementNumbers",
			"groupTerminals", "houseStyle", "imageCrop", "imageIndex",
			"images", "importEplanLayout", "importPartFromDataPortal",
			"insertFolio", "insertTemplate", "isReportStar",
			"linkElements", "linkedElements", "listTemplates", "log",
			"mirrorElement", "moveConductorSegment", "moveElement",
			"networkAddresses", "nextRevisionIndex", "numberElement",
			"numberWires", "outsideSheet", "pairRepresentationOf",
			"panelCheck", "panelClimate", "panelDeviceView",
			"panelDuctFill", "panelReport", "panelWiring",
			"placeElementTexts", "placePanelDevices",
			"placePanelTerminalStrip", "placeTerminalStrip", "plcIOs",
			"plcStation", "plcStations", "portalCountRequest",
			"portalLoggedIn", "portalRequestsLeft", "portalStatus",
			"previewWireNumbers", "projectTitle", "purchaseList",
			"purchasePriceListPath", "query", "queryError",
			"readPanelTemplate", "redo", "refreshDatabase",
			"removeAutoNum", "removeFolio", "removePlcIO",
			"removeTerminalFromStrip", "removeTerminalStrip",
			"renameAutoNum", "renameLocation", "renamePlant",
			"renderPanel3D", "renumberElementAutoNum",
			"resizePanelDevice", "revisionChanges", "revisionMarks",
			"revisions", "rotateElement", "routeConductor",
			"routeConductorBetween", "safetyFunction", "save",
			"saveFromDatabase", "saveTemplate", "searchAndReplace",
			"selectElement", "selectedElements", "setConductorDefault",
			"setConductorPathBetween", "setConductorProperty",
			"setConductorPropertyByUuid", "setElementInfo",
			"setElementLabel", "setElementPosition",
			"setElementTextProperty", "setFolioBorder",
			"setFolioProperty", "setFolioTitle", "setHouseStyle",
			"setImageRotation", "setImageScale", "setIpNetworks",
			"setPlcIO", "setPlcStation", "setProjectTitle",
			"setReportStar", "setRevisionMarks", "setShapeClosed",
			"setShapePanel", "setShapePathNodes", "setShapePolygon",
			"setShapeProperty", "setStripTerminalProperty",
			"setSurfaceTemplate", "setTablePosition",
			"setTerminalStripProperty", "setTextColor", "setTextContent",
			"setTextRotation", "setTitleBlock", "setWireNumberPattern",
			"shapeIndex", "shapePanel", "shapePathNodes", "shapePolygon",
			"shapeProperty", "shapes", "showMessage", "simaticMlToSt",
			"sortTerminalStrip", "stepInfo", "stripRealTerminals",
			"stripTerminals", "tableIndex", "tables", "templateInfo",
			"terminalIndex", "terminalPosition", "terminalStripProperty",
			"terminalStrips", "textContent", "textIndex", "texts",
			"titleBlockTemplates", "unbridgeTerminals", "undo",
			"ungroupTerminals", "unlinkElement", "useConductorAutoNum",
			"useElementAutoNum", "wireNumberPattern", "zoomFit",
			"zoomReset", "zoomToContent"};
		return s;
	}
}

namespace AddonApiCompat {

bool inApi1(const QString &method)
{
	return api1().contains(method);
}

bool adaptArguments(const QString &method, QJsonArray *args, QString *note,
		    QString *why)
{
	if (method == QLatin1String("addPanelGrid")) {
			// API 1: addPanelGrid(folio, rows = 0, ductMm = 60), rows
			// 0 meaning as many as fit; API 2: rows = 2, ductMm = 40
		if (args->size() < 3) {
			while (args->size() < 2) args->append(0);
			args->append(60.0);
		}
		if (args->at(1).toDouble() == 0) {
			*why = QStringLiteral("addPanelGrid: rows 0 (as many as fit) is not "
					      "available in API 2; give the number of rows");
			return false;
		}
	} else if (method == QLatin1String("exportPanel3D")) {
			// API 1: exportPanel3D(folio, path, enclosure = true,
			// doorAngle = 0); API 2 draws no enclosure
		if (args->size() > 4) return true;	// the call fails as it would
		const bool enclosure = args->size() < 3 || args->at(2).toBool(true);
		const double door = args->size() < 4 ? 0 : args->at(3).toDouble();
		while (args->size() > 2) args->removeLast();
		if (enclosure || door != 0)
			*note = QStringLiteral("the enclosure is not drawn by this "
					       "QElectroTech");
	}
	return true;
}

QJsonValue adaptResult(const QString &method, const QJsonValue &result,
		       const QString &note)
{
	if (method == QLatin1String("exportPanel3D")) {
			// API 1: what could not be shown, one line each, or
			// "ERROR: ..."; API 2: true or false
		if (!result.toBool())
			return QStringLiteral("ERROR: the 3D model could not be "
					      "written (see the add-on log)");
		return note;
	}
	if (method == QLatin1String("placePanelDevices")) {
			// API 1: what was placed, as text; API 2: how many
		const int n = result.toInt();
		return n == 1 ? QStringLiteral("1 device placed")
			      : QStringLiteral("%1 devices placed").arg(n);
	}
	return result;
}

namespace {
	QHash<QString, QString> &replacements()
	{
		static QHash<QString, QString> r;
		return r;
	}
}

void setReplacement(const QString &method, const QString &replacement)
{
	if (replacement.isEmpty()) replacements().remove(method);
	else replacements().insert(method, replacement);
}

QString replacement(const QString &method)
{
	return replacements().value(method);
}

QString missingMessage(const QString &method)
{
	return QStringLiteral("\"%1\" was in API 1 but this QElectroTech does "
			      "not have it (missing capability \"api:%1\"; "
			      "see api.capabilities)").arg(method);
}

} // namespace AddonApiCompat
