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
#ifndef QET_UPDATE_INSTALL_H
#define QET_UPDATE_INSTALL_H

/**
	@file
	What the update helper (qet-updater) does, without Qt: QElectroTech
	has ended when it runs, and on Linux it runs from a copy outside the
	AppImage, whose libraries are gone with it. Standard C++17 and miniz
	only, so the tests can call it directly.

	@li kind "zip": the program folder (Windows) is replaced by the
	contents of the archive. The new files go into "<folder>.new", then
	"<folder>" becomes "<folder>.old" and "<folder>.new" becomes
	"<folder>". Nothing outside the program folder is touched: projects,
	settings and add-ons live in the user's folders.
	@li kind "file": one file (an AppImage) is replaced the same way.

	A failed step puts the old version back (rollback()).
*/

#include <filesystem>
#include <string>
#include <vector>

namespace qet_update {

namespace fs = std::filesystem;

struct Plan
{
	std::string kind;		///< "zip" or "file"
	fs::path package;		///< the downloaded update
	fs::path target;		///< the program folder (zip) or file
	fs::path executable;		///< the program, relative to target (zip) or empty (file)
};

	/// the folder or file the new version is built in, and the backup
fs::path newPath(const Plan &plan);
fs::path oldPath(const Plan &plan);

	/**
		@brief Extract @p zip into @p dir (made), refusing names that
		leave it; a single top folder of the archive is left out.
	*/
bool extractZip(const fs::path &zip, const fs::path &dir, std::string *error);

	/**
		@brief Put the new version in place, keeping the old one as
		oldPath(). @return false with @p error when it could not; the
		old version is then in place again.
	*/
bool install(const Plan &plan, std::string *error);

	/// put the old version back (after the new one failed to start)
bool rollback(const Plan &plan, std::string *error);

	/// the program to start: target/executable, or target itself
fs::path program(const Plan &plan);

}

#endif
