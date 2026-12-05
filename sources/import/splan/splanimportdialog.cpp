/*
	Copyright 2006-2026 The QElectroTech Team
	This file is part of QElectroTech.

	QElectroTech is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	QElectroTech is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with QElectroTech. If not, see <http://www.gnu.org/licenses/>.
*/
#include "splanimportdialog.h"

#include "../../qetapp.h"

#include <QHash>
#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace {
	using Kind = SplanImportDialog::Kind;

	/// the settings of each import apart: "splanimport/dir", "wscadimport/dir",
	/// "eprimport/dir" ...
	QString key(Kind kind, const char *name)
	{
		const QString group = kind == Kind::Wscad ? QStringLiteral("wscadimport")
				    : kind == Kind::Epr   ? QStringLiteral("eprimport")
							  : QStringLiteral("splanimport");
		return QStringLiteral("%1/%2").arg(group, QLatin1String(name));
	}

	QString scriptName(Kind kind)
	{
			// the fork's programs until upstream's carry every function
			// of them (dev_doc/addons/phase0-importers.md); the dialog
			// reads the output of both
		return kind == Kind::Wscad ? QStringLiteral("wscad_nach_qet.py")
		     : kind == Kind::Epr   ? QStringLiteral("epr_nach_qet.py")
					   : QStringLiteral("splan_nach_qet.py");
	}

	/// the folder of the program, beside an installed QElectroTech and in tools/
	QString scriptFolder(Kind kind)
	{
		return kind == Kind::Wscad ? QStringLiteral("wscad_import/")
		     : kind == Kind::Epr   ? QStringLiteral("epr_import/")
					   : QStringLiteral("splan_import/");
	}

	/// the environment variable that names the program
	const char *scriptVariable(Kind kind)
	{
		return kind == Kind::Wscad ? "QET_WSCAD_IMPORT"
		     : kind == Kind::Epr   ? "QET_EPR_IMPORT"
					   : "QET_SPLAN_IMPORT";
	}

	/// an Elektroplanung project file (.epr, or its backup .bak)
	bool isEprFile(const QString &path)
	{
		return path.endsWith(QStringLiteral(".epr"), Qt::CaseInsensitive)
			|| path.endsWith(QStringLiteral(".bak"), Qt::CaseInsensitive);
	}

	/// what the program needs besides the arguments: this QElectroTech
	/// for its own runs, the collections the user set, UTF-8 output
	QProcessEnvironment importEnvironment()
	{
		QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
		env.insert(QStringLiteral("QET_EXE"),
			   QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
		env.insert(QStringLiteral("QET_BINARY"),
			   QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
		const QString company = QETApp::companyElementsDir();
		if (!company.isEmpty())
			env.insert(QStringLiteral("QET_COMPANY_ELEMENTS_DIR"), QDir::toNativeSeparators(company));
		const QString common = QETApp::commonElementsDir();
		if (!common.isEmpty())
			env.insert(QStringLiteral("QET_COMMON_ELEMENTS_DIR"), QDir::toNativeSeparators(common));
		env.insert(QStringLiteral("PYTHONIOENCODING"), QStringLiteral("utf-8"));
		env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
		env.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
		return env;
	}

	QLineEdit *pathRow(QWidget *parent, QFormLayout *form, const QString &label,
			   QPushButton **button)
	{
		auto *row = new QHBoxLayout;
		auto *edit = new QLineEdit(parent);
		*button = new QPushButton(QCoreApplication::translate("SplanImportDialog", "Change…"), parent);
		row->addWidget(edit, 1);
		row->addWidget(*button);
		form->addRow(label, row);
		return edit;
	}
}

SplanImportDialog::SplanImportDialog(QWidget *parent, Kind kind) :
	QDialog(parent),
	m_kind(kind)
{
	const bool wscad = m_kind == Kind::Wscad;
	const bool epr = m_kind == Kind::Epr;
	setWindowTitle(wscad ? tr("Import a WSCAD project")
		     : epr   ? tr("Import an Elektroplanung project")
			     : tr("Import an sPlan schematic"));
	setAcceptDrops(true);
	resize(760, 560);

	auto *intro = new QLabel(wscad
		? tr("Reads a WSCAD project (the project folder with Database/WSCAD6.db and the .wsELD "
		     "schematic pages, WSCAD ELECTRIX / SUITE 6 and later) and turns it into an editable "
		     "QElectroTech project: every schematic page a folio with its frame and title block, "
		     "every symbol a part with its terminals, the wires of the WSCAD connection list, "
		     "linked cross references and coil/contact links. Device and wire lists (CSV) are "
		     "written next to the project.")
		: epr
		? tr("Reads a project of the freeware Elektroplanung (.epr) and turns it into an editable "
		     "QElectroTech project: every schematic sheet a folio, every symbol a part with its "
		     "drawing, tag and terminals, the wires on their drawn paths, terminals in their "
		     "terminal strips, busbars, linked cross references and coil/contact links. Device "
		     "and wire lists (CSV) and the open questions of the import are written next to the "
		     "project.")
		: tr("Reads an sPlan 8 schematic (.spl8) and draws it anew as a QElectroTech "
		     "project: the same devices and connections on the grid, with cross references "
		     "between coils and contacts. What the schematic leaves open is listed in "
		     "Offene_Fragen.txt next to the project."), this);
	intro->setWordWrap(true);

	auto *form = new QFormLayout;
	QPushButton *source_button = nullptr, *target_button = nullptr,
		*script_button = nullptr, *python_button = nullptr;
	m_source = pathRow(this, form, wscad ? tr("WSCAD project folder:")
				     : epr   ? tr("Elektroplanung project (.epr):")
					     : tr("sPlan schematic (.spl8):"),
			   &source_button);
	m_target = pathRow(this, form, tr("Save as:"), &target_button);

	QSettings settings;
	m_pdf = new QCheckBox(wscad || epr ? tr("Also write a PDF")
					   : tr("Also write a PDF and a comparison with the original"), this);
	m_pdf->setChecked(settings.value(key(m_kind, "pdf"), false).toBool());
	form->addRow(QString(), m_pdf);
		// the elements the import makes live in the project; in the company
		// collection only when asked for
	m_collection = new QCheckBox(wscad ? tr("Keep the elements made from the WSCAD symbols in the company collection")
				   : epr   ? tr("Keep the elements made from the Elektroplanung symbols in the company collection")
					   : tr("Keep the elements made by the import in the company collection"), this);
	m_collection->setChecked(settings.value(key(m_kind, "keep_elements"), false).toBool());
	form->addRow(QString(), m_collection);
	auto *collection_note = new QLabel(tr("Elements built from third-party symbols must not be "
					      "published or redistributed unless their source allows it."), this);
	collection_note->setWordWrap(true);
	form->addRow(QString(), collection_note);

	m_script = pathRow(this, form, tr("Import program:"), &script_button);
	m_script->setText(QDir::toNativeSeparators(findScript(QCoreApplication::applicationDirPath(), m_kind)));
	m_python = pathRow(this, form, tr("Python:"), &python_button);
	m_python->setText(settings.value(key(m_kind, "python")).toString());
	m_python->setPlaceholderText(tr("found when the import starts"));

	m_status = new QLabel(this);
	m_status->setWordWrap(true);
	m_progress = new QProgressBar(this);
	m_progress->setRange(0, 100);
	m_progress->setValue(0);
	m_progress->setTextVisible(true);
	m_progress->setFormat(QStringLiteral("%p %"));
	m_progress->setAlignment(Qt::AlignCenter);
	m_progress->setMinimumHeight(22);
	m_progress->setStyleSheet(QStringLiteral(
		"QProgressBar { border: 1px solid #8c8c8c; border-radius: 4px;"
		" background: #e8e8e8; color: #000000; text-align: center; }"
		"QProgressBar::chunk { background-color: #2ea043; border-radius: 3px; }"));
	m_progress->setVisible(false);
	m_log = new QPlainTextEdit(this);
	m_log->setReadOnly(true);
	m_log->setLineWrapMode(QPlainTextEdit::WidgetWidth);
	m_log->setPlaceholderText(tr("The output of the import appears here."));

	auto *buttons = new QDialogButtonBox(this);
	m_start = buttons->addButton(tr("Import"), QDialogButtonBox::AcceptRole);
	m_close = buttons->addButton(QDialogButtonBox::Close);
	m_start->setDefault(true);

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(intro);
	layout->addLayout(form);
	layout->addWidget(m_status);
	layout->addWidget(m_progress);
	layout->addWidget(m_log, 1);
	layout->addWidget(buttons);

	connect(source_button, &QPushButton::clicked, this, &SplanImportDialog::chooseSource);
	connect(target_button, &QPushButton::clicked, this, &SplanImportDialog::chooseTarget);
	connect(script_button, &QPushButton::clicked, this, &SplanImportDialog::chooseScript);
	connect(python_button, &QPushButton::clicked, this, &SplanImportDialog::choosePython);
	connect(m_source, &QLineEdit::textChanged, this, [this]() {
		if (!m_target_edited)
			m_target->setText(QDir::toNativeSeparators(defaultTarget(m_source->text().trimmed(), m_kind)));
		updateButtons();
	});
	connect(m_target, &QLineEdit::textEdited, this, [this]() { m_target_edited = true; });
	connect(m_target, &QLineEdit::textChanged, this, &SplanImportDialog::updateButtons);
	connect(m_script, &QLineEdit::textChanged, this, &SplanImportDialog::updateButtons);
	// "Import" must not close the dialog
	connect(m_start, &QPushButton::clicked, this, &SplanImportDialog::start);
	connect(m_close, &QPushButton::clicked, this, &SplanImportDialog::reject);
	updateButtons();
}

SplanImportDialog::~SplanImportDialog()
{
	if (m_process && m_process->state() != QProcess::NotRunning) {
		m_process->disconnect(this);
		m_process->kill();
		m_process->waitForFinished(3000);
	}
}

/**
	The program in this order: the environment variable QET_SPLAN_IMPORT
	(QET_WSCAD_IMPORT, QET_EPR_IMPORT), the path chosen earlier, next to an
	installed QElectroTech (splan_import/, wscad_import/, epr_import/), and
	in the source tree a build/deploy folder lies in (tools/splan_import/,
	tools/wscad_import/, tools/epr_import/).
*/
QString SplanImportDialog::findScript(const QString &application_dir, Kind kind)
{
	QStringList candidates;
	const QString env = qEnvironmentVariable(scriptVariable(kind)).trimmed();
	if (!env.isEmpty()) candidates << env;
	const QString chosen = QSettings().value(key(kind, "script")).toString();
	if (!chosen.isEmpty()) candidates << chosen;
	const QDir app(application_dir);
	const QString tail = scriptFolder(kind) + scriptName(kind);
	candidates << app.filePath(tail)
		   << app.filePath(QStringLiteral("../") + tail)
		   << app.filePath(QStringLiteral("../share/qelectrotech/") + tail)
		   << app.filePath(QStringLiteral("../../tools/") + tail)
		   << app.filePath(QStringLiteral("../tools/") + tail);
	for (const QString &c : candidates) {
		const QFileInfo fi(c);
		if (fi.isFile()) return QDir::cleanPath(fi.absoluteFilePath());
	}
	return QString();
}

QString SplanImportDialog::defaultTarget(const QString &source, Kind kind)
{
	if (source.isEmpty()) return QString();
	static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9ÄÖÜäöüß_.+-]+"));
	if (kind == Kind::Wscad) {
		const QString folder = wscadProjectFolder(source);
		if (folder.isEmpty()) return QString();
		QString name = QDir(folder).dirName();
		name.replace(unsafe, QStringLiteral("_"));
		return QDir(folder).filePath(QStringLiteral("QET/") + name + QStringLiteral("_WSCAD_Import.qet"));
	}
	const QFileInfo fi(source);
	QString name = fi.completeBaseName();
	name.replace(unsafe, QStringLiteral("_"));
	return QDir(fi.absolutePath()).filePath(QStringLiteral("QET/") + name + QStringLiteral(".qet"));
}

