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
// SPDX-License-Identifier: GPL-2.0-or-later
#include "plancheck.h"
#include "../projectcheck/checksettings.h"
#include "logiccheck.h"
#include "../undocommand/pairrepresentation.h"

#include "../TerminalStrip/realterminal.h"
#include "../cable/cable.h"
#include "../dataBase/projectdatabase.h"
#include "../devicetype/devicetypecheck.h"
#include "../diagram.h"
#include "../diagramcontent.h"
#include "../duplicatelabels.h"
#include "../fluid/fluiddata.h"
#include "../fluid/fluidtypes.h"
#include "../panel/panelclimate.h"
#include "../panel/panellayout.h"
#include "../panel/panelassistant.h"
#include "../panel/panelcheck.h"
#include "../panel/panelwiring.h"
#include "../qet.h"
#include "../qetgraphicsitem/conductor.h"
#include "../qetgraphicsitem/element.h"
#include "../qetgraphicsitem/qetshapeitem.h"
#include "../qetgraphicsitem/terminal.h"
#include "../qetgraphicsitem/terminalelement.h"
#include "../qetproject.h"
#include "../utils/qetsettings.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QSet>

#include <algorithm>
#include <climits>
#include <cmath>
#include <functional>

namespace {

using PlanCheck::Finding;
using Severity = ProjectCheck::Severity;

	/// the rules in the order of the report, EPLAN's numbers and the
	/// category of the panel they are listed in
using Kind = ProjectCheck::Kind;
struct RuleDef { const char *key; const char *eplan; Kind kind; };
const RuleDef kRules[] = {
	{"contact_without_master",  "007005", Kind::Links},
	{"report_without_partner",  "011002", Kind::Links},
	{"solenoid_without_coil",   "",       Kind::Links},
	{"coil_without_contact",    "007009", Kind::Links},
	{"pair_representation",     "",       Kind::Links},
	{"plc_channel_address",     "004023", Kind::PlcChannels},
	{"cable_without_target",    "003005", Kind::Cables},
	{"terminal_without_strip",  "001010", Kind::TerminalStrips},
	{"unlabelled_device",       "017001", Kind::LabelsAndParts},
	{"device_without_part",     "007017", Kind::LabelsAndParts},
	{"open_terminal",           "005026", Kind::OpenTerminals},
	{"open_port",               "005026", Kind::OpenTerminals},
	{"wire_protection",         "",       Kind::WireProtection},
	{"voltage_drop",            "",       Kind::WireProtection},
	{"network_address",         "004037", Kind::Network},
	{"profinet_name",           "",       Kind::Network},
	{"cabinet_layout",          "",       Kind::CabinetLayout},
	{"cable_capacity",          "",       Kind::WireProtection},
	{"interlock_missing",       "",       Kind::ControlCircuit},
	{"interlock_one_way",       "",       Kind::ControlCircuit},
	{"interlock_buttons_only",  "",       Kind::ControlCircuit},
	{"self_hold_no_off",        "",       Kind::ControlCircuit},
	{"circuit_unstable",        "",       Kind::ControlCircuit},
	{"control_data_missing",    "",       Kind::ControlCircuit},
	{"short_circuit",           "",       Kind::FaultProtection},
	{"loop_impedance",          "",       Kind::FaultProtection},
	{"rcd_in_series",           "",       Kind::FaultProtection},
	{"socket_without_rcd",      "",       Kind::FaultProtection},
	{"feed_data_missing",       "",       Kind::FaultProtection},
};

int checkOrder(const QString &key)
{
	int i = 0;
	for (const RuleDef &c : kRules) {
		if (key == QLatin1String(c.key)) return i;
		++i;
	}
	return i;
}

QString eplanOf(const QString &key)
{
	for (const RuleDef &c : kRules)
		if (key == QLatin1String(c.key)) return QString::fromLatin1(c.eplan);
	return QString();
}

class Collector
{
	public:
		explicit Collector(QETProject *project) : m_project(project) {}

			/// @p eplan: a null string takes the number of the check,
			/// an empty one says EPLAN has none for this case
		void add(Severity severity, const QString &check, Diagram *folio,
				 const QString &label, const QString &text,
				 const QList<QUuid> &items = {},
				 const QString &eplan = QString())
		{
			Finding f;
			f.severity = severity;
			f.rule = check;
			f.eplan = eplan.isNull() ? eplanOf(check) : eplan;
			f.folio = folio;
			f.label = label;
			f.text = text;
			f.items = items;
			m_findings << f;
		}
			/// the last finding says what was not checked for want of data
		void markIncomplete() { if (!m_findings.isEmpty()) m_findings.last().incomplete = true; }
		QVector<Finding> m_findings;
	private:
		QETProject *m_project;
};

QString labelOf(Element *element)
{
	return DuplicateLabels::displayedLabel(element).trimmed();
}

