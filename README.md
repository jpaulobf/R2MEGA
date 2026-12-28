# R2MEGA

<div align="center">
  <img src="https://github.com/jpaulobf/R2MEGA/blob/main/assets/r2mega.png" height="380"/>
</div>

<br>

.Merry Christmas.

**R2MEGA** is a **Sega Mega Drive / Genesis** emulator that lets you revisit
the console's games on your computer. Play solo or with a friend, use a
keyboard or gamepad, and adjust the picture and sound to your liking.

## Features

- **Save states.** Save and resume at any point with three slots per game.
- **Rewind and fast-forward.** Go back up to about ten seconds with three
  rewind precision levels, or speed through slow sections. Both work with
  keyboard and gamepad shortcuts.
- **Display modes and filters.** Play in a resizable window or in fullscreen.
  Keep pixels sharp with integer scaling and PixelArt, soften the enlarged
  image with bilinear filtering, or add adjustable CRT-style scanlines.
  Smooth Dithering blends checkerboard patterns that alternate single pixels
  or horizontal pairs, while Enable Transparency blends translucent effects
  into the background.
- **Sprite and layer controls.** Remove the console's per-line sprite limits
  to reduce flicker, or toggle sprites and each background layer individually.
- **Two-player controls.** Play with keyboards or gamepads, with support for
  three- and six-button controllers and remappable keyboard controls.
- **Stereo audio.** Adjust or mute the master volume and individual
  SN76489 PSG and YM2612 channels, including the DAC.
- **ROM and region options.** Open ROMs directly or from ZIP archives,
  reopen recent games, and switch between USA and Japan NTSC modes.

R2MEGA is still in development. See the [compatibility list](COMPATIBILITY_LIST.md)
for game-by-game test results and the [changelog](CHANGELOG.md) for changes by version.

## How to play

