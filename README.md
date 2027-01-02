# Nadeko Kernel

> **End of life.** Nadeko Kernel is no longer maintained: no updates or support. Development may resume in the future. Final builds are on the [Releases](../../releases/tag/EOL) page.

Custom Linux 4.19 (non-GKI) kernel for the Xiaomi blossom family (MT6762 / MT6765).

## Devices

| Codename | Devices |
|---|---|
| `dandelion` | Redmi 9A, Redmi 9i, Redmi 9i Sport, Redmi 10A |
| `angelica` | Redmi 9C |
| `angelican` | Redmi 9C NFC |
| `cattail` | Redmi 9 Activ, Redmi 9 India, Redmi 9A Sport, Redmi 9AT |
| `angelicain` | POCO C3, POCO C31 |

## Features

- Linux 4.19.325 with CIP patches (`-cip137-st21`)
- Built with Clang LTO
- Simple LMK
- eBPF with JIT
- schedutil as the default CPU governor
- ZRAM with writeback, zstd support
- F2FS, EROFS, OverlayFS, exFAT, NTFS (read/write)

## Variants

SUSFS builds ship SUSFS v2.4.0.

| Variant | Root | SUSFS | CPU OC |
|---|---|---|---|
| `vanilla` | – | – | – |
| `nadekosu` | NadekoSU | – | – |
| `nadekosu-oc` | NadekoSU | – | ✓ |
| `nadekosu-susfs` | NadekoSU | ✓ | – |
| `nadekosu-susfs-oc` | NadekoSU | ✓ | ✓ |

OC builds raise the CPU L cluster to up to 2501 MHz.

## Installation

1. Back up your current `boot` partition.
2. Download the zip for the variant you want from [Releases](../../releases/tag/EOL).
3. Flash it from a custom recovery (AnyKernel3).
4. Reboot.
5. For NadekoSU variants, install the [NadekoSU](https://github.com/dre698/NadekoSU) manager.

> Flash at your own risk. Keep the stock `boot.img` so you can restore it.

## Building

Builds run on GitHub Actions:

1. Fork this repository.
2. Open **Actions → Build Nadeko Kernel → Run workflow**.
3. Tick the variants and pick a compiler: `neutron` (default), `geopelia`, `crdroid`, `proton`, `zyc` or `greenforce`.
4. Download the zip from the run's artifacts.

Pushing the `EOL` tag builds every variant with `neutron` and publishes them to a release.

Telegram notifications are optional. To use them, set the `TELEGRAM_BOT_TOKEN` and `TELEGRAM_GROUP_CHAT_ID` secrets, or untick `notify`.

## Credits

- [Jujutsu kernel](https://github.com/Iam-nishan/Jujutsu-kernel) by Iam-nishan
- [sashimi kernel](https://github.com/zyexro/sashimi_kernel_xiaomi_blossom) by zyexro
- [Linux kernel](https://kernel.org) and the [CIP project](https://www.cip-project.org)
- [KernelSU](https://github.com/tiann/KernelSU)
- [susfs4ksu](https://gitlab.com/simonpunk/susfs4ksu) by simonpunk
- [AnyKernel3](https://github.com/osm0sis/AnyKernel3) by osm0sis
- Simple LMK by Sultan Alsawaf

## License

GPL-2.0. See [COPYING](COPYING).
