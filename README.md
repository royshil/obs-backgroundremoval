<!--
SPDX-FileCopyrightText: 2021-2026 Roy Shilkrot <roy.shil@gmail.com>
SPDX-FileCopyrightText: 2023-2026 Kaito Udagawa <umireon@kaito.tokyo>

SPDX-License-Identifier: GPL-3.0-or-later
-->

# OBS Plugin: Portrait Background Removal / Virtual Green-screen and Low-Light Enhancement

<div align="center">

[![GitHub](https://img.shields.io/github/license/royshil/obs-backgroundremoval)](https://github.com/royshil/obs-backgroundremoval/blob/main/LICENSE)
[![Push (main) CI](https://github.com/royshil/obs-backgroundremoval/actions/workflows/push-main.yml/badge.svg)](https://github.com/royshil/obs-backgroundremoval/actions/workflows/push-main.yml)
[![Total downloads](https://img.shields.io/github/downloads/royshil/obs-backgroundremoval/total)](https://github.com/royshil/obs-backgroundremoval/releases)
![Flathub](https://img.shields.io/flathub/downloads/com.obsproject.Studio.Plugin.BackgroundRemoval?label=Flathub%20Installs)
[![GitHub release (latest by date)](https://img.shields.io/github/v/release/royshil/obs-backgroundremoval)](https://github.com/royshil/obs-backgroundremoval/releases)

</div>

A plugin for [OBS Studio](https://obsproject.com/) that allows you to replace the background in portrait images and video, as well as enhance low-light scenes.

<p align="center">
    <a href="https://royshil.github.io/obs-backgroundremoval/">
    <b>⬇️ Download & Install OBS Background Removal ⬇️</b>
    </a>
</p>

Or, browse versions on [releases page](https://github.com/royshil/obs-backgroundremoval/releases).

> Not working? Please try [the Lite version (Live Background Removal Lite)](https://github.com/kaito-tokyo/live-backgroundremoval-lite) developed by one of us (Kaito Udagawa).

## Usage

<div style="text-align:center;">
<video src="https://github.com/royshil/obs-backgroundremoval/assets/1067855/5ba5aae2-7ea2-4c90-ad45-fba5ccde1a4e" width="320"></video>
</div>

Check out the [usage guide page](https://royshil.github.io/obs-backgroundremoval/usage/) for usage walkthrough and recommendations.

Additional tutorial videos:

- [▶︎ Official guide to the Background Removal plugin for OBS Studio on YouTube](https://www.youtube.com/playlist?list=PLfd4SnaQQz_DVr_18OQozucYmiC56rRhy)
- Depth of Field effect: https://youtu.be/jC3EKSpNjQk
- Low-light enhancement: https://youtu.be/WSBLYWFrn2Q
- Remove background from ANY object (not just human): https://youtu.be/N74VCDCToX8

## Packaging policy

[Latest release](https://github.com/royshil/obs-backgroundremoval/releases/latest)

The version of OBS Studio MUST be above 30.2.3 (Windows), 32.2.2 (macOS), or 30.0.2 (Linux).

- MSI for Windows 11
- PKG for macOS (universal)
- DEB for latest Ubuntu LTS at the release time
- DEB for Debian Stable at the release time
- RPM for latest Fedora at the release time
- Arch PKGBUILD is available on [AUR](https://aur.archlinux.org/packages/obs-backgroundremoval)
- Flatpak is available on [FlatHub](https://flathub.org/en/apps/com.obsproject.Studio.Plugin.BackgroundRemoval)

## How to build from source

**Windows**:

```pwsh
git clone https://github.com/royshil/obs-backgroundremoval.git
cd obs-backgroundremoval
git submodule update --init
```

**Platforms we support building from source officially:**

```
git clone https://github.com/royshil/obs-backgroundremoval.git
cd obs-backgroundremoval
sudo ./bin/bootstrap
./bin/setup
./bin/build
sudo dpkg -i build/obs-backgroundremoval_*.deb
```

The supported platforms are:

- Debian Forky (x86_64 and arm64)

We plan to add building scripts for popular platforms such as Windows, Mac, and various distributions of Linux.

## Introduction

This plugin is meant to make it easy to replace the background in portrait images and video.
It is using a neural network to predict the mask of the portrait and remove the background pixels.
It's easily composable with other OBS plugins to replace the background with e.g. an image or
a transparent color.

If you like this work, which is given to you completely free of charge, please consider supporting it by sponsoring us on GitHub:

- https://github.com/sponsors/royshil
- https://github.com/sponsors/umireon

### Support and Help

Reach out to us on [GitHub Discussions](https://github.com/royshil/obs-backgroundremoval/discussions) or the [OBS Plugins forum](https://obsproject.com/forum/resources/background-removal-portrait-segmentation.1260/) for online / immediate help.

If you found a bug or want to suggest a feature or improvement please open an [issue](https://github.com/royshil/obs-backgroundremoval/issues).

If you are looking for hands-on help or private consultation please select a [sponsorship tier](https://github.com/sponsors/royshil?frequency=one-time).

### Technical Details

GPU support:

- On Windows, macOS and Linux, the segmentation model runs on the GPU as OBS shaders, so no inference runtime is needed.
- On macOS, this plugin does not support cross-architecture translation (Rosetta2). Intel binaries on Apple Silicon or Apple Silicon binaries on Intel will crash.
- The goal of this plugin is to be available for everyone on every system, even if they don't own a GPU.

The pretrained model weights used for portrait foreground segmentation are taken from:

- https://huggingface.co/onnx-community/mediapipe_selfie_segmentation_landscape

Some more information about how I built it: https://www.morethantechnical.com/2021/04/15/obs-plugin-for-portrait-background-removal-with-onnx-sinet-model/ and https://www.morethantechnical.com/2023/05/20/building-an-obs-background-removal-plugin-a-walkthrough/

### Code Walkthrough

This video on YouTube will take you through the major parts of the code and explain them.

<div align="center">
    <a href="https://youtu.be/iFQtcJg0Wsk" target="_blank">
    <img width="50%" src="https://img.youtube.com/vi/iFQtcJg0Wsk/maxresdefault.jpg"/>
    </a>
</div>

## Download Trends and Star History

<div align="center">

![Download Trends](docs/download-trends.svg)
![GitHub Star History](docs/star-history.svg)

</div>
