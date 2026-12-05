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
#include "addonhost.h"

#include "../diagram.h"
#include "../diagramview.h"
#include "../qetapp.h"
#include "../qetdiagrameditor.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetproject.h"
#include "../qetversion.h"
#include "../scripting/qetscriptapi.h"
#include "addonapi.h"
#include "addonapicompat.h"
#include "addonextensions.h"
#include "addonhooks.h"
#include "addonmanifest.h"
#include "addonprocess.h"
#include "addonregistry.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProgressDialog>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSettings>
#include <QUndoStack>
#include <QUuid>

#include <memory>

namespace {
	// JSON-RPC 2.0 and our own codes, documented in dev_doc/addons/protocol.md
	enum Code {
		ParseError = -32700, InvalidRequest = -32600, MethodNotFound = -32601,
		InvalidParams = -32602, InternalError = -32603,
		Unauthenticated = -32001, PermissionDenied = -32002, Busy = -32003,
		NoProject = -32004, NoTransaction = -32005, CallFailed = -32006,
		Unsupported = -32007, Overloaded = -32008
	};
	constexpr int MaxLine = 16 * 1024 * 1024;	///< larger data goes by file
	constexpr int MaxQueuedEvents = 500;
	constexpr int MergeMs = 50;
	constexpr int TransactionIdleMs = 120000;

	QString randomHex(int bytes)
	{
		QByteArray b(bytes, Qt::Uninitialized);
		for (int i = 0; i < bytes; ++i) b[i] = char(QRandomGenerator::system()->bounded(256));
		return QString::fromLatin1(b.toHex());
	}

	QString compact(const QJsonObject &o)
	{
		return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
	}

	bool usable(const QString &permission)
	{
		return !permission.isEmpty() && permission != QLatin1String("blocked");
	}

	/// the permission of API method @p method: of the core, else of the
	/// extension that has it (AddonExtensions)
	QString permissionOf(const QString &method)
	{
		const QString p = AddonApi::permissionTable().value(method);
		if (usable(p)) return p;
		if (const AddonExtensions::Api *e = AddonExtensions::apiFor(method))
			return e->permissions.value(method);
		return p;
	}

}

AddonHost &AddonHost::instance()
{
	static AddonHost *host = new AddonHost;
	return *host;
}

AddonHost::AddonHost()
{
#ifdef QET_ADDON_EDITION_API
		// the edition's own script API methods: its API extension, on
		// the same object as the core API (gen_api_table.py)
	AddonExtensions::Api edition;
	edition.name = AddonApi::editionName();
	edition.version = AddonApi::editionVersion();
	edition.title = AddonApi::editionTitle();
	edition.meta = &QetScriptApi::staticMetaObject;
	edition.permissions = AddonApi::editionTable();
	edition.make = [](QETProject *project, DiagramView *view, QStringList *log, bool grouped) -> QObject * {
		auto *api = new QetScriptApi(project, view);
		api->setLive(log);
		api->setUndoGrouped(grouped);
		return api;
	};
	QString why;
	if (!AddonExtensions::registerApi(edition, &why))
		qWarning() << "add-ons: the edition API" << edition.name << "is not registered:" << why;
#endif
	AddonHooks &hooks = AddonHooks::instance();
	connect(&hooks, &AddonHooks::opened, this, [this](QETProject *p) {
		watchProject(p);
		emitEvent(QStringLiteral("project.opened"), {{QStringLiteral("title"), p->title()},
			{QStringLiteral("path"), p->filePath()}}, p);
	});
	connect(&hooks, &AddonHooks::closed, this, [this](QETProject *p) {
		for (Session *s : std::as_const(m_sessions))
			if (s->transaction && s->transaction->project == p)
				abortTransaction(s, tr("the project was closed"));
		emitEvent(QStringLiteral("project.closed"), {}, p);
		m_elements.remove(p);
		m_conductors.remove(p);
		m_loaded.remove(p);
		delete m_diff_timers.take(p);
	});
	connect(&hooks, &AddonHooks::saved, this, [this](QETProject *p) {
		emitEvent(QStringLiteral("project.saved"), {{QStringLiteral("path"), p->filePath()}}, p);
	});
	connect(&hooks, &AddonHooks::activated, this, [this](DiagramView *v) {
		if (!v || !v->diagram()) return;
		Diagram *d = v->diagram();
		QETProject *p = d->project();
		emitEvent(QStringLiteral("folio.activated"), {
			{QStringLiteral("folio"), p ? int(p->folios().indexOf(d)) : -1},
			{QStringLiteral("folioUuid"), d->uuid().toString()}}, p);
	});
	connect(&hooks, &AddonHooks::simulation, this, [this](bool running) {
		emitEvent(running ? QStringLiteral("simulation.started") : QStringLiteral("simulation.stopped"), {});
	});
	connect(&AddonRegistry::instance(), &AddonRegistry::settingChanged, this,
		[this](const QString &id, const QString &key, const QVariant &value) {
		for (Session *s : std::as_const(m_sessions)) {
			if (s->addon != id || !s->subscriptions.contains(QStringLiteral("settings.changed"))) continue;
			send(s, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
				 {QStringLiteral("method"), QStringLiteral("event")},
				 {QStringLiteral("params"), QJsonObject{{QStringLiteral("name"), QStringLiteral("settings.changed")},
					{QStringLiteral("data"), QJsonObject{{QStringLiteral("key"), key},
						{QStringLiteral("value"), AddonApi::toJson(value)}}}}}});
		}
	});
}

AddonHost::~AddonHost()
{
	shutdown();
}

bool AddonHost::enabled()
{
	if (qEnvironmentVariableIntValue("QET_ENABLE_ADDONS") == 1) return true;
	return QSettings().value(QStringLiteral("addons/enabled"), false).toBool();
}

void AddonHost::setEnabled(bool on)
{
	QSettings().setValue(QStringLiteral("addons/enabled"), on);
}

QETDiagramEditor *AddonHost::editor() const
{
	return m_editor;
}

void AddonHost::setEditor(QETDiagramEditor *editor)
{
	m_editor = editor;
}

bool AddonHost::isListening() const
{
	return m_server && m_server->isListening();
}

QString AddonHost::socketName() const
{
	return m_server ? m_server->fullServerName() : QString();
}

bool AddonHost::start(QString *error)
{
	if (!enabled()) {
		if (error) *error = tr("Add-ons are switched off.");
		return false;
	}
	AddonRegistry::instance().reload();
	if (!m_server) {
		m_server = new QLocalServer(this);
		m_server->setSocketOptions(QLocalServer::UserAccessOption);
		const QString name = QStringLiteral("qet-addons-%1-%2")
				.arg(QCoreApplication::applicationPid()).arg(randomHex(8));
		if (!m_server->listen(name)) {
			if (error) *error = m_server->errorString();
			delete m_server;
			m_server = nullptr;
			return false;
		}
		connect(m_server, &QLocalServer::newConnection, this, &AddonHost::newConnection);
		for (QETProject *p : QETApp::registeredProjects()) watchProject(p);
	}
	for (const AddonRegistry::Entry &e : AddonRegistry::instance().entries())
		if (e.runnable() && e.manifest.mode() == QLatin1String("service") && !isRunning(e.manifest.id()))
			startService(e.manifest.id());
	return true;
}

