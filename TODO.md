# sdlsun roadmap

The plan, its reasons, dependencies and risks: [docs/plan.md](docs/plan.md).
The hardware: [docs/hardware.md](docs/hardware.md). In order:

1. **Foundation**. Done 2026-12-04: the project beside sdlemu (CMake,
   `components/sun4c`, `src/main.c`), the settings (section `sun`: Model,
   SPARCstation 1; Memory, 8, 16, 32 or 64 MB), the data folder `~/sdlemu/sun`
   (no drives yet), the boot PROM from its `roms/` (by name, else any file
   of the PROM's size with SPARC code at its start; a CRC-32 table says
   the version: 2.9 known), the status rows, logging. Checked headless on
   the Linux PC (offscreen): the setup screen, the PROM found and named, the
   message that the machine isn't emulated yet; the same on the Pi 5 (built
   with its GCC 15 through `../sdlemu/tools/pi.sh sdlsun build`, no
   warnings). Left: a Mac build, a debugger hook (with the CPU), sdlemu's
   build matrix and smoke test (when the machine shows something).

2. **The CPU** (`components/sparc`). Done 2026-12-04: the MB86901's
   integer unit (SPARC V7: 7 windows, PSR impl 0 ver 0; V8's multiply,
   divide and SWAP behind the model's `v8` for later machines), PC/nPC
   with delayed transfers and the annul bit, every trap precise (error mode
   on a trap with ET 0), interrupts by IRL against PIL, the documented
   cycle counts, every access through bus callbacks with its ASI; a
   disassembler in the assembler's syntax. Tests (`components/sparc/test`,
   `make test`): `programs.py`, 2012 checks of the branches (every
   condition against every icc, annulled or not), CALL/JMPL, Ticc, the
   traps and error mode, interrupts, SAVE/RESTORE/RETT, and assembled
   programs with real window overflow and underflow handlers (a recursive
   sum 20 deep, MULScc multiplies); `roundtrip.py`, 20000 random words
   disassembled, assembled by LLVM, the same words back; `diff.py`, 20000
   random ALU/shift/multiply-step/load/store cases against Unicorn's
   SPARC (QEMU's, a test oracle only), 0 different (80000 over four seeds;
   a planted MULScc and an ADDXcc error were caught). On the Pi 5 (GCC 15,
   LLVM 21) `programs.py` and `roundtrip.py` the same, sdlsun built
   without warnings (Unicorn not there). Not done: the FPU
   (the Weitek 3170, FSR version 3): FP instructions trap as disabled (PSR's
   EF can't be set) until the PROM or SunOS needs one; IFLUSH is a NOP
   (whether the SS1 wires it to a trap: open, docs/hardware.md).

3. **Basic machine**: memory, the boot state, the sun4c MMU, interrupts,
   counters, the PROM's mapping; the PROM's first instructions traced
   (a trace hook and the disassembler on the console).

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
