"""Generate opt-in algorithm-only candidate patch; never writes the original tree."""
from pathlib import Path
import difflib

root=Path(__file__).resolve().parent.parent
upstream=root/'vendor'/'luojiafox_autoaim'
changes={}
def read(name):
    return (upstream/name).read_text(encoding='utf-8-sig').replace('\r\n','\n')
header='tools/extended_kalman_filter.hpp'
text=read(header).replace('  double last_nis;', '''  double last_nis;
  double prior_nis = 0;
  int prior_dimensions = 0;
  bool prior_valid = false;
  Eigen::VectorXd prior_innovation;
  Eigen::MatrixXd prior_innovation_covariance;''')
changes[header]=text
cpp='tools/extended_kalman_filter.cpp'
text=read(cpp).replace('  Eigen::VectorXd x_prior = x;', '''  Eigen::VectorXd x_prior = x;
  prior_innovation = z_subtract(z, h(x));
  prior_innovation_covariance = H * P * H.transpose() + R;
  const auto decomposition = prior_innovation_covariance.ldlt();
  prior_valid = prior_innovation.allFinite() && prior_innovation_covariance.allFinite() &&
    decomposition.info() == Eigen::Success && decomposition.isPositive();
  prior_dimensions = static_cast<int>(z.size());
  prior_nis = prior_valid ? prior_innovation.dot(decomposition.solve(prior_innovation)) : 0;
  prior_valid = prior_valid && std::isfinite(prior_nis) && prior_nis >= 0;''')
changes[cpp]=text
header='tasks/auto_aim/target.hpp'
text=read(header).replace('  int armor_num_ = 4;', '  double adaptive_q_scale_ = 1;\n  double adaptive_observation_dt_ = 0;\n  int armor_num_ = 4;')
changes[header]=text
cpp='tasks/auto_aim/target.cpp'
text=read(cpp).replace('#include "target.hpp"','#include "target.hpp"\n#include "tools/adaptive_process_noise.hpp"')
text=text.replace('  auto dt = tools::delta_time(t, t_);','  auto dt = tools::delta_time(t, t_);\n  adaptive_observation_dt_ = dt;')
text=text.replace('  auto a = dt * dt * dt * dt / 4;', '  if (name != ArmorName::outpost) v1 *= adaptive_q_scale_;\n  auto a = dt * dt * dt * dt / 4;')
text=text.replace('  ekf_.update(z, H, R, h, z_subtract);','''  ekf_.update(z, H, R, h, z_subtract);
  adaptive_q_scale_ = (is_switch_ || phase_jump) ? 1 :
    whuga::adapt_process_scale(adaptive_q_scale_,ekf_.prior_valid ? ekf_.prior_nis : 0,
      ekf_.prior_dimensions,adaptive_observation_dt_);''')
changes[cpp]=text
new_header='tools/adaptive_process_noise.hpp'
changes[new_header]=(root/'game_adaptive.hpp').read_text(encoding='utf-8')
patch=[]
for name,after in changes.items():
    before=read(name) if (upstream/name).exists() else ''
    patch.extend(difflib.unified_diff(before.splitlines(keepends=True),after.splitlines(keepends=True),
       fromfile='a/'+name if before else '/dev/null',tofile='b/'+name))
destination=root/'migration'/'innovation-adaptive-candidate.patch'
destination.parent.mkdir(exist_ok=True)
destination.write_text(''.join(patch),encoding='utf-8',newline='\n')
print(f'Candidate patch written: {destination}; {len(changes)} files; original tree unchanged')
