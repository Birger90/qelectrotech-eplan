# User interface of add-ons

QElectroTech makes every widget an add-on shows, from what the manifest or
a request describes. It never embeds another process's window. An add-on
that needs more, for example a preview with its own drawing, opens a
window of its own (the label printing add-on uses PySide6), next to
QElectroTech.

## Where commands appear (manifest `contributes`)

| Key | Where | Notes |
|---|---|---|
| `commands[].shortcut` | anywhere in the editor | registered with the shortcut settings as `addon.<id>.<command>`, category "Add-ons" |
| `menus` | the menu named by id, see [manifest.md](manifest.md) | `file/import` and `file/export` are sub-menus "Import with an add-on" and "Export with an add-on" of the File menu |
| `contextMenus` | the folio's context menu | `selection` and `element` only when something is selected |
| `toolbars` | a tool bar of its own | can be shown and hidden like the others |
| `importers` / `exporters` | File > Import/Export with an add-on | QElectroTech asks for the file with the extensions given, and then sends the command with `kind`, `format` and `path` |
| `checks`, `generators`, `simulation`, `devices`, `catalogs` | an entry in `menu` (checks: Project, others: Add-ons) when they name a `command` | the command gets `kind` and `contribution` |
| `docks` | a dock window, listed in the Windows menu | fields and buttons as in dialogs; changes go to a service add-on as `ui.dockChanged` and `ui.dockButton` |
| `statusItems` | a label in the status bar | updated with `ui.status` |
| `settingsPages` | Settings > Add-ons, and Add-ons > Manage > Settings | values are read with `settings.get` |

Every add-on that offers commands also gets a sub-menu in the Add-ons menu.
Add-ons that are off, not agreed to, or broken show nothing.

## Requests (`ui` permission)

| Method | Params | Result |
|---|---|---|
| `ui.notify` | `message`, `level` (info, warning, error), `timeout` ms | true: a note in the lower right corner and in the status bar |
| `ui.status` | `text`, `item` | true |
| `ui.progress` | `id`, `label`, `value`, `maximum` (0: busy), `done` | true: a progress bar in the status bar |
| `ui.message` | `title`, `text`, `level` (info, warning, error, question), `buttons` (`ok`, `cancel`, `yes`, `no`) | the button pressed |
| `ui.dialog` | `title`, `fields`, `values`, `okLabel`, `width` | `{accepted, values}` |
| `ui.chooseFile` | `mode` (open, openMany, save, folder), `title`, `filter`, `path` | list of paths, empty when cancelled |
| `ui.dock` | `dock`, `values`, `fields`?, `buttons`?, `visible`? | the dock's values |
| `ui.openProject` | `path` | true when opened. Nothing is asked (no backup copy question); a project locked by someone else opens read-only |
| `ui.reloadCollection` | – | true: elements an add-on wrote appear, and the cabinet layout finds new layout views |

Dialogs, messages and file choosers are window-modal and answered when the
user closes them. Other requests are answered at once. While a dialog of an
add-on is open, the project can still be changed by add-ons. Dialogs of
QElectroTech itself make writes wait (`Busy`).

## Fields

`{"key": "w", "type": "double", "label": "Width", "default": 25, "min": 1, "max": 500, "unit": "mm", "decimals": 1}`

| type | widget | value |
|---|---|---|
| `string` | line | string |
| `text` | several lines | string |
| `int`, `double` | spin box (`min`, `max`, `unit`, `decimals`) | number |
| `bool` | check box | boolean |
| `choice` | drop-down (`choices`) | string |
| `list` | list, several can be picked (`choices`) | array of strings |
| `file`, `folder` | path with a "…" button (`filter`, `save`) | string |
| `color` | colour button | `#rrggbb` |
| `label` | text only (no key needed) | – |
| `image` | picture: `data` (base64 PNG/JPEG) or `file`; `width` | – (`ui.dock` values replace the picture) |

`readOnly` and `tooltip` work for every field. Field errors (unknown type,
two fields with the same key, a choice without choices) are refused with the
reasons, and no dialog is shown.
