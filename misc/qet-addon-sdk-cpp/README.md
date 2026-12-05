# C++ SDK for QElectroTech add-ons

A native add-on is a program of its own. QElectroTech starts it as a
process, like a Python add-on, and it talks to QElectroTech over the local
channel ([protocol](../../dev_doc/addons/protocol.md)). Nothing of it is
linked into QElectroTech: a crash stays in the add-on.

The SDK is one header, `include/qet_addon/client.h`. It needs Qt Core and
Qt Network (`QLocalSocket`), and nothing of QElectroTech.

## The manifest

```json
"runtime": {"type": "executable",
            "entry": {"linux": "hello-cpp", "macos": "hello-cpp", "windows": "hello-cpp.exe"}},
"api": "2.0",
"requires": ["api:folioCount"]
```

## The program

```cpp
QCoreApplication app(argc, argv);
qet_addon::Addon addon;
if (!addon.connectFromEnvironment()) return 2;
addon.onCommand("hello", [&](const QJsonObject &context) {
	const int folios = addon.call("folioCount").toInt();
	addon.notify(QString("%1 folios").arg(folios));
	return QJsonValue(folios);
});
return addon.run();   // one command (action) or until QElectroTech stops it (service)
```

* `call(method, args)`: the project API (`api.call`).
* `client().request(message, params)`: any other message (`transaction.begin`,
  `events.subscribe`, `ui.dialog` …).
* `capabilities()`, `has("api:addFolio")`: what this QElectroTech has
  ([capabilities.md](../../dev_doc/addons/capabilities.md)).
* `client().onEvent(name, fn)`: events, after `events.subscribe`.

## Example

`examples/hello-cpp`: the C++ twin of `misc/addons/hello-world`. Build it
on its own (`cmake -S examples/hello-cpp -B build`), put the program next
to `qet-addon.json`, and add the folder in Add-ons > Manage add-ons >
Developer. The test `addon_integration` builds it and runs it against the
real program.
