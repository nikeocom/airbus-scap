#include "scap/ConfigValidator.h"

#include "scap/Str.h"

namespace scap {

std::vector<Diagnostic> ConfigValidator::validate(const ScapConfig &config) const
{
    std::vector<Diagnostic> diagnostics;

    if (config.productFamily != "OCTOPUS") {
        diagnostics.push_back({Diagnostic::Severity::Error,
                               "Unsupported PRODUCT_FAMILY: " + config.productFamily,
                               {},
                               0});
    }

    if (config.productVersion != "38.0.0") {
        diagnostics.push_back({Diagnostic::Severity::Warning,
                               "Unexpected PRODUCT_VERSION: " + config.productVersion,
                               {},
                               0});
    }

    for (const ErrorPackage &package : config.errorPackages) {
        if (package.declaredErrorCount != static_cast<int>(package.errors.size())) {
            diagnostics.push_back({Diagnostic::Severity::Warning,
                                   "Package " + package.name + " declares " + str::number(package.declaredErrorCount)
                                       + " errors but parser found " + str::number(static_cast<int>(package.errors.size())),
                                   {},
                                   0});
        }
    }

    for (const LimitRule &limit : config.limits) {
        if (limit.minimum > limit.maximum) {
            diagnostics.push_back({Diagnostic::Severity::Error,
                                   "Limit " + str::number(limit.id) + " has inverted range ["
                                       + str::numberG(limit.minimum, 12) + ".." + str::numberG(limit.maximum, 12) + "]",
                                   {},
                                   0});
        }
    }

    if (config.octocnf.standardInputUnit == 0 || config.octocnf.standardOutputUnit == 0) {
        diagnostics.push_back({Diagnostic::Severity::Warning,
                               "OCTOCNF standard logical units are missing",
                               {},
                               0});
    }

    return diagnostics;
}

} // namespace scap
