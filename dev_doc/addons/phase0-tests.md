# Phase 0: the known test failures

Investigated 5.12.2026 on branch `phase0/cabinet`.

| Test | Cause | Fixed upstream? | State |
|---|---|---|---|
| `tst_checksettings` (6 rows of `findingIdsLast`) | Two findings of the fork's plan check about the same parts (device without label and without part number; folio report without partner and without wire) got one id, so accepting one accepted both. | The test is upstream's; the findings come from `sources/plancheck` (fork only). | Fixed: findings of a rule that share an id get rule and text into it; findings without a rule keep their id. |
| `tst_pdfreproducible::sameBytesInAnyFolder` | The fork's bookmarks were an incremental update: a second `startxref`. Upstream fixed the same symptom for its link rewrite (527b0f3b2, #1178); the fork had that fix, its own bookmark code not. | Partly (upstream's own code). | Fixed: bookmarks written into the file with one xref table. `qpdf --check` clean. |
| `tst_pdfjumpmark::pdfAHasNoFrames` (fork test) | Looked for any `/Next`; the bookmarks have `/Next` as the link to the next bookmark. | - | Fixed: the test looks for an action after a jump (`/Next [`, `/Next <<`). |
| `tst_selectionpanelheight::keepsUserHeight` | Only with the fork's function templates dock in the same dock area: the properties panel comes back 464 instead of 455 px. With that dock hidden the test passes. Tried: a second `resizeDocks` pass, later pass, leaving unchanged docks out, a smaller minimum of the dock: no change. | No (upstream has no function templates dock). | **Open.** Cause found, not fixed. |
| WSCAD `test_kasten_umbruch_und_kuerzen` | `eplan_grafik` read `C:\Windows\Fonts\tahoma.ttf` without a fallback. | Yes: upstream's `eplan_grafik` estimates the widths without the font. | Fixed: the same fallback. |
| Cabinet `sameLengthAfterReopening` (expected failure) | Profiles, cut-outs and keep-outs in the scene's order, a device order that was not strict, lengths differing by hundredths after the rounding of saved positions. Upstream's own fix (46a89a60a) was already in. | The part upstream has. | Fixed; expected failure removed; new test without ducts. |

Environment:

- 13 tests aborted under `xvfb-run`: Qt's xcb plugin needs the system
  package `libxcb-cursor0`, which is not installed here (not installed:
  installing software needs your approval). These tests need no display;
  every test that sets no platform now gets `offscreen`.
- 3 (then 3 more) test programs lost their execute bit: my helper loop
  stripped debug info while `ld` was still writing them. Build tooling of
  this session, not of the project; the loop now waits until the link is
  recorded and 90 s old.

Add-on API 1.0, 1.1, 1.2: `dev_doc/addons/api-history/` keeps each
version's method list; `addon_api_compat` checks that all 242 / 243 /
247 methods are still there unchanged, `tst_addonmanifest` that an add-on
asking for each version runs, the integration test runs add-ons asking
for 1.0 and 1.2.
