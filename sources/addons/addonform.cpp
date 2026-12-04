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
#include "addonform.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

AddonForm::AddonForm(const QJsonArray &fields, const QJsonArray &buttons, const QString &addon_folder,
		     QWidget *parent) :
	QWidget(parent),
	m_folder(addon_folder)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	build(fields, buttons);
}

void AddonForm::rebuild(const QJsonArray &fields, const QJsonArray &buttons)
{
	const QJsonObject keep = values();
	build(fields, buttons);
	setValues(keep);
}

void AddonForm::build(const QJsonArray &fields, const QJsonArray &buttons)
{
	delete m_body;
	m_widgets.clear();
	m_types.clear();
	m_keys.clear();
	m_errors.clear();
	m_body = new QWidget(this);
	layout()->addWidget(m_body);
	auto *outer = new QVBoxLayout(m_body);
	outer->setContentsMargins(0, 0, 0, 0);
	auto *form = new QFormLayout;
	outer->addLayout(form);

	const QList<AddonSetting> list = AddonManifest::parseFields(fields, QStringLiteral("fields"), &m_errors);
	for (int i = 0; i < list.size(); ++i) {
		const AddonSetting &f = list.at(i);
		const QJsonObject raw = fields.at(i).toObject();
		const QString key = f.key;
		QWidget *w = nullptr;
		auto changed = [this, key]() { emit valueChanged(key, value(key)); };
		if (f.type == QLatin1String("label")) {
			auto *l = new QLabel(f.label);
			l->setWordWrap(true);
			l->setTextFormat(Qt::PlainText);
			form->addRow(l);
			if (!key.isEmpty()) { m_widgets.insert(key, l); m_types.insert(key, f.type); }
			continue;
		}
		if (f.type == QLatin1String("image")) {
			auto *l = new QLabel;
			QPixmap pm;
			const QString data = raw.value(QStringLiteral("data")).toString();
			const QString file = raw.value(QStringLiteral("file")).toString();
			if (!data.isEmpty()) pm.loadFromData(QByteArray::fromBase64(data.toLatin1()));
			else if (!file.isEmpty()) pm.load(QFileInfo(file).isAbsolute() ? file : QDir(m_folder).filePath(file));
			const int maxw = raw.value(QStringLiteral("width")).toInt(480);
			if (!pm.isNull() && pm.width() > maxw) pm = pm.scaledToWidth(maxw, Qt::SmoothTransformation);
			l->setPixmap(pm);
			form->addRow(l);
			if (!key.isEmpty()) { m_widgets.insert(key, l); m_types.insert(key, f.type); }
			continue;
		}
		if (f.type == QLatin1String("string")) {
			auto *e = new QLineEdit(f.defaultValue.toString());
			connect(e, &QLineEdit::textChanged, this, changed);
			w = e;
		} else if (f.type == QLatin1String("text")) {
			auto *e = new QPlainTextEdit(f.defaultValue.toString());
			e->setMinimumHeight(80);
			connect(e, &QPlainTextEdit::textChanged, this, changed);
			w = e;
		} else if (f.type == QLatin1String("int")) {
			auto *e = new QSpinBox;
			e->setRange(f.hasRange ? int(f.min) : -1000000, f.hasRange ? int(f.max) : 1000000);
			e->setValue(f.defaultValue.toInt());
			connect(e, &QSpinBox::valueChanged, this, changed);
			w = e;
		} else if (f.type == QLatin1String("double")) {
			auto *e = new QDoubleSpinBox;
			e->setDecimals(raw.value(QStringLiteral("decimals")).toInt(2));
			e->setRange(f.hasRange ? f.min : -1e9, f.hasRange ? f.max : 1e9);
			e->setSuffix(raw.value(QStringLiteral("unit")).toString().isEmpty()
				     ? QString() : QStringLiteral(" ") + raw.value(QStringLiteral("unit")).toString());
			e->setValue(f.defaultValue.toDouble());
			connect(e, &QDoubleSpinBox::valueChanged, this, changed);
			w = e;
		} else if (f.type == QLatin1String("bool")) {
			auto *e = new QCheckBox;
			e->setChecked(f.defaultValue.toBool());
			connect(e, &QCheckBox::toggled, this, changed);
			w = e;
		} else if (f.type == QLatin1String("choice")) {
			auto *e = new QComboBox;
			e->addItems(f.choices);
			e->setCurrentText(f.defaultValue.toString());
			connect(e, &QComboBox::currentTextChanged, this, changed);
			w = e;
		} else if (f.type == QLatin1String("list")) {
			auto *e = new QListWidget;
			e->setSelectionMode(QAbstractItemView::ExtendedSelection);
			e->addItems(f.choices);
			const QStringList picked = f.defaultValue.toStringList();
			for (int r = 0; r < e->count(); ++r)
				e->item(r)->setSelected(picked.contains(e->item(r)->text()));
			e->setMinimumHeight(120);
			connect(e, &QListWidget::itemSelectionChanged, this, changed);
			w = e;
		} else if (f.type == QLatin1String("file") || f.type == QLatin1String("folder")) {
			auto *box = new QWidget;
			auto *h = new QHBoxLayout(box);
			h->setContentsMargins(0, 0, 0, 0);
			auto *e = new QLineEdit(f.defaultValue.toString());
			e->setObjectName(QStringLiteral("path"));
			auto *b = new QToolButton;
			b->setText(QStringLiteral("…"));
			h->addWidget(e);
			h->addWidget(b);
			const bool folder = f.type == QLatin1String("folder");
			const bool save = raw.value(QStringLiteral("save")).toBool();
			const QString filter = raw.value(QStringLiteral("filter")).toString();
			connect(b, &QToolButton::clicked, this, [this, e, folder, save, filter, label = f.label]() {
				const QString p = folder ? QFileDialog::getExistingDirectory(this, label, e->text())
						: save ? QFileDialog::getSaveFileName(this, label, e->text(), filter)
						       : QFileDialog::getOpenFileName(this, label, e->text(), filter);
				if (!p.isEmpty()) e->setText(p);
			});
			connect(e, &QLineEdit::textChanged, this, changed);
			w = box;
		} else if (f.type == QLatin1String("color")) {
			const QString initial = f.defaultValue.toString().isEmpty() ? QStringLiteral("#000000")
										     : f.defaultValue.toString();
			auto *b = new QPushButton(initial);
			b->setProperty("color", initial);
			connect(b, &QPushButton::clicked, this, [this, b, changed]() {
				const QColor c = QColorDialog::getColor(QColor(b->property("color").toString()), this);
				if (!c.isValid()) return;
				b->setProperty("color", c.name());
				b->setText(c.name());
				changed();
			});
			w = b;
		}
		if (!w) continue;
		if (raw.contains(QStringLiteral("tooltip"))) w->setToolTip(raw.value(QStringLiteral("tooltip")).toString());
		w->setEnabled(!raw.value(QStringLiteral("readOnly")).toBool());
		form->addRow(f.label, w);
		m_widgets.insert(key, w);
		m_types.insert(key, f.type);
		m_keys << key;
	}

	if (!buttons.isEmpty()) {
		auto *row = new QHBoxLayout;
		row->addStretch();
		for (const QJsonValue &bv : buttons) {
			const QJsonObject b = bv.toObject();
			auto *pb = new QPushButton(b.value(QStringLiteral("label")).toString());
			const QString id = b.value(QStringLiteral("id")).toString();
			connect(pb, &QPushButton::clicked, this, [this, id]() { emit buttonPressed(id); });
			row->addWidget(pb);
		}
		outer->addLayout(row);
	}
	outer->addStretch();
}

