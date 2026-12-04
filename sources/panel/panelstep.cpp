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
#include "panelstep.h"
#include "panele3d.h"

#include "../qetapp.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QThread>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QtEndian>
#include <cstring>
#include <functional>
#include <QObject>

#ifdef QET_WITH_OCCT
#include <BRepBndLib.hxx>
#include <OSD.hxx>
#include <csignal>
#ifdef _WIN32
#include <float.h>
#include <algorithm>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#endif

namespace {
QHash<QString, PanelMesh> &cache()
{
	static QHash<QString, PanelMesh> c;
	return c;
}

PanelStep::MeshResolver &resolver()
{
	static PanelStep::MeshResolver r;
	return r;
}

/// bounding box and per-triangle normals where none were given
void finish(PanelMesh *m)
{
	QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
	for (const QVector3D &v : std::as_const(m->vertices)) {
		lo.setX(qMin(lo.x(), v.x())); lo.setY(qMin(lo.y(), v.y())); lo.setZ(qMin(lo.z(), v.z()));
		hi.setX(qMax(hi.x(), v.x())); hi.setY(qMax(hi.y(), v.y())); hi.setZ(qMax(hi.z(), v.z()));
	}
	m->min = lo;
	m->max = hi;
	if (m->normals.size() != m->vertices.size()) {
		m->normals.clear();
		for (int i = 0; i + 2 < m->vertices.size(); i += 3) {
			const QVector3D n = QVector3D::normal(m->vertices[i], m->vertices[i + 1], m->vertices[i + 2]);
			m->normals << n << n << n;
		}
	}
}

#ifdef QET_WITH_OCCT
	// the signals OSD::SetSignal() takes over (Open CASCADE 7.9, OSD_signal.cxx)
#ifdef _WIN32
const int kOcctSignals[] = {SIGSEGV, SIGILL, SIGFPE};
#else
const int kOcctSignals[] = {SIGFPE, SIGHUP, SIGINT, SIGQUIT, SIGILL, SIGBUS, SIGSYS, SIGSEGV};
#endif
const int kOcctSignalCount = int(sizeof(kOcctSignals) / sizeof(kOcctSignals[0]));

/**
	Open CASCADE's signal handling for the lifetime of the object, on the
	thread that creates it.

	The STEP translator relies on Open CASCADE turning access violations
	inside it into exceptions it catches itself; without its handlers some
	files crash QElectroTech. But OSD::SetSignal() installs them for the
	whole process: on Windows the unhandled-exception filter, signal() for
	SIGSEGV, SIGILL and SIGFPE and a console control handler; elsewhere
	sigaction() for the signals above. That would replace QElectroTech's
	crash handler (logging/crashhandler.cpp) for the rest of the session.
	OSD::SetThreadLocalSignal() alone is not enough: it only sets the
	floating point flags (and _set_se_translator() with MSVC).

	So the handlers in place are kept, Open CASCADE's are set for the read,
	then taken away again (OSD_SignalMode_Unset, which also removes its
	console control handler) and the kept ones put back. load() waits for
	the read, so only a crash on another thread during the read would be
	handled by Open CASCADE instead of QElectroTech.
*/
class OcctSignalScope
{
	public:
		OcctSignalScope()
		{
#ifdef _WIN32
			m_filter = ::SetUnhandledExceptionFilter(nullptr);
			::SetUnhandledExceptionFilter(m_filter);
			for (int i = 0; i < kOcctSignalCount; ++i) {
				m_handlers[i] = std::signal(kOcctSignals[i], SIG_DFL);
				std::signal(kOcctSignals[i], m_handlers[i]);
			}
#else
			for (int i = 0; i < kOcctSignalCount; ++i)
				sigaction(kOcctSignals[i], nullptr, &m_actions[i]);
#endif
				// floating point exceptions stay masked
			OSD::SetSignal(OSD_SignalMode_Set, Standard_False);
		}
		~OcctSignalScope()
		{
			OSD::SetSignal(OSD_SignalMode_Unset, Standard_False);
#ifdef _WIN32
			::SetUnhandledExceptionFilter(m_filter);
			for (int i = 0; i < kOcctSignalCount; ++i)
				std::signal(kOcctSignals[i], m_handlers[i]);
#else
			for (int i = 0; i < kOcctSignalCount; ++i)
				sigaction(kOcctSignals[i], &m_actions[i], nullptr);
#endif
		}
		OcctSignalScope(const OcctSignalScope &) = delete;
		OcctSignalScope &operator=(const OcctSignalScope &) = delete;