/**
	A WSCAD project is a folder with Database/WSCAD6.db; @p path may be the
	folder, a page file in it (.wsELD …) or the database itself.
*/
QString SplanImportDialog::wscadProjectFolder(const QString &path)
{
	if (path.isEmpty()) return QString();
	const QFileInfo fi(path);
	QDir dir = fi.isDir() ? QDir(fi.absoluteFilePath()) : fi.absoluteDir();
	if (dir.dirName().compare(QStringLiteral("Database"), Qt::CaseInsensitive) == 0
	    && !QFileInfo(dir.filePath(QStringLiteral("Database/WSCAD6.db"))).isFile())
		dir.cdUp();
	if (!QFileInfo(dir.filePath(QStringLiteral("Database/WSCAD6.db"))).isFile()) return QString();
	return QDir::cleanPath(dir.absolutePath());
}

QStringList SplanImportDialog::arguments(const QString &script, const QString &source,
					 const QString &target, bool pdf, Kind kind, bool collection)
{
	const QString from = kind == Kind::Wscad ? wscadProjectFolder(source) : source;
	QStringList args{QStringLiteral("-u"), QDir::toNativeSeparators(script),
			 QDir::toNativeSeparators(from.isEmpty() ? source : from), QDir::toNativeSeparators(target)};
	if (pdf && (kind == Kind::Wscad || kind == Kind::Epr)) {
		args << QStringLiteral("--pdf");
	} else if (pdf) {
		args << QStringLiteral("--pdf");
		// a PDF printed from sPlan next to the schematic as <name>.pdf: compare with it
		const QFileInfo fi(source);
		const QString original = QDir(fi.absolutePath()).filePath(fi.completeBaseName() + QStringLiteral(".pdf"));
		if (QFileInfo(original).isFile())
			args << QStringLiteral("--vergleich") << QDir::toNativeSeparators(original);
	}
	if (collection) args << QStringLiteral("--collection");
	return args;
}

