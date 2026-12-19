guarded_replace(GAME_PLANNER "#include \"game_geometry.hpp\"" "#include \"game_geometry.hpp\"\n#include \"planner_candidate.hpp\"" 1)
guarded_replace(GAME_PLANNER [=[  for (auto & xyza : target.armor_xyza_list()) {
    auto dist = xyza.head<2>().norm();
    if (dist < min_dist) {
      min_dist = dist;
      xyz = xyza.head<3>();
      yaw = xyza[3];
    }
  }]=] [=[  const auto boards=target.armor_xyza_list();
  const int selected=whuga::planner_candidate::choose(boards);
  if(selected<0)throw std::runtime_error("No estimated armor");
  const auto& xyza=boards.at(selected);
  min_dist=xyza.head<2>().norm();xyz=xyza.head<3>();yaw=xyza[3];]=] 1)
guarded_replace(GAME_PLANNER "  target.predict(-DT * (HALF_HORIZON + 1));" "  whuga::planner_candidate::start_samples();\n  target.predict(-DT * (HALF_HORIZON + 1));" 1)
guarded_replace(GAME_PLANNER [=[  auto yaw_pitch = aim(target, bullet_speed);

  for (int i = 0; i < HORIZON; i++) {]=] [=[  auto yaw_pitch = aim(target, bullet_speed);
  int current_board=whuga::planner_candidate::currentBoard;
  for (int i = 0; i < HORIZON; i++) {]=] 1)
guarded_replace(GAME_PLANNER [=[    auto yaw_pitch_next = aim(target, bullet_speed);

    auto yaw_vel]=] [=[    auto yaw_pitch_next = aim(target, bullet_speed);
    whuga::planner_candidate::record(i,current_board);
    current_board=whuga::planner_candidate::currentBoard;
    auto yaw_vel]=] 1)
guarded_replace(GAME_PLANNER "  return plan;" [=[  if(whuga::planner_candidate::direct) {
    plan.yaw=plan.target_yaw;plan.pitch=plan.target_pitch;
    plan.yaw_vel=plan.target_yaw_vel;plan.pitch_vel=plan.target_pitch_vel;
  }
  for(int j=0;j<41;++j) {
    const int i=HALF_HORIZON+j;
    const bool raw=whuga::planner_candidate::direct;
    const float yaw=tools::limit_rad((raw?traj(0,i):yaw_solver_->work->x(0,i))+yaw0);
    const float pitch=raw?traj(2,i):pitch_solver_->work->x(0,i);
    const float rateY=raw?traj(1,i):yaw_solver_->work->x(1,i);
    const float rateP=raw?traj(3,i):pitch_solver_->work->x(1,i);
    whuga::planner_candidate::samples.at(j)={-yaw,-pitch,-rateY,-rateP};
  }
  whuga::planner_candidate::complete();
  return plan;]=] 1)
