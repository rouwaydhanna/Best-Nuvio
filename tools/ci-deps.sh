#!/bin/bash
# What the build, the tests and the walks need on Ubuntu 24.04 (GitHub's
# machines and the cloud sessions). Safe to run again.
set -euo pipefail
sudo=; [ "$(id -u)" = 0 ] || sudo=sudo
$sudo apt-get update -qq
$sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
  build-essential ccache lld pkg-config ripgrep xvfb xauth ffmpeg python3-numpy \
  libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libass-dev \
  libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev \
  libcurl4-openssl-dev zlib1g-dev libgl-dev libgles-dev libegl-dev \
  libgl1-mesa-dri libegl-mesa0 \
  libgstreamer1.0-dev gstreamer1.0-plugins-base   # tests/truehd_out.sh, tests/dolby_out.sh
