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
#ifndef ADDONSCONFIGPAGE_H
#define ADDONSCONFIGPAGE_H

#include "../ui/configpage/configpage.h"

#include <QHash>
#include <QPointer>

class QCheckBox;
class QLineEdit;
class QPlainTextEdit;
class AddonForm;

/**
	@brief Settings > Add-ons: whether add-ons may run (off by default),
	the Python to use, the repositories, and the settings pages the
	add-ons declare (built from their manifests).
*/
class AddonsConfigPage : public ConfigPage
{
	Q_OBJECT
	public:
		explicit AddonsConfigPage(QWidget *parent = nullptr);
		void applyConf() override;
		QString title() const override;
		QIcon icon() const override;

	private:
		QCheckBox *m_enabled = nullptr;
		QLineEdit *m_python = nullptr;
		QPlainTextEdit *m_repositories = nullptr;
		QHash<QString, QPointer<AddonForm>> m_forms;
};

#endif // ADDONSCONFIGPAGE_H
