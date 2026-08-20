#pragma once

#include "scap/DataInventory.h"

#include <map>
#include <string>
#include <vector>

namespace scap {

struct AircraftDatabaseHeader {
    std::string checksum;
    std::string databaseKind;
    std::string aircraftId;
    std::string engine;
    std::string brakes;
    std::string variant;
    std::string date;
    int format = 0;
    int codeCount = 0;
    std::vector<std::string> modules;
};

struct AircraftModuleRecord {
    std::string name;
    std::string status;
    std::string family;
    std::string model;
    std::string date;
};

struct AircraftAxisRecord {
    std::string name;
    int interpolationCode = 0;
    double minimum = 0.0;
    double maximum = 0.0;
};

struct AircraftLabelRecord {
    std::string name;
    std::string description;
    std::string recordType;
    std::vector<int> dimensions;
    std::string descriptor;
    std::string unitOrAxis;
    std::string metadata;
    std::vector<AircraftAxisRecord> axes;
    std::vector<double> tableValues;
    std::vector<double> numericValues;
};

struct AircraftDatabaseDetails {
    std::vector<AircraftModuleRecord> moduleRecords;
    std::vector<AircraftLabelRecord> labels;
    std::string cksum2;
};

struct PrecalcHeader {
    int format = 0;
    std::string checksum;
    std::string aircraftId;
};

struct GenCdlHeader {
    std::string magic;
    std::string subtype;
    std::string version;
    std::string labelsVersion;
    std::string codesVersion;
    std::string generator;
    std::vector<std::string> allLabelsVersions;
    std::vector<std::string> allCodesVersions;
    std::vector<std::string> sections;
    std::vector<std::string> multiFileParts;
};

struct GenCdlLevelRecord {
    int level = 0;
    std::string branch;
    int addCount = 0;
    int deleteCount = 0;
    int modifyCount = 0;
    int blockCount = 0;
};

struct GenCdlItemRecord {
    std::string operation;
    std::string title;
    std::vector<double> numericPayload;
};

struct GenCdlDetails {
    std::vector<GenCdlLevelRecord> levels;
    std::vector<GenCdlItemRecord> items;
};

struct LimInputZone {
    std::string name;
    std::string suffix;
    int beginRecord = 0;
    int beginColumn = 0;
    int endRecord = 0;
    int endColumn = 0;
};

struct LimInputMapping {
    std::string mnemonic;
    std::string labelCode;
    int position = 0;
    std::string zone;
};

struct LimEnumValue {
    int rawValue = 0;
    int displayValue = 0;
    std::string label;
};

struct LimNumericRange {
    std::string selector;
    double minimum = 0.0;
    double maximum = 0.0;
    double defaultValue = 0.0;
};

struct LimLabelDefinition {
    std::string mnemonic;
    std::string description;
    std::string fieldType;
    std::string accessPattern;
    std::string regulationPattern;
    std::string labelCode;
    std::vector<LimEnumValue> enumValues;
    std::vector<LimNumericRange> numericRanges;
};

struct LimHeader {
    std::map<std::string, std::string> header;
    std::map<std::string, std::string> aircraft;
    std::vector<LimInputZone> inputZones;
    std::vector<LimInputMapping> inputMappings;
    std::map<std::string, LimLabelDefinition> labelDefinitions;
};

struct ParsedDataFormat {
    DataFileFamily family = DataFileFamily::Unknown;
    AircraftDatabaseHeader aircraftDatabase;
    AircraftDatabaseDetails aircraftDetails;
    PrecalcHeader precalc;
    GenCdlHeader genCdl;
    GenCdlDetails genCdlDetails;
    LimHeader lim;
};

class DataFormatParser {
public:
    struct ParseResult {
        ParsedDataFormat format;
        std::vector<Diagnostic> diagnostics;
        bool ok = false;
    };

    ParseResult parse(const DataFileInfo &info, const std::string &payload) const;
};

} // namespace scap