QString SplanImportDialog::resultFromOutput(const QString &output)
{
		// "done:" of upstream's programs, "fertig:" of the fork's own
	static const QRegularExpression done(QStringLiteral("^(?:done|fertig): (.+?)\\s*$"),
					     QRegularExpression::MultilineOption);
	QString result;
	auto it = done.globalMatch(output);
	while (it.hasNext()) result = it.next().captured(1);
	return result;
}

QString SplanImportDialog::progressText(const QString &line, int *percent, Kind kind)
{
	static const QRegularExpression progress(QStringLiteral("^(?:PROGRESS|FORTSCHRITT) (\\d+) (\\w+)\\s*$"));
	const auto m = progress.match(line);
	if (!m.hasMatch()) return QString();
	if (percent) *percent = qBound(0, m.captured(1).toInt(), 100);
		// upstream's step names to the fork's ones
	static const QHash<QString, QString> english{
		{QStringLiteral("read"), QStringLiteral("lesen")}, {QStringLiteral("pages"), QStringLiteral("seiten")},
		{QStringLiteral("references"), QStringLiteral("verweise")},
		{QStringLiteral("connections"), QStringLiteral("verbindungen")},
		{QStringLiteral("lists"), QStringLiteral("listen")}, {QStringLiteral("sheet"), QStringLiteral("blatt")},
		{QStringLiteral("write"), QStringLiteral("schreiben")}, {QStringLiteral("check"), QStringLiteral("pruefen")},
		{QStringLiteral("done"), QStringLiteral("fertig")}};
	const QString step = english.value(m.captured(2), m.captured(2));
	if (step == QLatin1String("lesen"))
		return kind == Kind::Wscad ? tr("Reading the WSCAD project")
		     : kind == Kind::Epr   ? tr("Reading the Elektroplanung project")
					   : tr("Reading the sPlan schematic");
	if (step == QLatin1String("seiten"))       return tr("Reading the schematic pages and their symbols");
	if (step == QLatin1String("verweise"))     return tr("Pairing the cross reference arrows");
	if (step == QLatin1String("verbindungen"))
		return kind == Kind::Epr ? tr("Drawing the wires on their paths")
					 : tr("Drawing the wires of the connection list");
	if (step == QLatin1String("listen"))       return tr("Writing the device and wire lists");
	if (step == QLatin1String("blatt") && kind == Kind::Epr)
		return tr("Converting the sheets, symbols, terminals and cross references");
	if (step == QLatin1String("blatt"))     return tr("Recognising devices and connections, laying out the sheets");
	if (step == QLatin1String("schreiben")) return tr("Writing the QElectroTech project");
	if (step == QLatin1String("pruefen"))   return tr("Checking and tidying the layout");
	if (step == QLatin1String("pdf"))       return tr("Writing the PDF");
	if (step == QLatin1String("fertig"))    return tr("Done");
	return step;
}

