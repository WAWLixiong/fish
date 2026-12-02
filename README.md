# 生态鱼缸 · Ecological Aquarium (HarmonyOS)

**License:** [Apache License 2.0](LICENSE) · **Platform:** HarmonyOS (ArkTS + NDK)

A living, fully procedural aquarium for HarmonyOS, rendered in real time with
**XComponent + NDK + OpenGL ES 3.0**. Every fish, plant, rock, bubble and light
shaft is generated in code at startup — there are no image assets, so the scene
stays crisp on any screen and the HAP stays small.

```
Tap the water   → drop food where you tapped; the school converges on it
Feed button     → scatter food at a random spot
Day / Night     → smoothly cross-fades lighting, caustics and plankton glow
```

## Highlights

- **Native render thread** – EGL surface + GL context are created on a dedicated
  thread, decoupled from the ArkUI main thread. Surface recreation (rotation,
  app resume) is handled via a generation counter.
- **3D boids** – Reynolds flocking (separation / alignment / cohesion) with
  wander, tank bounds, obstacle avoidance, and hunger-driven food seeking.
- **6 species** with distinct size, speed, body proportions, swim depth and
  colour patterns: neon tetra, guppy, goldfish, angelfish, corydoras and
  clownfish. Fish lighting is wrapped (light spills past the terminator),
  thin fins and bellies transmit light from behind, the eyes carry a
  view-dependent cornea catchlight, and a thin-film sheen slides from silver
  through cyan to violet as the body turns — strongest on the tetras, whose
  school shimmers in unison.
- **Landscape-first** – the ability is locked to landscape; the tank, scenery and
  fish bounds widen with the screen, while the HUD compacts for short viewports.
- **Procedural scene** – faceted sand floor, rocks, swaying plants, branching
  corals, the soft anemone host, rising bubbles, drifting plankton, sinking marine
  snow and sinking food pellets.
- **Sea-anemone host & clownfish** – a deep magenta anemone with a low fleshy
  mound and a crown of fanned tentacles sits on the left of the sand. The crown
  is built as its own animated mesh: each tentacle bends about its root, sways on
  two slow incommensurate waves and loops at the tip, and its *tips curl toward
  the three clownfish* wherever they are. Three clownfish keep seeded sub-homes
  around the crown, so the trio spreads through the tentacles and visibly
  brushes them aside, with the nearest fingers closing over the fish instead of
  the fish hovering above a static prop.
- **Ground life** – one half-size crab patrols the whole sand flat, sweeping
  left/right while also wandering from the near glass to the far sand (with a
  subtle near-large / far-small scale cue and depth haze), and steering around an
  elliptical exclusion zone so it never walks through the clownfish anemone. Its
  carapace is a single closed, tapered dome with a hard rim, a lateral spine on
  each shoulder, a serrated comb of brow teeth and a scatter of low warts, and a
  three-dimensional value-noise bump / albedo / speckle pass gives the shell a
  granular, matte crust instead of a moulded-plastic highlight. Its eight legs
  are jointed three-segment limbs with knuckles and pointed dactyls, and each
  claw is an arm, a palm and a fixed/movable pair of fingers that actually open.
  Two small shrimp trace looping paths among the plants, and two tinted starfish
  rest on the floor, all with per-limb animation driven in the vertex shader.
- **School fission** – the neon-tetra school periodically opens into two lobes:
  the fish are sorted along x into two groups, cohesion and alignment are
  suspended across the split line while separation is kept, and a group-level
  damped spring pulls the lobes apart. The split ramps in over ~3 s, holds ~7 s
  and closes over ~4 s on a randomized 9–18 s cycle, so the reservoir of
  shimmering fish visibly tears and rejoins.
- **Near-lens framing** – a few out-of-focus dark fronds rise from the lower
  corners, softened on both sides and breathing slowly, to give the tank a
  foreground depth layer without covering the anemone, crab or sand.