void AddonHost::shutdown()
{
	for (int sid : m_sessions.keys())
		if (Session *s = m_sessions.value(sid)) closeSession(s, QStringLiteral("QElectroTech is closing"));
	for (const QPointer<AddonProcess> &p : std::as_const(m_services)) if (p) p->stop(500);
	for (const QPointer<AddonProcess> &p : std::as_const(m_actions)) if (p) p->stop(500);
	if (m_server) m_server->close();
}

QString AddonHost::newToken(const QString &id)
{
	const QString token = randomHex(32);
	m_tokens.insert(token, id);
	return token;
}

bool AddonHost::startService(const QString &id, QString *error)
{
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(id);
	if (!e || !e->runnable()) {
		if (error) *error = e ? (e->problem.isEmpty() ? tr("%1 is off or not agreed to.").arg(id) : e->problem)
				      : tr("No add-on %1.").arg(id);
		return false;
	}
	if (!isListening() && !start(error)) return false;
	auto *p = new AddonProcess(id, newToken(id), socketName(), QJsonObject(), this);
	connect(p, &AddonProcess::finished, this, &AddonHost::processEnded);
	m_services.insert(id, p);
	QString why;
	if (!p->start(&why)) {
		m_tokens.remove(p->token());
		m_services.remove(id);
		p->deleteLater();
		m_last_exit.insert(id, why);
		if (error) *error = why;
		emit addonStateChanged(id);
		return false;
	}
	emit addonStateChanged(id);
	return true;
}

void AddonHost::stopAddon(const QString &id)
{
	if (AddonProcess *p = m_services.value(id)) p->stop();
	for (const QPointer<AddonProcess> &a : std::as_const(m_actions))
		if (a && a->id() == id) a->stop();
}

bool AddonHost::isRunning(const QString &id) const
{
	if (AddonProcess *p = m_services.value(id)) if (p->isRunning()) return true;
	for (const QPointer<AddonProcess> &a : m_actions) if (a && a->id() == id && a->isRunning()) return true;
	return false;
}

QStringList AddonHost::recentLog(const QString &id) const
{
	QStringList lines = m_logs.value(id);
	if (AddonProcess *p = m_services.value(id)) lines << p->recentLog();
	for (const QPointer<AddonProcess> &a : m_actions) if (a && a->id() == id) lines << a->recentLog();
	return lines;
}

void AddonHost::processEnded(AddonProcess *process)
{
	const QString id = process->id();
	m_tokens.remove(process->token());
	QStringList &log = m_logs[id];
	log << process->recentLog();
	while (log.size() > 300) log.removeFirst();
	m_last_exit.insert(id, process->exitInfo());
	if (!m_tokens.values().contains(id))
		for (int sid : m_sessions.keys())
			if (Session *s = m_sessions.value(sid); s && s->addon == id)
				closeSession(s, QStringLiteral("process ended"));
	const bool was_service = m_services.value(id) == process;
	if (was_service) m_services.remove(id);
	m_actions.removeAll(process);
	process->deleteLater();
	emit addonStateChanged(id);

		// a crashed service comes back, three times a minute at most
	if (was_service && process->crashed() && enabled()) {
		QList<qint64> &times = m_restarts[id];
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		times.erase(std::remove_if(times.begin(), times.end(), [now](qint64 t) { return now - t > 60000; }),
			    times.end());
		if (times.size() < 3) {
			times << now;
			AddonProcess::appendLog(id, QStringLiteral("[qet] restarting after: %1").arg(process->exitInfo()));
			QTimer::singleShot(1000, this, [this, id]() { startService(id); });
		} else {
			AddonProcess::appendLog(id, QStringLiteral("[qet] crashed three times within a minute: not restarted"));
			emit uiRequest(id, QStringLiteral("ui.notify"),
				       {{QStringLiteral("level"), QStringLiteral("error")},
					{QStringLiteral("message"), tr("The add-on %1 crashed and was stopped. "
						"See its log in the add-on manager.").arg(id)}}, nullptr);
		}
	}
}

QJsonObject AddonHost::context(DiagramView *view) const
{
	QJsonObject c;
	if (!view && m_editor) view = m_editor->activeDiagramView();
	QETProject *p = m_editor ? m_editor->currentProject() : nullptr;
	if (view && view->diagram()) p = view->diagram()->project();
	if (p) {
		c.insert(QStringLiteral("project"), p->uuid().toString());
		c.insert(QStringLiteral("projectTitle"), p->title());
		c.insert(QStringLiteral("projectPath"), p->filePath());
	}
	if (view && view->diagram() && p) {
		Diagram *d = view->diagram();
		c.insert(QStringLiteral("folio"), int(p->folios().indexOf(d)));
		c.insert(QStringLiteral("folioUuid"), d->uuid().toString());
		QJsonArray selected;
		for (QGraphicsItem *item : d->selectedItems())
			if (auto *e = dynamic_cast<Element *>(item)) selected << e->uuid().toString();
		c.insert(QStringLiteral("selection"), selected);
	}
	return c;
}

bool AddonHost::runCommand(const QString &id, const QString &command, const QJsonObject &extra, QString *error)
{
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(id);
	if (!e || !e->runnable()) {
		if (error) *error = e ? e->problem : tr("No add-on %1.").arg(id);
		return false;
	}
	QJsonObject invocation = context();
	for (auto it = extra.begin(); it != extra.end(); ++it) invocation.insert(it.key(), it.value());
	invocation.insert(QStringLiteral("command"), command);
	if (e->manifest.mode() == QLatin1String("service")) {
		if (!isRunning(id) && !startService(id, error)) return false;
			// the service may not have said hello yet: request() waits;
			// a command that fails is shown, as for an action add-on
		return request(id, QStringLiteral("command.invoke"), invocation,
			       [this, id, command](const QJsonValue &, const QJsonObject &error) {
			if (error.isEmpty()) return;
			emit uiRequest(id, QStringLiteral("ui.notify"),
				       {{QStringLiteral("level"), QStringLiteral("error")},
					{QStringLiteral("message"), QStringLiteral("%1: %2").arg(command,
						error.value(QStringLiteral("message")).toString())}}, nullptr);
		});
	}
	if (!isListening() && !start(error)) return false;
	auto *p = new AddonProcess(id, newToken(id), socketName(), invocation, this);
	connect(p, &AddonProcess::finished, this, &AddonHost::processEnded);
	m_actions << p;
	QString why;
	if (!p->start(&why)) {
		m_actions.removeAll(p);
		m_tokens.remove(p->token());
		p->deleteLater();
		if (error) *error = why;
		return false;
	}
	emit addonStateChanged(id);
	return true;
}

