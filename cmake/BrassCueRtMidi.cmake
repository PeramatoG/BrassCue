# The classic Windows port is static and can share wxWidgets' dynamic CRT.
if(WIN32 AND VCPKG_TARGET_TRIPLET)
  set(brasscue_rtmidi_triplet "${VCPKG_TARGET_TRIPLET}")
  if(VCPKG_TARGET_TRIPLET STREQUAL "x64-windows")
    set(brasscue_rtmidi_triplet x64-windows-static-md)
  endif()
  find_package(RtMidi CONFIG QUIET
    PATHS "${VCPKG_INSTALLED_DIR}/${brasscue_rtmidi_triplet}/share/rtmidi"
    NO_DEFAULT_PATH)
elseif(NOT WIN32)
  find_package(RtMidi CONFIG QUIET)
endif()
if(TARGET RtMidi::rtmidi)
  return()
endif()

include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(rtmidi
  URL https://codeload.github.com/thestk/rtmidi/tar.gz/refs/tags/6.0.0
  URL_HASH SHA256=ef7bcda27fee6936b651c29ebe9544c74959d0b1583b716ce80a1c6fea7617f0
  SOURCE_SUBDIR brasscue-unused)
FetchContent_MakeAvailable(rtmidi)
add_library(brasscue-rtmidi STATIC "${rtmidi_SOURCE_DIR}/RtMidi.cpp")
target_compile_features(brasscue-rtmidi PRIVATE cxx_std_17)
target_include_directories(brasscue-rtmidi SYSTEM PUBLIC "${rtmidi_SOURCE_DIR}")
if(WIN32)
  target_compile_definitions(brasscue-rtmidi PRIVATE __WINDOWS_MM__)
  target_link_libraries(brasscue-rtmidi PRIVATE winmm)
elseif(APPLE)
  target_compile_definitions(brasscue-rtmidi PRIVATE __MACOSX_CORE__)
  target_link_libraries(brasscue-rtmidi PRIVATE "-framework CoreMIDI" "-framework CoreFoundation"
    "-framework CoreAudio")
else()
  find_package(ALSA REQUIRED)
  target_compile_definitions(brasscue-rtmidi PRIVATE __LINUX_ALSA__)
  target_link_libraries(brasscue-rtmidi PRIVATE ALSA::ALSA Threads::Threads)
endif()
add_library(RtMidi::rtmidi ALIAS brasscue-rtmidi)
