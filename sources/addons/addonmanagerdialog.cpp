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
#include "addonmanagerdialog.h"

#include "addonform.h"
#include "addonhost.h"
#include "addonprocess.h"
#include "addonregistry.h"
#include "addonui.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

AddonManagerDialog::AddonManagerDialog(QWidget *parent) :
	QDialog(parent)
{
	setWindowTitle(tr("Add-ons"));
	resize(900, 600);
	auto *tabs = new QTabWidget(this);
	auto *main = new QVBoxLayout(this);
	if (!AddonHost::enabled()) {
		auto *off = new QLabel(tr("Add-ons are switched off. Switch them on in Settings > Add-ons; "
					  "until then none is started."), this);
		off->setWordWrap(true);
		off->setStyleSheet(QStringLiteral("QLabel { color: #8a5a00; }"));
		main->addWidget(off);
	}
	main->addWidget(tabs);

		// installed
	auto *installed = new QWidget;
	auto *split = new QSplitter(Qt::Horizontal, installed);
	m_list = new QListWidget;
	auto *right = new QWidget;
	auto *rl = new QVBoxLayout(right);
	m_details = new QLabel;
	m_details->setWordWrap(true);
	m_details->setTextFormat(Qt::RichText);
	m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
	rl->addWidget(m_details);
	auto *buttons = new QHBoxLayout;
	m_enable = new QPushButton;
	m_consent = new QPushButton(tr("Permissions…"));
	m_start = new QPushButton(tr("Start / restart"));
	m_stop = new QPushButton(tr("Stop"));
	m_settings = new QPushButton(tr("Settings…"));
	m_env = new QPushButton(tr("Recreate Python environment"));
	m_uninstall = new QPushButton(tr("Uninstall"));
	m_rollback = new QPushButton(tr("Restore previous version"));
	m_rollback->setObjectName(QStringLiteral("addon_rollback"));
	for (QPushButton *b : {m_enable, m_consent, m_start, m_stop, m_settings, m_env, m_rollback, m_uninstall}) buttons->addWidget(b);
	rl->addLayout(buttons);
	rl->addWidget(new QLabel(tr("Log")));
	m_log = new QPlainTextEdit;
	m_log->setReadOnly(true);
	m_log->setMaximumBlockCount(400);
	rl->addWidget(m_log, 1);
	auto *log_buttons = new QHBoxLayout;
	auto *open_log = new QPushButton(tr("Open log file"));
	auto *open_folder = new QPushButton(tr("Open add-on folder"));
	log_buttons->addWidget(open_log);
	log_buttons->addWidget(open_folder);
	log_buttons->addStretch();
	rl->addLayout(log_buttons);
	split->addWidget(m_list);
	split->addWidget(right);
	split->setStretchFactor(1, 2);
		// wide enough for the names: the list alone would take its
		// minimum width and cut them off
	m_list->setMinimumWidth(m_list->fontMetrics().horizontalAdvance(QLatin1Char('x')) * 30);
	split->setSizes({fontMetrics().horizontalAdvance(QLatin1Char('x')) * 34, 600});
	auto *il = new QVBoxLayout(installed);
	il->addWidget(split);
	auto *install_row = new QHBoxLayout;
	auto *from_zip = new QPushButton(tr("Install from ZIP file…"));
	auto *reload = new QPushButton(tr("Reload"));
	install_row->addWidget(from_zip);
	install_row->addWidget(reload);
	install_row->addStretch();
	il->addLayout(install_row);
	tabs->addTab(installed, tr("Installed"));

		// available
	auto *available = new QWidget;
	auto *al = new QVBoxLayout(available);
	m_offers_state = new QLabel;
	m_offers_state->setWordWrap(true);
	al->addWidget(m_offers_state);
	m_offers = new QTreeWidget;
	m_offers->setHeaderLabels({tr("Add-on"), tr("Version"), tr("Installed"), tr("Author"), tr("License"), tr("Repository")});
	m_offers->setRootIsDecorated(false);
	m_offers->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	al->addWidget(m_offers, 1);
	auto *ar = new QHBoxLayout;
	auto *refresh = new QPushButton(tr("Check the repositories"));
	auto *install = new QPushButton(tr("Install or update"));
	ar->addWidget(refresh);
	ar->addWidget(install);
	ar->addStretch();
	al->addLayout(ar);
	tabs->addTab(available, tr("Available"));

		// developer
	auto *dev = new QWidget;
	auto *dl = new QVBoxLayout(dev);
	auto *dev_mode = new QCheckBox(tr("Developer mode: also load add-ons from these folders, without installing them"));
	dev_mode->setChecked(AddonRegistry::developerMode());
	auto *folders = new QListWidget;
	folders->addItems(AddonRegistry::developerFolders());
	auto *dr = new QHBoxLayout;
	auto *add_folder = new QPushButton(tr("Add folder…"));
	auto *remove_folder = new QPushButton(tr("Remove"));
	dr->addWidget(add_folder);
	dr->addWidget(remove_folder);
	dr->addStretch();
	dl->addWidget(dev_mode);
	dl->addWidget(folders, 1);
	dl->addLayout(dr);
	auto *sdk = new QLabel(tr("Python SDK used for add-ons: %1").arg(AddonPython::sdkDir().isEmpty()
		? tr("not found") : AddonPython::sdkDir()));
	sdk->setTextInteractionFlags(Qt::TextSelectableByMouse);
	dl->addWidget(sdk);
	QString why;
	const QString py = AddonPython::interpreter(&why);
	auto *pyl = new QLabel(tr("Python: %1").arg(py.isEmpty() ? why : py));
	pyl->setWordWrap(true);
	dl->addWidget(pyl);
	tabs->addTab(dev, tr("Developer"));

	auto *close = new QDialogButtonBox(QDialogButtonBox::Close);
	main->addWidget(close);
	connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);

	connect(m_list, &QListWidget::currentRowChanged, this, &AddonManagerDialog::showSelected);
	connect(&AddonRegistry::instance(), &AddonRegistry::changed, this, &AddonManagerDialog::fill);
	connect(&AddonHost::instance(), &AddonHost::addonStateChanged, this, &AddonManagerDialog::showSelected);
	connect(reload, &QPushButton::clicked, this, []() { AddonRegistry::instance().reload(); });
	connect(from_zip, &QPushButton::clicked, this, &AddonManagerDialog::installZip);
	connect(m_enable, &QPushButton::clicked, this, [this]() {
		const QString id = selectedId();
		const AddonRegistry::Entry *e = AddonRegistry::instance().find(id);
		if (!e) return;
		if (!e->enabled && !AddonUi::instance().askConsent(id, this)) return;
		const bool on = !e->enabled;
		if (!on) AddonHost::instance().stopAddon(id);
		AddonRegistry::instance().setEnabled(id, on);
		if (on && AddonHost::enabled()) {
			const AddonRegistry::Entry *n = AddonRegistry::instance().find(id);
			if (n && n->manifest.mode() == QLatin1String("service"))
				AddonUi::instance().prepareEnvironment(id, this, [id](bool ok, const QString &) {
					if (ok) AddonHost::instance().startService(id);
				});
		}
	});
	connect(m_consent, &QPushButton::clicked, this, [this]() {
		const QString id = selectedId();
		const AddonRegistry::Entry *e = AddonRegistry::instance().find(id);
		if (!e) return;
		if (e->consented) {
			if (QMessageBox::question(this, tr("Permissions"), tr("Withdraw the permissions of %1? It will ask again before it runs.")
						  .arg(e->manifest.name())) == QMessageBox::Yes) {
				AddonHost::instance().stopAddon(id);
				AddonRegistry::instance().setConsent(id, false);
			}
		} else {
			AddonUi::instance().askConsent(id, this);
		}
	});
	connect(m_start, &QPushButton::clicked, this, [this]() {
		const QString id = selectedId();
		AddonHost::instance().stopAddon(id);
		AddonUi::instance().prepareEnvironment(id, this, [this, id](bool ok, const QString &message) {
			QString error = message;
			if (ok && !AddonHost::instance().startService(id, &error))
				QMessageBox::warning(this, tr("Add-ons"), error);
			else if (!ok && !message.isEmpty()) QMessageBox::warning(this, tr("Add-ons"), message);
		});
	});
	connect(m_stop, &QPushButton::clicked, this, [this]() { AddonHost::instance().stopAddon(selectedId()); });
	connect(m_settings, &QPushButton::clicked, this, [this]() { editSettings(selectedId()); });
	connect(m_env, &QPushButton::clicked, this, [this]() {
		const QString id = selectedId();
		AddonHost::instance().stopAddon(id);
		QDir(AddonPython::environmentDir(id)).removeRecursively();
		AddonUi::instance().prepareEnvironment(id, this, [this](bool ok, const QString &message) {
			if (!ok && !message.isEmpty()) QMessageBox::warning(this, tr("Add-ons"), message);
			showSelected();
		});
	});
	connect(m_rollback, &QPushButton::clicked, this, [this]() {
		const QString id = selectedId();
		const QString previous = AddonInstaller::previousVersion(id);
		if (previous.isEmpty()
		    || QMessageBox::question(this, tr("Restore previous version"),
					     tr("Put %1 back to version %2?").arg(id, previous)) != QMessageBox::Yes)
			return;
		AddonHost::instance().stopAddon(id);
		const AddonInstaller::Result r = AddonInstaller::rollback(id);
		if (!r.ok) QMessageBox::warning(this, tr("Restore previous version"), r.error);
	});
	connect(m_uninstall, &QPushButton::clicked, this, [this]() {
		const QString id = selectedId();
		if (QMessageBox::question(this, tr("Uninstall"), tr("Remove %1 and its Python environment?").arg(id)) != QMessageBox::Yes)
			return;
		AddonHost::instance().stopAddon(id);
		QString error;
		if (!AddonRegistry::instance().uninstall(id, &error)) QMessageBox::warning(this, tr("Uninstall"), error);
	});
	connect(open_log, &QPushButton::clicked, this, [this]() {
		QDesktopServices::openUrl(QUrl::fromLocalFile(AddonRegistry::logFileOf(selectedId())));
	});
	connect(open_folder, &QPushButton::clicked, this, [this]() {
		if (const AddonRegistry::Entry *e = AddonRegistry::instance().find(selectedId()))
			QDesktopServices::openUrl(QUrl::fromLocalFile(e->folder));
	});

	m_installer = new AddonInstaller(this);
	connect(refresh, &QPushButton::clicked, this, [this]() {
		m_offers_state->setText(tr("Asking the repositories…"));
		m_installer->refresh();
	});
	connect(m_installer, &AddonInstaller::offersReady, this, [this](const QList<AddonInstaller::Offer> &, const QStringList &errors) {
		fillOffers();
		m_offers_state->setText(AddonInstaller::repositories().isEmpty()
			? tr("No repository is set: add the address of an add-on index in Settings > Add-ons.")
			: errors.isEmpty() ? tr("%n add-on(s) offered.", nullptr, int(m_installer->offers().size()))
					   : errors.join(QLatin1Char('\n')));
	});
	connect(install, &QPushButton::clicked, this, [this]() {
		QTreeWidgetItem *item = m_offers->currentItem();
		if (!item) return;
		const int index = item->data(0, Qt::UserRole).toInt();
		const AddonInstaller::Offer offer = m_installer->offers().value(index);
		if (QMessageBox::question(this, tr("Install add-on"),
			tr("Install %1 %2 by %3 from %4?\n\nAn add-on is a program that runs with your user rights. "
			   "Only install add-ons from sources you trust.").arg(offer.name, offer.version, offer.author, offer.repository))
		    != QMessageBox::Yes) return;
		for (const auto &dep : offer.dependencies) {
			const AddonRegistry::Entry *d = AddonRegistry::instance().find(dep.first);
			if (d && AddonVersion::parse(d->manifest.version()).satisfies(dep.second)) continue;
			for (const AddonInstaller::Offer &o : m_installer->offers())
				if (o.id == dep.first && AddonVersion::parse(o.version).satisfies(dep.second)) { m_installer->install(o); break; }
		}
		m_installer->install(offer);
	});
	connect(m_installer, &AddonInstaller::installed, this, [this](const AddonInstaller::Result &r) {
		if (r.ok) m_offers_state->setText(tr("%1 %2 installed. Switch it on in the Installed tab.").arg(r.id, r.version));
		else QMessageBox::warning(this, tr("Install add-on"), r.error);
		fillOffers();
	});

	connect(dev_mode, &QCheckBox::toggled, this, [](bool on) {
		AddonRegistry::setDeveloperMode(on);
		AddonRegistry::instance().reload();
	});
	connect(add_folder, &QPushButton::clicked, this, [this, folders]() {
		const QString d = QFileDialog::getExistingDirectory(this, tr("Add-on folder"));
		if (d.isEmpty()) return;
		folders->addItem(d);
		QStringList all;
		for (int i = 0; i < folders->count(); ++i) all << folders->item(i)->text();
		AddonRegistry::setDeveloperFolders(all);
		AddonRegistry::instance().reload();
	});
	connect(remove_folder, &QPushButton::clicked, this, [folders]() {
		delete folders->currentItem();
		QStringList all;
		for (int i = 0; i < folders->count(); ++i) all << folders->item(i)->text();
		AddonRegistry::setDeveloperFolders(all);
		AddonRegistry::instance().reload();
	});

	AddonRegistry::instance().reload();
	fill();
}

