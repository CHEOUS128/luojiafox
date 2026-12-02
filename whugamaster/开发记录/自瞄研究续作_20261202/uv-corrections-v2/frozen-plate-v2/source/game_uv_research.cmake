# Function hooks run before the existing generated sources are written.
function(whuga_uv_tracker_adaptation)
  guarded_replace(GAME_TRACKER "#include \"tasks/auto_aim/tracker.hpp\""
    "#include \"tasks/auto_aim/tracker.hpp\"\n#include \"game_uv_research.hpp\"" 1)
  guarded_replace(GAME_TRACKER "  solver_.solve(armor);"
    "  if (whuga::uv::config.enabled) ++whuga::uv::stats.pnpCalls;\n  solver_.solve(armor);" 2)
  if(WHUGA_RESEARCH_UV_JOINT)
    guarded_replace(GAME_TRACKER "#include \"game_uv_research.hpp\"" "#include \"game_uv_research.hpp\"\n#include \"game_uv_joint.hpp\"" 1)
  endif()
  guarded_replace(GAME_TRACKER [=[  target_.predict(t);

  std::optional<Armor> best_armor;]=] [=[  target_.predict(t);
  if (whuga::uv::config.enabled) {
    const Armor* best_armor=nullptr;
    MatchResult best_match;
    for (const auto& armor:armors) {
      if(armor.name!=target_.name||armor.type!=target_.armor_type)continue;
      const auto match=target_.uv_match(armor);
      if(match.valid&&(!best_armor||match.score<best_match.score)){best_armor=&armor;best_match=match;}
    }
    return best_armor&&target_.uv_update(*best_armor,best_match);
  }

  std::optional<Armor> best_armor;]=] 1)
  if(WHUGA_RESEARCH_UV_JOINT)
    guarded_replace(GAME_TRACKER "  if (whuga::uv::config.enabled) {\n    const Armor* best_armor=nullptr;"
      "  if (whuga::uv::config.enabled) {\n    if(whuga::uvjoint::config.joint||whuga::uvjoint::config.schmidt)return target_.uv_joint_update(armors);\n    const Armor* best_armor=nullptr;" 1)
  endif()
  set(GAME_TRACKER "${GAME_TRACKER}" PARENT_SCOPE)
endfunction()
function(whuga_uv_target_adaptation)
  guarded_replace(GAME_TARGET "#include \"tasks/auto_aim/target.hpp\""
    "#include \"tasks/auto_aim/target.hpp\"\n#include \"game_uv_research.hpp\"\n#include \"game_geometry.hpp\"" 1)
  guarded_replace(GAME_TARGET_HEADER "  MatchResult match(const Armor & armor) const;"
    "  MatchResult match(const Armor & armor) const;\n  MatchResult uv_match(const Armor & armor) const;\n  bool uv_update(const Armor & armor, const MatchResult & match);" 1)
  file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/game_uv_target.inc" UV_TARGET_BODY)
  string(APPEND GAME_TARGET "\n${UV_TARGET_BODY}\n")
  if(WHUGA_RESEARCH_UV_IMM)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/game_uv_imm_research.cmake")
  endif()
  if(WHUGA_RESEARCH_UV_JOINT)
    guarded_replace(GAME_TARGET "#include \"game_uv_research.hpp\"" "#include \"game_uv_research.hpp\"\n#include \"game_uv_joint.hpp\"" 1)
    guarded_replace(GAME_TARGET_HEADER "  MatchResult uv_match(const Armor & armor) const;"
      "  MatchResult uv_match(const Armor & armor) const;\n  bool uv_joint_update(const std::list<Armor>& armors);" 1)
    file(READ "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/game_uv_joint_target.inc" UV_JOINT_TARGET_BODY)
    string(APPEND GAME_TARGET "\n${UV_JOINT_TARGET_BODY}\n")
  endif()
  set(GAME_TARGET "${GAME_TARGET}" PARENT_SCOPE)
  set(GAME_TARGET_HEADER "${GAME_TARGET_HEADER}" PARENT_SCOPE)
endfunction()
