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
#ifndef ADDONHOST_H
#define ADDONHOST_H

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <functional>

class QLocalServer;
class QLocalSocket;
class QETProject;
class QETDiagramEditor;
class DiagramView;
class AddonProcess;
class QProgressDialog;

/**
	@brief The add-on host: the local channel add-ons talk to QElectroTech
	through, and the keeper of their processes.

	@b Channel. A QLocalServer (a Unix socket or a Windows named pipe) only
	the user's own account can open, with a random name. Messages are
	JSON-RPC 2.0, one compact JSON object per line (dev_doc/addons/
	protocol.md). Unlike LiveServer, which answers one request per
	connection for the MCP server, connections stay open, many at a time,
	and the host sends requests and events to the add-ons too. The two
	run side by side and share the project API (AddonApi over
	QetScriptApi), not their way in: LiveServer has its token for the MCP
	server, each add-on process its own.

	@b Sessions. A process gets a token of its own when QElectroTech starts
	it. Its first message must be session.hello with that token; anything
	else, or a wrong token, closes the connection. What it may do then is
	the permissions of its manifest the user agreed to.

	@b Work on the project is done on the main thread, one message at a
	time, after the socket's handler returned (queued, as LiveServer does).
	Each write call is one undo step; a transaction makes several calls one
	step and is undone entirely on rollback, on an error in an atomic
	batch, when its session ends or when the user cancels it. While a
	transaction is open the editor shows a window-modal progress box, so
	the user's own edits cannot slip into the add-on's undo step.

	@b Events go only to sessions that subscribed and have the "events"
	permission; per session they are merged within 50 ms and capped, and
	an event caused by a session's own call is marked with its origin.
*/
class AddonHost : public QObject
{
	Q_OBJECT
	public:
		static AddonHost &instance();

			/// whether add-ons may run at all (setting, off by default)
		static bool enabled();
		static void setEnabled(bool on);

		void setEditor(QETDiagramEditor *editor);
		QETDiagramEditor *editor() const;

			/// open the channel and start the service add-ons
		bool start(QString *error = nullptr);
		void shutdown();
		bool isListening() const;
		QString socketName() const;

			/// Run @p command of add-on @p id: an action add-on is
			/// started for it, a service add-on gets command.invoke
		bool runCommand(const QString &id, const QString &command,
				const QJsonObject &extra = QJsonObject(), QString *error = nullptr);
		bool startService(const QString &id, QString *error = nullptr);
		void stopAddon(const QString &id);
		bool isRunning(const QString &id) const;
		QStringList recentLog(const QString &id) const;
		QString lastExit(const QString &id) const { return m_last_exit.value(id); }

			/// what the user is looking at, as sent with a command
		QJsonObject context(DiagramView *view = nullptr) const;

			/// send a request to the running service @p id and get
			/// the answer (or error) later
		using Reply = std::function<void(const QJsonValue &result, const QJsonObject &error)>;
			/// answer to a ui.* request: the result, or an error text
		using UiDone = std::function<void(const QJsonValue &, const QString &)>;
		bool request(const QString &id, const QString &method, const QJsonObject &params, Reply reply);

			/// sessions open now (for tests and the manager)
		int sessionCount() const { return m_sessions.size(); }

			/// a mesh an add-on made for a model file (cad.registerMesh)
		static QString meshFor(const QString &source);

	signals:
		void sessionsChanged();
		void addonStateChanged(const QString &id);
			/// for AddonUi: an add-on asks for something on screen
		void uiRequest(const QString &addon, const QString &method, const QJsonObject &params,
			       AddonHost::UiDone done);

	private:
		struct Transaction
		{
			QPointer<QETProject> project;
			QString title;
			int id = 0;
			QPointer<QProgressDialog> box;
			QElapsedTimer idle;
		};
		struct Session
		{
			QPointer<QLocalSocket> socket;
			QByteArray buffer;
			QString addon;
			QStringList permissions;
			bool authenticated = false;
			int id = 0;
			QSet<QString> subscriptions;
			QList<QJsonObject> queue;		///< events waiting for the merge window
			QTimer *flush = nullptr;
			int dropped = 0;
			QHash<qint64, Reply> pending;		///< our requests to it
			qint64 next_request = 1;
			Transaction *transaction = nullptr;
			int in_flight = 0;
		};

		AddonHost();
		~AddonHost() override;
		void newConnection();
		void readSession(Session *s);
		void handleLine(int session, const QByteArray &line);
		void handleRequest(Session *s, const QJsonObject &msg);
		void respond(Session *s, const QJsonValue &id, const QJsonValue &result);
		void fail(Session *s, const QJsonValue &id, int code, const QString &message,
			  const QJsonValue &data = QJsonValue());
		void send(Session *s, const QJsonObject &msg);
		void closeSession(Session *s, const QString &why);

		QJsonValue hello(Session *s, const QJsonObject &params, int *code, QString *message);
		QJsonValue apiCall(Session *s, const QJsonObject &params, int *code, QString *message);
		QJsonValue apiBatch(Session *s, const QJsonObject &params, int *code, QString *message);
		QJsonValue apiMethods() const;
		QJsonValue projects() const;
		QJsonValue beginTransaction(Session *s, const QJsonObject &params, int *code, QString *message);
		QJsonValue endTransaction(Session *s, bool commit, int *code, QString *message);
		void abortTransaction(Session *s, const QString &why);
		QJsonValue settingsCall(Session *s, const QString &method, const QJsonObject &params,
					int *code, QString *message);
		QJsonValue cadCall(Session *s, const QString &method, const QJsonObject &params,
				   int *code, QString *message);
		QETProject *projectOf(const QJsonObject &params, QString *message) const;
		Session *transactionOwner(QETProject *project);
		bool busy(QString *why) const;

	public:
			/// An add-on has a transaction open (on any project): what
			/// else changes a project (the live channel of the MCP server)
			/// waits, so nothing of its own ends up inside that undo step.
			/// @p who names the add-on
		bool transactionOpen(QString *who = nullptr) const;
	private:

			// events
		void watchProject(QETProject *project);
		void emitEvent(const QString &name, const QJsonObject &data, QETProject *project = nullptr);
		void scheduleDiff(QETProject *project);
		void diffProject(QETProject *project);
		bool anyoneWants(const QString &prefix) const;

			// processes
		QString newToken(const QString &id);
		void processEnded(AddonProcess *process);

		QLocalServer *m_server = nullptr;
		QPointer<QETDiagramEditor> m_editor;
		QHash<int, Session *> m_sessions;
		int m_next_session = 1;
		int m_next_transaction = 1;
		QHash<QString, QString> m_tokens;		///< token -> add-on id
		QHash<QString, QPointer<AddonProcess>> m_services;
		QList<QPointer<AddonProcess>> m_actions;
		QHash<QString, QStringList> m_logs;
		QHash<QString, QString> m_last_exit;
		QHash<QString, QList<qint64>> m_restarts;	///< ms since epoch, last minute
		int m_origin = 0;				///< session whose call runs now
			/// per project: element/conductor uuid -> signature, for diffs
		QHash<QETProject *, QHash<QString, QString>> m_elements, m_conductors;
		QHash<QETProject *, QSet<QString>> m_loaded;	///< folio uuids built at the last diff
		QHash<QETProject *, QTimer *> m_diff_timers;
		QHash<QETProject *, int> m_diff_origin;
};

#endif // ADDONHOST_H
