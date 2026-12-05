#!/bin/sh
# Oxygram: сборка на NetBSD. Запускать от root:  sh build-netbsd.sh
# Переменные: JOBS (потоки сборки, по умолчанию 1), WORK (куда качать TDLib).
# OXYGRAM_INSTALL_EXTRAS=0 пропускает необязательные пакеты.
# OXYGRAM_STATIC_TDLIB=ON линкует TDLib статически.
set -eu

TD_COMMIT=d18edaa2992e9caf2968d44b5fb8bec52ebd1e66   # TDLib 1.8.71
JOBS=${JOBS:-1}
WORK=${WORK:-/usr/local/src}
HERE=$(cd "$(dirname "$0")" && pwd)

echo "==> Пакеты"
if [ "${OXYGRAM_INSTALL_PACKAGES:-1}" != 0 ]; then
    pkgin -y install cmake gperf git qt6-qtbase
fi
# Настоящий стиль Oxygen и иконки. Если пакетов нет, будет Fusion с палитрой Oxygen.
if [ "${OXYGRAM_INSTALL_EXTRAS:-1}" != 0 ]; then
    pkgin -y install qt6-qtimageformats || echo "!!! Не установлен плагин WebP"
    pkgin -y install noto-emoji-ttf || echo "!!! Не установлен шрифт эмодзи"
    pkgin -y install plasma6-oxygen || echo "!!! Не установлен стиль Oxygen, авто использует Fusion"
    pkgin -y install oxygen-icons || echo "!!! Не установлены иконки Oxygen"
fi

echo "==> Память"
mem_mb=$(( $(sysctl -n hw.physmem64) / 1048576 ))
if [ "$mem_mb" -lt 3500 ] && [ ! -f /swapfile ]; then
    echo "RAM ${mem_mb} МБ, TDLib может не влезть. Делаю временный своп 4 ГБ в /swapfile"
    dd if=/dev/zero of=/swapfile bs=1m count=4096
    chmod 600 /swapfile
    swapctl -a /swapfile
fi

echo "==> TDLib (долго: от получаса до пары часов)"
if [ ! -f /usr/local/lib/cmake/Td/TdConfig.cmake ]; then
    mkdir -p "$WORK/td"
    cd "$WORK/td"
    [ -d .git ] || git init -q
    git fetch -q --depth 1 https://github.com/tdlib/td "$TD_COMMIT"
    git checkout -q FETCH_HEAD
    mkdir -p build
    cd build
    cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local ..
    cmake --build . --target install -j "$JOBS"
else
    echo "уже установлена, пропускаю"
fi

echo "==> Oxygram"
cd "$HERE"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="/usr/pkg/qt6;/usr/local" \
    -DOXYGRAM_STATIC_TDLIB="${OXYGRAM_STATIC_TDLIB:-OFF}"
cmake --build build -j "$JOBS"
cmake --install build

echo
echo "Готово. Запускай из XFCE под обычным пользователем: oxygram"