QJsonValue AddonForm::value(const QString &key) const
{
	QWidget *w = m_widgets.value(key);
	const QString t = m_types.value(key);
	if (!w) return QJsonValue();
	if (t == QLatin1String("string")) return static_cast<QLineEdit *>(w)->text();
	if (t == QLatin1String("text")) return static_cast<QPlainTextEdit *>(w)->toPlainText();
	if (t == QLatin1String("int")) return static_cast<QSpinBox *>(w)->value();
	if (t == QLatin1String("double")) return static_cast<QDoubleSpinBox *>(w)->value();
	if (t == QLatin1String("bool")) return static_cast<QCheckBox *>(w)->isChecked();
	if (t == QLatin1String("choice")) return static_cast<QComboBox *>(w)->currentText();
	if (t == QLatin1String("list")) {
		QJsonArray a;
		for (QListWidgetItem *i : static_cast<QListWidget *>(w)->selectedItems()) a << i->text();
		return a;
	}
	if (t == QLatin1String("file") || t == QLatin1String("folder"))
		return w->findChild<QLineEdit *>(QStringLiteral("path"))->text();
	if (t == QLatin1String("color")) return w->property("color").toString();
	return QJsonValue();
}

QJsonObject AddonForm::values() const
{
	QJsonObject o;
	for (const QString &k : m_keys) o.insert(k, value(k));
	return o;
}

void AddonForm::setValues(const QJsonObject &values)
{
	for (auto it = values.begin(); it != values.end(); ++it) {
		QWidget *w = m_widgets.value(it.key());
		const QString t = m_types.value(it.key());
		const QJsonValue v = it.value();
		if (!w) continue;
		const QSignalBlocker block(w);
		if (t == QLatin1String("string")) static_cast<QLineEdit *>(w)->setText(v.toString());
		else if (t == QLatin1String("text")) static_cast<QPlainTextEdit *>(w)->setPlainText(v.toString());
		else if (t == QLatin1String("int")) static_cast<QSpinBox *>(w)->setValue(v.toInt());
		else if (t == QLatin1String("double")) static_cast<QDoubleSpinBox *>(w)->setValue(v.toDouble());
		else if (t == QLatin1String("bool")) static_cast<QCheckBox *>(w)->setChecked(v.toBool());
		else if (t == QLatin1String("choice")) static_cast<QComboBox *>(w)->setCurrentText(v.toString());
		else if (t == QLatin1String("label")) static_cast<QLabel *>(w)->setText(v.toString());
		else if (t == QLatin1String("image")) {
			QPixmap pm;
			pm.loadFromData(QByteArray::fromBase64(v.toString().toLatin1()));
			static_cast<QLabel *>(w)->setPixmap(pm);
		} else if (t == QLatin1String("list")) {
			auto *l = static_cast<QListWidget *>(w);
			QStringList picked;
			for (const QJsonValue &x : v.toArray()) picked << x.toString();
			for (int r = 0; r < l->count(); ++r) l->item(r)->setSelected(picked.contains(l->item(r)->text()));
		} else if (t == QLatin1String("file") || t == QLatin1String("folder")) {
			w->findChild<QLineEdit *>(QStringLiteral("path"))->setText(v.toString());
		} else if (t == QLatin1String("color")) {
			w->setProperty("color", v.toString());
			static_cast<QPushButton *>(w)->setText(v.toString());
		}
	}
}
