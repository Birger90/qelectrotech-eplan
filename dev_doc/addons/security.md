# Security of add-ons

## The short version

An add-on is a program that runs with the user's rights. The permissions
limit what it may ask **QElectroTech** to do. They do not limit what the
program itself can do on the computer. A Python virtual environment is not
a sandbox. Only install add-ons from sources you trust.

## What is limited

| Measure | Effect |
|---|---|
| Off by default | Settings > Add-ons > "Allow add-ons". Until it is on, no channel is opened and nothing is started |
| Consent per add-on | before an add-on first runs, the user sees its permissions and agrees; a new version asking for more is asked again |
| A token per process start | 256 random bits from the system's generator, passed only in the process environment, never written to a file, never logged; revoked when the process ends |
| Local only | `QLocalServer` with `UserAccessOption`: a socket or pipe only the user's account can open, under a random name; nothing listens on the network |
| Hello first | any other first message, a wrong token, or no hello within 10 s closes the connection |
| Permission per call | every project API method has one permission (generated from the header, so no method is forgotten); a method not in the table cannot be called at all |
| Arguments checked | types are checked against the C++ signature; a line is at most 16 MB |
| Undo | every change is an undo step, and transactions are taken back on error, crash, timeout or Cancel |
| Busy | no change while a dialog of QElectroTech is open, or while another add-on holds a transaction |
| ZIP install | every entry name is checked (relative, no `..`, no drive, no backslash), and the whole archive is refused if one is wrong, after a second check of the real path; at most 512 MB and 20 000 files; exactly one valid manifest; unpacked into a temporary folder, moved into place only when complete |
| Repository downloads | only https or local files; an entry without a SHA-256 is never offered; the download is installed only if its SHA-256 matches |
| Entry point | must be inside the add-on folder, links resolved |
| Dependencies | installed only after the user agreed to the exact requirements file, and only into the add-on's own environment |
| Crashes | a separate process: a crash, hang or leak never takes QElectroTech down; services restart at most three times a minute |

## What is not limited

* The add-on process can read and write any file the user can, start
  programs, and use the network, with or without the `files.write` and
  `network` permissions. Those two permissions only cover the API methods
  of QElectroTech that write files or download.
* Another program running as the same user could read the token from the
  add-on's process environment (as it could read the user's files anyway).
* A repository index is trusted for what it offers. The SHA-256 protects
  the download against change on the way, not against a bad index.
  Signatures are not checked yet.
* `pip` runs the packages' own install code. A malicious package can do
  harm then.

Real isolation would need operating-system sandboxing per platform:
Flatpak portals, AppArmor, macOS App Sandbox, Windows AppContainer. That
was not done.
