guarded_replace(GAME_PLANNER "#include \"game_geometry.hpp\""
  "#include \"game_geometry.hpp\"\n#include \"game_plate_choice.hpp\"\n#include \"game_uv_research.hpp\"" 1)
guarded_replace(GAME_PLANNER [=[  for (auto & xyza : target.armor_xyza_list()) {
    auto dist = xyza.head<2>().norm();
    if (dist < min_dist) {
      min_dist = dist;
      xyz = xyza.head<3>();
      yaw = xyza[3];
    }
  }

  debug_xyza]=] [=[  const auto boards=target.armor_xyza_list();
  whuga::plate::Choice choice;
  choice.observed=target.last_id;
  if(whuga::plate::mode==whuga::plate::Mode::nearest) {
    // Preserve the original numerical baseline and tie ordering exactly.
    int index=0;
    for (const auto & xyza : boards) {
      auto dist = xyza.head<2>().norm();
      if (dist < min_dist) {
        min_dist = dist;xyz = xyza.head<3>();yaw = xyza[3];choice.board=index;
      }
      ++index;
    }
    if(choice.board>=0)choice.facing=whuga::plate::facing(boards.at(choice.board),whuga::uv::context.boardPitchRadians);
  } else {
    choice=whuga::plate::choose(boards,target.last_id,whuga::uv::context.boardPitchRadians);
    if(choice.board<0||choice.facing<=1e-6)throw std::runtime_error("No visible estimated plate");
    const auto & selected=boards.at(choice.board);xyz=selected.head<3>();yaw=selected[3];min_dist=selected.head<2>().norm();
  }
  whuga::plate::trace.lastAim=choice;

  debug_xyza]=] 1)
guarded_replace(GAME_PLANNER [=[  auto yaw_pitch = aim(target, bullet_speed);

  for (int i = 0; i < HORIZON; i++) {]=] [=[  auto yaw_pitch = aim(target, bullet_speed);
  auto current_choice=whuga::plate::trace.lastAim;

  for (int i = 0; i < HORIZON; i++) {]=] 1)
guarded_replace(GAME_PLANNER [=[    auto yaw_pitch_next = aim(target, bullet_speed);

    auto yaw_vel]=] [=[    auto yaw_pitch_next = aim(target, bullet_speed);
    whuga::plate::record_sample(i,current_choice);
    current_choice=whuga::plate::trace.lastAim;

    auto yaw_vel]=] 1)
guarded_replace(GAME_PLANNER "  return plan;" "  whuga::plate::complete_plan();\n  return plan;" 1)
