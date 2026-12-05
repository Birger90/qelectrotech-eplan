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
#include "editionextensions.h"

#include "addonapicompat.h"
#include "addonextensions.h"
#include "addonmanifest.h"
#include "addonregistry.h"
#include "addonui.h"
#include "../panel/panelimport.h"
#include "../panel/panelstep.h"
#include "../qetapp.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {
	enum Code { MethodNotFound = -32601, InvalidParams = -32602, CallFailed = -32006 };

	QString meshIndexPath()
	{
		return AddonRegistry::cacheDir() + QStringLiteral("/meshes/index.json");
	}

	/// source file -> its key: absolute path, size and time, so a changed
	/// model is never shown with an old mesh
	QString sourceKey(const QString &source)
	{
		const QFileInfo fi(source);
		return QStringLiteral("%1|%2|%3").arg(fi.absoluteFilePath()).arg(fi.size())
			.arg(fi.lastModified().toMSecsSinceEpoch());
	}

	QJsonValue cad(const QString &addon, const QString &method, const QJsonObject &params,
		       int *code, QString *message)
{
		// the permission "cad": checked by AddonHost (AddonExtensions::Rpc)
	if (method == QLatin1String("cad.info")) {
		QJsonArray formats;
		for (const AddonRegistry::Entry &e : AddonRegistry::instance().entries())
			for (const AddonFileFormat &f : e.manifest.cadFormats())
				formats << QJsonObject{{QStringLiteral("addon"), e.manifest.id()}, {QStringLiteral("id"), f.id},
						       {QStringLiteral("title"), f.title},
						       {QStringLiteral("extensions"), QJsonArray::fromStringList(f.extensions)}};
		return QJsonObject{
			{QStringLiteral("stepReader"), PanelStep::available()},
			{QStringLiteral("meshFormats"), QJsonArray{QStringLiteral("stl"), QStringLiteral("glb"), QStringLiteral("e3d")}},
			{QStringLiteral("modelDirs"), QJsonArray::fromStringList(PanelStep::modelDirs())},
				// where a new model goes when no model folder exists yet
				// (PanelStep::modelDirs(): "3D" next to the user collection)
			{QStringLiteral("userModelDir"), QDir(QETApp::customElementsDir() + QStringLiteral("/..")).absolutePath()
				+ QStringLiteral("/3D")},
			{QStringLiteral("userCollection"), QETApp::customElementsDir()},
			{QStringLiteral("meshCache"), AddonRegistry::cacheDir() + QStringLiteral("/meshes")},
			{QStringLiteral("exchange"), AddonRegistry::cacheDir() + QStringLiteral("/exchange/") + addon},
			{QStringLiteral("addonFormats"), formats}};
	}
	if (method == QLatin1String("cad.registerMesh")) {
			// a simplified mesh for a model file: shown instead of
			// meshing the model again; the model itself stays as it is
		const QString source = params.value(QStringLiteral("source")).toString();
		const QString mesh = params.value(QStringLiteral("mesh")).toString();
		const QString suffix = QFileInfo(mesh).suffix().toLower();
		if (!QFileInfo(source).isFile() || !QFileInfo(mesh).isFile()) {
			*code = InvalidParams; *message = QStringLiteral("source and mesh must be existing files"); return QJsonValue();
		}
		if (suffix != QLatin1String("stl") && suffix != QLatin1String("glb")) {
			*code = InvalidParams; *message = QStringLiteral("a mesh is a binary STL (.stl) or binary glTF (.glb)"); return QJsonValue();
		}
		QString error;
		const PanelMesh m = PanelStep::load(mesh, &error);
		if (m.isEmpty()) { *code = CallFailed; *message = error.isEmpty() ? QStringLiteral("the mesh is empty") : error; return QJsonValue(); }
		QDir().mkpath(QFileInfo(meshIndexPath()).absolutePath());
		QFile f(meshIndexPath());
		QJsonObject index;
		if (f.open(QIODevice::ReadOnly)) index = QJsonDocument::fromJson(f.readAll()).object();
		f.close();
		index.insert(sourceKey(source), QJsonObject{{QStringLiteral("mesh"), QFileInfo(mesh).absoluteFilePath()},
			{QStringLiteral("addon"), addon}, {QStringLiteral("source"), QFileInfo(source).absoluteFilePath()}});
		QSaveFile out(meshIndexPath());
		if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(index).toJson()) < 0 || !out.commit()) {
			*code = CallFailed; *message = QStringLiteral("cannot write the mesh index"); return QJsonValue();
		}
		PanelStep::forget(source);
		return QJsonObject{{QStringLiteral("triangles"), int(m.vertices.size() / 3)}};
	}
	if (method == QLatin1String("cad.meshInfo")) {
		const QString path = params.value(QStringLiteral("path")).toString();
		QString error;
		const PanelMesh m = PanelStep::load(path, &error);
		if (m.isEmpty()) { *code = CallFailed; *message = error.isEmpty() ? QStringLiteral("no mesh") : error; return QJsonValue(); }
		return QJsonObject{{QStringLiteral("triangles"), int(m.vertices.size() / 3)},
				   {QStringLiteral("colors"), !m.colors.isEmpty()},
				   {QStringLiteral("min"), QJsonArray{m.min.x(), m.min.y(), m.min.z()}},
				   {QStringLiteral("max"), QJsonArray{m.max.x(), m.max.y(), m.max.z()}},
				   {QStringLiteral("mesh"), EditionExtensions::meshFor(path)}};
	}
	*code = MethodNotFound;
	*message = QStringLiteral("no method \"%1\"").arg(method);
	return QJsonValue();
}
}

