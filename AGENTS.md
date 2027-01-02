# Working on ios-color

This is a fork of [melvincarroz/ios-hyper](https://github.com/melvincarroz/ios-hyper). OnePlus 15T (`fairlady`) is a third board alongside `popsicle` and `pandora`. Read [the device guide](Documentation/fairlady.md) and [the board notes](arch/arm64/boot/dts/fairlady/README.md) before changing this port.

## Development path

Read [the installed PLZ110 handoff](Documentation/fairlady-progress.zh.md) for the tested 256 GB update, remaining display issues and the next hardware tasks. In the original workspace, `build/archive/README.md` indexes the private logs and recovery images.

- Use `BOARD=fairlady bash ios-hyper-build.sh` and the existing scripts in `tools/ios-hyper/phone/`. Reuse the SM8850 drivers, Mu package, kernel patches, Darwin jobs, image builder and updater. Keep wiring, firmware checks and board quirks close to the device that needs them.
- Start from the installed desktop milestone. Preserve the boot menu, ColorOS B, native UFS, Data boundary, eight cores, arm64e userspace, GPU composition, multitouch and thermal stop. Test related changes together when practical.
- Prefer measurements from a matching device and the vendor kernel over another handset's settings. External fairlady trees are references. An old checkout under `upstream/` is not the base for development. Fetch the Git remote named `upstream` when comparing with ios-hyper.
- The original `fairlady-build` USB/RAM bring-up and its receipts are archived separately from main. The original workspace retains the local branch `archive/plz110-bringup` and the `plz110-desktop` tag. They are optional historical tools for a specific hardware question. Do not require them for ordinary builds, add more diagnostic images by default, or take an old RAM run as evidence about the installed system. The generic HakiOS `bench` and QEMU tests retain their own purposes.

## Verification and publication

- Use `ONLY=stage` or `STEP=stage` to rebuild affected outputs. Run relevant existing tests. Regenerate boot arguments with `make docs` and use `kernel/export.sh` and `kernel/verify.sh` for kernel changes.
- Record the firmware, changes and actual observations briefly. Distinguish a successful build from a phone test. Keep raw logs, image hashes tied to a handset, firmware pulls, identities and partition backups out of Git. Run `tools/check-publishable.sh` before publishing.
- Phone reads and local builds are separate from writes. Explain what will change, check backups and recovery, and obtain the device owner's confirmation before flashing, changing the active slot, changing DSU storage or erasing data. Never copy the Xiaomi firmware set to a OnePlus slot.
