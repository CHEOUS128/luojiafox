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
guarded_replace(GAME_SOLVER
  "armor.xyz_in_world = R_gimbal2world_ * armor.xyz_in_gimbal;"
  "armor.xyz_in_world = whuga::world_position(R_gimbal2world_ * armor.xyz_in_gimbal);" 2)
guarded_replace(GAME_SOLVER
  "const Eigen::Vector3d & t_armor2world = xyz_in_world;"
  "const Eigen::Vector3d t_armor2world = whuga::camera_relative_position(xyz_in_world);" 2)
guarded_replace(GAME_SOLVER
  "Eigen::Vector3d t_world2camera = -R_camera2gimbal_.transpose() * t_camera2gimbal_;"
  "Eigen::Vector3d t_world2camera = -R_world2camera * whuga::observer_position() - R_camera2gimbal_.transpose() * t_camera2gimbal_;" 1)
string(FIND "${GAME_SOLVER}" "void Solver::optimize_yaw(Armor & armor) const" YAW_BEGIN)
string(FIND "${GAME_SOLVER}" "double Solver::armor_reprojection_error" YAW_END)
if(YAW_BEGIN LESS 0 OR YAW_END LESS YAW_BEGIN)
  message(FATAL_ERROR "Original Solver yaw function changed")
endif()
math(EXPR YAW_LENGTH "${YAW_END} - ${YAW_BEGIN}")
string(SUBSTRING "${GAME_SOLVER}" ${YAW_BEGIN} ${YAW_LENGTH} OLD_YAW)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/game_yaw.inc" GAME_YAW_BODY)
guarded_replace(GAME_SOLVER "${OLD_YAW}" "void Solver::optimize_yaw(Armor & armor) const\n{\n${GAME_YAW_BODY}}\n\n" 1)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_solver.cpp" CONTENT "// Generated geometry and observer-translation game adaptation.\n${GAME_SOLVER}")

# Original prediction/MPC equations, with distances relative to the game origin.
# Target velocity remains in the fixed world. Guard the original unchecked first
# flight_time before predicting. No wall-clock prediction overload is used.
file(READ "${AUTOAIM_ROOT}/tools/trajectory.cpp" TRAJECTORY_SOURCE)
guarded_replace(TRAJECTORY_SOURCE "constexpr double g = 9.7833;" "constexpr double g = 9.7833;" 1)
file(READ "${AUTOAIM_ROOT}/tasks/auto_aim/planner/planner.cpp" GAME_PLANNER)
string(REPLACE "\r\n" "\n" GAME_PLANNER "${GAME_PLANNER}")
guarded_replace(GAME_PLANNER "#include \"planner.hpp\"" "#include \"game_planner.hpp\"\n#include \"game_geometry.hpp\"" 1)
guarded_replace(GAME_PLANNER "auto dist = xyza.head<2>().norm();"
  "const Eigen::Vector3d relative = whuga::planning_position(xyza.head<3>());\n    auto dist = relative.head<2>().norm();" 2)
guarded_replace(GAME_PLANNER "xyz = xyza.head<3>();" "xyz = relative;" 2)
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
string(APPEND GAME_PLANNER "\nnamespace auto_aim {\nPlanner::~Planner() {\n  for (auto * solver : {yaw_solver_, pitch_solver_}) {\n    if (!solver) continue;\n    delete solver->solution; delete solver->cache; delete solver->settings;\n    delete solver->work; delete solver;\n  }\n}\n}\n")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.hpp" CONTENT "// Generated ownership-only header adaptation.\n${GAME_PLANNER_HEADER}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/game_planner.cpp" CONTENT "// Generated game-origin and numerical-guard adaptation.\n${GAME_PLANNER}")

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
