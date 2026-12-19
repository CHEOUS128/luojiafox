namespace auto_aim {
MatchResult Target::uv_match(const Armor& armor) const {
  MatchResult best;
  whuga::activate_geometry(armor);
  const auto points=whuga::active_object_points();
  const double width=2.*points.at(0).y,height=2.*points.at(0).z;
  whuga::uv::Pixels z;
  for(int i=0;i<4;++i){z[2*i]=armor.points.at(i).x*whuga::uv::context.width/1280.;z[2*i+1]=armor.points.at(i).y*whuga::uv::context.height/1024.;}
  for(int id=0;id<armor_num_;++id){
    ++whuga::uv::stats.associations;
    const auto h=whuga::uv::project(ekf_.x,id,armor_num_,width,height,whuga::uv::context);
    const auto v=whuga::uv::innovation(z,h,ekf_.P,whuga::uv::config.sigmaPixels);
    if(!v.valid||v.nis>whuga::uv::config.gateNis||v.rmsPixels>whuga::uv::config.maxRmsPixels){++whuga::uv::stats.rejected;continue;}
    if(!best.valid||v.nis<best.score){best.valid=true;best.id=id;best.score=v.nis;}
  }
  return best;
}
bool Target::uv_update(const Armor& armor,const MatchResult& match) {
  if(!match.valid)return false;
  whuga::activate_geometry(armor);
  const auto points=whuga::active_object_points();
  const double width=2.*points.at(0).y,height=2.*points.at(0).z;
  whuga::uv::Pixels z;
  for(int i=0;i<4;++i){z[2*i]=armor.points.at(i).x*whuga::uv::context.width/1280.;z[2*i+1]=armor.points.at(i).y*whuga::uv::context.height/1024.;}
  const auto h=whuga::uv::project(ekf_.x,match.id,armor_num_,width,height,whuga::uv::context);
  const auto v=whuga::uv::innovation(z,h,ekf_.P,whuga::uv::config.sigmaPixels);
  if(!v.valid||v.nis>whuga::uv::config.gateNis||v.rmsPixels>whuga::uv::config.maxRmsPixels)return false;
  const auto updated=whuga::uv::correct(ekf_.x,ekf_.P,h,v,whuga::uv::config.sigmaPixels);
  if(!updated.valid)return false;
  ekf_.x=updated.x;ekf_.P=updated.P;
  // Retain the existing public geometric limits; no true vehicle radius is read.
  ekf_.x[8]=std::clamp(ekf_.x[8],R_MIN,R_MAX);
  ekf_.x[9]=std::clamp(ekf_.x[8]+ekf_.x[9],R_MIN,R_MAX)-ekf_.x[8];
  if(match.id!=0)jumped=true;
  is_switch_=match.id!=last_id;
  if(is_switch_){++switch_count_;last_switch_time_=t_;}
  last_id=match.id;++update_count_;recent_phase_jump_flag_=false;
  ekf_.prior_valid=true;ekf_.prior_dimensions=8;ekf_.prior_nis=v.nis;
  ekf_.prior_innovation=v.residual;ekf_.prior_innovation_covariance=v.S;
  ekf_.last_nis=v.nis;ekf_.data["nis"]=v.nis;
  // The old 4-D posterior threshold 0.711 is not valid for an 8-D pixel update.
  ekf_.recent_nis_failures.push_back(0);
  if(ekf_.recent_nis_failures.size()>ekf_.window_size)ekf_.recent_nis_failures.pop_front();
  ++whuga::uv::stats.updates;whuga::uv::stats.lastNis=v.nis;
  whuga::uv::stats.lastRmsPixels=v.rmsPixels;whuga::uv::stats.selectedEstimatedBoard=match.id;
  return true;
}
}
