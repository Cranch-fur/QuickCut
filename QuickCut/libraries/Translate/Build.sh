#!/bin/bash
# Builds the Translator.exe that comes with QuickCut, on Ubuntu 24.04 (WSL is fine): bash Build.sh
# It's the translator of Firefox (https://github.com/mozilla/translations, Mozilla Public License 2.0) with the small program in Translator.cpp around it.
# Windows.patch holds everything that was changed for a build with MinGW. The models in the folders beside it are the unchanged files of Mozilla.
set -e
here="$(cd "$(dirname "$0")" && pwd)"
work="${WORK:-$HOME/quickcut-translator}"
target=x86_64-w64-mingw32
version=69c16b73f5e907466799d79e14b8df2241479c41
mkdir -p "$work"
cd "$work"

sudo apt-get install -y git cmake ninja-build g++-mingw-w64-x86-64-posix

cat > windows.cmake <<END
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $target-gcc-posix)
set(CMAKE_CXX_COMPILER $target-g++-posix)
set(CMAKE_RC_COMPILER $target-windres)
set(CMAKE_FIND_ROOT_PATH $work/pcre2)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
END

[ -d pcre2-source ] || git clone --depth 1 --branch pcre2-10.44 --recurse-submodules https://github.com/PCRE2Project/pcre2 pcre2-source
cmake -S pcre2-source -B pcre2-build -G Ninja -DCMAKE_TOOLCHAIN_FILE="$work/windows.cmake" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$work/pcre2" -DBUILD_SHARED_LIBS=OFF -DPCRE2_SUPPORT_JIT=ON -DPCRE2_BUILD_PCRE2GREP=OFF -DPCRE2_BUILD_TESTS=OFF
ninja -C pcre2-build install

if [ ! -d translations ]; then
	git init translations
	git -C translations fetch --depth 1 https://github.com/mozilla/translations $version
	git -C translations checkout FETCH_HEAD
	git -C translations submodule update --init --depth 1 --recursive inference
	git -C translations apply "$here/Windows.patch"
	cp "$here/Translator.cpp" translations/inference/src/app/
fi

# MinGW puts AVX values at addresses that aren't aligned, so the instructions must not rely on it.
flags="-Wa,-muse-unaligned-vector-move -w -DPCRE2_STATIC"
cmake -S translations/inference -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE="$work/windows.cmake" -DCMAKE_BUILD_TYPE=Release -DUSE_WASM_COMPATIBLE_SOURCE=ON -DBUILD_ARCH=x86-64 -DGIT_SUBMODULE=OFF -DUSE_STATIC_LIBS=ON \
	-DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags" -DCMAKE_EXE_LINKER_FLAGS="-static -s" -DCMAKE_CXX_STANDARD_LIBRARIES="-lkernel32 -luser32 -lshell32 -lole32 -ladvapi32 -lshlwapi"
ninja -C build Translator
cp build/src/app/Translator.exe "$here/"
