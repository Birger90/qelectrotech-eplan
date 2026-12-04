# Events

A session with the `events` permission subscribes with
`events.subscribe {"events": [...]}`. Subscriptions belong to the
connection and end with it, so a crashed add-on leaves nothing behind.

| Event | data | When |
|---|---|---|
| `project.opened` | `title`, `path` | a project was opened (QETApp::registerProject) |
| `project.closed` | – | a project was closed; an open transaction on it is rolled back first |
| `project.saved` | `path` | QETProject::write() succeeded |
| `project.changed` | `undoIndex`, `text` | the undo stack moved: any change, undo or redo |
| `folio.activated` | `folio`, `folioUuid` | another folio shown |
| `selection.changed` | `folio`, `folioUuid`, `elements` | the selection of a folio changed |
| `element.added` / `element.changed` / `element.removed` | `uuid`, `folio`, `folioUuid` | see below |
| `conductor.added` / `conductor.changed` / `conductor.removed` | `uuid`, `folio`, `folioUuid` | see below |
| `simulation.started` / `simulation.stopped` | – | the simulation dock was started or stopped |
| `settings.changed` | `key`, `value` | a setting of this add-on changed |

Every event also has `name`, `project` (uuid), `time` (UTC) and, when an
add-on's own call caused it, `origin` (its session) and `self: true`.

**Element and conductor events** come from comparing each element's and
conductor's state (folio, position, rotation, label, informations,
properties, ends) before and after a change. This runs 100 ms after the
undo stack moved, and only while someone subscribed to them. They are
right whoever made the change (the user, a script, an add-on, undo), and
cost one pass over the built folios. A folio that is built only now (lazy
folios) is taken as known: its contents are not reported as added.

**No floods, no loops.** Per session, events wait 50 ms and are merged.
The newest `*.changed` of the same thing replaces the older one. At most
500 wait, and the ones beyond that are counted and reported as one
`events.dropped {count}`. An add-on that reacts to an event by changing
the project gets its own `self: true` events back. The SDK passes them on,
and a handler should ignore them (`if ev.get("self"): return`) unless it
needs them.