- **Visiting giants** – every 20–34 seconds a huge fish drifts far behind the
  reef, deep in the haze. It is never lit: only a soft silhouette is drawn, and
  it is smeared with a tight 41-tap camera-plane kernel so the far body keeps a
  readable fish outline instead of collapsing into a round stain. A faint
  scattering rim traces the edge and a whisper of internal form runs down the
  body, while the opacity breathes in and out so the shape surfaces and
  dissolves (a pale apparition at night). At that distance it reads as something
  enormous passing outside the exhibit rather than a foreground prop.
- **Giant manta ray** – a much larger ray circles the upper water on a slow,
  gently climbing ellipse. Its roll is aimed at the camera rather than pinned to
  a constant bank: because the wing plane always contains the travel direction,
  the sheet would otherwise go exactly edge-on as the ray turns toward or away
  at the left and right ends of the lap, and the whole animal would blink out.
  Blending the natural cruise bank with the view direction projected into the
  wing plane keeps the membrane presented at an angle all the way around, while
  the wing membrane beats in the vertex shader
  (normals are rebuilt from the deformed surface, so the flap shades as it
  moves). Cephalic fins and the whip tail grow out of the body, the back carries
  a charcoal mottled pattern with a pale leading edge, and light reaches it only
  as a broad slow wash — a crisp caustic net on the underside looked like a
  projected lamp. Because the membrane is a thin sheet, the underside carries a
  baked-in form of its own — a lit ridge down the body, a fall-off toward the
  tips, a darker trailing edge and a little skin grain — so even a head-on pass
  reads as a curved animal instead of a flat kite. Its silhouette tracks the ray
  across the open sand as a soft, feathered pool.
- **4× MSAA, cast shadows** – the scene renders into a 4× multisampled target
  that resolves into the post chain (falling back to single-sample when
  unsupported). Fish, crab and shrimp render depth-only into a 1536²
  directional shadow map; the sand samples it with 3×3 PCF, so they cast real
  silhouettes that follow their swim wiggle and bank. Soft elliptical contact
  blobs remain under the anemone, coral clusters, starfish and the giant
  ray.
- **Sunlight caustics** – two layers of animated caustic networks are projected
  onto the sand, rocks, coral, anemone, plants, critters and fish, while a
  surface caustic band and volumetric shafts drift through the water. The floor
  uses large, sparse cells so it reads as a few moving sheets of light rather
  than dense mesh, and the surface band is broadened to feel more atmospheric.
- **Height fog** – the resolved depth buffer is a sampled texture, so the
  composite rebuilds a world position per pixel and integrates an exponential
  height fog analytically along the view ray. Density is highest at the sand and
  falls off with a 2.4 m scale height, and a near ramp keeps the first few metres
  crisp: the far sand sinks into the water colour, the low band thickens into a
  soft haze bank while the upper water stays clear, and the sand/water horizon no
  longer shows a seam.
- **Contact occlusion** – a quarter-resolution screen-space AO pass reads the
  resolved depth, extrapolates a local surface plane from its slope and counts
  nearby depth taps in front of that plane. Flat sand stays clean no matter how
  obliquely it is seen, while rock bases, coral forks, the anemone mound and the
  plant clusters pick up soft grounding. The result is upsampled with a
  depth-weighted 4-tap filter (the tap depths ride in the AO texture's alpha, so
  the upsample costs no extra depth fetches) and the pass refreshes on alternate
  frames, which keeps it off the 60 fps critical path.
- **Light shafts** – a quarter-resolution pass evaluates a beam field that is
  constant along the sun direction, so the columns converge toward the surface
  light instead of sitting flat on the screen. Coverage is continuous in
  distance rather than gated by a water/geometry test: nearby geometry dims the
  columns (so fish, manta, plants and rock still cut them), the fade widens far
  enough that the distant sand joins open water without a seam, and the wash
  thins as the sampled point reaches the bed. That avoids the horizontal steps a
  binary depth mask leaves at the sand's silhouette and removes the near stage
  cleanly. Two incommensurate sin sets plus a slow vertical modulation keep the
  pattern from tiling, and the composite upsamples it with a 4-tap blur so the
  coarse grid never shows.
