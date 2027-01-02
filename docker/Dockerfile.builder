FROM debian:trixie-slim

LABEL org.opencontainers.image.title="Coustom OS Builder" \
      org.opencontainers.image.description="Debian Trixie ISO & UI build environment for Coustom OS" \
      org.opencontainers.image.source="https://github.com/lukeewarmcoder2/coustom-os"

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        bash \
        binutils \
        ca-certificates \
        clang-19 \
        curl \
        debian-archive-keyring \
        debootstrap \
        dosfstools \
        g++ \
        git \
        grub-efi-amd64-bin \
        grub-pc-bin \
        grub2-common \
        libx11-dev \
        make \
        mtools \
        pkg-config \
        qt6-base-dev \
        squashfs-tools \
        xorriso \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /workspace
CMD ["/bin/bash"]
