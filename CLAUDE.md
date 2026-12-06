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

Machine status (installed 2026-12-04, full pipeline verified by building a test `.3dsx` and `.cia`):
- devkitPro at `C:\devkitPro` (its own MSYS2 at `C:\devkitPro\msys2`). `3ds-dev` includes devkitARM r68 (gcc 16.1), libctru 2.7.1,
  citro2d 1.7.0, and citro3d 1.7.1. Examples are in `C:\devkitPro\examples\3ds`.
- `makerom` v0.19.0 and `bannertool` v1.2.2 are in `C:\devkitPro\tools\bin` (on the devkitPro shell's PATH). Copies are in `tools/bin/`.
- `DEVKITPRO=/opt/devkitpro` is an MSYS path, so **always build inside devkitPro's bash** (see below). There is an unrelated MSYS2 at
  `C:\msys64`. Don't use it for 3DS builds.
- Python isn't installed (only the Microsoft Store stub). Use PowerShell (System.Drawing) to generate placeholder PNG/WAV assets.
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
- **Scripted edits:** Git Bash has `perl` (Python does not exist). For multi-spot edits, write the perl script to a file in the scratchpad
  and replace by exact `index()` matches that must occur once. **Never** put `$1` in a double-quoted string passed as a sub argument:
  Perl fills it in before the match, so the matched text is silently deleted (this once dropped 12 lines from a source file).
  Escaping is unreliable too: a `\\n` meant for a C string reached perl as `\n`, even inside a quoted `<<'EOF'` heredoc.
  `q{...}` breaks on unbalanced braces. The robust way is to keep the old/new text in a separate file written with the Write
  tool: pairs separated by a `=====` line, which a small perl script applies with exact `index()` matches.
- **Invisible characters in written files:** a JS escape for U+FEFF (backslash, `u`, `FEFF`) in content passed to the Write or
  Edit tool lands in the file as the literal (invisible) BOM character. In JS write `String.fromCharCode(0xFEFF)` instead, and check new files with
  `LC_ALL=C grep -n '[^ -~	]' file` for stray non-ASCII.
- **PowerShell 5.1** misreads `.ps1` files that contain non-ASCII characters (→, –, ×) unless saved as UTF-8 *with* BOM. Keep generated
  scripts ASCII, or use the Edit tool for CLAUDE.md changes. Give PowerShell functions `[int]` parameters for numbers: an
  untyped `-3` argument arrives as the string "-3", so `$x + $i` concatenates instead of adding.
- **citro2d:** `C2D_Color32()` is not a constant expression, so static colour tables need a macro that packs
  the bytes yourself (e.g. `#define RGBA_CONST(r,g,b,a) ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | ((u32)(a) << 24))`). Tint sprites with `C2D_PlainImageTint`.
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

**Pitfall:** devkitPro's template Makefile only rebuilds a `.t3x` when its `.t3s` changes, not when the PNG changes. Without a fix, edited
art silently ships stale. Every app's Makefile needs this line after the tex3ds rule:
`$(ROMFS_T3XFILES): $(wildcard $(GRAPHICS)/*.png)`

**Pitfall 2:** the `.3dsx` embeds the RomFS, but the template rebuilds it only when the `.elf` or `.smdh` changes, so an edited text
file in `romfs/` silently ships stale in the `.3dsx` (`make cia` always repacks, so the `.cia` is fine). Fix (both apps have it;
every new app's Makefile needs it): after `export _3DSXDEPS ...` add
`export ROMFS_DEPS := $(if $(ROMFS),$(shell find $(CURDIR)/$(ROMFS) -type f 2>/dev/null))` and append `$(ROMFS_DEPS)` to the
`$(OUTPUT).3dsx : $(OUTPUT).elf $(_3DSXDEPS)` rule.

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
  `System.Windows.Forms.Keys`), `-Action stop`. Wait ~8 s after launch before the first shot. Azahar's default keyboard map:
  Circle Pad = arrow keys, D-pad = T/F/G/H, A = A, B = S, X = Z, Y = X, L = Q, R = W, ZL = 1, START = M, SELECT = N
  (from `%APPDATA%\Azahar\config\qt-config.ini`). The window must stay
  visible on screen while shooting (CopyFromScreen). Azahar runs homebrew fine with the system font and no dumped files.
- **CIA install:** copy the `.cia` to the SD card and install it with a CIA manager (an FBI fork such as NSA, or GodMode9). It then appears on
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
