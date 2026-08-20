#pragma once

#include "scap/GoldenComparator.h"
#include "scap/ScapTypes.h"

#include <string>
#include <vector>

namespace scap {

struct GoldenFixture {
    std::string inputPath;
    std::string expectedOutputPath;
};

struct GoldenFixtureResult {
    GoldenFixture fixture;
    ComparisonResult comparison;
    std::vector<Diagnostic> diagnostics;
    bool ok = false;
};

class GoldenHarness {
public:
    std::vector<GoldenFixture> discoverFixtures(const std::string &rootDirectory) const;
    std::vector<GoldenFixtureResult> runFixtures(const std::vector<GoldenFixture> &fixtures) const;
};

} // namespace scap
