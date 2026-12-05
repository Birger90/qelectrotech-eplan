# Reference add-ons

The last two are add-ons of this edition (qelectrotech-eplan): the
STEP import needs its "cad" extension.

| Folder | Kind | Shows |
|---|---|---|
| `hello-world` | action, Python, no dependencies | the smallest add-on: reads the project, notifies |
| `../qet-addon-sdk-cpp/examples/hello-cpp` | action, C++ (native program) | the same with the C++ SDK, `requires` and `api.capabilities` |
| `label-printing` | action, PySide6 + segno (pinned with hashes) | a window of its own, project data only through the public API, PDF/CSV/system printer, marking-software files, M-Print PRO jobs and THM printing (moved out of the core; reads the project through the read-only `query` only), printer backends as modules |
| `step-importer` | action, OCP + numpy (pinned with hashes) | CAD in the add-on, large data by file (glTF), dialogs described for QElectroTech, the cabinet layout's model and layout-view conventions; DIN rail clip and screw holes read from the geometry and written as the layout element's drilling patterns (checked against real Phoenix Contact files and their datasheets: `tests/test_real_step.py`) |

Try them without installing: Add-ons > Manage add-ons > Developer > add
this folder (for the C++ add-on: build it first, see its README).
