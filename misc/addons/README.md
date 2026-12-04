# Reference add-ons

| Folder | Kind | Shows |
|---|---|---|
| `hello-world` | action, no dependencies | the smallest add-on: reads the project, notifies |
| `label-printing` | action, PySide6 + segno (pinned with hashes) | a window of its own, project data only through the public API, PDF/CSV/system printer, marking-software files through `exportMarking`, printer backends as modules |
| `step-importer` | action, OCP + numpy (pinned with hashes) | CAD in the add-on, large data by file (glTF), dialogs described for QElectroTech, the cabinet layout's model and layout-view conventions |

Try them without installing: Add-ons > Manage add-ons > Developer > add
this folder. Each has its tests in `tests/` (run with the add-on's own
Python environment, which QElectroTech makes in
`<cache>/addons/python-environments/<id>`).
