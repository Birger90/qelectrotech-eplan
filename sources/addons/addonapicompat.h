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
#ifndef ADDONAPICOMPAT_H
#define ADDONAPICOMPAT_H

#include <QJsonArray>
#include <QJsonValue>
#include <QString>

/**
	@brief Keeps add-ons written for API 1 (1.0 to 1.2) running on API 2.

	API 1 was the API of an edition of QElectroTech with more methods than
	the core (dev_doc/addons/api-history/1.2.txt). On API 2:

	@li a method of API 1 that this build has is called as before; where
	its parameters or its result changed, adaptArguments() and
	adaptResult() turn the API 1 call into the API 2 one and back;
	@li a method of API 1 that this build does not have (and no
	extension provides) fails with a message that names it as missing,
	not as unknown (missingMessage()).

	Only sessions of add-ons that ask for API 1 go through here.
*/
namespace AddonApiCompat
{
		/// whether @p method was part of API 1.2
	bool inApi1(const QString &method);

		/**
			@brief Turn the arguments of an API 1 call of @p method
			into those of this build.
			@param note set when the call runs but does less than
			in API 1 (said in the result where API 1 had a text)
			@return false with @p why when it cannot be done here
		*/
	bool adaptArguments(const QString &method, QJsonArray *args,
			    QString *note, QString *why);

		/// the API 1 form of the result of @p method
	QJsonValue adaptResult(const QString &method, const QJsonValue &result,
			       const QString &note);

		/// why @p method of API 1 cannot be called here
	QString missingMessage(const QString &method);

		/**
			@brief An edition that still has the API 1 form of
			@p method under the name @p replacement (its extension)
			says so: API 1 calls of @p method then go there, with
			their arguments and result as they are.
		*/
	void setReplacement(const QString &method, const QString &replacement);
		/// the replacement of @p method, or empty
	QString replacement(const QString &method);
}

#endif // ADDONAPICOMPAT_H
