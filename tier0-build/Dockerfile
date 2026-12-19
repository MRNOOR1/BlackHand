FROM ubuntu:24.04@sha256:9c7f200c07e3d4a03e7249d2c16bf66a51120fb876aa2242cf31451412543289

ENV DEBIAN_FRONTEND=noninteractive

# cmake, libevent-dev (for tmux below), libnotcurses-dev, libssl-dev,
# libglib2.0-dev, libasound2-dev, libmpg123-dev and pkg-config are only for
# make test: they build and run host tests on Linux. Buildroot builds the
# device's own copies.
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        bash \
        bc \
        bison \
        build-essential \
        ca-certificates \
        ccache \
        cmake \
        cpio \
        file \
        flex \
        git \
        gawk \
        gzip \
        libasound2-dev \
        libevent-dev \
        libglib2.0-dev \
        libmpg123-dev \
        libncurses-dev \
        libnotcurses-dev \
        libssl-dev \
        locales \
        make \
        patch \
        pkg-config \
        python3 \
        rsync \
        sed \
        tar \
        unzip \
        wget \
        xz-utils \
    && rm -rf /var/lib/apt/lists/*

# make test runs the UI in tmux 3.3a, the version on the device. Ubuntu's
# 3.4 answers a start-up query in a way notcurses can't parse, and the UI
# never starts (see tier2-display/README.md).
RUN wget -q https://github.com/tmux/tmux/releases/download/3.3a/tmux-3.3a.tar.gz \
    && echo "e4fd347843bd0772c4f48d6dde625b0b109b7a380ff15db21e97c11a4dcdf93f  tmux-3.3a.tar.gz" | sha256sum -c \
    && tar xzf tmux-3.3a.tar.gz && cd tmux-3.3a \
    && ./configure --prefix=/usr/local > /dev/null && make -j"$(nproc)" > /dev/null && make install > /dev/null \
    && cd .. && rm -rf tmux-3.3a tmux-3.3a.tar.gz

RUN locale-gen en_US.UTF-8
ENV LANG=en_US.UTF-8
ENV LC_ALL=en_US.UTF-8

# Buildroot refuses to run as root (host packages abort their configure).
# /work/cache is a named volume (Buildroot, downloads, ccache, outputs): a
# new volume copies this directory's ownership, so builder can write to it.
RUN useradd -m -s /bin/bash builder \
    && mkdir -p /work/cache /work/blackhand \
    && chown -R builder:builder /work
USER builder
WORKDIR /work/blackhand