	/// a part of a cabinet layout, not a symbol of the schematic
bool isPanelDevice(Element *element)
{
	return !element->elementInformations()
			.value(QStringLiteral("panel_of")).toString().isEmpty();
}

bool isReport(const ElementData &data)
{
	return data.m_type == ElementData::NextReport
		|| data.m_type == ElementData::PreviousReport;
}

bool hasNoPart(Element *element)
{
	const DiagramContext info = element->elementInformations();
	return info.value(QStringLiteral("manufacturer_reference")).toString().trimmed().isEmpty()
		&& !QET::infoFlagIsTrue(info.value(QStringLiteral("exclude_from_bom")).toString());
}

QString nameOf(Terminal *terminal, int index)
{
	const QString n = terminal->name().trimmed();
	return n.isEmpty() ? QStringLiteral("#%1").arg(index + 1) : n;
}

int plcRow(Element *card, Element *channel)
{
	const int row = card->groupIndexForElement(channel);
	return row >= 0 ? row : channel->groupIndexForElement(card);
}

using LooseTerminals = QHash<QString, QList<QPair<Diagram *, Element *>>>;

/**
	The checks of one symbol of the schematic: open terminals and ports,
	links (contacts, reports, PLC channels), label and part.
*/
void checkElement(Collector &c, Diagram *d, Element *e, LooseTerminals &loose_terminals)
{
	const ElementData data = e->elementData();
	if (data.m_type == ElementData::Thumbnail
		|| data.m_type == ElementData::ConductorDefinition)
		return;
	const QString label = labelOf(e);
	const QString shown = label.isEmpty() ? e->name() : label;
	const QList<QUuid> self{e->uuid()};
	const QList<Element *> linked = e->linkedElements();

		//Folio reports: a partner, and something on them
	if (isReport(data)) {
		if (linked.isEmpty())
			c.add(Severity::Error, QStringLiteral("report_without_partner"), d, shown,
				  ProjectCheck::tr("Folio report without its partner: it leads nowhere"), self);
		bool wired = false;
		for (Terminal *t : e->terminals())
			if (!t->conductors().isEmpty()) wired = true;
		if (!wired && !e->terminals().isEmpty())
			c.add(Severity::Warning, QStringLiteral("report_without_partner"), d, shown,
				  ProjectCheck::tr("Folio report connected to nothing"), self, QStringLiteral("011003"));
		return;
	}

		//Open terminals and fluid ports, one finding per symbol
	QStringList open, ports;
	const QList<Terminal *> terminals = e->terminals();
	for (int i = 0; i < terminals.count(); ++i) {
		Terminal *t = terminals.at(i);
		switch (t->medium()) {
			case Fluid::Medium::Electric:
				if (t->conductors().isEmpty()) open << nameOf(t, i);
				break;
			case Fluid::Medium::Pneumatic:
			case Fluid::Medium::Hydraulic:
				if (Fluid::isOpenPort(t->medium(), t->portEnd(), t->conductorsCount()))
					ports << nameOf(t, i);
				break;
			default:
				break;
		}
	}
	const bool is_terminal = data.m_type == ElementData::Terminal;
		//a symbol with no wire at all is the panel's own check ("Symbols
		//with no wire"); a strip terminal only when that check leaves
		//strip terminals out
	bool any_wired = false;
	for (Terminal *t : terminals)
		if (t->conductorsCount()) any_wired = true;
	if (!any_wired && !(is_terminal && QetSettings::unwiredSymbolsSkipStripTerminals())) {
		open.clear();
		ports.clear();
	}
	if (!open.isEmpty()) {
		if (is_terminal)
			c.add(Severity::Warning, QStringLiteral("open_terminal"), d, shown,
				  ProjectCheck::tr("Terminal not connected on both sides: %1 open").arg(open.join(QStringLiteral(", "))),
				  self, QStringLiteral("005053"));
		else
			c.add(Severity::Info, QStringLiteral("open_terminal"), d, shown,
				  ProjectCheck::tr("%n unconnected terminal(s): %1", nullptr, int(open.count()))
					  .arg(open.join(QStringLiteral(", "))), self);
	}
	if (!ports.isEmpty())
		c.add(Severity::Warning, QStringLiteral("open_port"), d, shown,
			  ProjectCheck::tr("%n open fluid port(s) without line, silencer or plug: %1", nullptr, int(ports.count()))
				  .arg(ports.join(QStringLiteral(", "))), self);

		//Fluid power: solenoids and their coils (as "Check fluid power...")
	const int sides = data.m_fluid.solenoidSides();
	if (sides > linked.size())
		c.add(Severity::Warning, QStringLiteral("solenoid_without_coil"), d, shown,
			  ProjectCheck::tr("%n solenoid(s) without a coil", nullptr, sides - int(linked.size())), self);
	if (data.m_fluid.m_kind == FluidData::Kind::Solenoid) {
		if (linked.isEmpty())
			c.add(Severity::Warning, QStringLiteral("solenoid_without_coil"), d, shown,
				  ProjectCheck::tr("Valve coil linked to no valve"), self);
		return;
	}

		//Pair cross-references: the contact they show, and no wire of
		//their own (@sa PairRepresentation)
	if (data.m_type == ElementData::Slave && e->isPairRepresentation()) {
		if (!PairRepresentation::realOf(e))
			c.add(Severity::Warning, QStringLiteral("pair_representation"), d, shown,
				  ProjectCheck::tr("Pair cross-reference whose contact is gone"), self);
		bool wired = false;
		for (Terminal *t : terminals)
			if (t->conductorsCount()) wired = true;
		if (wired)
			c.add(Severity::Warning, QStringLiteral("pair_representation"), d, shown,
				  ProjectCheck::tr("Pair cross-reference with wires: it is a drawing only, "
								   "wire the real contact"), self);
		return;
	}

		//Contacts and PLC channels without their master
	if (data.m_type == ElementData::Slave) {
		if (linked.isEmpty()) {
			if (data.m_slave_type == ElementData::PLCSlave)
				c.add(Severity::Error, QStringLiteral("plc_channel_address"), d, shown,
					  ProjectCheck::tr("PLC channel assigned to no PLC card, so it has no address"), self);
			else
				c.add(Severity::Error, QStringLiteral("contact_without_master"), d, shown,
					  ProjectCheck::tr("Contact without its coil or main function"), self);
		} else if (data.m_slave_type == ElementData::PLCSlave) {
			Element *card = linked.first();
			const int row = plcRow(card, e);
			const auto ios = card->elementData().plcMasterData().ios;
			if (row < 0 || row >= ios.count()) {
				if (!ios.isEmpty())
					c.add(Severity::Warning, QStringLiteral("plc_channel_address"), d, shown,
						  ProjectCheck::tr("PLC channel linked to %1 but to none of its channels").arg(labelOf(card)),
						  self, QStringLiteral("004027"));
			} else if (ios.at(row).address.trimmed().isEmpty()) {
				c.add(Severity::Warning, QStringLiteral("plc_channel_address"), d, shown,
					  ProjectCheck::tr("PLC channel without an address (channel %1 of %2)")
						  .arg(row + 1).arg(labelOf(card)), self);
			}
		}
		return;
	}

		//Terminals: in a strip, with a part
	if (is_terminal) {
		auto *te = qobject_cast<TerminalElement *>(e);
		const auto real = te ? te->realTerminal() : QSharedPointer<RealTerminal>();
		if (!real || !real->parentStrip())
			loose_terminals[label.section(QLatin1Char(':'), 0, 0)] << qMakePair(d, e);
		if (hasNoPart(e))
			c.add(Severity::Info, QStringLiteral("device_without_part"), d, shown,
				  ProjectCheck::tr("Terminal without a part number: the bill of materials leaves it out"), self);
		return;
	}

	if (data.m_type != ElementData::Master && data.m_type != ElementData::Simple)
		return;

		//Masters: a label, contacts, the used PLC channels with an address
	if (data.m_type == ElementData::Master) {
		if (label.isEmpty())
			c.add(Severity::Warning, QStringLiteral("unlabelled_device"), d, e->name(),
				  ProjectCheck::tr("Device without a label: its contacts cannot point to it"), self);
		if (data.m_master_type == ElementData::Coil && linked.isEmpty() && sides == 0)
			c.add(Severity::Info, QStringLiteral("coil_without_contact"), d, shown,
				  ProjectCheck::tr("Coil without any contact"), self);
		if (data.m_master_type == ElementData::PLC) {
				//rows with a linked channel are reported at the channel;
				//here only rows used by a cross reference alone
			const auto ios = data.plcMasterData().ios;
			QSet<int> linked_rows, used;
			for (Element *channel : linked) {
				const int row = plcRow(e, channel);
				if (row >= 0) linked_rows << row;
			}
			for (int row = 0; row < ios.count(); ++row)
				if (!ios.at(row).crossRef.trimmed().isEmpty() && !linked_rows.contains(row))
					used << row;
			QList<int> rows(used.begin(), used.end());
			std::sort(rows.begin(), rows.end());
			for (int row : std::as_const(rows))
				if (row < ios.count() && ios.at(row).address.trimmed().isEmpty())
					c.add(Severity::Warning, QStringLiteral("plc_channel_address"), d, shown,
						  ProjectCheck::tr("Channel %1 of the PLC card is used but has no address").arg(row + 1), self);
		}
	}

		//The part, for the bill of materials (a label marks a device)
	if ((data.m_type == ElementData::Master || !label.isEmpty()) && hasNoPart(e))
		c.add(data.m_type == ElementData::Master ? Severity::Warning : Severity::Info,
			  QStringLiteral("device_without_part"), d, shown,
			  ProjectCheck::tr("Device without a part number: the bill of materials shows it without one"), self);
}

using Wires = QHash<QUuid, QPair<Diagram *, Conductor *>>;

void checkCables(Collector &c, QETProject *project, const Wires &wires)
{
	for (Cable *cable : project->cables()) {
		const QString name = cable->designation().trimmed();
		Diagram *folio = nullptr;
		for (const CablePartData &part : cable->parts()) {
			folio = project->diagramByUuid(part.diagram);
			if (folio) break;
		}
		const QString shown = name.isEmpty() ? cable->type() : name;
		const QList<CableCore> cores = cable->usedCores();
		QList<QUuid> items;
		for (const CableCore &core : cores)
			if (wires.contains(core.conductor)) items << core.conductor;

		if (name.isEmpty())
			c.add(Severity::Warning, QStringLiteral("cable_without_target"), folio, shown,
				  ProjectCheck::tr("Cable without a label"), items, QStringLiteral("017001"));
		if (cores.isEmpty()) {
			c.add(Severity::Warning, QStringLiteral("cable_without_target"), folio, shown,
				  ProjectCheck::tr("Cable without a target: none of its %n core(s) is on a wire", nullptr,
					 cable->coreCount()), items, QString(""));
			continue;
		}
		QStringList gone, unlabelled;
		for (const CableCore &core : cores) {
			const QString color = cable->colorOfCore(core.core);
			const QString core_name = color.isEmpty()
				? QString::number(core.core + 1)
				: QStringLiteral("%1 (%2)").arg(core.core + 1).arg(color);
			if (!wires.contains(core.conductor)) {
				gone << core_name;
				continue;
			}
			const auto hit = wires.value(core.conductor);
			if (!folio) folio = hit.first;
			for (Terminal *t : {hit.second->terminal1, hit.second->terminal2}) {
				Element *end = t ? t->parentElement() : nullptr;
				if (!end || isReport(end->elementData())) continue;
				if (labelOf(end).isEmpty()) {
					unlabelled << core_name;
					break;
				}
			}
		}
		if (!gone.isEmpty())
			c.add(Severity::Error, QStringLiteral("cable_without_target"), folio, shown,
				  ProjectCheck::tr("Core(s) %1 lead to a wire that no longer exists").arg(gone.join(QStringLiteral(", "))),
				  items, QString(""));
		if (!unlabelled.isEmpty())
			c.add(Severity::Warning, QStringLiteral("cable_without_target"), folio, shown,
				  ProjectCheck::tr("Cable target without a label: core(s) %1 end at a symbol without a label")
					  .arg(unlabelled.join(QStringLiteral(", "))), items);
	}
}

