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
// Hello world in C++: the smallest native add-on. QElectroTech starts it
// for the command "hello"; it reads the project through the API, says
// what it found and ends. Like misc/addons/hello-world (Python).
#include <qet_addon/client.h>

#include <QCoreApplication>
#include <QFile>
#include <QTextStream>

int main(int argc, char *argv[])
{
	QCoreApplication app(argc, argv);
	qet_addon::Addon addon;
	QString why;
	if (!addon.connectFromEnvironment(&why)) {
		QTextStream(stderr) << why << '\n';
		return 2;
	}
	addon.onCommand(QStringLiteral("hello"), [&addon](const QJsonObject &ctx) {
		const int folios = addon.call(QStringLiteral("folioCount")).toInt();
		int elements = 0;
		for (int i = 0; i < folios; ++i)
			elements += addon.call(QStringLiteral("elementCount"), QJsonArray{i}).toInt();
		QString title = addon.call(QStringLiteral("projectTitle")).toString();
		if (title.isEmpty()) title = ctx.value(QStringLiteral("projectPath")).toString();
		addon.notify(QStringLiteral("Hello from C++! %1 has %2 folios and %3 elements.")
			     .arg(title).arg(folios).arg(elements));
		const QJsonObject result{
			{QStringLiteral("folios"), folios},
			{QStringLiteral("elements"), elements},
			{QStringLiteral("api"), addon.capabilities().value(QStringLiteral("api"))},
			{QStringLiteral("hasFolioCount"), addon.has(QStringLiteral("api:folioCount"))}};
			// for the integration test: where it was asked to write
		const QString out = qEnvironmentVariable("QET_ITEST_OUT");
		if (!out.isEmpty()) {
			QFile f(out + QStringLiteral("/hello-cpp.json"));
			if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(result).toJson());
		}
		return QJsonValue(result);
	});
	return addon.run();
}
