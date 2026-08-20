#pragma once

#include <vector>

namespace scap {

class Interpolation {
public:
    static double linear(const std::vector<double> &x, const std::vector<double> &y, double query);
    static double bilinear(const std::vector<double> &x,
                           const std::vector<double> &y,
                           const std::vector<double> &values,
                           double queryX,
                           double queryY);
};

} // namespace scap
