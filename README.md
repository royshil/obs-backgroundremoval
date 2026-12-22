<!--
SPDX-FileCopyrightText: 2021-2026 Roy Shilkrot <roy.shil@gmail.com>
SPDX-FileCopyrightText: 2023-2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: Apache-2.0
-->

<img src="docs/logo.svg" alt="The Background Removal plugin logo" width="128" height="128">

# Background Removal / Virtual Green-screen for OBS Studio

Virtual Green-screen for OBS Studio, running on the same GPU as OBS Studio

The plugin adds Background Removal to the effect filters of OBS Studio. It finds you in the picture with a segmentation
model, and makes the background transparent, or blurs it like a camera focusing on you. Put another source, such as an
image, a browser or a video, below your camera, and it shows through as your new background.

**GPU-ready, yet works with or without a GPU. Just add it to the OBS Studio you use.**

Your video never leaves your computer. The plugin goes online only to check the version number of its latest release.

## Models

- [SelfieSegmenter (landscape)](https://developers.google.com/edge/mediapipe/solutions/vision/image_segmenter#selfie-model)
  of Google MediaPipe, under Apache-2.0: segments the portrait of a person close to the camera, as in a video call. It
  looks at a small 256 x 144 picture, so it runs fast even without a GPU.

## Install

| OS          | Version         | Package | prio |
| ----------- | --------------- | ------- | ---- |
| Windows     | 11              | MSI     | 1    |
| macOS       | 13 or later     | PKG     | 1    |
| Debian      | Stable or later | DEB     | 1    |
| Ubuntu      | 24.04 or later  | DEB     | 1    |
| Fedora      | 44 or later     | RPM     | 1    |
| Linux Mint  | 22 or later     | DEB     | 2    |
| Pop!_OS     | 24.04 or later  | DEB     | 2    |
| Arch Linux  | Rolling         | AUR     | -    |
| EndeavourOS | Rolling         | AUR     | -    |
| Manjaro     | Rolling         | AUR     | -    |
| CachyOS     | Rolling         | AUR     | -    |
| openSUSE    | Tumbleweed      | Source  | -    |

**Binary packages for Windows, macOS, Ubuntu, Debian, and Fedora:**

See the [latest release](https://github.com/royshil/obs-backgroundremoval/releases/latest).

**AUR packages for Arch Linux:**

- [obs-backgroundremoval](https://aur.archlinux.org/packages/obs-backgroundremoval)
- [obs-backgroundremoval-git](https://aur.archlinux.org/packages/obs-backgroundremoval-git)

**Flathub:**

- [com.obsproject.Studio.Plugin.BackgroundRemoval](https://flathub.org/apps/com.obsproject.Studio.Plugin.BackgroundRemoval)

```sh
flatpak install flathub com.obsproject.Studio.Plugin.BackgroundRemoval
```

**Build from source on Linux:**

On openSUSE Tumbleweed, install the packages for the build first:

```sh
sudo zypper install cmake gcc-c++ git libcurl-devel obs-studio-devel qt6-base-devel simde-devel
```

```sh
git clone https://github.com/royshil/obs-backgroundremoval.git
cd obs-backgroundremoval
cmake -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
cmake --install build --prefix ~/.config/obs-studio/plugins/obs-backgroundremoval --component UserPlugin
```

## Usage

1. Select your camera, or another video source, and open its filters.
2. Under Effect Filters, add Background Removal.
3. In the settings of the filter, leave the background transparent, turn on Replace Background to draw an image
   behind you, or turn on Blur Background to blur it. Both can be on together, to blur the image.

The [usage guide](https://royshil.github.io/obs-backgroundremoval/usage.html) explains the settings, and the
[video guides on YouTube](https://www.youtube.com/playlist?list=PLfd4SnaQQz_DVr_18OQozucYmiC56rRhy) show them in use.

## Support

- Stuck on something? Just ask in [General](https://github.com/royshil/obs-backgroundremoval/discussions/new?category=general).
- Feature requests go to [Ideas](https://github.com/royshil/obs-backgroundremoval/discussions/new?category=ideas).
- If the plugin misbehaves, open a [bug report](https://github.com/royshil/obs-backgroundremoval/issues/new?template=bug_report.md)
  with your OS and hardware, the exact version of OBS Studio, how you installed the plugin, the steps to reproduce the
  problem, and your OBS Studio log.
- If OBS Studio crashes, open a [crash report](https://github.com/royshil/obs-backgroundremoval/issues/new?template=crash_report.yml)
  and upload the crash report that OBS Studio wrote.
- To report a security vulnerability, follow [SECURITY.md](SECURITY.md) and do not open a public issue.

## How It Works

Everything runs on your computer. Video frames and anything derived from them won't be sent anywhere outside your computer.

```mermaid
flowchart LR
  in["Raw frame"] --> scale["Downscale"]
  scale --> model["Coarse mask"]
  model --> draw["Compositing"]
  in --> draw
  draw --> out["Desired frame"]
```

## Contributing

Pull requests are always welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) first: every commit must be signed and
signed off (`git commit -s -S`). Follow the [Code of Conduct](CODE_OF_CONDUCT.md) in every space of the project.

## Maintainers

- Roy Shilkrot ([@royshil](https://github.com/royshil))
- Kaito Udagawa ([@umireon](https://github.com/umireon))

If you find the plugin useful, please consider sponsoring us on GitHub: [royshil](https://github.com/sponsors/royshil),
[umireon](https://github.com/sponsors/umireon).

## License

The plugin is licensed under the [GNU General Public License v3.0 or later](LICENSE) (`GPL-3.0-or-later`). Some files
are under other licenses: each file states its own, and [LICENSES](LICENSES) holds their texts.

## References

- [Background Removal / Virtual Green-screen on the OBS Forums](https://obsproject.com/forum/resources/1260/)

## Star History

![GitHub Star History](https://royshil.github.io/obs-backgroundremoval/star-history.svg)

## Download Trends

![GitHub Release Download Trends](https://royshil.github.io/obs-backgroundremoval/download-trends.svg)
