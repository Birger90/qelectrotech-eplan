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
#include "addonprocess.h"

#include "addonmanifest.h"
#include "addonregistry.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace AddonPython {

QString interpreter(QString *why)
{
	const QString set = QSettings().value(QStringLiteral("addons/python")).toString();
	if (!set.isEmpty()) {
		if (QFileInfo(set).isExecutable()) return set;
		if (why) *why = QObject::tr("The Python set in the add-on settings was not found: %1").arg(set);
		return QString();
	}
	const QString app = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
	for (const QString &p : {app + QStringLiteral("/python/python.exe")})
#else
	for (const QString &p : {app + QStringLiteral("/python/bin/python3"),
				 app + QStringLiteral("/../Resources/python/bin/python3")})
#endif
		if (QFileInfo(p).isExecutable()) return QFileInfo(p).absoluteFilePath();
	for (const QString &name : {QStringLiteral("python3"), QStringLiteral("python")}) {
		const QString p = QStandardPaths::findExecutable(name);
			// Windows: the "python" of the Store is a stub that opens the Store
		if (!p.isEmpty() && !p.contains(QLatin1String("WindowsApps"), Qt::CaseInsensitive)) return p;
	}
#ifdef Q_OS_WIN
	const QString py = QStandardPaths::findExecutable(QStringLiteral("py"));
	if (!py.isEmpty()) return py;
#endif
		// last: the embeddable Python the Windows package ships for the MCP
		// server and the import tools (windows-build.yml). It runs add-ons
		// without requirements; it has no venv and no pip.
	for (const QString &p : {app + QStringLiteral("/mcp/python/python.exe"),
				 app + QStringLiteral("/../mcp/python/python.exe")})
		if (QFileInfo(p).isFile()) return QFileInfo(p).absoluteFilePath();
	if (why) *why = QObject::tr("No Python 3 was found. Install Python 3.9 or newer, "
				    "or set it in Settings > Add-ons.");
	return QString();
}

QString environmentDir(const QString &id)
{
	return AddonRegistry::cacheDir() + QStringLiteral("/python-environments/") + id;
}

static QString readFirstLine(const QString &path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) return QString();
	return QString::fromUtf8(f.readLine()).trimmed();
}

bool environmentIsTarget(const QString &id)
{
	return readFirstLine(environmentDir(id) + QStringLiteral("/.qet-kind")) == QLatin1String("target");
}

QString environmentSiteDir(const QString &id)
{
	return environmentDir(id) + QStringLiteral("/site-packages");
}

QString environmentPython(const QString &id)
{
	if (environmentIsTarget(id))
		return readFirstLine(environmentDir(id) + QStringLiteral("/.qet-python"));
#ifdef Q_OS_WIN
	return environmentDir(id) + QStringLiteral("/Scripts/python.exe");
#else
	return environmentDir(id) + QStringLiteral("/bin/python");
#endif
}

QString bundledPip(const QString &python)
{
	if (python.isEmpty()) return QString();
	const QDir dir(QFileInfo(python).absolutePath() + QStringLiteral("/../pip"));
	const QStringList wheels = dir.entryList({QStringLiteral("pip-*-py3-none-any.whl")}, QDir::Files, QDir::Name);
	return wheels.isEmpty() ? QString() : QDir::cleanPath(dir.filePath(wheels.last()));
}

bool environmentReady(const QString &id)
{
		// made for the requirements the add-on has now: an update with
		// other requirements, or a roll back, sets it up again
	QFile ready(environmentDir(id) + QStringLiteral("/.qet-ready"));
	if (!ready.open(QIODevice::ReadOnly)) return false;
	const QByteArray made_for = ready.readAll().trimmed();
	const QByteArray now = AddonRegistry::instance().dependencyDigest(id);
	return now.isEmpty() || made_for == now;
}

