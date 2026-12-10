# CLAUDE.md

## Project intent

This repository is a workspace for building **multiple homebrew apps for a modded Nintendo 3DS** (custom firmware: Luma3DS). Each app is
written in C/C++ against **libctru** (optionally citro2d/citro3d for graphics) using the **devkitPro / devkitARM** toolchain, and is
shipped primarily as an installable **`.cia`** (it shows up on the HOME Menu as its own icon). A `.3dsx` (Homebrew Launcher) build is also
produced for each app because it is the fastest way to iterate.

Goals:
- Each app is self-contained under `apps/<name>/` and builds independently.
- Shared code (helpers, UI widgets, etc.) lives in `shared/` and is compiled into the apps that use it. Don't duplicate code across apps.
- One command builds an app's `.3dsx` and `.cia`. Build outputs never get committed.
- Only original code and assets. Don't copy Nintendo or third-party copyrighted assets into this repo.

## Toolchain (state as of Dec 2026)

| Tool | Purpose | Where to get it |
|---|---|---|
| devkitPro + devkitARM, libctru, citro2d/3d, tex3ds, 3dsxtool, smdhtool, 3dslink | Compiler, libraries, `.3dsx` creation | devkitPro graphical installer (Windows) → https://github.com/devkitPro/installer/releases, then `pacman -S 3ds-dev` |
| **makerom** | Packs ELF + SMDH + banner (+ RomFS) into `.cia` | https://github.com/3DSGuy/Project_CTR/releases (still maintained) |
| **bannertool** | Makes the HOME Menu banner (`.bnr`) and icon (`.smdh`) | The original Steveice10 repo is **gone** (account deleted in 2023). Use a fork, for example https://github.com/Epicpkmn11/bannertool. Older prebuilt binaries are archived at https://github.com/RedTopper/buildtools |
| Azahar | 3DS emulator (successor to Citra/Lime3DS), runs `.3dsx` and `.cia` | https://github.com/azahar-emu/azahar/releases |
| **pycgfx** (+ Python 3.12) | Converts glTF to CGFX, for moving 3D HOME Menu banners (`tools/banner3d.py`) | https://github.com/skyfloogle/pycgfx, pinned to commit 6c2e0cd5 with CBC for YANBF's `patches/pycgfx.patch` (https://github.com/daaaaavia/CBC-for-YANBF), the combination that project tested on a real New 3DS XL |

Machine status (installed 2026-12-04, full pipeline verified by building a test `.3dsx` and `.cia`):
- devkitPro at `C:\devkitPro` (its own MSYS2 at `C:\devkitPro\msys2`). `3ds-dev` includes devkitARM r68 (gcc 16.1), libctru 2.7.1,
  citro2d 1.7.0, and citro3d 1.7.1. Examples are in `C:\devkitPro\examples\3ds`.
