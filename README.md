# hakios-begonia — iOS 16.5 on Redmi Note 8 Pro (MT6785)

Standalone HakiOS XNU (`Darwin 22.5`, iOS `16.5 / 20F66`) port for **Xiaomi Redmi Note 8 Pro (`begonia`, MediaTek Helio G90T / MT6785)** booting directly from the `boot` partition without postmarketOS.

## What Was Added / Fixed
- **Standalone cold boot (`boot/xnu_loader.c`)**: Added `XNU_ALWAYS` mode so the chainloader boots XNU directly on every cold/warm boot without falling back to postmarketOS.
- **7-core SMP (`--cpus 7 --smp-trampoline 0x400801c0`)**: Fixed secondary core bring-up using the actual `begonia_secondary_trampoline` address (`0x400801c0`), enabling A55 (1500 MHz) + A76 BIG (1530 MHz) cores.
- **Mali-G76 Panfrost GLES 3.1 @ 735 MHz (`kernel/bsd/dev/begonia_mali_service.c`, `begonia_perf.c`)**:
  - Enabled PMIC `VSRAM_GPU` (`0x14a8`) and `VGPU` (`0x15a8`) rails when booting straight from LK/Fastboot.
  - Fixed `AS0_MEMATTR` (`0x2408`/`0x240c`) and `AS0_TRANSCFG` (`0x2430`) initialization via `mali_program_as0()`, resolving `irq=10000 mmu=0` (`panfrost_batch_submit failed: 5`) and achieving ~30 FPS in SpringBoard.
- **Direct UFS LUN2 root (`system.apfs`)**: Unencrypted `ext4` on `/dev/block/sdc46` (`userdata`) mapped via `fiemap_dump` extents.
- **Touchscreen**: Novatek `NT36672A` over SPI5 (`begonia_touch.c`).

## Hardware Status
- **Working:** Display (1080×2340), 7 CPU cores, Mali-G76 Panfrost GLES (~30 FPS), Touchscreen (`NT36672A`), Power button (lock).
- **Not Working / Missing:** Cellular modem, real Wi-Fi/Bluetooth association, volume buttons (`kpd`), panel backlight sleep control, calibrated battery fuel gauge.

> **Note:** Do not commit Apple `IPSW` / `system.apfs` images, private touch firmware (`novatek_ts_fw.bin`), or device-specific partition backups to the repository.
