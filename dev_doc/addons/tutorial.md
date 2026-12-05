# Tutorial: your first add-on

This builds an add-on that numbers the selected devices' comments. It takes
about fifteen minutes. You need QElectroTech with add-ons switched on
(Settings > Add-ons > "Allow add-ons") and Python 3.9 or newer.

## 1. A folder and a manifest

```
my-first-addon/
├── qet-addon.json
└── main.py
```

`qet-addon.json`:

```json
{
  "manifestVersion": 1,
  "id": "org.example.comments",
  "name": "Number comments",
  "author": "You",
  "license": "MIT",
  "version": "0.1.0",
  "api": "1.0",
  "runtime": {"type": "python", "entry": "main.py"},
  "mode": "action",
  "permissions": ["project.read", "project.write", "ui"],
  "commands": [{"id": "number", "title": "Number comments of the selection", "context": "selection",
                "shortcut": "Ctrl+Alt+N"}],
  "contributes": {
    "menus": [{"menu": "edit", "command": "number"}],
    "contextMenus": [{"context": "selection", "command": "number"}]
  }
}
```

Point your editor at `misc/qet-addon-sdk/schema/qet-addon.schema.json` to
get completion and checks.

## 2. The program

```python
from qet_addon import Addon

addon = Addon()


@addon.command("number")
def number(ctx):
    folio, selected = ctx.get("folio"), ctx.get("selection", [])
    if not selected:
        addon.notify("Select some devices first.", "warning")
        return
    start = addon.dialog("Number comments", [
        {"key": "start", "type": "int", "label": "First number", "min": 1, "max": 9999}],
        {"start": 1})
    if start is None:              # cancelled
        return
    # all changes are one undo step; an error undoes them all
    with addon.transaction("number comments"):
        for n, uuid in enumerate(selected, start["start"]):
            label = addon.api.elementLabel(folio, uuid)
            addon.api.setElementInfo(folio, uuid, "comment", f"{n}: {label}")
    addon.notify(f"{len(selected)} comments numbered.")


raise SystemExit(addon.run())
```

`ctx` is what the user was looking at: `project`, `folio`, `folioUuid`,
`selection` (element uuids). `addon.api.<method>` calls the project API.
All methods are listed in [api-methods.md](api-methods.md). Editors get the
types from `qet_addon/api.pyi`.

## 3. Load it without installing: developer mode

Add-ons > Manage add-ons > Developer: tick "Developer mode", then
"Add folder…" and pick `my-first-addon`. It appears in the Installed tab.
Switch it on and agree to its permissions. The command is now in Edit, in
the context menu of a selection, in Add-ons > Number comments, and on
Ctrl+Alt+N. After each change to `main.py`, run the command again: an
action add-on is a new process every time. After a change to the manifest,
press "Reload".

Errors and `addon.log(...)` go to the log shown in the manager, and to
`<data>/addon-logs/<id>.log`.

For automated runs (CI, your own tests), the environment can do the same:
`QET_ADDONS_DEV_PATH=/path/to/addons QET_ENABLE_ADDONS=1 QET_ADDONS_RUN_AT_START=org.example.comments/number qelectrotech project.qet`.

## 4. Test it without QElectroTech

`qet_addon.testing.FakeQet` speaks the protocol and answers with your
functions:

```python
from qet_addon.testing import FakeQet

def test_numbers():
    infos = {}
    def set_info(folio, uuid, key, value):
        infos[uuid] = value
        return True, (lambda: infos.pop(uuid))      # value, and its undo
    api = {"elementLabel": lambda f, u: "-K" + u, "setElementInfo": set_info}
    ui = {"ui.dialog": lambda p: {"accepted": True, "values": {"start": 5}}}
    with FakeQet(api=api, ui=ui) as qet:
        ... # run your command with qet.environment({"command": "number", "folio": 0, "selection": ["1", "2"]})
```

See `misc/qet-addon-sdk/tests/test_sdk.py` and the reference add-ons'
tests.

## 5. A service, events, a dock

With `"mode": "service"`, the add-on starts with QElectroTech and keeps
running. Commands arrive as calls to your handlers:

```python
@addon.on("project.saved")
def saved(ev):
    addon.status(f"saved {ev['data']['path']}", "state")

addon.run()     # handles commands and events until QElectroTech closes
```

That needs `"events": ["project.saved"]` and the permission `events`. A
dock is described in the manifest (`contributes.docks`) and filled with
`addon.dock("panel", values={...})`. The user's changes come back to
`@addon.on_dock("panel")`.

## 6. Dependencies

Write `requirements.txt` with pinned versions and hashes (`pip-compile
--generate-hashes`, or see the label printing add-on), and name it in
`runtime.requirements`. QElectroTech asks the user once, makes the
add-on's own virtual environment, and installs into it.

## 7. Share it

```sh
python3 tools/addons/make_index.py pack my-first-addon dist
python3 tools/addons/make_index.py index dist/*.zip > dist/index.json
```

Users install the ZIP file in the manager, or add the address of your
`index.json` in Settings > Add-ons and install from the Available tab.

## Not in Python?

Any program works. Read `QET_ADDON_SOCKET` and `QET_ADDON_TOKEN`, connect
to the local socket (a named pipe on Windows), send
`{"jsonrpc":"2.0","id":1,"method":"session.hello","params":{"token":"…","protocol":[1]}}`
followed by a newline, and continue as [protocol.md](protocol.md) says. Use
`"runtime": {"type": "executable", "entry": {"linux": "bin/tool", "windows": "bin/tool.exe"}}`.
