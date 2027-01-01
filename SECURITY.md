# Security

This fork runs an experimental port of Darwin on an unlocked phone. Use a test device and keep sensitive data, personal accounts and payment credentials off it. There is no Apple Secure Enclave. The compatibility components in `security/amfi/`, `components/sep/` and `kernel/overlay/bsd/kern/kern_minimac.c` provide a development environment with substantially different protections from an iPhone.

## Data on the OnePlus 15T

The installed configuration uses persistent storage for `/private/var`. Treat anything saved there as readable by someone with access to the device. This includes credentials. The substitute key store in [MiniAppleKeyStore.cpp](drivers/iokit/MiniAppleKeyStore.cpp) has no hardware secret to protect them. Switching to ColorOS, removing the boot menu or replacing the system image leaves the iOS data in place.

The build reads local inputs and writes local files. The installation scripts and the running OS have different privileges. On PLZ110 the installer can create a DSU and replace inactive `boot_a`. The switch script changes boot control. The menu also records logs and updates slot flags. The system updater writes directly to the mapped System ranges of the DSU on userdata. Erasing a DSU destroys the iOS data it contains. Read the [device guide](Documentation/fairlady.md) before installing or recovering.

Keep backups off the phone. Do not publish IPSW files, system images, calibration, firmware, raw logs, USB serials, the generated identity seed, partition dumps or account information. Check any excerpt by hand even after running [the publication check](tools/check-publishable.sh).

## Reporting a problem

Use [private vulnerability reporting](https://github.com/redemption2077/ios-color/security/advisories/new) for unexpected access to data, a kernel security problem or a tool that could write outside its intended scope. Include the commit, device, firmware and a minimal description of the affected operation. Keep sensitive material out of public issues.

Use [Issues](https://github.com/redemption2077/ios-color/issues) for ordinary compatibility and build problems.
