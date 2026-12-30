# Release notes - gic400.library 1.12

Changes since v1.11.

---

## Note

**This is the last version.** `interrupt.library` replaces this library. There is nothing to
install: an Emu68 with `interrupt.library` in its ROM also has a `gic400.library` 2.0, which passes
every call on, so drivers made for this library keep working.

---

## Changes

- **The library finds the interrupt controller by its type** (`arm,gic-400`) in the device tree.
  Before, it took the one the root of the tree names as the default and checked the type after.
- **It follows the controller's address through every bus of the device tree,** where it stopped
  after one. On a Pi 4 and CM4 the result is the same.
- **On a Pi 5 it needs an Emu68 whose device tree has the 68k's own addresses** (`guest-ranges` in
  `/emu68`). On an older one it does not open.

---

## For programmers

- No call was added, removed or changed.
- New drivers should use
  [`interrupt.library`](https://github.com/rondoval/emu68-interrupt-library), and this library only
  on an Emu68 without it.

---

## Build & tooling

- Needs emu68-common 3.0 or newer, and `find_package()` says so.

---

# Release notes - gic400.library 1.11

Changes since v1.10.

---

## Breaking changes

- For programmers: `AddIntServerEx()` and `SetIntPriority()` refuse a priority the
  interrupt controller never signals (0xF0 and up on a Pi 4 or CM4) with
  `GIC400_ERR_INVALID_ARGUMENT`. Before, they accepted it and the interrupt never
  came. The stack's drivers are not affected.

---

## Fixes

- **A memory flush no longer switches interrupts off.** `Avail FLUSH`, or a program
  running out of memory, removed the library when no driver had it open, or when a
  second copy of it was in memory, and that stopped every interrupt: NVMe crawled,
  Ethernet stopped, and Ctrl-Amiga-Amiga took 10 seconds. The library now stays in
  memory once it has started.
- **A second copy no longer starts** next to the one already running, such as a copy
  put into a custom Kickstart image beside Emu68's own.
- **Interrupts of every priority but the lowest are delivered.** Before, an
  interrupt given a priority value of 0x70 or more was never signalled. The stack's
  drivers all use the highest priority, 0, so nothing changes for them.

---

## Note

Emu68 carries this library in its own ROM, and that copy is the one in use: these
fixes take effect with an Emu68 that carries 1.11. A copy in `LIBS:` goes unused next
to it. Despite what the 1.8 notes suggest, there is no reason to build the library
into a Kickstart image.

---

# Release notes - gic400.library 1.10

Changes since v1.9.

---

## Breaking changes

None.

---

## New

- For programmers: an autodoc of all the calls and an FD file, in the archive's
  `Developer/Autodocs` and `Developer/FD`. The FD file is what the `FD:` assign,
  Scout and SAS/C use.

---

## Build & tooling

- The SFD headers come from emu68-common's `emu68_sfd_headers()`; the
  library's own copy of the generator script is gone.
- Needs emu68-common 2.2 or newer, and `find_package()` says so: an older one
  fails at configure instead of mid-build.

---

# Release notes — gic400.library 1.9

Changes since v1.8.

---

## Breaking changes

None.

---

## Improvements / Maintenance

### Faster interrupt dispatch

- Every pending GIC interrupt is now handled in one pass. Before, each one
  cost another level-6 exception, and that path includes three Amiga-bus
  chipset accesses.
- One memory barrier per interrupt instead of two, and a single range check.

### Fixes

- Interrupt servers may use `A5` freely, as Exec allows.

### Build

- The assembly dispatcher moved to `src/gic400_dispatch.c` of its own. A
  translation unit holding file-scope `asm()` cannot take part in link-time
  optimization.

---

# Release notes — gic400.library 1.8

Changes since v1.7.

---

## Breaking changes

None.

---

## Improvements / Maintenance

### Can be built into a custom Kickstart ROM

The library can now be embedded in a Kickstart image; before, it would not have
come up there. No change when it is installed to `LIBS:` or taken from Emu68's
own board ROM, which is how it is normally used.

---

## Build & tooling

- Hardcoded `-m68040` removed — it overrode the toolchain's `M68K_CPU`, so
  non-68040 builds produced 68040 code.

---

# Release notes — gic400.library 1.7

Changes since v1.6.

---

## Breaking changes

None.

---

## Build & tooling

### GCC 16.1 build portability

`gic400.library` now builds cleanly under GCC 16.1. No behavior change:

- `-ffreestanding` moved from link options to compile options, where it
  actually affects code generation — as a link-only flag it was silently
  inert.

---

# Release notes — gic400.library 1.6

Changes since v1.5.

---

## Breaking changes

None.

---

## Improvements / Maintenance

### Debug output follows emu68-common's tier ladder

The library's debug-only helpers now gate on `TRACE` instead of the old
`DEBUG`/`DEBUG_HIGH` split, and log through `KprintfT` instead of `Kprintf`/
`KprintfH`, matching emu68-common's cumulative `PROFILE`/`DEBUG`/`TRACE` tier
system. The build calls `emu68_debug_definitions()` (renamed from
`emu68_debug_backend_definitions()`); `emu68_debug_backend_finalize()` is
unchanged. No behavior change for consumers — the `EMU68_DEBUG_BACKEND`
selection (`pistorm` | `serial` | `off`) still works the same way.

---

# Release notes — gic400.library 1.5

Changes since v1.4.

---

## Breaking changes

None.

---

## Improvements / Maintenance

### Debug output now follows the stack-wide backend

The library no longer hard-codes `-DDEBUG`.  Debug output is selected through
emu68-common's stack-wide `EMU68_DEBUG_BACKEND` (`pistorm` | `serial` | `off`):
the build now calls `emu68_debug_backend_definitions()` for the compile defines and
`emu68_debug_backend_finalize(gic400_library ROMABLE)` in place of the direct
`emu68_rom_check`.  For the `serial` backend `finalize` links `debug.lib` (plus the
weak `__divsi3` glue) and skips the ROM check; otherwise it runs the ROM check as
before.  The debug-only print helpers (`gicc_print_info`, `gicc_log_ctlr`,
`gicd_print_info`) are now wrapped in `#ifdef DEBUG` so they compile out cleanly
when the backend is `off`, and `gic400_validate_cpu_target()` casts its `caller`
argument to `(void)` in non-debug builds to avoid an unused-parameter warning.

### Built at `-O3`

Compile options changed from `-Os` to `-O3`, matching the rest of the stack.  No
source changes were required.

### Versioning workflow

A `.github/workflows/versioning.yml` that gates every PR on a version bump + a
`RELEASE-NOTES.md` update + a clean build inside the stack, and auto-tags
`v<version>` on merge to `main`, via the stack's reusable
`component-versioning.yml` so all components stay in lock-step.

### `$VER` string reports `major.minor`

The project version was simplified to `1.5` (from `1.4.0`) and the embedded
`$VER:` string now uses `PROJECT_VERSION_MAJOR.PROJECT_VERSION_MINOR`, so it
matches the library's `LIBRARY_VERSION` / `LIBRARY_REVISION` (e.g. `1.5` instead
of `1.5.0`).


