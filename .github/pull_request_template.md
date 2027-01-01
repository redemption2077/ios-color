## What changes

<!-- What the change does and why. Name the paths. -->

## How it was verified

<!-- Tick what applies, and say what was NOT checked. "Compiles", "passes the host tests" and
     "seen working on the phone" are three different things. -->

- [ ] `make check` passes
- [ ] `kernel/verify.sh` passes (if `kernel/` changed)
- [ ] Built with `BOARD=fairlady bash ios-hyper-build.sh` or the affected board’s equivalent
- [ ] Tested on a device. Include board, firmware, observations and anything left to test.

## Checklist

- [ ] No Apple files, vendor firmware, extracted device trees, built output or anything personal (accounts, keys, logs)
- [ ] Device-specific values are in a device package, not in driver code
- [ ] Generated files are current (`make docs`, `kernel/export.sh`)
- [ ] A new driver is off by default, checks its feature, and has a read-only first level
