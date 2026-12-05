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
#include "addonsconfigpage.h"

#include "../qeticons.h"
#include "addonform.h"
#include "addonhost.h"
#include "addoninstaller.h"
#include "addonregistry.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

AddonsConfigPage::AddonsConfigPage(QWidget *parent) :
	ConfigPage(parent)
{
	auto *outer = new QVBoxLayout(this);
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	outer->addWidget(scroll);
	auto *body = new QWidget;
	scroll->setWidget(body);
	auto *layout = new QVBoxLayout(body);

	m_enabled = new QCheckBox(tr("Allow add-ons (programs that extend QElectroTech; each one asks "
				     "for its permissions before it runs)"));
	m_enabled->setChecked(QSettings().value(QStringLiteral("addons/enabled"), false).toBool());
	layout->addWidget(m_enabled);
	auto *note = new QLabel(tr("An add-on runs as a program of its own with your user rights. The permissions "
				   "limit what it may ask QElectroTech to do, not what the program itself can do "
				   "with your files or the network."));
	note->setWordWrap(true);
	layout->addWidget(note);

	auto *form = new QFormLayout;
	m_python = new QLineEdit(QSettings().value(QStringLiteral("addons/python")).toString());
	m_python->setPlaceholderText(tr("found automatically"));
	auto *pick = new QToolButton;
	pick->setText(QStringLiteral("…"));
	auto *row = new QHBoxLayout;
	row->addWidget(m_python);
	row->addWidget(pick);
	form->addRow(tr("Python 3 for add-ons:"), row);
	connect(pick, &QToolButton::clicked, this, [this]() {
		const QString p = QFileDialog::getOpenFileName(this, tr("Python 3"));
		if (!p.isEmpty()) m_python->setText(p);
	});
	m_repositories = new QPlainTextEdit(AddonInstaller::repositories().join(QLatin1Char('\n')));
	m_repositories->setPlaceholderText(tr("One index address per line, https://… or a local file"));
	m_repositories->setMaximumHeight(90);
	form->addRow(tr("Add-on repositories:"), m_repositories);
	layout->addLayout(form);

	for (const AddonRegistry::Entry &e : AddonRegistry::instance().entries()) {
		if (!e.problem.isEmpty()) continue;
		for (const QJsonValue &v : e.manifest.contributions(QStringLiteral("settingsPages"))) {
			const QJsonObject page = v.toObject();
			auto *box = new QGroupBox(QStringLiteral("%1 – %2").arg(e.manifest.name(),
				page.value(QStringLiteral("title")).toString(tr("Settings"))));
			auto *bl = new QVBoxLayout(box);
			auto *f = new AddonForm(page.value(QStringLiteral("fields")).toArray(), QJsonArray(), e.folder, box);
			f->setValues(QJsonObject::fromVariantMap(AddonRegistry::instance().settings(e.manifest.id())));
			bl->addWidget(f);
			layout->addWidget(box);
			m_forms.insert(e.manifest.id() + QLatin1Char('/') + page.value(QStringLiteral("id")).toString(), f);
		}
	}
	layout->addStretch();
}

void AddonsConfigPage::applyConf()
{
	const bool was = AddonHost::enabled();
	AddonHost::setEnabled(m_enabled->isChecked());
	QSettings().setValue(QStringLiteral("addons/python"), m_python->text().trimmed());
	QStringList repos;
	for (const QString &l : m_repositories->toPlainText().split(QLatin1Char('\n')))
		if (!l.trimmed().isEmpty()) repos << l.trimmed();
	AddonInstaller::setRepositories(repos);
	for (auto it = m_forms.begin(); it != m_forms.end(); ++it) {
		if (!it.value()) continue;
		const QString id = it.key().section(QLatin1Char('/'), 0, 0);
		const QJsonObject values = it.value()->values();
		for (auto v = values.begin(); v != values.end(); ++v)
			if (AddonRegistry::instance().setting(id, v.key()) != v.value().toVariant())
				AddonRegistry::instance().setSetting(id, v.key(), v.value().toVariant());
	}
	if (!was && AddonHost::enabled()) AddonHost::instance().start();
	if (was && !AddonHost::enabled()) AddonHost::instance().shutdown();
	AddonRegistry::instance().reload();
}

QString AddonsConfigPage::title() const
{
	return tr("Add-ons");
}

QIcon AddonsConfigPage::icon() const
{
	return QET::Icons::Settings;
}
