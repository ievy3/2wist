<p align="center"><a href="README.md">English</a> · <a href="README.ko.md">한국어</a> · <strong>简体中文</strong></p>

<p align="center"><img src="assets/banner.svg" width="100%" alt="2wist，适用于 RG DS 系列的 PS2 模拟器，开发中"></p>

<p align="center">
  <a href="https://github.com/ievy3/2wist/releases/tag/v0.1.8"><img src="https://img.shields.io/badge/版本-0.1.8-FF4562" alt="版本: 0.1.8"></a>
  <a href="https://github.com/ievy3/2wist/releases"><img src="https://img.shields.io/github/downloads/ievy3/2wist/total?label=%E4%B8%8B%E8%BD%BD&amp;color=7C62BE&amp;cacheSeconds=3600" alt="下载"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/许可证-GPL--3.0--or--later-2A1A52" alt="许可证: GPL-3.0-or-later"></a>
</p>

<p align="center"><strong>适用于 BananaOS 上 Anbernic RG DS 系列的 PS2 模拟器，专为双屏设计。</strong></p>

<p align="center"><sub>独立项目，与 Sony Interactive Entertainment、Anbernic 和 Retroid 无关。不包含任何游戏或 BIOS。</sub></p>

<p align="center"><strong>0.1.8</strong> · RG DS 测试版 · 已在 BananaOS 0.8.3 上测试</p>

<p align="center"><a href="https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-BananaOS-RG-DS.zip"><strong>下载</strong></a> · <a href="#安装">安装</a> · <a href="docs/guide.zh-CN.md">使用说明</a> · <a href="docs/releases/v0.1.8.zh-CN.md">版本说明</a></p>

<p align="center"><strong>Retroid Pocket Duo Lite</strong> · 首个测试版 0.1.6 · <a href="https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite.zip"><strong>下载</strong></a> · <a href="#retroid-pocket-duo-lite">安装</a></p>

<p align="center">
  <a href="assets/screenshots/v0.1.0/zh-cn/list.png"><img src="assets/screenshots/v0.1.0/zh-cn/list.png" width="46%" alt="上屏显示封面的游戏库"></a>
  <a href="assets/screenshots/v0.1.0/zh-cn/resume.png"><img src="assets/screenshots/v0.1.0/zh-cn/resume.png" width="46%" alt="启动前选择存档"></a>
  <a href="assets/screenshots/v0.1.0/zh-cn/dashboard.png"><img src="assets/screenshots/v0.1.0/zh-cn/dashboard.png" width="46%" alt="游戏中下屏的仪表盘"></a>
  <a href="assets/screenshots/v0.1.0/zh-cn/sticks.png"><img src="assets/screenshots/v0.1.0/zh-cn/sticks.png" width="46%" alt="摇杆校准"></a>
</p>

<p align="center"><sub>每张图的上半部分是上屏，下半部分是下屏。图中的游戏均为虚构。图片由 2wist 自身的界面代码在 PC 上绘制，仪表盘上的数字是示例，并非实测值。</sub></p>

<details>
<summary>更多画面：主题、搜索、隔帧绘制、BIOS 引导</summary>

<p align="center">
  <a href="assets/screenshots/v0.1.0/zh-cn/light.png"><img src="assets/screenshots/v0.1.0/zh-cn/light.png" width="31%" alt="浅色主题"></a>
  <a href="assets/screenshots/v0.1.0/zh-cn/black.png"><img src="assets/screenshots/v0.1.0/zh-cn/black.png" width="31%" alt="黑色主题"></a>
  <a href="assets/screenshots/v0.1.0/zh-cn/search.png"><img src="assets/screenshots/v0.1.0/zh-cn/search.png" width="31%" alt="搜索"></a>
  <a href="assets/screenshots/v0.1.0/zh-cn/half.png"><img src="assets/screenshots/v0.1.0/zh-cn/half.png" width="31%" alt="隔帧绘制"></a>
  <a href="assets/screenshots/v0.1.0/zh-cn/bios.png"><img src="assets/screenshots/v0.1.0/zh-cn/bios.png" width="31%" alt="BIOS 引导"></a>
</p>

</details>

## 使用前须知

