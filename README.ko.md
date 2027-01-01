<p align="center"><a href="README.md">English</a> · <strong>한국어</strong> · <a href="README.zh-CN.md">简体中文</a></p>

<p align="center"><img src="assets/banner.svg" width="100%" alt="2wist, RG DS 시리즈용 PS2 에뮬레이터, 개발 중"></p>

<p align="center">
  <a href="https://github.com/ievy3/2wist/releases/tag/v0.1.8"><img src="https://img.shields.io/badge/릴리즈-0.1.8-FF4562" alt="릴리즈: 0.1.8"></a>
  <a href="https://github.com/ievy3/2wist/releases"><img src="https://img.shields.io/github/downloads/ievy3/2wist/total?label=%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C&amp;color=7C62BE&amp;cacheSeconds=3600" alt="다운로드"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/라이선스-GPL--3.0--or--later-2A1A52" alt="라이선스: GPL-3.0-or-later"></a>
</p>

<p align="center"><strong>BananaOS를 쓰는 Anbernic RG DS 시리즈용 PS2 에뮬레이터. 두 화면에 맞춰 만들었습니다.</strong></p>

<p align="center"><sub>Sony Interactive Entertainment, Anbernic, Retroid와 관계없는 독립 프로젝트입니다. 게임과 BIOS는 들어 있지 않습니다.</sub></p>

<p align="center"><strong>0.1.8</strong> · RG DS용 시험판 · BananaOS 0.8.3에서 시험</p>

<p align="center"><a href="https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-BananaOS-RG-DS.zip"><strong>내려받기</strong></a> · <a href="#설치">설치 방법</a> · <a href="docs/guide.ko.md">사용 설명서</a> · <a href="docs/releases/v0.1.8.ko.md">배포 안내</a></p>

<p align="center"><strong>Retroid Pocket Duo Lite</strong> · 첫 시험판 0.1.6 · <a href="https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite.zip"><strong>내려받기</strong></a> · <a href="#retroid-pocket-duo-lite">설치 방법</a></p>

<p align="center">
  <a href="assets/screenshots/v0.1.0/ko/list.png"><img src="assets/screenshots/v0.1.0/ko/list.png" width="46%" alt="위 화면에 표지가 나오는 게임 목록"></a>
  <a href="assets/screenshots/v0.1.0/ko/resume.png"><img src="assets/screenshots/v0.1.0/ko/resume.png" width="46%" alt="시작 전에 저장 슬롯 고르기"></a>
  <a href="assets/screenshots/v0.1.0/ko/dashboard.png"><img src="assets/screenshots/v0.1.0/ko/dashboard.png" width="46%" alt="플레이 중 아래 화면의 대시보드"></a>
  <a href="assets/screenshots/v0.1.0/ko/sticks.png"><img src="assets/screenshots/v0.1.0/ko/sticks.png" width="46%" alt="스틱 보정"></a>
</p>

<p align="center"><sub>그림마다 위쪽이 위 화면, 아래쪽이 아래 화면입니다. 게임은 모두 지어낸 것입니다. 2wist의 실제 화면 코드를 PC에서 돌려 그렸으며, 대시보드의 숫자는 측정값이 아니라 예시입니다.</sub></p>

<details>
<summary>화면 더 보기: 테마, 검색, 절반 그리기, BIOS 안내</summary>

<p align="center">
  <a href="assets/screenshots/v0.1.0/ko/light.png"><img src="assets/screenshots/v0.1.0/ko/light.png" width="31%" alt="밝은색 테마"></a>
  <a href="assets/screenshots/v0.1.0/ko/black.png"><img src="assets/screenshots/v0.1.0/ko/black.png" width="31%" alt="검정 테마"></a>
  <a href="assets/screenshots/v0.1.0/ko/search.png"><img src="assets/screenshots/v0.1.0/ko/search.png" width="31%" alt="검색"></a>
  <a href="assets/screenshots/v0.1.0/ko/half.png"><img src="assets/screenshots/v0.1.0/ko/half.png" width="31%" alt="절반 그리기"></a>
  <a href="assets/screenshots/v0.1.0/ko/bios.png"><img src="assets/screenshots/v0.1.0/ko/bios.png" width="31%" alt="BIOS 안내"></a>
</p>

</details>

## 먼저 알아 두세요

