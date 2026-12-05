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
#ifndef QET_ADDON_CLIENT_H
#define QET_ADDON_CLIENT_H

/**
	@file
	The C++ SDK for QElectroTech add-ons: a native program that QElectroTech
	starts as a process of its own ("runtime": {"type": "executable"}) and
	that talks to it over the local channel, like a Python add-on
	(dev_doc/addons/protocol.md). Header only; needs Qt Core and Qt Network
	(QLocalSocket), nothing of QElectroTech.

	@code
	QCoreApplication app(argc, argv);
	qet_addon::Addon addon;
	QString error;
	if (!addon.connectFromEnvironment(&error)) return 2;
	addon.onCommand("count", [&](const QJsonObject &) {
		const int n = addon.call("folioCount").toInt();
		addon.notify(QStringLiteral("%1 folios").arg(n));
		return QJsonValue(n);
	});
	return addon.run();
	@endcode

	An add-on that needs a method or an extension asks first
	(capabilities(), has()) or names it in "requires" of its manifest.
*/

#include <QByteArray>
#include <QDeadlineTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QLocalSocket>
#include <QString>
#include <QStringList>

#include <functional>

namespace qet_addon {

	/// the version of this SDK, the same as the API it describes
inline const char *sdkVersion() { return "2.0.0"; }

	/// error codes (dev_doc/addons/protocol.md)
enum class Code {
	None = 0, ParseError = -32700, InvalidRequest = -32600,
	MethodNotFound = -32601, InvalidParams = -32602, InternalError = -32603,
	Unauthenticated = -32001, PermissionDenied = -32002, Busy = -32003,
	NoProject = -32004, NoTransaction = -32005, CallFailed = -32006,
	Unsupported = -32007, Overloaded = -32008, ConnectionLost = -1
};

	/// how a request ended
struct Error
{
	Code code = Code::None;
	QString message;
	explicit operator bool() const { return code != Code::None; }
};

	/// one session with QElectroTech over its local channel
class Client
{
	public:
		using Handler = std::function<QJsonValue(const QJsonObject &params, Error *error)>;
		using EventHandler = std::function<void(const QJsonObject &event)>;

		~Client() { close(); }

			/**
				@brief Connect to @p socket_name and say hello with
				@p token. @p api empty: the API the manifest names.
			*/
		bool open(const QString &socket_name, const QString &token,
			  const QString &api = QString(), QString *why = nullptr)
		{
			m_socket.connectToServer(socket_name);
			if (!m_socket.waitForConnected(10000)) {
				if (why) *why = m_socket.errorString();
				return false;
			}
			QJsonObject hello{
				{QStringLiteral("token"), token},
				{QStringLiteral("protocol"), QJsonArray{1}},
				{QStringLiteral("client"), QJsonObject{
					{QStringLiteral("name"), QStringLiteral("qet_addon_cpp")},
					{QStringLiteral("version"), QString::fromLatin1(sdkVersion())}}}};
			if (!api.isEmpty()) hello.insert(QStringLiteral("api"), api);
			Error e;
			m_session = request(QStringLiteral("session.hello"), hello, &e).toObject();
			if (e) {
				if (why) *why = e.message;
				return false;
			}
			return true;
		}

		bool isOpen() const { return m_socket.state() == QLocalSocket::ConnectedState; }
		void close()
		{
			if (m_socket.state() != QLocalSocket::UnconnectedState) {
				m_socket.disconnectFromServer();
				if (m_socket.state() != QLocalSocket::UnconnectedState)
					m_socket.waitForDisconnected(1000);
			}
		}

			/// the answer to session.hello: api, session, addon, permissions
		QJsonObject session() const { return m_session; }