- `makerom` v0.19.0 and `bannertool` v1.2.2 are in `C:\devkitPro\tools\bin` (on the devkitPro shell's PATH). Copies are in `tools/bin/`.
- `DEVKITPRO=/opt/devkitpro` is an MSYS path, so **always build inside devkitPro's bash** (see below). There is an unrelated MSYS2 at
  `C:\msys64`. Don't use it for 3DS builds.
- **Python 3.12.10** (winget `Python.Python.3.12`, user install, 2026-12-07) is at
  `C:\Users\Jackson\AppData\Local\Programs\Python\Python312\python.exe`. It is **not on any PATH** (`python` in Git
  Bash is still the Microsoft Store stub), so call it by that full path. It runs `tools/send_cia.py` (`make send`) and the moving banners: pycgfx
  is in `tools/bin/pycgfx/` (patched as in the table) and its libraries (gltflib, pillow) are in `tools/bin/pylibs/`
  (`pip install --target`), because the devkitPro shell doesn't see Python's per-user packages. All of `tools/bin/`
  is gitignored: on a new machine, download them again as above. PowerShell (System.Drawing) still makes placeholder art.
- **Azahar 2127.1** (portable, the official `azahar-windows-msvc` zip from GitHub releases, installed 2026-12-06) is at
  `%LOCALAPPDATA%\Programs\Azahar\azahar.exe`. Claude drives it with `tools/emu.ps1` (see Testing below).

### How Claude runs builds
Claude's Bash tool is Git Bash and has no `make`. Run every build through devkitPro's MSYS2 login shell:
```sh
/c/devkitPro/msys2/usr/bin/bash.exe -lc "cd /c/Users/Jackson/3ds/apps/<name> && make"
```
`arm-none-eabi-gcc` is not on the PATH even there. That's expected: the Makefiles find it through `$DEVKITARM`.
Update the toolchain with `bash.exe -lc "pacman -Syu --noconfirm"`.
`make cia` builds the `.3dsx` too. Append `2>&1 | grep -iE "warning|error|built"` to see only what matters; the last lines should be
`built ... <name>.3dsx` / `built ... <name>.cia`. Keep builds warning-free.

### Gotchas learned on this machine
- **Scripted edits:** Git Bash has `perl` (Python is only at its full path, see above). For multi-spot edits, write the perl script to a file in the scratchpad
  and replace by exact `index()` matches that must occur once. **Never** put `$1` in a double-quoted string passed as a sub argument:
  Perl fills it in before the match, so the matched text is silently deleted (this once dropped 12 lines from a source file).
  Escaping is unreliable too: a `\\n` meant for a C string reached perl as `\n`, even inside a quoted `<<'EOF'` heredoc.
  `q{...}` breaks on unbalanced braces. Never use `|` as the `s|...|...|` delimiter when the text contains `||`
  (C's or): the escaped `\|` becomes regex alternation, the empty branch matches at the start of the file, and the
  replacement lands on line 1 (it broke hud.c once). The robust way is to keep the old/new text in a separate file written with the Write
  tool: pairs separated by a `=====` line, which a small perl script applies with exact `index()` matches. Each old text
  then ends with a newline, so it must be whole lines (the start of a longer line doesn't match). Keep one pairs file
  per target file. To match part of a line, strip that final newline with `s/\n\z//`, not `chomp`: with `local $/`
  (slurp mode) `chomp` removes nothing.
- **Temporarily changing a romfs file for an emulator test:** restore it with something that updates its date
  (`cp`, or `touch` it afterwards). PowerShell's `Copy-Item` keeps the old date, so make won't rebuild the `.3dsx`, and
  it silently keeps the test version (the `.cia` too, now that it's only repacked when a file in it is newer).
- **Invisible characters in written files:** a JS escape for U+FEFF (backslash, `u`, `FEFF`) in content passed to the Write or
  Edit tool lands in the file as the literal (invisible) BOM character. In JS write `String.fromCharCode(0xFEFF)` instead, and check new files with
  `LC_ALL=C grep -n '[^ -~	]' file` for stray non-ASCII.
- **PowerShell 5.1** misreads `.ps1` files that contain non-ASCII characters (→, –, ×) unless saved as UTF-8 *with* BOM. Keep generated
  scripts ASCII, or use the Edit tool for CLAUDE.md changes. Give PowerShell functions `[int]` parameters for numbers: an
  untyped `-3` argument arrives as the string "-3", so `$x + $i` concatenates instead of adding.
  A backslash inside C# code embedded in a `.ps1` written through a Bash heredoc can lose its escaping
  (`"WinSta0\claude_emu"` became an invalid `\c` escape); build such strings with `(char)92` instead.
- **citro2d:** `C2D_Color32()` is not a constant expression, so static colour tables need a macro that packs
  the bytes yourself (e.g. `#define RGBA_CONST(r,g,b,a) ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)(a) << 24))`). Tint sprites with `C2D_PlainImageTint`.
- **Moving HOME Menu banners (CGFX "extended banners"):** `tools/banner3d.py SETTINGS OUT.cgfx [--preview GIF]`
  builds one from a settings file (a background picture filling the top screen plus a sprite sliding across it, alone or as an endless row, as
  I Just Hit My Head's `meta/banner3d.txt`); then `bannertool makebanner -ci OUT.cgfx -a wav` and `makesmdh -f
  visible,allow3d,recordusage,extendedbanner` (CBC's flags). What's known: the CGFX must be under 512 KB and its
  model named COMMON; textures at most 256 a side; pycgfx marks RGBA8 textures "broken on the HOME Menu"; animating
  whole mesh nodes (translate/rotate/scale) is the kind reported to work on hardware (a GBAtemp guide: a banner that
  ran in Azahar froze the real HOME Menu until it used rigid node animation); BLEND (half-transparent) materials
  crashed the HOME Menu with stock pycgfx (CBC's "fix 3"), so banner3d uses MASK cut-outs. **The HOME Menu spins every pycgfx banner** about the
  vertical axis like a 3D title (seen on the real 3DS 2026-12-07 whatever the nodes were named; pycgfx's own
  HOME Menu recordings turn too; bannertool's flat banners don't). Dropping a `COMMON` node didn't stop it, nor did
  putting everything under a Y-axis billboard node (a billboard turns only its own bone, not its children).
  GabeSud0/pokeplatinum-3ds (`tools/banner3d/README.md`, ~30 hardware tests) found it turns **once per 10 s**
  (faster when you blow into the mic) and copes like Pokémon Y: flat cards get their *own* bone as a
  `BillboardMode.Screen` billboard at the origin, and what must stay put sits under an empty `autorotate` bone at
  the origin turning -360° per 10 s; banner3d does that, and it **stopped the spin on the user's old 3DS**
  (2026-12-07). **The HOME Menu shows a 3D banner only inside an oval** and cuts the rest off hard: measured on
  that 3DS with a ruler picture, centre (200, 130), 190 px to each side, 100 up and down (banner3d's `WINDOW`;
  its `frame` settings draw a border just inside it). It also **remembers a title's banner** (a new one shows
  after the title is deleted and installed again; CIA Receiver does that). Banner camera: (0, 1, 44.786) looking down -Z, 30° tall,
  5:3, so Z = 0 shows X -20..20, Y -11..13 (10 screen pixels a unit). Azahar can't show the HOME Menu without
  system files from a real console, so **a banner can only be checked on hardware**; banner3d's preview GIF is the
  check before that. GBAtemp refuses automated page reads; the tools' GitHub pages have the details.
- **Button pictures in text:** the system font that citro2d's `C2D_TextParse` uses has the 3DS buttons as private-use
  characters: U+E000 A, U+E001 B, U+E002 X, U+E003 Y (in C: `"\xEE\x80\x80"` is A). I Just Hit My Head's chat prompt
  shows one (checked in Azahar).
- **Writing a texture from the CPU** (Crappy Crafty's map.c; reading one: render.c's `render_texture_average`): linear
  memory from `C3D_TexInit`, 8 × 8 tiles in rows, Morton order inside a tile (bits x0 y0 x1 y1 x2 y2), and **memory
  row 0 is the picture's top (v = 1)**. `tex_tiled_index()` in crappycrafty's game.h does it. RGBA8 texels read as
  u32 0xRRGGBBAA. `GSPGPU_FlushDataCache` after writing; write after `C3D_FrameBegin` so the GPU isn't reading it.
- **Your own `Tex3DS_SubTexture`: keep top > bottom.** top < bottom is Tex3DS's mark for a picture stored rotated,
  and citro2d then draws it turned 90° (a map came out mirrored with dark strips). With `GPU_REPEAT` the
  coordinates may run past 0 or 1 to scroll a wrapping texture.
- **citro2d depth:** it depth-tests with GEQUAL, so something drawn at a higher depth hides text drawn later at a
  lower one. Draw a screen's shapes and text at one depth in painter's order.
- **Touch buttons:** act when the stylus lifts (KEY_TOUCH was held last frame and isn't now), using the last position
  read while it was held. Crappy Crafty's windows read `hidTouchRead` on the KEY_TOUCH *down* frame, and no tap through
  Azahar did anything there, while dragging (which reads every held frame) worked. Acting on release fixed it, and is
  how a stylus tap should feel anyway.
- **RomFS text files** edited on Windows may start with a UTF-8 BOM and use CRLF line endings; parsers must skip both.
- **SD card writes are slow** (a ~34 KB save took about a second on hardware) and freeze the game if done on the main thread.
  Write on a background thread (`threadCreate` at the main thread's priority + 1, core -2) from a copy of the data. Wait for it
  before reading the file or exiting. Meadowvale's `save.c` does this.
- tex3ds sheets: dimensions must be powers of two; partially transparent pixels are fine (`-f rgba8888`).
  `tex3ds --atlas -o out.t3x a.png b.png ...` takes the images on the command line (no `.t3s` needed) and keeps their order as
  the subtexture indices.
- **citro3d + citro2d in one frame:** `C2D_Prepare()` re-binds its shader, attributes, buffers, depth test, culling and texture
  stages, but **not** blending or the alpha test. After 3D drawing that changed those, restore them before 2D drawing
  (`C3D_AlphaTest(false, ...)`, `C3D_AlphaBlend(... GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA ...)`). Re-bind all 3D state every frame.
- **citro3d fog:** the hardware fog LUT is indexed by the non-linear z-buffer depth, so for near ≈ 0.05 almost the whole visible range
  falls in one or two LUT entries. Do distance fog per-vertex in the shader instead (see ijusthitmyhead's `world.v.pica`).
- **Azahar is more forgiving than the real GPU.** Something that runs in the emulator can still hang a real 3DS (lit black
  screens). Before using a GPU feature in a new way, find a hardware-tested project that does the same (`gh search code
  "<function>"`: mGBA's and TIC-80's 3DS ports, sms-3ds, OpenLara...) and copy its pattern. That is quicker than test builds.
- **Vertex shader outputs (hard hardware rule):** write every output register **exactly once**, with one whole-register `mov`
  from a temporary, and give `texcoord0w` its own output register (`.out outtc0w texcoord0w`). Writing an output in pieces
  (`outtc0.xy` and then `outtc0.z` as texcoord0w) hung the real GPU on the first frame while Azahar ran it fine; sms-3ds's
  `gx_proj.v.pica` records the same lock-up. (Writing `outpos` with four `dp4`s is the one piecewise pattern every example uses.)
- **Rendering at low resolution / retro effects with citro3d** (ijusthitmyhead's render.c does all of these):
  - Render 3D into an **RGBA8** VRAM texture (`C3D_TexInitVRAM` + `C3D_RenderTargetCreateFromTex`, as mGBA/TIC-80 do), call
    `C3D_SetViewport` after `C3D_FrameDrawOn` to use only part of it, use the non-Tilt projection (`Mtx_PerspStereo`), then draw
    it on the screen with `C2D_DrawImageAt` and a `Tex3DS_SubTexture` whose top v = used height / texture height and bottom
    v = 0: it comes out upright. Turn blending off for that draw and `C2D_Flush()` before re-enabling it.
    PICA erratum (from mGBA): a viewport past x 1023 drops polygons, past y 1016 hangs the GPU.
  - `C3D_RenderTargetClear`'s colour is written raw in the target's format: 0xRRGGBBAA for RGBA8.
  - **Clear every screen target every frame, colour and depth** (`C2D_TargetClear`, which also flushes and FrameSplits),
    even when a full-screen picture covers it. VRAM is **not** zeroed when an app starts on a real 3DS (it holds whatever the
    HOME Menu left), but Azahar starts it zeroed. citro2d depth-tests (`GPU_GEQUAL`), so against an uncleared depth buffer
    parts of the stretched picture failed: the top screen showed black/blue strips, pure cyan and old text from other
    memory, only on hardware.
  - **Desaturating** (fading the colour out of) a picture drawn with citro2d: `C2D_SetTintMode(C2D_TintLuma)` and
    `C2D_PlainImageTint(&tint, colour, amount)` mix it toward its greyscale × colour; flush, then set `C2D_TintSolid`
    back (other tints expect it). A citro2d built-in that other homebrew uses this way (SnakeEngine's BWShader), so no
    texture-combiner dot3 of your own is needed. ijusthitmyhead drains its world picture this way at the end of a night.
  - **Blending a picture over another by a fixed amount** when its alpha can't be trusted (a citro3d render target's
    alpha is whatever the fragments wrote): `C3D_BlendingColor(alpha << 24)` and
    `C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_CONSTANT_ALPHA, GPU_ONE_MINUS_CONSTANT_ALPHA, ...)`, as
    red-viper does. With citro2d, `C2D_Flush()` before changing it: the blend is GPU state, used when citro2d flushes.
    ijusthitmyhead's end-of-night blur averages shifted copies this way (alphas 1/2, 1/3, 1/4, 1/5).
  - A 16-bit (RGB565) top screen or render target under citro3d: no hardware-tested project does either, so neither is a
    known-safe way to get colour banding yet.
  - Affine (PS1-style) textures: set the texture's type to `GPU_TEX_PROJECTION` and send (uv·w, w) as texcoord0 and texcoord0w
    (each its own output register, see above), with **w raised to a positive floor first** (`max`, e.g. 0.25): polygons
    reaching behind the eye have w < 0 there, near-plane clipping then mixes with a negative weight and throws the texture
    coordinate far outside its picture (holes through alpha-tested walls on hardware, none in Azahar). Vertex snapping:
    `rcp`, `flr` in the shader.
- **Repeating (wrapping) or scrolling textures can't come from an atlas**: `GPU_REPEAT` wraps the whole sheet, not one
  picture. Convert that PNG to its own `.t3x` too (power-of-two sides) and give it its own UVs (0–1, no half-texel inset).
  ijusthitmyhead's Makefile builds `romfs/gfx/single/<name>.t3x` from every texture for this.
- **Sound (ndsp):** `ndspInit()` fails without `sdmc:/3ds/dspfirm.cdc` (a real 3DS gets it from DSP1, part of the usual
  Luma setup), so an app must run silently when it fails and should say why. **Azahar** needs the file too, but its HLE DSP
  ignores the contents: a 1 KB placeholder at `%APPDATA%\Azahar\sdmc\3ds\dspfirm.cdc` is in place. For streaming, copy
  devkitPro's `audio/ogg-vorbis-decoding` example (hardware-tested): the ndsp frame callback signals a LightEvent, and a
  thread one priority above the main thread refills the wave buffers that are FREE/DONE. Claude can't hear Azahar; check
  sound with an on-screen readout (`ndspChnGetSamplePos`, counters), not by ear.
- **Compressed sound:** devkitPro's `3ds-libvorbisidec` + `3ds-libogg` (Tremor, Ogg Vorbis) are installed (2026-12-06);
  link `-lvorbisidec -logg` with `$(PORTLIBS)` in LIBDIRS, as `examples/3ds/audio/ogg-vorbis-decoding` does. Ogg is about
  a tenth the size of a WAV (ijusthitmyhead's sounds went from 9.4 MB to 0.6 MB). `3ds-opusfile` also exists, but a
  browser can't write Ogg Vorbis or Opus files either, so the user exports Ogg from Audacity. **ffmpeg** (winget
  `Gyan.FFmpeg`, on the PATH, with libvorbis) encodes Ogg here: `ffmpeg -i in.wav -ac 1 -c:a libvorbis -q:a 2 out.ogg`.
  **MP3:** devkitPro's `3ds-mpg123` is installed too (2026-12-07, `pacman -S 3ds-mpg123`; link `-lmpg123`). Crappy
  Crafty plays user-supplied MP3s with it, following ctrmus (a hardware-tested 3DS music player): `mpg123_init` once,
  then per file `mpg123_new`, `mpg123_open`, `mpg123_getformat`, `mpg123_format_none` and
  `mpg123_format(rate, channels, MPG123_ENC_SIGNED_16)`, then `mpg123_read`. ffmpeg here also has libmp3lame
  for making test MP3s.
- **Muting Azahar for tests:** in `qt-config.ini`'s `[Audio]` section, `volume=0` is ignored while `volume\default=true`, and
  Azahar rewrites the file when it closes. Edit it only while Azahar is closed, and **grep both lines before launching**:
  through Claude's Bash tool a `\\` in a sed or perl pattern reaches the program as one `\`, so
  `s/^volume\\default=true$/.../` silently matched nothing twice and the tests played aloud. Match the backslash with
  `\W+` or `.` instead, and write it with `chr(92)`, never a typed backslash (`\\` and `\\\\` in the replacement gave no
  backslash one time and two another): `perl -i -pe 'my $b = chr(92); s/^volume\W+default=true(\r?)$/volume${b}default=false$1/' FILE`. Put both
  lines back afterwards. **Azahar saves the file with CRLF** when it closes (Git Bash's `sed -n` and `od` after it hide the
  `\r`), so a pattern ending in `$` stops matching after the first run: use `(\r?)$` and put `$1` back. Check with
  `perl -ne 'print s/\r/<CR>/r if /^volume/'`.
- **Headless Chrome's `--virtual-time-budget`** doesn't wait for work on other threads: `decodeAudioData` on a half-second
  clip, or a second decode on the same page, didn't finish before the budget ran out, and the test page never printed.
  WebGL 2 works headless with `--disable-gpu --use-angle=swiftshader --enable-unsafe-swiftshader` (software
  rendering; the Dream Maker's 3DS view tests use it and read the pictures back with `toDataURL`).
  Keep test clips tiny (50 ms), decode once per page, and read what you can from file headers instead of decoding.
  Even one 50 ms decode loses the race now and then (about one run in three), so a test runner should rerun a page
  that printed nothing (ijusthitmyhead's `run_tests.sh` tries 3 times).
- **Timing a web page on the real clock:** headless Chrome's `--virtual-time-budget` (and `--timeout`) freeze
  `performance.now()`, so every measurement there reads 0 ms. Start Chrome headless with
  `--remote-debugging-port=9333 --user-data-dir=<scratch folder>` and evaluate the timing code over the DevTools
  protocol (a small standard-library Python WebSocket client does it). Afterwards close **only that Chrome**: stop
  the processes whose command line contains `remote-debugging-port=9333` (`Get-CimInstance Win32_Process`).
  **Never** `taskkill /IM chrome.exe`, not even with a window-title filter: it can close the user's own browser.
- **picasso** (the shader assembler) accepts a negated uniform (`-name.x`) only as the *first* source of an
  instruction: `add r4.x, inlt.x, -lightParam.x` fails with "invalid source2 register", so write
  `add r4.x, -lightParam.x, inlt.x`.
- `C3D_FVec` stores its components as w, z, y, x in memory. Keep that in mind when reading citro3d disassembly.
  `Mtx_RotateY(m, a, true)` is the standard right-handed rotation (a view yaw of `a` turns the camera right).

### One-time setup (Windows)
1. Run the devkitPro graphical installer and tick **3DS Development**. It installs to `C:\devkitPro` and sets the `DEVKITPRO` and `DEVKITARM`
   environment variables.
2. Open **Start → devkitPro → MSYS2** and run `pacman -Syu`, then `pacman -S 3ds-dev`. Use `pacman -Syu` here for later updates instead of the
   GUI installer.
3. Download the Windows `makerom.exe` and `bannertool.exe` and put them in `tools/bin/` (gitignored), or in `C:\devkitPro\tools\bin` so they
   are on the PATH everywhere.
4. Build from the devkitPro MSYS2 shell. Alternatively, put `C:\devkitPro\msys2\usr\bin` and `C:\devkitPro\tools\bin` on the PATH so plain Git
   Bash can run `make`. Claude's Bash tool is Git Bash, so it needs the second option, or it has to call
   `C:/devkitPro/msys2/usr/bin/bash.exe -lc "cd /c/Users/Jackson/3ds/apps/<name> && make"`.

## Repository layout (target)

```
3ds/
├── CLAUDE.md
├── apps/
│   └── <name>/
│       ├── Makefile        # devkitPro 3ds template + a `cia` target (see below)
│       ├── source/         # .c/.cpp/.h
│       ├── romfs/          # files bundled into the app (read via romfs:/)
│       ├── gfx/            # .t3s sprite sheets for tex3ds (optional)
│       └── meta/
│           ├── app.rsf     # makerom spec: title, product code, UniqueId
│           ├── icon.png    # 48x48
│           ├── banner.png  # 256x128
│           └── banner.wav  # short (≤ ~3 s) banner jingle
├── shared/                 # common code, added to each app's SOURCES/INCLUDES
├── tools/bin/              # makerom / bannertool binaries (gitignored)
└── template/               # skeleton copied to start a new app
```

Gitignore: `build/`, `*.elf`, `*.3dsx`, `*.cia`, `*.smdh`, `*.bnr`, `*.map`, `tools/bin/`.

## Build pipeline

1. **Compile.** `make` (devkitPro's standard 3ds Makefile from `/opt/devkitpro/examples/3ds/templates/application`) produces `<name>.elf`, `<name>.smdh`, and `<name>.3dsx`.
2. **Icon/banner.**
   ```sh
   bannertool makebanner -i meta/banner.png -a meta/banner.wav -o build/banner.bnr
   bannertool makesmdh -s "Title" -l "Long description" -p "Author" -i meta/icon.png -o build/icon.smdh
   ```
3. **CIA.**
   ```sh
   makerom -f cia -o <name>.cia -target t -exefslogo -elf <name>.elf -rsf meta/app.rsf \
           -icon build/icon.smdh -banner build/banner.bnr
   ```
   RomFS is pulled in through the RSF (`RomFs: RootPath: romfs`), not through a command-line flag.

Add steps 2 and 3 to each app's Makefile as a `cia:` target that depends on the `.elf`, so `make cia` does everything.
Since 2026-12-07 every app's `cia:` runs `all`, then a **fresh** `make -q $(OUTPUT).cia` (only after `all` has run does
the `.elf` carry its new date) and packs only if needed; the real rule is `$(OUTPUT).cia: $(OUTPUT).elf $(RSF) $(ICON)
$(BANNER_IMAGE) $(BANNER_AUDIO) $(ROMFS_DEPS) Makefile` (plus anything else the banner is made from), and it prints
"<name>.cia is up to date" otherwise. A new app copies that. `make send` (see Testing) builds the same way, then sends.

**Pitfall:** devkitPro's template Makefile only rebuilds a `.t3x` when its `.t3s` changes, not when the PNG changes. Without a fix, edited
art silently ships stale. Every app's Makefile needs this line after the tex3ds rule:
`$(ROMFS_T3XFILES): $(wildcard $(GRAPHICS)/*.png)`

**Pitfall 2:** the `.3dsx` embeds the RomFS, but the template rebuilds it only when the `.elf` or `.smdh` changes, so an edited text
file in `romfs/` silently ships stale in the `.3dsx` (the `.cia` rule lists `$(ROMFS_DEPS)` too). Fix (every app has it;
every new app's Makefile needs it): after `export _3DSXDEPS ...` add
`export ROMFS_DEPS := $(if $(ROMFS),$(shell find $(CURDIR)/$(ROMFS) -type f 2>/dev/null))` and append `$(ROMFS_DEPS)` to the
`$(OUTPUT).3dsx : $(OUTPUT).elf $(_3DSXDEPS)` rule.
**Deleting** a file from `romfs/` (or a PNG whose generated `.t3x` lands there) makes nothing newer, so the `.3dsx`
keeps the old file inside it, and generated files such as ijusthitmyhead's `romfs/gfx/single/<name>.t3x` stay behind
(the `.cia` packs the folder as it is, so it only carries the leftovers). After deleting, remove the leftovers and the
`.3dsx`, then build again.

### RSF essentials
Start from **`tools/template.rsf`**, which has been checked with makerom v0.19.0. makerom 0.19 rejects some keys found in older RSFs on the web:
`UseExtendedSaveDataAccess` is unrecognised, and an empty `AccessibleSaveDataIds: []` or empty `InterruptNumbers:` fails. Leave those
out. Change only:
- `BasicInfo: Title` (≤ 8 chars), `ProductCode` (e.g. `CTR-H-XXXX`), `Logo: Homebrew`
- `TitleInfo: UniqueId`: **must be unique per app.** Use the homebrew range `0xF8000`–`0xFFFFF`, and keep a registry in the table below.
  The resulting title ID is `0004000000<UniqueId>00`. Two apps with the same ID overwrite each other on install.
- `TitleInfo: Category: Application`
- Service access (`ServiceAccessControl`) and filesystem permissions: grant only what the app needs. Missing services cause a crash or a hang at startup.

### UniqueId registry
| App | UniqueId | Product code |
|---|---|---|
| _(reserved: toolchain test, never installed)_ | 0xFF3FF | CTR-H-TEST |
| meadowvale | 0xF9D41 | CTR-H-MDWV |
| ijusthitmyhead | 0xFA6E2 | CTR-H-IJHH |
| crappycrafty | 0xFB5D3 | CTR-H-CRCF |
| receiver (CIA Receiver) | 0xFC7E1 | CTR-H-RCVR |

## Apps

Each app keeps its own notes in `apps/<name>/CLAUDE.md` (design, systems, source map, art, save format, plans). Read that
file before working on an app. This file holds only workspace-wide 3DS notes.

Sessions are started in the workspace root (`C:\Users\Jackson\3ds`), and that's intended: Claude's auto-memory is stored per
starting folder, so starting inside an app folder would lose it. The shell resets to the root between commands, so use absolute
paths and put the `cd` inside the build command itself rather than relying on an earlier `cd`.

| App | Folder | Notes | What it is |
|---|---|---|---|
| meadowvale | `apps/meadowvale/` | `apps/meadowvale/CLAUDE.md` | farming + reputation game (citro2d) |
| I Just Hit My Head | `apps/ijusthitmyhead/` | `apps/ijusthitmyhead/CLAUDE.md` | first-person dream wandering (citro3d + citro2d) |
| Crappy Crafty | `apps/crappycrafty/` | `apps/crappycrafty/CLAUDE.md` | original block-building survival game for the old 3DS (citro3d + citro2d) |
| CIA Receiver | `apps/receiver/` | `apps/receiver/CLAUDE.md` | dev tool: installs `.cia` files sent from the PC over Wi-Fi (`make send`) |

**Shared code:** `shared/text.c` + `text.h` (BOM/CRLF-safe line reading, comments, numbers, `text_settings()` for
`key = value` files), used by I Just Hit My Head and Crappy Crafty. An app uses `shared/` by adding `../../shared` to its
Makefile's `SOURCES` and `INCLUDES`. After moving a source file there, delete the app's stale `build/<name>.d` and
`.o`, or make fails with "No rule to make target .../source/<name>.c".

## Git and GitHub

- The whole workspace is one git repo, pushed to the **public** repo https://github.com/Bonesoflazy/3ds-homebrew (branch `main`,
  remote `origin`, SSH). Commit and push only when the user asks.
- Commits must use the repo-local identity `Noelle Whipple <212815950+Bonesoflazy@users.noreply.github.com>` (already set in
  `.git/config`). Never commit with a personal email: the repo is public.
- Before committing, check that nothing personal or secret is staged. `.gitignore` keeps out build outputs, `**/romfs/gfx/` (generated
  `.t3x`) and `tools/bin/`. `.gitattributes` keeps text files LF (shell scripts break with CRLF) and `.bat` files CRLF.
- **Downloads go in GitHub Releases, never in git.** Do this only when the user asks: commit and push, rebuild, then run
  `gh release create vX.Y <app>.cia <app>.3dsx -R Bonesoflazy/3ds-homebrew --target <FULL commit sha> --title ... --notes-file -`
  (a short SHA is rejected with "target_commitish is invalid"). Scan the binaries for personal strings first (e.g.
  `grep -a -iE "users|gmail"`). Meadowvale's version number follows its update number: v0.2 = Update 2 (festivals).
- GitHub CLI: `C:\Program Files\GitHub CLI\gh.exe` (installed with winget). It may not be on the PATH of an already-open shell, so
  call it by full path if `gh` isn't found.

## Testing and deployment

- **Fast loop:** build the `.3dsx`. On the 3DS, open Homebrew Launcher and press **Y** (netloader). On the PC, run `3dslink <name>.3dsx`
  (or `3dslink -a <3ds-ip> <name>.3dsx`). Output from `printf`/stdio redirected with `3dslink -s` shows up on the PC.
- **Emulator:** open the `.3dsx` or `.cia` in Azahar for quick checks. Real hardware remains the final check, because Azahar does not match
  timing, service behaviour or New-3DS-only features exactly.
- **Claude testing in Azahar:** `tools/emu.ps1` (PowerShell 5.1, run with `powershell -ExecutionPolicy Bypass -File tools\emu.ps1 ...`):
  `-Action launch -Rom <full path to .3dsx>` (kills any running Azahar first), `-Action shot -Out <png>` (brings the window to
  the front and screenshots it, then Read the PNG), `-Action hold -Keys Up,Q -Ms 800` (holds keys; names from
  `System.Windows.Forms.Keys`; `-Keys "G,Q"` presses both in the same frame), `-Action tap -X 160 -Y 120` (clicks
  at a bottom-screen touch position: it finds the bottom screen in a screenshot, so it follows the window's size and
  layout), `-Action stop`. Wait ~8 s after launch before the first shot. Azahar's default keyboard map:
  Circle Pad = arrow keys, D-pad = T/F/G/H, A = A, B = S, X = Z, Y = X, L = Q, R = W, ZL = 1, START = M, SELECT = N
  (from `%APPDATA%\Azahar\config\qt-config.ini`). The window must stay
  visible on screen while shooting (CopyFromScreen). Azahar runs homebrew fine with the system font and no dumped files.
  These actions take over the user's screen, keyboard and mouse, so use them only when the user isn't working.
- **Quiet testing (preferred; the user works on the same PC):** `-Action quiet -App <sd folder> -Rom <full .3dsx path>
  -Script <test script> -Out <folder> -TimeoutSec N`. It copies the script to `sdmc:/3ds/<App>/autotest.txt`, starts
  Azahar on its own **hidden desktop** (`CreateDesktop` + `STARTUPINFO.lpDesktop`, minimized, not activated: Windows
  only shows the input desktop, so nothing ever appears or takes focus), waits until the game's log ends with "end",
  kills Azahar and converts the game's BMP screenshots to PNG. It prints the log and "took focus: no". The app does
  the rest: it plays the script instead of reading HID, writes screenshots from its own framebuffers
  (`gfxGetFramebuffer`, column-major BGR8), logs, and **never exits after a script** (it idles forever: an app that
  exits makes Azahar bring its window to the front). Crappy Crafty's `source/input.c` is the model (commands listed
  at its top); I Just Hit My Head has a smaller copy (no touch screen; it keeps running with nothing pressed after
  the script). Copy one for another app. Mute Azahar first, as below.
- **CIA install, the quick way (2026-12-07):** open **CIA Receiver** (`apps/receiver`, installed once by hand) on the 3DS and
  leave it waiting; then `make send` in any app's folder rebuilds what changed (nothing, if the `.cia` is up to date),
  finds the 3DS (a UDP broadcast it
  answers; else the address that worked last time, in `tools/bin/receiver_ip.txt`; `make send IP=x.x.x.x` to give
  it) and sends it with `tools/send_cia.py` (Python, standard library; run with the full path above). The 3DS
  installs it and keeps waiting; **the user starts the game from the HOME Menu themselves** (they asked for that:
  no jumping into the game). `tools/send_cia.bat`: drop `.cia` files on it. Port 5055 (TCP files, UDP discovery).
  **`send.bat`** in each app's folder (the user's request, 2026-12-07) is `make send` as a double-click: it `cd`s to
  its own folder and runs devkitPro's bash with `CHERE_INVOKING=1` (so the login shell stays there; no hard-coded
  path), `send.bat 192.168.x.x` gives the address, and it pauses at the end. The same file works in every app.
  Every app's Makefile has the `send` target; a new app needs it too (copy the `SEND_CIA`/`PYTHON` lines and the
  rule, and `send.bat`). Checked in Azahar (its sockets are the PC's, so the sender reaches it at the PC's own address): broadcast
  discovery, installs of all three games, replacing an installed copy, and refusing a non-CIA file.
  **Works on the real 3DS** (2026-12-07: ijusthitmyhead.cia, 1.4 MB, found by broadcast at 192.168.86.173,
  sent and installed in 8.5 s, about 170 KB/s). Claude: run `make send` only when the user says CIA Receiver is open.
- **CIA install by hand:** copy the `.cia` to the SD card and install it with a CIA manager (an FBI fork such as NSA, or GodMode9). It then appears on
  the HOME Menu. Uninstall it the same way, or from System Settings → Data Management.

## Conventions for Claude

- **Keep the CLAUDE.md files up to date as you go.** In the same change that alters behaviour, layout, tuning, save format, file
  formats, art cells or plans, update the app's own `apps/<name>/CLAUDE.md`. Workspace-wide things (toolchain, build pipeline,
  RSF/UniqueId registry, general 3DS gotchas) go in this file, and app-specific notes never do: this file only points to each app.
  Add any hard-won general lesson to "Gotchas learned on this machine". Before telling the user a change is done, check that nothing
  in either file has gone stale because of it.
- Before starting a new app, copy `template/` to `apps/<name>/`, assign the next free UniqueId, record it in the registry above, add
  the app to the Apps table, and give it its own `apps/<name>/CLAUDE.md`. `template/` doesn't exist yet. Until it does, copy
  `apps/ijusthitmyhead/`'s Makefile, `build_cia.bat` and `meta/app.rsf` (RSF with RomFS). Drop the Makefile's world-texture
  rule if the app has no `gfx/textures/`, and change the names, `APP_*` fields, RSF Title, ProductCode and UniqueId. App folder names must have no spaces, because Make breaks on them.
- Keep apps buildable with a plain `make` and `make cia` from their own directory. Don't add other build systems (CMake etc.) unless asked.
- Use libctru APIs (`gfxInitDefault`, `aptMainLoop`, `hidScanInput`, `romfsInit`, …) and the citro2d examples in
  `C:\devkitPro\examples\3ds` as the reference. Check them before guessing at an API.
- Handle exit cleanly (START to quit, and `aptMainLoop()` returning false). A CIA that never returns to the HOME Menu is painful to test.
- Don't commit binaries or build outputs. Don't download tools from unofficial mirrors without telling the user which source was used.
- Don't recreate existing commercial games or use their assets. Original designs only.

## References
- devkitPro getting started: https://devkitpro.org/wiki/Getting_Started
- 3dbrew dev environment: https://www.3dbrew.org/wiki/Setting_up_Development_Environment
- 3dbrew homebrew tools list: https://3dbrew.org/wiki/Homebrew_Libraries_and_Tools
- makerom docs: https://3dbrew.org/wiki/Makerom and https://github.com/3DSGuy/Project_CTR/blob/master/makerom/README.md
- libctru docs: https://libctru.devkitpro.org/
- Example CIA-capable template: https://github.com/TricksterGuy/3ds-template