bool SplanImportDialog::chooseSource()
{
	QString dir = QSettings().value(key(m_kind, "dir")).toString();
	if (!m_source->text().trimmed().isEmpty())
		dir = QFileInfo(m_source->text().trimmed()).absolutePath();
	if (m_kind == Kind::Wscad) {
		const QString folder = QFileDialog::getExistingDirectory(this,
			tr("Choose the WSCAD project folder (with Database/WSCAD6.db)"), dir);
		if (folder.isEmpty()) return false;
		setSource(folder);
		return true;
	}
	const QString path = m_kind == Kind::Epr
		? QFileDialog::getOpenFileName(this, tr("Import an Elektroplanung project"), dir,
			tr("Elektroplanung projects (*.epr *.bak);;All files (*)"))
		: QFileDialog::getOpenFileName(this, tr("Import an sPlan schematic"), dir,
			tr("sPlan 8 schematics (*.spl8);;All files (*)"));
	if (path.isEmpty()) return false;
	setSource(path);
	return true;
}

void SplanImportDialog::setSource(const QString &path)
{
	QSettings().setValue(key(m_kind, "dir"), QFileInfo(path).absolutePath());
	m_source->setText(QDir::toNativeSeparators(path));
}

void SplanImportDialog::chooseTarget()
{
	QString start = m_target->text().trimmed();
	if (start.isEmpty()) start = defaultTarget(m_source->text().trimmed(), m_kind);
	const QString path = QFileDialog::getSaveFileName(this, tr("Save the imported project as"), start,
		tr("QElectroTech projects (*.qet)"));
	if (path.isEmpty()) return;
	m_target_edited = true;
	m_target->setText(QDir::toNativeSeparators(path.endsWith(QStringLiteral(".qet"), Qt::CaseInsensitive)
						   ? path : path + QStringLiteral(".qet")));
}

