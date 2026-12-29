#!/bin/bash
# Builds the ffmpeg.exe and ffprobe.exe that come with QuickCut, on Ubuntu 24.04 (WSL is fine): bash Build.sh
# They hold what a video editor needs and nothing for the network, so they stay far below 100 MB. Together with the sources it fetches
# this script is the complete source code of both programs, as their license (GPL 3.0) asks for it.
set -e
here="$(cd "$(dirname "$0")" && pwd)"
work="${WORK:-$HOME/quickcut-ffmpeg}"
target=x86_64-w64-mingw32
prefix="$work/libraries"
threads="$(nproc)"
mkdir -p "$work" "$prefix/include" "$prefix/lib/pkgconfig"
cd "$work"

export PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig" PKG_CONFIG_PATH=
export CC=$target-gcc-posix CXX=$target-g++-posix AR=$target-gcc-ar-posix RANLIB=$target-gcc-ranlib-posix NM=$target-gcc-nm-posix STRIP=$target-strip RC=$target-windres

cat > cmake.txt <<END
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $CC)
set(CMAKE_CXX_COMPILER $CXX)
set(CMAKE_RC_COMPILER $RC)
set(CMAKE_FIND_ROOT_PATH $prefix)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
END
cat > meson.txt <<END
[binaries]
c = '$CC'
cpp = '$CXX'
ar = '$AR'
strip = '$STRIP'
windres = '$RC'
pkg-config = 'pkg-config'
[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
END
run_cmake() { cmake -G Ninja -DCMAKE_TOOLCHAIN_FILE="$work/cmake.txt" -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF "$@"; }

# The sources of the libraries come from Ubuntu, those of FFmpeg and of the graphics cards from their projects.
source_of() { [ -d "$1" ] || { apt-get source -qq --download-only "$1"; dpkg-source -x "$1"_*.dsc "$1" > /dev/null; }; }
clone() { [ -d "$1" ] || git clone -q --depth 1 -b "$3" "https://github.com/$2" "$1"; }
finished() { [ -f "$prefix/$1.done" ]; }
finish() { touch "$prefix/$1.done"; echo "== $1"; }


if ! finished zlib; then
	source_of zlib
	(cd zlib && CHOST=$target ./configure --static --prefix="$prefix" && make -j"$threads" libz.a && make install)
	finish zlib
fi
if ! finished bzip2; then
	source_of bzip2
	(cd bzip2 && make -j"$threads" CC=$CC AR=$AR RANLIB=$RANLIB libbz2.a && cp libbz2.a "$prefix/lib" && cp bzlib.h "$prefix/include")
	finish bzip2
fi
if ! finished xz; then
	source_of xz-utils
	(cd xz-utils && ./configure --host=$target --prefix="$prefix" --disable-shared --disable-xz --disable-xzdec --disable-lzmadec --disable-lzmainfo --disable-scripts --disable-doc --disable-nls && make -j"$threads" && make install)
	finish xz
fi
if ! finished x264; then
	source_of x264
	(cd x264 && ./configure --host=$target --cross-prefix=$target- --prefix="$prefix" --enable-static --disable-cli --disable-opencl && make -j"$threads" && make install)
	finish x264
fi
if ! finished x265; then
	source_of x265
	run_cmake -S x265/source -B x265/ten -DHIGH_BIT_DEPTH=ON -DEXPORT_C_API=OFF -DENABLE_SHARED=OFF -DENABLE_CLI=OFF
	ninja -C x265/ten
	cp x265/ten/libx265.a x265/libx265_main10.a
	run_cmake -S x265/source -B x265/eight -DEXTRA_LIB="$work/x265/libx265_main10.a" -DLINKED_10BIT=ON -DENABLE_SHARED=OFF -DENABLE_CLI=OFF
	ninja -C x265/eight install
	printf 'CREATE %s\nADDLIB %s\nADDLIB %s\nSAVE\nEND\n' "$prefix/lib/libx265.a" "$work/x265/eight/libx265.a" "$work/x265/libx265_main10.a" | $target-ar -M
	sed -i 's/-lgcc_s//g; s/-lgcc_eh//g; s/-lgcc//g' "$prefix/lib/pkgconfig/x265.pc" # The compiler adds the right one itself.
	finish x265
fi
if ! finished aom; then
	source_of aom
	run_cmake -S aom -B aom-build -DENABLE_TESTS=OFF -DENABLE_EXAMPLES=OFF -DENABLE_TOOLS=OFF -DENABLE_DOCS=OFF
	ninja -C aom-build install
	finish aom
fi
if ! finished vpx; then
	source_of libvpx
	(cd libvpx && CROSS=$target- ./configure --target=x86_64-win64-gcc --prefix="$prefix" --disable-examples --disable-tools --disable-docs --disable-unit-tests --enable-vp9-highbitdepth && make -j"$threads" && make install)
	finish vpx
fi
if ! finished dav1d; then
	source_of dav1d
	meson setup dav1d-build dav1d --cross-file meson.txt --prefix="$prefix" --libdir=lib --buildtype=release -Ddefault_library=static -Denable_tools=false -Denable_tests=false
	ninja -C dav1d-build install
	finish dav1d
fi
if ! finished opus; then
	source_of opus
	(cd opus && { [ -f configure ] || autoreconf -fi; } && ./configure --host=$target --prefix="$prefix" --disable-shared --disable-doc --disable-extra-programs CFLAGS="-O2 -D_FORTIFY_SOURCE=0" && make -j"$threads" && make install)
	finish opus
fi
if ! finished lame; then
	source_of lame
	(cd lame && ./configure --host=$target --prefix="$prefix" --disable-shared --disable-frontend --disable-decoder && make -j"$threads" && make install)
	finish lame
fi
if ! finished zimg; then
	source_of zimg
	(cd zimg && { [ -f configure ] || autoreconf -fi; } && ./configure --host=$target --prefix="$prefix" --disable-shared && make -j"$threads" && make install)
	finish zimg
fi
if ! finished cards; then
	clone nv-codec-headers FFmpeg/nv-codec-headers n12.2.72.0
	make -C nv-codec-headers PREFIX="$prefix" install
	clone libvpl intel/libvpl v2.17.0
	run_cmake -S libvpl -B libvpl-build -DBUILD_TOOLS=OFF -DBUILD_EXAMPLES=OFF -DINSTALL_EXAMPLES=OFF -DBUILD_TESTS=OFF
	ninja -C libvpl-build install
	sed -i 's/^Libs:.*/& -lstdc++ -lole32 -luuid/' "$prefix/lib/pkgconfig/vpl.pc" # It's C++, which its file doesn't say.
	[ -d AMF ] || { git clone -q --depth 1 --filter=blob:none --sparse -b v1.5.3 https://github.com/GPUOpen-LibrariesAndSDKs/AMF; git -C AMF sparse-checkout set amf/public/include; }
	mkdir -p "$prefix/include/AMF" && cp -r AMF/amf/public/include/* "$prefix/include/AMF"

	# Direct3D 12 has newer video headers than the compiler of Ubuntu brings along.
	[ -d mingw-w64 ] || { git clone -q --depth 1 --filter=blob:none --sparse -b v13.0.0 https://github.com/mingw-w64/mingw-w64; git -C mingw-w64 sparse-checkout set mingw-w64-headers/include; }
	cp mingw-w64/mingw-w64-headers/include/{d3d12,d3d12video,d3d12sdklayers,d3dcommon}.h "$prefix/include"
	finish cards
fi

clone ffmpeg FFmpeg/FFmpeg n9.1
mkdir -p ffmpeg-build && cd ffmpeg-build
../ffmpeg/configure --arch=x86_64 --target-os=mingw32 --cross-prefix=$target- --cc=$CC --cxx=$CXX --ar=$AR --ranlib=$RANLIB --nm=$NM --pkg-config=pkg-config --pkg-config-flags=--static \
	--extra-cflags="-I$prefix/include" --extra-ldflags="-L$prefix/lib -static" --extra-version=QuickCut \
	--enable-gpl --enable-version3 --disable-autodetect --disable-network --disable-doc --disable-ffplay --disable-debug \
	--enable-zlib --enable-bzlib --enable-lzma --enable-libx264 --enable-libx265 --enable-libaom --enable-libvpx --enable-libdav1d --enable-libopus --enable-libmp3lame --enable-libzimg \
	--enable-mediafoundation --enable-dxva2 --enable-d3d11va --enable-d3d12va --enable-ffnvcodec --enable-nvenc --enable-nvdec --enable-cuvid --enable-amf --enable-libvpl
make -j"$threads"
$STRIP ffmpeg.exe ffprobe.exe
cp ffmpeg.exe ffprobe.exe "$here"
ls -l "$here"/ff*.exe