Download the Windows or Linux package, extract it, and launch the emulator.
You can find the packages on the [R2MEGA releases page](https://github.com/jpaulobf/R2MEGA/releases).

- Use **File > Open...** or **Ctrl+O** to open a `.md`, `.gen`, `.bin`, or
  `.smd` ROM, or a `.zip` containing a compatible ROM. The file picker opens
  in the folder of the last game you loaded.
- **File > Recent Files** lets you reopen up to ten recently loaded games.
  Press **F12** to restart the current game or use **File > Unload** to return
  to the emulator's home screen.
- Choose a slot under **File > Save State Slot**. Use **File > Save State**
  (**F5**) to save your progress and **File > Load State** (**F6**) to resume
  from that slot. This build accepts only version 14 save states.
- To speed up the game, turn on **Hacks > Enable Fast-Forward** and hold **Tab**
  or the gamepad's **R2** (right trigger). With **Render with GPU** enabled,
  fast-forward requests immediate presentation on supported devices. This may
  cause screen tearing until you release the button. Normal play keeps your
  VSync preference.
- To reduce CPU-bound slowdown, turn on **Hacks > Enable CPU Overclock** and set
  **CPU Clock** from 100% to 200% in 1% steps. The setting is off by default and
  speeds up the 68000 while preserving video and audio clocks. Some games may
  glitch or crash. Changing the effective clock clears the rewind history.
- To go back in time, turn on **Hacks > Enable Rewind** and hold **Caps Lock**
  or **L2** (left trigger).
  **Hacks > Rewind Level** captures a state every 6 frames in Light, 3 in
  Normal (the default), or 2 in Precise.

## Profiles and automatic resume

**Profiles > Emulator Profile** saves the current setup for all games
(**Ctrl+Shift+E**). **Profiles > Game Profile** saves it for the loaded ROM
(**Ctrl+Shift+G**). Each save replaces the previous profile of that kind.
Profiles include the console region, display settings, renderer, shader,
audio mixer, both controllers, key bindings and hacks.

Use **Restore Profile** or **Restore Game Profile** to apply a saved setup.
The two **Auto-Restore** options start off. The emulator profile applies at
startup and a game profile applies when opening its ROM. If the ROM has no
profile, the current settings stay in effect. Renaming a ROM keeps its
profile. Deleting a profile leaves the active setup in place. Choose
**Restore Factory Defaults** to reset the current settings immediately.

Under **File**, below **Save State Slot**, both options start off.

- **Auto-load Last Save-State (Global)** resumes every game with a saved state.
- **Auto-load Last Save-State (Current Game)** remembers a choice for the
  loaded ROM. Global temporarily disables this control and preserves its value.

These options work without saving a profile. On opening a game, R2MEGA applies
its profile first, then loads the most recently modified of its three slots
and selects that slot. Use **F5** to create or update a state. If the newest
state is unreadable or incompatible, the game starts normally. Deleting the
emulator profile disables its Auto-Restore and global auto-load. Per-game
auto-load preferences survive profile deletion.

## Controls

Both players use the keyboard by default. Games that declare six-button support
in the ROM header automatically enable X, Y, and Z.

| Function | Player 1 | Player 2 |
| --- | --- | --- |
| Directions | W, S, A, D | Arrow keys |
| A | J | Z |
| B | K | X |
| C | L | C |
| X | U | V |
| Y | I | B |
| Z | O | N |
| Start | Enter | 1 |

Under **Input > Player Controller**, choose **Keyboard 3 buttons**,
**Keyboard 6 buttons**, or **Joystick** for each player. **Joystick** follows
the ROM's controller support. Use the D-pad or left stick to move. The left,
bottom, and right face buttons map to A, B, and C. The top face button, left
shoulder, and right shoulder map to X, Y, and Z.

**Input > Configure Keyboard...** lets you remap every button in either
keyboard mode. **Save** keeps your changes and **Default** restores the
original keys in the dialog.

## Picture and sound

- **Window size.** Choose **1X** to **5X** in the **Display** menu or use
  **Ctrl+1** through **Ctrl+5**.
- **Fullscreen.** Use **Ctrl+F** or **Alt+Enter** to toggle fullscreen with
  the game's aspect ratio, or choose **Display > Fullscreen Stretched** to
  fill the screen. Press **Esc** to exit either mode.
- **Sharpness.** **Display > Integer Scaling** is on by default and keeps
  all pixels evenly sized when you scale up. Select **PixelArt** for sharp
  edges or **Bilinear Filter** for a smoother image.
- **Dithering and transparency.** Toggle **Display > Smooth Dithering**
  and **Display > Enable Transparency** independently. Enable Transparency
  blends patterns of opaque and transparent pixels on background planes,
  including horizontal pairs. **Display > Enable Sprites Transparency**
  independently blends checkerboards as small as 2×2 on sprites, including
  the health bars in Mortal Kombat 3. Where sprites overlap, the filter
  blends the pattern with the next visible sprite, as with Sonic's shield.
  It defaults to off.
- **CRT look.** Turn on **Display > Scanlines** and adjust their strength
  under **Scanline Levels**.
- **Shaders (Windows).** In **Display > Shaders**, choose **Gauss Scanlines**,
  **HQ2**, **CRT**, **CRT 3D** or **ScaleFX**. Choose **None** (the default)
  to turn the shader off. Gauss Scanlines adapts to 256- and 320-pixel games.
  Shaders use Direct3D 12 with direct GPU composition and Direct3D 11
  with CPU composition. Keep the `shaders` folder next to `R2MEGA.exe`.
- **Render with GPU (Windows, experimental).** Enable this option under
  **Display** for H32 and H40 composition on Direct3D 12. It defaults to off.
  **Display > Render** is disabled while GPU composition is active. Turning
  GPU composition off restores the previous renderer and re-enables the menu.
  Smooth Dithering and Enable Transparency can run independently or together
  on the GPU, before scanlines and the five shader presets. See the
  [VDP GPU notes](docs/VDPGPU.md) for testing and limitations.
- **VSync.** **Display > VSync** is on by default and helps prevent screen
  tearing during movement.
- **Renderer.** **Display > Render** switches between Software, DirectX 11,
  OpenGL and Vulkan while the game runs. The window is recreated on each
  switch. If a driver fails to start, R2MEGA uses Software and lets you
  retry the driver from the menu.
- **Adaptive Audio Sync.** Under **Audio**, enable this option to let SDL
  gradually adjust playback speed by up to 0.3% as the audio queue drifts.
  Turn it off for fixed pitch and speed. It defaults to on for new sessions.
  Emulator and game profiles save this setting. Only version 2 profiles
  can be restored.
- **Volume.** In the **Audio** menu, adjust the overall volume under
  **Master** or select **Mute**. You can also adjust each channel individually.

<details>
<summary>Build and test instructions for developers</summary>

### Building

You'll need CMake 3.16+, a C++17 compiler, and Git. The GUI build fetches zlib,
SDL3, and Dear ImGui the first time you configure it.

```sh
cmake -S . -B build -DR2MEGA_BUILD_GUI=ON
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

To build only the emulator core, use `-DR2MEGA_BUILD_GUI=OFF`.

On a Windows desktop with all four renderers available, run
`window_smoke_tests.exe --render-switches` from the build directory.
This optional test uses synthetic frames and isolated preferences. It checks
27 menu selections with VSync on and off and verifies that the Software
surface updates after each switch back from a GPU renderer. It also switches
through the four renderers with each of the five shaders enabled.

### Nemesis VDP diagnostics

Place either or both [Nemesis test ROMs](https://techdocs.exodusemulator.com/Console/SegaMegaDrive/Software.html)
in `roms/nemesis/` at the project root. The next build adds each available
diagnostic to the standard CTest run. CMake verifies the ROMs by SHA-256.
The ROMs stay local. Builds without them skip these diagnostics.

| ROM | CTest name | Coverage |
|---|---|---|
| `VDPFIFOTesting.bin` | `vdp_port_rom_tests` | All 122 VDP port access groups against the ROM's reference data |
| `SpriteMaskingTestRom.bin` | `vdp_mask_rom_tests` | Nine sprite masking rows in both H32 and H40 with hardware sprite limits |

Explicit CMake paths (`-DR2MEGA_VDP_PORT_ROM=...` and
`-DR2MEGA_VDP_MASK_ROM=...`) take precedence over automatic detection.
To run just these diagnostics and see the group count, use
`ctest --test-dir build -C Debug -L nemesis -V`.

### MC68000 audit

The `m68k_vector_runner` target runs independent test vectors with the CPU in
isolation. Download the two ZIP files at the revisions used for the audit.

- Save `build/680x0.zip` from [SingleStepTests/680x0](https://github.com/SingleStepTests/680x0/archive/e0d5ece9670205cc84a0101081837deb446f86a3.zip).
- Save `build/m68000.zip` from [SingleStepTests/m68000](https://github.com/SingleStepTests/m68000/archive/64b253116a3de04aaac4346c43680960dc9b67e5.zip).

```sh
cmake --build build --target m68k_vector_runner --config Debug
python tests/m68000_matrix.py --runner build/m68k_vector_runner --680x0 build/680x0.zip --mame build/m68000.zip --output build/m68000.csv
```

On Windows, pass the path to `m68k_vector_runner.exe`. Look in the `Debug`
subfolder if your CMake generator supports multiple configurations. Use
`--opcode 4e76` to test a single opcode. The CSV lists all 65,536 words,
totals for each source, and the first mismatch for each opcode.

To check for regressions automatically, enable the optional CTest with Python
3.8+ and the directory containing both pinned archives. No download is performed
by the test. Leave `R2MEGA_VECTOR_DIR` empty to keep the default suite offline
and independent of Python.

```sh
cmake -S . -B build -DBUILD_TESTING=ON -DR2MEGA_VECTOR_DIR:PATH=./build
cmake --build build --config Release --target m68k_vector_runner
ctest --test-dir build -C Release -R "^m68k_matrix$" --output-on-failure
```

For a quick branch check, append
`--group Bcc --group DBcc --check-baseline tests/m68000_baseline.json`
to the Python command above. Group names are case-sensitive. Use the complete
matrix before accepting a change.

| Exact matches | 680x0 (1,000,060 executed) | MAME (315,392 executed) |
|---|---:|---:|
| Before CPU-01/02 (`041fbff`) | 751,263 | 275,226 |
| After CPU-01/02 | 753,155 | 281,289 |

All 15,000 MAME cases for Bcc, DBcc, MULS, MULU, DIVS and DIVU now match.
For odd branch destinations, the core follows the MAME sequence. The 680x0
suite expects 52 cycles instead of 60 in 4,164 already divergent cases and a
decremented counter in the 1,964 DBcc cases among them. This choice still
needs hardware verification. No previously exact case lost its match.

The runner skipped 2,108 memory TAS cases
from MAME. Each suite is a separate comparison against a software reference.
The baseline stores a SHA-256 of each group's normalized input and one result
mask per executed case (zlib + Base64, omitted for all-zero groups).
The check fails on changed inputs, missing groups or any newly differing field
in any case. Existing differences and improvements are allowed. After reviewing
the CSV and validating changes, use `--save-baseline build/candidate.json`
on the full matrix and review the candidate before replacing the tracked file.

### Performance baseline

Build the optional benchmark in Release and run it outside CTest on an idle
machine. Pass a ROM path to repeat a specific boot sequence. Without arguments
it runs a synthetic H40 loop with arithmetic, DBF and VRAM writes while
the Z80 stays in reset. Add `--z80` to run the same loop alongside a Z80
program that exercises register arithmetic, RAM writes and relative jumps.
Use `--fm` to run the same Z80 workload with all six YM2612 channels active.
This mode checks for silence and prints a hash of the stereo PCM, including
warmup. The timed loop copies the PCM into a preallocated buffer and the
hash is computed after timing ends.

An optional integer after `--z80` or `--fm` sets the emulated 68000 clock percentage
from 100 (default) to 200. For example, `core_benchmark --z80 137` runs the
68000 at 137% while the YM2612 and Z80 retain their original clocks.

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-perf --config Release --target core_benchmark
./build-perf/core_benchmark
```

Each mode starts from reset five times, warms up for 10 frames and times the
next 60 with audio generation enabled. The benchmark checks repeatability of
the final save state within each mode and prints its hash for comparison
across builds of the same state format. Compare median milliseconds per frame,
the min/max range and instruction counts using the same build flags and machine.
GUI builds also measure SDL software presentation with the dummy video driver
and VSync disabled. This excludes real GPU and monitor latency.

| Synthetic workload at `041fbff` | Median ms/frame | Range |
|---|---:|---:|
| Video output disabled | 2.834 | 2.773–2.944 |
| VDP framebuffer | 4.001 | 3.898–4.969 |
| VDP + SDL software presentation | 5.392 | 5.375–5.454 |

Measured on Windows, Core Ultra 7 270K Plus, GCC 15.2, Release (`-O3 -DNDEBUG`).
All modes retired 1,216,049 instructions including warmup. These timings are
local reference measurements. Repeat both revisions when the ranges overlap.

</details>

## License

GNU GPL v3.0. See [LICENSE](LICENSE).

YM2612 emulation uses Aaron Giles's
[ymfm](https://github.com/aaronsgiles/ymfm/tree/81aec25ccbb98f4873a255f7551ac4dadac59b4a)
under the [BSD 3-Clause License](third_party/ymfm/LICENSE).
Binary packages include this license as `LICENSE-ymfm`.