QString sdkDir()
{
	const QString env = qEnvironmentVariable("QET_ADDON_SDK");
	if (!env.isEmpty()) return QDir::fromNativeSeparators(env);
	const QString app = QCoreApplication::applicationDirPath();
		// installed, then a build tree beside the sources
	for (const QString &p : {app + QStringLiteral("/../share/qelectrotech/addon-sdk"),
				 app + QStringLiteral("/addon-sdk"),
				 app + QStringLiteral("/../addon-sdk"),
				 app + QStringLiteral("/../Resources/addon-sdk"),
				 QStringLiteral(QET_SOURCE_DIR "/misc/qet-addon-sdk")})
		if (QFileInfo::exists(p + QStringLiteral("/qet_addon/__init__.py"))) return QDir(p).absolutePath();
	return QString();
}

} // namespace AddonPython

AddonProcess::AddonProcess(const QString &id, const QString &token, const QString &socket,
			   const QJsonObject &invocation, QObject *parent) :
	QObject(parent),
	m_id(id),
	m_token(token),
	m_socket(socket),
	m_invocation(invocation)
{}

AddonProcess::~AddonProcess()
{
	if (m_process && m_process->state() != QProcess::NotRunning) {
		m_stopping = true;
		m_process->kill();
		m_process->waitForFinished(1000);
	}
}

