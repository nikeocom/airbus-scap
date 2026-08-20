#include "scap/DataFormatParser.h"

#include "scap/Str.h"

#include <algorithm>
#include <cctype>
#include <regex>

namespace scap {
namespace {

std::string cleanPaddedField(const std::string &value)
{
    return str::trim(str::remove(value, '$'));
}

// NOTE: this used to normalize "\r\n" -> "\n" via repeated std::string::replace()
// calls, which is O(n^2) because each in-place replace() shifts the remainder of
// the string left by one byte (a Windows-style multi-megabyte .pre file has
// hundreds of thousands of such line endings). Splitting on '\n' directly and
// trimming a trailing '\r' from each line is a single linear pass instead.
std::vector<std::string> linesFromPayload(const std::string &payload)
{
    std::vector<std::string> lines = str::split(payload, '\n', false);
    for (std::string &line : lines) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
    }
    return lines;
}

int valueAfterKeyword(const std::vector<std::string> &lines, const std::string &keyword)
{
    for (const std::string &line : lines) {
        const std::string trimmed = str::trim(line);
        if (str::startsWith(trimmed, keyword, true)) {
            bool ok = false;
            const int value = str::toInt(str::trim(trimmed.substr(keyword.size())), &ok);
            return ok ? value : 0;
        }
    }
    return 0;
}

std::string firstToken(const std::string &line)
{
    return str::section(line, 0, 0);
}

std::vector<int> integersFromLine(const std::string &line)
{
    std::vector<int> values;
    static const std::regex integerPattern(R"(\b\d+\b)");
    for (auto it = std::sregex_iterator(line.begin(), line.end(), integerPattern); it != std::sregex_iterator(); ++it) {
        values.push_back(str::toInt(it->str(0)));
    }
    return values;
}

std::vector<double> doublesFromLine(const std::string &line)
{
    std::vector<double> values;
    static const std::regex numberPattern(R"([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)");
    for (auto it = std::sregex_iterator(line.begin(), line.end(), numberPattern); it != std::sregex_iterator(); ++it) {
        bool ok = false;
        const double value = str::toDouble(it->str(0), &ok);
        if (ok)
            values.push_back(value);
    }
    return values;
}

bool looksLikeAircraftModule(const std::string &line)
{
    static const std::regex modulePattern(R"(^(GEOM|KGENE|AERO|MOTEUR|LIMIT|REGUL|QDV)\s+)");
    return std::regex_search(str::trim(line), modulePattern);
}

AircraftModuleRecord parseAircraftModule(const std::string &line)
{
    const std::vector<std::string> parts = str::splitWs(line);
    AircraftModuleRecord module;
    if (parts.size() >= 4) {
        module.name = str::value(parts, 0);
        module.status = str::value(parts, 1);
        module.family = str::value(parts, 2);
        module.date = parts.back();
        module.model = str::join(str::mid(parts, 3, static_cast<int>(parts.size()) - 4), " ");
    }
    return module;
}

bool looksLikeLabelName(const std::string &line)
{
    if (line.empty() || std::isspace(static_cast<unsigned char>(line.front())))
        return false;
    const std::string trimmed = firstToken(line);
    static const std::regex labelPattern(R"(^[A-Z0-9*]{4,}[A-Z0-9*]*$)");
    return std::regex_match(trimmed, labelPattern);
}

bool parseLabelDescriptor(const std::string &line, std::string &description, std::string &recordType,
                          std::vector<int> &dimensions, std::string &descriptor)
{
    static const std::regex descriptorPattern(R"(^\s*(.*)\s+(SU|SC|CO|CH|IN|RE)\s+(\d.*)\s*$)");
    std::smatch match;
    if (!std::regex_match(line, match, descriptorPattern))
        return false;
    description = str::simplify(match[1].str());
    recordType = match[2].str();
    descriptor = str::simplify(match[3].str());
    dimensions = integersFromLine(descriptor);
    return true;
}

bool parseAircraftAxisRecord(const std::string &line, AircraftAxisRecord &axis)
{
    static const std::regex axisPattern(
        R"(^\s*([A-Z][A-Z0-9_]*)(?:\s+)([+-]?\d+)(?:\s+)([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)(?:\s+)([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)\s*$)");
    std::smatch match;
    if (!std::regex_match(line, match, axisPattern))
        return false;

    axis = {
        match[1].str(),
        str::toInt(match[2].str()),
        str::toDouble(match[3].str()),
        str::toDouble(match[4].str()),
    };
    return true;
}

bool isNumericPayloadLine(const std::string &line)
{
    const std::string trimmed = str::trim(line);
    if (trimmed.empty())
        return false;
    const std::vector<std::string> parts = str::splitWs(trimmed);
    for (const std::string &part : parts) {
        bool ok = false;
        str::toDouble(part, &ok);
        if (!ok)
            return false;
    }
    return true;
}

void parseAircraftLabels(const std::vector<std::string> &lines, int startIndex, AircraftDatabaseDetails &details)
{
    const int lineCount = static_cast<int>(lines.size());
    for (int i = startIndex; i + 1 < lineCount && static_cast<int>(details.labels.size()) < 512; ++i) {
        if (!looksLikeLabelName(lines.at(static_cast<std::size_t>(i))))
            continue;

        std::string description;
        std::string recordType;
        std::vector<int> dimensions;
        std::string descriptor;
        if (!parseLabelDescriptor(lines.at(static_cast<std::size_t>(i + 1)), description, recordType, dimensions, descriptor))
            continue;

        AircraftLabelRecord record;
        record.name = firstToken(lines.at(static_cast<std::size_t>(i)));
        record.description = description;
        record.recordType = recordType;
        record.dimensions = dimensions;
        record.descriptor = descriptor;

        if (i + 2 < lineCount && !looksLikeLabelName(lines.at(static_cast<std::size_t>(i + 2)))) {
            record.unitOrAxis = firstToken(lines.at(static_cast<std::size_t>(i + 2)));
            record.metadata = str::trim(lines.at(static_cast<std::size_t>(i + 2)));
        }

        for (int payloadLine = i + 3; payloadLine < lineCount; ++payloadLine) {
            std::string nextDescription;
            std::string nextRecordType;
            std::vector<int> nextDimensions;
            std::string nextDescriptor;
            if (looksLikeLabelName(lines.at(static_cast<std::size_t>(payloadLine)))
                && payloadLine + 1 < lineCount
                && parseLabelDescriptor(lines.at(static_cast<std::size_t>(payloadLine + 1)), nextDescription, nextRecordType, nextDimensions, nextDescriptor)) {
                break;
            }
            AircraftAxisRecord axis;
            if (parseAircraftAxisRecord(lines.at(static_cast<std::size_t>(payloadLine)), axis)) {
                record.axes.push_back(axis);
            }

            const std::vector<double> values = doublesFromLine(lines.at(static_cast<std::size_t>(payloadLine)));
            if (isNumericPayloadLine(lines.at(static_cast<std::size_t>(payloadLine)))) {
                for (double value : values) {
                    record.tableValues.push_back(value);
                }
            }
            for (double value : values) {
                record.numericValues.push_back(value);
            }
        }

        details.labels.push_back(record);
    }
}

std::vector<std::string> parseMultiFileParts(const std::string &line)
{
    std::vector<std::string> parts;
    static const std::regex filePattern(R"(([A-Za-z0-9_]+\.clsd))");
    for (auto it = std::sregex_iterator(line.begin(), line.end(), filePattern); it != std::sregex_iterator(); ++it) {
        parts.push_back((*it)[1].str());
    }
    return parts;
}

bool parseGenCdlLevelRecord(const std::string &line, GenCdlLevelRecord &record)
{
    static const std::regex levelPattern(
        R"(^L(\d+)\s+(\S+)\s+(?:NEGL\s+)?ADDI:\s*(\d+)\s+DELI:\s*(\d+)\s+MODI:\s*(\d+)\s+NBL:\s*(\d+))");
    std::smatch match;
    const std::string trimmed = str::trim(line);
    if (!std::regex_search(trimmed, match, levelPattern))
        return false;

    record = {
        str::toInt(match[1].str()),
        match[2].str(),
        str::toInt(match[3].str()),
        str::toInt(match[4].str()),
        str::toInt(match[5].str()),
        str::toInt(match[6].str()),
    };
    return true;
}

bool parseGenCdlItemStart(const std::string &line, GenCdlItemRecord &record)
{
    static const std::regex itemPattern(R"(^(ADDI|DELI|MODI|NEGL):\s*(.*)$)");
    std::smatch match;
    const std::string trimmed = str::trim(line);
    if (!std::regex_search(trimmed, match, itemPattern))
        return false;

    record = {match[1].str(), str::simplify(match[2].str()), {}};
    if (record.operation == "NEGL") {
        record.numericPayload = doublesFromLine(record.title);
    }
    return true;
}

std::string valueAfterEquals(const std::string &line)
{
    return str::trim(str::sectionChar(line, '=', 1));
}

void parseGenCdlCommentLine(GenCdlHeader &header, const std::string &line)
{
    const auto containsValue = [](const std::vector<std::string> &v, const std::string &value) {
        return std::find(v.begin(), v.end(), value) != v.end();
    };
    if (str::startsWith(line, "Labels.def version", true)) {
        const std::string version = valueAfterEquals(line);
        if (header.labelsVersion.empty())
            header.labelsVersion = version;
        if (!containsValue(header.allLabelsVersions, version))
            header.allLabelsVersions.push_back(version);
    } else if (str::startsWith(line, "Codes.def version", true)) {
        const std::string version = valueAfterEquals(line);
        if (header.codesVersion.empty())
            header.codesVersion = version;
        if (!containsValue(header.allCodesVersions, version))
            header.allCodesVersions.push_back(version);
    } else if (str::startsWith(line, "Generated with", true)) {
        if (header.generator.empty())
            header.generator = str::trim(line);
    }
}

bool isKnownGenCdlMagic(DataFileFamily family, const std::string &magic)
{
    if (family == DataFileFamily::ComplementaryPerformance) {
        return magic == "1131838176" || magic == "38260023";
    }
    if (family == DataFileFamily::LandingFailure) {
        return magic == "1886402077";
    }
    if (family == DataFileFamily::ConfigurationDeviationList) {
        return magic == "17002104" || magic == "30540430" || magic == "28699430";
    }
    return false;
}

std::vector<LimInputZone> parseLimZones(const std::string &line)
{
    std::vector<LimInputZone> zones;
    static const std::regex zonePattern(
        R"(\b(BEG|END)([A-Z0-9]{4,5})\s+(\d+)\s*,\s*(\d+)(?:\s+|$)(?:([A-Z0-9]+)\s+(\d+)\s*,\s*(\d+))?)");
    for (auto it = std::sregex_iterator(line.begin(), line.end(), zonePattern); it != std::sregex_iterator(); ++it) {
        const std::smatch &match = *it;
        LimInputZone zone;
        zone.name = match[1].str() + match[2].str();
        zone.suffix = match[2].str();
        zone.beginRecord = str::toInt(match[3].str());
        zone.beginColumn = str::toInt(match[4].str());
        if (match[5].matched && !match[5].str().empty()) {
            zone.endRecord = str::toInt(match[6].str());
            zone.endColumn = str::toInt(match[7].str());
        }
        zones.push_back(zone);
    }
    return zones;
}

std::vector<LimInputMapping> parseLimMappings(const std::string &line, const std::string &currentZone)
{
    std::vector<LimInputMapping> mappings;
    static const std::regex mappingPattern(R"(\b([A-Z0-9]{6})\s+(F\d{2}_\d{3})\s+(\d+))");
    for (auto it = std::sregex_iterator(line.begin(), line.end(), mappingPattern); it != std::sregex_iterator(); ++it) {
        const std::smatch &match = *it;
        mappings.push_back({match[1].str(), match[2].str(), str::toInt(match[3].str()), currentZone});
    }
    return mappings;
}

bool parseLimLabelDefinition(const std::string &line, LimLabelDefinition &definition)
{
    static const std::regex definitionPattern(
        R"(^([A-Z0-9]{6})\s+(.+?)\s+(\d+[A-Z])\s+(.+?)\s+(REG\S+)\s+(F\d{2}_\d{3})\s*$)");
    std::smatch match;
    const std::string trimmed = str::trim(line);
    if (!std::regex_match(trimmed, match, definitionPattern))
        return false;

    definition = {
        match[1].str(),
        str::trim(match[2].str()),
        match[3].str(),
        match[4].str(),
        match[5].str(),
        match[6].str(),
        {},
        {},
    };
    return true;
}

bool parseLimEnumValue(const std::string &line, LimEnumValue &value)
{
    static const std::regex enumPattern(R"(^\s*([+-]?\d+)\s+([+-]?\d+)\s+(.+?)\s*$)");
    std::smatch match;
    if (!std::regex_match(line, match, enumPattern))
        return false;

    const std::string label = str::trim(match[3].str());
    if (!str::hasLetter(label))
        return false;

    value = {str::toInt(match[1].str()), str::toInt(match[2].str()), label};
    return true;
}

bool parseLimNumericRange(const std::string &line, LimNumericRange &range)
{
    static const std::regex rangePattern(
        R"(^\s*((?:[+-]?\d+\s*,\s*[+-]?\d+)?)(?:\s+)([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)(?:\s+)([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?)(?:\s+)([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[Ee][+-]?\d+)?))");
    std::smatch match;
    if (!std::regex_search(line, match, rangePattern))
        return false;

    range = {
        str::simplify(match[1].str()),
        str::toDouble(match[2].str()),
        str::toDouble(match[3].str()),
        str::toDouble(match[4].str()),
    };
    return true;
}

void addError(std::vector<Diagnostic> &diagnostics, const std::string &message, const std::string &source)
{
    diagnostics.push_back({Diagnostic::Severity::Error, message, source, 0});
}

} // namespace

