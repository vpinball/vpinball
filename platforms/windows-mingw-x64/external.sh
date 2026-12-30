#!/bin/bash

set -e

source ./platforms/config.sh

NUM_PROCS=$(nproc)

# MinGW only builds BGFX, which requires SSE4.2, so all externals target it: CMake and x264 take the flags from the
# environment, the builds below that set their own flags add them explicitly
export CFLAGS="${CFLAGS:+${CFLAGS} }-msse4.2"
export CXXFLAGS="${CXXFLAGS:+${CXXFLAGS} }-msse4.2"

echo "Building external libraries..."
echo "  SDL_SHA: ${SDL_SHA}"
echo "  SDL_IMAGE_SHA: ${SDL_IMAGE_SHA}"
echo "  SDL_TTF_SHA: ${SDL_TTF_SHA}"
echo "  FREEIMAGE_SHA: ${FREEIMAGE_SHA}"
echo "  BGFX_CMAKE_VERSION: ${BGFX_CMAKE_VERSION}"
echo "  BGFX_PATCH_SHA: ${BGFX_PATCH_SHA}"
echo "  PINMAME_SHA: ${PINMAME_SHA}"
echo "  PINMAME_MEMMAPS_SHA: ${PINMAME_MEMMAPS_SHA}"
echo "  PINMAME_GAMEDEFS_SHA: ${PINMAME_GAMEDEFS_SHA}"
echo "  OPENXR_SHA: ${OPENXR_SHA}"
echo "  LIBDMDUTIL_SHA: ${LIBDMDUTIL_SHA}"
echo "  LIBSERUM_SHA: ${LIBSERUM_SHA}"
echo "  LIBPUPDMD_SHA: ${LIBPUPDMD_SHA}"
echo "  LIBVNI_SHA: ${LIBVNI_SHA}"
echo "  LIBALTSOUND_SHA: ${LIBALTSOUND_SHA}"
echo "  LIBDOF_SHA: ${LIBDOF_SHA}"
echo "  FFMPEG_SHA: ${FFMPEG_SHA}"
echo "  X264_SHA: ${X264_SHA}"
echo "  LIBWINEVBS_SHA: ${LIBWINEVBS_SHA}"
echo "  LIBBACKTRACE_SHA: ${LIBBACKTRACE_SHA}"
echo "  LIBMYSOFA_SHA: ${LIBMYSOFA_SHA}"
echo "  LIBOGG_SHA: ${LIBOGG_SHA}"
echo "  LIBOPUS_SHA: ${LIBOPUS_SHA}"
echo "  OPUSFILE_SHA: ${OPUSFILE_SHA}"
echo "  LIBSPATIALAUDIO_SHA: ${LIBSPATIALAUDIO_SHA}"
echo "  ZLIB_SHA: ${ZLIB_SHA}"
echo ""

mkdir -p "external/windows-x64-mingw/${BUILD_TYPE}"
cd "external/windows-x64-mingw/${BUILD_TYPE}"

#
# build SDL3, SDL3_image, SDL3_ttf
#

SDL3_EXPECTED_SHA="${SDL_SHA}-${SDL_IMAGE_SHA}-${SDL_TTF_SHA}"
SDL3_FOUND_SHA="$([ -f SDL3/cache.txt ] && cat SDL3/cache.txt || echo "")"

if [ "${SDL3_EXPECTED_SHA}" != "${SDL3_FOUND_SHA}" ]; then
   echo "Building SDL3. Expected: ${SDL3_EXPECTED_SHA}, Found: ${SDL3_FOUND_SHA}"

   rm -rf SDL3
   mkdir SDL3
   cd SDL3

   curl -sL https://github.com/libsdl-org/SDL/archive/${SDL_SHA}.tar.gz -o SDL-${SDL_SHA}.tar.gz
   tar xzf SDL-${SDL_SHA}.tar.gz
   mv SDL-${SDL_SHA} SDL
   cd SDL
   sed -i.bak 's/OUTPUT_NAME "SDL3"/OUTPUT_NAME "SDL364"/g' CMakeLists.txt
   cmake \
      -DSDL_SHARED=ON \
      -DSDL_STATIC=OFF \
      -DSDL_TEST_LIBRARY=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   curl -sL https://github.com/libsdl-org/SDL_image/archive/${SDL_IMAGE_SHA}.tar.gz -o SDL_image-${SDL_IMAGE_SHA}.tar.gz
   tar xzf SDL_image-${SDL_IMAGE_SHA}.tar.gz --exclude='*/Xcode/*'
   mv SDL_image-${SDL_IMAGE_SHA} SDL_image
   cd SDL_image
   sed -i.bak 's/OUTPUT_NAME "SDL3_image"/OUTPUT_NAME "SDL3_image64"/g' CMakeLists.txt
   ./external/download.sh
   cmake \
      -DBUILD_SHARED_LIBS=ON \
      -DSDLIMAGE_SAMPLES=OFF \
      -DSDLIMAGE_DEPS_SHARED=ON \
      -DSDLIMAGE_VENDORED=ON \
      -DSDLIMAGE_AVIF=OFF \
      -DSDLIMAGE_WEBP=OFF \
      -DSDL3_DIR=../SDL/build \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   curl -sL https://github.com/libsdl-org/SDL_ttf/archive/${SDL_TTF_SHA}.tar.gz -o SDL_ttf-${SDL_TTF_SHA}.tar.gz
   tar xzf SDL_ttf-${SDL_TTF_SHA}.tar.gz --exclude='*/Xcode/*'
   mv SDL_ttf-${SDL_TTF_SHA} SDL_ttf
   cd SDL_ttf
   sed -i.bak 's/OUTPUT_NAME SDL3_ttf/OUTPUT_NAME SDL3_ttf64/g' CMakeLists.txt
   ./external/download.sh
   cmake \
      -DBUILD_SHARED_LIBS=ON \
      -DSDLTTF_SAMPLES=OFF \
      -DSDLTTF_VENDORED=ON \
      -DSDLTTF_HARFBUZZ=ON \
      -DSDL3_DIR=../SDL/build \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$SDL3_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build freeimage
