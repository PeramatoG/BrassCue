# Prefer the installed classic vcpkg or system package when available.
if(WIN32 AND VCPKG_TARGET_TRIPLET)
  set(brasscue_oscpack_triplet "${VCPKG_TARGET_TRIPLET}")
  if(VCPKG_TARGET_TRIPLET STREQUAL "x64-windows")
    # oscpack supports static linkage with the same dynamic CRT as wxWidgets.
    set(brasscue_oscpack_triplet x64-windows-static-md)
  endif()
  set(brasscue_oscpack_root "${VCPKG_INSTALLED_DIR}/${brasscue_oscpack_triplet}")
  find_path(BRASSCUE_OSCPACK_INCLUDE osc/OscReceivedElements.h
    PATHS "${brasscue_oscpack_root}/include" PATH_SUFFIXES oscpack NO_DEFAULT_PATH)
  find_library(BRASSCUE_OSCPACK_RELEASE oscpack
    PATHS "${brasscue_oscpack_root}/lib" NO_DEFAULT_PATH)
  find_library(BRASSCUE_OSCPACK_DEBUG oscpack
    PATHS "${brasscue_oscpack_root}/debug/lib" NO_DEFAULT_PATH)
elseif(NOT WIN32)
  find_path(BRASSCUE_OSCPACK_INCLUDE osc/OscReceivedElements.h PATH_SUFFIXES oscpack)
  find_library(BRASSCUE_OSCPACK_RELEASE oscpack)
endif()
if(BRASSCUE_OSCPACK_INCLUDE AND BRASSCUE_OSCPACK_RELEASE AND
   (NOT WIN32 OR BRASSCUE_OSCPACK_DEBUG))
  add_library(brasscue-oscpack UNKNOWN IMPORTED)
  set_target_properties(brasscue-oscpack PROPERTIES
    IMPORTED_LOCATION "${BRASSCUE_OSCPACK_RELEASE}"
    INTERFACE_INCLUDE_DIRECTORIES "${BRASSCUE_OSCPACK_INCLUDE}")
  if(WIN32)
    set_target_properties(brasscue-oscpack PROPERTIES
      IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
      IMPORTED_LOCATION_RELEASE "${BRASSCUE_OSCPACK_RELEASE}"
      IMPORTED_LOCATION_DEBUG "${BRASSCUE_OSCPACK_DEBUG}"
      INTERFACE_LINK_LIBRARIES "ws2_32;winmm")
  endif()
else()
  # Fetch the same release as vcpkg. Compile only the packet codec.
  include(FetchContent)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()
  FetchContent_Declare(oscpack
    URL https://codeload.github.com/RossBencina/oscpack/tar.gz/refs/tags/release_1_1_0
    URL_HASH SHA256=6e4a77f93e1b3329ad0a7e8af949e151be126ef05e4393d6cf2daf50592fe81f
    SOURCE_SUBDIR brasscue-unused)
  FetchContent_MakeAvailable(oscpack)
  add_library(brasscue-oscpack STATIC
    "${oscpack_SOURCE_DIR}/osc/OscOutboundPacketStream.cpp"
    "${oscpack_SOURCE_DIR}/osc/OscReceivedElements.cpp"
    "${oscpack_SOURCE_DIR}/osc/OscTypes.cpp")
  target_include_directories(brasscue-oscpack SYSTEM PUBLIC "${oscpack_SOURCE_DIR}")
  target_compile_features(brasscue-oscpack PRIVATE cxx_std_17)
endif()
