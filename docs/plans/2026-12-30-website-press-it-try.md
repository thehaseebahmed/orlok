# Press It & Try opens the launcher in the browser

## Goals

- **G1** Remove the "works today" and hero stage show sections from the website.
- **G2** Rephrase "Press It" to "Press It & Try".
- **G3** Pressing it renders a WebAssembly build of Orlok like the desktop app, and the visitor can play with the basic stuff.

## Non-goals

- Upstream's stills, tabbed screenshot strip, or Dax toy.
- A drawn or screenshot fallback for browsers without WebGPU.
- Rebuilding the WebAssembly bundle in the website workflow.

## Change map

| Layer | Status | Goals | Tested at |
|---|---|---|---|
| Website page | changed | G1 G2 G3 | website/tests/site.spec.ts |
| Website live stage and app assets | new | G3 | website/tests/site.spec.ts |
| Web build tool and bundled launcher | changed | G3 | tools/web/check.mjs |
| Website documentation | changed | G1 G2 G3 | website/tests/site.spec.ts |

## Flows

### F1: Visitor presses the key to try the launcher (changed). Test: "pressing the key opens the live launcher"
```mermaid
sequenceDiagram
  actor User
  participant Page as Website page
  participant Stage as Website live stage
  participant Assets as Launcher bundle
  User->>Page: Press "Press it & Try"
  rect rgb(255, 245, 200)
    Page->>Stage: Show the stage and load the driver
    Stage->>Assets: Fetch the Orlok WebAssembly module
    Assets-->>Stage: Draw launcher frames and emit state
  end
  Stage-->>User: Focus the launcher field for typing and keys
```

### F2: Visitor types a sum and chooses a view (changed). Test: "typing a sum answers in the launcher"
```mermaid
sequenceDiagram
  actor User
  participant Stage as Website live stage
  participant Assets as Launcher bundle
  User->>Stage: Type "20% off 150"
  Stage->>Assets: Send text events
  Assets-->>Stage: Present answer frame and state text
  Stage-->>User: Announce the answer and draw it
  User->>Stage: Press a view button
  Stage->>Assets: Send the control mode request
  Assets-->>Stage: Present the selected view
```

## Steps

1. **Remove the Works today and drawn stage sections, and rename the key.** Goals: G1 G2. After: none. Layers: Website page, Website documentation. Check: "the page has no Works today section or drawn demo" passes. It asserts the new key name and the missing sections. It fails before this step. Done.
2. **Build Orlok's WebAssembly bundle and its website app assets.** Goals: G3. After: 1. Layers: Web build tool and bundled launcher, Website live stage and app assets. Check: `tools/web/build.sh` builds the bundle. `node tools/web/check.mjs` passes. Done.
3. **Open the live launcher from the key and let visitors play.** Goals: G3. After: 2. Layers: Website page, Website live stage and app assets. Check: "pressing the key opens the live launcher" passes. "typing a sum answers in the launcher" passes. "the launcher switches views and opens an app window" passes. `npm test` passes at five sizes. Done.

## Decisions

- **The live launcher is the Orlok app itself compiled from `src/`.** Made by the agent, because the request asks for a WebAssembly version of Orlok and upstream does the same.
- **The stage stays hidden until the visitor presses the key.** Made by the agent, because the request ties rendering to the press.
- **The stage shows view buttons, a hint and a WebGPU message.** Made by the agent, because basic play needs a way in and an honest fallback.
- **The drawn demo code, Stageshow copy and React dependencies go.** Made by the agent, because the removed sections were their only callers.
- **Dax stays out of Orlok's catalog.** Made by the agent, because Dax is Switchblade's mascot and not part of Orlok's basic demo.
- **The plan skips the arena.** Made by the agent, because the change adds no public interface and has three steps.
- **The website keeps its own copy of the launcher's page assets.** Made by the agent, because upstream's `site/` files belong to Switchblade and keep their own artwork.

## Risks

- The committed bundle is about 6 MB. GitHub Pages serves it like upstream's bundle.
- Browser tests need WebGPU. Playwright adds SwiftShader Vulkan flags on Linux.
- Rebuilding the bundle needs the pinned Blood toolchain and clang plus wasm-ld.

## Not now

- Upstream's stills, tabbed screenshot strip, storage fallback drawing and Dax toy.
- An automated bundle rebuild in the website workflow.