bool AddonHost::request(const QString &id, const QString &method, const QJsonObject &params, Reply reply)
{
	Session *target = nullptr;
	for (Session *s : std::as_const(m_sessions))
		if (s->authenticated && s->addon == id) { target = s; break; }
	if (!target) {
			// a service just started has not connected yet: try for 15 s
		auto *tries = new int(0);
		auto *timer = new QTimer(this);
		timer->setInterval(100);
		connect(timer, &QTimer::timeout, this, [=]() {
			for (Session *s : std::as_const(m_sessions)) {
				if (s->authenticated && s->addon == id) {
					timer->stop();
					timer->deleteLater();
					delete tries;
					request(id, method, params, reply);
					return;
				}
			}
			if (++*tries > 150 || !isRunning(id)) {
				timer->stop();
				timer->deleteLater();
				delete tries;
				if (reply) reply(QJsonValue(), {{QStringLiteral("code"), int(Unsupported)},
					{QStringLiteral("message"), QStringLiteral("the add-on did not connect")}});
			}
		});
		timer->start();
		return true;
	}
	const qint64 rid = target->next_request++;
	if (reply) target->pending.insert(rid, reply);
	send(target, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), double(rid)},
		      {QStringLiteral("method"), method}, {QStringLiteral("params"), params}});
	return true;
}

void AddonHost::newConnection()
{
	while (QLocalSocket *socket = m_server->nextPendingConnection()) {
		auto *s = new Session;
		s->socket = socket;
		s->id = m_next_session++;
		s->flush = new QTimer(this);
		s->flush->setSingleShot(true);
		s->flush->setInterval(MergeMs);
		const int sid = s->id;
		connect(s->flush, &QTimer::timeout, this, [this, sid]() {
			Session *s = m_sessions.value(sid);
			if (!s) return;
			const QList<QJsonObject> queue = s->queue;
			s->queue.clear();
			for (const QJsonObject &e : queue)
				send(s, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
					 {QStringLiteral("method"), QStringLiteral("event")}, {QStringLiteral("params"), e}});
			if (s->dropped) {
				send(s, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
					 {QStringLiteral("method"), QStringLiteral("event")},
					 {QStringLiteral("params"), QJsonObject{{QStringLiteral("name"), QStringLiteral("events.dropped")},
						{QStringLiteral("data"), QJsonObject{{QStringLiteral("count"), s->dropped}}}}}});
				s->dropped = 0;
			}
		});
		m_sessions.insert(sid, s);
		connect(socket, &QLocalSocket::readyRead, this, [this, sid]() {
			if (Session *s = m_sessions.value(sid)) readSession(s);
		});
			// later, not inside whatever write found the socket dead:
			// the caller may still hold the session
		connect(socket, &QLocalSocket::disconnected, this, [this, sid]() {
			QMetaObject::invokeMethod(this, [this, sid]() {
				if (Session *s = m_sessions.value(sid)) closeSession(s, QStringLiteral("disconnected"));
			}, Qt::QueuedConnection);
		});
			// say hello within 10 s or go
		QTimer::singleShot(10000, this, [this, sid]() {
			Session *s = m_sessions.value(sid);
			if (s && !s->authenticated) closeSession(s, QStringLiteral("no session.hello"));
		});
		emit sessionsChanged();
	}
}

void AddonHost::readSession(Session *s)
{
	if (!s->socket) return;
	s->buffer += s->socket->readAll();
	int nl;
	while ((nl = s->buffer.indexOf('\n')) >= 0) {
		const QByteArray line = s->buffer.left(nl).trimmed();
		s->buffer.remove(0, nl + 1);
		if (line.isEmpty()) continue;
			// handled after this handler returned (see LiveServer)
		const int sid = s->id;
		s->in_flight++;
		QMetaObject::invokeMethod(this, [this, sid, line]() { handleLine(sid, line); }, Qt::QueuedConnection);
	}
	if (s->buffer.size() > MaxLine) {
		fail(s, QJsonValue(), InvalidRequest,
		     QStringLiteral("message larger than 16 MB: pass large data as a file"));
		closeSession(s, QStringLiteral("message too large"));
	}
}

void AddonHost::handleLine(int sid, const QByteArray &line)
{
	Session *s = m_sessions.value(sid);
	if (!s) return;
	s->in_flight--;
	QJsonParseError pe;
	const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
	if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
		fail(s, QJsonValue(), ParseError, QStringLiteral("not a JSON object: %1").arg(pe.errorString()));
		return;
	}
	const QJsonObject msg = doc.object();
	if (msg.value(QStringLiteral("jsonrpc")).toString() != QLatin1String("2.0")) {
		fail(s, msg.value(QStringLiteral("id")), InvalidRequest, QStringLiteral("jsonrpc must be \"2.0\""));
		return;
	}
		// an answer to one of our requests
	if (!msg.contains(QStringLiteral("method"))) {
		const qint64 rid = qint64(msg.value(QStringLiteral("id")).toDouble());
		Reply reply = s->pending.take(rid);
		if (reply) reply(msg.value(QStringLiteral("result")), msg.value(QStringLiteral("error")).toObject());
		return;
	}
	handleRequest(s, msg);
}

void AddonHost::send(Session *s, const QJsonObject &msg)
{
	if (!s || !s->socket || s->socket->state() != QLocalSocket::ConnectedState) return;
	s->socket->write(QJsonDocument(msg).toJson(QJsonDocument::Compact));
	s->socket->write("\n");
	s->socket->flush();
}

void AddonHost::respond(Session *s, const QJsonValue &id, const QJsonValue &result)
{
	if (id.isUndefined() || id.isNull()) return;	// a notification gets no answer
	send(s, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), id},
		 {QStringLiteral("result"), result}});
}

void AddonHost::fail(Session *s, const QJsonValue &id, int code, const QString &message, const QJsonValue &data)
{
	QJsonObject error{{QStringLiteral("code"), code}, {QStringLiteral("message"), message}};
	if (!data.isUndefined() && !data.isNull()) error.insert(QStringLiteral("data"), data);
	send(s, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
		 {QStringLiteral("id"), id.isUndefined() ? QJsonValue() : id},
		 {QStringLiteral("error"), error}});
}

void AddonHost::closeSession(Session *s, const QString &why)
{
		// out of the list and deaf to its socket first: rolling back below
		// writes to the socket, and a dead socket answers that with a
		// disconnected() that would close this session a second time
	if (!m_sessions.contains(s->id) || m_sessions.value(s->id) != s) return;
	m_sessions.remove(s->id);
	if (s->socket) s->socket->disconnect(this);
	if (s->transaction) abortTransaction(s, why);
	if (!s->addon.isEmpty())
		AddonProcess::appendLog(s->addon, QStringLiteral("[qet] session %1 closed: %2").arg(s->id).arg(why));
	const QHash<qint64, Reply> pending = s->pending;
	s->pending.clear();
	if (s->socket) {
		s->socket->disconnectFromServer();
		s->socket->deleteLater();
	}
	if (s->flush) s->flush->deleteLater();
	delete s;
	for (auto it = pending.begin(); it != pending.end(); ++it)
		if (it.value()) it.value()(QJsonValue(), {{QStringLiteral("code"), int(InternalError)},
			{QStringLiteral("message"), QStringLiteral("the add-on went away")}});
	emit sessionsChanged();
}

