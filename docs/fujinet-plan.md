# The FujiNet browser: plan

A GEM program for a FujiNet on the serial bus.  It browses the TNFS
hosts the FujiNet knows, walks their folders, and mounts a disk image
into one of the eight drive slots.  It also shows and sets the
FujiNet's Wi-Fi and host list, which makes it the "FujiNet
configurator" that the 0.19 notes promised.  It is one kit program
built for both CPUs: `FUJINET.PRG` for the 65C816 and `FUJINET.G6A` for
the 6502.  On the 6502 it is the first application beyond the desktop
and the Control Panel.

## What the FujiNet takes

Everything here comes from the FujiNet's own sources, read 2026-11-27:
`fujinet-firmware` 3a30a5f (`include/fujiCommandID.h`,
`lib/device/fujiDevice/`, `lib/device/sio/sioFuji.*`) and `fujinet-lib`
e90dd5f (`include/fujinet-fuji.h`, `fujinet-const.h`).  Both are GPLv3.
We take the protocol from them, the way the ST's sources are taken: as
a specification.  No code is copied.

The FujiNet answers as SIO device **$70**, unit 1.  Every command is an
ordinary SIO frame: DCOMND is the command, DAUX1 and DAUX2 carry its
parameters, and the payload is a read, a write or nothing.

| Command | DCOMND | AUX1 / AUX2 | Data |
|---|---|---|---|
| Read host slots | $F4 | -- | read 8 x 32: host names, NUL-padded |
| Write host slots | $F3 | -- | write 8 x 32 |
| Read device slots | $F2 | -- | read 8 x 38: host slot, mode, 36-byte file name |
| Write device slots | $F1 | -- | write 8 x 38 |
| Mount host | $F9 | host slot | -- |
| Unmount host | $E6 | host slot | -- |
| Open directory | $F7 | host slot | write 256: path, NUL, optional filter, NUL |
| Read directory entry | $F6 | max length / flags | read `max length` |
| Close directory | $F5 | -- | -- |
| Set directory position | $E4 | position, 16 bits | -- |
| Set device full path | $E2 | device slot / host << 4 \| mode | write 256: the path |
| Get device full path | $DA | device slot | read 256 |
| Mount image | $F8 | device slot / mode (1 read, 2 read-write) | -- |
| Unmount image | $E9 | device slot | -- |
| Get Wi-Fi status | $FA | -- | read 1 |
| Get SSID | $FE | -- | read 33 + 64: SSID, password |
| Set SSID | $FB | -- | write 33 + 64 |
| Scan networks | $FD | -- | read 4: the count in byte 0 |
| Get scan result | $FC | index | read 33 + 1: SSID, RSSI |
| Get adapter config | $E8 | -- | read 140: SSID, host name, IP, gateway, mask, DNS, MAC, BSSID, firmware version |

**A directory entry** is a NUL-terminated name, with `/` on the end of
a folder.  Two bytes of $7F mean the listing is over.  With AUX2 bit 7
set, 13 bytes come first:

- the date and time, 6 bytes, the year counted from 1970;
- the size, 4 bytes, little-endian;
- a folder flag;
- a truncated flag;
- the media type.

AUX2 $C0-$FF asks for a block of entries in one frame.  That is faster,
but it is a later step.

## What gem4xe needs first

**A program cannot send an SIO frame today.**  The kernel's `sio_devt`
(`src/sys/cio.c`) does it for disks and for the clock, with the timer-1
sampler stopped and resynchronised around the call.  That is the
MiSTer fix from test-d6sio.  A program must go through the same path,
never through SIOV of its own.

So step 2 adds one gem4xe GEMDOS call, numbered next after Drwsec:

    LONG Dsio(WORD dev, WORD cmd, WORD aux, WORD dir, void *buf, WORD len)
    GD_DSIO 0x1FB

- **Only device $70** is accepted at first.  Anything else answers
  `EINVFN`.  A program must not be able to write sectors behind G4DOS's
  back.  The network devices $71-$78 can be allowed later, if a program
  wants them.
- `len` is at most 512: the device slots are 304 bytes.  The kernel copies the buffer through a bank-$00
  bounce buffer, so the program's buffer may be far on both CPUs.
