# Building 2wist

You need a 64-bit PC with Ubuntu 24.04 (WSL works), about 6 GB of free disk space, and arm64 packages in apt.

1. Get `2wist-v0.1.9-source.tar.xz` from the release. It holds this repository, the execution profiles, the game patches and, in `work/`, the patched sources of ARMSX2 and Mesa and the archives of the libraries. ARMSX2's apps for Android, iOS and the desktop are left out: 2wist does not use them.
2. If apt has no arm64 packages yet, add `http://ports.ubuntu.com/ubuntu-ports` for `noble` and `noble-updates` with `Architectures: arm64`, and limit the existing entries to `amd64`.
3. `sudo bash tools/setup-ubuntu.sh`, then add `/opt/2wist-meson/bin` to `PATH`.
4. `bash build.sh work` in the unpacked folder

The result is `2wist-v0.1.9-BananaOS-RG-DS.zip` in `work`. `JOBS=4` limits the load.

| Part | Script | Result |
| --- | --- | --- |
| Graphics driver | `drivers/mesa/build.sh` | `mesa-out/` |
| Libraries of the core | `core/deps.sh` | `deps/` |
| Core | `core/build.sh` | `armsx2_libretro.so` |
| Launcher and game list | `launcher/build.sh` | `launcher/` |
| ZIP | `tools/package.py` | the ZIP |

The path of the folder must not contain spaces.

`sources.lock` in `core` and `drivers/mesa` pins the upstream commit, its tree, the patch and the patched tree. `tools/source.sh` stops if one differs. A clone of the repository alone also builds: it downloads the sources and has no profiles, so the result is slower.

The core and the driver in the release were built step by step from the same sources, compiler and profiles. A build with these scripts gives the same program, but not the same bytes.
