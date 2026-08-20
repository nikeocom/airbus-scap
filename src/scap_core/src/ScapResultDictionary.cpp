#include "scap/ScapResultDictionary.h"

#include "scap/Str.h"

#include <map>

namespace scap {
namespace {

using SectionDescriptions = std::map<int, std::string>;

const std::map<std::string, SectionDescriptions> &fallbackDescriptions()
{
    static const std::map<std::string, SectionDescriptions> descriptions = {
        {
            "CLIMIT",
            {
                {1, "Maximum take-off weight"},
                {2, "Code grouping slat flap positions"},
                {4, "V2/VS ratio associated with maximum take-off weight"},
                {5, "V2 takeoff safety speed IAS"},
                {6, "VR rotation speed IAS"},
                {7, "Minimum V1 decision speed IAS"},
                {8, "First limitation code associated with minimum V1"},
                {9, "Second limitation code associated with minimum V1"},
                {10, "Required takeoff run associated with minimum V1"},
                {11, "Required takeoff distance associated with minimum V1"},
                {12, "Required accelerate-stop distance associated with minimum V1"},
                {13, "Maximum V1 decision speed IAS"},
            },
        },
        {
            "CLIMIL",
            {
                {1, "Maximum landing weight"},
                {2, "Landing slat flap position"},
                {4, "Approach slat flap position"},
                {6, "Limitation code"},
                {7, "Weight limited by available landing distance"},
                {8, "Weight limited by approach climb condition"},
                {9, "Weight limited by landing climb condition"},
                {10, "Weight limited by tire speed"},
                {11, "Weight limited by brake energy"},
                {12, "Landing distance associated with maximum landing weight"},
                {13, "Required runway length associated with maximum landing weight"},
                {14, "Approach climb gradient associated with maximum landing weight"},
                {15, "Landing climb gradient associated with maximum landing weight"},
            },
        },
    };
    return descriptions;
}

std::string fallbackDescription(const std::string &section, int index)
{
    return str::mapValue(str::mapValue(fallbackDescriptions(), str::toUpper(section)), index);
}

} // namespace

std::vector<ScapResultField> ScapResultDictionary::describe(const ScapResult &result) const
{
    std::vector<ScapResultField> fields;
    for (const auto &[name, section] : result.sections) {
        (void)name;
        for (int i = 0; i < static_cast<int>(section.values.size()); ++i) {
            const int index = i + 1;
            const std::string xmlDescription = i < static_cast<int>(section.descriptions.size()) ? str::trim(section.descriptions.at(static_cast<std::size_t>(i))) : std::string();
            const std::string xmlUnit = i < static_cast<int>(section.units.size()) ? str::trim(section.units.at(static_cast<std::size_t>(i))) : std::string();
            fields.push_back({
                section.name,
                index,
                section.values.at(static_cast<std::size_t>(i)),
                xmlUnit,
                xmlDescription.empty() ? fallbackDescription(section.name, index) : xmlDescription,
            });
        }
    }
    return fields;
}

} // namespace scap