#

FREEIMAGE_EXPECTED_SHA="${FREEIMAGE_SHA}"
FREEIMAGE_FOUND_SHA="$([ -f freeimage/cache.txt ] && cat freeimage/cache.txt || echo "")"

if [ "${FREEIMAGE_EXPECTED_SHA}" != "${FREEIMAGE_FOUND_SHA}" ]; then
   echo "Building FreeImage. Expected: ${FREEIMAGE_EXPECTED_SHA}, Found: ${FREEIMAGE_FOUND_SHA}"

   rm -rf freeimage
   mkdir freeimage
   cd freeimage

   curl -sL https://github.com/toxieainc/freeimage/archive/${FREEIMAGE_SHA}.tar.gz -o freeimage-${FREEIMAGE_SHA}.tar.gz
   tar xzf freeimage-${FREEIMAGE_SHA}.tar.gz
   mv freeimage-${FREEIMAGE_SHA} freeimage
   cd freeimage
   sed -i.bak 's/set_target_properties(freeimage_shared PROPERTIES/set_target_properties(freeimage_shared PROPERTIES\n      PREFIX ""/' CMakeLists.txt
   echo 'target_link_libraries(freeimage_shared ws2_32)' >> CMakeLists.txt
   cmake \
      -DPLATFORM=win \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      '-DCMAKE_C_FLAGS=-DWIN32_LEAN_AND_MEAN -D__MINGW64_TOOLCHAIN__ -msse4.2' \
      '-DCMAKE_CXX_FLAGS=-DWIN32_LEAN_AND_MEAN -msse4.2' \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$FREEIMAGE_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build bgfx
#

BGFX_EXPECTED_SHA="${BGFX_CMAKE_VERSION}-${BGFX_PATCH_SHA}"
BGFX_FOUND_SHA="$([ -f bgfx/cache.txt ] && cat bgfx/cache.txt || echo "")"

if [ "${BGFX_EXPECTED_SHA}" != "${BGFX_FOUND_SHA}" ]; then
   echo "Building BGFX. Expected: ${BGFX_EXPECTED_SHA}, Found: ${BGFX_FOUND_SHA}"

   rm -rf bgfx
   mkdir bgfx
   cd bgfx

   curl -sL https://github.com/bkaradzic/bgfx.cmake/releases/download/v${BGFX_CMAKE_VERSION}/bgfx.cmake.v${BGFX_CMAKE_VERSION}.tar.gz -o bgfx.cmake.v${BGFX_CMAKE_VERSION}.tar.gz
   tar xzf bgfx.cmake.v${BGFX_CMAKE_VERSION}.tar.gz
   curl -sL https://github.com/vpinball/bgfx/archive/${BGFX_PATCH_SHA}.tar.gz -o bgfx-${BGFX_PATCH_SHA}.tar.gz
   tar xzf bgfx-${BGFX_PATCH_SHA}.tar.gz
   cd bgfx.cmake
   rm -rf bgfx
   mv ../bgfx-${BGFX_PATCH_SHA} bgfx
   sed -i.bak 's/set_target_properties(bx PROPERTIES FOLDER "bgfx")/set_target_properties(bx PROPERTIES FOLDER "bgfx" OUTPUT_NAME "bx64")/g' cmake/bx/bx.cmake
   sed -i.bak 's/set_target_properties(bimg PROPERTIES FOLDER "bgfx")/set_target_properties(bimg PROPERTIES FOLDER "bgfx" OUTPUT_NAME "bimg64")/g' cmake/bimg/bimg.cmake
   sed -i.bak 's/set_target_properties(bimg_encode PROPERTIES FOLDER "bgfx")/set_target_properties(bimg_encode PROPERTIES FOLDER "bgfx" OUTPUT_NAME "bimg_encode64")/g' cmake/bimg/bimg_encode.cmake
   sed -i.bak 's/set_target_properties(bgfx PROPERTIES FOLDER "bgfx")/set_target_properties(bgfx PROPERTIES FOLDER "bgfx" OUTPUT_NAME "bgfx64")/g' cmake/bgfx/bgfx.cmake
   cmake -S. \
      -DBGFX_LIBRARY_TYPE=STATIC \
      -DBGFX_BUILD_TOOLS=OFF \
      -DBGFX_BUILD_EXAMPLES=OFF \
      -DBGFX_CONFIG_MULTITHREADED=ON \
      -DBGFX_CONFIG_MAX_FRAME_BUFFERS=256 \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}

   # Build shaderc as a host tool (always Release: it only runs at build time to
   # compile the embedded shaders, see src/shaders/bgfx/shaders.cmake). Static
   # link so the exe runs outside the MSYS2 environment. Host tool: no SSE4.2 flags.
   env -u CFLAGS -u CXXFLAGS cmake -S. \
      -DBGFX_BUILD_TOOLS=ON \
      -DBGFX_BUILD_TOOLS_SHADER=ON \
      -DBGFX_BUILD_TOOLS_BIN2C=OFF \
      -DBGFX_BUILD_TOOLS_GEOMETRY=OFF \
      -DBGFX_BUILD_TOOLS_TEXTURE=OFF \
      -DBGFX_BUILD_EXAMPLES=OFF \
      -DCMAKE_EXE_LINKER_FLAGS=-static \
      -DCMAKE_BUILD_TYPE=Release \
      -B build-tools
   cmake --build build-tools --target shaderc -- -j${NUM_PROCS}
   cd ..

   echo "$BGFX_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build pinmame
#

