# rigProject

![preview](examples/document/img/preview.png)

Host **project** session and `.rig` **document** IO, plus Contract `rig.*` import (`ContractImport.h`). Envelope PODs (`CProject`, `CPage`, `FaceInsets`) live in **rigProjectComponent**.

## Pages

Header-only: register **rigProject**, `#include "rig/pages.h"`, call `makePage`:

```cpp
#include "rig/pages.h"
#include "rig/sketch.h"

rig::makePage(520.f, 380.f); // CPage + board + paper plate
rig::setFill(0.2f, 0.7f, 1.f);
rig::circle(260.f, 190.f, 40.f); // parents to currentPage
rig::setPage(0);                 // placement only; view stays
// view: rig::focusPage(0);

// update - design-space view + pointer (central dock * design/fb)
rig::pollPageNav(nav);
rig::setPageLayout(rig::PageLayout::Single); // or Stack
// window (needs rigDocumentShell + rigImGui):
#include "PagesWindow.h"
wm->createWindow<rig::PagesWindow>();
```

Pages sit under each other on a board group, centered in the view. Drag pans; wheel zooms toward the cursor. **Scroll** shows the stack; **One page** hides the rest. The Pages panel lives on **rigDocumentShell**. PDF emit is **rigPdfWrite**.

## Lingo: document vs project

- **Document** = portable Contract JSON (`entities[].components` with `rig.*` schema ids). On disk that is a `.rig` file, or a `.rigz` ZIP when sidecar files travel with it. What RigViewer presents and RigPlayer plays.
- **Project** = the host-side working envelope (`CProject` / `CPage`) inside a RigKit host session. **rigProjectComponent** holds those fields. This pack loads and saves them.

Contract JSON is the only document dialect: what this pack writes is what RigViewer reads. `tools/contract_smoke` ("save is readable by Contract import") holds that seam shut.

## Package (`.rigz`)

A small document is one `.rig` file. When files travel with it, the Contract package is **`.rigz`**: a ZIP whose archive root holds exactly one `.rig`, beside a `data/` folder. `data/` holds the sidecars, and those files may themselves be `.rig` documents. `rig.media.asset_ref` paths are relative to `data/`. Unzipped, the same layout is the root `.rig` next to a sibling `data/`.

`openPackage` / `writeRigz` read and write that ZIP. `requestSave` / `requestLoad` still read and write the JSON file. `setFileExtension` only changes the loose-file suffix. [Interchange](https://github.com/rigkid/RigWorks/blob/main/docs/interchange.md#package).

## Serialize (`.rig` document)

- Root shape: `{ "rig": "<contract version>", "document": {...}, "entities": [...] }`
- Entity shape: `{ "id": "e12", "components": { "rig.spatial.transform": {...} } }` - the name rides in `rig.meta.named`
- Every codec carries a schema id: `rig.*` where the Contract defines the shape, `x.<vendor>.*` for host-only data. Registration refuses a codec without one, so nothing reaches a file unlabelled.
- **This pack walks `MEcs::serializers()` and writes the document.** The registry lives on the host (`src/ecs/`). Floor sketch codecs file from **rigSystems**; 3D scene from **rig3D**; UI from **rigGui**; paint from **rigColorspace**. Domain codecs file from the code pack that fulfills the POD (**rigManifold**, **rigAudio**, ...). Data packs announce the type; they do not own the JSON. Use `project::addSerializer(ecs->serializers(), ...)` from the code pack's `setup()`.
- Skips: Selection (session), Canvas/Texture (non-portable), document metadata entity in `entities[]`
- Optional root extension writer/reader for domain envelopes (e.g. plotter)

### File extension

Default is **`.rig`**. Apps can switch without changing the JSON shape:

```cpp
doc->setFileExtension("rig");     // default
doc->setFileExtension("rigdoc");  // longer form
doc->requestSave(doc->documentPath(AppPaths::getDataDir() + "/show"));
doc->requestLoad(AppPaths::getDataDir() + "/show"); // appends preferred ext if missing
```

Paths that already include a suffix (`.rig`, `.rigdoc`, `.json`, etc.) are left alone.

## Contract import (`rig.*` JSON)

Reads [RigWorks](https://github.com/rigkid/RigWorks) documents from any host, including the ones this pack writes.

```cpp
#include "ContractImport.h"

// Import walks ecs.serializers(), the same codec table .rig save uses.
auto result = rigkit::project::importContractJson(*ecs, jsonText, path);
if (!result.ok) { /* result.error */ }
```

Known schema keys come from `ecs.serializers().hasSchema` (plus a small structural set). Relationship remaps by Contract document id (not `eN` handles). `CUiPanel` / `CUiGroup` / `CUiControl` / `CUiAction` write onto those entities when **rigGui** codecs are registered; report rows list what arrived. `rig.media.code`, paint.solid present fallback, and material albedo fallback stay special-cased when those codecs are absent.

## Build Example

```bash
cmake -S examples/document -B examples/document/build
cmake --build examples/document/build --target example-document
```

## Style

Format first-party `src/` and `examples/` with clang-format before commit (never `third_party/`).

```bash
./tools/format.sh
./tools/install-hooks.sh    # once per clone - pre-commit formats staged C/C++
```

Hooks only look for `clang-format` on PATH and warn, without formatting, when it is missing. Put it on PATH:

- **Windows:** install [LLVM](https://github.com/llvm/llvm-project/releases) (enable "Add LLVM to the system PATH"), or `winget install LLVM.LLVM`, then open a new shell. Confirm: `clang-format --version`.
- **macOS:** `brew install clang-format`
- **Linux:** `sudo apt install clang-format`

From a RigKit host checkout, `./tools/install-hooks.sh` wires every pack repo. Full policy: [RigKit packs Style](https://github.com/rigkid/RigKit/blob/main/packs/README.md#style).

[API/docs](https://rigkid.github.io/rigProject/)
