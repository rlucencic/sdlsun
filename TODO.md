# sdlsun roadmap

The plan, its reasons, dependencies and risks: [docs/plan.md](docs/plan.md).
The hardware: [docs/hardware.md](docs/hardware.md). In order:

1. **Foundation**. Done 2026-12-04: the project beside sdlemu (CMake,
   `components/sun4c`, `src/main.c`), the settings (section `sun`: Model,
   SPARCstation 1; Memory, 8 or 16 MB), the data folder `~/sdlemu/sun`
   (no drives yet), the boot PROM from its `roms/` (by name, else any file
   of the PROM's size with SPARC code at its start; a CRC-32 table says
   the version: 2.9 known), the status rows, logging. Checked headless on
   the Linux PC (offscreen): the setup screen, the PROM found and named, the
   message that the CPU isn't emulated yet; the same on the Pi 5 (built
   with its GCC 15 through `../sdlemu/tools/pi.sh sdlsun build`, no
   warnings). Left: a Mac build, a debugger hook (with the CPU), sdlemu's
   build matrix and smoke test (when the machine shows something).

2. **The CPU** (`components/sparc`): the MB86901's integer unit (SPARC
   V7), its traps and register windows, a disassembler, tests (LLVM's
   SPARC assembler, a host harness, an independent implementation to
   compare with); the FPU's architecture. Then the PROM's first
   instructions traced in boot state.

3. **Basic machine**: memory, the boot state, the sun4c MMU, interrupts,
   counters, the PROM's mapping.

4. **Firmware**: the PROM to `ok` on the serial console (ttya): the SCC,
   NVRAM and clock with the ID PROM, auxiliary I/O, the memory error
   register, the cache tags; the console's `T` typing to ttya.

5. **Storage and SunOS**: DMA, the 53C90, SCSI disks and a CD-ROM, `boot`,
   SunOS 4.1.4's installation from its CD image (4.0.3C's floppies need the
   82072).

6. **Graphics and input**: a framebuffer (an FCode PROM for it: a dump or
   our own), the Type 4 keyboard and the mouse.

7. **Networking and speed**: the LANCE (TAP, a packet file), profiles on
   the Pi, a Mac and a Ryzen; a faster interpreter only then.

## Known limitations

- Windows: sdlemu builds on Linux and macOS only (WSL 2 meanwhile).
- The firmware and SunOS are Sun's, never released: not in git; where the
  copies used here came from is in the README.