PINMAME_EXPECTED_SHA="${PINMAME_SHA}-002"
PINMAME_FOUND_SHA="$([ -f pinmame/cache.txt ] && cat pinmame/cache.txt || echo "")"

if [ "${PINMAME_EXPECTED_SHA}" != "${PINMAME_FOUND_SHA}" ]; then
   echo "Building libpinmame. Expected: ${PINMAME_EXPECTED_SHA}, Found: ${PINMAME_FOUND_SHA}"

   rm -rf pinmame
   mkdir pinmame
   cd pinmame

   curl -sL https://github.com/vpinball/pinmame/archive/${PINMAME_SHA}.tar.gz -o pinmame-${PINMAME_SHA}.tar.gz
   tar xzf pinmame-${PINMAME_SHA}.tar.gz
   mv pinmame-${PINMAME_SHA} pinmame
   cd pinmame
   cp cmake/libpinmame/CMakeLists.txt .
   sed -i.bak 's/set_target_properties(pinmame_shared PROPERTIES/set_target_properties(pinmame_shared PROPERTIES\n      PREFIX ""/' CMakeLists.txt
   cmake \
      -DPLATFORM=win \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$PINMAME_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# fetch pinmame machine data
#

PINMAME_DATA_EXPECTED_SHA="${PINMAME_MEMMAPS_SHA}-${PINMAME_GAMEDEFS_SHA}"
PINMAME_DATA_FOUND_SHA="$([ -f pinmame-data/cache.txt ] && cat pinmame-data/cache.txt || echo "")"

if [ "${PINMAME_DATA_EXPECTED_SHA}" != "${PINMAME_DATA_FOUND_SHA}" ]; then
   echo "Fetching PinMAME machine data. Expected: ${PINMAME_DATA_EXPECTED_SHA}, Found: ${PINMAME_DATA_FOUND_SHA}"

   rm -rf pinmame-data
   mkdir pinmame-data
   cd pinmame-data

   curl -sL https://github.com/tomlogic/pinball-memory-maps/archive/${PINMAME_MEMMAPS_SHA}.tar.gz -o pinball-memory-maps-${PINMAME_MEMMAPS_SHA}.tar.gz
   tar xzf pinball-memory-maps-${PINMAME_MEMMAPS_SHA}.tar.gz
   mv pinball-memory-maps-${PINMAME_MEMMAPS_SHA} memmaps

   curl -sL https://github.com/vpinball/pinmame-game-defs/archive/${PINMAME_GAMEDEFS_SHA}.tar.gz -o pinmame-game-defs-${PINMAME_GAMEDEFS_SHA}.tar.gz
   tar xzf pinmame-game-defs-${PINMAME_GAMEDEFS_SHA}.tar.gz
   mv pinmame-game-defs-${PINMAME_GAMEDEFS_SHA} gamedefs

   echo "$PINMAME_DATA_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build openxr
#

OPENXR_EXPECTED_SHA="${OPENXR_SHA}-002"
OPENXR_FOUND_SHA="$([ -f openxr/cache.txt ] && cat openxr/cache.txt || echo "")"

if [ "${OPENXR_EXPECTED_SHA}" != "${OPENXR_FOUND_SHA}" ]; then
   echo "Building OpenXR. Expected: ${OPENXR_EXPECTED_SHA}, Found: ${OPENXR_FOUND_SHA}"

   rm -rf openxr
   mkdir openxr
   cd openxr

   curl -sL https://github.com/KhronosGroup/OpenXR-SDK-Source/archive/${OPENXR_SHA}.tar.gz -o OpenXR-SDK-Source-${OPENXR_SHA}.tar.gz
   tar xzf OpenXR-SDK-Source-${OPENXR_SHA}.tar.gz
   mv OpenXR-SDK-Source-${OPENXR_SHA} openxr
   cd openxr
   sed -i.bak 's/set_target_properties(openxr_loader PROPERTIES FOLDER ${LOADER_FOLDER})/set_target_properties(openxr_loader PROPERTIES FOLDER ${LOADER_FOLDER} OUTPUT_NAME "openxr_loader64" PREFIX "")/g' src/loader/CMakeLists.txt
   sed -i.bak 's|\${CMAKE_CURRENT_BINARY_DIR}/$<CONFIGURATION>/openxr_loader|\${CMAKE_CURRENT_BINARY_DIR}/$<CONFIGURATION>/openxr_loader64|g' src/loader/CMakeLists.txt
   cmake \
      -DBUILD_WITH_SYSTEM_JSONCPP=OFF \
      -DBUILD_TESTS=OFF \
      -DBUILD_API_LAYERS=OFF \
      -DDYNAMIC_LOADER=ON \
      -DOPENXR_DEBUG_POSTFIX='' \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$OPENXR_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libdmdutil
#

LIBDMDUTIL_EXPECTED_SHA="${LIBDMDUTIL_SHA}"
LIBDMDUTIL_FOUND_SHA="$([ -f libdmdutil/cache.txt ] && cat libdmdutil/cache.txt || echo "")"

if [ "${LIBDMDUTIL_EXPECTED_SHA}" != "${LIBDMDUTIL_FOUND_SHA}" ]; then
   echo "Building libdmdutil. Expected: ${LIBDMDUTIL_EXPECTED_SHA}, Found: ${LIBDMDUTIL_FOUND_SHA}"

   rm -rf libdmdutil
   mkdir libdmdutil
   cd libdmdutil

   curl -sL https://github.com/vpinball/libdmdutil/archive/${LIBDMDUTIL_SHA}.tar.gz -o libdmdutil-${LIBDMDUTIL_SHA}.tar.gz
   tar xzf libdmdutil-${LIBDMDUTIL_SHA}.tar.gz
   mv libdmdutil-${LIBDMDUTIL_SHA} libdmdutil
   cd libdmdutil
   ENABLE_SERUM=OFF ENABLE_VNI=OFF ENABLE_PUP=OFF ./platforms/win-mingw/x64/external.sh
   cmake \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DENABLE_SERUM=OFF \
      -DENABLE_VNI=OFF \
      -DENABLE_PUP=OFF \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBDMDUTIL_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libserum
