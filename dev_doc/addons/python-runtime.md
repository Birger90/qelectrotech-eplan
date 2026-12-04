# Python for add-ons

## How KiCad does it (checked December 2026)

KiCad 9 and 10 run plugins that use the new IPC API as separate processes.
On Windows and macOS, KiCad ships its own Python interpreter and uses it
unless the user picks another one. On Linux, it uses the first Python on
the PATH. In the background, KiCad creates a virtual environment per plugin
with that interpreter, installs the plugin's declared dependencies into it,
and keeps it in `${KICAD_CACHE_HOME}/python-environments/<plugin
identifier>`. A context menu can recreate it. The plugin process gets
`KICAD_API_SOCKET` and `KICAD_API_TOKEN`.
Source: https://dev-docs.kicad.org/en/apis-and-binding/ipc-api/for-addon-developers/

## What QElectroTech does

The same model, with the differences below.

1. **Interpreter**, first found wins:
   1. Settings > Add-ons > "Python 3 for add-ons" (`addons/python`);
   2. a Python beside the program: `<program>/python/python.exe` (Windows),
      `<program>/python/bin/python3` or `../Resources/python/bin/python3`
      (Linux, macOS);
   3. `python3`, `python`, and on Windows `py -3` on the PATH. The Microsoft
      Store stub (`WindowsApps\python.exe`) is skipped;
   4. last, the **embeddable Python the Windows package already ships** for
      the MCP server and the import tools (`<program>/mcp/python`,
      `.github/workflows/windows-build.yml`). It runs add-ons without
      requirements. It has no `venv` and no `pip`, so QElectroTech checks
      for them (`import venv, ensurepip`) before it makes an environment,
      and otherwise says to install Python.
2. **Environment per add-on**, only when the add-on has a requirements
   file: `<cache>/addons/python-environments/<id>`, made with
   `python -m venv --clear`, and then `pip install -r <requirements>`.
   It is ready when the file `.qet-ready` exists. Add-ons never share an
   environment. "Recreate Python environment" in the manager makes it anew.
3. **Consent before installing**: the user sees the requirements file and
   agrees. The agreement is stored with the file's SHA-256, so a changed
   file is asked about again.
4. **Reproducible**: the reference add-ons pin every package with `==` and
   list the SHA-256 of every file PyPI has for that release. pip then
   installs exactly those files or nothing (hash-checking mode).
5. **The SDK needs no installation**: QElectroTech puts its own copy
   (`share/qelectrotech/addon-sdk`, or the source tree when run from a
   build folder, or `QET_ADDON_SDK`) and the add-on folder on `sys.path`,
   from the command line (`python -u -c "<bootstrap>" main.py <sdk> <folder>`),
   because the embeddable Python ignores `PYTHONPATH`. It also sets
   `PYTHONPATH` for child processes.
6. An add-on without requirements runs with the interpreter directly.

## What is not done yet

* **No full Python is shipped.** On Windows the embeddable one (above) is
  there, which is enough for add-ons without packages. The lookup for a full
  `<program>/python` is there, but no installer puts one there yet. On
  Linux, Python is part of the system. On macOS, and on Windows for add-ons
  with packages, users must install Python or set its path. A portable CPython per platform
  (for example the python-build-standalone builds that uv uses) would be
  the way to ship one, as KiCad ships its own. That is a packaging task
  (`QET_DEPLOY_QT` step, MSI, DMG), and it was not done here.
* pip needs the network the first time. Offline installs from a wheel
  folder (`pip install --no-index --find-links`) are not offered in the UI.
* Tested on Linux only. The Windows paths (named pipe transport in the SDK,
  `Scripts\python.exe`, `py -3`) are written from the Python and Qt
  documentation and are **not tested**.