# Release notes — gic400.library 1.4.0

Changes since v1.3.

---

## Breaking changes

None.

---

## Improvements / Maintenance

### Verified ROM-able: no writable `.data`/`.bss`

`gic400_library` is now covered by the shared `emu68_rom_check` build-time guard.
The check runs POST_BUILD and fails the build if the linked `gic400.library`
contains a non-empty `.data` or `.bss` section.  ROM modules must keep all
mutable state in allocated memory (the library base); a stray writable static
would silently break that invariant.  The library was already free of such
statics, so this commit adds a regression guard rather than fixing an offender.
The same guard now protects `nvme.device`, `genet.device`, `xhci.device`, and
`bcmpcie.library` across the stack.

### Resident priority raised to 126

The library's `Resident` node priority (`rt_Pri`) was changed from `0` to `126`.
This affects only the order in which `RTF_AUTOINIT` residents are initialised
during the system resident scan; it does not change the library's public API,
its on-demand `OpenLibrary()` behaviour, or its interrupt-routing semantics.
There is no user-visible effect — `gic400.library` is opened on demand by the
drivers that consume it (such as `genet.device`), not selected by resident
priority.


# Release notes — gic400.library 1.3

## What's Changed
* Fixes for #4 and #5 
* ROM-able

## Internal changes
* Adjusted to a new build system and rewritten emu68-common


**Full Changelog**: https://github.com/rondoval/emu68-gic400-library/compare/v1.1...v1.3


# Release notes — gic400.library 1.1


- unroute all SPIs from CPU 0 before enabling the controller
- Updated register clobber lists in inline assembly
- Changed return value when an out-of-range IRQ is acknowledged

**Full Changelog**: https://github.com/rondoval/emu68-gic400-library/compare/v1.0...v1.1


# Release notes — gic400.library 1.0

Initial release of the gic400.library. 

See README.md
