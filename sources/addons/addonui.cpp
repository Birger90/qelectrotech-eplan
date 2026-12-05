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
#include "addonui.h"

#include "../diagram.h"
#include "../diagramview.h"
#include "../qetdiagrameditor.h"
#include "../shortcutmanager.h"
#include "addonform.h"
#include "addonhooks.h"
#include "addonhost.h"
#include "addonmanagerdialog.h"
#include "addonprocess.h"
#include "addonregistry.h"

#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QStatusBar>
#include <QScopeGuard>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

namespace {
	QIcon iconOf(const AddonRegistry::Entry &e, const QString &icon)
	{
		if (icon.startsWith(QLatin1String("builtin:"))) return QIcon::fromTheme(icon.mid(8));
		if (icon.isEmpty()) {
			if (!e.manifest.icon().isEmpty()) return QIcon(QDir(e.folder).filePath(e.manifest.icon()));
			return QIcon();
		}
		return QIcon(QDir(e.folder).filePath(icon));
	}

	QString permissionText(const QString &p)
	{
		if (p == QLatin1String("project.read")) return QObject::tr("read the open projects");
		if (p == QLatin1String("project.write")) return QObject::tr("change the open projects (each change can be undone)");
		if (p == QLatin1String("files.write")) return QObject::tr("have QElectroTech write exports and files");
		if (p == QLatin1String("network")) return QObject::tr("have QElectroTech download parts and data");
		if (p == QLatin1String("ui")) return QObject::tr("show dialogs, notifications and panels");
		if (p == QLatin1String("events")) return QObject::tr("be told what happens in the editor");
		if (p == QLatin1String("settings")) return QObject::tr("keep its own settings");
		if (p == QLatin1String("cad")) return QObject::tr("add 3D models and meshes to the cabinet layout");
		return p;
	}
}

AddonUi &AddonUi::instance()
{
	static AddonUi *ui = new AddonUi;
	return *ui;
}

AddonUi::AddonUi()
{
	connect(&AddonRegistry::instance(), &AddonRegistry::changed, this, &AddonUi::rebuild);
	connect(&AddonHost::instance(), &AddonHost::uiRequest, this, &AddonUi::handle);
	AddonHooks::instance().setContextProvider([this](DiagramView *v) { return contextActions(v); });
}

void AddonUi::attach(QETDiagramEditor *editor)
{
	m_editor = editor;
	AddonHost::instance().setEditor(editor);
	AddonHooks &hooks = AddonHooks::instance();
	m_addons_menu = new QMenu(tr("Add-&ons"), editor);
	m_addons_menu->setObjectName(QStringLiteral("addons_menu"));
	if (QMenu *settings = hooks.menu(QStringLiteral("settings")))
		editor->menuBar()->insertMenu(settings->menuAction(), m_addons_menu);
	else
		editor->menuBar()->addMenu(m_addons_menu);
	hooks.registerMenu(QStringLiteral("addons"), m_addons_menu);
	QTimer::singleShot(0, this, [this]() {
		if (AddonHost::enabled()) {
			QString error;
			if (!AddonHost::instance().start(&error) && m_editor)
				m_editor->statusBar()->showMessage(tr("Add-ons: %1").arg(error), 8000);
		}
		rebuild();
	});
		// developer mode: QET_ADDONS_RUN_AT_START=<id>/<command>[,…] runs
		// commands once the first project is open (add-on development,
		// tests/addons/run_integration.py)
	const QString autorun = qEnvironmentVariable("QET_ADDONS_RUN_AT_START");
	if (!autorun.isEmpty() && AddonRegistry::developerMode()) {
		auto *once = new QMetaObject::Connection;
		*once = connect(&AddonHooks::instance(), &AddonHooks::opened, this, [this, autorun, once]() {
			disconnect(*once);
			delete once;
			QTimer::singleShot(1500, this, [this, autorun]() {
				for (const QString &one : autorun.split(QLatin1Char(','), Qt::SkipEmptyParts))
					trigger(one.section(QLatin1Char('/'), 0, 0), one.section(QLatin1Char('/'), 1));
			});
		});
	}
}