			/**
				@brief Send @p method and wait for its answer (at most
				@p timeout_ms; -1: no limit). Events and QElectroTech's
				own requests that arrive meanwhile wait for dispatch().
			*/
		QJsonValue request(const QString &method, const QJsonObject &params = QJsonObject(),
				   Error *error = nullptr, int timeout_ms = -1)
		{
			const qint64 id = m_next++;
			if (!send(QJsonObject{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
					      {QStringLiteral("id"), id},
					      {QStringLiteral("method"), method},
					      {QStringLiteral("params"), params}})) {
				set(error, Code::ConnectionLost, QStringLiteral("not connected"));
				return QJsonValue();
			}
			const QDeadlineTimer deadline(timeout_ms < 0 ? QDeadlineTimer::Forever
								     : QDeadlineTimer(timeout_ms));
			for (;;) {
				QJsonObject msg;
				if (!next(&msg, deadline)) {
					set(error, isOpen() ? Code::InternalError : Code::ConnectionLost,
					    isOpen() ? QStringLiteral("%1: no answer in time").arg(method)
						     : QStringLiteral("connection closed"));
					return QJsonValue();
				}
				if (msg.contains(QStringLiteral("method"))) {
					m_incoming << msg;
					continue;
				}
				if (msg.value(QStringLiteral("id")).toInteger() != id) continue;
				const QJsonObject err = msg.value(QStringLiteral("error")).toObject();
				if (!err.isEmpty()) {
					set(error, Code(err.value(QStringLiteral("code")).toInt()),
					    err.value(QStringLiteral("message")).toString());
					return QJsonValue();
				}
				set(error, Code::None, QString());
				return msg.value(QStringLiteral("result"));
			}
		}

			/// handle QElectroTech's request @p method (command.invoke ...)
		void setHandler(const QString &method, Handler handler) { m_handlers.insert(method, handler); }
			/// handle event @p name ("*": every event)
		void onEvent(const QString &name, EventHandler handler) { m_events[name] << handler; }

			/**
				@brief Handle the next event or request, waiting at most
				@p timeout_ms (-1: until one comes).
				@return false when the connection is gone
			*/
		bool dispatch(int timeout_ms = -1)
		{
			QJsonObject msg;
			if (!m_incoming.isEmpty()) {
				msg = m_incoming.takeFirst();
			} else {
				const QDeadlineTimer deadline(timeout_ms < 0 ? QDeadlineTimer::Forever
									     : QDeadlineTimer(timeout_ms));
				if (!next(&msg, deadline)) return isOpen();
				if (!msg.contains(QStringLiteral("method"))) return true;	// a late answer
			}
			const QString method = msg.value(QStringLiteral("method")).toString();
			const QJsonObject params = msg.value(QStringLiteral("params")).toObject();
			if (method == QLatin1String("event")) {
				const QString name = params.value(QStringLiteral("name")).toString();
				for (const EventHandler &h : m_events.value(name) + m_events.value(QStringLiteral("*")))
					h(params);
				return true;
			}
			const QJsonValue id = msg.value(QStringLiteral("id"));
			Error e;
			QJsonValue result;
			if (const Handler h = m_handlers.value(method)) result = h(params, &e);
			else set(&e, Code::MethodNotFound, QStringLiteral("the add-on does not handle %1").arg(method));
			if (id.isUndefined() || id.isNull()) return true;
			QJsonObject answer{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), id}};
			if (e) answer.insert(QStringLiteral("error"), QJsonObject{
				{QStringLiteral("code"), int(e.code)}, {QStringLiteral("message"), e.message}});
			else answer.insert(QStringLiteral("result"), result);
			send(answer);
			return true;
		}

	private:
		static void set(Error *e, Code code, const QString &message)
		{
			if (e) { e->code = code; e->message = message; }
		}

		bool send(const QJsonObject &msg)
		{
			if (!isOpen()) return false;
			m_socket.write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
			return m_socket.waitForBytesWritten(30000) || m_socket.bytesToWrite() == 0;
		}

			/// the next message, from the buffer or the socket
		bool next(QJsonObject *msg, const QDeadlineTimer &deadline)
		{
			for (;;) {
				const int nl = m_buffer.indexOf('\n');
				if (nl >= 0) {
					const QByteArray line = m_buffer.left(nl).trimmed();
					m_buffer.remove(0, nl + 1);
					if (line.isEmpty()) continue;
					const QJsonDocument d = QJsonDocument::fromJson(line);
					if (!d.isObject()) continue;
					*msg = d.object();
					return true;
				}
				if (!isOpen()) return false;
				const qint64 left = deadline.remainingTime();
				if (left == 0) return false;
				if (!m_socket.waitForReadyRead(left < 0 ? -1 : int(qMin<qint64>(left, 1 << 30)))) {
					if (!isOpen() || deadline.hasExpired()) return false;
				}
				m_buffer += m_socket.readAll();
			}
		}

		QLocalSocket m_socket;
		QByteArray m_buffer;
		QList<QJsonObject> m_incoming;
		QHash<QString, Handler> m_handlers;
		QHash<QString, QList<EventHandler>> m_events;
		QJsonObject m_session;
		qint64 m_next = 1;
};

	/**
		@brief An add-on: commands, the project API, the user interface,
		capabilities. Like qet_addon.Addon of the Python SDK.
	*/
