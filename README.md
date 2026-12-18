<h1 align="center">sdlsun</h1>

<p align="center">
  <b>Sun's SPARCstation 1 in an SDL 3 window on Linux, macOS or Windows</b> (under way).<br>
  A sun4c workstation from 1989: a 20 MHz SPARC, its MMU, SCSI, Ethernet and a framebuffer, on the
  sdlemu runtime of the esp32emu family's desktop emulators.
</p>

## Status

The boot PROM 2.9 and SunOS 4.1.4 (installed from its CD) run on a bwtwo or cgthree framebuffer in
SBus slot 3 (their FCode PROMs our own), with the Type 4 keyboard and the mouse: SunOS's console and
SunView. Without the framebuffer (the setup's Framebuffer: None) the window is a terminal on the
serial port ttya. SCSI disks, a CD-ROM and the floppy take images. The Ethernet is on a NAT of the
computer's own (no privileges needed): SunOS reaches this computer at 192.0.2.2 and the internet
beyond, and `telnet localhost 2324` reaches SunOS. Sound: SunOS's /dev/audio (the Am79C30A's 8 kHz
mu-law) plays through the computer's speakers. The machine itself is
[esp32sun](../esp32sun)'s (the M5Stack Tab5's project, built here too): its
[TODO.md](../esp32sun/TODO.md) has the roadmap.

## Building

The [sdlemu](https://github.com/rlucencic/sdlemu), [esp32emu](https://github.com/rlucencic/esp32emu)
and esp32sun repositories cloned beside this one, SDL 3.4 or newer, CMake and Ninja (on Windows
sdlemu's `tools\win_build.ps1 -Machines sun`, with Visual Studio's C compiler):

```sh
cmake -S . -B build -G Ninja && cmake --build build
build/sdlsun --help
```

## Firmware and software

Neither is included: both are Sun's (now Oracle's) and have never been released for free use.

- **The boot PROM**: a dump of the SPARCstation 1's EPROM (128 KB; version 2.9 is the last), from
  your own machine or an archive, into `~/sdlemu/sun/roms/`. The emulator finds it by name
  (`SS1V29.ROM`, `ss1v29.bin`) or by its size and contents, and says which version it is.
- **SunOS**: 4.0.3C was the SPARCstation 1's first release (floppies), 4.1.1 to 4.1.4 (Solaris 1.x)
  came on CD-ROM for sun4c too. Images go into `~/sdlemu/sun/` once SCSI is in (phase 5).

## Licence

MIT (the code here). The firmware and operating systems it runs have their own owners.
