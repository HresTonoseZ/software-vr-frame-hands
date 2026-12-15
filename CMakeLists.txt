cmake_minimum_required(VERSION 3.22)
project(framehands VERSION 0.3.2 LANGUAGES C CXX)

# FrameHands: the window and API (src/, panel/), and the hand tracking engine
# taken from UmeFrame (engine/): camtap, the tracker and the SteamVR driver.

option(FRAMEHANDS_BUILD_PANEL "Build the window" ON)
option(FRAMEHANDS_BUILD_TESTS "Build unit tests" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Source commit and GitHub repository of this build (set by CI), used by the
# About page and `framehands update`.
set(FRAMEHANDS_COMMIT "$ENV{GITHUB_SHA}" CACHE STRING "source commit of this build")
set(FRAMEHANDS_REPO "$ENV{GITHUB_REPOSITORY}" CACHE STRING "owner/name of the GitHub repository")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  set(FRAMEHANDS_PLATFORM linuxarm64)
else()
  set(FRAMEHANDS_PLATFORM linux64)
endif()
set(DEPS "${CMAKE_BINARY_DIR}/_deps")

# ------------------------------------------------------------ downloads --
# Every download is checked against its sha256.
function(fetch_checked url out sha)
  if(NOT EXISTS "${out}")
    file(DOWNLOAD "${url}" "${out}" EXPECTED_HASH SHA256=${sha} TLS_VERIFY ON STATUS st)
    list(GET st 0 code)
    if(NOT code EQUAL 0)
      file(REMOVE "${out}")
      message(FATAL_ERROR "Could not download ${url}: ${st}")
    endif()
  endif()
endfunction()

FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(json)

# OpenVR headers only: openvr.h (the window's haptics, loaded at runtime) and
# openvr_driver.h 2.15 (pose components: the laser on /pose/tip).
fetch_checked(https://raw.githubusercontent.com/ValveSoftware/openvr/v2.5.1/headers/openvr.h
  "${DEPS}/openvr/headers/openvr.h" 94e5545370159c85f87cd6e15dd3739f7c919fc7a6e869f5e4ed463533a07ed0)
fetch_checked(https://raw.githubusercontent.com/ValveSoftware/openvr/v2.15.6/headers/openvr_driver.h
  "${DEPS}/openvr_driver/openvr_driver.h" 1036efe998d63e82d1d3db2b32a2f58df4a8eeaf5280f50aaf28220ff60a40ab)
# Vulkan's headers for framehands-handview (Vulkan itself is loaded at run time).
foreach(h vulkan_core.h:b2e7e3be29a4ccb12ff169c8ebb4850ee9295cc1904f74d795cab5dd64ba1060
          vk_platform.h:dfca6a95c7b511fdcf731d09c30fc145ef1801bef53799f4bcfdbe00a936cd48)
  string(REPLACE ":" ";" hp "${h}")
  list(GET hp 0 hname)
  list(GET hp 1 hsha)
  fetch_checked(https://raw.githubusercontent.com/KhronosGroup/Vulkan-Headers/v1.2.198/include/vulkan/${hname}
    "${DEPS}/vulkan_headers/vulkan/${hname}" ${hsha})
endforeach()

# ------------------------------------------------------ Windows: PC part --
# On Windows only the SteamVR driver and framehands-handview (the hand you see) are built, for a PC the Frame streams
# to: the Frame's tracker sends it the hands (Steam Link refuses our hand devices). build/driver/framehands is the complete driver folder;
# packaging/package_pc.ps1 zips it. Everything below this block is the headset's.
if(WIN32)
  set(E "${CMAKE_SOURCE_DIR}/engine")
  set(DRIVER_OUT "${CMAKE_BINARY_DIR}/driver/framehands")
  add_library(fht_core STATIC
    ${E}/src/common/config.cpp
    ${E}/src/common/frame_calibration.cpp
    ${E}/src/common/json.cpp
    ${E}/src/common/synthetic_hand.cpp
    ${E}/src/common/udp.cpp
    ${E}/src/gestures/gestures.cpp
    ${E}/src/gestures/gesture_shape.cpp
    ${E}/src/output/hand_processor.cpp
    ${E}/src/output/hand_controls.cpp
    ${E}/src/output/packet.cpp
    ${E}/src/output/steamvr_skeleton.cpp)
  target_include_directories(fht_core PUBLIC ${E}/include ${E}/src)
  target_compile_definitions(fht_core PUBLIC _USE_MATH_DEFINES NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(fht_core PUBLIC ws2_32)
  if(MSVC)
    target_compile_options(fht_core PUBLIC /utf-8 /EHsc)
    # One DLL with no Visual C++ runtime to install.
    set_property(TARGET fht_core PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
  endif()
  add_library(driver_framehands SHARED ${E}/driver/driver_framehands.cpp)
  target_include_directories(driver_framehands PRIVATE "${DEPS}/openvr_driver")
  target_link_libraries(driver_framehands PRIVATE fht_core)
  set_target_properties(driver_framehands PROPERTIES
    PREFIX ""
    MSVC_RUNTIME_LIBRARY "MultiThreaded"
    RUNTIME_OUTPUT_DIRECTORY "${DRIVER_OUT}/bin/win64"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${DRIVER_OUT}/bin/win64"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
  if(NOT MSVC)
    target_link_options(driver_framehands PRIVATE -static)
  endif()
  target_compile_definitions(driver_framehands PRIVATE FRAMEHANDS_VERSION="${PROJECT_VERSION}")
  # The driver folder: the shared files, the PC updater (update.ps1, run by the driver when the Frame asks for its
  # version) and VERSION (what the folder holds; the driver tells the Frame).
  file(WRITE "${CMAKE_BINARY_DIR}/pc_VERSION" "${PROJECT_VERSION}\n")
  add_custom_command(TARGET driver_framehands PRE_LINK
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${E}/driver/framehands" "${DRIVER_OUT}"
    COMMAND ${CMAKE_COMMAND} -E copy "${E}/driver/pc/update.ps1" "${DRIVER_OUT}/update.ps1"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/pc_VERSION" "${DRIVER_OUT}/VERSION")
  # framehands-handview.exe next to the driver DLL: the driver starts it; it uses SteamVR's own openvr_api.dll.
  add_executable(framehands-handview ${E}/handview/handview.cpp src/openvr_loader.cpp)
  target_include_directories(framehands-handview PRIVATE ${E}/handview "${DEPS}/vulkan_headers"
    "${DEPS}/openvr/headers" "${CMAKE_SOURCE_DIR}/third_party")
  target_compile_definitions(framehands-handview PRIVATE OPENVR_BUILD_STATIC)
  target_link_libraries(framehands-handview PRIVATE fht_core)
  set_target_properties(framehands-handview PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded"
    WIN32_EXECUTABLE OFF
    RUNTIME_OUTPUT_DIRECTORY "${DRIVER_OUT}/bin/win64"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${DRIVER_OUT}/bin/win64")
  add_dependencies(framehands-handview driver_framehands)
  return()
endif()

# ONNX Runtime 1.23.1 (MIT), prebuilt for aarch64 Linux: runs the hand networks.
set(ORT_VERSION 1.23.1)
set(ORT_DIR "${DEPS}/onnxruntime-linux-aarch64-${ORT_VERSION}")
if(NOT EXISTS "${ORT_DIR}/lib/libonnxruntime.so")
  fetch_checked(https://github.com/microsoft/onnxruntime/releases/download/v${ORT_VERSION}/onnxruntime-linux-aarch64-${ORT_VERSION}.tgz
    "${DEPS}/onnxruntime-${ORT_VERSION}.tgz" 263267fa063c1a86d755268f492eabbc62887542c4a9417a21d628219805061a)
  file(ARCHIVE_EXTRACT INPUT "${DEPS}/onnxruntime-${ORT_VERSION}.tgz" DESTINATION "${DEPS}")
endif()
add_library(onnxruntime SHARED IMPORTED)
set_target_properties(onnxruntime PROPERTIES
  IMPORTED_LOCATION "${ORT_DIR}/lib/libonnxruntime.so.${ORT_VERSION}"
  IMPORTED_SONAME "libonnxruntime.so.1"
  INTERFACE_INCLUDE_DIRECTORIES "${ORT_DIR}/include")

# ncnn (BSD-3), built from its pinned, checked source by engine/build_ncnn.sh:
# runs the networks' image backbones; its ncnn2int8 makes UmeTrack's 8-bit one.
set(NCNN_PREFIX "${DEPS}/ncnn")
if(NOT EXISTS "${NCNN_PREFIX}/lib/libncnn.a" OR NOT EXISTS "${NCNN_PREFIX}/bin/ncnn2int8")
  message(STATUS "Building ncnn (a few minutes, once per build folder)")
  set(_ncnn_env "")
  if(CMAKE_TOOLCHAIN_FILE)
    set(_ncnn_env "NCNN_TOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}")
  endif()
  execute_process(COMMAND ${CMAKE_COMMAND} -E env ${_ncnn_env} bash "${CMAKE_SOURCE_DIR}/engine/build_ncnn.sh" "${NCNN_PREFIX}"
    RESULT_VARIABLE ncnn_rc)
  if(NOT ncnn_rc EQUAL 0)
    message(FATAL_ERROR "Building ncnn failed")
  endif()
endif()
find_package(ncnn CONFIG REQUIRED PATHS "${NCNN_PREFIX}" NO_DEFAULT_PATH)

set(FRAMEHANDS_WARNINGS -Wall -Wextra -Wno-missing-field-initializers)

# --------------------------------------------------------------- engine --
set(E "${CMAKE_SOURCE_DIR}/engine")

# Types, config, gestures, packets, skeleton: used by the tracker and the driver.
add_library(fht_core STATIC
  ${E}/src/common/config.cpp
  ${E}/src/common/frame_calibration.cpp
  ${E}/src/common/json.cpp
  ${E}/src/common/synthetic_hand.cpp
  ${E}/src/common/udp.cpp
  ${E}/src/gestures/gestures.cpp
  ${E}/src/gestures/gesture_shape.cpp
  ${E}/src/output/hand_processor.cpp
  ${E}/src/output/hand_controls.cpp
  ${E}/src/output/packet.cpp
  ${E}/src/output/steamvr_skeleton.cpp)
target_include_directories(fht_core PUBLIC ${E}/include ${E}/src)
set_target_properties(fht_core PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_compile_options(fht_core PRIVATE ${FRAMEHANDS_WARNINGS})

# The tracker's logic that needs no models (tested on its own).
add_library(fht_daemon_core STATIC
  ${E}/src/daemon/frame_sets.cpp
  ${E}/src/daemon/media_graph.cpp
  ${E}/src/daemon/head_feed.cpp
  ${E}/src/backends/backend_choice.cpp
  ${E}/src/backends/mediapipe/hand_fusion.cpp
  ${E}/src/backends/umetrack/ume_geometry.cpp)
target_link_libraries(fht_daemon_core PUBLIC fht_core)

# The model backends: UmeTrack (tracking) and MediaPipe (finding the hands).
add_library(fht_models STATIC
  ${E}/src/backends/ort_session.cpp
  ${E}/src/backends/split_net.cpp
  ${E}/src/backends/ncnn_net.cpp
  ${E}/src/backends/mediapipe/mp_hands.cpp
  ${E}/src/backends/mediapipe/mediapipe_backend.cpp
  ${E}/src/backends/umetrack/umetrack_backend.cpp)
target_link_libraries(fht_models PUBLIC fht_core fht_daemon_core onnxruntime PRIVATE ncnn)
target_include_directories(fht_models PRIVATE "${NCNN_PREFIX}/include")
target_compile_definitions(fht_models PUBLIC FHT_WITH_NCNN)
target_compile_options(fht_models PRIVATE -Wall -Wextra)

# framehands-tracker: camtap frames -> hand poses -> the driver.
add_executable(framehands-tracker
  ${E}/src/daemon/trackerd.cpp
  ${E}/src/daemon/camtap_source.cpp
  ${E}/src/daemon/media_topology.cpp
  ${E}/src/backends/backend_factory.cpp)
target_link_libraries(framehands-tracker PRIVATE fht_models pthread)
target_compile_definitions(framehands-tracker PRIVATE FHT_WITH_ORT FRAMEHANDS_VERSION="${PROJECT_VERSION}")
target_compile_options(framehands-tracker PRIVATE -Wall -Wextra)
set_target_properties(framehands-tracker PROPERTIES BUILD_RPATH "${ORT_DIR}/lib" INSTALL_RPATH "\$ORIGIN/lib")
target_link_options(framehands-tracker PRIVATE -static-libstdc++ -static-libgcc)

# camtap: loaded into XRService (LD_PRELOAD); reads the camera buffers only.
add_library(framehands_camtap SHARED ${E}/src/camtap/camtap_shim.cpp)
target_include_directories(framehands_camtap PRIVATE ${E}/src)
target_link_libraries(framehands_camtap PRIVATE dl pthread)
set_target_properties(framehands_camtap PROPERTIES CXX_VISIBILITY_PRESET hidden)
target_compile_options(framehands_camtap PRIVATE -Wall -Wextra -fno-exceptions)
target_link_options(framehands_camtap PRIVATE -static-libstdc++ -static-libgcc)

# The SteamVR driver. build/driver/framehands is a complete driver folder.
set(DRIVER_OUT "${CMAKE_BINARY_DIR}/driver/framehands")
add_library(driver_framehands SHARED ${E}/driver/driver_framehands.cpp)
target_include_directories(driver_framehands PRIVATE "${DEPS}/openvr_driver")
target_link_libraries(driver_framehands PRIVATE fht_core)
target_compile_definitions(driver_framehands PRIVATE FRAMEHANDS_VERSION="${PROJECT_VERSION}")
set_target_properties(driver_framehands PROPERTIES
  PREFIX ""
  CXX_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY "${DRIVER_OUT}/bin/${FRAMEHANDS_PLATFORM}")
target_link_options(driver_framehands PRIVATE -static-libstdc++ -static-libgcc)
add_custom_command(TARGET driver_framehands POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${E}/driver/framehands" "${DRIVER_OUT}")

# framehands-handview: draws the hand you see (an OpenVR overlay app, Vulkan
# loaded at run time); the driver starts it. Models: Ultraleap's GenericHand
# (Apache-2.0) and Valve's VR glove (BSD-3), built into the program.
add_executable(framehands-handview ${E}/handview/handview.cpp src/openvr_loader.cpp)
target_include_directories(framehands-handview PRIVATE ${E}/handview "${DEPS}/vulkan_headers"
  "${DEPS}/openvr/headers" "${CMAKE_SOURCE_DIR}/third_party")
target_link_libraries(framehands-handview PRIVATE fht_core ${CMAKE_DL_LIBS})
target_link_options(framehands-handview PRIVATE -static-libstdc++ -static-libgcc)

# ------------------------------------------------------------------ app --
add_library(framehands_core STATIC src/core.cpp src/autostart.cpp src/openvr_loader.cpp)
target_include_directories(framehands_core PUBLIC src "${DEPS}/openvr/headers")
target_link_libraries(framehands_core PUBLIC nlohmann_json::nlohmann_json fht_core ${CMAKE_DL_LIBS})
target_compile_definitions(framehands_core PUBLIC FRAMEHANDS_VERSION="${PROJECT_VERSION}"
  FRAMEHANDS_COMMIT="${FRAMEHANDS_COMMIT}" FRAMEHANDS_REPO="${FRAMEHANDS_REPO}")
target_compile_options(framehands_core PRIVATE ${FRAMEHANDS_WARNINGS})

if(FRAMEHANDS_BUILD_PANEL)
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.5
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(imgui)

  find_package(X11 REQUIRED)
  find_package(Threads REQUIRED)
  find_library(EGL_LIB EGL REQUIRED)
  find_library(GLES_LIB GLESv2 REQUIRED)

  add_executable(framehands
    src/main.cpp
    panel/main_panel.cpp
    panel/panel.cpp
    panel/api_client.cpp
    panel/x11_window.cpp
    panel/gl_context.cpp
    panel/png_write.cpp
    panel/haptics.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(framehands PRIVATE panel ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends
    ${X11_INCLUDE_DIR} "${DEPS}/openvr/headers")
  # EGL_NO_X11: keep Xlib's macros out of every file that includes EGL.
  target_compile_definitions(framehands PRIVATE IMGUI_IMPL_OPENGL_ES3 EGL_NO_X11)
  target_link_libraries(framehands PRIVATE framehands_core ${X11_LIBRARIES} ${EGL_LIB} ${GLES_LIB} Threads::Threads
    ${CMAKE_DL_LIBS})
  target_link_options(framehands PRIVATE -static-libstdc++ -static-libgcc)
  install(TARGETS framehands RUNTIME DESTINATION .)
  install(FILES panel/icon.png DESTINATION .)
endif()

# -------------------------------------------------------------- package --
# app/ on the headset: programs, driver, the MediaPipe models, the scripts
# that build UmeTrack's models, default settings and licences.
install(TARGETS framehands-tracker framehands-handview RUNTIME DESTINATION .)
install(TARGETS framehands_camtap LIBRARY DESTINATION lib)
install(FILES "${ORT_DIR}/lib/libonnxruntime.so.${ORT_VERSION}" DESTINATION lib)
install(CODE "execute_process(COMMAND ${CMAKE_COMMAND} -E create_symlink libonnxruntime.so.${ORT_VERSION}
  \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/lib/libonnxruntime.so.1\")")
install(PROGRAMS "${NCNN_PREFIX}/bin/ncnn2int8" DESTINATION tools)
install(DIRECTORY "${DRIVER_OUT}/" DESTINATION driver/framehands)
install(FILES
  tracking/mediapipe/palm_detection_lite.onnx tracking/mediapipe/palm_detection_lite.ncnn.param
  tracking/mediapipe/palm_detection_lite.ncnn.bin tracking/mediapipe/hand_landmark_lite.onnx
  tracking/mediapipe/hand_landmark_lite.ncnn.param tracking/mediapipe/hand_landmark_lite.ncnn.bin
  DESTINATION models/mediapipe)
install(DIRECTORY tracking/umetrack/ DESTINATION tracking/umetrack PATTERN "__pycache__" EXCLUDE)
install(FILES config/handtracking.conf config/driver.txt DESTINATION config)
install(FILES third_party/UmeFrame-LICENSE DESTINATION licenses)
install(FILES third_party/ultraleap/LICENSE.md DESTINATION licenses RENAME Ultraleap-GenericHand-LICENSE)
install(FILES third_party/valve_glove/LICENSE DESTINATION licenses RENAME Valve-glove-LICENSE)
install(FILES third_party/stb/LICENSE DESTINATION licenses RENAME stb-LICENSE)
install(FILES tracking/umetrack/LICENSE DESTINATION licenses RENAME UmeTrack-LICENSE)
install(FILES tracking/mediapipe/LICENSE DESTINATION licenses RENAME MediaPipe-LICENSE)
install(FILES "${NCNN_PREFIX}/LICENSE.txt" DESTINATION licenses RENAME ncnn-LICENSE)
install(FILES "${ORT_DIR}/LICENSE" DESTINATION licenses RENAME onnxruntime-LICENSE)
install(PROGRAMS packaging/install.sh packaging/uninstall.sh packaging/update.sh packaging/pc_update.sh packaging/build_models.sh
  DESTINATION .)
# VERSION next to the program: the installer shows it, and the About page reads
# the one in app.previous/ to offer a rollback.
file(WRITE "${CMAKE_BINARY_DIR}/VERSION" "${PROJECT_VERSION}\n")
install(FILES "${CMAKE_BINARY_DIR}/VERSION" DESTINATION .)

# ---------------------------------------------------------------- tests --
if(FRAMEHANDS_BUILD_TESTS)
  enable_testing()
  add_executable(framehands_tests tests/test_core.cpp)
  target_link_libraries(framehands_tests PRIVATE framehands_core)
  add_test(NAME core COMMAND framehands_tests)

  add_executable(engine_tests ${E}/tests/test_main.cpp)
  target_link_libraries(engine_tests PRIVATE fht_core fht_daemon_core)
  target_compile_definitions(engine_tests PRIVATE FHT_TEST_DATA="${E}/tests/data")
  add_test(NAME engine COMMAND engine_tests)

  # MediaPipe's models in ncnn give what they give in ONNX Runtime.
  add_executable(model_tests ${E}/tests/test_models.cpp)
  target_link_libraries(model_tests PRIVATE fht_models)
  target_compile_definitions(model_tests PRIVATE FHT_MEDIAPIPE_DIR="${CMAKE_SOURCE_DIR}/tracking/mediapipe")
  set_target_properties(model_tests PROPERTIES BUILD_RPATH "${ORT_DIR}/lib")
  add_test(NAME models COMMAND model_tests)
endif()