void SplanImportDialog::chooseScript()
{
	const QString path = QFileDialog::getOpenFileName(this, tr("Where is the import program?"),
		m_script->text().trimmed(), tr("Import program (%1)").arg(scriptName(m_kind)));
	if (path.isEmpty()) return;
	QSettings().setValue(key(m_kind, "script"), path);
	m_script->setText(QDir::toNativeSeparators(path));
}

void SplanImportDialog::choosePython()
{
#ifdef Q_OS_WIN
	const QString filter = tr("Programs (*.exe)");
#else
	const QString filter;
#endif
	const QString path = QFileDialog::getOpenFileName(this, tr("Which Python should run the import?"),
		m_python->text().trimmed(), filter);
	if (path.isEmpty()) return;
	m_python->setText(QDir::toNativeSeparators(path));
}

void SplanImportDialog::updateButtons()
{
	const bool running = m_process && m_process->state() != QProcess::NotRunning;
	const QString source = m_source->text().trimmed();
	QString missing;
	if (source.isEmpty())
		missing = m_kind == Kind::Wscad ? tr("Choose the WSCAD project folder.")
			: m_kind == Kind::Epr   ? tr("Choose the Elektroplanung project (.epr).")
						: tr("Choose the sPlan schematic (.spl8).");
	else if (m_kind == Kind::Wscad && wscadProjectFolder(source).isEmpty())
		missing = tr("%1 is not a WSCAD project folder (Database/WSCAD6.db is missing).").arg(source);
	else if (m_kind == Kind::Splan && !QFileInfo(source).isFile())
		missing = tr("The sPlan schematic %1 does not exist.").arg(source);
	else if (m_kind == Kind::Epr && !QFileInfo(source).isFile())
		missing = tr("The Elektroplanung project %1 does not exist.").arg(source);
	else if (m_target->text().trimmed().isEmpty())
		missing = tr("Choose where the QElectroTech project is to be saved.");
	else if (!QFileInfo(m_script->text().trimmed()).isFile())
		missing = tr("The import program (%1) was not found. Choose it with \"Change…\".")
			.arg(scriptName(m_kind));
	// a hint about a missing input goes once the input is there
	if (!running) m_status->setText(missing);
	m_start->setEnabled(!running && missing.isEmpty());
	m_close->setText(running ? tr("Cancel") : tr("Close"));
	const QList<QWidget *> inputs{m_source, m_target, m_script, m_python, m_pdf, m_collection};
	for (QWidget *w : inputs) w->setEnabled(!running);
}

