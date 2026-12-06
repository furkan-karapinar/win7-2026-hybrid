# Win7 2026 Edition — 19041 kernel + Windows 7 user mode hybrid

Experimental hybrid: the Windows 10 2004 (build 19041) kernel and device stacks under a Windows 7 SP1 x64 user mode,
booted from a VHD through Ventoy on real hardware (ASUS TUF A15 FA507NV) and in QEMU/WHPX for testing.

- `compat/` – user-mode forwarders and shims (w7fwd: API forwarders, w10klog diagnostic service, guest tools)
- `tools/`  – staging (`stage_w10k.ps1`), hive editing (`hive_copy.py`), QEMU/QMP/kd helpers, `export_drivers.ps1`
- `reports/` – phase logs; `faz3-w10k-boot.md` is the running log of every obstacle and fix
- `plan-win11-kernel-win7.md`, `progress-faz0.md` – original plan and phase 0 notes

No Windows binaries, images or symbols are included; they are produced locally from the user's own Windows media.