class Addon
{
	public:
		using Command = std::function<QJsonValue(const QJsonObject &context)>;

			/// connect as the add-on QElectroTech started
			/// (QET_ADDON_SOCKET, QET_ADDON_TOKEN)
		bool connectFromEnvironment(QString *why = nullptr)
		{
			const QString socket = qEnvironmentVariable("QET_ADDON_SOCKET");
			const QString token = qEnvironmentVariable("QET_ADDON_TOKEN");
			if (socket.isEmpty() || token.isEmpty()) {
				if (why) *why = QStringLiteral("not started by QElectroTech (no QET_ADDON_SOCKET or QET_ADDON_TOKEN)");
				return false;
			}
			if (!m_client.open(socket, token, QString(), why)) return false;
			m_client.setHandler(QStringLiteral("command.invoke"), [this](const QJsonObject &p, Error *e) {
				return invoke(p, e);
			});
			return true;
		}

		Client &client() { return m_client; }
		QString id() const { return m_client.session().value(QStringLiteral("addon")).toString(); }

			/// handle command @p id of the manifest
		void onCommand(const QString &id, Command command) { m_commands.insert(id, command); }

			/// the project API: api.call of @p method
		QJsonValue call(const QString &method, const QJsonArray &args = QJsonArray(),
				Error *error = nullptr)
		{
			return m_client.request(QStringLiteral("api.call"),
				QJsonObject{{QStringLiteral("method"), method}, {QStringLiteral("args"), args}}, error);
		}

			/// api.capabilities: versions, methods, extensions, ids
		QJsonObject capabilities(Error *error = nullptr)
		{
			if (m_capabilities.isEmpty())
				m_capabilities = m_client.request(QStringLiteral("api.capabilities"), QJsonObject(), error).toObject();
			return m_capabilities;
		}
			/// whether @p capability ("api:addFolio", "cad@1.0") is there
		bool has(const QString &capability)
		{
			return capabilities().value(QStringLiteral("ids")).toArray().contains(capability);
		}

		bool notify(const QString &message, const QString &level = QStringLiteral("info"))
		{
			Error e;
			m_client.request(QStringLiteral("ui.notify"),
				QJsonObject{{QStringLiteral("message"), message}, {QStringLiteral("level"), level}}, &e);
			return !e;
		}
		void log(const QString &message, const QString &level = QStringLiteral("info"))
		{
			m_client.request(QStringLiteral("log.write"),
				QJsonObject{{QStringLiteral("message"), message}, {QStringLiteral("level"), level}});
		}

			/**
				@brief Run: the one command QElectroTech started the
				add-on for (an action add-on, QET_ADDON_INVOCATION), or
				until QElectroTech ends the session (a service).
				@return the exit code
		*/
		int run()
		{
			const QByteArray invocation = qgetenv("QET_ADDON_INVOCATION");
			int code = 0;
			if (!invocation.isEmpty()) {
				Error e;
				invoke(QJsonDocument::fromJson(invocation).object(), &e);
				if (e) {
					log(QStringLiteral("command failed: %1").arg(e.message), QStringLiteral("error"));
					code = 1;
				}
			} else {
				while (m_client.dispatch()) {}
			}
			m_client.close();
			return code;
		}

	private:
		QJsonValue invoke(const QJsonObject &context, Error *e)
		{
			const QString id = context.value(QStringLiteral("command")).toString();
			const Command c = m_commands.value(id);
			if (!c) {
				e->code = Code::MethodNotFound;
				e->message = QStringLiteral("no command %1").arg(id);
				return QJsonValue();
			}
			return c(context);
		}

		Client m_client;
		QHash<QString, Command> m_commands;
		QJsonObject m_capabilities;
};

} // namespace qet_addon

#endif // QET_ADDON_CLIENT_H