- **这是早期测试版。** PS2 对这台掌机来说负担很重，瓶颈主要在处理器。大型游戏达不到全速，让所有游戏都全速运行并不现实。
- **仅在 RG DS 上测试过。** 此版本未在 RG DS Plus 上测试。Retroid Pocket Duo Lite 有[单独的版本](#retroid-pocket-duo-lite)。
- 需要从自己的主机和光盘中提取的 BIOS 与游戏。

## 主要功能

- **横跨双屏的游戏库。** 上屏显示所选游戏的封面、光盘、游戏时间、上次游玩日期和存档槽，下屏显示列表。按 **START** 可将列表切换为一屏十张封面。提供游戏库、最近、收藏三个标签页。
- **从上次的位置继续。** 每个游戏有 10 个存档槽。如有存档，启动前可以看着画面选择。
- **游戏中的仪表盘。** 下屏显示速度、CPU 与 GPU 温度、内存、游戏时间、存档槽和设置，也可以单独关闭下屏。
- **全局设置与单个游戏设置。** 图像、操作和系统选项都会在上屏配图说明。支持 1 至 4 倍内部分辨率、宽屏补丁、金手指和快进。
- **适合掌机的操作。** 可设置按键映射、摇杆校准、死区、右摇杆灵敏度，以及用按键控制视角。
- **拼音搜索。** 支持拼音、首字母和注音，也支持韩文初声。
- **10 种语言，3 种主题。** 深蓝、浅色、黑色。语言可跟随 BananaOS，也可手动选择。
- **可在设置中更新。** 有新版本时会提示。只在你手动开始时安装，且只安装带有有效签名的文件。存档和设置保持不变；如果新版本无法启动，会自动恢复旧版本。
- **闲置时关闭屏幕。** 5 分钟无操作后只关闭屏幕背光，游戏继续运行。时间可以调整，也可以关闭此功能。
- **为 RG DS 调校的核心与显卡驱动。** 核心基于 [ARMSX2](https://github.com/ARMSX2/ARMSX2)，即 [PCSX2](https://github.com/PCSX2/pcsx2) 的 ARM64 移植版。驱动是经过修改的 [Mesa](https://mesa3d.org) Panfrost，仅供 2wist 使用，不会改动系统驱动。

## 安装

1. 下载 [`2wist-v0.1.8-BananaOS-RG-DS.zip`](https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-BananaOS-RG-DS.zip)。关闭掌机电源，取出 SD 卡 1。
2. 在 PC 上打开卡 1 的**数据分区**，也就是包含 `roms` 和 `banana` 文件夹的分区。把 ZIP 中的 `2wist` 和 `store` 文件夹复制到最上层，并与已有文件夹合并。
3. 将 BIOS（`.bin`）放入 `roms/ps2/bios`，将游戏放入 `roms/ps2`，卡 1 或卡 2 均可。支持 CHD、ISO、CSO、BIN 和 IMG。
4. 装回 SD 卡并开机，打开**应用 → 2wist**。如果没有出现，请重启掌机。

> **已经有 `2wist` 文件夹？** 存档就在里面，请不要删除。先备份，再直接覆盖。

<details><summary>校验文件 · SHA-256</summary><code>95d065fed1592f4d382af6bd5bf08aa98cea08991211c2f83a9f1bd7f61a7de3</code></details>

### Retroid Pocket Duo Lite

这台掌机有单独的 ZIP，仅适用于运行 BananaOS 的 Duo Lite。首个测试版为 0.1.6，设置和存档位的问题已与 RG DS 版同样修复。显卡驱动使用系统自带的。

1. 下载 [`2wist-v0.1.6-BananaOS-Duo-Lite.zip`](https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite.zip)。关闭掌机电源，取出 SD 卡 1。
2. 在 PC 上打开卡 1 的**数据分区**。如果已有 `2wist` 文件夹，存档就在里面，请先备份。只复制 ZIP 中的 `store` 文件夹，并与已有文件夹合并。
3. 将 BIOS 和游戏放入与上文相同的文件夹，装回 SD 卡，打开**应用 → 2wist**。如果没有出现，请重启掌机。

> **请勿混用两台掌机的 ZIP。** 把另一台掌机的 ZIP 合并到卡中会替换菜单入口，重新复制正确的 ZIP 之前 2wist 无法打开。

仅在一台运行 BananaOS 0.8.0.42-beta33 的 Duo Lite 上以自动输入试用过。按键、触摸和扬声器声音尚未人工确认，如有问题请[告诉我们](https://github.com/ievy3/2wist/issues)。此版本不能在设置中更新，请用 Duo Lite 的 ZIP 安装新版本。

[Duo Lite 版本说明](https://github.com/ievy3/2wist/releases/tag/v0.1.6) · [Duo Lite 文件的 SHA-256](https://github.com/ievy3/2wist/releases/download/v0.1.6/SHA256SUMS-Duo-Lite) · [Duo Lite 补充源代码](https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite-source.tar.xz)

## 基本操作

| 画面 | 按键 | 作用 |
| --- | --- | --- |
| 游戏列表 | **A** / **X** / **Y** | 启动 / 设置 / 收藏 |
| 游戏列表 | **L** · **R** / **SELECT** | 切换标签页 / 搜索 |
| 游戏列表 | **左** · **右** / **START** | 上一页 / 下一页 / 封面显示 |
| 游戏中 | **F** | 打开仪表盘菜单 |
| 游戏中 | **F + SELECT** / **F + Y** | 截图 / 显示速度 |
| 游戏中 | **F + R2** | 开启或关闭快进 |
| 游戏中 | **F + START** | 退出并返回列表 |

[使用说明](docs/guide.zh-CN.md) · [封面](docs/guide.zh-CN.md#封面) · [设置](docs/guide.zh-CN.md#设置) · [存档与备份](docs/guide.zh-CN.md#存档与备份) · [疑难解答](docs/guide.zh-CN.md#疑难解答)

## 致谢与许可证

| 内容 | 作者 |
| --- | --- |
| 2wist | [Noctil Patchworks (@ievy3)](https://github.com/ievy3)：界面设计与标志、双屏启动器，以及对核心和显卡驱动的修改 |
| PS2 模拟 | [PCSX2](https://github.com/PCSX2/pcsx2) 团队与贡献者。他们多年的成果是这一切的基础 |
| ARM64 核心 | [ARMSX2](https://github.com/ARMSX2/ARMSX2) 团队与贡献者，以自行编写的重编译器将 PCSX2 移植到 ARM64 |
| 核心接口 | [libretro](https://www.libretro.com) 团队，提供连接核心与启动器的 API |
| 显卡驱动 | [Mesa](https://mesa3d.org) 与 Panfrost 的贡献者 |
| 启动器基础 | 同一作者的 [Peel](https://github.com/ievy3/Peel) |
| Duo Lite 画面输出 | [@rzrbld](https://github.com/rzrbld) 的 [Duo Lite 移植](https://github.com/rzrbld/bananaos_duo)，2wist 的 Duo Lite 显示代码以此为基础 |
| Duo Lite 系统 | [@dj5927](https://github.com/dj5927) 的 [BananaLinux-Duo](https://github.com/dj5927/BananaLinux-Duo)，适用于 Retroid Pocket Duo 系列的 BananaOS。2wist 的 Duo Lite 版以此为基础制作并测试 |
| 系统 | BananaOS 的开发者 [BananaLinux](https://github.com/Bananalinux/BananaLinux) 项目 |
| 游戏补丁与标题 | [PCSX2 patches](https://github.com/PCSX2/pcsx2_patches) 与 PCSX2 游戏索引的贡献者 |
| 封面（可选下载） | xlenore 与贡献者的 [ps2-covers](https://github.com/xlenore/ps2-covers)。2wist 不包含任何封面 |
| 字体 | The Nunito Project Authors 的 [Nunito](https://github.com/googlefonts/nunito)，以及 Kil Hyung-jin 等人的 [Pretendard](https://github.com/orioncactus/pretendard) |
| 程序库 | SDL、FreeType、HarfBuzz、libchdr、Zstandard、LZ4、cubeb、SoundTouch、VIXL、Dear ImGui 等。[完整列表、版本与许可证](THIRD_PARTY.md#libraries-in-the-core) |

感谢以上所有人。2wist 的问题请在[这里](https://github.com/ievy3/2wist/issues)反馈，不要提交给上述项目。

2wist 是自由软件，采用 [GNU GPL 第 3 版或更高版本](LICENSE)。第三方组件遵循各自的许可证，详见[第三方组件](THIRD_PARTY.md)。

[构建](docs/build.md) · [核心修改](core) · [驱动修改](drivers/mesa) · [启动器](launcher) · [源代码包](https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-source.tar.xz) · [第三方组件](THIRD_PARTY.md)

<sub>PlayStation 和 PS2 是 Sony Interactive Entertainment 的商标。</sub>
