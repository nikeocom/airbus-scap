#include "scap/Interpolation.h"

namespace scap {

namespace {

int lowerBracket(const std::vector<double> &axis, double query)
{
    if (axis.size() < 2 || query <= axis.front()) {
        return 0;
    }
    if (query >= axis.back()) {
        return static_cast<int>(axis.size()) - 2;
    }
    for (int i = 1; i < static_cast<int>(axis.size()); ++i) {
        if (query <= axis.at(static_cast<std::size_t>(i))) {
            return i - 1;
        }
    }
    return static_cast<int>(axis.size()) - 2;
}

double fraction(double lower, double upper, double query)
{
    if (upper == lower) {
        return 0.0;
    }
    if (query <= lower) {
        return 0.0;
    }
    if (query >= upper) {
        return 1.0;
    }
    return (query - lower) / (upper - lower);
}

} // namespace

double Interpolation::linear(const std::vector<double> &x, const std::vector<double> &y, double query)
{
    if (x.empty() || y.empty() || x.size() != y.size()) {
        return 0.0;
    }
    if (x.size() == 1 || query <= x.front()) {
        return y.front();
    }
    if (query >= x.back()) {
        return y.back();
    }

    for (std::size_t i = 1; i < x.size(); ++i) {
        if (query <= x.at(i)) {
            const double x0 = x.at(i - 1);
            const double x1 = x.at(i);
            const double y0 = y.at(i - 1);
            const double y1 = y.at(i);
            if (x1 == x0) {
                return y0;
            }
            const double t = (query - x0) / (x1 - x0);
            return y0 + t * (y1 - y0);
        }
    }
    return y.back();
}

double Interpolation::bilinear(const std::vector<double> &x,
                               const std::vector<double> &y,
                               const std::vector<double> &values,
                               double queryX,
                               double queryY)
{
    if (x.size() < 2 || y.size() < 2 || values.size() != x.size() * y.size()) {
        return 0.0;
    }

    const int x0Index = lowerBracket(x, queryX);
    const int y0Index = lowerBracket(y, queryY);
    const int x1Index = x0Index + 1;
    const int y1Index = y0Index + 1;

    const double tx = fraction(x.at(static_cast<std::size_t>(x0Index)), x.at(static_cast<std::size_t>(x1Index)), queryX);
    const double ty = fraction(y.at(static_cast<std::size_t>(y0Index)), y.at(static_cast<std::size_t>(y1Index)), queryY);

    const auto at = [&values, &x](int xIndex, int yIndex) {
        return values.at(static_cast<std::size_t>(yIndex) * x.size() + static_cast<std::size_t>(xIndex));
    };
    const double v00 = at(x0Index, y0Index);
    const double v10 = at(x1Index, y0Index);
    const double v01 = at(x0Index, y1Index);
    const double v11 = at(x1Index, y1Index);

    const double lower = v00 + tx * (v10 - v00);
    const double upper = v01 + tx * (v11 - v01);
    return lower + ty * (upper - lower);
}

} // namespace scap