void AddonHost::handleRequest(Session *s, const QJsonObject &msg)
{
	const QJsonValue id = msg.value(QStringLiteral("id"));
	const QString method = msg.value(QStringLiteral("method")).toString();
	const QJsonValue pv = msg.value(QStringLiteral("params"));
	if (!pv.isUndefined() && !pv.isObject()) {
		fail(s, id, InvalidParams, QStringLiteral("params must be an object"));
		return;
	}
	const QJsonObject params = pv.toObject();
	int code = 0;
	QString message;

	if (!s->authenticated) {
		if (method != QLatin1String("session.hello")) {
			fail(s, id, Unauthenticated, QStringLiteral("say session.hello first"));
			closeSession(s, QStringLiteral("request before session.hello"));
			return;
		}
		const QJsonValue r = hello(s, params, &code, &message);
		if (code) {
			fail(s, id, code, message);
			closeSession(s, message);
			return;
		}
		respond(s, id, r);
		return;
	}

	auto need = [&](const QString &permission) {
		if (s->permissions.contains(permission)) return true;
		fail(s, id, PermissionDenied, QStringLiteral("%1 needs the permission \"%2\"").arg(method, permission));
		return false;
	};

	QJsonValue result;
	if (method == QLatin1String("session.hello")) {
		code = InvalidRequest;
		message = QStringLiteral("already said hello");
	} else if (method == QLatin1String("session.bye")) {
		respond(s, id, true);
		closeSession(s, QStringLiteral("bye"));
		return;
	} else if (method == QLatin1String("api.version")) {
		result = QJsonObject{{QStringLiteral("api"), AddonApiVersion::text()},
				     {QStringLiteral("protocol"), AddonApiVersion::Protocol},
				     {QStringLiteral("qet"), QetVersion::displayedVersion()}};
	} else if (method == QLatin1String("api.methods")) {
		result = apiMethods();
	} else if (method == QLatin1String("api.capabilities")) {
			// what this build has: API versions, methods, messages,
			// extensions (dev_doc/addons/capabilities.md)
		QJsonObject c = AddonExtensions::capabilities();
		c.insert(QStringLiteral("qet"), QetVersion::displayedVersion());
		c.insert(QStringLiteral("session"), QJsonObject{
			{QStringLiteral("api"), s->api},
			{QStringLiteral("permissions"), QJsonArray::fromStringList(s->permissions)}});
		result = c;
	} else if (method == QLatin1String("api.call")) {
		result = apiCall(s, params, &code, &message);
	} else if (method == QLatin1String("api.batch")) {
		result = apiBatch(s, params, &code, &message);
	} else if (method == QLatin1String("project.list") || method == QLatin1String("project.current")) {
		if (!need(QStringLiteral("project.read"))) return;
		const QJsonArray list = projects().toArray();
		if (method == QLatin1String("project.list")) result = list;
		else {
			result = QJsonValue();
			for (const QJsonValue &p : list)
				if (p.toObject().value(QStringLiteral("current")).toBool()) result = p;
		}
	} else if (method == QLatin1String("context.get")) {
		result = context();
	} else if (method == QLatin1String("transaction.begin")) {
		if (!need(QStringLiteral("project.write"))) return;
		result = beginTransaction(s, params, &code, &message);
	} else if (method == QLatin1String("transaction.commit")) {
		if (!need(QStringLiteral("project.write"))) return;
		result = endTransaction(s, true, &code, &message);
	} else if (method == QLatin1String("transaction.rollback")) {
		if (!need(QStringLiteral("project.write"))) return;
		result = endTransaction(s, false, &code, &message);
	} else if (method == QLatin1String("events.subscribe") || method == QLatin1String("events.unsubscribe")) {
		if (!need(QStringLiteral("events"))) return;
		const bool add = method == QLatin1String("events.subscribe");
		QJsonArray done;
		for (const QJsonValue &e : params.value(QStringLiteral("events")).toArray()) {
			const QString name = e.toString();
			if (!AddonManifest::eventIds().contains(name)) {
				code = InvalidParams;
				message = QStringLiteral("no event \"%1\"").arg(name);
				break;
			}
			if (add) s->subscriptions.insert(name);
			else s->subscriptions.remove(name);
			done << name;
		}
		if (!code) {
			if (add) for (QETProject *p : QETApp::registeredProjects()) scheduleDiff(p);
			result = QJsonArray::fromStringList(QStringList(s->subscriptions.begin(), s->subscriptions.end()));
		}
	} else if (method.startsWith(QLatin1String("settings."))) {
		result = settingsCall(s, method, params, &code, &message);
	} else if (method == QLatin1String("log.write")) {
		AddonProcess::appendLog(s->addon, QStringLiteral("[%1] %2")
			.arg(params.value(QStringLiteral("level")).toString(QStringLiteral("info")),
			     params.value(QStringLiteral("message")).toString().left(10000)));
		result = true;
	} else if (const AddonExtensions::Rpc *x = AddonExtensions::rpcFor(method)) {
			// messages of an extension of this build (cad.* ...)
		if (!x->permission.isEmpty() && !need(x->permission)) return;
		result = x->handler(s->addon, method, params, &code, &message);
	} else if (method.startsWith(QLatin1String("ui."))) {
		if (!need(QStringLiteral("ui"))) return;
		static const QStringList ui{QStringLiteral("ui.notify"), QStringLiteral("ui.status"),
			QStringLiteral("ui.progress"), QStringLiteral("ui.dialog"), QStringLiteral("ui.message"),
			QStringLiteral("ui.chooseFile"), QStringLiteral("ui.dock"), QStringLiteral("ui.openProject"),
			QStringLiteral("ui.reloadCollection")};
		if (!ui.contains(method)) {
			fail(s, id, MethodNotFound, QStringLiteral("no method \"%1\"").arg(method));
			return;
		}
		const int sid = s->id;
		const QJsonValue rid = id;
		emit uiRequest(s->addon, method, params,
			       [this, sid, rid](const QJsonValue &r, const QString &error) {
			Session *s = m_sessions.value(sid);
			if (!s) return;
			if (error.isEmpty()) respond(s, rid, r);
			else fail(s, rid, CallFailed, error);
		});
		return;	// answered when the user is done
	} else {
		code = MethodNotFound;
		message = QStringLiteral("no method \"%1\"").arg(method);
	}
	if (code) fail(s, id, code, message);
	else respond(s, id, result);
}

