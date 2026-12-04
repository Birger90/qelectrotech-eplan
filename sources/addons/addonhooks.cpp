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
#include "addonhooks.h"

#include <QMenu>

AddonHooks &AddonHooks::instance()
{
	static AddonHooks hooks;
	return hooks;
}

void AddonHooks::registerMenu(const QString &id, QMenu *menu)
{
	m_menus.insert(id, menu);
}

QMenu *AddonHooks::menu(const QString &id) const
{
	return m_menus.value(id);
}

QList<QAction *> AddonHooks::contextActions(DiagramView *view) const
{
	return m_context ? m_context(view) : QList<QAction *>();
}
