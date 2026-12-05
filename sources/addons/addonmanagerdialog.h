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
#ifndef ADDONMANAGERDIALOG_H
#define ADDONMANAGERDIALOG_H

#include "addoninstaller.h"

#include <QDialog>

class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QLabel;
class QTreeWidget;

/**
	@brief Tools > Add-ons > Manage: the installed add-ons (on/off,
	permissions, start, stop, restart, log, settings, Python environment,
	uninstall), installing from a ZIP file or from the repositories set in
	the settings (with updates), and the developer folders.
*/
class AddonManagerDialog : public QDialog
{
	Q_OBJECT
	public:
		explicit AddonManagerDialog(QWidget *parent = nullptr);

	private:
		void fill();
		void fillOffers();
		void showSelected();
		QString selectedId() const;
		void installZip();
		void editSettings(const QString &id);

		QListWidget *m_list = nullptr;
		QLabel *m_details = nullptr;
		QPlainTextEdit *m_log = nullptr;
		QPushButton *m_enable = nullptr, *m_start = nullptr, *m_stop = nullptr, *m_settings = nullptr,
			*m_uninstall = nullptr, *m_rollback = nullptr, *m_env = nullptr, *m_consent = nullptr;
		QTreeWidget *m_offers = nullptr;
		QLabel *m_offers_state = nullptr;
		AddonInstaller *m_installer = nullptr;
};

#endif // ADDONMANAGERDIALOG_H