#

LIBSERUM_EXPECTED_SHA="${LIBSERUM_SHA}"
LIBSERUM_FOUND_SHA="$([ -f libserum/cache.txt ] && cat libserum/cache.txt || echo "")"

if [ "${LIBSERUM_EXPECTED_SHA}" != "${LIBSERUM_FOUND_SHA}" ]; then
   echo "Building libserum. Expected: ${LIBSERUM_EXPECTED_SHA}, Found: ${LIBSERUM_FOUND_SHA}"

   rm -rf libserum
   mkdir libserum
   cd libserum

   curl -sL https://github.com/PPUC/libserum/archive/${LIBSERUM_SHA}.tar.gz -o libserum-${LIBSERUM_SHA}.tar.gz
   tar xzf libserum-${LIBSERUM_SHA}.tar.gz
   mv libserum-${LIBSERUM_SHA} libserum
   cd libserum
   ./platforms/win-mingw/x64/external.sh
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBSERUM_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libpupdmd
#

LIBPUPDMD_EXPECTED_SHA="${LIBPUPDMD_SHA}"
LIBPUPDMD_FOUND_SHA="$([ -f libpupdmd/cache.txt ] && cat libpupdmd/cache.txt || echo "")"

if [ "${LIBPUPDMD_EXPECTED_SHA}" != "${LIBPUPDMD_FOUND_SHA}" ]; then
   echo "Building libpupdmd. Expected: ${LIBPUPDMD_EXPECTED_SHA}, Found: ${LIBPUPDMD_FOUND_SHA}"

   rm -rf libpupdmd
   mkdir libpupdmd
   cd libpupdmd

   curl -sL https://github.com/PPUC/libpupdmd/archive/${LIBPUPDMD_SHA}.tar.gz -o libpupdmd-${LIBPUPDMD_SHA}.tar.gz
   tar xzf libpupdmd-${LIBPUPDMD_SHA}.tar.gz
   mv libpupdmd-${LIBPUPDMD_SHA} libpupdmd
   cd libpupdmd
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBPUPDMD_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libvni
#

LIBVNI_EXPECTED_SHA="${LIBVNI_SHA}"
LIBVNI_FOUND_SHA="$([ -f libvni/cache.txt ] && cat libvni/cache.txt || echo "")"

if [ "${LIBVNI_EXPECTED_SHA}" != "${LIBVNI_FOUND_SHA}" ]; then
   echo "Building libvni. Expected: ${LIBVNI_EXPECTED_SHA}, Found: ${LIBVNI_FOUND_SHA}"

   rm -rf libvni
   mkdir libvni
   cd libvni

   curl -sL https://github.com/PPUC/libvni/archive/${LIBVNI_SHA}.tar.gz -o libvni-${LIBVNI_SHA}.tar.gz
   tar xzf libvni-${LIBVNI_SHA}.tar.gz
   mv libvni-${LIBVNI_SHA} libvni
   cd libvni
   ./platforms/win-mingw/x64/external.sh
   cmake \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBVNI_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libaltsound
#

LIBALTSOUND_EXPECTED_SHA="${LIBALTSOUND_SHA}"
LIBALTSOUND_FOUND_SHA="$([ -f libaltsound/cache.txt ] && cat libaltsound/cache.txt || echo "")"

if [ "${LIBALTSOUND_EXPECTED_SHA}" != "${LIBALTSOUND_FOUND_SHA}" ]; then
   echo "Building libaltsound. Expected: ${LIBALTSOUND_EXPECTED_SHA}, Found: ${LIBALTSOUND_FOUND_SHA}"

   rm -rf libaltsound
   mkdir libaltsound
   cd libaltsound

   curl -sL https://github.com/vpinball/libaltsound/archive/${LIBALTSOUND_SHA}.tar.gz -o libaltsound-${LIBALTSOUND_SHA}.tar.gz
   tar xzf libaltsound-${LIBALTSOUND_SHA}.tar.gz
   mv libaltsound-${LIBALTSOUND_SHA} libaltsound
   cd libaltsound
   cmake \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBALTSOUND_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libdof
#

LIBDOF_EXPECTED_SHA="${LIBDOF_SHA}"
LIBDOF_FOUND_SHA="$([ -f libdof/cache.txt ] && cat libdof/cache.txt || echo "")"

if [ "${LIBDOF_EXPECTED_SHA}" != "${LIBDOF_FOUND_SHA}" ]; then
   echo "Building libdof. Expected: ${LIBDOF_EXPECTED_SHA}, Found: ${LIBDOF_FOUND_SHA}"

   rm -rf libdof
   mkdir libdof
   cd libdof

   curl -sL https://github.com/vpinball/libdof/archive/${LIBDOF_SHA}.tar.gz -o libdof-${LIBDOF_SHA}.tar.gz
   tar xzf libdof-${LIBDOF_SHA}.tar.gz
   mv libdof-${LIBDOF_SHA} libdof
   cd libdof
   ./platforms/win-mingw/x64/external.sh
   cmake \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DBUILD_SHARED=ON \
      -DBUILD_STATIC=OFF \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBDOF_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libwinevbs
#

LIBWINEVBS_EXPECTED_SHA="${LIBWINEVBS_SHA}-002"
LIBWINEVBS_FOUND_SHA="$([ -f libwinevbs/cache.txt ] && cat libwinevbs/cache.txt || echo "")"

