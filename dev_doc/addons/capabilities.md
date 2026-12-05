# API 2.0: capabilities, extensions, API 1 add-ons

## Why

The core API is the script API of QElectroTech (`QetScriptApi`) and the
fixed message set of the protocol ([protocol.md](protocol.md)). Editions of
QElectroTech (an in-house build, a distribution) can add to it without
changing the core. An add-on must find out what the program it runs in
has, and must not start when something it needs is missing.

## Asking: `api.capabilities`

```json
{"api": "2.0", "accepted": ["1.0", "1.1", "1.2", "2.0"], "protocol": 1,
 "methods": ["addConductor", "addElement", …],
 "messages": ["session.hello", "api.call", …],
 "permissions": ["project.read", …, "cad"],
 "events": […], "menus": […],
 "extensions": {
   "cad": {"kind": "messages", "version": "1.0", "prefix": "cad.",
           "permission": "cad", "methods": ["cad.info", …]},
   "org.example.tools": {"kind": "api", "version": "1.3",
           "methods": ["fetchPart", …]}},
 "ids": ["api-version:2.0", "api:addFolio", "cad", "cad@1.0",
         "message:cad.info", "permission:cad", "protocol:1", …],
 "qet": "0.100", "session": {"api": "2.0", "permissions": […]}}
```

`ids` is every capability id of the build:

| Id | Means |
|---|---|
| `api:<method>` | an API method (core or extension) |
| `message:<name>` | a message (protocol or extension) |
| `<extension>`, `<extension>@<version>` | an extension |
| `permission:<id>` | a permission the user can grant |
| `api-version:<x.y>` | an API version add-ons may ask for |
| `protocol:<n>` | the protocol version |

Python: `addon.api.capabilities()`, `addon.api.has("cad@1.0")`.
C++: `addon.capabilities()`, `addon.has(…)`.

## Saying what it needs: `requires`

```json
"requires": ["api:addFolio", "cad@1.0"]
```

Before an add-on is started, QElectroTech compares its `requires` and its
permissions with the build. If something is missing, the add-on is not
started. The add-on manager shows it with the reason, such as "Needs what
this QElectroTech does not have: the extension "cad"". `name@x.y` is met by
that extension at version x.y or later, within the same major version.

## Extensions of a build

An edition registers its extensions at start, before add-ons run
(`sources/addons/addonextensions.h`):

* **API extension** (`AddonExtensions::registerApi`): a `QObject` with
  `Q_INVOKABLE` methods, its own permission table and a factory. Its
  methods are called with `api.call` like core methods. They are listed by
  `api.methods` with `"extension": "<name>"`. A name the core has already
  is refused.
* **Message extension** (`AddonExtensions::registerRpc`): every message
  with a prefix of its own (`cad.`) goes to a function. A prefix of the
  protocol is refused.
* **Permission** (`AddonExtensions::registerPermission`): what the user
  agrees to for the extension.

* **Script API methods of its own**: an edition that added methods to
  `QetScriptApi` lists them in `sources/addons/edition-api.txt` (first
  line: id and version; second line: title; then one method per line).
  `tools/addons/gen_api_table.py` keeps them out of the core table and
  writes `addonapieditiontable.cpp`. The build then registers them as the
  edition's API extension, on the same object. `check_api_compat.py`
  checks only the core.

The core holds no code of any edition. The edition keeps its extension in
its own files and calls the registration once.

## Add-ons written for API 1

API 1 (1.0 to 1.2) was the API of an edition with more methods than the
core. Their names and signatures are kept in `api-history/1.*.txt`. On API
2:

| Case | What happens | Count (API 1.2) |
|---|---|---|
| same method, same signature | called as before | 184 |
| same method, changed signature | adapted by `AddonApiCompat` (`sources/addons/addonapicompat.cpp`) | 3 |
| method not in this build | `-32601`, message names `api:<method>` as missing | 60 |

The three adapted methods:

* `addPanelGrid`: API 1 defaults (rows 0, duct 60 mm) are filled in. Rows
  0 ("as many as fit") does not exist in API 2, so it is refused with a
  message asking for the number of rows.
* `exportPanel3D`: `enclosure` and `doorAngle` are dropped. API 2 draws no
  enclosure, and the result text says so. `false` becomes `"ERROR: …"`.
* `placePanelDevices`: the count becomes the text `"N devices placed"`.

`tools/addons/check_api_compat.py` (test `addon_api_compat`) fails when a
method of API 1 is still here under its name with other parameters or
another result, but has no adapter.

An edition that has the missing methods registers them as an API
extension. API 1 add-ons then find them under their old names. An edition that
still has the API 1 form of a changed method under another name calls
`AddonApiCompat::setReplacement(method, replacement)`. API 1 calls then go
there unchanged, instead of through the adapter.