- The SIO status is the answer: 1 is OK; anything else is the OS's
  error, which comes back negative.

## Steps

1. **A FujiNet the gates can reach.**
   - Altirra has none built in.  FujiNet-PC (the firmware built for
     Linux) talks NetSIO to Altirra through a custom device.  Our
     AltirraSDL does compile the custom device; whether NetSIO works
     through it has not been tried.
   - Set it up with a local `tnfsd` serving a fixture folder: a few
     folders, ATRs, a long name and an empty folder.
   - If NetSIO cannot be made to work, the fallback is a stand-in $70
     device written as an Altirra custom device script.  It would
     answer the commands above from a fixture.
   - DONE when a bridge script reads the host slots and lists the
     fixture folder.
   - **Probe passed 2026-11-27**, not yet a gate.
     - The rig:
       - FujiNet-PC 3a30a5f, built with CMake, `-DFUJINET_TARGET=ATARI`,
         against Arch's mbedtls3.
       - Its config sets `[BOIP] enabled=1 host=localhost` and Host1 =
         SD; the SD folder holds the fixture.
       - The NetSIO hub (`python3 -m netsiohub`, from
         fujinet-emulator-bridge 59d41f8) on UDP 9997 and TCP 9996.
       - AltirraSDL with `--adddevice custom,path=.../netsio.atdevice`.
     - Through SIOV from a 64K XL, every command answered with status
       1:
       - Read host slots and Read device slots: "SD", and eight empty
         drives (host $FF).
       - Mount host and Open directory `/GAMES/`.
       - Read directory entry with AUX2 $80: `DEMOS/` (folder flag 1),
         `calc2.atr` (size 327696, media 1), `edit-test.atr`, then
         $7F $7F.
       - Close.
     - Without the hub, every command times out (status 138).
     - FujiNet-PC exits with 75 ("restart me") after a minute with no
       hub; it must be run in a loop, as its own `run-fujinet` does.
2. **Dsio**, in `src/sys/gemdos.c` for both CPUs, with the kit's
   binding.
   - A host test checks the argument checks and the bounce copy.
   - A gate on each CPU sends a frame and gets the answer from step 1.
   - Break-run: send to device $31 and see `EINVFN`.
   - **Built 2026-11-27**, committed in b177175.
     - The call is `Dsio(dev, cmd, aux, dir, len, buf)`: `dir` is
       DS_NONE, DS_READ or DS_WRITE, and `buf` comes last, as in
       Drwsec.  It answers 0, EDRVNR, EUNCMD or ERROR; the kit gains
       TOS's `ERROR` (-1).
     - The kernel side is `sio_fuji` in `src/sys/cio.c`.
     - Both systems build with it, and the binding test covers it.
     - `make test-dsio` (`tests/emu/dsio_fuji.py`) passes on the
       65C816 against the step-1 rig.  It is not in `make test`.
     - The 6502 has no GEMDOS runner, so its path is first gated by
       the browser itself, in step 4.
     - Break-run: with the copy back to the caller removed, every read
       came back as the fill pattern.
   - **Found:** opening a missing folder does not come back as ERROR.
     - The FujiNet answers the first try with an error.  The OS's SIO
       then retries the command once, and that retry's 256-byte data
       frame is not taken, so the call ends in a timeout (EDRVNR).
     - This was seen over NetSIO; whether a real FujiNet does the same
       is not known.
     - So the browser must ask the FujiNet again (Read host slots)
       before it says there is none.
3. **The protocol in C**, `src/apps/fujicmd.c`: one function per
   command in the table.
   - **No structs.**  Every layout is a byte buffer and offsets in
     `fujicmd.h`, because a struct's size is two numbers under cc65816
     (B7) and cc6502 pads differently again.
   - Each call that takes a buffer is a macro through `FAR_ARG`, as the
     kit's calls are, so a program passes a near or a far buffer on
     both CPUs.
   - **Built 2026-11-28**: compiles clean under cc65816
     and cc6502, and qscan, farscan and b6scan find nothing.  It is not
     linked into anything yet; the browser in step 4 is its first user
     and its gate.