/**
	Whether @p python imports the program with everything it needs (sPlan:
	Pillow for the pictures, pymupdf for the comparison PDF; WSCAD:
	cryptography for the pages, pymupdf for the pictures, fontTools for the
	text widths; Elektroplanung: only the program, fontTools is used when it
	is there).
*/
bool SplanImportDialog::pythonRuns(const QString &python, const QString &script, QString *error)
{
	const QString dir = QFileInfo(script).absolutePath();
	const QString modules = m_kind == Kind::Wscad ? QStringLiteral("wscad_nach_qet, cryptography, pymupdf, fontTools")
			      : m_kind == Kind::Epr   ? QStringLiteral("epr_nach_qet")
						       : QStringLiteral("splan_nach_qet, PIL, pymupdf");
	const QString code = QStringLiteral("import sys; sys.path[:0] = [sys.argv[1]]; import %1").arg(modules);
	QProcess p;
	p.setProcessEnvironment(importEnvironment());
	p.setWorkingDirectory(dir);
	p.setProcessChannelMode(QProcess::MergedChannels);
		// the folder as an argument, not inside the code: any character
		// (a ' in the path) stays as it is
	p.start(python, {QStringLiteral("-c"), code, QDir::toNativeSeparators(dir)});
	if (!p.waitForStarted(10000)) {
		if (error) *error = tr("%1 does not start.").arg(python);
		return false;
	}
	if (!p.waitForFinished(60000)) {
		p.kill();
		p.waitForFinished(3000);
		if (error) *error = tr("%1 did not answer.").arg(python);
		return false;
	}
	if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) return true;
	if (error) {
		const QStringList lines = QString::fromUtf8(p.readAll()).trimmed().split(QLatin1Char('\n'));
		*error = QStringLiteral("%1: %2").arg(python, lines.isEmpty() ? QString() : lines.last().trimmed());
	}
	return false;
}