if [ "${LIBWINEVBS_EXPECTED_SHA}" != "${LIBWINEVBS_FOUND_SHA}" ]; then
   echo "Building libwinevbs. Expected: ${LIBWINEVBS_EXPECTED_SHA}, Found: ${LIBWINEVBS_FOUND_SHA}"

   rm -rf libwinevbs
   mkdir libwinevbs
   cd libwinevbs

   curl -sL https://github.com/vpinball/libwinevbs/archive/${LIBWINEVBS_SHA}.tar.gz -o libwinevbs-${LIBWINEVBS_SHA}.tar.gz
   tar xzf libwinevbs-${LIBWINEVBS_SHA}.tar.gz
   mv libwinevbs-${LIBWINEVBS_SHA} libwinevbs
   cd libwinevbs
   cmake \
      -DBUILD_SHARED=ON \
      -DPLATFORM=win-mingw \
      -DARCH=x64 \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBWINEVBS_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build x264
#

# x264 is statically linked into the FFmpeg binaries to provide in-process H.264 encoding
X264_EXPECTED_SHA="${X264_SHA}_002"
X264_FOUND_SHA="$([ -f x264/cache.txt ] && cat x264/cache.txt || echo "")"

if [ "${X264_EXPECTED_SHA}" != "${X264_FOUND_SHA}" ]; then
   echo "Building x264. Expected: ${X264_EXPECTED_SHA}, Found: ${X264_FOUND_SHA}"

   rm -rf x264
   mkdir x264
   cd x264

   curl -sL https://code.videolan.org/videolan/x264/-/archive/${X264_SHA}/x264-${X264_SHA}.tar.gz -o x264-${X264_SHA}.tar.gz
   tar xzf x264-${X264_SHA}.tar.gz
   mv x264-${X264_SHA} x264
   cd x264
   ./configure \
      --prefix="$(pwd)/../install" \
      --enable-static \
      --enable-pic \
      --disable-cli \
      --disable-opencl
   make -j${NUM_PROCS}
   make install
   cd ..

   echo "$X264_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build ffmpeg
#

# Local media decoding and H.264/F4V capture encoding only: no network (protocols, TLS). Library autodetection is off, so
# what happens to be installed on the build machine is never linked in (libcurl was, with FFmpeg 9.1)
# Windows: native threads, and the MinGW runtime (libgcc, winpthread) and zlib linked statically, so the DLLs only
# depend on system DLLs
FFMPEG_EXPECTED_SHA="${FFMPEG_SHA}_${X264_SHA}_005"
FFMPEG_FOUND_SHA="$([ -f ffmpeg/cache.txt ] && cat ffmpeg/cache.txt || echo "")"

if [ "${FFMPEG_EXPECTED_SHA}" != "${FFMPEG_FOUND_SHA}" ]; then
   echo "Building ffmpeg. Expected: ${FFMPEG_EXPECTED_SHA}, Found: ${FFMPEG_FOUND_SHA}"

   rm -rf ffmpeg
   mkdir ffmpeg
   cd ffmpeg

   curl -sL https://github.com/FFmpeg/FFmpeg/archive/${FFMPEG_SHA}.tar.gz -o FFmpeg-${FFMPEG_SHA}.tar.gz
   tar xzf FFmpeg-${FFMPEG_SHA}.tar.gz
   mv FFmpeg-${FFMPEG_SHA} ffmpeg
   cd ffmpeg
   PKG_CONFIG_PATH="$(pwd)/../../x264/install/lib/pkgconfig" ./configure \
      --enable-shared \
      --disable-static \
      --disable-programs \
      --disable-autodetect \
      --enable-zlib \
      --enable-gpl \
      --enable-version3 \
      --enable-libx264 \
      --enable-w32threads \
      --disable-network \
      --disable-encoders \
      --enable-encoder=libx264 \
      --disable-muxers \
      --enable-muxer=f4v \
      --disable-doc \
      --disable-debug \
      --disable-avdevice \
      --disable-avfilter \
      --extra-cflags="-msse4.2" \
      --extra-ldflags="-static" \
      --arch="x86_64" \
      --build-suffix=64
   make -j${NUM_PROCS}
   cd ..

   echo "$FFMPEG_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libbacktrace
#

LIBBACKTRACE_EXPECTED_SHA="${LIBBACKTRACE_SHA}"
LIBBACKTRACE_FOUND_SHA="$([ -f libbacktrace/cache.txt ] && cat libbacktrace/cache.txt || echo "")"

if [ "${LIBBACKTRACE_EXPECTED_SHA}" != "${LIBBACKTRACE_FOUND_SHA}" ]; then
   echo "Building libbacktrace. Expected: ${LIBBACKTRACE_EXPECTED_SHA}, Found: ${LIBBACKTRACE_FOUND_SHA}"

   rm -rf libbacktrace
   mkdir libbacktrace
   cd libbacktrace

   curl -sL https://github.com/ianlancetaylor/libbacktrace/archive/${LIBBACKTRACE_SHA}.tar.gz -o libbacktrace-${LIBBACKTRACE_SHA}.tar.gz
   tar xzf libbacktrace-${LIBBACKTRACE_SHA}.tar.gz
   mv libbacktrace-${LIBBACKTRACE_SHA} libbacktrace
   cd libbacktrace
   ./configure \
      --enable-static \
      --disable-shared \
      CFLAGS="-g1 -O2 -msse4.2"
   make -j${NUM_PROCS}
   cd ..

   echo "$LIBBACKTRACE_EXPECTED_SHA" > cache.txt

   cd ..
fi


#
# build zlib
#

ZLIB_EXPECTED_SHA="${ZLIB_SHA}_001"
ZLIB_FOUND_SHA="$([ -f zlib/cache.txt ] && cat zlib/cache.txt || echo "")"

