#include <Eigen/Dense>
#include <cassert>
#include <cmath>
#include <iostream>
#include "game_intercept.hpp"

int main() {
  int checks = 0;
  auto require = [&](bool value) { ++checks; if (!value) throw std::runtime_error("intercept model assertion failed"); };
  double maximum_residual = 0;
  for (double distance : {3., 5., 8., 12.}) {
    for (double radial : {-4., -2., 0., 2., 4.}) {
      for (double lateral : {-2., 0., 2.}) {
        const Eigen::Vector3d base(distance, 0, .2), velocity(radial, lateral, 0);
        const tools::Trajectory first(22., distance, base.z());
        int evaluations = 0;
        const auto result = whuga::research::solve_intercept(first.fly_time, 22.,
          [&](double t) -> Eigen::Vector3d { ++evaluations; return base + velocity * t; });
        require(result.iterations == evaluations && evaluations <= 5);
        // High radial speed can legitimately exhaust this deliberately small
        // budget. Never convert that result into "converged".
        if (result.converged) {
          const Eigen::Vector3d p = base + velocity * result.seconds;
          const tools::Trajectory final_arc(22., p.head<2>().norm(), p.z());
          const double residual = std::abs(final_arc.fly_time - result.seconds);
          require(residual <= 1e-4);
          maximum_residual = std::max(maximum_residual, residual);
          if (radial == 0 && lateral == 0) require(result.iterations == 1);
        } else require(std::string(result.reason) == "iteration_limit");
      }
    }
  }
  auto nan = whuga::research::solve_intercept(.2, 22., [](double) -> Eigen::Vector3d {
    return {std::numeric_limits<double>::quiet_NaN(), 0, 0};
  });
  require(!nan.converged && std::string(nan.reason) == "invalid_estimated_board");
  auto unreachable = whuga::research::solve_intercept(.2, 22., [](double) -> Eigen::Vector3d {
    return {1000, 0, 0};
  });
  require(!unreachable.converged && std::string(unreachable.reason) == "ballistic_unsolvable");
  // A divergent causal model must respect the budget and expose failure.
  auto divergent = whuga::research::solve_intercept(.2, 22., [](double t) -> Eigen::Vector3d {
    return {5 + 30 * t, 0, 0};
  });
  require(!divergent.converged && divergent.iterations <= 5);
  auto invalid = whuga::research::solve_intercept(-1, 22., [](double) -> Eigen::Vector3d { return {5,0,0}; });
  require(!invalid.converged && invalid.iterations == 0);
  std::cout << "{\"test\":\"bounded-intercept-model\",\"passed\":true,\"checks\":" << checks
            << ",\"maxConvergedResidualSeconds\":" << maximum_residual << "}\n";
}
