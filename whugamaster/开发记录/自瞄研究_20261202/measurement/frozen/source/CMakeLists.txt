cmake_minimum_required(VERSION 3.20)
project(whuga_autoaim_worker LANGUAGES CXX)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
if(POLICY CMP0144)
  cmake_policy(SET CMP0144 NEW)
endif()

# This target is a local game observation worker. It deliberately does not link
# cameras, serial ports, CUDA/TensorRT, Shooter or any hardware IO.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
get_filename_component(REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(AUTOAIM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/vendor/luojiafox_autoaim" CACHE PATH "Pinned independent game algorithm snapshot")
set(OPENCV_ROOT "C:/Users/CH/Downloads/opencv/build" CACHE PATH "Existing local OpenCV package")
set(SPDLOG_ROOT "${REPOSITORY_ROOT}/luojiamaster/源码/3rdparty_downloads/spdlog" CACHE PATH "Existing local spdlog source")
set(GAME_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/bin" CACHE PATH "Game worker output directory")
option(WHUGA_RESEARCH_INTERCEPT "Build opt-in intercept experiments and planner diagnostics" OFF)
option(WHUGA_RESEARCH_GEOMETRY "Build opt-in PnP solver experiments and geometry costs" OFF)
option(WHUGA_RESEARCH_MEASUREMENT "Build fixed measurement-noise ablations" OFF)
set(RESEARCH_MODE_COUNT 0)
foreach(RESEARCH_MODE WHUGA_RESEARCH_INTERCEPT WHUGA_RESEARCH_GEOMETRY WHUGA_RESEARCH_MEASUREMENT)
  if(${RESEARCH_MODE})
    math(EXPR RESEARCH_MODE_COUNT "${RESEARCH_MODE_COUNT}+1")
  endif()
endforeach()
if(RESEARCH_MODE_COUNT GREATER 1)
  message(FATAL_ERROR "Build each research candidate separately; do not combine experimental macros")
endif()
if(WHUGA_RESEARCH_MEASUREMENT)
  get_filename_component(MEASUREMENT_OUTPUT "${GAME_RUNTIME_DIR}" ABSOLUTE)
  foreach(RESERVED_DIR bin bin-research-intercept bin-research-geometry)
    get_filename_component(RESERVED_OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}/${RESERVED_DIR}" ABSOLUTE)
    string(TOLOWER "${MEASUREMENT_OUTPUT}" MEASUREMENT_OUTPUT_COMPARE)
    string(TOLOWER "${RESERVED_OUTPUT}" RESERVED_OUTPUT_COMPARE)
    if(MEASUREMENT_OUTPUT_COMPARE STREQUAL RESERVED_OUTPUT_COMPARE)
      message(FATAL_ERROR "Measurement experiments require a separate GAME_RUNTIME_DIR")
    endif()
  endforeach()
endif()
if(WHUGA_RESEARCH_GEOMETRY)
  get_filename_component(GEOMETRY_OUTPUT_ABSOLUTE "${GAME_RUNTIME_DIR}" ABSOLUTE)
  get_filename_component(PRODUCTION_OUTPUT_ABSOLUTE "${CMAKE_CURRENT_SOURCE_DIR}/bin" ABSOLUTE)
  get_filename_component(INTERCEPT_OUTPUT_ABSOLUTE "${CMAKE_CURRENT_SOURCE_DIR}/bin-research-intercept" ABSOLUTE)
  string(TOLOWER "${GEOMETRY_OUTPUT_ABSOLUTE}" GEOMETRY_OUTPUT_COMPARE)
  string(TOLOWER "${PRODUCTION_OUTPUT_ABSOLUTE}" PRODUCTION_OUTPUT_COMPARE)
  string(TOLOWER "${INTERCEPT_OUTPUT_ABSOLUTE}" INTERCEPT_OUTPUT_COMPARE)
  if(GEOMETRY_OUTPUT_COMPARE STREQUAL PRODUCTION_OUTPUT_COMPARE OR GEOMETRY_OUTPUT_COMPARE STREQUAL INTERCEPT_OUTPUT_COMPARE)
    message(FATAL_ERROR "Geometry experiments require a separate runtime directory")
  endif()
endif()
if(WHUGA_RESEARCH_INTERCEPT)
  get_filename_component(RESEARCH_OUTPUT_ABSOLUTE "${GAME_RUNTIME_DIR}" ABSOLUTE)
  get_filename_component(PRODUCTION_OUTPUT_ABSOLUTE "${CMAKE_CURRENT_SOURCE_DIR}/bin" ABSOLUTE)
  string(TOLOWER "${RESEARCH_OUTPUT_ABSOLUTE}" RESEARCH_OUTPUT_COMPARE)
  string(TOLOWER "${PRODUCTION_OUTPUT_ABSOLUTE}" PRODUCTION_OUTPUT_COMPARE)
  get_filename_component(FROZEN_INTERCEPT_OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}/bin-research-intercept" ABSOLUTE)
  string(TOLOWER "${FROZEN_INTERCEPT_OUTPUT}" FROZEN_INTERCEPT_COMPARE)
  if(RESEARCH_OUTPUT_COMPARE STREQUAL PRODUCTION_OUTPUT_COMPARE OR RESEARCH_OUTPUT_COMPARE STREQUAL FROZEN_INTERCEPT_COMPARE)
    message(FATAL_ERROR "Research intercept build must not overwrite production bin; set a separate GAME_RUNTIME_DIR")
  endif()
endif()
set(OpenCV_DIR "${OPENCV_ROOT}")
find_package(OpenCV 4 REQUIRED)
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/_deps/eigen-3.4.0/Eigen/Dense")
  message(FATAL_ERROR "Run prepare-dependencies.ps1 first (Eigen 3.4.0 missing)")
endif()
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory(_deps/yaml-cpp-0.8.0 "${CMAKE_CURRENT_BINARY_DIR}/yaml-cpp" EXCLUDE_FROM_ALL)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_BENCH OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
add_subdirectory("${SPDLOG_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/spdlog" EXCLUDE_FROM_ALL)

# Explicit game-specific adaptations; original files are never modified.
# Guarded replacements fail configuration if the original source has drifted.
function(guarded_replace VARIABLE ORIGINAL REPLACEMENT EXPECTED)
  string(LENGTH "${${VARIABLE}}" BEFORE_LENGTH)
  string(REPLACE "${ORIGINAL}" "" REMOVED "${${VARIABLE}}")
  string(LENGTH "${REMOVED}" AFTER_LENGTH)
  string(LENGTH "${ORIGINAL}" MATCH_LENGTH)
  math(EXPR FOUND "(${BEFORE_LENGTH} - ${AFTER_LENGTH}) / ${MATCH_LENGTH}")
  if(NOT FOUND EQUAL EXPECTED)
    message(FATAL_ERROR "Original source changed: expected ${EXPECTED} occurrences, found ${FOUND}: ${ORIGINAL}")
  endif()
  string(REPLACE "${ORIGINAL}" "${REPLACEMENT}" UPDATED "${${VARIABLE}}")
  set(${VARIABLE} "${UPDATED}" PARENT_SCOPE)
endfunction()
include("${CMAKE_CURRENT_SOURCE_DIR}/game_tracking.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/game_innovation.cmake")
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/solver.cpp" GAME_SOLVER)
string(REPLACE "\r\n" "\n" GAME_SOLVER "${GAME_SOLVER}")
guarded_replace(GAME_SOLVER "#include \"solver.hpp\"" "#include \"tasks/auto_aim/solver.hpp\"\n#include \"game_geometry.hpp\"" 1)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/game_pnp.inc" GAME_PNP_BODY)
guarded_replace(GAME_SOLVER [=[  cv::solvePnP(
    object_points, armor.points, camera_matrix_, distort_coeffs_, rvec, tvec, false,
    cv::SOLVEPNP_IPPE);]=] "${GAME_PNP_BODY}" 2)
set(ORIGINAL_OBSERVATION_GEOMETRY "  const auto & object_points =\n    (armor.type == ArmorType::big) ? BIG_ARMOR_POINTS : SMALL_ARMOR_POINTS;")
string(FIND "${GAME_SOLVER}" "${ORIGINAL_OBSERVATION_GEOMETRY}" GEOMETRY_MATCH)
if(GEOMETRY_MATCH EQUAL -1)
  message(FATAL_ERROR "Original Solver observation geometry changed; review the game adaptation")
endif()
guarded_replace(GAME_SOLVER "${ORIGINAL_OBSERVATION_GEOMETRY}" "  whuga::activate_geometry(armor);\n  const auto object_points = whuga::active_object_points();" 2)
set(ORIGINAL_REPROJECT_GEOMETRY "  const auto & object_points = (type == ArmorType::big) ? BIG_ARMOR_POINTS : SMALL_ARMOR_POINTS;")
string(FIND "${GAME_SOLVER}" "${ORIGINAL_REPROJECT_GEOMETRY}" REPROJECT_MATCH)
if(REPROJECT_MATCH EQUAL -1)
  message(FATAL_ERROR "Original Solver reprojection geometry changed; review the game adaptation")
endif()
guarded_replace(GAME_SOLVER "${ORIGINAL_REPROJECT_GEOMETRY}" "  const auto object_points = whuga::active_object_points();" 1)
set(ORIGINAL_BOARD_PITCH "  auto pitch = (name == ArmorName::outpost) ? -15.0 * CV_PI / 180.0 : 15.0 * CV_PI / 180.0;")
string(FIND "${GAME_SOLVER}" "${ORIGINAL_BOARD_PITCH}" PITCH_MATCH)
if(PITCH_MATCH EQUAL -1)
  message(FATAL_ERROR "Original Solver board inclination changed; review the game adaptation")
endif()
guarded_replace(GAME_SOLVER "${ORIGINAL_BOARD_PITCH}" "  const double pitch = 0.0;  // whugamaster's upright game panels" 1)
string(FIND "${GAME_SOLVER}" "void Solver::optimize_yaw(Armor & armor) const" YAW_BEGIN)
string(FIND "${GAME_SOLVER}" "double Solver::armor_reprojection_error" YAW_END)
if(YAW_BEGIN LESS 0 OR YAW_END LESS YAW_BEGIN)
  message(FATAL_ERROR "Original Solver yaw function changed")
endif()
math(EXPR YAW_LENGTH "${YAW_END} - ${YAW_BEGIN}")
string(SUBSTRING "${GAME_SOLVER}" ${YAW_BEGIN} ${YAW_LENGTH} OLD_YAW)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/game_yaw.inc" GAME_YAW_BODY)
guarded_replace(GAME_SOLVER "${OLD_YAW}" "void Solver::optimize_yaw(Armor & armor) const\n{\n${GAME_YAW_BODY}}\n\n" 1)
if(WHUGA_RESEARCH_GEOMETRY)
  include("${CMAKE_CURRENT_SOURCE_DIR}/game_solver_research.cmake")
endif()
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_solver.cpp" CONTENT "// Generated geometry adaptation; original rotation-only camera origin retained.\n${GAME_SOLVER}")

# Original prediction/MPC equations in the original rotating camera-origin
# convention. No game translation is injected. Guard the original unchecked
# first flight_time. No wall-clock prediction overload is used.
file(READ "${AUTOAIM_ROOT}/tools/trajectory.cpp" TRAJECTORY_SOURCE)
guarded_replace(TRAJECTORY_SOURCE "constexpr double g = 9.7833;" "constexpr double g = 9.7833;" 1)
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/planner/planner.cpp" GAME_PLANNER)
string(REPLACE "\r\n" "\n" GAME_PLANNER "${GAME_PLANNER}")
guarded_replace(GAME_PLANNER "#include \"planner.hpp\"" "#include \"game_planner.hpp\"\n#include \"game_geometry.hpp\"" 1)
guarded_replace(GAME_PLANNER
  "  auto bullet_traj = tools::Trajectory(bullet_speed, min_dist, xyz.z());\n  target.predict(bullet_traj.fly_time);"
  "  if (!std::isfinite(min_dist) || min_dist < 1e-6) return {false};\n  auto bullet_traj = tools::Trajectory(bullet_speed, min_dist, xyz.z());\n  if (bullet_traj.unsolvable || !std::isfinite(bullet_traj.fly_time)) return {false};\n  whuga::record_flight_time(bullet_traj.fly_time);\n  target.predict(bullet_traj.fly_time);" 1)
guarded_replace(GAME_PLANNER
  "  auto azim = std::atan2(xyz.y(), xyz.x());"
  "  if (!std::isfinite(min_dist) || min_dist < 1e-6) throw std::runtime_error(\"Invalid game planning distance\");\n  auto azim = std::atan2(xyz.y(), xyz.x());" 1)
# Add ownership cleanup to a generated header, keeping the original untouched.
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/planner/planner.hpp" GAME_PLANNER_HEADER)
string(REPLACE "\r\n" "\n" GAME_PLANNER_HEADER "${GAME_PLANNER_HEADER}")
guarded_replace(GAME_PLANNER_HEADER "  Planner(const std::string & config_path);"
  "  Planner(const std::string & config_path);\n  ~Planner();\n  Planner(const Planner &) = delete;\n  Planner & operator=(const Planner &) = delete;" 1)
guarded_replace(GAME_PLANNER_HEADER "  float target_pitch;"
  "  float target_pitch;\n  float target_yaw_vel;\n  float target_pitch_vel;" 1)
guarded_replace(GAME_PLANNER "  plan.target_pitch = traj(2, HALF_HORIZON);"
  "  plan.target_pitch = traj(2, HALF_HORIZON);\n  plan.target_yaw_vel = traj(1, HALF_HORIZON);\n  plan.target_pitch_vel = traj(3, HALF_HORIZON);" 1)
string(APPEND GAME_PLANNER "\nnamespace auto_aim {\nPlanner::~Planner() {\n  for (auto * solver : {yaw_solver_, pitch_solver_}) {\n    if (!solver) continue;\n    delete solver->solution; delete solver->cache; delete solver->settings;\n    delete solver->work; delete solver;\n  }\n}\n}\n")
if(WHUGA_RESEARCH_INTERCEPT)
  include("${CMAKE_CURRENT_SOURCE_DIR}/game_intercept.cmake")
endif()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.hpp" CONTENT "// Generated ownership-only header adaptation.\n${GAME_PLANNER_HEADER}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.cpp" CONTENT "// Generated ownership and numerical-guard adaptation; original coordinates.\n${GAME_PLANNER}")

add_executable(whuga-autoaim-game
  worker.cpp game_geometry.cpp logger.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/generated/game_solver.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.cpp"
  "${AUTOAIM_ROOT}/tasks/auto_aim/planner/tinympc/admm.cpp"
  "${AUTOAIM_ROOT}/tasks/auto_aim/planner/tinympc/tiny_api.cpp"
  "${AUTOAIM_ROOT}/tasks/auto_aim/planner/tinympc/rho_benchmark.cpp"
  "${AUTOAIM_ROOT}/tools/trajectory.cpp"
  "${AUTOAIM_ROOT}/tasks/auto_aim/armor.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/game_tracker.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/game_target.cpp"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/game_extended_kalman_filter.cpp"
  "${AUTOAIM_ROOT}/tools/math_tools.cpp")
target_include_directories(whuga-autoaim-game PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/shims" "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_BINARY_DIR}/generated" "${AUTOAIM_ROOT}/tasks/auto_aim/planner"
  "${CMAKE_CURRENT_SOURCE_DIR}/_deps/eigen-3.4.0"
  "${CMAKE_CURRENT_SOURCE_DIR}/_deps/json"
  "${AUTOAIM_ROOT}" ${OpenCV_INCLUDE_DIRS})
target_link_libraries(whuga-autoaim-game PRIVATE ${OpenCV_LIBS} yaml-cpp::yaml-cpp spdlog::spdlog)
# Generated class layouts affect Worker, Tracker, Target and Planner together.
# Track them explicitly in addition to compiler include scanning.
get_target_property(GAME_COMPILED_SOURCES whuga-autoaim-game SOURCES)
set_source_files_properties(${GAME_COMPILED_SOURCES} PROPERTIES OBJECT_DEPENDS
  "${CMAKE_CURRENT_BINARY_DIR}/generated/tasks/auto_aim/target.hpp;${CMAKE_CURRENT_BINARY_DIR}/generated/tasks/auto_aim/tracker.hpp;${CMAKE_CURRENT_BINARY_DIR}/generated/tools/extended_kalman_filter.hpp;${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.hpp;${CMAKE_CURRENT_SOURCE_DIR}/game_geometry.hpp;${CMAKE_CURRENT_SOURCE_DIR}/game_adaptive.hpp;${CMAKE_CURRENT_SOURCE_DIR}/game_quality.hpp")
target_compile_definitions(whuga-autoaim-game PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(WHUGA_RESEARCH_GEOMETRY)
  target_compile_definitions(whuga-autoaim-game PRIVATE WHUGA_RESEARCH_GEOMETRY=1)
endif()
if(WHUGA_RESEARCH_MEASUREMENT)
  target_compile_definitions(whuga-autoaim-game PRIVATE WHUGA_RESEARCH_MEASUREMENT=1)
endif()
if(WHUGA_RESEARCH_INTERCEPT)
  target_compile_definitions(whuga-autoaim-game PRIVATE WHUGA_RESEARCH_INTERCEPT=1)
  add_executable(whuga-intercept-model-test EXCLUDE_FROM_ALL
    tests/intercept_model_test.cpp "${AUTOAIM_ROOT}/tools/trajectory.cpp")
  target_include_directories(whuga-intercept-model-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/_deps/eigen-3.4.0" "${AUTOAIM_ROOT}")
  if(MSVC)
    target_compile_options(whuga-intercept-model-test PRIVATE /utf-8 /EHsc)
  endif()
endif()
if(MSVC)
  target_compile_options(whuga-autoaim-game PRIVATE /utf-8 /EHsc /bigobj /W3 /FInumeric /FItuple)
endif()
set_target_properties(whuga-autoaim-game PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${GAME_RUNTIME_DIR}"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${GAME_RUNTIME_DIR}"
  RUNTIME_OUTPUT_DIRECTORY_DEBUG "${GAME_RUNTIME_DIR}")
add_custom_command(TARGET whuga-autoaim-game POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
  "${AUTOAIM_ROOT}/configs/standard3.yaml" "$<TARGET_FILE_DIR:whuga-autoaim-game>/planner-standard3.yaml")
foreach(PROFILE hit-calibration.json game-tracking.json)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${PROFILE}")
    add_custom_command(TARGET whuga-autoaim-game POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/${PROFILE}" "$<TARGET_FILE_DIR:whuga-autoaim-game>/${PROFILE}")
  endif()
endforeach()
if(WIN32)
  file(GLOB OPENCV_RUNTIME "${OPENCV_ROOT}/x64/vc16/bin/opencv_world[0-9][0-9][0-9][0-9].dll")
  foreach(DLL IN LISTS OPENCV_RUNTIME)
    add_custom_command(TARGET whuga-autoaim-game POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DLL}" "$<TARGET_FILE_DIR:whuga-autoaim-game>")
  endforeach()
endif()

add_executable(whuga-core-quality-test EXCLUDE_FROM_ALL
  tests/core_quality_test.cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/game_extended_kalman_filter.cpp")
set_target_properties(whuga-core-quality-test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(whuga-core-quality-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}/_deps/eigen-3.4.0")
if(MSVC)
  target_compile_options(whuga-core-quality-test PRIVATE /utf-8 /EHsc /bigobj)
endif()
add_executable(whuga-probability-mapping-test EXCLUDE_FROM_ALL tests/probability_mapping_test.cpp)
set_target_properties(whuga-probability-mapping-test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(whuga-probability-mapping-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/_deps/json" "${CMAKE_CURRENT_SOURCE_DIR}/_deps/eigen-3.4.0"
  "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}/vendor/luojiafox_autoaim"
  "${OPENCV_ROOT}/include")
if(MSVC)
  target_compile_options(whuga-probability-mapping-test PRIVATE /utf-8 /EHsc)
endif()