4. **The browser.**
   - One window lists the eight host slots.  Opening a host lists its
     root, and opening a folder goes down a level.  A Close box at a
     folder goes up a level.  The info line shows the path and the
     count.
   - A disk image is mounted with a dialog: drive D1:-D8:, read-only or
     read-write.  The program sets the device path, mounts the image,
     and writes the device slots back so the FujiNet keeps the slot
     after a reboot.
   - A Drives window lists the eight device slots, with Eject.
   - **Built 2026-11-29**: `src/apps/fujinet.c`, `tools/fujirsc.py`;
     FUJINET.G4A and FUJINET.G6A from the one source.
     - The drives are a **view of the one window** (View > Drives), not a
       second window: half the code, and the same list drawing.
     - **Nothing is written back.**  The firmware's Set device full path
       and Unmount image both save its config themselves
       (`fujiDevice.cpp`), so Write device slots is not needed.  Read
       device slots names the image without its folder, and sets bit 6
       of the mode when it is in (`FN_MODE_MOUNTED`).
     - **Which drives the dialog offers:** never D1:, the system's (the
       Atari boots from it, and it is every DOS's default drive), and
       no drive in the system's drive map (Dsetdrv's answer) that the
       FujiNet does not hold, since two devices answering as one drive
       collide.  The map is the system's guess, D1: and D2:, until the
       desktop's Install devices asks every drive.  Asking here with
       Dprobe would cost about a second for each absent drive.
     - A name the FujiNet cut short (its truncated flag) is not
       offered for mounting.
     - Gates: `make test-fuji` (65C816, G4DOS appliance floppy) and
       `make test-fuji6` (6502, the system's first program), each
       starting its own FujiNet-PC and hub on a copy of the fixture
       folder (`tests/emu/fujirig.py`), so a mount never stays in the
       rig's config.  Break-runs: mount without Set device full path,
       and eject without Unmount image, each fail.  Not in `make test`
       until step 7.
     - The 6502 build links `b6_mul16to32` (`src/sys6502/mul6502.s`)
       itself.  The kit's `Makefile.6502` does not, so a kit program
       that makes a 16 x 16 -> 32 product fails to link: a kit gap,
       not fixed here.
     - b6scan and b6asm now scan FUJINET's 6502 code.
5. **Settings.**
   - A dialog edits the host slots.
   - A Wi-Fi dialog shows the status and the adapter config (IP and
     firmware version), scans for networks and picks one.
   - The password is typed, sent once and never kept or shown.  The
     FujiNet's own Get SSID answers with it, so the program blanks it
     before anything is drawn.
   - **Built 2026-11-29**: Options > Hosts... (^K) and Wi-Fi... (^W).
     - The program **never sends Get SSID**: the network it is on comes
       from Get adapter config, so the stored password never reaches the
       Atari at all.  The typed one is sent once in Set SSID's frame,
       then that frame and the dialog's field are both zeroed.
     - The password field takes 36 characters, the most a 50-column
       dialog holds; a WPA passphrase may be up to 63.  Longer ones
       cannot be typed here yet.
     - Up to eight networks from a scan, as radio buttons; the one the
       FujiNet is on is picked when the scan finds it.
     - FujiNet-PC's Wi-Fi is a stand-in (`fnDummyWiFi.cpp`): it is on
       "Dummy Cafe", a scan finds "Dummy Cafe 0" to "15", and Set SSID
       always succeeds.  So the gate proves the frames and the dialog,
       not a real join.
     - Gates (`test-fuji`, `test-fuji6`): a name typed into slot 2 is in
       the FujiNet's config and the hosts view; the Wi-Fi dialog shows
       the network, the firmware and the scan; Connect puts the network
       and a made-up password in the FujiNet's config; and the program's
       variables (all of them, near and far, read whole) hold the
       password nowhere afterwards.  Break-run: with the frame not
       wiped after sending, that check fails.
     - On the 6502 the settings code is in bank 2 (bank 1 has 1.2 KB
       left).  b6asm found cc6502's forwarded-argument bug in
       `dialog()`: the dialog ran but was never drawn.  The cure is
       objc.c's, a volatile zero ORed in.
6. **Mounting under a running system.**  This is the risky step.
   - The disk in a slot changes under G4DOS and under any open drive
     window.  The program tells the kernel that the drive's media
     changed, so G4DOS drops what it had cached and the desktop
     redraws that drive's window.
   - Remounting **the drive the system was booted from** is refused,
     with an alert saying why.  The 6502 system still loads its
     resources and the Control Panel from it.
   - A gate mounts an image into D2:, opens D2:'s window, and sees the
     new disk's files.
   - **Built 2026-11-29**, differently from the above in two places:
     - **No redraw message is needed.**  The desktop is not running
       while FUJINET is: it ends when a program starts and lists its
       windows again when it comes back.  What was needed was below it:
       the caches of the disk that was in the drive.
     - **In Dsio itself, for every program:** Set device full path,
       Mount image and Unmount image answer EACCDN while a file is open
       on that drive (an OS IOCB open on a D: handler for the unit, or a
       file the kernel's SDFS layer has there, `sdc_busy`), and after a
       mount or an eject the SDFS engine forgets the unit
       (`sdc_forget`).  Its own look at sector 1 takes two disks of the
       same size, root and bitmap for one, and would go on reading the
       old directory: `test-dsio`, break-run, listed disk A's files
       after disk B went in.
     - **A G4DOS bug, older than FUJINET:** G4DOS read a disk's sector 1
       at every open and forgot its data buffer then, but not its map
       buffer, so after any disk change (a FujiNet mount, or a floppy
       swapped) a directory whose map page was at the same sector was
       read through the OLD disk's map.  Fixed in `fd_super` for one
       byte (G4DOS has one left now): the map buffer's unit set to 0.
       `make test-fdswap` (in `make test`) lists D3:, swaps the disk,
       lists again; without the fix the second listing was the new
       disk's first ten names of fourteen.
     - D1: is refused as the system's drive (step 4).
     - FUJINET answers a refused mount or eject with an alert that a
       file is open there.
     - **Mount and reboot is not built.**  gem4xe has no cold start
       under GEM (DOS's `reboot` says "quit GEM first"), and one means
       putting each kind of machine back first -- the Rapidus, PORTB or
       Axlon banks, the VBXE -- which real hardware has to prove.  Its
       own step, if wanted.
7. **Ship it.**
   - The program goes on the applications floppy and on the 6502
     floppy.
   - Gates: `test-fuji` on the 65C816 and `test-fuji6` on the 6502,
     both in `make test`.
   - A section in the guide, and a row in docs/gates.md.
   - **Built 2026-11-30**: FUJINET.PRG and .RSC in `\APPS\` on the
     applications floppy and the card (mkcf's APPS, mkdist's list, the
     Makefile's APP_DEPS), FUJINET.G6A and FUJINET.RSC in the 6502
     floppy's root (mkfloppy's G6502).  `test-dsio`, `test-fuji` and
     `test-fuji6` are in `make test`, each starting its own FujiNet-PC
     and hub (`tests/emu/fujirig.py`; `FUJINET_BIN`, `NETSIO_HUB` and
     `NETSIO_DEV` say where they are on another machine).  The guide
     has a FUJINET paragraph (tools/dist/README.md) and its files in
     the table; docs/gates.md has the three rows.

## Open questions

- **The name on the desktop:** decided 2026-11-27, "FujiNet".
- **Mount and reboot:** decided 2026-11-27, yes.  A *Mount and
  reboot* button in the mount dialog mounts the image into D1:, writes
  the device slots, turns the FujiNet's CONFIG boot off (Config boot
  $D9, AUX1 0) and cold-starts the machine.  It asks first, because
  anything unsaved is lost.  This is the one case where D1: may be
  replaced, since nothing of the running system survives it.

## Risks

- **The serial bus.** Every frame goes through the path test-d6sio
  gated, but no gate has had a real FujiNet on it.  Real hardware
  is the only test for timing.  The 600XL tester also has a SUBCart on
  the same bus.
- **Speed.** A directory of 200 entries is 200 frames of about 40
  bytes at 19,200 baud: a few seconds.  The block mode in step 4's
  follow-up is the cure if it is too slow.
- **The 6502's room.** The program must fit the 6502's banks with the
  desktop loaded.  How big it may be is measured in step 4, not
  guessed.
