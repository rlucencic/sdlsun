<h1 align="center">sdlsun</h1>

<p align="center">
  <b>Sun's SPARCstation 1, 2 and 20 in an SDL 3 window on Linux, macOS or Windows</b>.<br>
  Sun4c (SPARCstation 1 / 2) and sun4m (SPARCstation 20) workstations: SPARC v7/v8, sun4c MMU &amp;
  SRMMU, SCSI, Ethernet and bwtwo/cgthree framebuffers, on the sdlemu runtime of the esp32emu
  family's desktop emulators.
</p>

## Status

The boot PROM 2.9 and SunOS 4.1.4 (installed from its CD) run on SPARCstation 1 and 2 with a bwtwo
or cgthree framebuffer in SBus slot 3 (their FCode PROMs our own), Type 4 keyboard and mouse
(SunOS's console and SunView). SPARCstation 20 (`sun4m`, OpenBoot 2.25) boots Solaris 2.6 from
SCSI disk to the CDE desktop on cgthree. Without a framebuffer (the setup's
Framebuffer: None) the window is a terminal on the serial port ttya. SCSI disks, a CD-ROM and the
floppy take images. The Ethernet is on a NAT of the computer's own (no privileges needed): SunOS
reaches this computer at 192.0.2.2 and the internet beyond, and `telnet localhost 2324` reaches
SunOS. Sound: SunOS's /dev/audio (the Am79C30A's 8 kHz mu-law) plays through the computer's
speakers. The machine itself is [esp32sun](../esp32sun)'s (the M5Stack Tab5's project, built here
too): its [TODO.md](../esp32sun/TODO.md) has the roadmap.

## Solaris 2.6 on the SPARCstation 20

Tested with OpenBoot 2.25, 64 MB, cgthree and Solaris 2.6 5/98 Desktop SPARC.
Attach a blank SUN1.0G image as sd0 (target 3) and the installer ISO as CD-ROM.
Press Pause for OpenBoot and enter `boot cdrom - w` for text installation.
The installer may exit with signal 11 on a disk with no label. At its shell run
`format`, select the **blank** c0t3d0, accept the label, quit and run `suninstall`.
The End User System Support cluster fits with automatic layout.

With networking enabled, use host ss20, address 192.0.2.15, no name service
and the default class C mask. After installation eject the ISO and use
`boot disk`. In a CDE terminal, `df -k /` should show c0t3d0s0 and
`ping 192.0.2.2` should report the gateway alive. Use `/usr/sbin/halt`
and wait for the OpenBoot prompt before closing the emulator.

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

- **The boot PROM**: place dumps into `~/sdlemu/sun/roms/`:
  - SPARCstation 1: 128 KB (`SS1V29.ROM`, `ss1v29.bin`; version 2.9).
  - SPARCstation 2: 256 KB (`SS2-29.ROM`, `ss2-29.bin`; version 2.9).
  - SPARCstation 20: 512 KB (`SS20-225.ROM`, `ss20-225.bin`; OpenBoot 2.25).
- **SunOS / Solaris**: SunOS 4.1.1–4.1.4 (CD-ROM) for SPARCstation 1/2; Solaris 2.6 (CD-ROM) for
  SPARCstation 20. Images go into `~/sdlemu/sun/`.

## Licence

MIT (the code here). The firmware and operating systems it runs have their own owners.
