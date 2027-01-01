# Credits and parts by others

[English](README.md) · [한국어](README.ko.md) · [简体中文](README.zh-CN.md)

2wist is distributed under the [GNU GPL, version 3 or later](LICENSE). Parts by others keep their own licenses. The full texts are in `2wist/NOTICES.txt` in the release ZIP and beside the sources in the source archive.

## People and projects

| Part | Origin and authors | License |
| --- | --- | --- |
| 2wist: interface design, logo, launcher, changes to the core and the driver | [Noctil Patchworks (@ievy3)](https://github.com/ievy3). The launcher is derived from the one of [Peel](https://github.com/ievy3/Peel) by the same author | GPL-3.0-or-later; the changes to Mesa: MIT |
| Emulator core | [ARMSX2](https://github.com/ARMSX2/ARMSX2) at commit [`82437fc6`](https://github.com/ARMSX2/ARMSX2/tree/82437fc692984a6e08e25c52f020b4324c737e27), by the ARMSX2 team and contributors, a fork of [PCSX2](https://github.com/PCSX2/pcsx2) by the PCSX2 team and contributors, with [our patch](core/patches) | GPL-3.0-or-later |
| Game patches inside the core | [PCSX2 patches](https://github.com/PCSX2/pcsx2_patches) and their authors, as packed by ARMSX2 | see that project |
| Graphics driver | [Mesa](https://mesa3d.org) 26.3.1 with Panfrost, by the Mesa contributors, with [our patch](drivers/mesa/patches) | mostly MIT; some files have others, listed in NOTICES |
| Interface between core and launcher | [libretro API](https://www.libretro.com), the RetroArch team | MIT |
| Operating system (not included) | BananaOS by the [BananaLinux](https://github.com/Bananalinux/BananaLinux) project | see that project |
| Operating system of the Duo Lite (not included) | [BananaLinux-Duo](https://github.com/dj5927/BananaLinux-Duo), BananaOS for the Retroid Pocket Duo family, by [@dj5927](https://github.com/dj5927) | see that project |
| Cover pictures (not included) | [ps2-covers](https://github.com/xlenore/ps2-covers) by xlenore and contributors. 2wist downloads from there only if you ask it to | the covers belong to their owners |

## Launcher and game list

| Part | Authors | License |
| --- | --- | --- |
| stb_truetype, stb_image | Sean Barrett and contributors | MIT or public domain |
| libchdr | Romain Tisserand | BSD-3-Clause |
| dr_flac (in libchdr) | David Reid | public domain or MIT-0 |
| LZMA SDK | Igor Pavlov | public domain |
| Zstandard | Meta Platforms, Inc. and affiliates | BSD-3-Clause |
| zlib | Jean-loup Gailly and Mark Adler | zlib |
| Readings of Chinese characters | ICU 74.2 data, Unicode, Inc. | [text](launcher/menu/LICENSES.txt) |
| Disc titles and numbers | the game index of PCSX2 and the sources it names | GPL-3.0-or-later |
| Nunito | The Nunito Project Authors | [SIL OFL 1.1](launcher/design/fonts/Nunito-OFL.txt) |
| Pretendard | Kil Hyung-jin and others | [SIL OFL 1.1](launcher/design/fonts/Pretendard-OFL.txt) |

## Libraries in the core

Built by [core/deps.sh](core/deps.sh) and linked in:

| Library | Version | License |
| --- | --- | --- |
| [SDL](https://libsdl.org) | 3.2.26 | zlib |
| [FreeType](https://freetype.org) | 2.14.1 | FreeType License |
| [HarfBuzz](https://github.com/harfbuzz/harfbuzz) | 12.2.0 | Old MIT |
| [libpng](http://www.libpng.org/pub/png/libpng.html) with the APNG patch | 1.6.51 | libpng |
| [libwebp](https://chromium.googlesource.com/webm/libwebp) | 1.6.0 | BSD-3-Clause |
| [libjpeg-turbo](https://github.com/libjpeg-turbo/libjpeg-turbo) | 3.2.0 | IJG and BSD-3-Clause |
| [LZ4](https://github.com/lz4/lz4) library | 1.10.0 | BSD-2-Clause |
| [Zstandard](https://github.com/facebook/zstd) | 1.5.7 | BSD-3-Clause |
| [PlutoVG](https://github.com/sammycage/plutovg), [PlutoSVG](https://github.com/sammycage/plutosvg) | 1.3.2, 0.0.7 | MIT; parts of PlutoVG: FreeType License |
| [libpcap](https://github.com/the-tcpdump-group/libpcap) | 1.10.5 | BSD |

They come with ARMSX2 in its folder `3rdparty`. Some are only for other systems and are not part of 2wist's program, but their notices are kept:

- **Processor and code generation:** cpuinfo, VIXL, xbyak, Zydis, ccc, demangler
- **Sound:** cubeb, SoundTouch (LGPL-2.1-or-later), FreeSurround
- **Discs and archives:** libchdr, libzip, LZMA SDK
- **Text, data and interface:** {fmt}, fast_float, RapidJSON, rapidyaml, SimpleIni, Dear ImGui, PromptFont (SIL OFL 1.1)
- **Graphics:** glad, Vulkan headers and Vulkan Memory Allocator, D3D12 Memory Allocator
- **Other:** rcheevos, RAInterface, discord-rpc, GoogleTest, WIL, WinPixEventRuntime

Their copyright lines and license texts are in `2wist/NOTICES.txt` and in `work/core/3rdparty` of the source archive.

## Reports go here

The changes to ARMSX2 and Mesa are made for this one handheld. Please report problems with 2wist [here](https://github.com/ievy3/2wist/issues), not to those projects, and do not submit the Mesa patch upstream.

PlayStation and PS2 are trademarks of Sony Interactive Entertainment. 2wist is not affiliated with Sony Interactive Entertainment, Anbernic or any project named here.