/**
	The Python in the field when it runs the program; otherwise the first
	that does among the ones the "py" launcher knows and the one on PATH.
*/
QString SplanImportDialog::usablePython(const QString &script)
{
	QStringList candidates;
	const QString chosen = m_python->text().trimmed();
	if (!chosen.isEmpty()) candidates << chosen;
#ifdef Q_OS_WIN
	const QString py = QStandardPaths::findExecutable(QStringLiteral("py"));
	if (!py.isEmpty()) {
		QProcess p;
		p.start(py, {QStringLiteral("-0p")});
		if (p.waitForFinished(10000)) {
			static const QRegularExpression path(QStringLiteral("([A-Za-z]:\\\\.*python\\.exe)\\s*$"),
							     QRegularExpression::CaseInsensitiveOption);
			const QStringList lines = QString::fromLocal8Bit(p.readAllStandardOutput()).split(QLatin1Char('\n'));
			for (const QString &line : lines) {
				const auto m = path.match(line.trimmed());
				if (m.hasMatch()) candidates << m.captured(1);
			}
		}
	}
	const QStringList names{QStringLiteral("python"), QStringLiteral("python3")};
#else
	const QStringList names{QStringLiteral("python3"), QStringLiteral("python")};
#endif
	for (const QString &name : names) {
		const QString found = QStandardPaths::findExecutable(name);
		if (!found.isEmpty() && !found.contains(QStringLiteral("WindowsApps"), Qt::CaseInsensitive))
			candidates << found;
	}
	candidates.removeDuplicates();

	QStringList reasons;
	for (const QString &c : candidates) {
		m_status->setText(tr("Checking %1 …").arg(QDir::toNativeSeparators(c)));
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		QString why;
		if (pythonRuns(c, script, &why)) return c;
		reasons << why;
	}
	m_log->appendPlainText(tr("No Python runs the import program:") + QLatin1Char('\n')
			       + reasons.join(QLatin1Char('\n')) + QLatin1Char('\n')
			       + (m_kind == Kind::Wscad
				  ? tr("Install what is missing, e.g. \"py -m pip install cryptography pymupdf fonttools\", "
				       "or choose another Python.")
				  : m_kind == Kind::Epr
				  ? tr("The import needs Python 3.8 or later (fontTools, if installed, sets the texts "
				       "more exactly: \"py -m pip install fonttools\"); or choose another Python.")
				  : tr("Install what is missing, e.g. \"py -m pip install pillow pymupdf\", "
				       "or choose another Python.")));
	return QString();
}

void SplanImportDialog::start()
{
	const QString source = m_source->text().trimmed();
	const QString target = QDir::cleanPath(QDir::fromNativeSeparators(m_target->text().trimmed()));
	const QString script = m_script->text().trimmed();

	if (QETApp::diagramEditorForFile(target)) {
		QMessageBox::warning(this, windowTitle(),
			tr("%1 is open in QElectroTech. Close it first or choose another file.")
				.arg(QDir::toNativeSeparators(target)));
		return;
	}
	if (QFileInfo::exists(target)
	    && QMessageBox::question(this, windowTitle(),
		       tr("%1 already exists. Replace it?").arg(QDir::toNativeSeparators(target)))
		       != QMessageBox::Yes)
		return;
	if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
		QMessageBox::warning(this, windowTitle(),
			tr("The folder %1 cannot be created.")
				.arg(QDir::toNativeSeparators(QFileInfo(target).absolutePath())));
		return;
	}

	m_log->clear();
	m_output.clear();
	m_pending.clear();
	m_result.clear();
	m_progress->setValue(0);
	m_progress->setVisible(true);
	m_start->setEnabled(false);
	QApplication::setOverrideCursor(Qt::BusyCursor);
	const QString python = usablePython(script);
	QApplication::restoreOverrideCursor();
	if (python.isEmpty()) {
		updateButtons();
		m_status->setText(tr("No usable Python found."));
		return;
	}
	m_python->setText(QDir::toNativeSeparators(python));

	QSettings settings;
	settings.setValue(key(m_kind, "python"), python);
	settings.setValue(key(m_kind, "pdf"), m_pdf->isChecked());
	settings.setValue(key(m_kind, "keep_elements"), m_collection->isChecked());

	m_process = new QProcess(this);
	m_process->setProcessEnvironment(importEnvironment());
	m_process->setWorkingDirectory(QFileInfo(script).absolutePath());
	m_process->setProcessChannelMode(QProcess::MergedChannels);
	connect(m_process, &QProcess::readyRead, this, &SplanImportDialog::readOutput);
	connect(m_process, &QProcess::finished, this, &SplanImportDialog::processFinished);
	connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
		if (e != QProcess::FailedToStart || !m_process) return;
		m_log->appendPlainText(tr("The import does not start: %1").arg(m_process->errorString()));
		m_process->deleteLater();
		m_process = nullptr;
		updateButtons();
		m_status->setText(tr("The import did not start."));
	});
	const QStringList args = arguments(script, source, target, m_pdf->isChecked(), m_kind,
					   m_collection->isChecked());
	m_log->appendPlainText(QStringLiteral("> %1 %2").arg(QDir::toNativeSeparators(python), args.join(QLatin1Char(' '))));
	m_process->start(python, args);
	updateButtons();
	m_status->setText(tr("Importing %1 … this can take a few minutes.").arg(QFileInfo(source).fileName()));
}

