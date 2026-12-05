# Add-on protocol, version 1

## Transport

* A `QLocalServer` with a random name, started when add-ons are allowed. On
  Linux and macOS it is a Unix socket, and on Windows a named pipe.
  `QLocalServer::UserAccessOption` restricts it to the user's own account.
  Nothing listens on the network.
* QElectroTech passes the full name to each process it starts in
  `QET_ADDON_SOCKET`, together with:

  | Variable | Value |
  |---|---|
  | `QET_ADDON_TOKEN` | 64 hex characters, new for every process start |
  | `QET_ADDON_ID` | the add-on id |
  | `QET_API_VERSION` | `1.0` |
  | `QET_ADDON_DATA` | a folder of its own for files (`<data>/addon-data/<id>`) |
  | `QET_ADDON_FOLDER` | where the add-on is installed |
  | `QET_ADDON_INVOCATION` | action add-ons only: the command and its context, JSON |

* Messages are [JSON-RPC 2.0](https://www.jsonrpc.org/specification),
  one compact UTF-8 object per line (`\n`). A line can be at most 16 MB.
  Larger data goes as a file, and only its path is sent (see [cad.md](cad.md)).
* Both sides send requests: the add-on calls QElectroTech, and QElectroTech
  sends a service add-on `command.invoke`, `ui.dockChanged` and
  `ui.dockButton` requests, and `event` notifications.

## Session

The first message must be `session.hello`. Anything else closes the
connection. So does a wrong token, or no hello within 10 s.

```json
{"jsonrpc":"2.0","id":1,"method":"session.hello",
 "params":{"token":"…","protocol":[1],"api":"2.0","client":{"name":"my add-on"}}}
```
Answer: `{"protocol":1,"api":"2.0","accepted":["1.0","1.1","1.2","2.0"],"qet":"<version>","session":3,"addon":"org.example.x","permissions":[…],"platform":"linux"}`.

`protocol` lists the protocol versions the client speaks, and `api` the API
version it needs; without `api` the session speaks the version the
manifest names. The API is versioned *major.minor*. A minor version only
adds things. An add-on needing 2.0 runs on 2.0 or a later 2.x. Add-ons
written for API 1 (1.0 to 1.2) still run: their calls go through the API 1
compatibility ([capabilities.md](capabilities.md)). A session can hold several connections at once: each process start
gets one token, and every connection that presents it is that add-on.

`session.bye` closes it. When the process ends, all its connections are
closed, an open transaction is rolled back, and its event subscriptions are
dropped.

## Methods called by add-ons

| Method | Params | Result | Permission |
|---|---|---|---|
| `api.version` | – | `{api, protocol, qet}` | – |
| `api.methods` | – | list of `{name, permission, params:[{name,type}], returns, extension?}` | – |
| `api.capabilities` | – | `{api, accepted, protocol, methods, messages, permissions, events, menus, extensions, ids, qet, session}` ([capabilities.md](capabilities.md)) | – |
| `api.call` | `{method, args:[…], project?}` | the method's value | per method |
| `api.batch` | `{calls:[{method,args}], atomic=true, title?, project?}` | list of values | per method |
| `project.list` | – | `[{id, title, path, current, readOnly, modified, folios}]` | project.read |
| `project.current` | – | one of those, or null | project.read |
| `context.get` | – | `{project, folio, folioUuid, selection:[uuids]}` | – |
| `transaction.begin` | `{title, project?}` | `{transaction, project}` | project.write |
| `transaction.commit` / `transaction.rollback` | – | `{transaction, committed, changes}` | – |
| `events.subscribe` / `events.unsubscribe` | `{events:[…]}` | subscriptions | events |
| `settings.get` | `{key?}` | value, or all values | settings |
| `settings.set` | `{key, value}` | true | settings |
| `log.write` | `{level, message}` | true | – |
| `ui.notify`, `ui.status`, `ui.progress`, `ui.message`, `ui.dialog`, `ui.chooseFile`, `ui.dock`, `ui.openProject`, `ui.reloadCollection` | see [ui.md](ui.md) | | ui |
| messages of an extension of the build (such as `cad.*`) | see `api.capabilities` | | the extension's |

`project` is a project's uuid as `project.list` gives it. Without it, the
call goes to the project on screen. Elements, conductors, texts and folios
are named by their uuid strings (folios also by index), never by a pointer
or an address.

### Arguments

`args` must match the C++ parameter types: string, integer (a JSON number
without a fraction), number, boolean, an array of strings, an array, or an
object. A string where a number is expected is an error
(`-32602`), never a silent 0. Trailing parameters that have defaults can be
left out. Overloads are chosen by the number of arguments.

### Undo, transactions, busy

* Each `api.call` that changes the project is one undo step, named
  "Add-on <name>: <method>". If it changed nothing, no step is left.
  `undo` and `redo` move along the stack themselves.
* A transaction makes all its calls one step. `transaction.rollback`, an
  error in an atomic `api.batch`, the add-on's process ending, two minutes
  without a call, or the user pressing Cancel all undo the whole step, and
  nothing of it stays on the redo side either. While a transaction is
  open, the editor shows a window-modal progress box, so the user's own
  edits cannot slip into it. Undo and redo are refused inside a
  transaction.
* Changes are refused with `-32003 Busy` while another add-on has a
  transaction on the same project, or while a dialog of QElectroTech is
  open (the error names the dialog). Reads are never refused that way.
* Only what goes through the undo stack is undone. Files written by
  `export*` methods stay, and so do downloads.
* Everything runs on QElectroTech's main thread, one message at a time,
  after the socket handler returned. There is no locking to think about,
  and a slow method blocks the editor for its duration.

## Requests sent to service add-ons

| Method | Params | Expected result |
|---|---|---|
| `command.invoke` | the command id in `command`, plus the context (`project`, `folio`, `folioUuid`, `selection`, and for importers and exporters `kind`, `format`, `path`) | anything, or an error |
| `ui.dockChanged` | `{dock, key, value}` | ignored |
| `ui.dockButton` | `{dock, button}` | ignored |

An action add-on gets the same context in `QET_ADDON_INVOCATION`, and ends
when it is done.

## Notifications sent to add-ons

`{"method":"event","params":{"name":…, "data":{…}, "project":…, "time":…, "origin":<session>, "self":true}}`
(see [events.md](events.md)). Also `transaction.aborted {transaction, reason}`
and `events.dropped {count}`.

## Errors

| Code | Meaning |
|---|---|
| -32700 | not JSON |
| -32600 | not a valid request (wrong `jsonrpc`, second hello, nested transaction) |
| -32601 | no such method; for an add-on of API 1, a method of API 1 this build lacks (the message names `api:<method>`) |
| -32602 | wrong arguments |
| -32603 | internal error, or the connection went away |
| -32001 | not authenticated (no hello, wrong token): the connection is closed |
| -32002 | permission missing |
| -32003 | busy (see above) |
| -32004 | no project (none open, or no such id) |
| -32005 | no transaction open |
| -32006 | the call failed (read-only project, method failed) |
| -32007 | protocol or API version not supported |
| -32008 | overloaded (reserved) |
