# Neon Legacy: C++ engine

A from-scratch C++17 open-world engine and game for Neon Legacy, set in Miami. The renderer uses
OpenGL 3.3 core / GLES 3.0, so the same shaders run on desktop and on iPhone. Physics is Bullet 3.25.

## Build, test, run

```sh
cd cpp && mkdir -p build && cd build
cmake -G Ninja .. && ninja          # builds bullet, neon_engine (static lib), neon, neon_tests
ctest --output-on-failure            # or ./neon_tests for per-test output
./neon                               # interactive: WASD move, Shift sprint, Space jump, mouse drag look
```

### Screenshot mode (headless with Xvfb)

```sh
xvfb-run -a -s "-screen 0 1280x720x24" ./neon --shot=portrait,grass,night --out=DIR --size=1280x720 --warm=20
```

| Shot name | What it shows |
|---|---|
| `player`, `player_turn` | Third-person player running, with the camera following |
| `crowd`, `beachcrowd`, `panic` | Crowd AI; `panic` fires a shot, and one pedestrian ragdolls while the rest flee |
| `portrait`, `bodyshot` | Close-ups for checking skin, face, cloth and hair |
| `grass` | Meadow grass at eye level |
| `noon`, `dusk`, `night` | Day/night cycle on the avenue, with street lamps |
| `rain`, `storm`, `rainpark` | Weather: rain streaks, wet roads with puddle ripples, storm sky, wind-bent grass |
| `street`, `beach`, `aerial`, `sandtop`, `avenue` | Free-camera city views |

## Architecture (`src/`)

| Module | Contents |
|---|---|
| `core/` | Math (vec/quat/mat4, RNG), GL function loader, JSON |
| `render/` | Forward HDR renderer:<br>- 3-cascade sun shadows<br>- equirect sky IBL and GGX PBR<br>- fog<br>- up to 16 point lights per frame<br>- half-res SSAO<br>- screen-space reflections<br>- screen-space sun shafts<br>- rain streaks; wet surfaces and rippling puddles<br>- bloom, ACES tone mapping and grading, FXAA<br>- frustum culling of every draw item<br>- shading models: standard, skin, foliage, water, hair, eye, cloth |
| `physics/` | Bullet world: static city collision, sphere sweeps, ground queries; 14-part active ragdoll with PD motors (Euphoria-style animated / stagger / limp modes) |
| `anim/` | 29-bone skeleton, pose solver, analytic two-bone IK |
| `game/` | Humans (below), player controller, orbit camera, the `Game` app |
| `world/` | City built from `Miami.json` (roads, sidewalks, buildings, palms, lamps); `GrassField`; `TimeOfDay`; `Weather` (clear / cloudy / rain / storm, smooth transitions, wetness that soaks in and dries, lightning) |
| `ai/` | Navigation graph (sidewalks, crosswalks, beach and park grids), A*, crowd (spawn and despawn, zones, separation, flee, LOD) |
| `platform/` | X11/GLX desktop shell; `app.h` is the platform-neutral interface for the planned iOS shell |

### Humans

- **Source mesh:** CC0 MakeHuman meshes, baked by `tools/make_human.py`. The hero mesh is about 30k triangles; NPCs are about 12k.
- **Outfits:**
  - streetwear: T-shirt, shorts or jeans, shoes;
  - beachwear: bikinis and board shorts.
- **Body shape:** heavy, thin and muscle blend shapes, mixed on the CPU for each person.
- **Animation:**
  - procedural gait;
  - foot IK on terrain, hand reach and head look-at;
  - Verlet ponytail;
  - spring-driven breast motion;
  - ragdoll on lethal hits.
- **Skin:**
  - pre-integrated-style subsurface scattering (red wraps furthest);
  - warm shadow edges and back-light transmission;
  - two specular lobes;
  - pores at two scales;
  - colour zones (cheeks, nose, ears, lips, eyelids, stubble);
  - baked multi-scale cavity AO in vertex alpha.
- **Cloth:**
  - Charlie sheen;
  - fabric normal maps;
  - procedural folds.
- **Hair:** two shifted Kajiya-Kay highlight lobes.

### Grass (`world/grass.*`)

- **Species:** five instanced plant types: ground cover, tall wild grass, broad blades, seed heads and wildflowers.
- **Placement:** a meadow noise field decides where the grass grows tall.
- **LOD and culling:**
  - two LODs, each with a scale fade so nothing pops;
  - a per-4 m tile cache, and frustum culling per tile.
- **Wind:** gusts travel across the field as waves. Bent blades show their lighter side.
- **Quality settings:** `density`, `nearRadius` and `farRadius` (lower them on weaker GPUs).

## Performance notes

- All city geometry is batched per material and per 160 m chunk, and frustum culled in both the shadow and main passes.
- Crowd LOD:
  - under 25 m: everything runs;
  - 25–70 m: no IK and no secondary motion;
  - over 70 m: animation updated at about 10 Hz.
  - Pedestrians beyond 150 m are recycled.
- Grass rebuilds its instance list each frame from cached tiles. A typical view uploads about 8k near clumps and 2k far clumps (instancing).
- SSAO runs at half resolution with a 4×4 blur. Set `Environment::aoStrength = 0` to disable it.

## Licences

| Component | Licence |
|---|---|
| Bullet Physics | zlib |
| MakeHuman meshes | CC0 |
| Textures in `godot/assets` | CC0 / self-generated |
| Engine code | This repository |

No assets, logos or code from commercial games are used.

## What cannot be done in this environment

| Requested | Status |
|---|---|
| RAGE engine, Euphoria (NaturalMotion) | Proprietary to Rockstar / NaturalMotion and not licensable. Replaced by our own renderer and a Bullet-based active ragdoll that works the same way. |
| Unreal Engine 5 | Needs an Epic account and a download of about 100 GB, and its editor needs a real GPU. This container only has a software rasteriser (llvmpipe). |
| Wwise, Bink Video | Commercial SDKs that need a licence and an account. Audio exists in the Swift app; the C++ engine has no audio module yet. |
| Vulkan / DirectX 12 / Metal backends | The engine uses GLES3 / GL 3.3, which runs on iPhone today. A Metal backend is the next step for iOS performance; DX12 does not exist on iOS. |
| iOS build and TestFlight | Needs macOS with Xcode. GitHub Actions macOS runners are blocked by the account's billing. App Store Connect keys belong only in GitHub Secrets (`ASC_KEY_ID`, `ASC_ISSUER_ID`, `ASC_KEY_P8`, `APPLE_TEAM_ID`). |
| Web build (Emscripten) | Installing emsdk was refused by this session's permission policy; it needs the owner to allow it. |
| Vercel deploy | Needs the owner's Vercel account. |
| Blender, Houdini, Substance | Not installed. Assets are generated procedurally (`tools/`) instead. |
