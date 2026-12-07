# sdlsun: Sun's SPARCstation 1 on sdlemu

A sun4c workstation emulator (the SPARCstation 1, Sun 4/60, first) on the
shared desktop runtime `../sdlemu` (its CLAUDE.md: the runtime, the Pi, the
console, the matrix). **The machine and its CPU are esp32sun's**
(`../esp32sun/components/sun4c` and `sparc`, platform independent): the
user's order (2026-12-04) puts the Tab5 first, so the cores, their tests,
the host runner, the plan, the hardware reference and the roadmap live in
`../esp32sun` (its CLAUDE.md and TODO.md); this repo is the SDL glue
(`src/main.c`, `src/settings.c`) and its own `TODO.md`.

Portable C, CMake, the runtime's conventions (settings through
`emu/nvs.h`, section `sun`; the data folder `~/sdlemu/sun`, its `roms/` the
boot PROM).

## Build and run

```sh
PKG_CONFIG_PATH=~/.local/sdl3/lib/pkgconfig cmake -S . -B build -G Ninja && cmake --build build
build/sdlsun --help
```

On the Linux PC SDL 3 is in `~/.local/sdl3` (`LD_LIBRARY_PATH` to its
`lib` to run). Headless: `SDL_VIDEO_DRIVER=offscreen`, a scratch data
folder (`-d`) and settings (`XDG_CONFIG_HOME`), the console on a port of
its own (`-p`): `i`, `status`, `window x.png`. The Pi: `../sdlemu/tools/pi.sh
sdlsun build` (in sdlemu's build matrix: `ci_build.sh --run sun`).

The cores' tests are esp32sun's: `make -C ../esp32sun/components/sparc/test test PYTHON=<python>`
(LLVM 18's `llvm-mc`/`llvm-objcopy` for the assembled programs and the
disassembler's round trip; `diff.py` wants Unicorn 2 in that Python,
`pip install unicorn` in a venv: its SPARC is QEMU's, a test oracle only,
nothing of it in the emulator). Unicorn's API sets and reads Y as a no-op
and shows only PSR's icc: `diff.py` goes through `wr`/`rd` instructions
and leaves windows and traps to `programs.py`.

The machine's tests: `make -C ../esp32sun/components/sun4c/test test` (test PROMs of
our own in `t_*.S`, assembled by clang's preprocessor and llvm-mc at
address 0, no linker: labels by branches, absolute addresses as numbers;
`prom.h` has the conventions). The real PROM on the host:
`make -C ../esp32sun/components/sun4c/host`, then `build/sun_host <PROM> [ms]` with
`SUN_TRACE=<n>`, `SUN_TRACE_AT=<k>`, `SUN_RING=<n>`, `SUN_STOP=<pc>`,
`SUN_STOP_ERROR`, `SUN_RAM_MB`, `SUN_IO` (`host_main.c`). The PROM 2.9 runs
linked at 0xFFE80000 (boot state's fetches find it at any address); ttya's
output goes to the host runner's stdout. Since 2026-12-05 it passes its
probes, prints its banner (~9 s) and boots from the network for ever (no
network emulated): `SUN_TYPE='12500:\B;13000:n;21000:\r;22000:.version\r'`
breaks into its monitor (`\B`, a break on ttya), asks for `ok` and types
(the first line after `n` is lost: a blank one first).

The drives (since 2026-12-05, as esp32sun's on the Tab5): images in the
data folder's `sun/` (`.img`, `.iso`), sd0 (SCSI 3), sd1 (SCSI 1), the
CD-ROM (SCSI 6), the floppy (diskettes by size); read and written in place
through esp32sun's `diskcache.h` window, flushed every second and at the
end; blank disks of format.dat's sizes (SUN0424 the default). An image on
the command line goes into the first drive that takes it. SunOS 4.1.4
installed (esp32sun's `docs/sunos-install.md`) boots to `ss1 login:`
headless: `sdlsun -S -d <dir> <dir>/sun/SUNOS414.IMG`, the console's `B`,
`T n`, a blank `T \n`, `T boot disk\n` (`warp` speeds it up). esp32emu's
`scsi` (the 53C90's targets) and `diskspace` are among the cores: the
status shows each disk's free space (the Sun label's UFS partitions, as
df counts them) and "Free RAM" while SunOS runs (esp32sun's `sunos.h`:
the kernel's freemem of physmem).

The Network row (`net`: 0 off, 1 on, the default; 2026-12-07): the
LANCE's cable on esp32emu's usernet, a NAT in user mode (192.0.2.0/24:
the gateway 192.0.2.2 is this computer's 127.0.0.1 and the way out, DNS
at 192.0.2.3, the default route announced by RIP); this computer's
127.0.0.1:2324 goes to SunOS's telnet (sdlsgi takes 2323), or the ports
`SDLSUN_FORWARDS=<port>:<SunOS's port>[,...]` lists. SunOS needs le0's
address once (esp32sun's docs/sunos-install.md, "The network"); the web
page's Network row shows SunOS's address as seen, connections, frames.

Sound (2026-12-07): esp32sun's Am79C30A sends a sample at 8 kHz while
SunOS plays; each frame hands the runtime its share (121-122: the chip's,
the last held over a short gap, silence when idle) through a ~5 Hz
high-pass (the coupled analog output); `audio_hz` 8000, SDL resamples.
The Type 4's beeper (its bell, its clicks: esp32sun's `sunkbd_sound()`)
is mixed in. The web page's Sound row: idle or playing, SunOS's output
gain, speaker or headphones. Checked headless with SDL's disk driver: SunOS's tone from a
diskette comes out at its frequencies, whole (esp32sun's TODO, item 4).

The app (since 2026-12-05): the setup row Framebuffer (None: a server,
the console on ttya; bwtwo, the default, or cgthree (256 colours): esp32sun's
SBus slot 3 cards with their own FCode, the Type 4 keyboard and the mouse
with them). The window shows
the framebuffer once its video comes on (the PROM's console, SunOS's,
SunView), else a terminal on ttya (esp32emu's `term`; the serial chip is
esp32emu's `z8530` too, both through `sdlemu_add_cores()`). The keyboard
types into what's shown: the Type 4 by position (esp32sun's
`sunkbd_from_hid()`; the arrows as its keypad R keys) or ttya; Pause is the
abort either way (Stop-A, a break). The mouse (a click in the window grabs
it) is the Sun mouse; SunOS's speed probe takes its first moves (esp32sun's
hardware.md), then SunView's pointer follows. The console's `T <text>`
types where the screen shows (`\n` Return), `B` is the abort, `M dx dy
[buttons]` the mouse, `K <hex> 0|1` a key by HID usage, `Y` shows what ttya
printed (8 KB), each ttya line also in the log as `ttya`. SunView: the
image from esp32sun's `docs/sunos-install.md` ("SunView"), `boot disk`,
root, `sunview` (checked headless 2026-12-05: the root menu, a new Shell
Tool, typing; scratch data folder, console port 6411). The machine's cache
RAMs and the framebuffer's memory are the glue's (`cfg.cache_ram`,
`cfg.fb_ram`). The NVRAM is `~/sdlemu/sun/ss1-nvram.bin` (made with an ID
PROM when missing: 08:00:20 and three random bytes, a random serial),
saved each second while changed.

## Firmware and software (not in git)

- Boot PROM 2.9: archive.org's `sunshack_bootroms`, `ss1_v2.9.tar.gz`
  (`SS1V29.ROM`, 128 KB, CRC-32 E3F103A9, SHA-1
  5e95835f1090ea94859bd005757f0e7b5e86181b); a copy in
  `~/Development/sun-dl/2026-12-04/rom/`. Into `~/sdlemu/sun/roms/`.
- SunOS: archive.org's `sunos_202004` (4.0.3C floppies, 4.1.2, 4.1.3,
  4.1.3_U1B, 4.1.4 CD images); 4.1.4 and 4.0.3C in
  `~/Development/sun-dl/2026-12-04/sunos/`, checked against the item's
  MD5s (4.1.4's README gives the unpacked image's).

## Working with the user

- Expects changes built and checked (here, then the Pi), then a short
  report of what was verified and what wasn't.
- Commits in logical increments on `main`, pushed to
  `github.com/rlucencic/sdlsun` (public since 2026-12-05) when the user asks.
- Keep their private data (network names, addresses, disk images) out of
  anything published.
