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
#ifndef ADDONHOOKS_H
#define ADDONHOOKS_H

#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <functional>

class QAction;
class QMenu;
class QETProject;
class DiagramView;

/**
	@brief Where the rest of QElectroTech tells the add-on system what
	happens, and where it asks the add-ons for their menu entries.

	The only part of the add-on system the editor, the project and the
	simulation include: a one-line call at the place something happens.
	Costs nothing while no add-on runs: the signals go nowhere.
*/
class AddonHooks : public QObject
{
	Q_OBJECT
	public:
		static AddonHooks &instance();

			/// the editor's menus, by the ids of AddonManifest::menuIds()
		void registerMenu(const QString &id, QMenu *menu);
		QMenu *menu(const QString &id) const;
		QStringList menuIds() const { return m_menus.keys(); }

			/// the entries add-ons put in the context menu of a folio
		using ContextProvider = std::function<QList<QAction *>(DiagramView *)>;
		void setContextProvider(ContextProvider provider) { m_context = std::move(provider); }
		QList<QAction *> contextActions(DiagramView *view) const;

		void projectOpened(QETProject *project) { emit opened(project); }
		void projectClosed(QETProject *project) { emit closed(project); }
		void projectSaved(QETProject *project) { emit saved(project); }
		void folioActivated(DiagramView *view) { emit activated(view); }
		void simulationStarted() { emit simulation(true); }
		void simulationStopped() { emit simulation(false); }
			/// the editor window was built: menus are registered
		void editorReady(QObject *editor) { emit editorCreated(editor); }

	signals:
		void opened(QETProject *project);
		void closed(QETProject *project);
		void saved(QETProject *project);
		void activated(DiagramView *view);
		void simulation(bool running);
		void editorCreated(QObject *editor);

	private:
		AddonHooks() = default;
		QHash<QString, QPointer<QMenu>> m_menus;
		ContextProvider m_context;
};

#endif // ADDONHOOKS_H
