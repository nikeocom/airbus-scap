#pragma once

#include "scap/DataFormatParser.h"

#include <string>
#include <unordered_map>

namespace scap {

class AircraftDataIndex {
public:
    explicit AircraftDataIndex(const AircraftDatabaseDetails &details);

    const AircraftLabelRecord *findLabel(const std::string &name) const;
    bool scalarValue(const std::string &name, double *value) const;
    std::vector<AircraftAxisRecord> axes(const std::string &name) const;
    std::vector<double> tableValues(const std::string &name) const;
    bool interpolate1D(const std::string &name, double query, double *value) const;
    bool interpolate2D(const std::string &name, double queryX, double queryY, double *value) const;

private:
    const AircraftDatabaseDetails &m_details;
    std::unordered_map<std::string, int> m_labelByName;
};

} // namespace scap
