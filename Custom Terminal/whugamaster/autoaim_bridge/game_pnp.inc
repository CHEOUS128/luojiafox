  // IPPE can return non-finite vectors for an exactly frontal four-point plane.
  // A visible game panel must not poison all later tracking through that result.
  auto finite_pose = [&]() {
    for (int i = 0; i < 3; ++i)
      if (!std::isfinite(rvec[i]) || !std::isfinite(tvec[i])) return false;
    return tvec[2] > 1e-6;
  };
  bool solved = false;
  try {
    solved = cv::solvePnP(object_points, armor.points, camera_matrix_, distort_coeffs_,
                         rvec, tvec, false, cv::SOLVEPNP_IPPE);
  } catch (const cv::Exception &) { }
  if (!solved || !finite_pose()) {
    rvec = cv::Vec3d(0, 0, 0); tvec = cv::Vec3d(0, 0, 0);
    solved = cv::solvePnP(object_points, armor.points, camera_matrix_, distort_coeffs_,
                         rvec, tvec, false, cv::SOLVEPNP_ITERATIVE);
  }
  if (!solved || !finite_pose()) throw std::runtime_error("No finite front-facing game panel pose");