QString AddonManagerDialog::selectedId() const
{
	return m_list->currentItem() ? m_list->currentItem()->data(Qt::UserRole).toString() : QString();
}

void AddonManagerDialog::fill()
{
	const QString keep = selectedId();
	m_list->clear();
	for (const AddonRegistry::Entry &e : AddonRegistry::instance().entries()) {
		const QString name = e.manifest.name().isEmpty() ? QFileInfo(e.folder).fileName() : e.manifest.name();
		auto *item = new QListWidgetItem(QStringLiteral("%1 %2%3").arg(name, e.manifest.version(),
			e.development ? tr(" (developer)") : QString()), m_list);
		item->setData(Qt::UserRole, e.manifest.id().isEmpty() ? e.folder : e.manifest.id());
		if (!e.problem.isEmpty()) item->setForeground(QColor(QStringLiteral("#b3261e")));
		else if (!e.enabled) item->setForeground(QColor(QStringLiteral("#777777")));
		if (item->data(Qt::UserRole).toString() == keep) m_list->setCurrentItem(item);
	}
	if (!m_list->currentItem() && m_list->count()) m_list->setCurrentRow(0);
	showSelected();
}

void AddonManagerDialog::showSelected()
{
	const QString id = selectedId();
	const QList<AddonRegistry::Entry> entries = AddonRegistry::instance().entries();
	const AddonRegistry::Entry *e = nullptr;
	for (const AddonRegistry::Entry &x : entries)
		if (x.manifest.id() == id || x.folder == id) { e = &x; break; }
	for (QPushButton *b : {m_enable, m_consent, m_start, m_stop, m_settings, m_env, m_rollback, m_uninstall}) b->setEnabled(e);
	if (!e) { m_details->clear(); m_log->clear(); m_enable->setText(tr("Switch on")); return; }
	const AddonManifest &m = e->manifest;
	const bool running = AddonHost::instance().isRunning(m.id());
	QString html = QStringLiteral("<h3>%1 %2</h3><p>%3</p>").arg(m.name().toHtmlEscaped(), m.version().toHtmlEscaped(),
								      m.description().toHtmlEscaped());
	html += tr("<p>Id: %1<br>Author: %2<br>License: %3<br>API: %4<br>Kind: %5 (%6)<br>Folder: %7</p>")
		.arg(m.id().toHtmlEscaped(), m.author().toHtmlEscaped(), m.license().toHtmlEscaped(),
		     m.apiRequirement().toHtmlEscaped(), m.mode(), m.runtimeType(), e->folder.toHtmlEscaped());
	html += tr("<p>Permissions: %1 – %2</p>").arg(m.permissions().join(QStringLiteral(", ")),
		e->consented ? tr("agreed") : tr("not agreed yet"));
	if (!e->problem.isEmpty())
		html += QStringLiteral("<p style='color:#b3261e'>%1</p>").arg(e->problem.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
	for (const QString &w : m.warnings()) html += QStringLiteral("<p style='color:#8a5a00'>%1</p>").arg(w.toHtmlEscaped());
	html += tr("<p>State: %1</p>").arg(running ? tr("running")
		: AddonHost::instance().lastExit(m.id()).isEmpty() ? tr("not running")
		: tr("not running, last %1").arg(AddonHost::instance().lastExit(m.id())));
	if (m.runtimeType() == QLatin1String("python") && !m.requirementsFile().isEmpty())
		html += tr("<p>Python environment: %1</p>").arg(AddonPython::environmentReady(m.id()) ? tr("ready") : tr("not set up"));
	m_details->setText(html);
	m_enable->setText(e->enabled ? tr("Switch off") : tr("Switch on"));
	m_consent->setText(e->consented ? tr("Withdraw permissions") : tr("Permissions…"));
	m_start->setEnabled(e->runnable() && m.mode() == QLatin1String("service"));
	m_stop->setEnabled(running);
	m_settings->setEnabled(!m.settings().isEmpty() || !m.contributions(QStringLiteral("settingsPages")).isEmpty());
	m_env->setEnabled(m.runtimeType() == QLatin1String("python") && !m.requirementsFile().isEmpty());
	m_uninstall->setEnabled(!e->development);
	const QString previous = e->development ? QString() : AddonInstaller::previousVersion(e->manifest.id());
	m_rollback->setEnabled(!previous.isEmpty());
	m_rollback->setToolTip(previous.isEmpty() ? QString() : tr("Version %1").arg(previous));

	QStringList lines = AddonHost::instance().recentLog(m.id());
	if (lines.isEmpty()) {
		QFile f(AddonRegistry::logFileOf(m.id()));
		if (f.open(QIODevice::ReadOnly)) {
			const QByteArray all = f.readAll();
			lines = QString::fromUtf8(all.right(20000)).split(QLatin1Char('\n'));
		}
	}
	m_log->setPlainText(lines.join(QLatin1Char('\n')));
}

void AddonManagerDialog::installZip()
{
	const QString path = QFileDialog::getOpenFileName(this, tr("Install add-on"), QString(), tr("Add-on (*.zip *.qetaddon)"));
	if (path.isEmpty()) return;
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) return;
	const QByteArray zip = f.readAll();
	QString error;
	const AddonManifest m = AddonInstaller::inspect(zip, &error);
	if (!error.isEmpty()) {
		QMessageBox::warning(this, tr("Install add-on"), error);
		return;
	}
	if (QMessageBox::question(this, tr("Install add-on"),
		tr("Install %1 %2 by %3?\nIt asks for: %4\n\nAn add-on is a program that runs with your user rights. "
		   "Only install add-ons from sources you trust.").arg(m.name(), m.version(), m.author(),
			m.permissions().join(QStringLiteral(", ")))) != QMessageBox::Yes)
		return;
	const AddonInstaller::Result r = AddonInstaller::installZip(zip);
	if (!r.ok) QMessageBox::warning(this, tr("Install add-on"), r.error);
}