QJsonValue AddonHost::hello(Session *s, const QJsonObject &params, int *code, QString *message)
{
	QJsonArray protocols = params.value(QStringLiteral("protocol")).toArray();
	if (protocols.isEmpty() && params.value(QStringLiteral("protocol")).isDouble())
		protocols << params.value(QStringLiteral("protocol"));
	bool speaks = false;
	for (const QJsonValue &p : protocols) if (p.toInt() == AddonApiVersion::Protocol) speaks = true;
	if (!speaks) {
		*code = Unsupported;
		*message = QStringLiteral("this QElectroTech speaks protocol %1").arg(AddonApiVersion::Protocol);
		return QJsonValue();
	}
	const QString token = params.value(QStringLiteral("token")).toString();
	const QString addon = m_tokens.value(token);
	if (token.isEmpty() || addon.isEmpty()) {
		*code = Unauthenticated;
		*message = QStringLiteral("unknown token");
		return QJsonValue();
	}
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(addon);
	if (!e || !e->runnable()) {
		*code = Unauthenticated;
		*message = QStringLiteral("the add-on is switched off");
		return QJsonValue();
	}
		// the API it asks for, if it says
	const QString wants = params.value(QStringLiteral("api")).toString();
	if (!wants.isEmpty()) {
		const AddonVersion w = AddonVersion::parse(wants);
		if (!w.valid || !AddonApiVersion::accepts(w.parts.value(0), w.parts.value(1))) {
			*code = Unsupported;
			*message = QStringLiteral("API %1 asked, this QElectroTech has %2")
					.arg(wants, AddonApiVersion::accepted().join(QStringLiteral(", ")));
			return QJsonValue();
		}
	}
	s->addon = addon;
		// the API the session speaks: what it asks for, else what its
		// manifest names; API 1 calls go through AddonApiCompat
	s->api = wants.isEmpty() ? e->manifest.apiRequirement() : wants;
	s->permissions = e->manifest.permissions();
	s->authenticated = true;
	AddonProcess::appendLog(addon, QStringLiteral("[qet] session %1 open").arg(s->id));
	emit sessionsChanged();
	return QJsonObject{{QStringLiteral("protocol"), AddonApiVersion::Protocol},
			   {QStringLiteral("api"), AddonApiVersion::text()},
			   {QStringLiteral("accepted"), QJsonArray::fromStringList(AddonApiVersion::accepted())},
			   {QStringLiteral("qet"), QetVersion::displayedVersion()},
			   {QStringLiteral("session"), s->id},
			   {QStringLiteral("addon"), addon},
			   {QStringLiteral("permissions"), QJsonArray::fromStringList(s->permissions)},
			   {QStringLiteral("platform"), AddonManifest::currentPlatform()}};
}

QJsonValue AddonHost::apiMethods() const
{
	QJsonArray list;
	for (const AddonApi::Method &m : AddonApi::methods(&QetScriptApi::staticMetaObject)) {
		if (m.permission.isEmpty() || m.permission == QLatin1String("blocked")) continue;
		QJsonArray params;
		for (const AddonApi::Parameter &p : m.parameters)
			params << QJsonObject{{QStringLiteral("name"), p.name}, {QStringLiteral("type"), p.type}};
		list << QJsonObject{{QStringLiteral("name"), m.name}, {QStringLiteral("permission"), m.permission},
				    {QStringLiteral("params"), params}, {QStringLiteral("returns"), m.returns}};
	}
		// the methods of the API extensions of this build, with the
		// extension that has them
	for (const AddonExtensions::Api &x : AddonExtensions::apis()) {
		for (const AddonApi::Method &m : AddonApi::methods(x.meta, x.permissions)) {
			if (!usable(m.permission)) continue;
			QJsonArray params;
			for (const AddonApi::Parameter &p : m.parameters)
				params << QJsonObject{{QStringLiteral("name"), p.name}, {QStringLiteral("type"), p.type}};
			list << QJsonObject{{QStringLiteral("name"), m.name}, {QStringLiteral("permission"), m.permission},
					    {QStringLiteral("params"), params}, {QStringLiteral("returns"), m.returns},
					    {QStringLiteral("extension"), x.name}};
		}
	}
	return list;
}

QJsonValue AddonHost::projects() const
{
	QJsonArray list;
	QETProject *current = m_editor ? m_editor->currentProject() : nullptr;
	for (QETProject *p : QETApp::registeredProjects()) {
		list << QJsonObject{{QStringLiteral("id"), p->uuid().toString()},
				    {QStringLiteral("title"), p->title()},
				    {QStringLiteral("path"), p->filePath()},
				    {QStringLiteral("current"), p == current},
				    {QStringLiteral("readOnly"), p->isReadOnly()},
				    {QStringLiteral("modified"), p->projectWasModified()},
				    {QStringLiteral("folios"), int(p->folios().size())}};
	}
	return list;
}

QETProject *AddonHost::projectOf(const QJsonObject &params, QString *message) const
{
	const QString id = params.value(QStringLiteral("project")).toString();
	if (id.isEmpty()) {
		QETProject *p = m_editor ? m_editor->currentProject() : nullptr;
		if (!p) *message = QStringLiteral("no project is open");
		return p;
	}
	for (QETProject *p : QETApp::registeredProjects())
		if (p->uuid().toString() == id || p->uuid().toString(QUuid::WithoutBraces) == id) return p;
	*message = QStringLiteral("no open project %1").arg(id);
	return nullptr;
}

AddonHost::Session *AddonHost::transactionOwner(QETProject *project)
{
	for (Session *s : std::as_const(m_sessions))
		if (s->transaction && s->transaction->project == project) return s;
	return nullptr;
}

bool AddonHost::transactionOpen(QString *who) const
{
	for (const Session *s : std::as_const(m_sessions)) {
		if (!s->transaction) continue;
		if (who) {
			const AddonRegistry::Entry *e = AddonRegistry::instance().find(s->addon);
			*who = e ? e->manifest.name() : s->addon;
		}
		return true;
	}
	return false;
}

bool AddonHost::busy(QString *why) const
{
	QWidget *modal = QApplication::activeModalWidget();
	if (modal && !modal->property("qet_addon_dialog").toBool()) {
		*why = QStringLiteral("a dialog is open in QElectroTech (%1 \"%2\")")
				.arg(QString::fromLatin1(modal->metaObject()->className()), modal->windowTitle());
		return true;
	}
	return false;
}

