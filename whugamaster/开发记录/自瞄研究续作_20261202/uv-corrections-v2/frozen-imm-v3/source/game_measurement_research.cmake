# Fixed measurement-noise ablation only; not pixel covariance propagation.
guarded_replace(GAME_TARGET "#include \"tasks/auto_aim/target.hpp\""
  "#include \"tasks/auto_aim/target.hpp\"\n#include \"game_measurement_research.hpp\"" 1)
guarded_replace(GAME_TARGET [=[  constexpr double game_position_variance = 0.005 * 0.005;
  constexpr double game_normal_sigma = CV_PI / 180.0;]=] [=[  const double game_position_sigma = whuga::research::measurement_position_sigma();
  const double game_position_variance = game_position_sigma * game_position_sigma;
  const double game_normal_sigma = whuga::research::measurement_yaw_sigma();]=] 1)
