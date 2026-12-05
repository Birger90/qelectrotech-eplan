# Add-ons for QElectroTech

Add-ons are programs of their own that extend QElectroTech. QElectroTech
starts them, and they talk to it over a local channel. Python is the usual
language, and the Python SDK in `misc/qet-addon-sdk` does the work of
connecting and calling. Native add-ons use the C++ SDK in
`misc/qet-addon-sdk-cpp`. Any other executable that speaks the protocol works
too.

| Document | What it covers |
|---|---|
| [tutorial.md](tutorial.md) | Your first add-on, step by step |
| [manifest.md](manifest.md) | `qet-addon.json`: every key |
| [protocol.md](protocol.md) | The JSON-RPC messages, errors and versioning |
| [api-methods.md](api-methods.md) | The project API methods and their permissions (generated) |
| [ui.md](ui.md) | Menus, tool bars, context menus, dialogs, docks, notifications |
| [events.md](events.md) | Events and how they are merged |
| [capabilities.md](capabilities.md) | API 2.0, `api.capabilities`, extensions of a build, `requires`, running API 1 add-ons |
| [python-runtime.md](python-runtime.md) | Where Python comes from, environments, dependencies (and how KiCad does it) |
| [security.md](security.md) | What the permissions limit, and what they do not |
| [repository.md](repository.md) | The add-on index for repositories, and packaging |
| [../../misc/qet-addon-sdk-cpp/README.md](../../misc/qet-addon-sdk-cpp/README.md) | The C++ SDK for native add-ons |

## Architecture

```
 QElectroTech process                                   add-on processes
 ┌─────────────────────────────────────────────┐        ┌──────────────────────┐
 │ AddonUi ── menus, tool bars, docks, dialogs │        │ main.py (Python SDK)  │
 │    │                                        │  JSON  │  or any executable    │
 │ AddonHost ── QLocalServer ◄─────────────────┼────────┤  one line per message │
 │    │  sessions, tokens, permissions,        │  RPC   └──────────────────────┘
 │    │  transactions, events                  │        ┌──────────────────────┐
 │    ▼                                        │        │ another add-on        │
 │ AddonApi ─► QetScriptApi (project API) ◄────┼─ JS ───┤ LiveServer: MCP server│
 │ AddonRegistry, AddonInstaller, AddonProcess │        └──────────────────────┘
 └─────────────────────────────────────────────┘
```

* **One project API for everyone.** `api.call` calls the methods of
  `QetScriptApi`, the object scripts see as `qet` and the MCP server drives
  through scripts. A method added for scripts is there for add-ons as well.
  Each caller has its own way in: LiveServer with its token for the MCP
  server, the add-on host with one token per add-on process.
* **Out of process.** A crash, a hang or a memory leak in an add-on stays
  in the add-on. QElectroTech links no Python and no add-on code.
* **Undo.** Every change goes through the undo stack. One call is one step.
  A transaction makes several calls one step, and on rollback or on a crash
  it is taken back completely.
* **Nothing changes for users who do not use add-ons.** Settings > Add-ons
  > "Allow add-ons" is off by default, and the host opens nothing until it
  is switched on.

## Source files

| File | Role |
|---|---|
| `sources/addons/addonmanifest.*` | Reading and checking `qet-addon.json`, versions |
| `sources/addons/addonregistry.*` | Installed and developer add-ons, on/off, consent, settings, uninstall |
| `sources/addons/addoninstaller.*` | ZIP install (path checks, SHA-256), repository indexes |
| `sources/addons/addonprocess.*` | Starting processes, Python interpreter and environments, logs |
| `sources/addons/addonhost.*` | The channel, sessions, dispatch, transactions, events, CAD calls |
| `sources/addons/addonapi.*`, `addonapitable.cpp` | Calling `QetScriptApi` by name, permission per method (generated) |
| `sources/addons/addonui.*`, `addonform.*` | Editor integration and dialogs built from descriptions |
| `sources/addons/addonmanagerdialog.*`, `addonsconfigpage.*` | Manager and settings page |
| `sources/addons/addonhooks.*` | The one-line hooks the rest of QElectroTech calls |
| `misc/qet-addon-sdk/` | Python SDK, fake QElectroTech for tests, mesh writers, JSON schema |
| `misc/addons/` | Reference add-ons: hello world, label printing, STEP import |
| `tests/qttest/tst_addon*.cpp`, `tests/addons/` | Unit tests and the integration test |
