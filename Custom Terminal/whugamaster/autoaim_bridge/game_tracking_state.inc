double Tracker::last_match_age() const
{
  return game_has_match_ ? tools::delta_time(last_timestamp_, game_last_seen_)
                         : std::numeric_limits<double>::infinity();
}

void Tracker::state_machine(bool found)
{
  const auto now = last_timestamp_;
  game_matched_this_frame_ = found;
  if (found) game_has_match_ = true;
  if (state_ == "lost" || state_ == "switching") {
    if (!found) { state_ = "lost"; return; }
    state_ = "detecting";
    detect_count_ = 1;
    game_first_detection_ = game_last_seen_ = now;
    return;
  }
  if (state_ == "detecting") {
    if (!found) { detect_count_ = 0; state_ = "lost"; return; }
    ++detect_count_;
    game_last_seen_ = now;
    if (detect_count_ >= 3 &&
        tools::delta_time(now, game_first_detection_) + 1e-9 >= game_confirm_seconds_)
      state_ = "tracking";
    return;
  }
  if (found) {
    game_last_seen_ = now;
    state_ = "tracking";
    return;
  }
  // Age is measured from the last actual observation, not from the first miss.
  // This gives the same retention time at 12, 60, 100 ms and irregular cadence.
  state_ = tools::delta_time(now, game_last_seen_) > game_loss_grace_seconds_ + 1e-9
             ? "lost" : "temp_lost";
}
