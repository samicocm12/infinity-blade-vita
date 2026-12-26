cmake_minimum_required(VERSION 3.14)
set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "Toolchain file")
project(ib1_loader C CXX)
include("${VITASDK}/share/vita.cmake" REQUIRED)

# The so-loader base (v-atamanenko/soloader-boilerplate, MIT), fetched and patched by build.sh.
set(BASE "${CMAKE_SOURCE_DIR}/deps/soloader-boilerplate")

set(TITLEID "INFB00001")
set(DATA_PATH "ux0:data/ib1/")
add_definitions(-DDATA_PATH="${DATA_PATH}" -DSO_PATH="${DATA_PATH}libIB1.so"
                -DNDK_PORT -DUSE_SCELIBC_IO -DUSE_GLSL_SHADERS
                -D_GNU_SOURCE -D__POSIX_VISIBLE=999999)
# FINAL: the version to play. OFF gives the developer version: log file, measures and an automatic test player.
option(FINAL "version to play" ON)
set(LIVEAREA ${BASE}/extras/livearea)
if(FINAL)
  add_definitions(-DIB1_FINAL -DFALSOJNI_DEBUGLEVEL=4)
  set(LIVEAREA ${CMAKE_SOURCE_DIR}/assets/livearea)
  set(APPVER "01.03")
else()
  add_definitions(-DDEBUG_SOLOADER)
  set(APPVER "00.01")
  set(TEST_SOURCES source/lagtest.c source/glstat.c source/prof.c source/sprite.c)
endif()
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -mfloat-abi=softfp -std=gnu11 -O1 -g3 -Wno-deprecated")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wl,-q -mfloat-abi=softfp -std=gnu++20 -O1 -g3 -Wno-write-strings -Wno-psabi")

add_executable(ib1_loader
  source/main.c source/imports.c source/pthr.c source/logger.c source/java.c source/astc.c source/textures.c source/ahead.c source/gear.c source/bot.c source/controls.c source/keymenu.c ${TEST_SOURCES} source/alloc.c source/keycache.c source/files.c source/audio.c
  ${BASE}/source/patch.c
  ${BASE}/source/reimpl/bits/_ctype.c
  ${BASE}/source/reimpl/errno.c ${BASE}/source/reimpl/io.c ${BASE}/source/reimpl/log.c
  ${BASE}/source/reimpl/mem.c ${BASE}/source/reimpl/sys.c ${BASE}/source/reimpl/time64.c
  ${BASE}/source/utils/dialog.c ${BASE}/source/utils/glutil.c ${BASE}/source/utils/utils.c
  ${BASE}/lib/falso_jni/FalsoJNI.c ${BASE}/lib/falso_jni/FalsoJNI_ImplBridge.c
  ${BASE}/lib/falso_jni/FalsoJNI_Logger.c ${BASE}/lib/falso_jni/converter.c
  ${BASE}/lib/sha1/sha1.c ${BASE}/lib/so_util/so_util.c)

target_include_directories(ib1_loader SYSTEM PUBLIC ${BASE}/lib ${BASE}/lib/vitagl/source)
target_include_directories(ib1_loader PUBLIC ${CMAKE_SOURCE_DIR}/source ${BASE}/source)

add_subdirectory(${BASE}/lib/libc_bridge ${CMAKE_BINARY_DIR}/lib/libc_bridge)
add_dependencies(ib1_loader SceLibcBridge)
add_subdirectory(${BASE}/lib/falso_ndk ${CMAKE_BINARY_DIR}/lib/falso_ndk)
add_dependencies(ib1_loader FalsoNDK)

target_link_libraries(ib1_loader
  -Wl,--wrap=sceTouchPeek FalsoNDK
  -Wl,--whole-archive pthread -Wl,--no-whole-archive
  OpenSLES sndfile mp3lame mpg123 opus vorbis ogg vorbisenc vorbisfile FLAC
  stdc++ ${BASE}/lib/vitagl/libvitaGL.a vitashark SceShaccCgExt taihen_stub SceShaccCg_stub
  z m ScePgf_stub mathneon kubridge_stub
  ${CMAKE_BINARY_DIR}/lib/libc_bridge/stubs/libSceLibcBridge_stub.a
  SceHid_stub SceTouch_stub SceMotion_stub SceAppMgr_stub SceAppUtil_stub SceAudio_stub
  SceAudioIn_stub SceCommonDialog_stub SceDisplay_stub SceKernelDmacMgr_stub SceFios2_stub
  SceCtrl_stub SceGxm_stub ScePower_stub SceVshBridge_stub)

vita_create_self(eboot.bin ib1_loader UNSAFE NOASLR)
vita_create_vpk(ib1_loader.vpk ${TITLEID} eboot.bin
  VERSION ${APPVER} NAME "Infinity Blade"
  FILE ${BASE}/extras/cpuinfo cpuinfo
       ${BASE}/extras/meminfo meminfo
       ${BASE}/extras/urandom urandom
       ${LIVEAREA}/icon0.png sce_sys/icon0.png
       ${LIVEAREA}/startup.png sce_sys/livearea/contents/startup.png
       ${LIVEAREA}/bg0.png sce_sys/livearea/contents/bg0.png
       ${LIVEAREA}/template.xml sce_sys/livearea/contents/template.xml)

set_source_files_properties(source/ahead.c PROPERTIES COMPILE_DEFINITIONS "ASSETS=\"${CMAKE_SOURCE_DIR}/assets\"")
set_source_files_properties(source/keymenu.c PROPERTIES COMPILE_DEFINITIONS "ASSETS=\"${CMAKE_SOURCE_DIR}/assets\""
                            COMPILE_OPTIONS "-O3" OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/menufont.bin;${CMAKE_SOURCE_DIR}/assets/vita.bin")
# The diagnostic ASTC path is far too slow without optimisation.
set_source_files_properties(source/astc.c source/textures.c source/ahead.c source/gear.c source/audio.c source/alloc.c source/keycache.c source/files.c PROPERTIES COMPILE_OPTIONS "-O3")