if [ "${ZLIB_EXPECTED_SHA}" != "${ZLIB_FOUND_SHA}" ]; then
   echo "Building zlib. Expected: ${ZLIB_EXPECTED_SHA}, Found: ${ZLIB_FOUND_SHA}"

   rm -rf zlib
   mkdir zlib
   cd zlib

   curl -sL https://github.com/madler/zlib/archive/${ZLIB_SHA}.tar.gz -o zlib-${ZLIB_SHA}.tar.gz
   tar xzf zlib-${ZLIB_SHA}.tar.gz
   mv zlib-${ZLIB_SHA} zlib
   cd zlib
   sed -i.bak '/set(CMAKE_DEBUG_POSTFIX "d")/d' CMakeLists.txt
   cmake \
      -DBUILD_SHARED_LIBS=OFF \
      -DZLIB_BUILD_SHARED=OFF \
      -DZLIB_BUILD_TESTING=OFF \
      -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cp build/zconf.h .
   cd ..

   echo "$ZLIB_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libogg, libopus, opusfile (Opus sounds)
#

OPUS_EXPECTED_SHA="${LIBOGG_SHA}-${LIBOPUS_SHA}-${OPUSFILE_SHA}_001"
OPUS_FOUND_SHA="$([ -f opus/cache.txt ] && cat opus/cache.txt || echo "")"

if [ "${OPUS_EXPECTED_SHA}" != "${OPUS_FOUND_SHA}" ]; then
   echo "Building opus. Expected: ${OPUS_EXPECTED_SHA}, Found: ${OPUS_FOUND_SHA}"

   rm -rf opus
   mkdir opus
   cd opus

   curl -sL https://github.com/xiph/ogg/archive/${LIBOGG_SHA}.tar.gz -o ogg-${LIBOGG_SHA}.tar.gz
   tar xzf ogg-${LIBOGG_SHA}.tar.gz
   mv ogg-${LIBOGG_SHA} ogg
   cd ogg
   cmake \
      -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DBUILD_SHARED_LIBS=OFF \
      -DINSTALL_DOCS=OFF \
      -DBUILD_TESTING=OFF \
      -DCMAKE_INSTALL_PREFIX="$PWD/../install" \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cmake --install build
   cd ..

   curl -sL https://github.com/xiph/opus/archive/${LIBOPUS_SHA}.tar.gz -o opus-${LIBOPUS_SHA}.tar.gz
   tar xzf opus-${LIBOPUS_SHA}.tar.gz
   mv opus-${LIBOPUS_SHA} opus
   cd opus
   cmake \
      -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DBUILD_SHARED_LIBS=OFF \
      -DOPUS_BUILD_PROGRAMS=OFF \
      -DOPUS_BUILD_TESTING=OFF \
      -DCMAKE_INSTALL_PREFIX="$PWD/../install" \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cmake --install build
   cd ..

   curl -sL https://github.com/xiph/opusfile/archive/${OPUSFILE_SHA}.tar.gz -o opusfile-${OPUSFILE_SHA}.tar.gz
   tar xzf opusfile-${OPUSFILE_SHA}.tar.gz
   mv opusfile-${OPUSFILE_SHA} opusfile
   cd opusfile
   cmake \
      -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DBUILD_SHARED_LIBS=OFF \
      -DOP_DISABLE_HTTP=ON \
      -DOP_DISABLE_DOCS=ON \
      -DOP_DISABLE_EXAMPLES=ON \
      -DCMAKE_PREFIX_PATH="$PWD/../install" \
      -DCMAKE_INSTALL_PREFIX="$PWD/../install" \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cmake --install build
   cd ..

   echo "$OPUS_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libmysofa
#

LIBMYSOFA_EXPECTED_SHA="${LIBMYSOFA_SHA}-${ZLIB_SHA}_001"
LIBMYSOFA_FOUND_SHA="$([ -f libmysofa/cache.txt ] && cat libmysofa/cache.txt || echo "")"

if [ "${LIBMYSOFA_EXPECTED_SHA}" != "${LIBMYSOFA_FOUND_SHA}" ]; then
   echo "Building libmysofa. Expected: ${LIBMYSOFA_EXPECTED_SHA}, Found: ${LIBMYSOFA_FOUND_SHA}"

   rm -rf libmysofa
   mkdir libmysofa
   cd libmysofa

   curl -sL https://github.com/hoene/libmysofa/archive/${LIBMYSOFA_SHA}.tar.gz -o libmysofa-${LIBMYSOFA_SHA}.tar.gz
   tar xzf libmysofa-${LIBMYSOFA_SHA}.tar.gz
   mv libmysofa-${LIBMYSOFA_SHA} libmysofa
   cd libmysofa
   cmake \
      -DBUILD_SHARED_LIBS=OFF \
      -DBUILD_STATIC_LIBS=ON \
      -DBUILD_TESTS=OFF \
      -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DZLIB_INCLUDE_DIR="$PWD/../../zlib/zlib" \
      -DZLIB_LIBRARY="$PWD/../../zlib/zlib/build/libzs.a" \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cp build/src/mysofa_export.h src/hrtf
   cd ..

   echo "$LIBMYSOFA_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# build libspatialaudio
#

LIBSPATIALAUDIO_EXPECTED_SHA="${LIBSPATIALAUDIO_SHA}-${LIBMYSOFA_SHA}_001"
LIBSPATIALAUDIO_FOUND_SHA="$([ -f libspatialaudio/cache.txt ] && cat libspatialaudio/cache.txt || echo "")"