- **Bubble refraction & marine snow** – bubbles are drawn in a single
  premultiplied pass: the lens term samples last frame's resolved scene through a
  fisheye offset (the camera is fixed, so the stale image lines up) and can
  genuinely darken the rim, while the rim highlight stays additive. Marine snow
  drifts down through the whole column as pale point sprites; the grains nearest
  the lens grow into soft bokeh discs, which supplies the near-field depth cue
  without a separate depth-of-field pass.
- **Underwater lens** – the composite pass adds a slow two-wave UV sway, a
  faint barrel curvature and edge-only lateral chromatic aberration, so the
  scene reads as if seen through water and thick glass rather than a flat
  render.
- **Post-processing** – offscreen scene target → soft-knee threshold bright pass
  → four-level bloom pyramid (half, quarter, eighth and sixteenth resolution,
  each blurred on its own texel grid) → ACES-style tonemapping, vignette and
  subtle chromatic fringe. The pyramid mixes a tight sparkle with a very wide
  haze, so light bleeds into the water instead of haloing each object.
- **Day / night** – interpolated sun direction, water colour, fog, caustics and
  bloom strength.

## Architecture

```
entry/src/main/
├── ets/
│   ├── entryability/EntryAbility.ets   immersive full-screen window, keep-screen-on
│   └── pages/Index.ets                 XComponent + glassmorphism HUD + touch feeding
└── cpp/
    ├── napi_init.cpp                   NAPI exports + XComponent unwrap/register
    ├── renderer.cpp                    EGL lifecycle, render thread, feed ray-mapping
    ├── scene.cpp / scene.h             geometry generation, draw passes, FBO post chain
    ├── shaders.h                       all GLSL ES 3.0 sources
    ├── boids.cpp / boids.h             simulation, species table, feeding
    ├── math_types.h                    Vec3 / Mat4 / helpers
    └── random_util.h                   deterministic seeded RNG
```

### Data flow

```
ArkTS touch ─► NAPI feedAt(nx, ny) ─► feed queue ─┐
                                                  ├─► render thread: map to world,
ArkTS button ─► NAPI setNight(bool) ─► atomic ────┘   simulate, draw, swap buffers
```

The simulation is stepped at the display refresh rate with `dt` clamped to 50 ms,
so a backgrounded app never "explodes" on resume. Tank width adapts to the screen
aspect ratio (`Aquarium::Resize`), keeping the school framed in landscape.

## References

### Projects that informed the build

