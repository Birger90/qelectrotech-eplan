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
#ifndef ADDONFORM_H
#define ADDONFORM_H

#include "addonmanifest.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

/**
	@brief A form QElectroTech builds from a declarative description sent
	by an add-on (dialog, dock, settings page): the add-on says which
	fields, QElectroTech makes the Qt widgets. No window of another
	process is embedded anywhere.

	Fields: string, text, int, double, bool, choice, file, folder, color,
	label (text only), image (a PNG/JPEG file or base64 "data"), list
	(choices, several can be picked). Buttons: {"id", "label"} pairs; a
	button press is reported by buttonPressed(). See
	dev_doc/addons/ui.md.
*/
class AddonForm : public QWidget
{
	Q_OBJECT
	public:
		AddonForm(const QJsonArray &fields, const QJsonArray &buttons, const QString &addon_folder,
			  QWidget *parent = nullptr);

		QJsonObject values() const;
		void setValues(const QJsonObject &values);
			/// replace the fields (a dock the add-on updates)
		void rebuild(const QJsonArray &fields, const QJsonArray &buttons);
		QStringList errors() const { return m_errors; }

	signals:
		void valueChanged(const QString &key, const QJsonValue &value);
		void buttonPressed(const QString &id);

	private:
		void build(const QJsonArray &fields, const QJsonArray &buttons);
		QJsonValue value(const QString &key) const;
		QString m_folder;
		QHash<QString, QWidget *> m_widgets;
		QHash<QString, QString> m_types;
		QStringList m_keys;
		QStringList m_errors;
		QWidget *m_body = nullptr;
};

#endif // ADDONFORM_H