QJsonValue AddonHost::apiCall(Session *s, const QJsonObject &params, int *code, QString *message)
{
	const bool api1 = s->api.startsWith(QLatin1String("1."));
		// an edition that keeps the API 1 form under another name
	QString method = params.value(QStringLiteral("method")).toString();
	const QString replaced = api1 ? AddonApiCompat::replacement(method) : QString();
	if (!replaced.isEmpty()) method = replaced;
	QJsonArray args = params.value(QStringLiteral("args")).toArray();
	const QString permission = permissionOf(method);
	const AddonExtensions::Api *extension = usable(AddonApi::permissionTable().value(method))
			? nullptr : AddonExtensions::apiFor(method);
	if (!usable(permission) && api1 && AddonApiCompat::inApi1(method)) {
			// written for API 1, not in this build: say what is missing
		*code = MethodNotFound;
		*message = AddonApiCompat::missingMessage(method);
		return QJsonValue();
	}
		// the permission first: an add-on without it learns nothing else
		// (not that another add-on is busy, nor which projects are open)
	for (const QString &p : permission.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
		if (!s->permissions.contains(p)) {
			*code = PermissionDenied;
			*message = QStringLiteral("\"%1\" needs the permission \"%2\"").arg(method, p);
			return QJsonValue();
		}
	}
	QETProject *project = nullptr;
	if (params.contains(QStringLiteral("project")) || permission.startsWith(QLatin1String("project."))) {
		project = projectOf(params, message);
		if (!project && permission.startsWith(QLatin1String("project."))) { *code = NoProject; return QJsonValue(); }
	} else if (m_editor) {
		project = m_editor->currentProject();
	}
	const bool writes = permission == QLatin1String("project.write");
	const bool mine = s->transaction && s->transaction->project == project;
	if (writes && project) {
		Session *owner = transactionOwner(project);
		if (owner && owner != s) {
			*code = Busy;
			*message = QStringLiteral("another add-on is changing this project");
			return QJsonValue();
		}
		QString why;
		if (!mine && busy(&why)) { *code = Busy; *message = why; return QJsonValue(); }
		if (project->isReadOnly()) { *code = CallFailed; *message = QStringLiteral("the project is read-only"); return QJsonValue(); }
	}

	QString compat_note;
	if (api1 && replaced.isEmpty()) {
		QString why;
		if (!AddonApiCompat::adaptArguments(method, &args, &compat_note, &why)) {
			*code = InvalidParams;
			*message = why;
			return QJsonValue();
		}
	}

	DiagramView *view = (m_editor && m_editor->currentProject() == project) ? m_editor->activeDiagramView() : nullptr;
	QetScriptApi api(project, view);
	QStringList log;
	api.setLive(&log);
	api.setUndoGrouped(mine);
		// an extension's method runs on an object of the extension
	std::unique_ptr<QObject> extension_object;
	if (extension) extension_object.reset(extension->make(project, view, &log, mine));
	if (extension && !extension_object) {
		*code = CallFailed;
		*message = QStringLiteral("the extension %1 is not available now").arg(extension->name);
		return QJsonValue();
	}
		// undo and redo move along the stack: never inside a step of
		// their own (QUndoStack ignores both while a macro is open)
	const bool moves_stack = method == QLatin1String("undo") || method == QLatin1String("redo");
	if (moves_stack && mine) {
		*code = Busy;
		*message = QStringLiteral("undo and redo are not possible inside a transaction");
		return QJsonValue();
	}
	QUndoStack *stack = (writes && project && !mine && !moves_stack) ? project->undoStack() : nullptr;
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(s->addon);
	if (stack) stack->beginMacro(tr("Add-on %1: %2").arg(e ? e->manifest.name() : s->addon, method));
	if (mine) s->transaction->idle.restart();

	m_origin = s->id;
	QJsonValue result;
	QString why;
	const AddonApi::CallError err = extension
		? AddonApi::call(extension_object.get(), method, args, s->permissions, &result, &why,
				 &extension->permissions)
		: AddonApi::call(&api, method, args, s->permissions, &result, &why);
	m_origin = 0;
	if (project && writes) m_diff_origin.insert(project, s->id);

	if (stack) {
		stack->endMacro();
		const QUndoCommand *macro = stack->command(stack->index() - 1);
		if (macro && macro->childCount() == 0) {
			const_cast<QUndoCommand *>(macro)->setObsolete(true);
			stack->undo();
		}
	}
	for (const QString &l : log) AddonProcess::appendLog(s->addon, QStringLiteral("[api] ") + l);
	switch (err) {
		case AddonApi::CallError::None:
			return api1 && replaced.isEmpty() ? AddonApiCompat::adaptResult(method, result, compat_note) : result;
		case AddonApi::CallError::UnknownMethod: *code = MethodNotFound; break;
		case AddonApi::CallError::BadArguments: *code = InvalidParams; break;
		case AddonApi::CallError::NoPermission: *code = PermissionDenied; break;
		case AddonApi::CallError::Failed: *code = CallFailed; break;
	}
	*message = why;
	return QJsonValue();
}

QJsonValue AddonHost::apiBatch(Session *s, const QJsonObject &params, int *code, QString *message)
{
	const QJsonArray calls = params.value(QStringLiteral("calls")).toArray();
	const bool atomic = params.value(QStringLiteral("atomic")).toBool(true);
	if (calls.size() > 10000) { *code = InvalidParams; *message = QStringLiteral("at most 10000 calls"); return QJsonValue(); }
	bool writes = false;
	for (int i = 0; i < calls.size(); ++i) {
		const QString method = calls.at(i).toObject().value(QStringLiteral("method")).toString();
		const QString permission = permissionOf(method);
			// every call's permission before the batch's own transaction
			// locks the project
		for (const QString &p : permission.split(QLatin1Char('+'), Qt::SkipEmptyParts)) {
			if (!s->permissions.contains(p)) {
				*code = PermissionDenied;
				*message = QStringLiteral("call %1 (%2): \"%2\" needs the permission \"%3\"").arg(i).arg(method, p);
				return QJsonValue();
			}
		}
		if (permission == QLatin1String("project.write")) writes = true;
	}
	const bool own = atomic && writes && !s->transaction;
	if (own) {
		QJsonObject t{{QStringLiteral("title"), params.value(QStringLiteral("title")).toString(QStringLiteral("batch"))}};
		if (params.contains(QStringLiteral("project"))) t.insert(QStringLiteral("project"), params.value(QStringLiteral("project")));
		beginTransaction(s, t, code, message);
		if (*code) return QJsonValue();
	}
	QJsonArray results;
	for (int i = 0; i < calls.size(); ++i) {
		QJsonObject c = calls.at(i).toObject();
		if (params.contains(QStringLiteral("project")) && !c.contains(QStringLiteral("project")))
			c.insert(QStringLiteral("project"), params.value(QStringLiteral("project")));
		int c_code = 0;
		QString c_message;
		const QJsonValue r = apiCall(s, c, &c_code, &c_message);
		if (c_code) {
			if (own) endTransaction(s, false, code, message);
			*code = c_code;
			*message = QStringLiteral("call %1 (%2): %3").arg(i)
				.arg(c.value(QStringLiteral("method")).toString(), c_message);
			return QJsonValue();
		}
		results << r;
	}
	if (own) {
		endTransaction(s, true, code, message);
		if (*code) return QJsonValue();
	}
	return results;
}

