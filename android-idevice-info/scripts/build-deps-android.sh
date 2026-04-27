#!/usr/bin/env bash
#
# Cross-compile libimobiledevice and dependencies for Android ARM64.
#
# Prerequisites:
#   - Android NDK r26+ (set ANDROID_NDK_HOME or NDK_HOME)
#   - autoconf, automake, libtool, pkg-config, git
#
# Usage:
#   ./scripts/build-deps-android.sh [--ndk /path/to/ndk] [--api 24]
#
# Output:
#   app/src/main/cpp/deps/
#     include/   — header files
#     lib/arm64-v8a/  — .so shared libraries
#

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

# Defaults
API_LEVEL=24
ABI="arm64-v8a"
HOST_TRIPLE="aarch64-linux-android"

# Library versions
OPENSSL_VERSION="3.2.1"
LIBPLIST_VERSION="2.6.0"
LIBIMOBILEDEVICE_GLUE_VERSION="1.3.0"
LIBUSBMUXD_VERSION="2.1.0"
LIBIMOBILEDEVICE_VERSION="1.3.0"

# Parse arguments
while [[ $# -gt 0 ]]; do
    case "$1" in
        --ndk)  ANDROID_NDK_HOME="$2"; shift 2;;
        --api)  API_LEVEL="$2"; shift 2;;
        *)      echo "Unknown arg: $1"; exit 1;;
    esac
done

# Find NDK
NDK="${ANDROID_NDK_HOME:-${NDK_HOME:-${ANDROID_HOME:-}/ndk-bundle}}"
if [[ ! -d "$NDK" ]]; then
    echo "ERROR: Android NDK not found. Set ANDROID_NDK_HOME."
    echo "  Example: export ANDROID_NDK_HOME=\$HOME/Android/Sdk/ndk/26.1.10909125"
    exit 1
fi
echo "Using NDK: $NDK"

# Set up cross-compilation toolchain
TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
if [[ ! -d "$TOOLCHAIN" ]]; then
    TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/darwin-x86_64"
fi
if [[ ! -d "$TOOLCHAIN" ]]; then
    echo "ERROR: Cannot find NDK toolchain in $NDK"
    exit 1
fi

export CC="$TOOLCHAIN/bin/${HOST_TRIPLE}${API_LEVEL}-clang"
export CXX="$TOOLCHAIN/bin/${HOST_TRIPLE}${API_LEVEL}-clang++"
export AR="$TOOLCHAIN/bin/llvm-ar"
export RANLIB="$TOOLCHAIN/bin/llvm-ranlib"
export STRIP="$TOOLCHAIN/bin/llvm-strip"
export LD="$TOOLCHAIN/bin/ld"

# Output directories
BUILD_DIR="$PROJECT_DIR/_build"
PREFIX="$BUILD_DIR/install"
DEPS_OUT="$PROJECT_DIR/app/src/main/cpp/deps"

mkdir -p "$BUILD_DIR" "$PREFIX" "$DEPS_OUT/include" "$DEPS_OUT/lib/$ABI"

export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig"
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
export CFLAGS="-fPIC -I$PREFIX/include"
export LDFLAGS="-L$PREFIX/lib"

echo "=== Build configuration ==="
echo "  NDK:       $NDK"
echo "  API level: $API_LEVEL"
echo "  ABI:       $ABI"
echo "  Target:    $HOST_TRIPLE"
echo "  CC:        $CC"
echo "  Output:    $DEPS_OUT"
echo ""

# --------------------------------------------------------------------------
# 1. OpenSSL
# --------------------------------------------------------------------------
build_openssl() {
    echo "=== Building OpenSSL $OPENSSL_VERSION ==="
    cd "$BUILD_DIR"
    if [[ ! -d "openssl-$OPENSSL_VERSION" ]]; then
        curl -sL "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz" | tar xz
    fi
    cd "openssl-$OPENSSL_VERSION"

    # Clean previous build
    make clean 2>/dev/null || true

    ./Configure android-arm64 \
        --prefix="$PREFIX" \
        --openssldir="$PREFIX/ssl" \
        -D__ANDROID_API__=$API_LEVEL \
        shared no-tests no-docs

    make -j$(nproc)
    make install_sw

    echo "OpenSSL installed to $PREFIX"
}

# --------------------------------------------------------------------------
# 2. libplist
# --------------------------------------------------------------------------
build_libplist() {
    echo "=== Building libplist $LIBPLIST_VERSION ==="
    cd "$BUILD_DIR"
    if [[ ! -d "libplist-$LIBPLIST_VERSION" ]]; then
        git clone --depth 1 --branch "$LIBPLIST_VERSION" \
            https://github.com/libimobiledevice/libplist.git \
            "libplist-$LIBPLIST_VERSION"
    fi
    cd "libplist-$LIBPLIST_VERSION"

    if [[ ! -f configure ]]; then
        NOCONFIGURE=1 ./autogen.sh
    fi

    ./configure \
        --host="$HOST_TRIPLE" \
        --prefix="$PREFIX" \
        --enable-shared \
        --disable-static \
        --without-cython \
        CFLAGS="$CFLAGS" \
        LDFLAGS="$LDFLAGS"

    make -j$(nproc)
    make install

    echo "libplist installed"
}

