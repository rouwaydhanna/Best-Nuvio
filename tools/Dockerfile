# Cross-compilation toolchain for the native app (webOS 4 / ARMv7).
#
# This recipe exists because the image was built by hand on 30/08 and got lost:
# without a versioned Dockerfile there was no way to rebuild the environment, and without
# an ARM binary there is nothing to install on the TV. Don't delete it.
#
#   docker build --platform linux/arm64 -t nuvio-webos-sdk tools/
#
# Best Nuvio: on an x86_64 machine (Linux PC, GitHub Actions) use the x86 SDK:
#   docker build --platform linux/amd64 \
#     --build-arg SDK_URL=https://github.com/openlgtv/buildroot-nc4/releases/download/webos-a38c582/arm-webos-linux-gnueabi_sdk-buildroot-x86_64.tar.gz \
#     -t nuvio-webos-sdk tools/
#   NUVIO_DOCKER_PLATFORM=linux/amd64 bash tools/arm.sh --ipk --build
#
# The SDK is openlgtv's buildroot. `relocate-sdk.sh` needs to run once
# after extracting: buildroot stores absolute paths of the host where it was
# generated, and without relocating gcc can't find its own sysroot.
FROM debian:bookworm-slim

ARG SDK_URL=https://github.com/openlgtv/buildroot-nc4/releases/download/webos-a38c582/arm-webos-linux-gnueabi_sdk-buildroot-aarch64.tar.gz

RUN apt-get update \
  && apt-get install -y --no-install-recommends ca-certificates curl file xz-utils \
     autoconf automake libtool make gcc g++ meson ninja-build pkg-config python3 \
  && rm -rf /var/lib/apt/lists/*

RUN curl -fsSL "$SDK_URL" -o /tmp/sdk.tar.gz \
  && mkdir -p /opt \
  && tar -xzf /tmp/sdk.tar.gz -C /opt \
  && rm /tmp/sdk.tar.gz \
  && /opt/arm-webos-linux-gnueabi_sdk-buildroot/relocate-sdk.sh

ENV PATH=/opt/arm-webos-linux-gnueabi_sdk-buildroot/bin:$PATH
ENV NUVIO_SYSROOT=/opt/arm-webos-linux-gnueabi_sdk-buildroot/arm-webos-linux-gnueabi/sysroot

# The firmware doesn't provide libass. The full renderer and its text
# components go in static in the image prefix and are linked by tools/arm.sh.
ENV NUVIO_ASS_ROOT=/opt/nuvio-ass
COPY build-ass-arm.sh /tmp/build-ass-arm.sh
RUN chmod +x /tmp/build-ass-arm.sh \
  && CC=arm-webos-linux-gnueabi-gcc NUVIO_SYSROOT="$NUVIO_SYSROOT" \
     NUVIO_ASS_ROOT="$NUVIO_ASS_ROOT" /tmp/build-ass-arm.sh \
  && rm -f /tmp/build-ass-arm.sh

WORKDIR /work
