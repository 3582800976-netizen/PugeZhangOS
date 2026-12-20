FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    make gcc gcc-riscv64-linux-gnu binutils-riscv64-linux-gnu \
    qemu-system-misc python3 xxd ca-certificates \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /workspace
COPY . .
CMD ["make", "check"]