- **초기 시험판입니다.** PS2는 이 휴대기에 버거운 기종이고, 특히 CPU가 벽입니다. 무거운 게임은 제 속도가 나오지 않으며, 모든 게임을 제 속도로 돌리는 것은 현실적인 목표가 아닙니다.
- **RG DS에서만 시험했습니다.** RG DS Plus에서는 이 버전을 시험하지 않았습니다. Retroid Pocket Duo Lite용은 [따로 있습니다](#retroid-pocket-duo-lite).
- 본인의 본체와 디스크에서 직접 추출한 BIOS와 게임이 필요합니다.

## 주요 기능

- **두 화면을 쓰는 게임 목록.** 위 화면에는 고른 게임의 표지와 디스크, 플레이 시간, 최근 실행일, 저장 슬롯이 나오고 아래 화면에는 목록이 나옵니다. **START**를 누르면 목록이 표지 열 장으로 바뀝니다. 라이브러리, 최근, 즐겨찾기 탭이 있습니다.
- **하던 곳에서 바로 이어하기.** 게임마다 저장 슬롯이 10개입니다. 저장이 있으면 시작하기 전에 장면 그림을 보고 고릅니다.
- **게임 중 대시보드.** 아래 화면에 속도, CPU·GPU 온도, 메모리, 플레이 시간, 저장 슬롯, 설정이 나옵니다. 아래 화면만 끌 수도 있습니다.
- **전체 설정과 게임별 설정.** 그래픽, 조작, 시스템 항목마다 위 화면에 그림 설명이 나옵니다. 내부 해상도 1~4배, 넓은 화면 패치, 치트, 빨리 감기를 지원합니다.
- **기기에 맞춘 조작.** 버튼 배치, 스틱 보정, 데드존, 오른쪽 스틱 감도, 버튼으로 시점 조작을 설정할 수 있습니다.
- **초성 검색.** 한글 초성은 물론 중국어 병음과 주음으로도 찾습니다.
- **10개 언어와 테마 3종.** 남색, 밝은색, 검정. 언어는 BananaOS를 따르거나 직접 고릅니다.
- **설정에서 바로 업데이트.** 새 버전이 나오면 알려 줍니다. 직접 시작할 때만, 서명된 파일만 설치합니다. 세이브와 설정은 그대로 두고, 새 버전이 시작되지 않으면 이전 버전으로 되돌립니다.
- **화면 자동 끄기.** 5분 동안 입력이 없으면 화면 불빛만 끄고 게임은 계속됩니다. 시간을 바꾸거나 끌 수 있습니다.
- **RG DS에 맞춘 코어와 그래픽 드라이버.** 코어는 [PCSX2](https://github.com/PCSX2/pcsx2)의 ARM64 이식판인 [ARMSX2](https://github.com/ARMSX2/ARMSX2)를 바탕으로 합니다. 드라이버는 [Mesa](https://mesa3d.org) Panfrost를 고친 것으로 2wist만 사용하며, 시스템 드라이버는 그대로 둡니다.

## 설치

1. [`2wist-v0.1.8-BananaOS-RG-DS.zip`](https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-BananaOS-RG-DS.zip)을 받으세요. 기기 전원을 끄고 SD카드 1을 꺼냅니다.
2. PC에서 카드 1의 **데이터 영역**을 엽니다. `roms`와 `banana` 폴더가 있는 곳입니다. ZIP 안의 `2wist`와 `store` 폴더를 맨 위에 복사해 기존 폴더와 합치세요.
3. BIOS(`.bin`)는 `roms/ps2/bios`에, 게임은 `roms/ps2`에 넣습니다. 카드 1과 2 어느 쪽이든 됩니다. CHD, ISO, CSO, BIN, IMG를 읽습니다.
4. 카드를 다시 넣고 전원을 켠 뒤 **앱 → 2wist**를 엽니다. 보이지 않으면 기기를 다시 시작하세요.

> **이미 `2wist` 폴더가 있나요?** 세이브가 들어 있으니 지우지 마세요. 백업한 뒤 그 위에 덮어쓰세요.

<details><summary>파일 확인 · SHA-256</summary><code>95d065fed1592f4d382af6bd5bf08aa98cea08991211c2f83a9f1bd7f61a7de3</code></details>

### Retroid Pocket Duo Lite

이 기기용 ZIP은 따로 있으며, BananaOS를 쓰는 Duo Lite 전용입니다. 첫 시험판은 0.1.6이고, 설정과 저장 슬롯 문제는 RG DS판과 똑같이 고쳐져 있습니다. 그래픽 드라이버는 시스템의 것을 씁니다.

1. [`2wist-v0.1.6-BananaOS-Duo-Lite.zip`](https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite.zip)을 받으세요. 기기 전원을 끄고 SD카드 1을 꺼냅니다.
2. PC에서 카드 1의 **데이터 영역**을 엽니다. `2wist` 폴더가 있으면 세이브가 들어 있으니 백업하세요. ZIP 안의 `store` 폴더만 복사해 기존 폴더와 합칩니다.
3. BIOS와 게임은 위와 같은 폴더에 넣습니다. 카드를 다시 넣고 **앱 → 2wist**를 엽니다. 보이지 않으면 기기를 다시 시작하세요.

> **두 기기의 ZIP을 섞지 마세요.** 다른 기기용 ZIP을 합치면 메뉴 항목이 바뀌어, 맞는 ZIP을 다시 복사할 때까지 2wist가 열리지 않습니다.

BananaOS 0.8.0.42-beta33을 쓰는 Duo Lite 한 대에서 자동 입력으로 시험했습니다. 버튼과 터치, 스피커 소리는 아직 직접 확인하지 못했으니, 안 되는 것이 있으면 [알려 주세요](https://github.com/ievy3/2wist/issues). 설정에서 하는 업데이트는 없습니다. 새 버전은 Duo Lite용 ZIP으로 설치하세요.

[Duo Lite 배포 안내](https://github.com/ievy3/2wist/releases/tag/v0.1.6) · [Duo Lite 파일의 SHA-256](https://github.com/ievy3/2wist/releases/download/v0.1.6/SHA256SUMS-Duo-Lite) · [Duo Lite용 추가 소스](https://github.com/ievy3/2wist/releases/download/v0.1.6/2wist-v0.1.6-BananaOS-Duo-Lite-source.tar.xz)

## 기본 조작

| 화면 | 버튼 | 동작 |
| --- | --- | --- |
| 게임 목록 | **A** / **X** / **Y** | 실행 / 설정 / 즐겨찾기 |
| 게임 목록 | **L** · **R** / **SELECT** | 탭 이동 / 검색 |
| 게임 목록 | **좌** · **우** / **START** | 이전 / 다음 페이지 / 표지 보기 |
| 플레이 중 | **F** | 대시보드 메뉴 열기 |
| 플레이 중 | **F + SELECT** / **F + Y** | 화면 저장 / 속도 숫자 표시 |
| 플레이 중 | **F + R2** | 빨리 감기 켜기·끄기 |
| 플레이 중 | **F + START** | 끝내고 목록으로 |

[사용 설명서](docs/guide.ko.md) · [표지](docs/guide.ko.md#표지) · [설정](docs/guide.ko.md#설정) · [세이브와 백업](docs/guide.ko.md#세이브와-백업) · [문제 해결](docs/guide.ko.md#문제-해결)

## 크레딧과 라이선스

| 부분 | 만든 이 |
| --- | --- |
| 2wist | [Noctil Patchworks (@ievy3)](https://github.com/ievy3): 화면 디자인과 로고, 두 화면용 실행기, 코어와 그래픽 드라이버 수정 |
| PS2 에뮬레이션 | [PCSX2](https://github.com/PCSX2/pcsx2) 팀과 기여자들. 오랜 세월 쌓아 온 성과가 이 프로젝트의 바탕입니다 |
| ARM64 코어 | [ARMSX2](https://github.com/ARMSX2/ARMSX2) 팀과 기여자들. 자체 재컴파일러로 PCSX2를 ARM64에 옮겼습니다 |
| 코어 연결 규격 | [libretro](https://www.libretro.com) 팀. 코어와 실행기를 잇는 API |
| 그래픽 드라이버 | [Mesa](https://mesa3d.org)와 Panfrost 기여자들 |
| 실행기의 바탕 | 같은 제작자의 [Peel](https://github.com/ievy3/Peel) |
| Duo Lite 화면 출력 | [@rzrbld](https://github.com/rzrbld)의 [Duo Lite 포트](https://github.com/rzrbld/bananaos_duo). 2wist의 Duo Lite 화면 코드가 이것을 바탕으로 합니다 |
| Duo Lite 시스템 | [@dj5927](https://github.com/dj5927)의 [BananaLinux-Duo](https://github.com/dj5927/BananaLinux-Duo). Retroid Pocket Duo 시리즈용 BananaOS이며, 2wist의 Duo Lite판은 이것을 기반으로 만들고 시험했습니다 |
| 시스템 | BananaOS를 만드는 [BananaLinux](https://github.com/Bananalinux/BananaLinux) 프로젝트 |
| 게임 패치와 제목 | [PCSX2 patches](https://github.com/PCSX2/pcsx2_patches)와 PCSX2 게임 목록의 기여자들 |
| 표지 (선택해서 내려받기) | xlenore와 기여자들의 [ps2-covers](https://github.com/xlenore/ps2-covers). 2wist에는 표지가 들어 있지 않습니다 |
| 글꼴 | The Nunito Project Authors의 [Nunito](https://github.com/googlefonts/nunito), 길형진 님과 기여자들의 [Pretendard](https://github.com/orioncactus/pretendard) |
| 라이브러리 | SDL, FreeType, HarfBuzz, libchdr, Zstandard, LZ4, cubeb, SoundTouch, VIXL, Dear ImGui 등. [버전과 라이선스 전체 목록](THIRD_PARTY.md#libraries-in-the-core) |

위의 모든 분께 감사드립니다. 2wist의 문제는 해당 프로젝트가 아니라 [여기](https://github.com/ievy3/2wist/issues)에 알려 주세요.

2wist는 [GNU GPL 3판 이상](LICENSE)을 따르는 자유 소프트웨어입니다. 외부 구성 요소는 각자의 라이선스를 따릅니다. [다른 사람이 만든 부분](THIRD_PARTY.md)을 보세요.

[빌드](docs/build.md) · [코어 변경](core) · [드라이버 변경](drivers/mesa) · [실행기](launcher) · [소스 묶음](https://github.com/ievy3/2wist/releases/download/v0.1.8/2wist-v0.1.8-source.tar.xz) · [다른 사람이 만든 부분](THIRD_PARTY.md)

<sub>PlayStation과 PS2는 Sony Interactive Entertainment의 상표입니다.</sub>
