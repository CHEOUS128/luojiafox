cmake_minimum_required(VERSION 3.20)
project(infantry2027_host_checks LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
get_filename_component(AIM "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
get_filename_component(REPO "${AIM}/../../.." ABSOLUTE)
set(GAME "${REPO}/Custom Terminal/whugamaster/autoaim_bridge")
set(CLIENT "${REPO}/Custom Terminal/luojiamaster/源码")
set(LUOJIAFOX_DEPENDENCY_ROOT "${GAME}/_deps" CACHE PATH "Pinned Eigen/yaml-cpp prepared by prepare-dependencies.ps1")
set(ENCODER_FFMPEG_ROOT "" CACHE PATH "Optional external full-shared FFmpeg development package (not copied into repo)")
if(ENCODER_FFMPEG_ROOT)
  set(FFMPEG_INCLUDE "${ENCODER_FFMPEG_ROOT}/include")
  set(FFMPEG_LIB "${ENCODER_FFMPEG_ROOT}/lib")
else()
  set(FFMPEG_INCLUDE "${CLIENT}/3rdparty/ffmpeg/include")
  set(FFMPEG_LIB "${CLIENT}/3rdparty/ffmpeg/lib/windows_x86_64")
endif()
if(NOT DEFINED OpenCV_DIR AND DEFINED ENV{OPENCV_ROOT})
  set(OpenCV_DIR "$ENV{OPENCV_ROOT}" CACHE PATH "OpenCV package")
endif()
find_package(OpenCV REQUIRED)
foreach(required IN ITEMS "eigen-3.4.0/Eigen/Core" "yaml-cpp-0.8.0/CMakeLists.txt")
  if(NOT EXISTS "${LUOJIAFOX_DEPENDENCY_ROOT}/${required}")
    message(FATAL_ERROR "Missing pinned dependency ${required}. Run verify_windows.cmd, or prepare-dependencies.ps1 -DependencyRoot <path> and pass -DLUOJIAFOX_DEPENDENCY_ROOT=<path>.")
  endif()
endforeach()
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory("${LUOJIAFOX_DEPENDENCY_ROOT}/yaml-cpp-0.8.0" yaml EXCLUDE_FROM_ALL)
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
add_subdirectory("${CLIENT}/3rdparty_downloads/spdlog" spdlog EXCLUDE_FROM_ALL)
add_executable(infantry2027-host-checks host_checks.cpp
  "${AIM}/tasks/auto_aim/target.cpp" "${AIM}/tasks/auto_aim/planner/planner.cpp"
  "${AIM}/tools/extended_kalman_filter.cpp" "${AIM}/tools/math_tools.cpp"
  "${AIM}/tools/trajectory.cpp"
  "${AIM}/tasks/auto_aim/planner/tinympc/admm.cpp"
  "${AIM}/tasks/auto_aim/planner/tinympc/tiny_api.cpp"
  "${AIM}/tasks/auto_aim/planner/tinympc/rho_benchmark.cpp")
target_include_directories(infantry2027-host-checks PRIVATE "${AIM}" "${LUOJIAFOX_DEPENDENCY_ROOT}/eigen-3.4.0"
  "${AIM}/tasks/auto_aim/planner" ${OpenCV_INCLUDE_DIRS})
target_compile_definitions(infantry2027-host-checks PRIVATE _USE_MATH_DEFINES NOMINMAX)
target_compile_options(infantry2027-host-checks PRIVATE /utf-8 /EHsc /bigobj)
target_link_libraries(infantry2027-host-checks PRIVATE yaml-cpp spdlog::spdlog ${OpenCV_LIBS})

# Compile the ACTUAL 2027 encoder translation unit on Windows. The bundled
# terminal FFmpeg is decoder-only; ENCODER_FFMPEG_ROOT enables runtime tests.
add_library(infantry2027-video-syntax OBJECT "${AIM}/io/video_sender/video_sender.cpp")
target_include_directories(infantry2027-video-syntax PRIVATE "${AIM}" ${OpenCV_INCLUDE_DIRS}
  "${FFMPEG_INCLUDE}")
target_compile_definitions(infantry2027-video-syntax PRIVATE NOMINMAX)
target_compile_options(infantry2027-video-syntax PRIVATE /utf-8 /EHsc)
target_link_libraries(infantry2027-video-syntax PRIVATE spdlog::spdlog)

add_library(infantry2027-gimbal-syntax OBJECT "${AIM}/io/gimbal/gimbal.cpp")
target_include_directories(infantry2027-gimbal-syntax PRIVATE "${AIM}" "${AIM}/io/serial/include"
  "${LUOJIAFOX_DEPENDENCY_ROOT}/eigen-3.4.0")
target_compile_definitions(infantry2027-gimbal-syntax PRIVATE NOMINMAX _USE_MATH_DEFINES)
target_compile_options(infantry2027-gimbal-syntax PRIVATE /utf-8 /EHsc)
target_link_libraries(infantry2027-gimbal-syntax PRIVATE spdlog::spdlog yaml-cpp)

add_executable(infantry2027-video-checks video_checks.cpp
  $<TARGET_OBJECTS:infantry2027-video-syntax> "${AIM}/tools/crc.cpp")
target_include_directories(infantry2027-video-checks PRIVATE "${AIM}" ${OpenCV_INCLUDE_DIRS})
target_compile_options(infantry2027-video-checks PRIVATE /utf-8 /EHsc)
target_link_libraries(infantry2027-video-checks PRIVATE spdlog::spdlog ${OpenCV_LIBS}
  "${FFMPEG_LIB}/avcodec.lib"
  "${FFMPEG_LIB}/avutil.lib"
  "${FFMPEG_LIB}/swscale.lib"
  bcrypt ws2_32 secur32 mfplat mfuuid strmiids)
