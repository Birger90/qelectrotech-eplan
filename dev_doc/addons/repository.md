# Add-on repositories and packages

## Package

A ZIP file (`.zip` or `.qetaddon`) holding one add-on folder: either
`qet-addon.json` at the top, or one folder with it. Example:

```
labels-1.0.0.zip
└── label-printing/
    ├── qet-addon.json
    ├── main.py
    ├── requirements.txt
    └── labelprint/…
```

Install it with Add-ons > Manage add-ons > "Install from ZIP file…". Newer
versions replace the folder completely. The add-on's data
(`addon-data/<id>`), settings and consent stay. Consent is asked again if
the permissions changed.

## Index

Any https address, or a local file, can be a repository. There is no built-in
provider, and several can be set in Settings > Add-ons.

```json
{
  "indexVersion": 1,
  "addons": [
    {
      "id": "org.qelectrotech.labelprint",
      "name": "Label printing",
      "description": "…",
      "version": "1.0.0",
      "api": "1.0",
      "author": "The QElectroTech Team",
      "license": "GPL-2.0-or-later",
      "platforms": ["linux", "windows", "macos"],
      "url": "labelprint-1.0.0.zip",
      "sha256": "<64 hex>",
      "size": 123456,
      "homepage": "https://…",
      "dependencies": [{"id": "…", "version": ">=1.0"}]
    }
  ]
}
```

`url` can be relative to the index. Entries without `id`, `url`, a valid
`version` or a 64-character `sha256` are left out. The manager lists the
offers, marks updates, installs the missing dependencies from the same
indexes, and installs only when the SHA-256 matches.

A script to make the index of a folder of packages:

```sh
python3 tools/addons/make_index.py pack misc/addons/label-printing dist
python3 tools/addons/make_index.py index dist/*.zip > dist/index.json
```