QJsonValue AddonHost::beginTransaction(Session *s, const QJsonObject &params, int *code, QString *message)
{
	if (s->transaction) { *code = InvalidRequest; *message = QStringLiteral("a transaction is open already"); return QJsonValue(); }
	QETProject *project = projectOf(params, message);
	if (!project) { *code = NoProject; return QJsonValue(); }
	if (transactionOwner(project)) { *code = Busy; *message = QStringLiteral("another add-on is changing this project"); return QJsonValue(); }
	QString why;
	if (busy(&why)) { *code = Busy; *message = why; return QJsonValue(); }
	if (project->isReadOnly()) { *code = CallFailed; *message = QStringLiteral("the project is read-only"); return QJsonValue(); }

	auto *t = new Transaction;
	t->project = project;
	t->id = m_next_transaction++;
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(s->addon);
	const QString name = e ? e->manifest.name() : s->addon;
	t->title = tr("Add-on %1: %2").arg(name, params.value(QStringLiteral("title")).toString(tr("changes")));
	t->idle.start();
	project->undoStack()->beginMacro(t->title);
	s->transaction = t;

		// the user's own edits must not join the add-on's undo step
	if (m_editor) {
		t->box = new QProgressDialog(tr("%1 is changing the project…").arg(name), tr("Cancel"), 0, 0, m_editor);
		t->box->setProperty("qet_addon_dialog", true);
		t->box->setWindowModality(Qt::WindowModal);
		t->box->setMinimumDuration(400);
		const int sid = s->id;
		connect(t->box, &QProgressDialog::canceled, this, [this, sid]() {
			if (Session *s = m_sessions.value(sid)) abortTransaction(s, tr("cancelled by the user"));
		});
	}
	const int sid = s->id;
	const int tid = t->id;
	auto *watch = new QTimer(this);
	watch->setInterval(5000);
	connect(watch, &QTimer::timeout, this, [this, sid, tid, watch]() {
		Session *s = m_sessions.value(sid);
		if (!s || !s->transaction || s->transaction->id != tid) { watch->deleteLater(); return; }
		if (s->transaction->idle.elapsed() > TransactionIdleMs) {
			abortTransaction(s, QStringLiteral("idle for two minutes"));
			watch->deleteLater();
		}
	});
	watch->start();
	return QJsonObject{{QStringLiteral("transaction"), t->id}, {QStringLiteral("project"), project->uuid().toString()}};
}

QJsonValue AddonHost::endTransaction(Session *s, bool commit, int *code, QString *message)
{
	Transaction *t = s->transaction;
	if (!t) { *code = NoTransaction; *message = QStringLiteral("no transaction is open"); return QJsonValue(); }
	s->transaction = nullptr;
	if (t->box) t->box->deleteLater();
	QJsonObject r{{QStringLiteral("transaction"), t->id}, {QStringLiteral("committed"), commit}};
	if (t->project) {
		QUndoStack *stack = t->project->undoStack();
		stack->endMacro();
		const QUndoCommand *macro = stack->command(stack->index() - 1);
		const int changes = macro ? macro->childCount() : 0;
		if (macro && (changes == 0 || !commit)) {
				// undone here, then dropped: obsolete commands are
				// deleted by QUndoStack::undo() without being undone
			if (!commit && changes) const_cast<QUndoCommand *>(macro)->undo();
			const_cast<QUndoCommand *>(macro)->setObsolete(true);
			stack->undo();
		}
		r.insert(QStringLiteral("changes"), commit ? changes : 0);
		m_diff_origin.insert(t->project, s->id);
		scheduleDiff(t->project);
	}
	delete t;
	return r;
}

void AddonHost::abortTransaction(Session *s, const QString &why)
{
	if (!s->transaction) return;
	const int tid = s->transaction->id;
	int code = 0;
	QString message;
	endTransaction(s, false, &code, &message);
	AddonProcess::appendLog(s->addon, QStringLiteral("[qet] transaction %1 rolled back: %2").arg(tid).arg(why));
	send(s, {{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("method"), QStringLiteral("event")},
		 {QStringLiteral("params"), QJsonObject{{QStringLiteral("name"), QStringLiteral("transaction.aborted")},
			{QStringLiteral("data"), QJsonObject{{QStringLiteral("transaction"), tid}, {QStringLiteral("reason"), why}}}}}});
}

QJsonValue AddonHost::settingsCall(Session *s, const QString &method, const QJsonObject &params,
				   int *code, QString *message)
{
	if (!s->permissions.contains(QStringLiteral("settings"))) {
		*code = PermissionDenied;
		*message = QStringLiteral("%1 needs the permission \"settings\"").arg(method);
		return QJsonValue();
	}
	AddonRegistry &r = AddonRegistry::instance();
	const QString key = params.value(QStringLiteral("key")).toString();
	if (method == QLatin1String("settings.get")) {
		if (key.isEmpty()) return QJsonObject::fromVariantMap(r.settings(s->addon));
		return AddonApi::toJson(r.setting(s->addon, key));
	}
	if (method == QLatin1String("settings.set")) {
		static const QRegularExpression ok(QStringLiteral("^[A-Za-z0-9_.-]{1,64}$"));
		if (!ok.match(key).hasMatch()) { *code = InvalidParams; *message = QStringLiteral("key must be [A-Za-z0-9_.-], at most 64"); return QJsonValue(); }
		const QJsonValue v = params.value(QStringLiteral("value"));
		if (QJsonDocument(QJsonObject{{QStringLiteral("v"), v}}).toJson().size() > 1024 * 1024) {
			*code = InvalidParams;
			*message = QStringLiteral("a setting holds at most 1 MB; keep files in QET_ADDON_DATA");
			return QJsonValue();
		}
		r.setSetting(s->addon, key, v.toVariant());
		return true;
	}
	*code = MethodNotFound;
	*message = QStringLiteral("no method \"%1\"").arg(method);
	return QJsonValue();
}

/* ---------------------------------------------------------------- events */

bool AddonHost::anyoneWants(const QString &prefix) const
{
	for (Session *s : m_sessions)
		for (const QString &e : s->subscriptions)
			if (e.startsWith(prefix)) return true;
	return false;
}

