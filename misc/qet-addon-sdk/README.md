# qet_addon: Python SDK for QElectroTech add-ons

QElectroTech puts this package on the path of every Python add-on it starts,
so an add-on needs nothing installed to use it.

```python
from qet_addon import Addon
addon = Addon()                      # connects with QET_ADDON_SOCKET / QET_ADDON_TOKEN

@addon.command("hello")
def hello(ctx):
    addon.notify(f"{addon.api.folioCount()} folios")

raise SystemExit(addon.run())
```

| Module | What |
|---|---|
| `addon.py` | `Addon`: commands, events, docks, `api`, transactions, dialogs, settings, CAD |
| `client.py` | the JSON-RPC client (reader thread, requests from QElectroTech) |
| `transport.py` | Unix socket, Windows named pipe |
| `errors.py` | `QetError` and its kinds by code |
| `api.pyi` | types of every project API method (generated) |
| `mesh.py` | writing binary glTF and STL, reading glTF back |
| `testing.py` | `FakeQet`: a stand-in for QElectroTech to test add-ons |
| `schema/qet-addon.schema.json` | JSON schema of the manifest |

Tests: `python3 -m unittest discover -s misc/qet-addon-sdk/tests`.
Documentation: `dev_doc/addons/` (start with `tutorial.md`).