void AddonUi::rebuild()
{
	if (!m_editor) return;
		// a menu that only add-ons fill (Label printing) is shown only
		// while one of them has put something into it
	const auto show_filled = qScopeGuard([]() {
		if (QMenu *labels = AddonHooks::instance().menu(QStringLiteral("labels")))
			labels->menuAction()->setVisible(!labels->actions().isEmpty());
	});
	for (const QPointer<QAction> &a : std::as_const(m_actions)) delete a.data();
	m_actions.clear();
	m_command_actions.clear();
	for (const QPointer<QToolBar> &t : std::as_const(m_tool_bars)) delete t.data();
	m_tool_bars.clear();
	delete m_import_menu.data();
	delete m_export_menu.data();
	for (const QPointer<QMenu> &m : std::as_const(m_menus)) delete m.data();
	m_menus.clear();
	m_addons_menu->clear();

	QAction *manage = m_addons_menu->addAction(tr("Manage add-ons…"));
	connect(manage, &QAction::triggered, this, &AddonUi::openManager);
	if (!AddonHost::enabled()) {
		QAction *off = m_addons_menu->addAction(tr("Add-ons are switched off (Settings > Add-ons)"));
		off->setEnabled(false);
		return;
	}
	m_addons_menu->addSeparator();

	AddonHooks &hooks = AddonHooks::instance();
	QSet<QString> live_docks;
	for (const AddonRegistry::Entry &e : AddonRegistry::instance().entries()) {
		if (!e.enabled || !e.problem.isEmpty()) continue;
		const AddonManifest &m = e.manifest;
		const QString id = m.id();

		for (const AddonCommand &c : m.commands()) {
			auto *a = new QAction(iconOf(e, c.icon), c.title, m_editor);
			a->setToolTip(c.tooltip.isEmpty() ? c.title : c.title + QLatin1Char('\n') + c.tooltip);
			a->setStatusTip(c.tooltip);
			a->setProperty("qet_addon_context", c.context);
			connect(a, &QAction::triggered, this, [this, id, cmd = c.id]() { trigger(id, cmd); });
			ShortcutManager::instance().registerAction(a, QStringLiteral("addon.%1.%2").arg(id, c.id),
								   tr("Add-ons"), QKeySequence::fromString(c.shortcut));
			m_editor->addAction(a);
			m_actions << a;
			m_command_actions.insert(id + QLatin1Char('/') + c.id, a);
		}
		for (const AddonMenuEntry &entry : m.menus()) {
			QAction *a = actionFor(id, entry.command);
			if (!a) continue;
			QMenu *menu = nullptr;
			if (entry.menu == QLatin1String("file/import") || entry.menu == QLatin1String("file/export")) {
				QPointer<QMenu> &sub = entry.menu == QLatin1String("file/import") ? m_import_menu : m_export_menu;
				if (!sub && hooks.menu(QStringLiteral("file")))
					sub = hooks.menu(QStringLiteral("file"))->addMenu(entry.menu == QLatin1String("file/import")
						? tr("Import with an add-on") : tr("Export with an add-on"));
				menu = sub;
			} else {
				menu = hooks.menu(entry.menu);
					//a place this build does not have (a menu of
					//another edition): the Add-ons menu
				if (!menu) menu = hooks.menu(QStringLiteral("addons"));
			}
			if (menu) menu->addAction(a);
		}
		for (const auto &tb : m.toolbars()) {
			auto *bar = new QToolBar(tb.second.first.isEmpty() ? m.name() : tb.second.first, m_editor);
			bar->setObjectName(QStringLiteral("addon_toolbar_%1_%2").arg(id, tb.first));
			for (const QString &cmd : tb.second.second)
				if (QAction *a = actionFor(id, cmd)) bar->addAction(a);
			m_editor->addToolBar(Qt::TopToolBarArea, bar);
			m_tool_bars << bar;
		}

		auto fileFormats = [&](const QList<AddonFileFormat> &formats, bool import) {
			for (const AddonFileFormat &f : formats) {
				QPointer<QMenu> &sub = import ? m_import_menu : m_export_menu;
				if (!sub && hooks.menu(QStringLiteral("file")))
					sub = hooks.menu(QStringLiteral("file"))->addMenu(import ? tr("Import with an add-on")
												 : tr("Export with an add-on"));
				if (!sub) continue;
				QStringList patterns;
				for (const QString &x : f.extensions) patterns << QStringLiteral("*.") + x;
				const QString filter = QStringLiteral("%1 (%2)").arg(f.title, patterns.join(QLatin1Char(' ')));
				auto *a = sub->addAction(iconOf(e, QString()), QStringLiteral("%1 (%2)…")
							 .arg(f.title, patterns.join(QStringLiteral(", "))));
				m_actions << a;
				connect(a, &QAction::triggered, this, [this, id, f, filter, import]() {
					const QString path = import
						? QFileDialog::getOpenFileName(m_editor, f.title, QString(), filter)
						: QFileDialog::getSaveFileName(m_editor, f.title, QString(), filter);
					if (path.isEmpty()) return;
					trigger(id, f.command.isEmpty() ? (import ? QStringLiteral("import") : QStringLiteral("export")) : f.command,
						{{QStringLiteral("kind"), import ? QStringLiteral("import") : QStringLiteral("export")},
						 {QStringLiteral("format"), f.id}, {QStringLiteral("path"), path}});
				});
			}
		};
		fileFormats(m.importers(), true);
		fileFormats(m.exporters(), false);

			// checks, generators, simulation modules, devices, catalogs:
			// each one with a command is an entry in the menu it names
		for (const QString &kind : {QStringLiteral("checks"), QStringLiteral("generators"),
					    QStringLiteral("simulation"), QStringLiteral("devices"),
					    QStringLiteral("catalogs")}) {
			for (const QJsonValue &v : m.contributions(kind)) {
				const QJsonObject c = v.toObject();
				const QString cmd = c.value(QStringLiteral("command")).toString();
				if (cmd.isEmpty() || m.command(cmd).id.isEmpty()) continue;
				QMenu *menu = hooks.menu(c.value(QStringLiteral("menu")).toString(
					kind == QLatin1String("checks") ? QStringLiteral("project") : QStringLiteral("addons")));
				if (!menu) menu = m_addons_menu;
				auto *a = menu->addAction(iconOf(e, c.value(QStringLiteral("icon")).toString()),
							  c.value(QStringLiteral("title")).toString(m.command(cmd).title));
				m_actions << a;
				connect(a, &QAction::triggered, this, [this, id, cmd, kind, cid = c.value(QStringLiteral("id")).toString()]() {
					trigger(id, cmd, {{QStringLiteral("kind"), kind}, {QStringLiteral("contribution"), cid}});
				});
			}
		}

		for (const QJsonValue &v : m.contributions(QStringLiteral("docks"))) {
			const QJsonObject d = v.toObject();
			const QString key = id + QLatin1Char('/') + d.value(QStringLiteral("id")).toString();
			live_docks << key;
			if (m_docks.value(key)) continue;
			auto *dock = new QDockWidget(d.value(QStringLiteral("title")).toString(m.name()), m_editor);
			dock->setObjectName(QStringLiteral("addon_dock_") + key);
			auto *form = new AddonForm(d.value(QStringLiteral("fields")).toArray(),
						   d.value(QStringLiteral("buttons")).toArray(), e.folder, dock);
			auto *scroll = new QScrollArea(dock);
			scroll->setWidgetResizable(true);
			scroll->setWidget(form);
			dock->setWidget(scroll);
			const QString area = d.value(QStringLiteral("area")).toString(QStringLiteral("right"));
			m_editor->addDockWidget(area == QLatin1String("left") ? Qt::LeftDockWidgetArea
					      : area == QLatin1String("bottom") ? Qt::BottomDockWidgetArea : Qt::RightDockWidgetArea, dock);
			const QString dock_id = d.value(QStringLiteral("id")).toString();
			connect(form, &AddonForm::valueChanged, this, [id, dock_id](const QString &k, const QJsonValue &val) {
				AddonHost::instance().request(id, QStringLiteral("ui.dockChanged"),
					{{QStringLiteral("dock"), dock_id}, {QStringLiteral("key"), k}, {QStringLiteral("value"), val}}, nullptr);
			});
			connect(form, &AddonForm::buttonPressed, this, [id, dock_id](const QString &b) {
				AddonHost::instance().request(id, QStringLiteral("ui.dockButton"),
					{{QStringLiteral("dock"), dock_id}, {QStringLiteral("button"), b}}, nullptr);
			});
			m_docks.insert(key, dock);
			m_dock_forms.insert(key, form);
			if (QMenu *windows = hooks.menu(QStringLiteral("windows"))) {
				QAction *toggle = dock->toggleViewAction();
				windows->addAction(toggle);
			}
		}
		for (const QJsonValue &v : m.contributions(QStringLiteral("statusItems"))) {
			const QJsonObject st = v.toObject();
			const QString key = id + QLatin1Char('/') + st.value(QStringLiteral("id")).toString();
			if (m_status.value(key)) continue;
			auto *l = new QLabel(st.value(QStringLiteral("text")).toString());
			l->setToolTip(m.name());
			m_editor->statusBar()->addPermanentWidget(l);
			m_status.insert(key, l);
		}

		if (!m.commands().isEmpty()) {
			QMenu *own = m_addons_menu->addMenu(iconOf(e, QString()), m.name());
			m_menus << own;
			for (const AddonCommand &c : m.commands())
				if (QAction *a = actionFor(id, c.id)) own->addAction(a);
		}
	}
	for (auto it = m_docks.begin(); it != m_docks.end();) {
		if (!live_docks.contains(it.key())) {
			delete it.value().data();
			m_dock_forms.remove(it.key());
			it = m_docks.erase(it);
		} else ++it;
	}
}