if [ "${LIBSPATIALAUDIO_EXPECTED_SHA}" != "${LIBSPATIALAUDIO_FOUND_SHA}" ]; then
   echo "Building libspatialaudio. Expected: ${LIBSPATIALAUDIO_EXPECTED_SHA}, Found: ${LIBSPATIALAUDIO_FOUND_SHA}"

   rm -rf libspatialaudio
   mkdir libspatialaudio
   cd libspatialaudio

   curl -sL https://github.com/videolan/libspatialaudio/archive/${LIBSPATIALAUDIO_SHA}.tar.gz -o libspatialaudio-${LIBSPATIALAUDIO_SHA}.tar.gz
   tar xzf libspatialaudio-${LIBSPATIALAUDIO_SHA}.tar.gz
   mv libspatialaudio-${LIBSPATIALAUDIO_SHA} libspatialaudio
   cd libspatialaudio
   cmake \
      -DBUILD_SHARED_LIBS=OFF \
      -DBUILD_TESTING=OFF \
      -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
      -DCMAKE_BUILD_TYPE=${BUILD_TYPE} \
      -DMYSOFA_INCLUDE_DIRS="$PWD/../../libmysofa/libmysofa/src/hrtf" \
      -DMYSOFA_LIBRARIES="$PWD/../../libmysofa/libmysofa/build/src/libmysofa.a" \
      -B build
   cmake --build build -- -j${NUM_PROCS}
   cd ..

   echo "$LIBSPATIALAUDIO_EXPECTED_SHA" > cache.txt

   cd ..
fi

#
# copy libraries
#

cp SDL3/SDL/build/SDL364.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp SDL3/SDL/build/libSDL364.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp -r SDL3/SDL/include/SDL3 ../../../third-party/include/

cp SDL3/SDL_image/build/SDL3_image64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp SDL3/SDL_image/build/libSDL3_image64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp -r SDL3/SDL_image/include/SDL3_image ../../../third-party/include/

cp SDL3/SDL_ttf/build/SDL3_ttf64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp SDL3/SDL_ttf/build/libSDL3_ttf64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp -r SDL3/SDL_ttf/include/SDL3_ttf ../../../third-party/include/

cp freeimage/freeimage/build/freeimage64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp freeimage/freeimage/build/libfreeimage64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp freeimage/freeimage/Source/FreeImage.h ../../../third-party/include

cp -r bgfx/bgfx.cmake/bgfx/include/bgfx ../../../third-party/include/
cp -r bgfx/bgfx.cmake/bimg/include/bimg ../../../third-party/include/
cp -r bgfx/bgfx.cmake/bx/include/bx ../../../third-party/include/
cp bgfx/bgfx.cmake/build/cmake/bgfx/libbgfx64.a ../../../third-party/build-libs/windows-mingw-x64
cp bgfx/bgfx.cmake/build/cmake/bimg/libbimg64.a ../../../third-party/build-libs/windows-mingw-x64
cp bgfx/bgfx.cmake/build/cmake/bimg/libbimg_encode64.a ../../../third-party/build-libs/windows-mingw-x64
cp bgfx/bgfx.cmake/build/cmake/bx/libbx64.a ../../../third-party/build-libs/windows-mingw-x64

# shaderc host tool (compiles the embedded BGFX shaders at build time). The DXC
# dlls are loaded by shaderc at runtime for the s_6_0 (D3D12/DXIL) target.
mkdir -p ../../../third-party/tools/windows-mingw-x64
cp bgfx/bgfx.cmake/build-tools/cmake/bgfx/shaderc.exe ../../../third-party/tools/windows-mingw-x64/
cp bgfx/bgfx.cmake/bgfx/tools/bin/windows/dxcompiler.dll ../../../third-party/tools/windows-mingw-x64/
cp bgfx/bgfx.cmake/bgfx/tools/bin/windows/dxil.dll ../../../third-party/tools/windows-mingw-x64/
cp bgfx/bgfx.cmake/bgfx/tools/bin/windows/d3dcompiler_47.dll ../../../third-party/tools/windows-mingw-x64/

cp pinmame/pinmame/build/pinmame64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp pinmame/pinmame/release/whatsnew.txt ../../../third-party/runtime-libs/windows-mingw-x64/pinmame-whatsnew.txt
cp pinmame/pinmame/build/libpinmame64.dll.a ../../../third-party/build-libs/windows-mingw-x64
mkdir -p ../../../third-party/include/pinmame
cp pinmame/pinmame/src/libpinmame/libpinmame.h ../../../third-party/include/pinmame
cp pinmame/pinmame/src/libpinmame/PinMAMEPlugin.h ../../../third-party/include/pinmame

mkdir -p ../../../third-party/memmaps
cp -r pinmame-data/memmaps/index.json pinmame-data/memmaps/maps pinmame-data/memmaps/platforms ../../../third-party/memmaps/
mkdir -p ../../../third-party/gamedefs
cp -r pinmame-data/gamedefs/catalog pinmame-data/gamedefs/machines pinmame-data/gamedefs/controllers ../../../third-party/gamedefs/