	private:
#ifdef _WIN32
		LPTOP_LEVEL_EXCEPTION_FILTER m_filter = nullptr;
		void (*m_handlers[sizeof(kOcctSignals) / sizeof(kOcctSignals[0])])(int) = {};
#else
		struct sigaction m_actions[sizeof(kOcctSignals) / sizeof(kOcctSignals[0])];
#endif
};
#endif
}

/**
	@brief PanelStep::modelDirs
	The folders that hold the STEP models of the parts: QET_3D_DIR, the
	folder "3D" next to the company collection and the one next to the
	user collection. A model is kept there as <manufacturer>/<order number>.stp.
*/
QStringList PanelStep::modelDirs()
{
	QStringList dirs;
	const QString env = qEnvironmentVariable("QET_3D_DIR");
	if (!env.isEmpty()) dirs << QDir::fromNativeSeparators(env);
	for (const QString &collection : {QETApp::companyElementsDir(), QETApp::customElementsDir()}) {
		QDir d(collection);
		if (collection.isEmpty() || !d.cdUp()) continue;
		const QString p = d.filePath(QStringLiteral("3D"));
		if (QFileInfo(p).isDir() && !dirs.contains(p)) dirs << p;
	}
	return dirs;
}

namespace {
	/// an order number without its separators: 3RT2015-1BB41 = 3RT20151BB41
QString orderKey(const QString &s)
{
	static const QRegularExpression other(QStringLiteral("[^A-Z0-9]"));
	return s.toUpper().remove(other);
}
}

