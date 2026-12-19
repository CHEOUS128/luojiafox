cmake_minimum_required(VERSION 3.20)
project(autoaim_target_timing_test LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
get_filename_component(AUTOAIM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
get_filename_component(REPOSITORY_ROOT "${AUTOAIM_ROOT}/../.." ABSOLUTE)
set(EIGEN_ROOT "${REPOSITORY_ROOT}/whugamaster/autoaim_bridge/_deps/eigen-3.4.0" CACHE PATH "Local Eigen headers")
set(SPDLOG_ROOT "${REPOSITORY_ROOT}/luojiamaster/源码/3rdparty_downloads/spdlog" CACHE PATH "Local spdlog source")
set(OpenCV_DIR "C:/Users/CH/Downloads/opencv/build" CACHE PATH "Local OpenCV package")
set(TARGET_BASELINE_DIR "" CACHE PATH "Optional external target.cpp/.hpp backup for before/after comparison")
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc calib3d)
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
add_subdirectory("${SPDLOG_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/spdlog" EXCLUDE_FROM_ALL)

# Only Target/EKF/math/Armor and a silent test logger are linked. No game source,
# CUDA, camera, serial, network, Planner, controller or device entry is compiled.
function(add_timing_test NAME SOURCE_DIR)
  add_executable(${NAME}
    "${CMAKE_CURRENT_SOURCE_DIR}/../target_timing_test.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_logger.cpp"
    "${SOURCE_DIR}/target.cpp"
    "${AUTOAIM_ROOT}/tasks/auto_aim/armor.cpp"
    "${AUTOAIM_ROOT}/tools/extended_kalman_filter.cpp"
    "${AUTOAIM_ROOT}/tools/math_tools.cpp")
  target_include_directories(${NAME} PRIVATE "${SOURCE_DIR}"
    "${AUTOAIM_ROOT}/tasks/auto_aim" "${AUTOAIM_ROOT}" "${EIGEN_ROOT}" ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(${NAME} PRIVATE ${OpenCV_LIBS} spdlog::spdlog)
  target_compile_definitions(${NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  if(MSVC)
    target_compile_options(${NAME} PRIVATE /utf-8 /EHsc /bigobj /W3 /FItuple)
  endif()
endfunction()
add_timing_test(target_timing_test "${AUTOAIM_ROOT}/tasks/auto_aim")
if(TARGET_BASELINE_DIR)
  # Use the SAME corrected EKF diagnostic code for both Target versions; an
  # unrelated pre-existing 3D diagnostic bounds error must not mask timing data.
  add_timing_test(target_timing_baseline "${TARGET_BASELINE_DIR}")
endif()
enable_testing()
add_test(NAME target_timing COMMAND target_timing_test)
