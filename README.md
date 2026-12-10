# R2MEGA

<div align="center">
  <img src="https://github.com/jpaulobf/R2MEGA/blob/main/assets/r2mega.png" height="380"/>
</div>

<br>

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
  from that slot.
- To speed up the game, turn on **Hacks > Enable Fast-Forward** and hold **Tab**
  or the gamepad's **R2** (right trigger).
- To reduce CPU-bound slowdown, turn on **Hacks > Enable CPU Overclock** and set
  **CPU Clock** from 100% to 200% in 1% steps. The setting is off by default and
  speeds up the 68000 while preserving video and audio clocks. Some games may
  glitch or crash. Changing the effective clock clears the rewind history.
- To go back in time, turn on **Hacks > Enable Rewind** and hold **Caps Lock**
  or **L2** (left trigger).
  **Hacks > Rewind Level** captures a state every 6 frames in Light, 3 in
  Normal (the default), or 2 in Precise.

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
  blends patterns of opaque and transparent pixels, including horizontal pairs.
- **CRT look.** Turn on **Display > Scanlines** and adjust their strength
  under **Scanline Levels**.
- **VSync.** **Display > VSync** is on by default and helps prevent screen
  tearing during movement.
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

</details>

## License

GNU GPL v3.0. See [LICENSE](LICENSE).

YM2612 emulation uses Aaron Giles's
[ymfm](https://github.com/aaronsgiles/ymfm/tree/81aec25ccbb98f4873a255f7551ac4dadac59b4a)
under the [BSD 3-Clause License](third_party/ymfm/LICENSE).
Binary packages include this license as `LICENSE-ymfm`.
