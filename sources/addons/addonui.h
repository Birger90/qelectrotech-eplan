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
#ifndef ADDONUI_H
#define ADDONUI_H

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <functional>

class QAction;
class QDockWidget;
class QLabel;
class QMenu;
class QProgressBar;
class QToolBar;
class QETDiagramEditor;
class DiagramView;
class AddonForm;

/**
	@brief What add-ons show in the editor: their commands in the menus,
	tool bars, context menus and the shortcut settings, importers and
	exporters in the File menu, docks, status bar items, progress bars,
	notifications and the dialogs they ask for (built by QElectroTech from
	a description, see AddonForm), plus the "Add-ons" menu with the
	manager.

	Rebuilt whenever the list of add-ons changes. Commands of an add-on
	that cannot run are not shown.
*/
class AddonUi : public QObject
{
	Q_OBJECT
	public:
		static AddonUi &instance();
			/// called once the editor has its menus
		void attach(QETDiagramEditor *editor);
		void rebuild();

			/// ask the user to agree to the permissions of @p id;
			/// true when they did
		bool askConsent(const QString &id, QWidget *parent);
			/// prepare the Python environment of @p id (asks first
			/// when it installs packages); @p done(ok, message)
		void prepareEnvironment(const QString &id, QWidget *parent,
					std::function<void(bool, const QString &)> done);
		void openManager();

	signals:
			/// an add-on had the element collection read again
			/// (ui.reloadCollection): for what keeps an index of it
		void collectionReloaded();

	private:
		AddonUi();
		void handle(const QString &addon, const QString &method, const QJsonObject &params,
			    std::function<void(const QJsonValue &, const QString &)> done);
		friend class AddonHost;
		void notify(const QString &addon, const QString &message, const QString &level, int timeout_ms);
		QAction *actionFor(const QString &addon, const QString &command);
		void trigger(const QString &addon, const QString &command, const QJsonObject &extra = QJsonObject());
		QList<QAction *> contextActions(DiagramView *view);

		QPointer<QETDiagramEditor> m_editor;
		QPointer<QMenu> m_addons_menu, m_import_menu, m_export_menu;
		QList<QPointer<QAction>> m_actions;		///< everything we added, removed on rebuild
		QHash<QString, QPointer<QAction>> m_command_actions;	///< addon/command -> action
		QList<QPointer<QToolBar>> m_tool_bars;
		QList<QPointer<QMenu>> m_menus;
		QHash<QString, QPointer<QDockWidget>> m_docks;	///< addon/dock
		QHash<QString, QPointer<AddonForm>> m_dock_forms;
		QHash<QString, QPointer<QLabel>> m_status;	///< addon/item
		QHash<QString, QPointer<QProgressBar>> m_progress;
};

#endif // ADDONUI_H
