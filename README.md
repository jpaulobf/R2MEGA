# R2MEGA

<div align="center">
  <img src="https://github.com/jpaulobf/R2MEGA/blob/main/assets/r2mega.png" height="380"/>
</div>

<br>

**R2MEGA** is a **Sega Mega Drive / Genesis** emulator that lets you revisit
the console's games on your computer. Play solo or with a friend, use a
keyboard or gamepad, and adjust the picture and sound to your liking.

## What's improved

- **More games work.** *Beyond Oasis* now starts up, *Blades of Vengeance*
  gets past the title screen, and split-screen display in *Bonanza Bros.* is fixed.
- **More ways to adjust the picture.** The window resizes to fit the game. Keep
  pixels sharp as you scale up, smooth the image, or add scanlines for a CRT look.
- **Stereo sound with volume controls.** Adjust the overall volume or
  turn individual audio channels up, down, or off.

R2MEGA is still in development. In version 0.3.5, all games and variants
added under A and B reached the first level or the first playable section in testing.
See the notes for each game in the [compatibility list](COMPATIBILITY_LIST.md)
and follow changes by version in the [changelog](CHANGELOG.md).

## How to play

Download the Windows or Linux package, extract it, and launch the emulator.
You can find the packages on the [R2MEGA releases page](https://github.com/jpaulobf/R2MEGA/releases).

- Use **File > Open...** or **Ctrl+O** to open a `.md`, `.gen`, `.bin`, or
  `.smd` ROM, or a `.zip` containing a compatible ROM. The file picker opens
  in the folder of the last game you loaded.
- **File > Recent Files** lets you reopen up to ten recently loaded games.
  Press **F12** to restart the current game or use **File > Unload** to return
  to the emulator's home screen.
- To speed up the game, turn on **Hacks > Enable Fast-Forward** and hold **Tab**
  or the gamepad's **R2** (right trigger).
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
- **Sharpness.** **Display > Integer Scaling** is on by default and keeps
  all pixels evenly sized when you scale up. **Bilinear Filter**
  smooths the enlarged image.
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
