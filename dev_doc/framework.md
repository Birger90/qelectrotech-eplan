# The plugin framework edition

This repository (MeKo-Tech/qelectrotech-source-mirror-plugin) is
QElectroTech from upstream with two extensions and nothing else: the
add-on system ([addons/](addons/README.md)) and the program updater
([updater.md](updater.md)). Company functions, importers, simulations
and calculations do not belong here. They come as add-ons, or as
extensions of another edition ([addons/capabilities.md](addons/capabilities.md)).

## Branches

| Branch | Holds | Based on |
|---|---|---|
| `framework/base` | build preparation both need (commit id in a generated header) | upstream `master` |
| `framework/plugins` | the add-on system: one series of commits | `framework/base` |
| `framework/updater` | the program updater: one series of commits | `framework/base` |
| `framework/main` | `framework/plugins` + merge of `framework/updater` + the update source of this edition | – |
| `master` | what is released: `framework/main` once tested | – |

The two series touch different files, apart from three places where both
hook in (`qetdiagrameditor.cpp`, `tests/qttest/CMakeLists.txt`,
`CMakeLists.txt`). Each can go to upstream on its own. The commit that
names this repository as the update source
(`cmake/update_source_default.cmake`) is only on `framework/main`.

## Taking a new upstream

```sh
git fetch up master
git checkout framework/base    && git rebase up/master
git checkout framework/plugins && git rebase framework/base
git checkout framework/updater && git rebase framework/base
git checkout framework/main    && git reset --hard framework/plugins \
  && git merge --no-ff framework/updater \
  && git cherry-pick <commit of cmake/update_source_default.cmake>
# build, ctest (all), then master := framework/main (fast-forward or merge)
```

The series branches are rebased because they are meant for upstream and
must stay a clean set of commits on its current master. `master` is never
rebased: it takes `framework/main` with a merge, so editions that merged it
keep their history. After a rebase, check:

* `python3 tools/addons/gen_api_table.py`: upstream may have added script
  API methods. A new method needs a new minor API version and
  `check_api_compat.py --update` (test `addon_api_compat`).
* `addon_integration`, `tst_addon*`, `tst_updater`, `updater_helper`.

## How another edition takes the framework

An edition (such as stepper-ghost/qelectrotech-eplan) takes the framework
only with git, never by copying files:

```sh
git remote add framework https://github.com/MeKo-Tech/qelectrotech-source-mirror-plugin
git fetch framework
git merge framework/master        # or a tag of it
```

Its own functions stay in its own files and go into the framework through
the extension points:

* API methods only it has: an API extension (`AddonExtensions::registerApi`)
  with its own object and permission table.
* Messages only it has (such as `cad.*`): a message extension
  (`AddonExtensions::registerRpc`) and a permission
  (`AddonExtensions::registerPermission`).
* Its update source: its own `cmake/update_source_default.cmake`.

A change to the framework itself (a bug in `sources/addons`) is made
here, on the series branch, and reaches the edition with its next merge.
