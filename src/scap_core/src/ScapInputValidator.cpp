#include "scap/ScapInputValidator.h"

#include "scap/Str.h"

namespace scap {
namespace {

bool isInsideAnyRange(const ScapInputField &field)
{
    if (field.numericRanges.empty()) {
        return true;
    }

    for (const LimNumericRange &range : field.numericRanges) {
        if (field.value >= range.minimum && field.value <= range.maximum) {
            return true;
        }
    }
    return false;
}

} // namespace

std::vector<Diagnostic> ScapInputValidator::validate(const std::vector<ScapInputField> &fields) const
{
    std::vector<Diagnostic> diagnostics;
    for (const ScapInputField &field : fields) {
        if (!field.hasValue || field.numericRanges.empty() || isSentinel(field.value)) {
            continue;
        }

        if (!isInsideAnyRange(field)) {
            const LimNumericRange firstRange = field.numericRanges.front();
            diagnostics.push_back({
                Diagnostic::Severity::Warning,
                field.block + "(" + str::number(field.index) + ") value " + str::numberG(field.value, 12)
                    + " is outside " + field.mnemonic + " [" + str::numberG(firstRange.minimum, 12)
                    + ".." + str::numberG(firstRange.maximum, 12) + "]",
                {},
                0,
            });
        }
    }
    return diagnostics;
}

} // namespace scap
