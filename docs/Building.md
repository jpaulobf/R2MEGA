# Building and testing R2MEGA

## Building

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

## Nemesis VDP diagnostics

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

## MC68000 audit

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

## Performance baseline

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