void AddonProcess::appendLog(const QString &id, const QString &line)
{
	const QString path = AddonRegistry::logFileOf(id);
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
		// one megabyte, then the older half goes
	if (f.size() > 1024 * 1024 && f.open(QIODevice::ReadOnly)) {
		const QByteArray all = f.readAll();
		f.close();
		if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(all.mid(all.size() / 2));
		f.close();
	}
	if (f.open(QIODevice::Append | QIODevice::Text))
		f.write(QStringLiteral("%1 %2\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate), line).toUtf8());
}

bool AddonProcess::start(QString *error)
{
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(m_id);
	if (!e) { *error = tr("No add-on %1.").arg(m_id); return false; }
	const AddonManifest &m = e->manifest;
	const QString entry = QDir(e->folder).absoluteFilePath(m.entry());
		// the entry must stay inside the add-on folder, links resolved
	const QString real = QFileInfo(entry).canonicalFilePath();
	if (real.isEmpty() || !real.startsWith(QFileInfo(e->folder).canonicalFilePath() + QLatin1Char('/'))) {
		*error = tr("The entry point %1 is missing or outside the add-on folder.").arg(m.entry());
		return false;
	}

	QString program;
	QStringList args;
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	if (m.runtimeType() == QLatin1String("python")) {
		QString site;
		if (AddonPython::environmentReady(m_id)) {
			program = AddonPython::environmentPython(m_id);
			if (AddonPython::environmentIsTarget(m_id)) site = AddonPython::environmentSiteDir(m_id);
			if (program.isEmpty() || !QFileInfo::exists(program)) {
				*error = tr("The Python environment of %1 needs to be set up again "
					    "(Manage add-ons > Recreate Python environment).").arg(m.name());
				return false;
			}
		} else if (!m.requirementsFile().isEmpty()) {
			*error = tr("The Python environment of %1 is not set up yet.").arg(m.name());
			return false;
		} else {
			QString why;
			program = AddonPython::interpreter(&why);
			if (program.isEmpty()) { *error = why; return false; }
			if (QFileInfo(program).baseName() == QLatin1String("py")) args << QStringLiteral("-3");
		}
			// The SDK and the add-on folder go on sys.path from the command
			// line, not only through PYTHONPATH: the embeddable Python of
			// Windows ignores PYTHONPATH (its ._pth file fixes the path).
			// A target folder of packages is added as a site directory,
			// so its .pth files are read as in a venv.
		const QString sdk = AddonPython::sdkDir();
		args << QStringLiteral("-u") << QStringLiteral("-c")
		     << QStringLiteral("import runpy,site,sys;a=sys.argv[1:];sys.path[0:0]=[p for p in a[1:3] if p];"
				       "a[3] and site.addsitedir(a[3]);sys.argv=[a[0]]+a[4:];runpy.run_path(a[0],run_name='__main__')")
		     << real << sdk << QFileInfo(real).absolutePath() << QDir::toNativeSeparators(site);
		if (!sdk.isEmpty()) {
			const QString old = env.value(QStringLiteral("PYTHONPATH"));
			env.insert(QStringLiteral("PYTHONPATH"), old.isEmpty() ? sdk : sdk + QDir::listSeparator() + old);
		}
		env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
		env.insert(QStringLiteral("PYTHONDONTWRITEBYTECODE"), QStringLiteral("1"));
	} else {
		program = real;
	}
	args << m.arguments();

	env.insert(QStringLiteral("QET_ADDON_SOCKET"), m_socket);
	env.insert(QStringLiteral("QET_ADDON_TOKEN"), m_token);
	env.insert(QStringLiteral("QET_ADDON_ID"), m_id);
	env.insert(QStringLiteral("QET_API_VERSION"), AddonApiVersion::text());
	const QString data = AddonRegistry::dataDirOf(m_id);
	QDir().mkpath(data);
	env.insert(QStringLiteral("QET_ADDON_DATA"), data);
	env.insert(QStringLiteral("QET_ADDON_FOLDER"), e->folder);
	if (!m_invocation.isEmpty())
		env.insert(QStringLiteral("QET_ADDON_INVOCATION"),
			   QString::fromUtf8(QJsonDocument(m_invocation).toJson(QJsonDocument::Compact)));

	m_process = new QProcess(this);
	m_process->setProcessEnvironment(env);
	m_process->setWorkingDirectory(e->folder);
	connect(m_process, &QProcess::readyReadStandardOutput, this,
		[this]() { readOutput(QProcess::StandardOutput); });
	connect(m_process, &QProcess::readyReadStandardError, this,
		[this]() { readOutput(QProcess::StandardError); });
	connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
		m_crashed = !m_stopping && (status == QProcess::CrashExit || code != 0);
		m_exit_info = status == QProcess::CrashExit ? tr("crashed") : tr("ended with code %1").arg(code);
		appendLog(m_id, QStringLiteral("[qet] process %1").arg(m_exit_info));
		emit finished(this);
	});
	connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err) {
		if (err != QProcess::FailedToStart) return;
		m_crashed = true;
		m_exit_info = tr("could not start: %1").arg(m_process->errorString());
		appendLog(m_id, QStringLiteral("[qet] %1").arg(m_exit_info));
		emit finished(this);
	});
	appendLog(m_id, QStringLiteral("[qet] start %1 %2").arg(program, args.join(QLatin1Char(' '))));
	m_started = QDateTime::currentDateTime();
	m_process->start(program, args);
	return true;
}

void AddonProcess::readOutput(QProcess::ProcessChannel channel)
{
	m_process->setReadChannel(channel);
	while (m_process->canReadLine() || (m_process->bytesAvailable() > 0 && m_process->state() == QProcess::NotRunning)) {
		const QString line = QString::fromUtf8(m_process->readLine()).trimmed();
		if (line.isEmpty()) continue;
		const QString tagged = (channel == QProcess::StandardError ? QStringLiteral("[err] ") : QString()) + line;
		appendLog(m_id, tagged);
		m_recent << tagged;
		if (m_recent.size() > 200) m_recent.removeFirst();
	}
}

void AddonProcess::stop(int grace_ms)
{
	if (!m_process || m_process->state() == QProcess::NotRunning) return;
	m_stopping = true;
	m_process->terminate();
	QTimer::singleShot(grace_ms, m_process, [p = QPointer<QProcess>(m_process)]() {
		if (p && p->state() != QProcess::NotRunning) p->kill();
	});
}

bool AddonProcess::isRunning() const
{
	return m_process && m_process->state() != QProcess::NotRunning;
}

qint64 AddonProcess::pid() const
{
	return m_process ? m_process->processId() : 0;
}
