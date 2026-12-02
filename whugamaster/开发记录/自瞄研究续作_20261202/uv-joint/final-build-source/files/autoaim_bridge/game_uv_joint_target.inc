namespace auto_aim {
bool Target::uv_joint_update(const std::list<Armor>& armors) {
  std::vector<whuga::uvjoint::Observation> observations;
  for(const auto& armor:armors){
    if(armor.name!=name||armor.type!=armor_type||armor.points.size()!=4)continue;
    whuga::activate_geometry(armor);
    const auto points=whuga::active_object_points();
    whuga::uvjoint::Observation z;
    z.width=2.*points.at(0).y;z.height=2.*points.at(0).z;
    for(int i=0;i<4;i++){
      z.pixels[2*i]=armor.points[i].x*whuga::uv::context.width/1280.;
      z.pixels[2*i+1]=armor.points[i].y*whuga::uv::context.height/1024.;
    }
    observations.push_back(z);
  }
  const auto corrected=whuga::uvjoint::observe(ekf_.x,ekf_.P,observations,armor_num_,
    whuga::uv::context,whuga::uv::config.sigmaPixels,whuga::uv::config.gateNis,
    whuga::uv::config.maxRmsPixels,whuga::uvjoint::config);
  whuga::uvjoint::stats=corrected.diagnostic;
  whuga::uv::stats.associations+=corrected.diagnostic.hypotheses;
  whuga::uv::stats.rejected+=corrected.diagnostic.rejected;
  if(!corrected.valid)return false;
  ekf_.x=corrected.update.x;ekf_.P=corrected.update.P;
  // Existing public radius range remains; the Schmidt correction itself does
  // not replace the prior radius/height with known or scored geometry.
  ekf_.x[8]=std::clamp(ekf_.x[8],R_MIN,R_MAX);
  ekf_.x[9]=std::clamp(ekf_.x[8]+ekf_.x[9],R_MIN,R_MAX)-ekf_.x[8];
  const auto selected=std::min_element(corrected.matches.begin(),corrected.matches.end(),
    [](const auto& a,const auto& b){return a.cost<b.cost;});
  const int id=selected->id;
  if(id!=0)jumped=true;
  is_switch_=id!=last_id;
  if(is_switch_){++switch_count_;last_switch_time_=t_;}
  last_id=id;++update_count_;recent_phase_jump_flag_=false;
  ekf_.prior_valid=true;ekf_.prior_dimensions=corrected.diagnostic.dimensions;
  ekf_.prior_nis=corrected.diagnostic.nis;
  ekf_.prior_innovation=corrected.residual;ekf_.prior_innovation_covariance=corrected.S;
  ekf_.last_nis=corrected.diagnostic.nis;ekf_.data["nis"]=corrected.diagnostic.nis;
  ekf_.recent_nis_failures.push_back(0);
  if(ekf_.recent_nis_failures.size()>ekf_.window_size)ekf_.recent_nis_failures.pop_front();
  ++whuga::uv::stats.updates;
  whuga::uv::stats.lastNis=corrected.diagnostic.nis;
  whuga::uv::stats.lastRmsPixels=corrected.diagnostic.rmsPixels;
  whuga::uv::stats.selectedEstimatedBoard=id;
  return true;
}
} // namespace auto_aim
