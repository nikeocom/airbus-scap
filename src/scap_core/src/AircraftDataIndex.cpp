#include "scap/AircraftDataIndex.h"

#include "scap/Interpolation.h"
#include "scap/Str.h"

namespace scap {

namespace {

bool isWholeCount(double value)
{
    const int count = static_cast<int>(value);
    return count > 0 && static_cast<double>(count) == value;
}

std::vector<double> uniformAxis(double minimum, double maximum, int count)
{
    std::vector<double> axis;
    if (count <= 0) {
        return axis;
    }
    axis.reserve(static_cast<std::size_t>(count));
    const double step = count == 1 ? 0.0 : (maximum - minimum) / static_cast<double>(count - 1);
    for (int i = 0; i < count; ++i) {
        axis.push_back(minimum + step * static_cast<double>(i));
    }
    return axis;
}

bool extractCountedCurve(const std::vector<double> &rawValues, std::vector<double> &x, std::vector<double> &y)
{
    if (rawValues.empty() || !isWholeCount(rawValues.front())) {
        return false;
    }

    const int count = static_cast<int>(rawValues.front());
    if (static_cast<int>(rawValues.size()) != 1 + count * 2) {
        return false;
    }

    x = str::mid(rawValues, 1, count);
    y = str::mid(rawValues, 1 + count, count);
    return true;
}

bool extractCountedSurface(const std::vector<double> &rawValues, std::vector<double> &x, std::vector<double> &y, std::vector<double> &values)
{
    if (rawValues.size() < 5 || !isWholeCount(rawValues.front())) {
        return false;
    }

    const int xCount = static_cast<int>(rawValues.front());
    const int yCountIndex = 1 + xCount;
    if (xCount < 2 || yCountIndex >= static_cast<int>(rawValues.size()) || !isWholeCount(rawValues.at(static_cast<std::size_t>(yCountIndex)))) {
        return false;
    }

    const int yCount = static_cast<int>(rawValues.at(static_cast<std::size_t>(yCountIndex)));
    const int valuesOffset = yCountIndex + 1 + yCount;
    if (yCount < 2 || static_cast<int>(rawValues.size()) != valuesOffset + xCount * yCount) {
        return false;
    }

    x = str::mid(rawValues, 1, xCount);
    y = str::mid(rawValues, yCountIndex + 1, yCount);
    values = str::mid(rawValues, valuesOffset, xCount * yCount);
    return true;
}

} // namespace

AircraftDataIndex::AircraftDataIndex(const AircraftDatabaseDetails &details)
    : m_details(details)
{
    for (int i = 0; i < static_cast<int>(details.labels.size()); ++i) {
        m_labelByName[str::toUpper(details.labels.at(static_cast<std::size_t>(i)).name)] = i;
    }
}

const AircraftLabelRecord *AircraftDataIndex::findLabel(const std::string &name) const
{
    const auto it = m_labelByName.find(str::toUpper(name));
    if (it == m_labelByName.end()) {
        return nullptr;
    }
    return &m_details.labels.at(static_cast<std::size_t>(it->second));
}

bool AircraftDataIndex::scalarValue(const std::string &name, double *value) const
{
    const AircraftLabelRecord *label = findLabel(name);
    if (label == nullptr || label->numericValues.empty() || value == nullptr) {
        return false;
    }
    *value = label->numericValues.front();
    return true;
}

std::vector<AircraftAxisRecord> AircraftDataIndex::axes(const std::string &name) const
{
    const AircraftLabelRecord *label = findLabel(name);
    return label == nullptr ? std::vector<AircraftAxisRecord>{} : label->axes;
}

std::vector<double> AircraftDataIndex::tableValues(const std::string &name) const
{
    const AircraftLabelRecord *label = findLabel(name);
    return label == nullptr ? std::vector<double>{} : label->tableValues;
}

bool AircraftDataIndex::interpolate1D(const std::string &name, double query, double *value) const
{
    const AircraftLabelRecord *label = findLabel(name);
    if (label == nullptr || value == nullptr || label->tableValues.empty()) {
        return false;
    }

    std::vector<double> x;
    std::vector<double> y;
    if (extractCountedCurve(label->tableValues, x, y)) {
        *value = Interpolation::linear(x, y, query);
        return true;
    }

    if (label->axes.size() != 1 || label->tableValues.size() < 2) {
        return false;
    }

    const AircraftAxisRecord axis = label->axes.front();
    const int count = static_cast<int>(label->tableValues.size());
    x = uniformAxis(axis.minimum, axis.maximum, count);
    *value = Interpolation::linear(x, label->tableValues, query);
    return true;
}

bool AircraftDataIndex::interpolate2D(const std::string &name, double queryX, double queryY, double *value) const
{
    const AircraftLabelRecord *label = findLabel(name);
    if (label == nullptr || value == nullptr || label->tableValues.empty()) {
        return false;
    }

    std::vector<double> x;
    std::vector<double> y;
    std::vector<double> values;
    if (!extractCountedSurface(label->tableValues, x, y, values)) {
        return false;
    }

    *value = Interpolation::bilinear(x, y, values, queryX, queryY);
    return true;
}

} // namespace scap