void AddonManagerDialog::fillOffers()
{
	m_offers->clear();
	const QList<AddonInstaller::Offer> offers = m_installer->offers();
	for (int i = 0; i < offers.size(); ++i) {
		const AddonInstaller::Offer &o = offers.at(i);
		const AddonRegistry::Entry *e = AddonRegistry::instance().find(o.id);
		QString installed = e ? e->manifest.version() : QString();
		if (e && AddonVersion::parse(e->manifest.version()) < AddonVersion::parse(o.version))
			installed += tr(" (update)");
		auto *item = new QTreeWidgetItem(m_offers, {o.name, o.version, installed, o.author, o.license, o.repository});
		item->setToolTip(0, o.description);
		item->setData(0, Qt::UserRole, i);
	}
}

void AddonManagerDialog::editSettings(const QString &id)
{
	const AddonRegistry::Entry *e = AddonRegistry::instance().find(id);
	if (!e) return;
	QJsonArray fields;
	for (const QJsonValue &v : e->manifest.json().value(QStringLiteral("settings")).toArray()) fields << v;
	for (const QJsonValue &page : e->manifest.contributions(QStringLiteral("settingsPages")))
		for (const QJsonValue &v : page.toObject().value(QStringLiteral("fields")).toArray()) fields << v;
	QDialog d(this);
	d.setWindowTitle(tr("Settings of %1").arg(e->manifest.name()));
	auto *l = new QVBoxLayout(&d);
	auto *form = new AddonForm(fields, QJsonArray(), e->folder, &d);
	form->setValues(QJsonObject::fromVariantMap(AddonRegistry::instance().settings(id)));
	l->addWidget(form);
	auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	l->addWidget(bb);
	connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
	connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
	if (d.exec() != QDialog::Accepted) return;
	const QJsonObject values = form->values();
	for (auto it = values.begin(); it != values.end(); ++it)
		AddonRegistry::instance().setSetting(id, it.key(), it.value().toVariant());
}