/**
	@brief PanelStep::findModel
	The STEP model of the part with the order number @p reference in the
	model folders, found with or without its dashes and dots; a model in
	the folder of @p manufacturer is taken first. Empty when there is none.
*/
QString PanelStep::findModel(const QString &reference, const QString &manufacturer)
{
	const QString key = orderKey(reference);
	if (key.isEmpty()) return QString();
		// order number -> files, made again when a model folder changed
	static QHash<QString, QStringList> index;
	static QHash<QString, QDateTime> stamps;
	const QStringList dirs = modelDirs();
	bool changed = stamps.size() != dirs.size();
	for (const QString &d : dirs) {
		QDateTime newest = QFileInfo(d).lastModified();
		for (const QFileInfo &sub : QDir(d).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
			newest = qMax(newest, sub.lastModified());
		if (stamps.value(d) != newest) {changed = true; stamps.insert(d, newest);}
	}
	if (changed) {
		index.clear();
		for (const QString &d : dirs) {
			QDirIterator it(d, {QStringLiteral("*.stp"), QStringLiteral("*.step"), QStringLiteral("*.STP"), QStringLiteral("*.STEP"),
								QStringLiteral("*.e3d"), QStringLiteral("*.E3D"), QStringLiteral("*.E3d"),
								QStringLiteral("*.glb"), QStringLiteral("*.GLB"), QStringLiteral("*.stl"), QStringLiteral("*.STL")},
							QDir::Files, QDirIterator::Subdirectories);
			while (it.hasNext()) {
				const QString f = it.next();
				index[orderKey(QFileInfo(f).completeBaseName())] << f;
			}
		}
			// a STEP model before EPLAN's .e3d of the same part, and
			// both before a plain mesh (STL, glTF)
		auto rank = [](const QString &f) {
			const QString x = QFileInfo(f).suffix().toLower();
			return x == QLatin1String("stp") || x == QLatin1String("step") ? 0 : x == QLatin1String("e3d") ? 1 : 2;
		};
		for (auto it = index.begin(); it != index.end(); ++it)
			std::stable_sort(it->begin(), it->end(), [rank](const QString &a, const QString &b) {
				return rank(a) < rank(b);
			});
	}
	QStringList files = index.value(key);
	if (files.isEmpty()) {
			// same housing, other order number (e.g. SIRIUS by frame size):
			// "gleiche_modelle.txt" in a model folder, lines
			// "<order number or prefix*> = <order number of the model>"
		static QHash<QString, QString> same;			// key -> model key
		static QList<QPair<QString, QString>> prefixes;	// prefix -> model key
		if (changed || (same.isEmpty() && prefixes.isEmpty())) {
			same.clear();
			prefixes.clear();
			for (const QString &d : dirs) {
				QFile f(QDir(d).filePath(QStringLiteral("gleiche_modelle.txt")));
				if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
				const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
				for (QString line : lines) {
					line = line.section(QLatin1Char('#'), 0, 0).trimmed();
					const int eq = line.indexOf(QLatin1Char('='));
					if (eq < 1) continue;
					const QString left = line.left(eq).trimmed();
					const QString model = orderKey(line.mid(eq + 1));
					if (left.endsWith(QLatin1Char('*')))
						prefixes << qMakePair(orderKey(left.chopped(1)), model);
					else
						same.insert(orderKey(left), model);
				}
			}
				// longest prefix first
			std::sort(prefixes.begin(), prefixes.end(),
					  [](const auto &a, const auto &b) {return a.first.size() > b.first.size();});
		}
		QString model = same.value(key);
		if (model.isEmpty())
			for (const auto &p : prefixes)
				if (key.startsWith(p.first)) {model = p.second; break;}
		files = index.value(model);
	}
	if (files.isEmpty()) return QString();
	const QString maker = orderKey(manufacturer);
	if (!maker.isEmpty())
		for (const QString &f : files)
			if (orderKey(QFileInfo(f).dir().dirName()).startsWith(maker.left(5))
				|| maker.startsWith(orderKey(QFileInfo(f).dir().dirName()).left(5)))
				return f;
	return files.first();
}

/**
	@brief PanelStep::thinnestSide
	The smallest side of the model's bounding box in mm (a terminal's width
	along the rail), 0 when the model cannot be read. Kept per file.
*/
double PanelStep::thinnestSide(const QString &path)
{
	static QHash<QString, double> sides;
	const QString key = QFileInfo(path).absoluteFilePath();
	auto it = sides.constFind(key);
	if (it != sides.constEnd()) return it.value();
	const PanelMesh mesh = load(path);
	double side = 0;
	if (!mesh.isEmpty()) {
		const QVector3D s = mesh.max - mesh.min;
		side = qMin(double(s.x()), qMin(double(s.y()), double(s.z())));
	}
	sides.insert(key, side);
	return side;
}

/**
	@brief PanelStep::size
	The bounding box of the model in mm (its own axes), null when it cannot
	be read. Kept per file.
*/
QVector3D PanelStep::size(const QString &path)
{
	static QHash<QString, QVector3D> sizes;
	const QString key = QFileInfo(path).absoluteFilePath();
	auto it = sizes.constFind(key);
	if (it != sizes.constEnd()) return it.value();
	const PanelMesh mesh = load(path);
	const QVector3D s = mesh.isEmpty() ? QVector3D() : mesh.max - mesh.min;
	sizes.insert(key, s);
	return s;
}

bool PanelStep::available()
{
#ifdef QET_WITH_OCCT
	return true;
#else
	return false;
#endif
}

/**
	@brief PanelStep::load
	Read @p path, mesh every face (chord tolerance about a 500th of the
	model size, at least 0.1 mm) and return the triangles in millimetres.
	An empty mesh says it could not be read; @p error says why.
*/
PanelMesh PanelStep::load(const QString &path, QString *error)
{
	const QString key = QFileInfo(path).absoluteFilePath();
	auto it = cache().constFind(key);
	if (it != cache().constEnd()) return it.value();

		// a simplified mesh an add-on made for this model
	if (resolver()) {
		const QString made = resolver()(key);
		if (!made.isEmpty() && made != key) {
			PanelMesh m = load(made, error);
			if (!m.isEmpty()) {
				cache().insert(key, m);
				return m;
			}
		}
	}

	const QString suffix = QFileInfo(path).suffix().toLower();
	if (suffix == QLatin1String("stl") || suffix == QLatin1String("glb")) {
		QFile f(path);
		if (!f.open(QIODevice::ReadOnly)) {
			if (error) *error = QObject::tr("File not found: %1").arg(path);
			return PanelMesh();
		}
		const QByteArray data = f.readAll();
		const PanelMesh m = suffix == QLatin1String("stl") ? readStl(data, error) : readGlb(data, error);
		if (!m.isEmpty()) cache().insert(key, m);
		return m;
	}

		// EPLAN's own 3D (.e3d), read without Open CASCADE
	if (path.endsWith(QLatin1String(".e3d"), Qt::CaseInsensitive)) {
		const PanelMesh e3d = PanelE3d::readFile(path, error);
		if (!e3d.isEmpty()) cache().insert(key, e3d);
		return e3d;
	}

	PanelMesh mesh;
#ifdef QET_WITH_OCCT
		// The STEP reader recurses deeply on big assemblies; on the main
		// thread (and inside a script) the default stack is too small and
		// some manufacturer models crash it. Read on a thread of its own
		// with a large stack.
	if (!QThread::currentThread()->property("qet_step_reader").toBool()) {
		QString thread_error;
		QThread *thread = QThread::create([&]() {
			QThread::currentThread()->setProperty("qet_step_reader", true);
				// Open CASCADE's signal handling only while it reads: see
				// OcctSignalScope
			const OcctSignalScope signal_scope;
#ifdef _WIN32
			_clearfp();
			_controlfp(_MCW_EM, _MCW_EM);
#endif
			mesh = load(path, &thread_error);
		});
		thread->setStackSize(256u * 1024u * 1024u);
		thread->start();
		thread->wait();
		delete thread;
		if (error) *error = thread_error;
		return mesh;
	}
	if (!QFileInfo::exists(path)) {
		if (error) *error = QObject::tr("File not found: %1").arg(path);
		return mesh;
	}
	try {
		STEPControl_Reader reader;
		if (reader.ReadFile(path.toUtf8().constData()) != IFSelect_RetDone) {
			if (error) *error = QObject::tr("Not a readable STEP file: %1").arg(path);
			return mesh;
		}
		reader.TransferRoots();
		const TopoDS_Shape shape = reader.OneShape();
		if (shape.IsNull()) {
			if (error) *error = QObject::tr("The STEP file holds no shape: %1").arg(path);
			return mesh;
		}
		Bnd_Box box;
		BRepBndLib::Add(shape, box);
		double x0, y0, z0, x1, y1, z1;
		box.Get(x0, y0, z0, x1, y1, z1);
		const double size = QVector3D(float(x1 - x0), float(y1 - y0), float(z1 - z0)).length();
		BRepMesh_IncrementalMesh mesher(shape, qMax(0.1, size / 500.0), false, 0.5);
		Q_UNUSED(mesher)

		QVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
		for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next())
		{
			const TopoDS_Face face = TopoDS::Face(ex.Current());
			TopLoc_Location location;
			const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, location);
			if (tri.IsNull()) continue;
			const gp_Trsf trsf = location.Transformation();
			const bool reversed = face.Orientation() == TopAbs_REVERSED;
			for (int i = 1; i <= tri->NbTriangles(); ++i)
			{
				int n1, n2, n3;
				tri->Triangle(i).Get(n1, n2, n3);
				if (reversed) std::swap(n2, n3);
				QVector3D p[3];
				const int idx[3] = {n1, n2, n3};
				for (int k = 0; k < 3; ++k) {
					const gp_Pnt q = tri->Node(idx[k]).Transformed(trsf);
					p[k] = QVector3D(float(q.X()), float(q.Y()), float(q.Z()));
					lo.setX(qMin(lo.x(), p[k].x())); lo.setY(qMin(lo.y(), p[k].y())); lo.setZ(qMin(lo.z(), p[k].z()));
					hi.setX(qMax(hi.x(), p[k].x())); hi.setY(qMax(hi.y(), p[k].y())); hi.setZ(qMax(hi.z(), p[k].z()));
				}
				const QVector3D n = QVector3D::normal(p[0], p[1], p[2]);
				for (int k = 0; k < 3; ++k) {mesh.vertices << p[k]; mesh.normals << n;}
			}
		}
		mesh.min = lo;
		mesh.max = hi;
		if (mesh.isEmpty() && error) *error = QObject::tr("The STEP file has no faces to show: %1").arg(path);
	} catch (const Standard_Failure &failure) {
		if (error) *error = QObject::tr("Open CASCADE could not read %1: %2")
								.arg(path, QString::fromUtf8(failure.GetMessageString()));
		mesh = PanelMesh();
	}