	/// a number written with a comma or a point
double numberOf(QString text)
{
	return text.replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
}

	/// the cross-section in mm² of a wire: "1,5", "2.5 mm²", "3x1,5"
double sectionOf(QString text)
{
	static const QRegularExpression value(QStringLiteral("\\d+(?:[.,]\\d+)?"));
	text = text.trimmed();
	const int x = qMax(text.lastIndexOf(QLatin1Char('x')), text.lastIndexOf(QChar(0x00D7)));
	if (x >= 0) text = text.mid(x + 1);
	const QRegularExpressionMatch m = value.match(text);
	return m.hasMatch() ? numberOf(m.captured(0)) : 0;
}

	/// the rated current In of a protective device in A, 0 when unknown:
	/// element information rated_current_a, In= of sim_params, else the
	/// current of a Siemens order number (5SY4310-7: 10 A), else the largest
	/// current written in its description, designation, comment or label
	/// ("C16", "B 10 A", "CIRCUIT-BREAKER ... 8A")
double ratedCurrentOf(Element *e)
{
	const DiagramContext info = e->elementInformations();
	const double own = numberOf(info.value(QStringLiteral("rated_current_a")).toString());
	if (own > 0) return own;
	for (const QString &item : info.value(QStringLiteral("sim_params")).toString().split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
		const QString key = item.section(QLatin1Char('='), 0, 0).trimmed();
		if (key.compare(QLatin1String("In"), Qt::CaseInsensitive) == 0) {
			const double v = numberOf(item.section(QLatin1Char('='), 1).trimmed());
			if (v > 0) return v;
		}
	}
		// Siemens miniature circuit breakers: 5SY4 3 10-7 = 3 poles, 10 A
	static const QRegularExpression siemens(QStringLiteral("\\b5S[YLJP]\\d\\d(\\d\\d)-\\d"));
	for (const QString &key : {QStringLiteral("manufacturer_reference"), QStringLiteral("designation")}) {
		const QRegularExpressionMatch m = siemens.match(info.value(key).toString());
		if (m.hasMatch() && m.captured(1).toInt() > 0) return m.captured(1).toInt();
	}
	static const QRegularExpression curve(QStringLiteral("(?<![A-Za-z0-9])[BCDKZ]\\s?(\\d+(?:[.,]\\d+)?)\\s?A?(?![A-Za-z0-9]|[.,]\\d)"));
	static const QRegularExpression amps(QStringLiteral("(?<![A-Za-z0-9.,])(\\d+(?:[.,]\\d+)?)\\s?A(?![A-Za-z0-9])"));
	double best = 0;
	for (const QString &key : {QStringLiteral("description"), QStringLiteral("designation"), QStringLiteral("comment"), QStringLiteral("label")}) {
		const QString text = info.value(key).toString();
		for (const QRegularExpression *re : {&curve, &amps}) {
			auto it = re->globalMatch(text);
			while (it.hasNext()) best = qMax(best, numberOf(it.next().captured(1)));
		}
	}
	return best;
}

	/// current-carrying capacity Iz in A of a PVC insulated copper wire
	/// (70 °C on the conductor) at 40 °C in the cabinet, as EN 60204-1
	/// table 6 method B1 (single cores in a duct): from 1,5 mm² the 30 °C
	/// values of DIN VDE 0298-4 table 3 / IEC 60364-5-52 B.52.4 (B1, three
	/// loaded cores), 0,75 and 1 mm² from DIN VDE 0298-4 table 11
	/// (multi-core, three loaded cores), each times 0,87 for 40 °C.
	/// Between two table values the smaller one. See FORMELN.md.
double capacityOf(double mm2)
{
	static const double table[][2] = {
		{0.75, 6}, {1, 10}, {1.5, 15.5}, {2.5, 21}, {4, 28}, {6, 36}, {10, 50}, {16, 68},
		{25, 89}, {35, 110}, {50, 134}, {70, 171}, {95, 207}, {120, 239}};
	double iz = 0;
	for (const auto &row : table)
		if (mm2 + 1e-9 >= row[0]) iz = row[1];
	return iz * 0.87;
}

	/// whether @p t is an output of its protective device: the even
	/// numbered terminals (1→2, 3→4, 5→6); without numbers the terminals
	/// at the bottom
bool isOutput(Terminal *t, const QList<Terminal *> &all)
{
	bool numbered = false;
	for (Terminal *o : all) {
		bool ok = false;
		o->name().trimmed().toInt(&ok);
		numbered |= ok;
	}
	if (numbered) {
		bool ok = false;
		const int n = t->name().trimmed().toInt(&ok);
		return ok && n % 2 == 0;
	}
	return t->orientation() == Qet::South;
}

	/// an IPv4 address as a number; false when @p text is none
bool ipv4(const QString &text, quint32 *value)
{
	const QStringList parts = text.trimmed().split(QLatin1Char('.'));
	if (parts.size() != 4) return false;
	quint32 v = 0;
	for (const QString &p : parts) {
		bool ok = false;
		const int n = p.toInt(&ok);
		if (!ok || n < 0 || n > 255 || p.isEmpty() || (p.size() > 1 && p.startsWith(QLatin1Char('0')))) return false;
		v = (v << 8) | quint32(n);
	}
	if (value) *value = v;
	return true;
}

