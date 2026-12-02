  if (whuga::research::observation_config.boundedYaw) {
    const double raw = armor.ypr_in_world[0];
    armor.yaw_raw = raw;
    armor.ypr_in_world[0] = whuga::research::bounded_yaw_search(armor,
      [&](double yaw,double inclined){return armor_reprojection_error(armor,yaw,inclined);});
    return;
  }