#else
	if (error) *error = QObject::tr("This QElectroTech was built without STEP support (Open CASCADE).");
#endif
	if (!mesh.isEmpty()) cache().insert(key, mesh);
	return mesh;
}

QStringList PanelStep::meshSuffixes()
{
	return {QStringLiteral("stl"), QStringLiteral("glb")};
}

void PanelStep::setMeshResolver(MeshResolver r)
{
	resolver() = std::move(r);
}

void PanelStep::forget(const QString &path)
{
	cache().remove(QFileInfo(path).absoluteFilePath());
}

/**
	@brief PanelStep::readStl
	Binary STL (80-byte header, count, 50 bytes per triangle) or text STL
	("solid ... facet normal ... vertex ..."), units as written.
*/
PanelMesh PanelStep::readStl(const QByteArray &data, QString *error)
{
	PanelMesh m;
	if (data.size() >= 84) {
		quint32 count;
		memcpy(&count, data.constData() + 80, 4);
		count = qFromLittleEndian(count);
		if (qint64(84) + qint64(count) * 50 == data.size() && count > 0) {
			m.vertices.reserve(int(count) * 3);
			for (quint32 i = 0; i < count; ++i) {
				const char *t = data.constData() + 84 + qint64(i) * 50;
				float f[12];
				for (int k = 0; k < 12; ++k) {
					quint32 raw;
					memcpy(&raw, t + 4 * k, 4);
					raw = qFromLittleEndian(raw);
					memcpy(&f[k], &raw, 4);
				}
				for (int v = 0; v < 3; ++v)
					m.vertices << QVector3D(f[3 + 3 * v], f[4 + 3 * v], f[5 + 3 * v]);
			}
			finish(&m);
			return m;
		}
	}
	if (!data.trimmed().startsWith("solid")) {
		if (error) *error = QObject::tr("Not an STL file.");
		return m;
	}
	static const QRegularExpression vertex(QStringLiteral("vertex\\s+(\\S+)\\s+(\\S+)\\s+(\\S+)"));
	auto it = vertex.globalMatch(QString::fromLatin1(data));
	while (it.hasNext()) {
		const auto mt = it.next();
		m.vertices << QVector3D(mt.captured(1).toFloat(), mt.captured(2).toFloat(), mt.captured(3).toFloat());
	}
	m.vertices.resize(m.vertices.size() - m.vertices.size() % 3);
	if (m.vertices.isEmpty()) {
		if (error) *error = QObject::tr("The STL file has no triangles.");
		return m;
	}
	finish(&m);
	return m;
}