cp openxr/openxr/build/src/loader/openxr_loader64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp openxr/openxr/build/src/loader/libopenxr_loader64.dll.a ../../../third-party/build-libs/windows-mingw-x64
mkdir -p ../../../third-party/include/openxr
cp openxr/openxr/build/include/openxr/*.h ../../../third-party/include/openxr

cp libdmdutil/libdmdutil/build/dmdutil64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libdmdutil/libdmdutil/build/dmdutil64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp -r libdmdutil/libdmdutil/include/DMDUtil ../../../third-party/include/
cp libdmdutil/libdmdutil/third-party/runtime-libs/win-mingw/x64/zedmd64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libdmdutil/libdmdutil/third-party/build-libs/win-mingw/x64/zedmd64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp libdmdutil/libdmdutil/third-party/include/ZeDMD.h ../../../third-party/include
cp libserum/libserum/build/serum64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libserum/libserum/build/serum64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp libserum/libserum/src/serum.h ../../../third-party/include
cp libserum/libserum/src/serum-decode.h ../../../third-party/include
cp libdmdutil/libdmdutil/third-party/runtime-libs/win-mingw/x64/libserialport64-0.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libpupdmd/libpupdmd/build/pupdmd64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libpupdmd/libpupdmd/build/pupdmd64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp libpupdmd/libpupdmd/src/pupdmd.h ../../../third-party/include
cp libdmdutil/libdmdutil/third-party/runtime-libs/win-mingw/x64/libsockpp64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libdmdutil/libdmdutil/third-party/runtime-libs/win-mingw/x64/libcargs64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libvni/libvni/build/vni64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libvni/libvni/build/vni64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp libvni/libvni/src/vni.h ../../../third-party/include
cp libdmdutil/libdmdutil/third-party/runtime-libs/win-mingw/x64/libusb64-1.0.dll ../../../third-party/runtime-libs/windows-mingw-x64

cp libaltsound/libaltsound/build/altsound64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libaltsound/libaltsound/build/altsound64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp libaltsound/libaltsound/src/altsound.h ../../../third-party/include

cp libdof/libdof/build/dof64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libdof/libdof/build/dof64.dll.a ../../../third-party/build-libs/windows-mingw-x64
cp -r libdof/libdof/include/DOF ../../../third-party/include/
cp libdof/libdof/third-party/runtime-libs/win-mingw/x64/libusb64-1.0.dll ../../../third-party/runtime-libs/windows-mingw-x64
# hidapi is only used by libdof (DOF plugin)
cp libdof/libdof/third-party/runtime-libs/win-mingw/x64/hidapi64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libdof/libdof/third-party/runtime-libs/win-mingw/x64/libftdi164.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libdof/libdof/third-party/runtime-libs/win-mingw/x64/libserialport64-0.dll ../../../third-party/runtime-libs/windows-mingw-x64

cp libwinevbs/libwinevbs/build/winevbs64.dll ../../../third-party/runtime-libs/windows-mingw-x64
cp libwinevbs/libwinevbs/build/libwinevbs64.dll.a ../../../third-party/build-libs/windows-mingw-x64
mkdir -p ../../../third-party/include/libwinevbs/wine/include
mkdir -p ../../../third-party/include/libwinevbs/atl/include
cp libwinevbs/libwinevbs/include/libwinevbs.h ../../../third-party/include/libwinevbs/
cp -r libwinevbs/libwinevbs/wine/include/* ../../../third-party/include/libwinevbs/wine/include/
cp -r libwinevbs/libwinevbs/atl/include/* ../../../third-party/include/libwinevbs/atl/include/

for LIB in avcodec avformat avutil swresample swscale; do
   DIR="lib${LIB}"
   cp ffmpeg/ffmpeg/${DIR}/${LIB}64.lib ../../../third-party/build-libs/windows-mingw-x64
   cp ffmpeg/ffmpeg/${DIR}/lib${LIB}64.dll.a ../../../third-party/build-libs/windows-mingw-x64
   cp ffmpeg/ffmpeg/${DIR}/${LIB}64-*.dll ../../../third-party/runtime-libs/windows-mingw-x64
   mkdir -p ../../../third-party/include/${DIR}
   cp ffmpeg/ffmpeg/${DIR}/*.h ../../../third-party/include/${DIR}
done

UCRT64_BIN="${MINGW_PREFIX}/bin"
cp "${UCRT64_BIN}/libz-1.dll" ../../../third-party/runtime-libs/windows-mingw-x64
cp "${UCRT64_BIN}/libiconv-2.dll" ../../../third-party/runtime-libs/windows-mingw-x64
cp "${UCRT64_BIN}/libwinpthread-1.dll" ../../../third-party/runtime-libs/windows-mingw-x64
cp "${UCRT64_BIN}/liblzma-5.dll" ../../../third-party/runtime-libs/windows-mingw-x64
cp "${UCRT64_BIN}/libbz2-1.dll" ../../../third-party/runtime-libs/windows-mingw-x64
cp "${UCRT64_BIN}/libgcc_s_seh-1.dll" ../../../third-party/runtime-libs/windows-mingw-x64
cp "${UCRT64_BIN}/libstdc++-6.dll" ../../../third-party/runtime-libs/windows-mingw-x64


cp libbacktrace/libbacktrace/.libs/libbacktrace.a ../../../third-party/build-libs/windows-mingw-x64
cp libbacktrace/libbacktrace/backtrace.h ../../../third-party/include
cp libbacktrace/libbacktrace/backtrace-supported.h ../../../third-party/include

cp zlib/zlib/build/libzs.a ../../../third-party/build-libs/windows-mingw-x64/libz.a

cp libmysofa/libmysofa/build/src/libmysofa.a ../../../third-party/build-libs/windows-mingw-x64
cp libmysofa/libmysofa/src/hrtf/mysofa.h ../../../third-party/include
cp libmysofa/libmysofa/src/hrtf/mysofa_export.h ../../../third-party/include
cp opus/install/lib/libogg.a ../../../third-party/build-libs/windows-mingw-x64
cp opus/install/lib/libopus.a ../../../third-party/build-libs/windows-mingw-x64
cp opus/install/lib/libopusfile.a ../../../third-party/build-libs/windows-mingw-x64
mkdir -p ../../../third-party/include/ogg
cp opus/install/include/ogg/*.h ../../../third-party/include/ogg
cp opus/install/include/opus/*.h ../../../third-party/include

cp libspatialaudio/libspatialaudio/build/libspatialaudio.a ../../../third-party/build-libs/windows-mingw-x64
mkdir -p ../../../third-party/include/spatialaudio
cp -r libspatialaudio/libspatialaudio/include/*.h libspatialaudio/libspatialaudio/include/{adm,dsp,hrtf,kiss_fft} ../../../third-party/include/spatialaudio
cp libspatialaudio/libspatialaudio/build/include/SpatialaudioConfig.h ../../../third-party/include/spatialaudio
