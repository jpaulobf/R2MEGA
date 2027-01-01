# R2MEGA player guide

[Quick start](../README.md) · [Profiles](Profiles.md) · [Video rendering](VDPGPU.md)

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
- To speed up the game, turn on **Options > Hacks > Enable Fast-Forward** and hold **Tab**
  or the gamepad's **R2** (right trigger). With **Render with GPU** enabled,
  fast-forward requests immediate presentation on supported devices. This may
  cause screen tearing until you release the button. Normal play keeps your
  VSync preference.
- To reduce CPU-bound slowdown, turn on **Options > Hacks > Enable CPU Overclock** and set
  **CPU Clock** from 100% to 200% in 1% steps. The setting is off by default and
  speeds up the 68000 while preserving video and audio clocks. Some games may
  glitch or crash. Changing the effective clock clears the rewind history.
- To go back in time, turn on **Options > Hacks > Enable Rewind** and hold **Caps Lock**
  or **L2** (left trigger).
  **Options > Hacks > Rewind Level** captures a state every 6 frames in Light, 3 in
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

Under **Options > Input > Player Controller**, choose **Keyboard 3 buttons**,
**Keyboard 6 buttons**, or **Joystick** for each player. **Joystick** follows
the ROM's controller support. Use the D-pad or left stick to move. The left,
bottom, and right face buttons map to A, B, and C. The top face button, left
shoulder, and right shoulder map to X, Y, and Z.

**Options > Input > Configure Keyboard...** lets you remap every button in either
keyboard mode. **Save** keeps your changes and **Default** restores the
original keys in the dialog.

## Console region

Open **Options > System > Console Region** and select **USA (NTSC-U)** or **Japan (NTSC-J)**.

## Picture and sound

Try **Options > Hacks > Enable Unlimited Sprites** to reduce flicker. Under **Options > Display**, you can toggle individual layers.

- **Window size.** Choose **1X** to **5X** in the **Options > Display** menu or use
  **Ctrl+1** through **Ctrl+5**.
- **Fullscreen.** Use **Ctrl+F** or **Alt+Enter** to toggle fullscreen with
  the game's aspect ratio, or choose **Options > Display > Fullscreen Stretched** to
  fill the screen. Press **Esc** to exit either mode.
- **Sharpness.** **Options > Display > Integer Scaling** is off by default. Enable it to keep
  all pixels evenly sized when you scale up. Select **PixelArt** for sharp
  edges or **Bilinear Filter** for a smoother image.
- **Dithering and transparency.** Toggle **Options > Display > Smooth Dithering**
  and **Options > Display > Enable Transparency** independently. Enable Transparency
  blends patterns of opaque and transparent pixels on background planes,
  including horizontal pairs. **Options > Display > Enable Sprites Transparency**
  independently blends checkerboards as small as 2×2 on sprites, including
  the health bars in Mortal Kombat 3. Where sprites overlap, the filter
  blends the pattern with the next visible sprite, as with Sonic's shield.
  It defaults to off.
- **CRT look.** Turn on **Options > Display > Scanlines** and adjust their strength
  under **Scanline Levels**.
- **Shaders (Windows).** In **Options > Display > Shaders**, choose **Gauss Scanlines**,
  **HQ2**, **CRT**, **CRT 3D** or **ScaleFX**. Choose **None** (the default)
  to turn the shader off. Gauss Scanlines adapts to 256- and 320-pixel games.
  Shaders use Direct3D 12 with direct GPU composition and Direct3D 11
  with CPU composition. Keep the `shaders` folder next to `R2MEGA.exe`.
- **Render with GPU (Windows, experimental).** Enable this option under
  **Options > Display** for H32 and H40 composition on Direct3D 12. It defaults to off.
  **Options > Display > Render** is disabled while GPU composition is active. Turning
  GPU composition off restores the previous renderer and re-enables the menu.
  Smooth Dithering and Enable Transparency can run independently or together
  on the GPU, before scanlines and the five shader presets. See the
  [VDP GPU notes](VDPGPU.md) for testing and limitations.
- **VSync.** **Options > Display > VSync** is on by default and helps prevent screen
  tearing during movement.
- **Renderer.** **Options > Display > Render** switches between Software, DirectX 11,
  OpenGL and Vulkan while the game runs. The window is recreated on each
  switch. If a driver fails to start, R2MEGA uses Software and lets you
  retry the driver from the menu.
- **Adaptive Audio Sync.** Under **Options > Audio**, enable this option to let SDL
  gradually adjust playback speed by up to 0.3% as the audio queue drifts.
  Turn it off for fixed pitch and speed. It defaults to on for new sessions.
  Emulator and game profiles save this setting.
- **Volume.** In the **Options > Audio** menu, adjust the overall volume under
  **Master** or select **Mute**. You can also adjust each channel individually.

## License

GNU GPL v3.0. See [LICENSE](../LICENSE).

YM2612 emulation uses Aaron Giles's
[ymfm](https://github.com/aaronsgiles/ymfm/tree/81aec25ccbb98f4873a255f7551ac4dadac59b4a)
under the [BSD 3-Clause License](../third_party/ymfm/LICENSE).
Binary packages include this license as `LICENSE-ymfm`.