/**
	@brief PanelStep::readGlb
	Binary glTF 2.0: every mesh primitive of mode TRIANGLES with float
	POSITION, optional float NORMAL and unsigned indices, placed by the
	node matrices or translation/rotation/scale, coloured by the
	material's baseColorFactor. Textures are not read. glTF is in metres:
	positions are multiplied by 1000, unless the asset says
	"extras": {"unit": "mm"} (as QElectroTech's own export does).
*/
PanelMesh PanelStep::readGlb(const QByteArray &data, QString *error)
{
	PanelMesh m;
	auto fail = [&](const QString &e) { if (error) *error = e; return PanelMesh(); };
	if (data.size() < 20 || !data.startsWith("glTF")) return fail(QObject::tr("Not a binary glTF file."));
	auto u32 = [&](qint64 at) {
		quint32 v;
		memcpy(&v, data.constData() + at, 4);
		return qFromLittleEndian(v);
	};
	if (u32(4) != 2) return fail(QObject::tr("Only glTF 2.0 is read."));
	qint64 at = 12;
	QJsonObject json;
	QByteArray bin;
	while (at + 8 <= data.size()) {
		const quint32 len = u32(at), type = u32(at + 4);
		if (at + 8 + len > data.size()) return fail(QObject::tr("The glTF file is cut short."));
		if (type == 0x4E4F534A) json = QJsonDocument::fromJson(data.mid(at + 8, len)).object();
		else if (type == 0x004E4942) bin = data.mid(at + 8, len);
		at += 8 + len;
	}
	const QJsonArray accessors = json.value(QStringLiteral("accessors")).toArray();
	const QJsonArray views = json.value(QStringLiteral("bufferViews")).toArray();
	const QJsonArray meshes = json.value(QStringLiteral("meshes")).toArray();
	const QJsonArray materials = json.value(QStringLiteral("materials")).toArray();
	const QJsonArray nodes = json.value(QStringLiteral("nodes")).toArray();
	const bool mm = json.value(QStringLiteral("asset")).toObject().value(QStringLiteral("extras")).toObject()
			.value(QStringLiteral("unit")).toString() == QLatin1String("mm");
	const float scale = mm ? 1.0f : 1000.0f;

		// one accessor as numbers; false if it is not something we read
	auto read = [&](int index, QVector<float> *out, int *components) {
		const QJsonObject a = accessors.at(index).toObject();
		const QString type = a.value(QStringLiteral("type")).toString();
		const int comp = type == QLatin1String("SCALAR") ? 1 : type == QLatin1String("VEC3") ? 3 : type == QLatin1String("VEC4") ? 4 : 0;
		const int ctype = a.value(QStringLiteral("componentType")).toInt();
		const int count = a.value(QStringLiteral("count")).toInt();
		if (!comp || count <= 0 || !a.contains(QStringLiteral("bufferView"))) return false;
		const QJsonObject v = views.at(a.value(QStringLiteral("bufferView")).toInt()).toObject();
		const int size = ctype == 5126 || ctype == 5125 ? 4 : ctype == 5123 ? 2 : ctype == 5121 ? 1 : 0;
		if (!size) return false;
		const qint64 base = qint64(v.value(QStringLiteral("byteOffset")).toInt()) + a.value(QStringLiteral("byteOffset")).toInt();
		const int stride = v.value(QStringLiteral("byteStride")).toInt(comp * size);
		if (base + qint64(count - 1) * stride + comp * size > bin.size()) return false;
		out->resize(count * comp);
		for (int i = 0; i < count; ++i)
			for (int c = 0; c < comp; ++c) {
				const char *p = bin.constData() + base + qint64(i) * stride + c * size;
				float f = 0;
				if (ctype == 5126) { quint32 r; memcpy(&r, p, 4); r = qFromLittleEndian(r); memcpy(&f, &r, 4); }
				else if (ctype == 5125) { quint32 r; memcpy(&r, p, 4); f = float(qFromLittleEndian(r)); }
				else if (ctype == 5123) { quint16 r; memcpy(&r, p, 2); f = float(qFromLittleEndian(r)); }
				else f = float(quint8(*p));
				(*out)[i * comp + c] = f;
			}
		*components = comp;
		return true;
	};

	std::function<void(int, const QMatrix4x4 &)> visit = [&](int n, const QMatrix4x4 &parent) {
		const QJsonObject node = nodes.at(n).toObject();
		QMatrix4x4 local;
		const QJsonArray mat = node.value(QStringLiteral("matrix")).toArray();
		if (mat.size() == 16) {
			float v[16];
			for (int i = 0; i < 16; ++i) v[i] = float(mat.at(i).toDouble());
			local = QMatrix4x4(v).transposed();	// glTF is column-major
		} else {
			const QJsonArray t = node.value(QStringLiteral("translation")).toArray();
			const QJsonArray r = node.value(QStringLiteral("rotation")).toArray();
			const QJsonArray sc = node.value(QStringLiteral("scale")).toArray();
			if (t.size() == 3) local.translate(float(t[0].toDouble()), float(t[1].toDouble()), float(t[2].toDouble()));
			if (r.size() == 4) local.rotate(QQuaternion(float(r[3].toDouble()), float(r[0].toDouble()),
								    float(r[1].toDouble()), float(r[2].toDouble())));
			if (sc.size() == 3) local.scale(float(sc[0].toDouble()), float(sc[1].toDouble()), float(sc[2].toDouble()));
		}
		const QMatrix4x4 world = parent * local;
		if (node.contains(QStringLiteral("mesh"))) {
			const QJsonArray prims = meshes.at(node.value(QStringLiteral("mesh")).toInt()).toObject()
					.value(QStringLiteral("primitives")).toArray();
			for (const QJsonValue &pv : prims) {
				const QJsonObject p = pv.toObject();
				if (p.value(QStringLiteral("mode")).toInt(4) != 4) continue;
				const QJsonObject attr = p.value(QStringLiteral("attributes")).toObject();
				QVector<float> pos, nor, idx;
				int pc = 0, nc = 0, ic = 0;
				if (!read(attr.value(QStringLiteral("POSITION")).toInt(-1), &pos, &pc) || pc != 3) continue;
				const bool has_n = attr.contains(QStringLiteral("NORMAL"))
						&& read(attr.value(QStringLiteral("NORMAL")).toInt(), &nor, &nc) && nc == 3;
				const bool has_i = p.contains(QStringLiteral("indices"))
						&& read(p.value(QStringLiteral("indices")).toInt(), &idx, &ic) && ic == 1;
				QColor colour;
				if (p.contains(QStringLiteral("material"))) {
					const QJsonArray f = materials.at(p.value(QStringLiteral("material")).toInt()).toObject()
							.value(QStringLiteral("pbrMetallicRoughness")).toObject()
							.value(QStringLiteral("baseColorFactor")).toArray();
					if (f.size() == 4) colour = QColor::fromRgbF(float(f[0].toDouble()), float(f[1].toDouble()),
										     float(f[2].toDouble()), float(f[3].toDouble()));
				}
				const int n_vertices = pos.size() / 3;
				const int count = has_i ? idx.size() : n_vertices;
				const QMatrix3x3 nm = world.normalMatrix();
				for (int k = 0; k + 2 < count; k += 3) {
					for (int j = 0; j < 3; ++j) {
						const int v = has_i ? int(idx[k + j]) : k + j;
						if (v < 0 || v >= n_vertices) return;
						m.vertices << world.map(QVector3D(pos[v * 3], pos[v * 3 + 1], pos[v * 3 + 2])) * scale;
						if (has_n) {
							const QVector3D q(nor[v * 3], nor[v * 3 + 1], nor[v * 3 + 2]);
							m.normals << QVector3D(nm(0, 0) * q.x() + nm(0, 1) * q.y() + nm(0, 2) * q.z(),
									       nm(1, 0) * q.x() + nm(1, 1) * q.y() + nm(1, 2) * q.z(),
									       nm(2, 0) * q.x() + nm(2, 1) * q.y() + nm(2, 2) * q.z()).normalized();
						}
						m.colors << colour;
					}
				}
				if (!has_n) m.normals.clear();
			}
		}
		for (const QJsonValue &c : node.value(QStringLiteral("children")).toArray()) visit(c.toInt(), world);
	};

	QJsonArray roots;
	const QJsonArray scenes = json.value(QStringLiteral("scenes")).toArray();
	if (!scenes.isEmpty())
		roots = scenes.at(json.value(QStringLiteral("scene")).toInt(0)).toObject().value(QStringLiteral("nodes")).toArray();
	else for (int i = 0; i < nodes.size(); ++i) roots << i;
	for (const QJsonValue &r : roots) visit(r.toInt(), QMatrix4x4());
	if (m.vertices.isEmpty()) return fail(QObject::tr("The glTF file has no triangles that can be shown."));
	bool any = false;
	for (const QColor &c : std::as_const(m.colors)) if (c.isValid()) { any = true; break; }
	if (!any) m.colors.clear();
	finish(&m);
	return m;
}
