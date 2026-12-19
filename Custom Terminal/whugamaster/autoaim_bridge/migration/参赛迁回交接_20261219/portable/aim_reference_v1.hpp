#pragma once
// Display-only aim-reference-v1, copied as a formula contract, not hit probability.
// Does not access engine state, hardware, transport, tracker or firing decisions.
#include <array>
#include <algorithm>
#include <cmath>
#include <optional>

namespace aim_reference_v1 {
inline constexpr const char* score_kind = "aim-reference-v1";
struct Score { double score01, e, m, phi; };
// Same eight-feature order as whugamaster/web/aim-quality.js.
// future_seconds ALREADY includes age at the upstream basis calculation.
// extra_age_seconds is only the remaining, not-yet-compensated age.
inline std::optional<Score> from_features(const std::array<double,8>& f,
                                         double future_seconds,
                                         double extra_age_seconds = 0) {
    for (double x : f) if (!std::isfinite(x)) return std::nullopt;
    if (!std::isfinite(future_seconds) || future_seconds < 0 ||
        !std::isfinite(extra_age_seconds) || extra_age_seconds < 0 ||
        f[3] < 0 || f[3] + extra_age_seconds > .2 ||
        f[1] < 0 || f[2] < 0 || f[6] < 0) return std::nullopt;
    const double e = std::max(0.,std::hypot(f[1],f[2])-.05)/.95;
    const double m = f[6];
    const double phi = std::abs(f[7])*(future_seconds+extra_age_seconds);
    if (!std::isfinite(e) || !std::isfinite(m) || !std::isfinite(phi)) return std::nullopt;
    return Score{1./(1.+.5*e*e+.02*m*m+.4*phi*phi),e,m,phi};
}
struct ViewBasis {
    std::array<double,8> features{};
    double reference_yaw=0, reference_pitch=0, reference_yaw_rate=0, reference_pitch_rate=0;
    double distance=0, panel_width=0, panel_height=0, future_seconds=0;
};
// Same reference geometry re-evaluation as JS evaluate(), excluding the rejected
// statistical calibration path. Domain/version/seat/frame/lifecycle checks are
// mandatory in the caller; this function alone does not authorize UI display.
inline std::optional<Score> evaluate(ViewBasis b, double view_yaw,
                                     double view_pitch, double extra_age_seconds) {
    if (!std::isfinite(view_yaw) || !std::isfinite(view_pitch) ||
        !std::isfinite(b.reference_yaw) || !std::isfinite(b.reference_pitch) ||
        !std::isfinite(b.reference_yaw_rate) || !std::isfinite(b.reference_pitch_rate) ||
        !std::isfinite(b.distance) || b.distance<=0 ||
        !std::isfinite(b.panel_width) || b.panel_width<=0 ||
        !std::isfinite(b.panel_height) || b.panel_height<=0 ||
        !std::isfinite(extra_age_seconds) || extra_age_seconds<0) return std::nullopt;
    const double extra=std::min(extra_age_seconds,.12);
    const double reference_yaw=b.reference_yaw+b.reference_yaw_rate*extra;
    const double reference_pitch=b.reference_pitch+b.reference_pitch_rate*extra;
    const double raw=view_yaw-reference_yaw;
    const double dyaw=std::atan2(std::sin(raw),std::cos(raw));
    const double dpitch=view_pitch-reference_pitch;
    const double half_pi=1.57079632679489661923;
    if (std::abs(dyaw)>=half_pi || std::abs(dpitch)>=half_pi) return std::nullopt;
    b.features[1]=std::abs(std::tan(dyaw))*b.distance/(b.panel_width/2.);
    b.features[2]=std::abs(std::tan(dpitch))*b.distance/(b.panel_height/2.);
    return from_features(b.features,b.future_seconds,extra_age_seconds);
}
} // namespace aim_reference_v1