QAction *AddonUi::actionFor(const QString &addon, const QString &command)
{
	return m_command_actions.value(addon + QLatin1Char('/') + command);
}

QList<QAction *> AddonUi::contextActions(DiagramView *view)
{
	QList<QAction *> list;
	if (!AddonHost::enabled() || !view || !view->diagram()) return list;
	int selected = 0;
	for (QGraphicsItem *i : view->diagram()->selectedItems()) if (i->type() > QGraphicsItem::UserType) ++selected;
	for (const AddonRegistry::Entry &e : AddonRegistry::instance().entries()) {
		if (!e.enabled || !e.problem.isEmpty()) continue;
		for (const AddonMenuEntry &c : e.manifest.contextMenus()) {
			if ((c.menu == QLatin1String("selection") || c.menu == QLatin1String("element")) && !selected) continue;
			if (QAction *a = actionFor(e.manifest.id(), c.command)) list << a;
		}
	}
	if (!list.isEmpty()) {
		auto *sep = new QAction(view);
		sep->setSeparator(true);
		list.prepend(sep);
	}
	return list;
}

bool AddonUi::askConsent(const QString &id, QWidget *parent)
{
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(id);
	if (!e) return false;
	if (e->consented) return true;
	const AddonManifest &m = e->manifest;
	QStringList lines;
	for (const QString &p : m.permissions()) lines << QStringLiteral("• ") + permissionText(p);
	if (lines.isEmpty()) lines << tr("• nothing beyond starting it");
	QMessageBox box(QMessageBox::Question, tr("Allow the add-on %1?").arg(m.name()),
			tr("<b>%1</b> %2 by %3 (%4) asks to:").arg(m.name().toHtmlEscaped(), m.version().toHtmlEscaped(),
				m.author().toHtmlEscaped(), m.license().toHtmlEscaped())
			+ QStringLiteral("<br>") + lines.join(QStringLiteral("<br>")).toHtmlEscaped()
			+ QStringLiteral("<br><br>")
			+ tr("These permissions limit what it may ask QElectroTech to do. The add-on itself is a "
			     "program that runs with your user rights: it can read and write your files and use the "
			     "network like any program you start. Only allow add-ons you trust."),
			QMessageBox::Yes | QMessageBox::No, parent);
	box.setTextFormat(Qt::RichText);
	box.setProperty("qet_addon_dialog", true);
	if (box.exec() != QMessageBox::Yes) return false;
	AddonRegistry::instance().setConsent(id, true);
	return true;
}