	/// why @p name is no valid PROFINET device name (IEC 61158-6-10,
	/// DNS rules: labels of a-z, 0-9 and -, 1 to 63 characters, not
	/// beginning or ending with -, at most 240 in all; not "port-xyz" or
	/// "port-xyz-abcde"; not in the form n.n.n.n); empty when it is one
QString profinetNameProblem(const QString &name)
{
	if (name.size() > 240) return ProjectCheck::tr("is longer than 240 characters");
	if (ipv4(name, nullptr)) return ProjectCheck::tr("has the form of an IP address");
	static const QRegularExpression port(QStringLiteral("^port-\\d{3}(-\\d{5})?$"));
	for (const QString &label : name.split(QLatin1Char('.'))) {
		if (label.isEmpty()) return ProjectCheck::tr("has an empty part between dots");
		if (label.size() > 63) return ProjectCheck::tr("has a part longer than 63 characters");
		for (const QChar ch : label)
			if (!((ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) || (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
				  || ch == QLatin1Char('-')))
				return ProjectCheck::tr("holds \"%1\": only a-z, 0-9, - and . are allowed").arg(ch);
		if (label.startsWith(QLatin1Char('-')) || label.endsWith(QLatin1Char('-')))
			return ProjectCheck::tr("has a part beginning or ending with -");
	}
	if (port.match(name.section(QLatin1Char('.'), 0, 0)).hasMatch())
		return ProjectCheck::tr("begins like a port name (port-xyz)");
	return QString();
}

	/// the bus devices of the plan: IP address valid, unique and in the
	/// subnet of its network, PROFINET name valid and unique
void checkNetwork(Collector &c, const QList<Diagram *> &diagrams, const QSet<Diagram *> &panel_folios)
{
	struct Device {Diagram *folio; Element *element; QString label, ip, mask, net, name; quint32 ip_value = 0;};
	QList<Device> devices;
	QSet<QString> seen;
	for (Diagram *d : diagrams) {
		if (panel_folios.contains(d)) continue;
		for (Element *e : d->elements()) {
			const DiagramContext info = e->elementInformations();
			const QString ip = info.value(QStringLiteral("ip_address")).toString().trimmed();
			const QString name = info.value(QStringLiteral("profinet_name")).toString().trimmed();
			if (ip.isEmpty() && name.isEmpty()) continue;
			const QString label = labelOf(e);
				// a device drawn more than once is one device
			const QString key = label + QLatin1Char('|') + ip + QLatin1Char('|') + name;
			if (!label.isEmpty() && seen.contains(key)) continue;
			seen << key;
			devices << Device{d, e, label, ip, info.value(QStringLiteral("subnet_mask")).toString().trimmed(),
							  info.value(QStringLiteral("network_name")).toString().trimmed(), name};
		}
	}

		// IP addresses: valid, unique, in the subnet of their network
	QHash<quint32, QList<int>> by_ip;
	QHash<QString, QHash<quint32, int>> subnets;   // network -> subnet -> devices
	QHash<int, quint32> mask_of;
	for (int i = 0; i < devices.size(); ++i) {
		Device &dev = devices[i];
		if (dev.ip.isEmpty()) continue;
		if (!ipv4(dev.ip, &dev.ip_value)) {
			c.add(Severity::Error, QStringLiteral("network_address"), dev.folio, dev.label,
				  ProjectCheck::tr("IP address \"%1\" is no valid IPv4 address").arg(dev.ip), {dev.element->uuid()});
			continue;
		}
		quint32 mask = 0xFFFFFF00u;   // 255.255.255.0 when none is given
		if (!dev.mask.isEmpty() && !ipv4(dev.mask, &mask)) {
			c.add(Severity::Error, QStringLiteral("network_address"), dev.folio, dev.label,
				  ProjectCheck::tr("subnet mask \"%1\" is no valid mask").arg(dev.mask), {dev.element->uuid()});
			continue;
		}
		mask_of.insert(i, mask);
		by_ip[dev.ip_value] << i;
		++subnets[dev.net][dev.ip_value & mask];
		const quint32 host = dev.ip_value & ~mask;
		if (host == 0 || host == ~mask)
			c.add(Severity::Error, QStringLiteral("network_address"), dev.folio, dev.label,
				  (host == 0 ? ProjectCheck::tr("IP address %1 is the network address of its subnet")
							 : ProjectCheck::tr("IP address %1 is the broadcast address of its subnet")).arg(dev.ip),
				  {dev.element->uuid()});
	}
	for (auto it = by_ip.cbegin(); it != by_ip.cend(); ++it) {
		if (it.value().size() < 2) continue;
		QStringList labels;
		QList<QUuid> items;
		for (int i : it.value()) {labels << devices.at(i).label; items << devices.at(i).element->uuid();}
		const Device &first = devices.at(it.value().first());
		c.add(Severity::Error, QStringLiteral("network_address"), first.folio, first.label,
			  ProjectCheck::tr("IP address %1 is used %n times: %2", nullptr, int(it.value().size()))
				  .arg(first.ip, labels.join(QStringLiteral(", "))), items);
	}
		// the subnet most devices of a network share is the network's own
	for (auto it = mask_of.cbegin(); it != mask_of.cend(); ++it) {
		const Device &dev = devices.at(it.key());
		const QHash<quint32, int> nets = subnets.value(dev.net);
		quint32 main = 0;
		int most = 0;
		for (auto n = nets.cbegin(); n != nets.cend(); ++n)
			if (n.value() > most || (n.value() == most && n.key() < main)) {main = n.key(); most = n.value();}
		if (nets.size() > 1 && most > 1 && (dev.ip_value & it.value()) != main)
			c.add(Severity::Warning, QStringLiteral("network_address"), dev.folio, dev.label,
				  dev.net.isEmpty()
					  ? ProjectCheck::tr("IP address %1 lies outside the subnet of the other devices").arg(dev.ip)
					  : ProjectCheck::tr("IP address %1 lies outside the subnet of the other devices of network %2")
							.arg(dev.ip, dev.net),
				  {dev.element->uuid()});
	}

		// PROFINET names: valid and unique
	QHash<QString, QList<int>> by_name;
	for (int i = 0; i < devices.size(); ++i) {
		const Device &dev = devices.at(i);
		if (dev.name.isEmpty()) continue;
		const QString problem = profinetNameProblem(dev.name);
		if (!problem.isEmpty())
			c.add(Severity::Error, QStringLiteral("profinet_name"), dev.folio, dev.label,
				  ProjectCheck::tr("PROFINET name \"%1\" %2").arg(dev.name, problem), {dev.element->uuid()});
		by_name[dev.name.toLower()] << i;
	}
	for (auto it = by_name.cbegin(); it != by_name.cend(); ++it) {
		if (it.value().size() < 2) continue;
		QStringList labels;
		QList<QUuid> items;
		for (int i : it.value()) {labels << devices.at(i).label; items << devices.at(i).element->uuid();}
		const Device &first = devices.at(it.value().first());
		c.add(Severity::Error, QStringLiteral("profinet_name"), first.folio, first.label,
			  ProjectCheck::tr("PROFINET name %1 is used %n times: %2", nullptr, int(it.value().size()))
				  .arg(first.name, labels.join(QStringLiteral(", "))), items);
	}
}

	/// EN 60204-1 7.2 / IEC 60364-4-43: every wire behind a protective
	/// device must carry its rated current, In ≤ Iz
void checkWireProtection(Collector &c, const QList<Diagram *> &diagrams, const QSet<Diagram *> &panel_folios)
{
		// potentials: wires, junctions, folio reports and the two sides
		// of a terminal block, not through any other device
	QHash<Terminal *, Terminal *> parent;
	std::function<Terminal *(Terminal *)> root = [&](Terminal *t) -> Terminal * {
		Terminal *p = parent.value(t, t);
		if (p == t) return t;
		Terminal *r = root(p);
		parent.insert(t, r);
		return r;
	};
	auto unite = [&](Terminal *a, Terminal *b) {
		if (!a || !b) return;
		Terminal *ra = root(a), *rb = root(b);
		if (ra != rb) parent.insert(ra, rb);
	};
	QList<Conductor *> wires;
	QList<QPair<Diagram *, Element *>> devices;
	for (Diagram *d : diagrams) {
		if (panel_folios.contains(d)) continue;
		for (Conductor *w : d->content().conductors()) {
			unite(w->terminal1, w->terminal2);
			wires << w;
		}
		for (Element *e : d->elements()) {
			if (isPanelDevice(e)) continue;
			const ElementData data = e->elementData();
			const QList<Terminal *> own = e->terminals();
			if ((data.m_type & (ElementData::AllReport | ElementData::Junction | ElementData::Terminal))
				|| dynamic_cast<TerminalElement *>(e)) {
				for (int i = 1; i < own.size(); ++i) unite(own.first(), own.at(i));
				if (data.m_type & ElementData::AllReport)
					for (Element *other : e->linkedElements())
						if (!own.isEmpty() && !other->terminals().isEmpty()) unite(own.first(), other->terminals().first());
				continue;
			}
			if (data.m_type == ElementData::Master && data.m_master_type == ElementData::Protection)
				devices << qMakePair(d, e);
		}
	}
	QHash<Terminal *, QList<Conductor *>> net_wires;
	for (Conductor *w : std::as_const(wires)) net_wires[root(w->terminal1)] << w;
		// for the voltage drop: the protective device in front of a wire,
		// its rated current and how many outgoing potentials it has
	struct Feed {Element *device = nullptr; Diagram *folio = nullptr; double in = 0; int poles = 0;};
	QHash<QUuid, Feed> feed_of;

	for (const auto &dev : std::as_const(devices)) {
		Element *e = dev.second;
		const QString shown = labelOf(e).isEmpty() ? e->name() : labelOf(e);
		const QList<Terminal *> own = e->terminals();
		QSet<Terminal *> nets;
		for (Terminal *t : own)
			if (isOutput(t, own) && net_wires.contains(root(t))) nets << root(t);
		if (nets.isEmpty()) continue;
			// main switches and switch-disconnectors protect nothing
		static const QRegularExpression no_protection(QStringLiteral(
			"hauptschalter|lasttrenn|trennschalter|not-aus|disconnector|main switch"), QRegularExpression::CaseInsensitiveOption);
		const QString what = e->elementInformations().value(QStringLiteral("description")).toString()
			+ QLatin1Char(' ') + e->elementInformations().value(QStringLiteral("comment")).toString();
		if (what.contains(no_protection)) continue;
		const double in = ratedCurrentOf(e);
		if (in <= 0) {
			c.add(Severity::Info, QStringLiteral("wire_protection"), dev.first, shown,
				  ProjectCheck::tr("Protective device without a rated current: the wires behind it are not checked "
								   "(enter rated_current_a or the current in its designation, e.g. C16)"),
				  {e->uuid()});
			c.markIncomplete();
			continue;
		}
		double smallest = 0;
		QList<QUuid> too_thin, unknown;
		for (Terminal *net : std::as_const(nets))
			for (Conductor *w : net_wires.value(net))
				if (feed_of.value(w->uuid()).in < in)
					feed_of.insert(w->uuid(), Feed{e, dev.first, in, int(nets.size())});
		for (Terminal *net : std::as_const(nets))
			for (Conductor *w : net_wires.value(net)) {
				const double s = sectionOf(w->properties().m_wire_section);
				if (s <= 0) unknown << w->uuid();
				if (s <= 0 || capacityOf(s) >= in) continue;
				if (smallest <= 0 || s < smallest) smallest = s;
				too_thin << w->uuid();
			}
		if (!unknown.isEmpty())
			c.add(Severity::Info, QStringLiteral("wire_protection"), dev.first, shown,
				  ProjectCheck::tr("%n wire(s) behind this protective device (%1 A) without a cross-section: not checked",
								   nullptr, int(unknown.size())).arg(QLocale().toString(in, 'g', 4)),
				  QList<QUuid>{e->uuid()} + unknown);
		if (!unknown.isEmpty()) c.markIncomplete();
		if (too_thin.isEmpty()) continue;
		c.add(Severity::Warning, QStringLiteral("wire_protection"), dev.first, shown,
			  ProjectCheck::tr("Protected with %1 A, but %n wire(s) behind it are too thin: %2 mm² carries "
							   "only %3 A (EN 60204-1, PVC, single cores in a duct, 40 °C)", nullptr, int(too_thin.size()))
				  .arg(QLocale().toString(in, 'g', 4), QLocale().toString(smallest, 'g', 4),
					   QLocale().toString(capacityOf(smallest), 'f', 1)),
			  QList<QUuid>{e->uuid()} + too_thin);
	}

		// voltage drop over each cable with a length (IEC 60364-5-52
		// annex G, as KoperCad novo-checks calc/drop.rs): the rated current
		// of the protective device in front of it flows, cos phi = 1
	QETProject *project = diagrams.isEmpty() ? nullptr : diagrams.first()->project();
	if (!project) return;
	QHash<QUuid, Conductor *> by_uuid;
	for (Conductor *w : std::as_const(wires)) by_uuid.insert(w->uuid(), w);
	static const QRegularExpression number(QStringLiteral("(\\d+(?:[.,]\\d+)?)"));
	static const QRegularExpression type_section(QStringLiteral("\\d+\\s*[xXG×]\\s*(\\d+(?:[.,]\\d+)?)"));
	for (Cable *cable : project->cables()) {
		const QString length_text = cable->length().trimmed();
		const QRegularExpressionMatch lm = number.match(length_text);
		if (!lm.hasMatch()) continue;
		double length_m = lm.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
		if (length_text.contains(QLatin1String("mm"), Qt::CaseInsensitive)) length_m /= 1000;
		else if (length_text.contains(QLatin1String("cm"), Qt::CaseInsensitive)) length_m /= 100;
		if (length_m <= 0) continue;
		Feed feed;
		double section = 0;
		QList<QUuid> items;
		for (const CableCore &core : cable->usedCores()) {
			Conductor *w = by_uuid.value(core.conductor);
			if (!w) continue;
			items << w->uuid();
			const Feed f = feed_of.value(w->uuid());
			if (f.in > feed.in) feed = f;
			const double s = sectionOf(w->properties().m_wire_section);
			if (s > 0 && (section <= 0 || s < section)) section = s;
		}
		if (!feed.device) continue;
		if (section <= 0) {
			const QRegularExpressionMatch tm = type_section.match(cable->type());
			if (tm.hasMatch()) section = tm.captured(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
		}
		if (section <= 0) continue;
		const DiagramContext info = feed.device->elementInformations();
		bool ok = false;
		double voltage = info.value(QStringLiteral("nominal_voltage_v")).toString()
							 .replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
		const bool three_phase = feed.poles >= 3;
		if (!ok || voltage <= 0) voltage = three_phase ? 400 : 230;
		double limit = info.value(QStringLiteral("voltage_drop_limit_pct")).toString()
						   .replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
		if (!ok || limit <= 0) limit = 3.0;
		const double rho = 0.017241 * (1.0 + 0.00393 * (70.0 - 20.0));   // copper at 70 °C, ohm mm²/m
		const double drop_v = (three_phase ? std::sqrt(3.0) : 2.0) * feed.in * rho * length_m / section;
		const double percent = 100.0 * drop_v / voltage;
		if (percent <= limit * (1.0 + 1e-9)) continue;
		const double longest = limit / percent * length_m;
		const QString name = cable->designation().trimmed().isEmpty() ? cable->type() : cable->designation().trimmed();
		const QString shown_dev = labelOf(feed.device).isEmpty() ? feed.device->name() : labelOf(feed.device);
		c.add(percent > 2 * limit ? Severity::Error : Severity::Warning, QStringLiteral("voltage_drop"), feed.folio, name,
			  ProjectCheck::tr("Voltage drop %1 % (%2 V of %3 V) over %4 m of %5 mm² at %6 A of %7, limit %8 %; "
							   "this section reaches %9 m (IEC 60364-5-52 G, copper 70 °C, cos φ 1)")
				  .arg(QLocale().toString(percent, 'f', 1), QLocale().toString(drop_v, 'f', 1),
					   QLocale().toString(voltage, 'g', 4), QLocale().toString(length_m, 'g', 4),
					   QLocale().toString(section, 'g', 4), QLocale().toString(feed.in, 'g', 4), shown_dev,
					   QLocale().toString(limit, 'g', 3), QLocale().toString(std::floor(longest), 'f', 0)),
			  QList<QUuid>{feed.device->uuid()} + items);
	}
}

} // namespace

double PlanCheck::ratedCurrentOf(Element *e) { return ::ratedCurrentOf(e); }
double PlanCheck::sectionOf(QString text) { return ::sectionOf(text); }
bool PlanCheck::isOutput(Terminal *t, const QList<Terminal *> &all) { return ::isOutput(t, all); }

ProjectCheck::Kind PlanCheck::kindOf(const QString &rule)
{
	for (const RuleDef &c : kRules)
		if (rule == QLatin1String(c.key)) return c.kind;
	return Kind::Links;
}

QVector<PlanCheck::Finding> PlanCheck::run(QETProject *project)
{
	if (!project) return {};
		//links reach across folios
	if (project->unloadedFolioCount()) project->loadFolios();

	Collector c(project);
	const QList<Diagram *> diagrams = project->diagrams();

		//cabinet layouts are checked as layouts, not as schematics
	QSet<Diagram *> panel_folios;
	for (Diagram *d : diagrams) {
		const QList<QetShapeItem *> surfaces = PanelLayout::surfaces(d);
		if (surfaces.isEmpty()) continue;
		panel_folios << d;
		for (QetShapeItem *surface : surfaces) {
			const PanelLayout layout(surface);
			QStringList warnings;
			for (const PanelFinding &f : PanelCheck::check(layout, PanelCheckDock::fillLimit()))
				warnings << f.text;
				// the plate inside the enclosure: cooling needed
			if (surface->panelData().face.isEmpty()) {
				const PanelClimate climate = PanelClimate::compute(surface);
				if (climate.needsCooling()) warnings << climate.summary();
			}
			for (const QString &w : std::as_const(warnings)) {
				const QString tag = w.section(QLatin1Char(':'), 0, 0).trimmed();
				const QString rest = w.section(QLatin1Char(':'), 1).trimmed();
				c.add(Severity::Warning, QStringLiteral("cabinet_layout"), d,
					  rest.isEmpty() ? QString() : tag, rest.isEmpty() ? w : rest);
			}
		}
	}

	Wires wires;
	LooseTerminals loose_terminals;
	for (Diagram *d : diagrams) {
		for (Conductor *w : d->content().conductors())
			wires.insert(w->uuid(), qMakePair(d, w));
		if (panel_folios.contains(d)) continue;
		for (Element *e : d->elements()) {
			if (isPanelDevice(e)) continue;
			checkElement(c, d, e, loose_terminals);
		}
	}

		//terminals without a strip: one finding per strip label
	for (auto it = loose_terminals.cbegin(); it != loose_terminals.cend(); ++it) {
		QList<QUuid> items;
		for (const auto &pair : it.value()) items << pair.second->uuid();
		const QString strip = it.key().isEmpty() ? ProjectCheck::tr("(no label)") : it.key();
		c.add(Severity::Warning, QStringLiteral("terminal_without_strip"),
			  it.value().first().first, strip,
			  ProjectCheck::tr("%n terminal(s) in no terminal strip: the terminal diagram leaves them out",
				 nullptr, int(it.value().count())), items);
	}

	checkCables(c, project, wires);
	checkWireProtection(c, diagrams, panel_folios);
	checkNetwork(c, diagrams, panel_folios);
	PlanCheck::Logic::checkControl(diagrams, panel_folios, c.m_findings);
	PlanCheck::Logic::checkPower(project, diagrams, panel_folios, c.m_findings);

	QVector<Finding> out = c.m_findings;
	std::stable_sort(out.begin(), out.end(), [project](const Finding &a, const Finding &b) {
		if (a.severity != b.severity) return int(a.severity) < int(b.severity);
		const int fa = a.folio ? project->folioIndex(a.folio) : INT_MAX;
		const int fb = b.folio ? project->folioIndex(b.folio) : INT_MAX;
		if (fa != fb) return fa < fb;
		const int ca = checkOrder(a.rule), cb = checkOrder(b.rule);
		if (ca != cb) return ca < cb;
		return QString::localeAwareCompare(a.label, b.label) < 0;
	});
	return out;
}

/* ---- ProjectCheck: the fork's part of the Check panel ---------------- */

namespace {

	/// "A-03 — Power", as ProjectCheck words a folio
QString folioTextOf(QETProject *project, Diagram *diagram)
{
	if (!project || !diagram) return QString();
	QString folio = diagram->border_and_titleblock.finalfolio().trimmed();
	if (folio.isEmpty())
		folio = QString::number(project->folioIndex(diagram) + 1);
	return QStringLiteral("%1 — %2").arg(folio, diagram->title());
}

ProjectCheck::Place placeOf(QETProject *project, QGraphicsObject *item, const QString &text)
{
	ProjectCheck::Place place;
	place.text = text;
	place.item = item;
	if (Diagram *diagram = DuplicateLabels::diagramOf(item)) {
		place.folio = folioTextOf(project, diagram);
		place.cell = diagram->convertPosition(item->sceneBoundingRect().center()).toString();
	}
	return place;
}

QString placeText(QGraphicsObject *item)
{
	if (auto *e = qobject_cast<Element *>(item)) {
		const QString label = labelOf(e);
		return label.isEmpty() ? e->name() : label;
	}
	if (auto *w = qobject_cast<Conductor *>(item)) {
		const QString text = w->properties().text.trimmed();
		return text.isEmpty() ? ProjectCheck::tr("Wire") : ProjectCheck::tr("Wire %1").arg(text);
	}
	return QString();
}

bool onPanel(Element *e)
{
	return isPanelDevice(e) || !PanelLayout::surfaces(e->diagram()).isEmpty();
}

	/// The fork's severity of each finding of the panel's own checks, and
	/// its rule; findings the fork's rules report better are dropped
void rate(ProjectCheck::Result &result)
{
	using K = ProjectCheck::Kind;
	QVector<ProjectCheck::Finding> kept;
	for (ProjectCheck::Finding f : std::as_const(result.findings)) {
		switch (result.kind) {
			case K::DuplicateLabels: {
					//a wire number on separate potentials is a warning; one
					//label on separate devices an error, unless they are the
					//terminals of one strip (X1:1, X1:2) or the cabinet
					//layout's copy of a device
				bool wires = false;
				QSet<QUuid> devices;
				for (const auto &place : std::as_const(f.places)) {
					if (qobject_cast<Conductor *>(place.item.data())) wires = true;
					auto *e = qobject_cast<Element *>(place.item.data());
					if (!e || onPanel(e)) continue;
					if (e->elementData().m_type == ElementData::Terminal) continue;
					const QList<Element *> linked = e->linkedElements();
					Element *head = (e->linkType() & Element::Slave) && !linked.isEmpty()
						? linked.first() : e;
					devices << head->uuid();
				}
				if (wires) {
					f.severity = Severity::Warning;
					f.rule = QStringLiteral("duplicate_wire_number");
				} else {
					f.severity = devices.size() >= 2 ? Severity::Error : Severity::Info;
					f.rule = QStringLiteral("duplicate_label");
					f.eplan = QStringLiteral("017005");
				}
				break;
			}
			case K::PotentialTypes:
				f.severity = Severity::Error;
				f.rule = QStringLiteral("potential_types");
				f.eplan = QStringLiteral("005016");
				break;
			case K::OpenWireEnds:
				f.severity = Severity::Warning;
				f.rule = QStringLiteral("open_wire_end");
				break;
			case K::UnwiredSymbols:
				f.severity = Severity::Info;
				f.rule = QStringLiteral("unwired_symbol");
				f.eplan = QStringLiteral("005026");
				break;
			case K::DeviceTypes: {
					//the contacts linked to no master: the rule
					//"contact_without_master" lists every one of them
				const int n = int(f.places.size());
				if (f.text == ProjectCheck::tr("%n contact(s) linked to no master", nullptr, n))
					continue;
				f.severity = Severity::Warning;
				f.rule = QStringLiteral("device_type");
				f.eplan = QStringLiteral("007001");
				break;
			}
			case K::WiresPerTerminal:
				f.severity = Severity::Warning;
				f.rule = QStringLiteral("wires_per_terminal");
				break;
			case K::TerminalNames:
				f.severity = Severity::Warning;
				f.rule = QStringLiteral("terminal_names");
				break;
			case K::WireInTwoCables:
				f.severity = Severity::Error;
				f.rule = QStringLiteral("wire_in_two_cables");
				break;
			case K::NoPartNumber:
					//the fork's rule "device_without_part" lists them, with
					//the same exceptions (exclude_from_bom)
				continue;
			case K::UnansweredPrompts:
				f.severity = Severity::Warning;
				f.rule = QStringLiteral("unanswered_prompt");
				break;
			default:
				break;
		}
		kept << f;
	}
		//the worst first, as the fork's rules
	std::stable_sort(kept.begin(), kept.end(),
		[](const ProjectCheck::Finding &a, const ProjectCheck::Finding &b) {
			return int(a.severity) < int(b.severity);
		});
	if (result.kind == K::NoPartNumber && kept.isEmpty() && !result.findings.isEmpty())
		result.note = ProjectCheck::tr("listed under Devices without a label or part");
	result.findings = kept;
}

} // namespace

bool ProjectCheck::isForkKind(Kind kind)
{
	switch (kind) {
		case Kind::Links:
		case Kind::PlcChannels:
		case Kind::Cables:
		case Kind::TerminalStrips:
		case Kind::LabelsAndParts:
		case Kind::OpenTerminals:
		case Kind::WireProtection:
		case Kind::Network:
		case Kind::CabinetLayout:
		case Kind::ControlCircuit:
		case Kind::FaultProtection:
			return true;
		default:
			return false;
	}
}

QString ProjectCheck::forkTitle(Kind kind)
{
	switch (kind) {
		case Kind::Links: return tr("Contacts, coils and folio reports without their partner");
		case Kind::PlcChannels: return tr("PLC channels without an address");
		case Kind::Cables: return tr("Cables without a target");
		case Kind::TerminalStrips: return tr("Terminals without a terminal strip");
		case Kind::LabelsAndParts: return tr("Devices without a label or part");
		case Kind::OpenTerminals: return tr("Unconnected terminals");
		case Kind::WireProtection: return tr("Wire cross-section, protection and voltage drop");
		case Kind::Network: return tr("IP addresses and PROFINET names");
		case Kind::CabinetLayout: return tr("Cabinet layout");
		case Kind::ControlCircuit: return tr("Control circuit: interlocks and self-holding");
		case Kind::FaultProtection: return tr("Short circuit, disconnection and RCDs");
		default: return QString();
	}
}

QString ProjectCheck::forkToolTip(Kind kind)
{
	switch (kind) {
		case Kind::Links:
			return tr("Contacts linked to no coil or main function, coils without any contact, "
					  "solenoid valves without their coil and folio reports without their partner "
					  "(EPLAN 007005, 007009, 011002).");
		case Kind::PlcChannels:
			return tr("PLC channels assigned to no PLC card or to a channel without an address "
					  "(EPLAN 004023, 004027).");
		case Kind::Cables:
			return tr("Cables without a label, without cores on a wire, with cores on a wire "
					  "that no longer exists or ending at a symbol without a label (EPLAN 003005).");
		case Kind::TerminalStrips:
			return tr("Terminals which are in no terminal strip: the terminal diagram leaves "
					  "them out (EPLAN 001010).");
		case Kind::LabelsAndParts:
			return tr("Devices without a label, and devices without a part number, which the "
					  "bill of materials shows without one (EPLAN 017001, 007017).");
		case Kind::OpenTerminals:
			return tr("Terminals and fluid ports left open on a symbol that has wires "
					  "(EPLAN 005026, 005053). A symbol with no wire at all is listed under "
					  "Symbols with no wire.");
		case Kind::WireProtection:
			return tr("Wires behind a protective device that cannot carry its rated current: "
					  "In must not exceed Iz of the thinnest wire (EN 60204-1 table 6, PVC single "
					  "cores in a duct, 40 °C). The rated current comes from rated_current_a, "
					  "In= of the simulation or the designation (C16, 8 A).");
		case Kind::Network:
			return tr("Bus devices (element information ip_address, subnet_mask, network_name, "
					  "profinet_name): an IP address that is no valid IPv4 address, used twice "
					  "or outside the subnet of its network; a PROFINET device name against the "
					  "rules (IEC 61158-6-10: labels a-z, 0-9 and - of at most 63 characters, "
					  "240 in all, not port-xyz, not like an IP address) or used twice.");
		case Kind::CabinetLayout:
			return tr("The warnings of the cabinet layouts: devices outside their mounting "
					  "surface, overlapping or without a size.");
		case Kind::ControlCircuit:
			return tr("The contactor logic as a graph of its potentials: contactors whose main "
					  "contacts short-circuit when both are closed (reversing, star-delta) and that "
					  "can pull in together, an interlock in one direction only, a self-holding "
					  "without an off contact, a circuit without a stable state (pumping). "
					  "Interlocks for contrary motions: EN 60204-1 9.3.4.");
		case Kind::FaultProtection:
			return tr("With feed data (ik3_ka, ik1_ka, zs_ohm, sk_mva, sr_kva/ukr_pct, un_v): "
					  "short-circuit current after IEC 60909-0 (simplified) against the breaking "
					  "capacity, loop impedance Zs × Ia ≤ U0 after IEC 60364-4-41 411.4.4; RCDs in "
					  "series; socket-outlets without an RCD of at most 30 mA (IEC 60364-4-41 "
					  "411.3.3). A missing datum is listed, never assumed.");
		default: return QString();
	}
}

QString ProjectCheck::key(Kind kind)
{
	switch (kind) {
		case Kind::DuplicateLabels: return QStringLiteral("duplicate_labels");
		case Kind::PotentialTypes: return QStringLiteral("potential_types");
		case Kind::OpenWireEnds: return QStringLiteral("open_wire_ends");
		case Kind::UnwiredSymbols: return QStringLiteral("unwired_symbols");
		case Kind::DeviceTypes: return QStringLiteral("device_types");
		case Kind::WiresPerTerminal: return QStringLiteral("wires_per_terminal");
		case Kind::TerminalNames: return QStringLiteral("terminal_names");
		case Kind::Links: return QStringLiteral("links");
		case Kind::PlcChannels: return QStringLiteral("plc_channels");
		case Kind::Cables: return QStringLiteral("cables");
		case Kind::TerminalStrips: return QStringLiteral("terminal_strips");
		case Kind::LabelsAndParts: return QStringLiteral("labels_and_parts");
		case Kind::OpenTerminals: return QStringLiteral("open_terminals");
		case Kind::WireProtection: return QStringLiteral("wire_protection");
		case Kind::Network: return QStringLiteral("network");
		case Kind::CabinetLayout: return QStringLiteral("cabinet_layout");
		case Kind::ControlCircuit: return QStringLiteral("control_circuit");
		case Kind::FaultProtection: return QStringLiteral("fault_protection");
		case Kind::TerminalBranches: return QStringLiteral("terminal_branches");
	}
	return QString();
}

QString ProjectCheck::severityKey(Severity severity)
{
	switch (severity) {
		case Severity::Error:   return QStringLiteral("error");
		case Severity::Warning: return QStringLiteral("warning");
		default:                return QStringLiteral("info");
	}
}

QString ProjectCheck::severityText(Severity severity)
{
	switch (severity) {
		case Severity::Error:   return tr("Error");
		case Severity::Warning: return tr("Warning");
		default:                return tr("Note");
	}
}

/**
	@brief ProjectCheck::status
	The head line of the report: an error asks for a correction, a warning
	for a look; with neither, a finding that could not be checked for want
	of data makes the report incomplete. Only then is it "no finding".
	@p counts, if given, takes four numbers: errors, warnings, notes and
	findings with missing data.
*/
ProjectCheck::Status ProjectCheck::status(const QVector<Result> &results, int *counts)
{
	int n[4] = {0, 0, 0, 0};
	for (const Result &result : results)
		for (const Finding &f : result.findings) {
			++n[qBound(0, int(f.severity), 2)];
			if (f.incomplete) ++n[3];
		}
	if (counts) for (int i = 0; i < 4; ++i) counts[i] = n[i];
	if (n[0]) return Status::Correction;
	if (n[1]) return Status::Review;
	if (n[3]) return Status::Incomplete;
	return Status::NoFinding;
}

QString ProjectCheck::statusKey(Status status)
{
	switch (status) {
		case Status::Correction: return QStringLiteral("correction");
		case Status::Review:     return QStringLiteral("review");
		case Status::Incomplete: return QStringLiteral("incomplete");
		default:                 return QStringLiteral("no_finding");
	}
}

QString ProjectCheck::statusText(Status status)
{
	switch (status) {
		case Status::Correction: return tr("Correction needed");
		case Status::Review:     return tr("Review");
		case Status::Incomplete: return tr("Read incompletely");
		default:                 return tr("No finding");
	}
}

/**
	@brief ProjectCheck::runAll
	Every check of kinds(): the panel's own ones, each finding rated, and
	the fork's rules in one pass over the folios (PlanCheck::run()), spread
	over their categories. Builds the folios not built yet.
*/
QVector<ProjectCheck::Result> ProjectCheck::runAll(QETProject *project)
{
	QVector<Result> results;
	if (!project) return results;
	if (project->unloadedFolioCount()) project->loadFolios();

	QHash<int, int> index;
	for (Kind kind : kinds()) {
		index.insert(int(kind), int(results.size()));
		if (isForkKind(kind)) {
			Result result;
			result.kind = kind;
			results << result;
			continue;
		}
		Result result = run(project, kind);
		rate(result);
		results << result;
	}

	QHash<QUuid, QGraphicsObject *> items;
	for (Diagram *d : project->diagrams()) {
		for (Element *e : d->elements()) items.insert(e->uuid(), e);
		for (Conductor *w : d->content().conductors()) items.insert(w->uuid(), w);
	}
	for (const PlanCheck::Finding &f : PlanCheck::run(project)) {
		Result &result = results[index.value(int(PlanCheck::kindOf(f.rule)))];
		Finding finding;
		finding.severity = f.severity;
		finding.rule = f.rule;
		finding.eplan = f.eplan;
		finding.incomplete = f.incomplete;
		//: %1 is the label of the device, cable or strip, %2 what is wrong with it
		finding.text = f.label.isEmpty() ? f.text : tr("%1: %2").arg(f.label, f.text);
		for (const QUuid &uuid : f.items)
			if (QGraphicsObject *item = items.value(uuid))
				finding.places << placeOf(project, item,
										  f.items.size() == 1 ? f.label : placeText(item));
		if (finding.places.isEmpty()) {
			Place place;
			place.text = f.label;
			place.folio = folioTextOf(project, f.folio);
			finding.places << place;
		}
		result.findings << finding;
	}
		// Two findings about the same parts (a device without a label and
		// without a part number; a report with no partner and no wire) would
		// share their id (CheckSettings::findingId): accepting one would
		// accept the other. The findings of the fork's rules among them get
		// their rule and text into their ids; a finding without a rule keeps
		// its id, so what was accepted stays accepted.
	for (Result &result : results) {
		QHash<QString, QList<int>> by_id;
		for (int i = 0; i < result.findings.size(); ++i)
			by_id[CheckSettings::findingId(result.kind, result.findings.at(i))] << i;
		for (const QList<int> &same : std::as_const(by_id)) {
			if (same.size() < 2) continue;
			for (int i : same) {
				Finding &f = result.findings[i];
				if (!f.rule.isEmpty()) f.ids << QStringLiteral("rule:%1:%2").arg(f.rule, f.text);
			}
		}
	}
	return results;
}

Diagram *ProjectCheck::diagramOf(QETProject *project, const Place &place)
{
	if (!project) return nullptr;
	if (place.item) return DuplicateLabels::diagramOf(place.item);
	if (!place.diagram.isNull()) return project->diagramByUuid(place.diagram);
	if (!place.wires.isEmpty()) {
		QSqlQuery query = project->dataBase()->newQuery();
		query.prepare(QStringLiteral("SELECT diagram_uuid FROM conductor WHERE uuid = :uuid"));
		for (const QUuid &wire : place.wires) {
			query.bindValue(QStringLiteral(":uuid"), wire.toString());
			if (query.exec() && query.next())
				if (Diagram *d = project->diagramByUuid(QUuid(query.value(0).toString())))
					return d;
		}
	}
	return nullptr;
}

QVariantMap ProjectCheck::toVariant(const Result &result, const Finding &finding,
									QETProject *project)
{
	Diagram *diagram = nullptr;
	QString label;
	QStringList uuids;
	for (const Place &place : finding.places) {
		if (!diagram) diagram = diagramOf(project, place);
		if (label.isEmpty()) label = place.text;
		if (auto *e = qobject_cast<Element *>(place.item.data()))
			uuids << e->uuid().toString(QUuid::WithoutBraces);
		else if (auto *w = qobject_cast<Conductor *>(place.item.data()))
			uuids << w->uuid().toString(QUuid::WithoutBraces);
		if (!place.element.isNull())
			uuids << place.element.toString(QUuid::WithoutBraces);
		for (const QUuid &wire : place.wires)
			uuids << wire.toString(QUuid::WithoutBraces);
	}
	QVariantMap m;
	m.insert(QStringLiteral("severity"), severityKey(finding.severity));
	m.insert(QStringLiteral("check"), finding.rule);
	m.insert(QStringLiteral("category"), key(result.kind));
	m.insert(QStringLiteral("categoryTitle"), title(result.kind));
	m.insert(QStringLiteral("eplan"), finding.eplan);
	m.insert(QStringLiteral("folio"), diagram ? project->folioIndex(diagram) : -1);
	m.insert(QStringLiteral("folioTitle"), diagram ? diagram->title() : QString());
	m.insert(QStringLiteral("label"), label);
	m.insert(QStringLiteral("text"), finding.text);
	m.insert(QStringLiteral("items"), uuids);
	m.insert(QStringLiteral("incomplete"), finding.incomplete);
	return m;
}

QVariantList ProjectCheck::toVariantList(const QVector<Result> &results,
										 QETProject *project, int folio)
{
	QVariantList list;
	for (const Result &result : results)
		for (const Finding &finding : result.findings) {
			const QVariantMap m = toVariant(result, finding, project);
			if (folio >= 0 && m.value(QStringLiteral("folio")).toInt() != folio) continue;
			list << m;
		}
	return list;
}

QJsonObject ProjectCheck::toJson(const QVector<Result> &results, QETProject *project)
{
	QJsonArray list;
	for (const QVariant &v : toVariantList(results, project))
		list.append(QJsonObject::fromVariantMap(v.toMap()));
	int n[4];
	const Status verdict = status(results, n);
	const int errors = n[0];
	QJsonObject summary;
	summary[QStringLiteral("errors")] = n[0];
	summary[QStringLiteral("warnings")] = n[1];
	summary[QStringLiteral("infos")] = n[2];
	summary[QStringLiteral("incomplete")] = n[3];
	QJsonObject notes;
	for (const Result &result : results)
		if (!result.note.isEmpty()) notes[key(result.kind)] = result.note;
	QJsonObject root;
	root[QStringLiteral("project")] = project ? project->title() : QString();
	root[QStringLiteral("ok")] = errors == 0;
	root[QStringLiteral("status")] = statusKey(verdict);
	root[QStringLiteral("statusText")] = statusText(verdict);
	root[QStringLiteral("summary")] = summary;
	if (!notes.isEmpty()) root[QStringLiteral("notes")] = notes;
	root[QStringLiteral("findings")] = list;
	return root;
}
