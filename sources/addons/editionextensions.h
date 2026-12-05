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
#ifndef EDITIONEXTENSIONS_H
#define EDITIONEXTENSIONS_H

#include <QString>

/**
	@brief What this edition (qelectrotech-eplan) adds to the add-on
	system of the plugin framework, through its extension points
	(dev_doc/addons/capabilities.md), registered once at start:

	@li the message extension "cad" (cad.info, cad.registerMesh,
	cad.meshInfo) and its permission: STEP models and meshes for the
	cabinet layout's 3D view; the 3D view reads a mesh an add-on made;
	@li its own script API methods (sources/addons/edition-api.txt) are
	registered by the framework itself; here only the API 1 forms of the
	three cabinet methods whose signature changed in API 2;
	@li the part import index is read again when an add-on reloads the
	element collection.
*/
namespace EditionExtensions
{
	void registerAll();
		/// a mesh an add-on made for a model file (cad.registerMesh)
	QString meshFor(const QString &source);
}

#endif // EDITIONEXTENSIONS_H