- **[SebLague/Boids](https://github.com/SebLague/Boids)** – the weighting of
  separation / alignment / cohesion, the wander term and the bounds steering that
  shape `boids.cpp`.
- **[Rehu33/AquaLife-OpenGL](https://github.com/Rehu33/AquaLife-OpenGL)** – a
  fully procedural aquarium in plain OpenGL; its composition, light shafts,
  bubble and marine-snow layers, and the idea of building the whole scene from
  code informed the direction of this tank.
- **[ioanTeulea/AquariumSimulator](https://github.com/ioanTeulea/AquariumSimulator)**
  – fish motion smoothing, and laying out tank obstacles so the school flows
  around them.

### Algorithm sources

- **Craig W. Reynolds, _Flocks, Herds, and Schools: A Distributed Behavioral
  Model_ (SIGGRAPH 1987)** – <https://www.red3d.com/cwr/boids/> – the original
  boids formulation behind the school.
- **LearnOpenGL (Joey de Vries)** – <https://learnopengl.com> – the standard
  formulations used by the post chain: MSAA resolve, depth-only shadow mapping
  with 3×3 PCF, quarter-resolution SSAO and the multi-level bloom blur.

No code, shader or asset from these projects is included in this repository.
They are credited as behaviour and technique references only; everything under
`entry/src/main` is original work written for this project.

## Build & run

Requirements: DevEco Studio 26.0+ with HarmonyOS SDK API 26, a connected device.

```powershell
# from the project root, with DevEco's JDK and node on PATH
$env:DEVECO_SDK_HOME = 'C:\Program Files\Huawei\DevEco Studio\sdk'
$env:PATH = "C:\Program Files\Huawei\DevEco Studio\tools\node;C:\Program Files\Huawei\DevEco Studio\jbr\bin;" + $env:PATH

hvigorw assembleHap --mode module -p product=default -p buildMode=debug --no-daemon
```

Then sign and deploy (first run needs `devecocli auth login`):

```powershell
devecocli signature generate --product default
devecocli run --module entry
```

Debug logs are tagged `Aquarium` (domain `0x0001`):

```powershell
hdc shell hilog -T Aquarium
```

## Notes

- The ability is locked to `orientation: landscape`; `Aquarium::Resize` and the
  ArkUI HUD adapt to the wide, short viewport, and the scenery extends sideways
  so the panorama is never mostly empty water.
- Water taps are handled by the root `Stack`'s `onTouch` rather than by a
  transparent overlay: an empty full-screen container can fall out of the hit
  test, and the `XComponent` surface does not receive ArkUI touches. Taps in the
  HUD bands are ignored, and taps over the bottom-right button column are left to
  the buttons so feeding never fires underneath them.
- Feed ripples are drawn inside a fixed 240×240 vp container, so rapid taps can
  never push the ring away from the tap point while it animates.
- Critters reuse a compact 11-float vertex format (`pos/normal/tint/part/phase`);
  the vertex shader swings legs, pinches claws and waves antennae without any
  CPU-side bone work.
- The anemone is its own animated mesh (`anemoneMesh_` / `anemoneProgram_`) with a
  `pos/normal/tint/tip/phase/root` layout, so every tentacle can bend about its
  own root in the vertex shader. `DrawAnemone` uploads the three nearest
  clownfish positions as `uFishPos` each frame, and the tips curl toward them.
- The crab's route is computed analytically in `DrawCritters`: a slow
  left/right sweep with a second, slower depth sweep, plus an elliptical
  exclusion zone around the anemone at world `(-2.95, 0.90)` so its path bends
  around the host instead of crossing it.
- The native library targets `arm64-v8a` and `x86_64`.
- Rendering uses GLES 3.0; devices without ES3 fall back to a blank surface and
  log the EGL error.
- Food mapping assumes the camera position in `scene.h` (`kCameraZ`); if you move
  the camera, update `Engine::ApplyFeeds` accordingly.

## License

Released under the **Apache License 2.0** — the full text is in
[`LICENSE`](LICENSE). Copyright 2026 The Ecological Aquarium Authors.

Why this license:

- it matches the HarmonyOS / OpenHarmony ecosystem, where the SDK, the NDK
  headers and most official samples are Apache-2.0, so notices and file headers
  stay consistent;
- it is permissive — private, commercial and closed-source reuse is allowed — and
  carries an explicit patent grant (section 3), which a bare MIT grant does not;
- it only asks for attribution: keep the copyright notice, ship the license text
  with redistributions, and mark modified files.

Scope notes:

- The license covers the ArkTS + C++ sources, the GLSL shaders and this
  documentation.
- No third-party code or assets are vendored. The only third-party packages are
  the DevEco test dependencies `@ohos/hypium` and `@ohos/hamock`, which remain
  under their own licenses.
- The reference projects and papers listed above are not part of this work and
  were used for inspiration only; consult their own terms before reusing anything
  from them.
- "HarmonyOS" and "DevEco Studio" are trademarks of Huawei Technologies Co.,
  Ltd.; this project is not affiliated with, endorsed by or sponsored by Huawei.
- If a shorter permissive license is preferred, MIT is a drop-in alternative, but
  Apache-2.0 is recommended here for the patent grant and the ecosystem match.
