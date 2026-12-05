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
#ifndef ADDONPROCESS_H
#define ADDONPROCESS_H

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QStringList>

/**
	@brief Finds the Python interpreter for add-ons and prepares the
	virtual environment of each Python add-on.

	Interpreter, first found wins: the "addons/python" setting, then a
	Python shipped beside QElectroTech (<program folder>/python), then
	python3, python and (Windows) the py launcher on the PATH.
	Environment: <cache>/addons/python-environments/<id>, made with
	"python -m venv", the add-on's requirements installed into it with pip
	after the user agreed to that exact file (by its SHA-256). Nothing is
	installed anywhere else, and add-ons never share an environment.
	See dev_doc/addons/python-runtime.md.
*/
namespace AddonPython
{
	QString interpreter(QString *why = nullptr);
	QString environmentDir(const QString &id);
	/// the program an add-on with requirements runs with: the venv's
	/// Python, or for a target folder the Python that filled it
	QString environmentPython(const QString &id);
	bool environmentReady(const QString &id);
	/// a Python without venv (the embeddable Python of Windows) puts the
	/// packages into a folder, <environment>/site-packages, instead
	bool environmentIsTarget(const QString &id);
	QString environmentSiteDir(const QString &id);
	/// the pip wheel shipped beside an embeddable Python
	/// (<python>/../pip/pip-*.whl), empty if there is none
	QString bundledPip(const QString &python);
	/// the folder holding the qet_addon package, put on PYTHONPATH
	QString sdkDir();
}

/**
	@brief One running add-on program.

	Started with the variables that tell it how to reach QElectroTech
	(QET_ADDON_SOCKET, QET_ADDON_TOKEN, QET_ADDON_ID, QET_API_VERSION,
	QET_ADDON_DATA, QET_ADDON_INVOCATION for an action), its output and
	errors written to its log file. When it ends, exitInfo() says how; it
	can never take QElectroTech with it: it is another process.
*/
class AddonProcess : public QObject
{
	Q_OBJECT
	public:
		AddonProcess(const QString &id, const QString &token, const QString &socket,
			     const QJsonObject &invocation, QObject *parent = nullptr);
		~AddonProcess() override;

		bool start(QString *error);
		void stop(int grace_ms = 2000);
		bool isRunning() const;
		QString id() const { return m_id; }
		QString token() const { return m_token; }
		qint64 pid() const;
		QDateTime started() const { return m_started; }
		bool crashed() const { return m_crashed; }
		QString exitInfo() const { return m_exit_info; }

			/// the last lines of output, for the add-on manager
		QStringList recentLog() const { return m_recent; }
		static void appendLog(const QString &id, const QString &line);

	signals:
		void finished(AddonProcess *process);

	private:
		void readOutput(QProcess::ProcessChannel channel);
		QString m_id, m_token, m_socket;
		QJsonObject m_invocation;
		QProcess *m_process = nullptr;
		QDateTime m_started;
		bool m_crashed = false;
		bool m_stopping = false;
		QString m_exit_info;
		QStringList m_recent;
};

#endif // ADDONPROCESS_H