void AddonUi::prepareEnvironment(const QString &id, QWidget *parent, std::function<void(bool, const QString &)> done)
{
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(id);
	if (!e) { done(false, tr("No add-on %1.").arg(id)); return; }
	if (e->manifest.runtimeType() != QLatin1String("python") || e->manifest.requirementsFile().isEmpty()
	    || AddonPython::environmentReady(id)) {
		done(true, QString());
		return;
	}
	QString why;
	const QString python = AddonPython::interpreter(&why);
	if (python.isEmpty()) { done(false, why); return; }
	const QStringList python_args = QFileInfo(python).baseName() == QLatin1String("py") ? QStringList{QStringLiteral("-3")} : QStringList();
	const auto runs = [&python, &python_args](const QString &code) {
		QProcess probe;
		probe.start(python, python_args + QStringList{QStringLiteral("-c"), code});
		return probe.waitForFinished(15000) && probe.exitStatus() == QProcess::NormalExit && probe.exitCode() == 0;
	};
		// A venv where Python can make one; the embeddable Python of
		// Windows cannot (no venv, no ensurepip): there the packages go
		// into a folder of the add-on's own, installed by the pip wheel
		// shipped beside it (or a pip it has), and are added to sys.path
		// when the add-on starts (AddonProcess::start)
	const bool venv = runs(QStringLiteral("import venv, ensurepip"));
	QStringList pip_command;
	if (!venv) {
		const QString wheel = AddonPython::bundledPip(python);
		if (!wheel.isEmpty()) pip_command = python_args + QStringList{QDir::toNativeSeparators(wheel + QStringLiteral("/pip"))};
		else if (runs(QStringLiteral("import pip"))) pip_command = python_args + QStringList{QStringLiteral("-m"), QStringLiteral("pip")};
		if (pip_command.isEmpty()) {
			done(false, tr("The Python found (%1) can neither make virtual environments nor install packages, which %2 "
				       "needs. Install Python 3 from python.org, or set it in Settings > Add-ons.")
				.arg(python, e->manifest.name()));
			return;
		}
	}
	const QString req = QDir(e->folder).filePath(e->manifest.requirementsFile());
	QFile f(req);
	if (!f.open(QIODevice::ReadOnly)) { done(false, tr("Cannot read %1.").arg(req)); return; }
	const QString content = QString::fromUtf8(f.readAll());
	if (!AddonRegistry::instance().hasDependencyConsent(id)) {
		QMessageBox box(QMessageBox::Question, tr("Install Python packages?"),
				tr("%1 needs these Python packages. They are downloaded from the Python Package Index "
				   "and installed only for this add-on, in %2:").arg(e->manifest.name(), AddonPython::environmentDir(id)),
				QMessageBox::Yes | QMessageBox::No, parent);
		box.setDetailedText(content);
		box.setInformativeText(content.left(800));
		box.setProperty("qet_addon_dialog", true);
		if (box.exec() != QMessageBox::Yes) { done(false, tr("Not installed.")); return; }
		AddonRegistry::instance().setDependencyConsent(id, AddonRegistry::instance().dependencyDigest(id));
	}

	auto *dialog = new QProgressDialog(tr("Setting up %1…").arg(e->manifest.name()), tr("Cancel"), 0, 0, parent);
	dialog->setProperty("qet_addon_dialog", true);
	dialog->setWindowModality(Qt::WindowModal);
	dialog->setMinimumDuration(0);
	const QString env_dir = AddonPython::environmentDir(id);
	QDir(env_dir).removeRecursively();
	QDir().mkpath(QFileInfo(env_dir).absolutePath());
	auto *proc = new QProcess(dialog);
	proc->setProcessChannelMode(QProcess::MergedChannels);
	connect(proc, &QProcess::readyRead, proc, [proc, id]() {
		while (proc->canReadLine()) AddonProcess::appendLog(id, QStringLiteral("[setup] ") + QString::fromUtf8(proc->readLine()).trimmed());
	});
	connect(dialog, &QProgressDialog::canceled, proc, [proc]() { proc->kill(); });
	auto *step = new int(venv ? 0 : 1);
	connect(proc, &QProcess::finished, dialog, [=](int code, QProcess::ExitStatus status) {
		if (status != QProcess::NormalExit || code != 0) {
			dialog->deleteLater();
			delete step;
			done(false, tr("Setting up the Python environment failed (see the add-on log)."));
			return;
		}
		if (*step == 0) {
			*step = 1;
			dialog->setLabelText(tr("Installing the packages of %1…").arg(id));
			proc->start(AddonPython::environmentPython(id),
				    {QStringLiteral("-m"), QStringLiteral("pip"), QStringLiteral("install"),
				     QStringLiteral("--disable-pip-version-check"), QStringLiteral("--no-input"),
				     QStringLiteral("-r"), req});
			return;
		}
		if (!venv) {
			QFile kind(env_dir + QStringLiteral("/.qet-kind"));
			if (kind.open(QIODevice::WriteOnly)) kind.write("target\n");
			kind.close();
			QFile which(env_dir + QStringLiteral("/.qet-python"));
			if (which.open(QIODevice::WriteOnly)) which.write(QFileInfo(python).absoluteFilePath().toUtf8() + '\n');
			which.close();
		}
		{	// closed (written to disk) before done() starts the add-on,
			// which reads the digest back
			QFile ready(env_dir + QStringLiteral("/.qet-ready"));
			if (ready.open(QIODevice::WriteOnly))
				ready.write(AddonRegistry::instance().dependencyDigest(id));
		}
		dialog->deleteLater();
		delete step;
		done(true, QString());
	});
	if (venv) {
		AddonProcess::appendLog(id, QStringLiteral("[setup] %1 -m venv %2").arg(python, env_dir));
		proc->start(python, python_args + QStringList{QStringLiteral("-m"), QStringLiteral("venv"), QStringLiteral("--clear"), env_dir});
	} else {
		const QStringList args = pip_command + QStringList{QStringLiteral("install"),
			QStringLiteral("--disable-pip-version-check"), QStringLiteral("--no-input"),
			QStringLiteral("--only-binary=:all:"),
			QStringLiteral("--target"), QDir::toNativeSeparators(AddonPython::environmentSiteDir(id)),
			QStringLiteral("-r"), req};
		dialog->setLabelText(tr("Installing the packages of %1…").arg(id));
		AddonProcess::appendLog(id, QStringLiteral("[setup] %1 %2").arg(python, args.join(QLatin1Char(' '))));
		QDir().mkpath(env_dir);
		proc->start(python, args);
	}
}

