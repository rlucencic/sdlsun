<h1 align="center">sdlsun</h1>

<p align="center">
  <b>Sun's SPARCstation 1 in an SDL 3 window on Linux or macOS</b> (under way).<br>
  A sun4c workstation from 1989: a 20 MHz SPARC, its MMU, SCSI, Ethernet and a framebuffer, on the
  sdlemu runtime of the esp32emu family's desktop emulators.
</p>

## Status

Phase 1 of [TODO.md](TODO.md): the project, its settings and the boot PROM. The machine doesn't run
yet: the SPARC CPU is next. [docs/plan.md](docs/plan.md) has the plan, [docs/hardware.md](docs/hardware.md)
the hardware.

## Building

The [sdlemu](https://github.com/rlucencic/sdlemu) and [esp32emu](https://github.com/rlucencic/esp32emu)
repositories cloned beside this one, SDL 3 (3.2 or later), libpng, CMake and Ninja:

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
