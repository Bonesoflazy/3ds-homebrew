# CIA Receiver (apps/receiver)

A development tool, not a game: it installs `.cia` files sent from the PC over Wi-Fi, so a new build reaches the
HOME Menu without ftpd and FBI. Asked for by the user on 2026-12-07 ("skip the long process of using ftpd to copy
the files over then installing by hand with fbi"). They chose a receiver app (over building it into each game, or
FBI's own remote install) and asked that it **not** jump into the game afterwards: they start games from the HOME
Menu themselves.

## Use
1. Install `receiver.cia` once by hand (FBI). It's "CIA Receiver" on the HOME Menu.
2. Open it on the 3DS. The top screen shows its address and port 5055, the bottom screen what it installed this session.
3. On the PC, in any app's folder: `make send` (builds the `.cia`, then runs the workspace's `tools/send_cia.py`).
   Or double-click `send.bat` in the app's folder (the same thing), or drop `.cia` files on `tools\send_cia.bat`. It keeps waiting for more; START goes back to the HOME Menu.
   HOME is blocked while a file is coming in (leaving would cut the connection mid-install).
It can update itself too (`make send` here): like FBI it doesn't delete its own running copy first; the bottom
screen then says "restart me".

## How it works (`source/main.c`, one file)
- **Network** (from devkitPro's 3ds-hbmenu netloader, hardware-tested): `socInit` with a 1 MB `memalign(0x1000)`
  buffer; a UDP socket and a listening TCP socket, both on port 5055 and non-blocking; `gethostid() == 0` means no
  Wi-Fi (it retries every second, and drops back to waiting if Wi-Fi goes away, e.g. the lid is closed).
- **Finding it:** the PC broadcasts `ciarecv?`; it answers `ciarecv!` to the sender's address and port.
- **Protocol** (one file per TCP connection, little-endian): `CIAR`, version 1, name length (1 byte), size (u64),
  the name, the file. When done it answers one line, `OK <title id> <name>` or `ERR <reason>`. On an error it
  answers, `shutdown`s its sending side, and drains what still arrives for up to 2 s before closing: closing with
  the PC's data still coming resets the connection and the PC never saw the answer (found in Azahar with a 3 MB
  file). The PC also checks for an early answer between 64 KB blocks. A good install closes the same polite way:
  on the real 3DS the second send (2026-12-07) installed fine but the PC got the connection closed with no "OK",
  because the socket was closed straight after the answer. Fixed the same day (the next send on hardware got its "OK"); Azahar never showed it.
- **Install** (Universal-Updater's `source/utils/cia.cpp`, hardware-tested): the file is gathered in 256 KB chunks;
  the first chunk gives the title ID (parsed from the CIA's TMD: header, certificate chain, ticket, each padded to
  64 bytes, then the TMD's signature (type, signature, padding) and the title ID at 0x4C of its header); the
  installed copy is deleted if there is one (`AM_GetTitleList`, `AM_DeleteTitle`), then `AM_StartCiaInstall`,
  `FSFILE_Write(..., FS_WRITE_FLUSH)` per chunk, `AM_FinishCiaInstall` (or `AM_CancelCIAInstall` on any error).
  SD or NAND from the title ID (Universal-Updater's rule). The file is never stored on the SD card first.
  Deleting the old copy loses nothing for these apps: their saves are files on the SD card, not system save data.
- **Screen:** libctru's text console on both screens (no art, no RomFS). The console draws RGB565, so the test
  screenshots convert from that.
- **RSF:** `tools/template.rsf` (it already grants `am:net`, `soc:U`, `ac:u`), Title `CIARecv`, `CTR-H-RCVR`, UniqueId 0xFC7E1.

## Testing
Quiet Azahar test (`tools/emu.ps1 -Action quiet -App receiver -Rom ...receiver.3dsx -Script <file>`): a script
line `installs N` makes it log to `sdmc:/3ds/receiver/autotest.log`, screenshot after each install (`install<n>`,
`failed`) and write `end` after N. While it runs (in the background), send from the PC: Azahar's sockets are the
PC's own, so the broadcast finds it at the PC's address. Azahar really installs the titles (they appear under its
`sdmc/Nintendo 3DS/.../title/00040000/`). Checked 2026-12-07: discovery, installing meadowvale, crappycrafty and
ijusthitmyhead (twice: the second replaced the first), and refusing a 300 KB and a 3 MB non-CIA file with the
reason shown on the PC. **Real 3DS, 2026-12-07:** the broadcast found it and ijusthitmyhead.cia (1.4 MB)
installed in 8.5 s (about 170 KB/s over Wi-Fi).

## Art
`meta/icon.png` / `meta/banner.png`: placeholder (a green arrow into a box on dark blue; the banner adds the name),
`meta/banner.wav` two soft rising notes, all drawn by a PowerShell script (System.Drawing) on 2026-12-07; replace freely.
