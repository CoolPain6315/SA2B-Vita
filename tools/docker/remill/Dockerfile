# Remill 5.0.7 (c0f90b9), the exact lifter OpenSA2 pins (tools/pins.json), on Ubuntu 20.04.
# Build: docker build -t sa2v-remill -f tools/docker/remill/Dockerfile tools-ext/remill
FROM ubuntu:20.04
ENV DEBIAN_FRONTEND=noninteractive
COPY remill-5.0.7.c0f90b9-x86_64.deb /tmp/remill.deb
RUN apt-get update && apt-get install -y --no-install-recommends /tmp/remill.deb libedit2 zlib1g libtinfo6 g++-multilib && rm -rf /var/lib/apt/lists/* /tmp/remill.deb
