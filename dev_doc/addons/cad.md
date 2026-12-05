# CAD add-ons: 3D models and the cabinet layout

## What was there, and what was added

The fork's cabinet layout (`sources/panel/`) already has a 3D view
(`Panel3DWidget`, OpenGL 1.1), a STEP reader (`PanelStep`, Open CASCADE
when built with it), EPLAN `.e3d`, finding models by order number
(`<3D folder>/<manufacturer>/<order>.stp`), layout views from elements
named "… Aufbau", DXF and glTF export, and script methods for surfaces,
rails, ducts and devices. Add-ons use that engine. There is no second one.
Added for add-ons:

* `PanelStep` reads **binary glTF 2.0 (.glb)** (positions, normals,
  indices, node transforms, material base colour) and **STL** (binary and
  text). `PanelMesh` has **per-vertex colours**, and the 3D view draws them.
* A **mesh resolver**: before a model file is meshed, QElectroTech asks
  whether an add-on registered a mesh for it (`cad.registerMesh`), keyed
  by path, size and modification time. A changed STEP file is never shown
  with an old mesh. The STEP file itself is never touched.
* Models are also found as `.glb` or `.stl` (after STEP and `.e3d`).
* The index of layout views can be read again (`ui.reloadCollection`).

## Large data goes by file

JSON is for small things. Geometry is written by the add-on to a file in
the folders `cad.info` names, and only the path goes through the channel:

| Request | Params | Result |
|---|---|---|
| `cad.info` | – | `stepReader` (QElectroTech can read STEP itself), `meshFormats`, `modelDirs`, `userModelDir`, `userCollection`, `meshCache`, `exchange` (a folder per add-on), `addonFormats` (the `cadFormats` all add-ons declared) |
| `cad.registerMesh` | `source`, `mesh` (.glb/.stl) | `{triangles}`. QElectroTech reads the mesh first and refuses an empty or unreadable one |
| `cad.meshInfo` | `path` | `{triangles, colors, min, max, mesh}` as the 3D view would get it |

The SDK writes both formats without dependencies: `qet_addon.mesh.write_glb`
(millimetres, `asset.extras.unit = "mm"`, colours per part) and
`write_stl`.

## What the API gives for cabinets now, and what is planned

| Need | Now | How |
|---|---|---|
| Import STEP, DXF, STL, OBJ, glTF | STEP (QElectroTech and add-ons), STL and glTF (QElectroTech), DXF plates (`readPanelTemplate`, `setSurfaceTemplate`); OBJ only through an add-on that writes .glb | `cad.registerMesh`, script API |
| Register more CAD formats | declared with `contributes.cadFormats` and offered under File > Import; the add-on converts to .glb | manifest |
| Model ↔ article and device | by order number and manufacturer (`manufacturer`, `manufacturer_reference` informations) | `setElementInfo`, `PanelStep::findModel` |
| Position, rotation, coordinate system | kept by the add-on in `<order>.qet3d.json` beside the model; the oriented mesh is what QElectroTech shows | STEP import add-on |
| Mounting surfaces and fixing points | surfaces: `setShapePanel`, `panelReport`, `addPanelGrid`; fixing points: in `.qet3d.json`, and written into the layout element as `<drillingpatterns>` ("Schraubbefestigung", holes from the part's centre), which the layout's drilling patterns read | done in the STEP import add-on (holes found from the geometry, or typed with a diameter) |
| DIN rail mounting | rails and devices on rails: `placePanelDevices`, `placeTerminalStrip`; the add-on measures the TS 35 clip and writes `snap_height_mm`, `middle_offset_mm`, `depth_mm` and a "Hutschiene" pattern (`din_rail="1"`) into the layout element, which `PanelLayout::railSnap` and the 3D view read | done; checked against real Phoenix Contact files and datasheets (`tests/test_real_step.py`); snapping such an element in QElectroTech not yet run |
| Meshes, materials, colours to the viewer | .glb with base colours per part | `cad.registerMesh` |
| 2D views from 3D | the add-on projects the outline and writes the layout element | STEP import add-on |
| Replace and update models | registering again replaces the mesh; a changed STEP file falls back to meshing it until a mesh is registered again | `cad.registerMesh` |
| Cabinet geometry, plates, rails, ducts | `shapePanel`, `panelReport`, `panelDuctFill`, `panelClimate`, `elementGeometry` | script API |
| Export whole assemblies | `exportPanel3D` (glTF), `exportPanelDxf`, `renderPanel3D` | script API |

"Open" means: the data is kept, but QElectroTech does not use it yet. These
are the next steps, and they need placement code in `sources/panel/`.

## Reference add-on: STEP import (`misc/addons/step-importer`)

Open CASCADE in the add-on (OCP 8, without VTK). The steps:

1. The STEP file is read with its colours (XCAF; colours of shapes,
   sub-shapes and assembly parts).
2. Preview: a shaded picture and the outline, in QElectroTech's own dialog.
   The dialog starts in the orientation where a TS 35 clip is found at the
   back (if any) and says what it found (clip, snap height, screw holes).
   The user turns the model in 90° steps until the mounting side is at the
   back. The dialog comes back with new pictures until "Import".
3. The original goes, byte for byte, to
   `<3D folder>/<manufacturer>/<order>.stp`, which is checked by SHA-256.
4. A simplified mesh (chord tolerance 1/200 of the diagonal, or 1/1000 for
   "fine"), oriented so the mounting side is on z = 0 and centred, goes to
   the mesh cache as .glb and is registered for the copy.
5. `<order>.qet3d.json` beside the copy holds the transform, size,
   coordinate system, mounting points and the source's hash. Mounting
   "auto" (default): the TS 35 clip measured on the fine mesh (hooks and
   the floor between them; snap height = floor above the lowest point,
   rail centre between the hook lips) and screw holes (cylindrical faces
   along z, open at the back, Ø 2.4–8.5 mm); or by hand: TS35/TS15 with
   offset and snap height, or screw points with a diameter.
6. The outline seen from the front (rasterised at size/600, at least
   0.1 mm, traced and simplified to 0.15 mm) becomes the element
   "<order> Aufbau" in `<user collection>/3D-Import/<manufacturer>`,
   2.5 units per mm, with `manufacturer_reference`, `width_mm`,
   `height_mm`, `depth_mm`, `snap_height_mm` and `middle_offset_mm` and
   the `<drillingpatterns>`, which is how the cabinet layout finds layout
   views, snaps them on rails and drills their holes.
7. Optionally, the selected device gets the manufacturer and order number,
   as one undo step.

**Tested:** with a STEP file made by Open CASCADE with known sizes and
colours (`tests/make_test_step.py`), unit tests and the integration test
against the built QElectroTech. QElectroTech reads the copied STEP file to
the same size, shows the registered mesh with its colours on the plate,
and finds the layout view at 18 × 90 mm.
**Not tested:** real manufacturer STEP files. None could be downloaded in
this environment, and the user's computer was not connected. To check
them: `python tests/check_real_step.py <files…>`, with the add-on's
environment.
