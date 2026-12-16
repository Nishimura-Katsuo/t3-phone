#!/bin/bash
# Build the QRTR name service needed by 4.19, plus the modern service clients.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
base=$HOME/.local/state/t3-phone/qcom
mkdir -p "$base/bin"
cd "$base"
fetch() {
    local project=$1 dir=$2 rev=$3
    if [ ! -d "$dir" ]; then
        git init -q "$dir"
        git -C "$dir" fetch -q --depth=1 "https://github.com/linux-msm/$project.git" "$rev"
        git -C "$dir" checkout -q --detach FETCH_HEAD
    fi
    test "$(git -C "$dir" rev-parse HEAD)" = "$rev"
    git -C "$dir" diff --quiet HEAD
}
fetch qrtr qrtr-ns 9dc7a88548c27983e06465d3fbba2ba27d4bc050
fetch qrtr qrtr 29e36ae164389580a0f8ea7a7fdb728140ae978d
fetch pd-mapper pd-mapper 34ae9570a7ab70850c84ba65bcc6994a73eabc79
fetch tqftpserv tqftpserv eb4b9a04ff92d2753ededf32cc3b6ed287f6e29b
fetch rmtfs rmtfs b30a3eb38f9af283f18dbd3c7755653efc52c094

compile() {
    aarch64-linux-gnu-gcc -Os -s -static -Wall -ffunction-sections -fdata-sections \
        -Wl,--gc-sections -o "bin/$1" "${@:2}"
}
compile qrtr-ns -Iqrtr-ns/lib qrtr-ns/lib/logging.c \
    qrtr-ns/src/{addr,ns,map,hash,waiter,util}.c
lib=(-Iqrtr/include qrtr/lib/{logging,qrtr,qmi}.c)
compile qrtr-lookup qrtr/src/lookup.c "${lib[@]}"
# The downstream kernel uses PIL and subsystem_restart, without a remoteproc
# class. Supply a one-entry directory of firmware paths in /run instead.
sed 's|/sys/class/remoteproc|/run/t3-pil|g' pd-mapper/pd-mapper.c >pd.c
# The phone only has uncompressed manifests.
sed '/^#include <lzma.h>/d; s/^extern int lzma_decomp.*;/static int lzma_decomp(const char *file) { return -1; }/' \
    pd-mapper/json.c >json.c
compile pd-mapper -Ipd-mapper pd.c json.c pd-mapper/{assoc,servreg_loc}.c "${lib[@]}"
sed 's|/sys/class/remoteproc|/run/t3-pil|g' tqftpserv/translate.c >translate.c
compile tqftpserv -Itqftpserv translate.c tqftpserv/tqftpserv.c "${lib[@]}"
compile rmtfs -Irmtfs rmtfs/{qmi_rmtfs,rmtfs,rproc,storage,util}.c \
    "$here/rmtfs-uio.c" "${lib[@]}" -pthread
sha256sum bin/*
