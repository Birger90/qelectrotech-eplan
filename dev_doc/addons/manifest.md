# qet-addon.json

Every add-on folder has a `qet-addon.json`. QElectroTech checks it each
time it reads the add-ons. An add-on with errors is listed in the manager
with the errors and never started. A broken manifest never stops
QElectroTech. Unknown keys are warnings, so newer manifests still load. A
JSON schema for editors is in `misc/qet-addon-sdk/schema/qet-addon.schema.json`.

```json
{
  "manifestVersion": 1,
  "id": "org.example.labels",
  "name": {"en": "Labels", "de": "Etiketten"},
  "description": "…",
  "author": "Example GmbH",
  "license": "GPL-2.0-or-later",
  "version": "1.2.0",
  "api": "2.0",
  "platforms": ["linux", "windows", "macos"],
  "runtime": {"type": "python", "entry": "main.py", "python": ">=3.10", "requirements": "requirements.txt"},
  "mode": "action",
  "dependencies": [{"id": "org.example.base", "version": ">=1.1 <2"}],
  "permissions": ["project.read", "ui", "settings"],
  "icon": "icon.svg",
  "translations": "lang",
  "commands": [{"id": "print", "title": "Print labels…", "tooltip": "…", "icon": "icon.svg",
                "shortcut": "Ctrl+Alt+L", "context": "project"}],
  "contributes": {
    "menus": [{"menu": "labels", "command": "print"}],
    "contextMenus": [{"context": "selection", "command": "print"}],
    "toolbars": [{"id": "labels", "title": "Labels", "commands": ["print"]}],
    "importers": [{"id": "x", "title": "X files", "extensions": ["x"], "command": "import"}],
    "exporters": [{"id": "y", "title": "Y files", "extensions": ["y"], "command": "export"}],
    "cadFormats": [{"id": "step", "title": "STEP", "extensions": ["stp", "step"]}],
    "checks": [{"id": "c", "title": "Check wire colours", "command": "check", "menu": "project"}],
    "generators": [], "simulation": [], "devices": [], "catalogs": [],
    "docks": [{"id": "panel", "title": "…", "area": "right", "fields": [], "buttons": []}],
    "settingsPages": [{"id": "page", "title": "…", "fields": []}],
    "statusItems": [{"id": "state", "text": "…"}]
  },
  "events": ["project.saved"],
  "settings": [{"key": "printer", "type": "choice", "choices": ["PDF", "System"], "default": "PDF"}],
  "repository": {"homepage": "https://…", "index": "https://…/index.json"}
}
```

| Key | Required | Meaning |
|---|---|---|
| `manifestVersion` | yes | `1` |
| `id` | yes | reverse domain name, lower case: `org.example.labels` |
| `name`, `description` | name | text, or an object of texts by language (`en` is the fallback) |
| `author`, `license` | yes | license as an SPDX identifier |
| `version` | yes | dotted numbers; `1.10` is newer than `1.9`; a `-rc1` suffix is ignored for ordering |
| `api` | yes | the API version needed, `"2.0"`: runs on 2.0 or a later 2.x. `"1.0"` to `"1.2"` still run, through the API 1 compatibility ([capabilities.md](capabilities.md)) |
| `requires` | no | capability ids it cannot run without: `"api:addFolio"`, `"cad@1.0"` (an extension, at least that version of the same major). Checked before it is started ([capabilities.md](capabilities.md)) |
| `platforms` | no | `linux`, `windows`, `macos`; default all |
| `runtime.type` | yes | `python` or `executable` |
| `runtime.entry` | yes | a file inside the folder; for an executable it can be an object by platform `{"windows": "bin/x.exe", "linux": "bin/x"}` |
| `runtime.args` | no | extra arguments |
| `runtime.python` | no | Python version needed, informative |
| `runtime.requirements` | no | pip requirements file, installed into the add-on's own environment after the user agreed ([python-runtime.md](python-runtime.md)) |
| `mode` | no | `action` (default): started for one command, ends after it. `service`: started with QElectroTech (or when switched on), gets commands and events, and is restarted after a crash at most three times a minute |
| `dependencies` | no | other add-ons, with version requirements (`>=`, `>`, `<=`, `<`, `=`) |
| `permissions` | no | `project.read`, `project.write`, `files.write`, `network`, `ui`, `events`, `settings` ([security.md](security.md)), or a permission an extension of the build adds (such as `cad`): an add-on asking for one this build lacks is not started |
| `icon`, `translations` | no | paths inside the folder |
| `commands` | no | id (`[a-z0-9_.-]`), title, tooltip, icon (path or `builtin:<theme icon>`), default shortcut (the user can change it in the shortcut settings), context: `always`, `project`, `canvas`, `selection`, `element`, `conductor` |
| `contributes` | no | where the commands appear, see [ui.md](ui.md) |
| `events` | no | events the add-on uses; needs `events` |
| `settings` | no | fields (as in dialogs) the user sets under Add-ons > Manage > Settings |
| `repository` | no | informative |

Paths in the manifest must stay inside the add-on folder: no absolute paths,
no `..`, no drive letters, no backslashes. When QElectroTech starts the
entry point, it checks the real path again, with links resolved.

## Menu ids

`file`, `file/import`, `file/export`, `edit`, `project`, `numbering`,
`lists`, `display`, `cabinet`, `labels`, `part-import`, `settings`,
`windows`, `help`, `addons`.

## Consent

The user agrees to an add-on's permissions before it runs. What they
agreed to is stored as a digest of the id, the permissions and the entry
point (`AddonManifest::consentDigest()`). A new version that asks for more
permissions, or changes its entry point, is asked about again.