void AddonUi::trigger(const QString &addon, const QString &command, const QJsonObject &extra)
{
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(addon);
	if (!e) return;
	if (!e->consented && !askConsent(addon, m_editor)) return;
	prepareEnvironment(addon, m_editor, [this, addon, command, extra](bool ok, const QString &message) {
		if (!ok) {
			if (!message.isEmpty()) notify(addon, message, QStringLiteral("error"), 8000);
			return;
		}
		QString error;
		if (!AddonHost::instance().runCommand(addon, command, extra, &error))
			notify(addon, error, QStringLiteral("error"), 8000);
	});
}

void AddonUi::notify(const QString &addon, const QString &message, const QString &level, int timeout_ms)
{
	if (!m_editor) return;
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(addon);
	const QString name = e ? e->manifest.name() : addon;
	AddonProcess::appendLog(addon, QStringLiteral("[notify %1] %2").arg(level, message));
	m_editor->statusBar()->showMessage(QStringLiteral("%1: %2").arg(name, message), timeout_ms);
		// a small note in the lower right corner of the editor
	auto *note = new QLabel(m_editor);
	note->setTextFormat(Qt::PlainText);
	note->setWordWrap(true);
	note->setText(QStringLiteral("%1\n%2").arg(name, message.left(500)));
	const QString colour = level == QLatin1String("error") ? QStringLiteral("#b3261e")
			     : level == QLatin1String("warning") ? QStringLiteral("#8a5a00") : QStringLiteral("#2f3a45");
	note->setStyleSheet(QStringLiteral("QLabel { background: %1; color: white; border-radius: 6px; padding: 8px; }").arg(colour));
	note->setMaximumWidth(360);
	note->adjustSize();
	note->move(m_editor->width() - note->width() - 24, m_editor->height() - note->height() - 48);
	note->show();
	note->raise();
	QTimer::singleShot(qBound(1500, timeout_ms, 30000), note, &QObject::deleteLater);
}

