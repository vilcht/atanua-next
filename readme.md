# Atanua Next � Real-Time Logic Simulator

> **This is a modified fork of [jarikomppa/atanua](https://github.com/jarikomppa/atanua)** (zlib license, see LICENSE: altered source versions are marked as such). Changes in this fork:
>
> - **SDL 1.2 → SDL2**, 64-bit Windows build with GCC (w64devkit) via `makefile` / `build.bat`.
> - **High DPI**: the app is per-monitor DPI aware and renders at native resolution (no more blurry OS scaling). The whole UI scales with the display (e.g. 175%), follows the window across monitors with different DPI, and the window is freely resizable. Extra zoom on top of the OS scale: **Ctrl +**, **Ctrl -**, **Ctrl 0** for the current session; set `<UIScale value="1.25"/>` in `atanua.xml` to make it permanent.
> - **UI refresh**: flat dark toolbar and sidebar, crisp TrueType UI text (Inter), toggle states for Snap / Live, rounded tooltips, a grid that covers the whole canvas, anti-aliased (MSAA) wires drawn as thick lines, accent-colored selection.
> - **Snap fixes**: grid snapping now aligns the *rotated* chip outline, so rotated chips land on the grid too (rotating with Ctrl-R re-snaps). Dragged chips also snap a pin into line with a nearby pin of another chip (shown with a blue guide), so wires come out perfectly straight.
> - **Wire routing**: while drawing a wire, click on empty canvas to drop a bend point and keep going; click on an existing wire to join it with a junction. Bends snap to the grid and line up with the pin the wire comes from; hold **Shift** to align the bend pin-to-pin with any nearby pin's row/column (blue guides show what it aligns to). Wires are easier to pick (pixel-based tolerance).
> - **Tidy wires** (toolbar *Tidy*, **Ctrl+T**): deterministic clean-up — turns diagonal wires into right-angle runs, straightens near-misses and removes redundant bends, without changing what's connected. Works on the selected wires, or all wires if none are selected; one Ctrl+Z reverts it.
> - **Predictable undo**: moves (drag, arrow keys — a burst counts as one step), rotations and wire routing are now undo steps, so Ctrl+Z reverts exactly the last action; no-op snapshots are skipped; opening a file or New starts a fresh history instead of letting undo wipe the canvas back to the previous design (you're asked before replacing a design with unsaved edits). Undo/redo fire on key press and repeat while held.
> - Misc: drag & drop an `.atanua` file onto the window to open it; Quit no longer sits at a fixed 800px position; out-of-range sidebar tooltip crash fixed.
> - **Command line (2.1.0)**: `atanua --render out.png [--toggle abc] [--frames N] [--size WxH] design.atanua` loads a design, switches on the listed switches, simulates and saves a PNG cropped to the drawing, then exits. `atanua --dump-chips chips.json` writes every chip type with its exact pad geometry. Load prompts auto-continue in these modes.
> - **[LLMS.md](LLMS.md)**: a complete guide for language models (and scripts) to generate working `.atanua` circuits: file format, coordinates, pad tables for all 267 chip types, boxes, layout recipe, a tested Python builder and how to verify designs with `--render`. Shipped in the release zip together with `chips.json`.
>
> ### Building (Windows)
> 1. Unpack [w64devkit](https://github.com/skeeto/w64devkit/releases) to `../atanua2-deps/w64devkit` and the SDL2 MinGW dev package (`SDL2-devel-2.x-mingw`) to `../atanua2-deps/SDL2-2.32.10` (or pass `SDL2_DIR=...` to make).
> 2. Run `build.bat` (or `make -j8` with w64devkit on the PATH). This produces `atanua.exe` plus `SDL2.dll` next to the `data/` folder.
>
> ### Building (Linux AppImage)
> Run `packaging/linux/build-appimage.sh`. It builds inside an Ubuntu 22.04 container (podman or docker), compiles SDL2 from source, and writes `Atanua-Next-x86_64.AppImage` (needs glibc 2.34 or newer). `NO_CONTAINER=1` builds on the host instead. A plain `make` also works if `sdl2-config` and the GL/GLU dev packages are installed.
> On Linux, open/save dialogs use `zenity` or `kdialog`, whichever is installed. Settings go to `atanua.xml` next to the binary when that folder is writable, otherwise to `~/.config/atanua-next/atanua.xml`. It runs natively on Wayland and falls back to X11 when there is no Wayland session (set `SDL_VIDEODRIVER=x11` to force X11).
>
> The `data/` assets are the original Atanua release assets; `data/fonts/Inter-Medium.ttf` is the [Inter](https://github.com/rsms/inter) font (SIL OFL, see `data/fonts/LICENSE_INTER.txt`).

---

This is a real-time logic simulator designed for educational use. It was originally built as a bachelor of engineering project, and it was commercially available from 2008 to 2014. Since it never really "took off" commercially, I decided to release it as open source.

If you want to support the development financially, you can still buy the commercial licenses (even though you don't need the license key for any builds based on the open source release) at http://atanua.org

Binaries can be found at http://atanua.org - I'll probably only make windows builds from now on, though.

## Overview

The simulation itself is based on having little snippets of code called "chips" connected by "wires" which produce "nets". When simulating, all "chips" are told to update, reading their input values from the input "pins" and writing the result in the output "pins". Once all chips are updated, all the nets are updated; each net reads the output pins of the chips in their net and write the result to the input pins. This process is repeated (by default) at about 1kHz.

Some more details regarding simulation can be read from my bachelor's thesis (such as why there's 7 boolean states, none of which is FILE_NOT_FOUND).

The user interface is basically an OpenGL 1.x rendered IMGUI widget.

Some source files of interest -

- atanua.h is the "windows.h" of atanua, with a lot of class definitions.
- atanua_internal.h is the "simulator internal" header, with data not exposed to the chip code.
- main.cpp hosts the user interface code in the ~1200 line draw_screen() function. This function is relatively fragile, as the IMGUI nature of the interface depends a lot on the order of operations.
- nativefunctions.cpp contains code to access native file io and popup dialogs on windows, linux and osx. (osx additionally has an .m file).
- simutils.cpp has all sorts of code related to the manipulation of simulation state, like net building and complex deletions, etc.
- basechipfactory.cpp links all the separate chip modules to the system. It was more tolerable when there were less than 50 varieties, the way I built this doesn't scale too well.
- atanuaconfig.cpp loads (and possibly creates) the atanua.xml, which contains the application preferences.
- fileutils.cpp contains 'file' and 'memoryfile' class implementations, switching between these makes it possible to serialize into memory instead of file, for instance..
- fileio.cpp contains the project file saving and loading functions. Originally the file was binary, but I opted for xml later on. The binary format is still in use, as the undo/redo stack is simply storing the whole project in memory.
- toolkit.cpp, mersennetwister.cpp and angelcodefont.cpp are pretty directly from my "2d opengl toolkit" that I've released separately long ago.
- core.c, disasm.c and opcodes.c, the 8051 support files, are directly from the 8051 simulator I released separately long ago.
- The chips themselves are relatively simple, and creating new ones is pretty simple.

One of the base design principles with Atanua was that all of the chips must have real-life counterparts, so chips such as "pulse this input and it plays a song" or "really easy graphics interface chips" were not implemented even though they were requested. If you feel you want such chips (which could just be microcontrollers in disguise these days), feel free.

## Known issues

There's fairly few comments in there. Sorry about that.

There's dependency to a couple of rather old third party code bases, namely tinyxml 1, SDL 1.2 and GLee. At some point I considered replacing tinyxml with tinyxml2, but the APIs have changed so much that I didn't go through with it.

Atanua has been known to crash, especially with very complex designs. There's an autosave system, but it's not in use by default. The crashes may have something to do with the undo/redo stack, not sure.

Loading of some very, very, VERY complex designs can take a lot of time. Working with said designs can be painful because Atanua serializes things to the undo stack rather often. Some optimizations have been done (like lazy rebuilding of nets instead of the brute-force algorithm that worked fine up to ~100 chips or something).

There may be some partial optimization left in place which may cause more issues.

## Stuff I've Considered, But Not Done

Atanua was designed to do electronics engineering lab experiments, which means that a design probably never has more than a dozen chips in it. What actually happened was that some students have created designs with thousands of chips in them.

Some people have asked whether Atanua could do analog components, which practically would require SPICE or something.

To make the desings really fly at pretty high frequencies it could be possible to just build AST out of the design and run it through LLVM or something (this would probably rule out the most complex chips like 8051).

I had looked at and considered adding support for other microcontrollers like AVR, but never got around to it.

Several game designs were pondered on top of Atanua, but never built (as they probably would have required more work than has gone into Atanua as is).

Several people have asked for possible export/import support with tools for further work, like Eagle, or even RTL.

## Stuff That Could Be Done (More Realistically)

Chips based on a scripting language, like Lua

UI reform to fight the "chip explosion" - it's hard enough to find what you're looking for as is

Schematic view generation of the 74xx chips

Possibly switching between different views of the same chip (schematic / chip / different color leds / different key buttons)

OpenGL optimization (currently doing tons of draw calls, could be batched, could be shader based..)

Emscripten?

Lots of refactoring

Updated 3rd party libraries