namespace EditionExtensions {

QString meshFor(const QString &source)
{
	QFile f(meshIndexPath());
	if (!f.open(QIODevice::ReadOnly)) return QString();
	const QJsonObject index = QJsonDocument::fromJson(f.readAll()).object();
	const QString mesh = index.value(sourceKey(source)).toObject().value(QStringLiteral("mesh")).toString();
	return QFileInfo::exists(mesh) ? mesh : QString();
}

void registerAll()
{
	static bool done = false;
	if (done) return;
	done = true;

	AddonExtensions::registerPermission({QStringLiteral("cad"),
		QCoreApplication::translate("EditionExtensions", "Read and write 3D models and meshes for the cabinet layout")});
	AddonExtensions::Rpc rpc;
	rpc.name = QStringLiteral("cad");
	rpc.version = QStringLiteral("1.0");
	rpc.title = QStringLiteral("CAD exchange of the cabinet layout");
	rpc.prefix = QStringLiteral("cad.");
	rpc.permission = QStringLiteral("cad");
	rpc.methods = {QStringLiteral("cad.info"), QStringLiteral("cad.registerMesh"), QStringLiteral("cad.meshInfo")};
	rpc.handler = cad;
	AddonExtensions::registerRpc(rpc);

		// the 3D view shows a simplified mesh an add-on made for a model
	PanelStep::setMeshResolver([](const QString &path) { return meshFor(path); });

		// API 1 add-ons keep this edition's forms of the three cabinet
		// methods whose signature changed in API 2
	AddonApiCompat::setReplacement(QStringLiteral("addPanelGrid"), QStringLiteral("addPanelGridApi1"));
	AddonApiCompat::setReplacement(QStringLiteral("exportPanel3D"), QStringLiteral("exportPanel3DReport"));
	AddonApiCompat::setReplacement(QStringLiteral("placePanelDevices"), QStringLiteral("placePanelDevicesReport"));

		// the part import's index of the collection, after an add-on
		// wrote elements
	QObject::connect(&AddonUi::instance(), &AddonUi::collectionReloaded, []() {
		PanelImport::resetCollectionIndex();
	});
}

}