void AddonUi::handle(const QString &addon, const QString &method, const QJsonObject &params,
		     std::function<void(const QJsonValue &, const QString &)> done)
{
	auto answer = [done](const QJsonValue &r, const QString &e = QString()) { if (done) done(r, e); };
	if (!m_editor) { answer(QJsonValue(), QStringLiteral("no editor window")); return; }
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(addon);
	const QString folder = e ? e->folder : QString();

	if (method == QLatin1String("ui.notify")) {
		notify(addon, params.value(QStringLiteral("message")).toString(),
		       params.value(QStringLiteral("level")).toString(QStringLiteral("info")),
		       params.value(QStringLiteral("timeout")).toInt(5000));
		answer(true);
	} else if (method == QLatin1String("ui.status")) {
		const QString key = addon + QLatin1Char('/') + params.value(QStringLiteral("item")).toString(QStringLiteral("default"));
		QPointer<QLabel> &l = m_status[key];
		if (!l) {
			l = new QLabel;
			m_editor->statusBar()->addPermanentWidget(l);
		}
		l->setText(params.value(QStringLiteral("text")).toString().left(200));
		l->setVisible(!l->text().isEmpty());
		answer(true);
	} else if (method == QLatin1String("ui.progress")) {
		const QString key = addon + QLatin1Char('/') + params.value(QStringLiteral("id")).toString(QStringLiteral("default"));
		QPointer<QProgressBar> &bar = m_progress[key];
		if (params.value(QStringLiteral("done")).toBool()) {
			delete bar.data();
			m_progress.remove(key);
			answer(true);
			return;
		}
		if (!bar) {
			bar = new QProgressBar;
			bar->setMaximumWidth(220);
			m_editor->statusBar()->addPermanentWidget(bar);
		}
		bar->setMaximum(params.value(QStringLiteral("maximum")).toInt(100));
		bar->setValue(params.value(QStringLiteral("value")).toInt(0));
		bar->setFormat(params.value(QStringLiteral("label")).toString().left(60) + QStringLiteral(" %p%"));
		answer(true);
	} else if (method == QLatin1String("ui.message")) {
		const QString level = params.value(QStringLiteral("level")).toString(QStringLiteral("info"));
		auto *box = new QMessageBox(level == QLatin1String("error") ? QMessageBox::Critical
					   : level == QLatin1String("warning") ? QMessageBox::Warning
					   : level == QLatin1String("question") ? QMessageBox::Question : QMessageBox::Information,
					   params.value(QStringLiteral("title")).toString(e ? e->manifest.name() : addon),
					   params.value(QStringLiteral("text")).toString(), QMessageBox::NoButton, m_editor);
		box->setTextFormat(Qt::PlainText);
		box->setProperty("qet_addon_dialog", true);
		QStringList buttons;
		for (const QJsonValue &b : params.value(QStringLiteral("buttons")).toArray()) buttons << b.toString();
		if (buttons.isEmpty()) buttons << QStringLiteral("ok");
		for (const QString &b : buttons) {
			const QMessageBox::StandardButton sb = b == QLatin1String("yes") ? QMessageBox::Yes
					: b == QLatin1String("no") ? QMessageBox::No : b == QLatin1String("cancel") ? QMessageBox::Cancel
					: QMessageBox::Ok;
			box->addButton(sb)->setProperty("qet_id", b);
		}
		connect(box, &QMessageBox::finished, box, [box, answer]() {
			QAbstractButton *b = box->clickedButton();
			answer(b ? b->property("qet_id").toString() : QStringLiteral("cancel"));
			box->deleteLater();
		});
		box->open();
	} else if (method == QLatin1String("ui.dialog")) {
		auto *dialog = new QDialog(m_editor);
		dialog->setProperty("qet_addon_dialog", true);
		dialog->setWindowTitle(params.value(QStringLiteral("title")).toString(e ? e->manifest.name() : addon));
		auto *layout = new QVBoxLayout(dialog);
		auto *form = new AddonForm(params.value(QStringLiteral("fields")).toArray(), QJsonArray(), folder, dialog);
		if (!form->errors().isEmpty()) {
			answer(QJsonValue(), form->errors().join(QLatin1Char('\n')));
			dialog->deleteLater();
			return;
		}
		form->setValues(params.value(QStringLiteral("values")).toObject());
		layout->addWidget(form);
		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
		const QString ok = params.value(QStringLiteral("okLabel")).toString();
		if (!ok.isEmpty()) buttons->button(QDialogButtonBox::Ok)->setText(ok);
		layout->addWidget(buttons);
		connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
		dialog->resize(params.value(QStringLiteral("width")).toInt(460), dialog->sizeHint().height());
		connect(dialog, &QDialog::finished, dialog, [dialog, form, answer](int r) {
			answer(QJsonObject{{QStringLiteral("accepted"), r == QDialog::Accepted},
					   {QStringLiteral("values"), form->values()}});
			dialog->deleteLater();
		});
		dialog->open();
	} else if (method == QLatin1String("ui.chooseFile")) {
		const QString mode = params.value(QStringLiteral("mode")).toString(QStringLiteral("open"));
		auto *fd = new QFileDialog(m_editor, params.value(QStringLiteral("title")).toString(),
					   params.value(QStringLiteral("path")).toString(),
					   params.value(QStringLiteral("filter")).toString());
		fd->setProperty("qet_addon_dialog", true);
		fd->setFileMode(mode == QLatin1String("folder") ? QFileDialog::Directory
				: mode == QLatin1String("openMany") ? QFileDialog::ExistingFiles
				: mode == QLatin1String("save") ? QFileDialog::AnyFile : QFileDialog::ExistingFile);
		fd->setAcceptMode(mode == QLatin1String("save") ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
		connect(fd, &QFileDialog::finished, fd, [fd, answer](int r) {
			answer(r == QDialog::Accepted ? QJsonArray::fromStringList(fd->selectedFiles()) : QJsonArray());
			fd->deleteLater();
		});
		fd->open();
	} else if (method == QLatin1String("ui.dock")) {
		const QString key = addon + QLatin1Char('/') + params.value(QStringLiteral("dock")).toString();
		AddonForm *form = m_dock_forms.value(key);
		QDockWidget *dock = m_docks.value(key);
		if (!form || !dock) { answer(QJsonValue(), QStringLiteral("no dock \"%1\" in the manifest").arg(key)); return; }
		if (params.contains(QStringLiteral("fields")))
			form->rebuild(params.value(QStringLiteral("fields")).toArray(), params.value(QStringLiteral("buttons")).toArray());
		form->setValues(params.value(QStringLiteral("values")).toObject());
		if (params.contains(QStringLiteral("visible"))) dock->setVisible(params.value(QStringLiteral("visible")).toBool());
		answer(form->values());
	} else if (method == QLatin1String("ui.openProject")) {
		const QString path = params.value(QStringLiteral("path")).toString();
		if (!QFileInfo(path).isFile()) { answer(QJsonValue(), QStringLiteral("no file %1").arg(path)); return; }
			// as an assistant opens one (LiveServer): no question
			// (backup copy, lock) waits on a user who did not ask
		answer(m_editor->openAndAddProject(path, false));
	} else if (method == QLatin1String("ui.reloadCollection")) {
		m_editor->reloadElementCollection();
		emit collectionReloaded();
		answer(true);
	} else {
		answer(QJsonValue(), QStringLiteral("no method %1").arg(method));
	}
}

void AddonUi::openManager()
{
	auto *dialog = new AddonManagerDialog(m_editor);
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->show();
}