void SplanImportDialog::readOutput()
{
	if (!m_process) return;
	m_pending += QString::fromUtf8(m_process->readAll());
	const int end = m_pending.lastIndexOf(QLatin1Char('\n'));
	if (end < 0) return;
	const QStringList lines = m_pending.left(end).split(QLatin1Char('\n'));
	m_pending.remove(0, end + 1);
	for (QString line : lines) {
		line.remove(QLatin1Char('\r'));
		int percent = 0;
		const QString step = progressText(line, &percent, m_kind);
		if (!step.isEmpty()) {
			m_progress->setValue(percent);
			m_status->setText(step);
			continue;
		}
		m_output += line + QLatin1Char('\n');
		m_log->appendPlainText(line);
	}
}

void SplanImportDialog::processFinished(int exit_code, QProcess::ExitStatus status)
{
	readOutput();
	if (!m_pending.isEmpty()) {
		const QString rest = m_pending;
		m_pending.clear();
		for (const QString &line : rest.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
			int percent = 0;
			if (progressText(line.trimmed(), &percent, m_kind).isEmpty()) {
				m_output += line + QLatin1Char('\n');
				m_log->appendPlainText(line);
			} else {
				m_progress->setValue(percent);
			}
		}
	}
	m_process->deleteLater();
	m_process = nullptr;
	const QString result = resultFromOutput(m_output);
	updateButtons();
	if (status == QProcess::NormalExit && exit_code == 0 && QFileInfo(result).isFile()) {
		m_progress->setValue(100);
		m_result = QDir::cleanPath(QDir::fromNativeSeparators(result));
		m_status->setText(tr("Done: %1").arg(QDir::toNativeSeparators(m_result)));
		accept();
		return;
	}
	m_status->setText(status == QProcess::CrashExit
			  ? tr("The import was stopped.")
			  : tr("The import failed (exit code %1). The reason is in the output below.").arg(exit_code));
}

void SplanImportDialog::reject()
{
	if (m_process && m_process->state() != QProcess::NotRunning) {
		if (QMessageBox::question(this, windowTitle(), tr("Stop the running import?"))
		    != QMessageBox::Yes)
			return;
		m_process->kill();
		return;
	}
	QDialog::reject();
}

void SplanImportDialog::dragEnterEvent(QDragEnterEvent *event)
{
	const auto urls = event->mimeData()->urls();
	if (m_process || urls.size() != 1 || !urls.first().isLocalFile()) return;
	const QString path = urls.first().toLocalFile();
	if (m_kind == Kind::Wscad ? !wscadProjectFolder(path).isEmpty()
	    : m_kind == Kind::Epr ? isEprFile(path)
				  : path.endsWith(QStringLiteral(".spl8"), Qt::CaseInsensitive))
		event->acceptProposedAction();
}

void SplanImportDialog::dropEvent(QDropEvent *event)
{
	const QString path = event->mimeData()->urls().first().toLocalFile();
	setSource(m_kind == Kind::Wscad ? wscadProjectFolder(path) : path);
	event->acceptProposedAction();
}
