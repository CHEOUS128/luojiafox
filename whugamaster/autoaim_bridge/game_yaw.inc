  // Upright game panels can be visible beyond the old camera +/-70deg window.
  // Keep the PnP candidate and compare the entire *visible* hemisphere around
  // the actual viewing ray. Tracker provides temporal plate association.
  const Eigen::Vector3d relative = whuga::camera_relative_position(armor.xyz_in_world);
  const double ray = std::atan2(relative.y(), relative.x());
  const double raw = armor.ypr_in_world[0];
  double best_yaw = raw;
  double min_error = 1e100;
  auto consider = [&](double yaw) {
    yaw = tools::limit_rad(yaw);
    if (std::cos(tools::limit_rad(yaw - ray)) <= 0) return;
    const double error = armor_reprojection_error(armor, yaw, yaw - ray);
    if (std::isfinite(error) && error + 1e-6 < min_error) {
      min_error = error;
      best_yaw = yaw;
    }
  };
  consider(raw);
  if (min_error < .01) {
    armor.yaw_raw = raw;
    return;
  }
  for (int i = -179; i <= 179; ++i) consider(ray + i * CV_PI / 360.0);
  const double coarse = best_yaw;
  for (int i = -10; i <= 10; ++i) consider(coarse + i * CV_PI / 3600.0);
  if (!std::isfinite(min_error) || min_error == 1e100)
    throw std::runtime_error("No visible game panel pose");
  armor.yaw_raw = raw;
  armor.ypr_in_world[0] = best_yaw;