DataFormatParser::ParseResult DataFormatParser::parse(const DataFileInfo &info, const std::string &payload) const
{
    ParseResult result;
    result.format.family = info.family;
    const std::vector<std::string> lines = linesFromPayload(payload);

    if (lines.empty()) {
        addError(result.diagnostics, "Empty data file", info.path);
        return result;
    }

    switch (info.family) {
    case DataFileFamily::AircraftDatabase: {
        result.format.aircraftDatabase.checksum = str::trim(str::value(lines, 0));
        if (info.extension == "bdc") {
            if (lines.size() < 6) {
                addError(result.diagnostics, "Aircraft sub-bank header is incomplete", info.path);
                return result;
            }
            const std::vector<std::string> headerParts = str::splitWs(str::value(lines, 1));
            result.format.aircraftDatabase.databaseKind = str::value(headerParts, 1);
            result.format.aircraftDatabase.aircraftId = str::value(headerParts, 2);
            result.format.aircraftDatabase.variant = str::trim(str::section(str::value(lines, 2), 0, 0));
            result.format.aircraftDatabase.date = str::trim(str::section(str::value(lines, 2), 1));
            parseAircraftLabels(lines, 3, result.format.aircraftDetails);
            result.ok = !result.format.aircraftDatabase.checksum.empty()
                && !result.format.aircraftDatabase.databaseKind.empty()
                && !result.format.aircraftDetails.labels.empty();
            break;
        }

        if (lines.size() < 27) {
            addError(result.diagnostics, "Aircraft database header is incomplete", info.path);
            return result;
        }
        result.format.aircraftDatabase.databaseKind = "OCTOPUS";
        result.format.aircraftDatabase.aircraftId = cleanPaddedField(str::value(lines, 1));
        result.format.aircraftDatabase.engine = cleanPaddedField(str::value(lines, 2));
        result.format.aircraftDatabase.brakes = cleanPaddedField(str::value(lines, 3));
        result.format.aircraftDatabase.variant = cleanPaddedField(str::value(lines, 4));
        result.format.aircraftDatabase.date = str::trim(str::value(lines, 5));
        result.format.aircraftDatabase.format = valueAfterKeyword(lines, "FORMAT");
        result.format.aircraftDatabase.codeCount = valueAfterKeyword(lines, "NBCODES");
        for (int i = 6; i < std::min(static_cast<int>(lines.size()), 20); ++i) {
            const std::string module = firstToken(lines.at(static_cast<std::size_t>(i)));
            if (!module.empty() && module != "COMMENTS") {
                result.format.aircraftDatabase.modules.push_back(module);
            }
            if (looksLikeAircraftModule(lines.at(static_cast<std::size_t>(i)))) {
                result.format.aircraftDetails.moduleRecords.push_back(parseAircraftModule(lines.at(static_cast<std::size_t>(i))));
            }
        }
        for (int i = static_cast<int>(lines.size()) - 1; i >= std::max(0, static_cast<int>(lines.size()) - 20); --i) {
            const std::string trimmed = str::trim(lines.at(static_cast<std::size_t>(i)));
            if (str::startsWith(trimmed, "CKSUM2")) {
                result.format.aircraftDetails.cksum2 = valueAfterEquals(trimmed);
                break;
            }
        }
        result.ok = !result.format.aircraftDatabase.aircraftId.empty()
            && result.format.aircraftDatabase.format > 0
            && result.format.aircraftDatabase.codeCount > 0;
        break;
    }
    case DataFileFamily::NeuralPrecalc:
        result.format.precalc.format = str::toInt(str::trim(str::value(lines, 0)));
        result.format.precalc.checksum = str::trim(str::value(lines, 1));
        result.format.precalc.aircraftId = str::trim(str::value(lines, 2));
        result.ok = result.format.precalc.format == 4 && !result.format.precalc.aircraftId.empty();
        break;
    case DataFileFamily::ComplementaryPerformance:
    case DataFileFamily::ConfigurationDeviationList:
    case DataFileFamily::LandingFailure: {
        result.format.genCdl.magic = str::trim(str::value(lines, 0));
        result.format.genCdl.subtype = str::trim(str::value(lines, 1));
        result.format.genCdl.version = str::trim(str::value(lines, 2));
        result.format.genCdl.multiFileParts = parseMultiFileParts(str::value(lines, 2));
        GenCdlItemRecord *currentItem = nullptr;
        for (const std::string &line : lines) {
            const std::string trimmed = str::trim(line);
            parseGenCdlCommentLine(result.format.genCdl, trimmed);
            if (str::startsWith(trimmed, "BEGINNING_")) {
                result.format.genCdl.sections.push_back(trimmed);
            }

            GenCdlLevelRecord level;
            if (result.format.genCdlDetails.levels.size() < 512 && parseGenCdlLevelRecord(trimmed, level)) {
                result.format.genCdlDetails.levels.push_back(level);
                currentItem = nullptr;
                continue;
            }

            GenCdlItemRecord item;
            if (result.format.genCdlDetails.items.size() < 512 && parseGenCdlItemStart(trimmed, item)) {
                result.format.genCdlDetails.items.push_back(item);
                currentItem = &result.format.genCdlDetails.items.back();
                continue;
            }

            if (currentItem != nullptr && currentItem->numericPayload.size() < 256) {
                const std::vector<double> values = doublesFromLine(trimmed);
                for (double value : values) {
                    currentItem->numericPayload.push_back(value);
                }
            }
        }
        result.ok = isKnownGenCdlMagic(info.family, result.format.genCdl.magic)
            && !result.format.genCdl.sections.empty();
        break;
    }
    case DataFileFamily::Limits: {
        std::string section;
        std::string currentZone;
        std::string currentDefinition;
        for (const std::string &line : lines) {
            const std::string trimmed = str::trim(line);
            if (trimmed.empty() || str::startsWith(trimmed, ";")) {
                continue;
            }
            if (str::startsWith(trimmed, "[") && str::endsWith(trimmed, "]")) {
                section = str::toUpper(trimmed.substr(1, trimmed.size() - 2));
                continue;
            }
            if (section == "HEADER" && str::contains(trimmed, "=")) {
                result.format.lim.header[str::trim(str::sectionChar(trimmed, '=', 0, 0))] =
                    str::trim(str::sectionChar(trimmed, '=', 1));
            } else if (section == "AIRCRAFT" && str::contains(trimmed, "=")) {
                result.format.lim.aircraft[str::trim(str::sectionChar(trimmed, '=', 0, 0))] =
                    str::trim(str::sectionChar(trimmed, '=', 1));
            } else if (section == "INPUT DATA") {
                const std::vector<LimInputZone> zones = parseLimZones(trimmed);
                for (const LimInputZone &zone : zones) {
                    result.format.lim.inputZones.push_back(zone);
                }
                if (str::startsWith(trimmed, "ZON")) {
                    currentZone = firstToken(trimmed);
                    LimInputZone zone;
                    zone.name = currentZone;
                    zone.suffix = currentZone.size() > 3 ? currentZone.substr(3) : std::string();
                    result.format.lim.inputZones.push_back(zone);
                }
                const std::vector<LimInputMapping> mappings = parseLimMappings(trimmed, currentZone);
                for (const LimInputMapping &mapping : mappings) {
                    result.format.lim.inputMappings.push_back(mapping);
                }

                LimLabelDefinition definition;
                if (parseLimLabelDefinition(line, definition)) {
                    currentDefinition = definition.mnemonic;
                    result.format.lim.labelDefinitions[currentDefinition] = definition;
                    continue;
                }

                if (!currentDefinition.empty()) {
                    LimEnumValue enumValue;
                    if (parseLimEnumValue(line, enumValue)) {
                        result.format.lim.labelDefinitions[currentDefinition].enumValues.push_back(enumValue);
                        continue;
                    }

                    LimNumericRange range;
                    if (parseLimNumericRange(line, range)) {
                        result.format.lim.labelDefinitions[currentDefinition].numericRanges.push_back(range);
                    }
                }
            }
        }
        result.ok = str::icompare(str::mapValue(result.format.lim.header, std::string("Component")), "OCTOPUS") == 0
            && !str::mapValue(result.format.lim.aircraft, std::string("Datafile")).empty();
        break;
    }
    default:
        result.ok = info.likelyText;
        if (!result.ok) {
            result.diagnostics.push_back({Diagnostic::Severity::Warning,
                                          "No parser is registered for this data file family",
                                          info.path,
                                          0});
        }
        break;
    }

    if (!result.ok && result.diagnostics.empty()) {
        addError(result.diagnostics, "Data file header failed validation", info.path);
    }

    return result;
}

} // namespace scap
