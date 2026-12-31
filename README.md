# UniXNU-shennong-macos

Native **macOS 27.3 (`macos-27.3-26C5035r`)** bring-up repository for **Xiaomi 14 Pro (`23116PN5BC` / `shennong`, Qualcomm Snapdragon 8 Gen 3 / SM8650, 16 GB RAM)** built on [UniXNU](https://github.com/UniXNU/UniXNU).

> **Safety & Legal Hygiene:**
> - Early bring-up uses **`fastboot boot`** temporary RAM booting only (no persistent partition writes).
> - This repository contains **zero** Apple firmware/IPSW/kernelcache files, OEM proprietary binaries, private keys, or device-unique identifiers.
> - Cloud-built Apple-derived test artifacts in CI are encrypted with `age` to local developer keys.

## Verified Hardware Baseline (`OS3.0.306.0.WNBCNXM`, 16 GB / 512 GB)

| Subsystem | Observed Hardware Value |
| --- | --- |
| Device / SoC | Xiaomi 14 Pro (`23116PN5BC` / `shennong`), SM8650 (`pineapple`), Adreno 750 |
| DRAM | 16 GB; clean contiguous high bank `0x8C0000000`..`0xBEAC00000` (~12.66 GiB) |
| UEFI FD / Stack | `FD_BASE = 0xA7100000` (`0x300000`), stack `0xA760D000` (`xbl_config_a`) |
| Display / Splash | 1440×3200 DSC OLED (`qcom,mdss_dsi_n2_42_02_0a_p2_dsc_cmd`), `splash_region = 0xFC400000` (`0x2B00000`) |
| Touch | Synaptics TCM over SPI (`synaptics_tcm_touch`) |
| UFS | `ufshc@1d84000`, 4096 B LBA, `boot_a` 96 MiB, `userdata` (`sda33`) 4K-LBA `2260480..128626682` |

## Bring-Up Roadmap

- [x] **Stage 0**: Live hardware probe, `xbl_config_a` memory map extraction, full backup of stock boot/persist/modem partitions.
- [ ] **Stage 1**: Clean `shennongPkg` UEFI (`LanaiPkg` + `DeadManDxe` + `UniXNU` + `DarwinBoot` LZMA) `fastboot boot` verification.
- [ ] **Stage 2**: Cloud `macos-26` CI build of `macos-27.3` XNU kernel + `NativeMetal` + RAM payload; `fastboot boot` to XNU console & SMP.
- [ ] **Stage 3**: Storage/Data volume mount, `launchd`, `WindowServer` + Adreno 750 Metal desktop, touch/audio/Wi-Fi bring-up.
