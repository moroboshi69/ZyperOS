# The image mk/build-pcsx-rearmed.sh builds the PlayStation core in: the
# compiler libretro's buildbot builds it with, so the core ZyperOS builds
# differs from the buildbot's build of the same commit by its patches and
# nothing else. The buildbot's core says which compiler: its .comment is
# "GCC: (Ubuntu 12.4.0-2ubuntu1~24.04.2) 12.4.0", Ubuntu 24.04's gcc-12, run
# as a linux/arm64 container (natively on an Apple Silicon Mac). Up to
# 7b0e8f8 it was Ubuntu 22.04's gcc-12 12.3.0.
#
#   docker build --platform linux/arm64 -f mk/pcsx-rearmed.Dockerfile -t zyperos-pcsx-rearmed mk
FROM ubuntu:24.04@sha256:541f4bc68ba6724c7bbf055e3f8e9fd1be134f690a5521a22e7904249ed82f09

# Ubuntu's archive keeps only the newest build of a package, so the packages
# come from snapshot.ubuntu.com, the archive as it was on a day. It is served
# over https only, so the certificates come first, from today's archive; nothing
# the core is made of does.
ARG UBUNTU_SNAPSHOT=20261223T160000Z
RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends ca-certificates \
    && rm -rf /var/lib/apt/lists/* /etc/apt/sources.list.d/ubuntu.sources \
    && for suite in noble noble-updates noble-security; do \
           echo "deb https://snapshot.ubuntu.com/ubuntu/${UBUNTU_SNAPSHOT} $suite main universe"; \
       done > /etc/apt/sources.list

RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        gcc-12=12.4.0-2ubuntu1~24.04.2 \
        libc6-dev \
        make \
        binutils \
    && rm -rf /var/lib/apt/lists/*

# Where libretro's CI builds it (its Makefile.libretro knows the path)
WORKDIR /builds/libretro/pcsx_rearmed