void AddonHost::watchProject(QETProject *project)
{
	if (!project || project->property("qet_addon_watched").toBool()) return;
	project->setProperty("qet_addon_watched", true);
	connect(project, &QETProject::undoStackIndexChanged, this, [this, project](int index) {
		const QUndoCommand *c = project->undoStack()->command(index - 1);
		emitEvent(QStringLiteral("project.changed"), {{QStringLiteral("undoIndex"), index},
			{QStringLiteral("text"), c ? c->text() : QString()}}, project);
		scheduleDiff(project);
	});
	auto watchFolio = [this, project](Diagram *d) {
		connect(d, &QGraphicsScene::selectionChanged, this, [this, project, d]() {
			if (!anyoneWants(QStringLiteral("selection."))) return;
			QJsonArray uuids;
			for (QGraphicsItem *item : d->selectedItems())
				if (auto *e = dynamic_cast<Element *>(item)) uuids << e->uuid().toString();
			emitEvent(QStringLiteral("selection.changed"), {{QStringLiteral("folio"), int(project->folios().indexOf(d))},
				{QStringLiteral("folioUuid"), d->uuid().toString()}, {QStringLiteral("elements"), uuids}}, project);
		});
	};
	for (Diagram *d : project->folios()) watchFolio(d);
	connect(project, &QETProject::diagramAdded, this, [watchFolio](QETProject *, Diagram *d) { watchFolio(d); });
	connect(project, &QObject::destroyed, this, [this, project]() {
		m_elements.remove(project);
		m_conductors.remove(project);
		delete m_diff_timers.take(project);
	});
	if (anyoneWants(QStringLiteral("element.")) || anyoneWants(QStringLiteral("conductor."))) diffProject(project);
}

void AddonHost::emitEvent(const QString &name, const QJsonObject &data, QETProject *project)
{
	if (m_sessions.isEmpty()) return;
	QJsonObject event{{QStringLiteral("name"), name}, {QStringLiteral("data"), data},
			  {QStringLiteral("time"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
	if (project) event.insert(QStringLiteral("project"), project->uuid().toString());
	const int origin = m_origin ? m_origin : (project ? m_diff_origin.value(project) : 0);
	if (origin) event.insert(QStringLiteral("origin"), origin);
	for (Session *s : std::as_const(m_sessions)) {
		if (!s->authenticated || !s->subscriptions.contains(name)) continue;
		if (!s->permissions.contains(QStringLiteral("events"))) continue;
		QJsonObject e = event;
		if (origin == s->id) e.insert(QStringLiteral("self"), true);
			// merge: the newest of the same event for the same thing wins
		const QString key = data.value(QStringLiteral("uuid")).toString();
		bool merged = false;
		for (QJsonObject &q : s->queue) {
			if (q.value(QStringLiteral("name")) == name
			    && q.value(QStringLiteral("data")).toObject().value(QStringLiteral("uuid")).toString() == key
			    && name != QLatin1String("element.added") && name != QLatin1String("element.removed")) {
				q = e;
				merged = true;
				break;
			}
		}
		if (!merged) {
			if (s->queue.size() >= MaxQueuedEvents) s->dropped++;
			else s->queue << e;
		}
		if (!s->flush->isActive()) s->flush->start();
	}
}

void AddonHost::scheduleDiff(QETProject *project)
{
	if (!project) return;
	if (!anyoneWants(QStringLiteral("element.")) && !anyoneWants(QStringLiteral("conductor."))) return;
	QTimer *t = m_diff_timers.value(project);
	if (!t) {
		t = new QTimer;
		t->setSingleShot(true);
		t->setInterval(100);
		connect(t, &QTimer::timeout, this, [this, project]() {
			diffProject(project);
			m_diff_origin.remove(project);
		});
		m_diff_timers.insert(project, t);
	}
	t->start();
}

void AddonHost::diffProject(QETProject *project)
{
		// what each element and conductor is now, compared with last time:
		// cheap enough after every undo step for thousands of items, and
		// right whatever changed them (user, script, add-on, undo)
	const bool first = !m_elements.contains(project);
	QHash<QString, QString> &old_e = m_elements[project];
	QHash<QString, QString> &old_c = m_conductors[project];
	QHash<QString, QString> now_e, now_c;
	QSet<QString> loaded;
	const QList<Diagram *> folios = project->folios();
	for (int i = 0; i < folios.size(); ++i) {
		Diagram *d = folios.at(i);
		const QString fu = d->uuid().toString();
		if (!d->isLoaded()) continue;
		loaded << fu;
		for (Element *e : d->elements()) {
			const DiagramContext info = e->elementInformations();
			QString sig = QStringLiteral("%1|%2|%3,%4|%5|%6").arg(fu).arg(i).arg(e->pos().x()).arg(e->pos().y())
				.arg(e->rotation()).arg(e->actualLabel());
			for (const QString &k : info.keys()) sig += QLatin1Char('|') + k + QLatin1Char('=') + info.value(k).toString();
			now_e.insert(e->uuid().toString(), sig);
		}
		for (Conductor *c : d->conductors()) {
			QDomDocument doc;
			QDomElement x = doc.createElement(QStringLiteral("p"));
			c->properties().toXml(x);
			doc.appendChild(x);
			QString sig = QStringLiteral("%1|%2|").arg(fu).arg(i);
			if (c->terminal1 && c->terminal1->parentElement()) sig += c->terminal1->parentElement()->uuid().toString();
			sig += QLatin1Char('>');
			if (c->terminal2 && c->terminal2->parentElement()) sig += c->terminal2->parentElement()->uuid().toString();
			sig += QString::number(c->terminal1 ? c->terminal1->pos().x() : 0) + doc.toString(-1);
			now_c.insert(c->uuid().toString(), sig);
		}
	}
		// a folio not loaded keeps what was known of it
	auto keep = [&loaded](const QHash<QString, QString> &old, QHash<QString, QString> &now) {
		for (auto it = old.begin(); it != old.end(); ++it)
			if (!loaded.contains(it.value().section(QLatin1Char('|'), 0, 0))) now.insert(it.key(), it.value());
	};
	keep(old_e, now_e);
	keep(old_c, now_c);
		// a folio built only now (lazy folios) was not empty before: what
		// it holds is taken as known, not as added
	QSet<QString> &was_loaded = m_loaded[project];
	const QSet<QString> newly = loaded - was_loaded;
	was_loaded = loaded;
	if (!first) {
		auto report = [&](const QString &kind, const QHash<QString, QString> &old, const QHash<QString, QString> &now) {
			for (auto it = now.begin(); it != now.end(); ++it) {
				if (newly.contains(it.value().section(QLatin1Char('|'), 0, 0)) && !old.contains(it.key())) continue;
				const QJsonObject data{{QStringLiteral("uuid"), it.key()},
					{QStringLiteral("folio"), it.value().section(QLatin1Char('|'), 1, 1).toInt()},
					{QStringLiteral("folioUuid"), it.value().section(QLatin1Char('|'), 0, 0)}};
				if (!old.contains(it.key())) emitEvent(kind + QStringLiteral(".added"), data, project);
				else if (old.value(it.key()) != it.value()) emitEvent(kind + QStringLiteral(".changed"), data, project);
			}
			for (auto it = old.begin(); it != old.end(); ++it)
				if (!now.contains(it.key()))
					emitEvent(kind + QStringLiteral(".removed"), {{QStringLiteral("uuid"), it.key()},
						{QStringLiteral("folioUuid"), it.value().section(QLatin1Char('|'), 0, 0)}}, project);
		};
		report(QStringLiteral("element"), old_e, now_e);
		report(QStringLiteral("conductor"), old_c, now_c);
	}
	old_e = now_e;
	old_c = now_c;
}
