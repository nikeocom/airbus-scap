#include "scap/ScapInputDictionary.h"

#include "scap/Str.h"

namespace scap {
namespace {

struct StaticFieldMapping {
    const char *block;
    int index;
    const char *mnemonic;
    const char *description;
};

const StaticFieldMapping kTakeoffMappings[] = {
    {"POPT", 3, "V1VRMN", "V1/VR minimum"},
    {"POPT", 4, "V1VRMX", "V1/VR maximum"},
    {"POPT", 8, "V2VSMN", "V2/VS fixed or minimum ratio"},
    {"POPT", 9, "RESCHE", "Screen height (TOD)"},
    {"POPT", 10, "INDOBS", "Obstacle clearance (15/35 ft)"},
    {"POPT", 24, "AIWEMX", "Maximum computation weight"},
    {"POPT", 28, "V2VSMN", "V2/VS minimum"},
    {"POPT", 29, "V2VSMX", "V2/VS maximum"},
    {"CONF", 1, "AICFGT", "Takeoff configuration"},
    {"CONF", 4, "ENACON", "Air conditioning"},
    {"CONF", 5, "ENAICE", "Anti ice"},
    {"CONF", 6, "SPOILE", "Ground spoilers"},
    {"CONF", 8, "ENREVC", "Thrust reverse credit"},
    {"CONF", 27, "SCTACH", "Tachometer"},
    {"XMET", 1, "ATTEMP", "Temperature"},
    {"XMET", 2, "ATWINX", "Headwind"},
    {"XMET", 5, "ATPQNH", "Altitude reference value"},
    {"RWYD", 1, "ATPRAL", "Airport elevation"},
    {"RWYD", 6, "RUSLOP", "Runway slope"},
    {"RWYD", 8, "RUSTAT", "Runway state"},
};

const StaticFieldMapping kLandingMappings[] = {
    {"POPTL", 2, "LASTAT", "Runway state"},
    {"POPTL", 3, "LACODP", "Depth of contaminant"},
    {"POPTL", 9, "AIWELA", "Maximum computational landing weight"},
    {"POPTL", 13, "PEKREF", "Reference speed option"},
    {"POPTL", 16, "LANDGR", "Landing gradient"},
    {"CONFL", 1, "LANDCF", "Landing configuration"},
    {"CONFL", 6, "LAACON", "Air conditioning"},
    {"CONFL", 7, "LAAICE", "Anti ice"},
    {"CONFL", 8, "LASPLR", "Ground spoilers"},
    {"CONFL", 11, "LAREVC", "Thrust reverse credit"},
    {"CONFL", 13, "LAENGI", "Ground idle"},
    {"CONFL", 24, "LABKCO", "Brakes configuration"},
    {"CONFL", 27, "LATACH", "Wheel tachometers"},
    {"XMETL", 1, "LATEMP", "Temperature"},
    {"XMETL", 2, "ATWINX", "Wind"},
    {"XMETL", 5, "ATPQNH", "QNH"},
    {"RWYDL", 1, "ATPRAL", "Airport elevation"},
    {"RWYDL", 2, "RELOGR", "Landing distance available"},
    {"RWYDL", 3, "LASLOP", "Runway slope"},
    {"RWYDL", 5, "RUAPTY", "Airport selection"},
};

ScapInputField makeField(const StaticFieldMapping &mapping,
                         const ScapCase &scapCase,
                         const LimHeader *lim)
{
    ScapInputField field;
    field.block = mapping.block;
    field.index = mapping.index;
    field.mnemonic = mapping.mnemonic;
    field.description = mapping.description;

    const NumericBlock block = str::mapValue(scapCase.numericBlocks, field.block);
    const auto valueIt = block.find(field.index);
    if (valueIt != block.end()) {
        field.hasValue = true;
        field.value = valueIt->second;
    }

    if (lim != nullptr) {
        const auto defIt = lim->labelDefinitions.find(field.mnemonic);
        if (defIt != lim->labelDefinitions.end()) {
            const LimLabelDefinition &definition = defIt->second;
            field.labelCode = definition.labelCode;
            field.limDescription = definition.description;
            field.fieldType = definition.fieldType;
            field.enumValues = definition.enumValues;
            field.numericRanges = definition.numericRanges;
        }
    }

    return field;
}

} // namespace

std::vector<ScapInputField> ScapInputDictionary::build(const ScapCase &scapCase, const LimHeader *lim) const
{
    std::vector<ScapInputField> fields;
    if (scapCase.type == CaseType::Takeoff) {
        for (const StaticFieldMapping &mapping : kTakeoffMappings) {
            fields.push_back(makeField(mapping, scapCase, lim));
        }
    } else if (scapCase.type == CaseType::Landing) {
        for (const StaticFieldMapping &mapping : kLandingMappings) {
            fields.push_back(makeField(mapping, scapCase, lim));
        }
    }
    return fields;
}

} // namespace scap
