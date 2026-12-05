#!/bin/sh
set -eux

export PATH="/usr/pkg/bin:/usr/pkg/sbin:/usr/sbin:$PATH"
export PKG_PATH="https://cdn.NetBSD.org/pub/pkgsrc/packages/NetBSD/x86_64/11.1/All"
uname -a
command -v cc
/usr/sbin/pkg_add -u cmake gperf git qt6-qtbase

OXYGRAM_INSTALL_PACKAGES=0 OXYGRAM_INSTALL_EXTRAS=0 OXYGRAM_STATIC_TDLIB=ON \
    JOBS=2 WORK=/tmp/oxygram-deps sh build-netbsd.sh

ldd /usr/local/bin/oxygram > /tmp/oxygram-ldd.txt
cat /tmp/oxygram-ldd.txt
if grep -E 'not found|libtdjson' /tmp/oxygram-ldd.txt; then
    exit 1
fi
tar -czf oxygram-netbsd-11.1-amd64.tar.gz -C /usr/local/bin oxygram