# --------------------------------------------------------------------------
# 3. libimobiledevice-glue
# --------------------------------------------------------------------------
build_libimobiledevice_glue() {
    echo "=== Building libimobiledevice-glue $LIBIMOBILEDEVICE_GLUE_VERSION ==="
    cd "$BUILD_DIR"
    if [[ ! -d "libimobiledevice-glue-$LIBIMOBILEDEVICE_GLUE_VERSION" ]]; then
        git clone --depth 1 --branch "$LIBIMOBILEDEVICE_GLUE_VERSION" \
            https://github.com/libimobiledevice/libimobiledevice-glue.git \
            "libimobiledevice-glue-$LIBIMOBILEDEVICE_GLUE_VERSION"
    fi
    cd "libimobiledevice-glue-$LIBIMOBILEDEVICE_GLUE_VERSION"

    if [[ ! -f configure ]]; then
        NOCONFIGURE=1 ./autogen.sh
    fi

    ./configure \
        --host="$HOST_TRIPLE" \
        --prefix="$PREFIX" \
        --enable-shared \
        --disable-static \
        CFLAGS="$CFLAGS" \
        LDFLAGS="$LDFLAGS"

    make -j$(nproc)
    make install

    echo "libimobiledevice-glue installed"
}

# --------------------------------------------------------------------------
# 4. libusbmuxd
# --------------------------------------------------------------------------
build_libusbmuxd() {
    echo "=== Building libusbmuxd $LIBUSBMUXD_VERSION ==="
    cd "$BUILD_DIR"
    if [[ ! -d "libusbmuxd-$LIBUSBMUXD_VERSION" ]]; then
        git clone --depth 1 --branch "$LIBUSBMUXD_VERSION" \
            https://github.com/libimobiledevice/libusbmuxd.git \
            "libusbmuxd-$LIBUSBMUXD_VERSION"
    fi
    cd "libusbmuxd-$LIBUSBMUXD_VERSION"

    if [[ ! -f configure ]]; then
        NOCONFIGURE=1 ./autogen.sh
    fi

    ./configure \
        --host="$HOST_TRIPLE" \
        --prefix="$PREFIX" \
        --enable-shared \
        --disable-static \
        CFLAGS="$CFLAGS" \
        LDFLAGS="$LDFLAGS"

    make -j$(nproc)
    make install

    echo "libusbmuxd installed"
}

# --------------------------------------------------------------------------
# 5. libimobiledevice
# --------------------------------------------------------------------------
build_libimobiledevice() {
    echo "=== Building libimobiledevice $LIBIMOBILEDEVICE_VERSION ==="
    cd "$BUILD_DIR"
    if [[ ! -d "libimobiledevice-$LIBIMOBILEDEVICE_VERSION" ]]; then
        git clone --depth 1 --branch "$LIBIMOBILEDEVICE_VERSION" \
            https://github.com/libimobiledevice/libimobiledevice.git \
            "libimobiledevice-$LIBIMOBILEDEVICE_VERSION"
    fi
    cd "libimobiledevice-$LIBIMOBILEDEVICE_VERSION"

    if [[ ! -f configure ]]; then
        NOCONFIGURE=1 ./autogen.sh
    fi

    ./configure \
        --host="$HOST_TRIPLE" \
        --prefix="$PREFIX" \
        --enable-shared \
        --disable-static \
        --without-cython \
        --disable-openssl \
        openssl_CFLAGS="-I$PREFIX/include" \
        openssl_LIBS="-L$PREFIX/lib -lssl -lcrypto" \
        CFLAGS="$CFLAGS" \
        LDFLAGS="$LDFLAGS"

    make -j$(nproc)
    make install

    echo "libimobiledevice installed"
}

# --------------------------------------------------------------------------
# Build all
# --------------------------------------------------------------------------
echo "Starting cross-compilation for Android ARM64..."
echo ""

build_openssl
build_libplist
build_libimobiledevice_glue
build_libusbmuxd
build_libimobiledevice

# --------------------------------------------------------------------------
# Copy results to deps/ directory
# --------------------------------------------------------------------------
echo ""
echo "=== Copying to $DEPS_OUT ==="

# Headers
cp -r "$PREFIX/include/plist" "$DEPS_OUT/include/" 2>/dev/null || true
cp -r "$PREFIX/include/usbmuxd.h" "$DEPS_OUT/include/" 2>/dev/null || true
cp -r "$PREFIX/include/usbmuxd-proto.h" "$DEPS_OUT/include/" 2>/dev/null || true
cp -r "$PREFIX/include/libimobiledevice" "$DEPS_OUT/include/" 2>/dev/null || true
cp -r "$PREFIX/include/libimobiledevice-glue" "$DEPS_OUT/include/" 2>/dev/null || true
cp -r "$PREFIX/include/openssl" "$DEPS_OUT/include/" 2>/dev/null || true

# Shared libraries (strip debug symbols for smaller APK)
for lib in \
    libplist-2.0.so \
    libimobiledevice-glue-1.0.so \
    libusbmuxd-2.0.so \
    libimobiledevice-1.0.so \
    libssl.so libssl.so.3 \
    libcrypto.so libcrypto.so.3; do
    if [[ -f "$PREFIX/lib/$lib" ]]; then
        cp "$PREFIX/lib/$lib" "$DEPS_OUT/lib/$ABI/"
        $STRIP --strip-debug "$DEPS_OUT/lib/$ABI/$lib" 2>/dev/null || true
    fi
done

echo ""
echo "=== Cross-compilation complete ==="
echo ""
echo "Dependencies installed to: $DEPS_OUT"
echo "  Headers: $DEPS_OUT/include/"
echo "  Libs:    $DEPS_OUT/lib/$ABI/"
echo ""
echo "To build the Android app with libimobiledevice support:"
echo "  1. Open the android-idevice-info project in Android Studio"
echo "  2. The CMakeLists.txt will automatically detect and link the libraries"
echo "  3. Build and deploy to your device"
echo ""
echo "Files:"
ls -la "$DEPS_OUT/lib/$ABI/"
