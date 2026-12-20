# sdlsun to-do

The machine's roadmap is esp32sun's ([../esp32sun/TODO.md](../esp32sun/TODO.md)): the cores
(`components/sparc`, `components/sun4c`) live there since 2026-12-04 (the user's order: the
Tab5 first), and sdlsun builds them. This list has the SDL side's own items.

- Done 2026-12-04: the project on sdlemu, its settings (section `sun`: Model, Memory 8-64 MB),
  the boot PROM from `~/sdlemu/sun/roms` (by name or by size and contents, the version from a
  CRC-32 table), the NVRAM in `~/sdlemu/sun/ss1-nvram.bin`, ttya's lines in the log, the console's
  `T` typing into ttya and `Y` showing its output, status rows. Checked headless on the Linux PC
  and built on the Pi 5 (GCC 15, no warnings): the PROM 2.9 to `ok`.
- Done 2026-12-05: a terminal on the window for ttya while there's no framebuffer (esp32emu's
  `term`, with its `z8530`, through `sdlemu_add_cores()`), the keyboard into ttya, the break (the
  console's `B`, the Pause key). Checked headless: the banner, `B`, `n`, `ok`, `banner`.
- Done 2026-12-05: esp32sun's bwtwo in the window (the setup row Framebuffer), the Type 4
  keyboard by position, the grabbed mouse as the Sun mouse, the console's `M` and `K`; SunOS
  4.1.4's console and SunView in it (checked headless: the root menu, a Shell Tool, typing). Left:
  the same with real keys and the mouse in a window here (xdotool). The cgthree the same day
  (SunView in colour, checked headless).
- In sdlemu's build matrix and smoke test since 2026-12-05 (`ci_build.sh --run sun`: built without
  warnings, the setup screen drawn);
  built by sdlemu's macOS job since then, and its smoke test passed on the
  Mac (2026-12-19: the PROM's picture the Pi's).
- Done 2026-12-07: the Network row (esp32emu's usernet). On the Pi 5 (aarch64, built with
  `pi.sh`, run headless, the console through an SSH tunnel): SunOS 4.1.4 at 100% of real time,
  le0 up at boot, ping 192.0.2.2 in 3-21 ms, the default route from RIP, nslookup through
  dns.usernet, HTTP 200 from the internet by address, a telnet from the PC into SunOS through
  the forward (root's shell in 0.7 s).
- Done 2026-12-20: the debugger hook (sdlemu's emudbg) for the SPARC (`sparc_dbg.c`: 32-bit
  addresses, PC/nPC/PSR/WIM/TBR/Y/g0-i7/clocks, disassembly, breakpoints, delay-slot-aware
  `next`/`out`, RAM peek/poke through the MMU; checked live against PROM 2.9 over TCP).
- Done 2026-12-20: SPARCstation 2 (`SUN4C_SS2`, 256 KB `SS2-29.ROM`, `ss2-nvram.bin`, verified
  with SunOS 4.1.4) and SPARCstation 20 (`sun4m`, 512 KB `SS20-225.ROM`, 32/64/128 MB, `cgthree`
  default, `ss20-nvram.bin`, verified booting Solaris 2.6 5/98 Desktop SPARC CD-ROM to the
  graphical OpenWindows installer).
- Done 2026-12-20 on macOS: SS20 debugger pause, registers, step and resume over TCP.
  Fixed the debugger's model name on SS2 and SS20. The SS20 mouse now shares the
  sun4c SCC speed detection and packet timing. Tested movement and a click in OpenWindows.
  Installed Solaris 2.6 on SUN1.0G, verified CDE, le0 and a cold boot with no CD.
  See README.md for the install steps.
- Windows: built with Visual Studio's compiler (x64 and ARM64) and started without ROMs by
  sdlemu's build check since 2026-12-18; not yet run there by hand.
