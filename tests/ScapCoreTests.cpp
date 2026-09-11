#include "TestFramework.h"

#include "scap/ConfigParser.h"
#include "scap/ConfigValidator.h"
#include "scap/AircraftDataIndex.h"
#include "scap/BrakeEnergySolver.h"
#include "scap/Atmosphere.h"
#include "scap/LimitationSelector.h"
#include "scap/WeightLimitSolver.h"
#include "scap/DataFormatParser.h"
#include "scap/DataInventory.h"
#include "scap/GoldenComparator.h"
#include "scap/GoldenHarness.h"
#include "scap/Interpolation.h"
#include "scap/PerformanceDataLoader.h"
#include "scap/PrecalcNetwork.h"
#include "scap/ScapDataResolver.h"
#include "scap/ScapEngine.h"
#include "scap/ScapInputDictionary.h"
#include "scap/ScapInputParser.h"
#include "scap/ScapInputValidator.h"
#include "scap/ScapOutputParser.h"
#include "scap/ScapResultDictionary.h"
#include "scap/ScapWriters.h"
#include "scap/ScapXmlParser.h"
#include "scap/Str.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

std::string fixturePath(const std::string &relative)
{
    return (std::filesystem::path(PROJECT_SOURCE_DIR) / relative).string();
}

template <typename K, typename V>
bool mapContains(const std::map<K, V> &m, const K &key)
{
    return m.find(key) != m.end();
}

template <typename T>
bool vectorContains(const std::vector<T> &v, const T &value)
{
    return std::find(v.begin(), v.end(), value) != v.end();
}

} // namespace

TEST_CASE(parsesTextInputFixture)
{
    scap::ScapInputParser parser;
    const auto parsed = parser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/SCAP-TAKEOFF.IN"));

    QVERIFY2(parsed.ok, "Expected SCAP-TAKEOFF.IN to parse");
    QCOMPARE(parsed.input.cases.size(), 1u);
    QCOMPARE(parsed.input.cases.front().type, scap::CaseType::Takeoff);
    QCOMPARE(scap::str::mapValue(scap::str::mapValue(parsed.input.cases.front().numericBlocks, std::string("POPT")), 24), 85000.0);
    QVERIFY(mapContains(parsed.input.cases.front().stringFields, std::string("ACMDBI")));
}

TEST_CASE(preservesFlapConfigTokensWithPlusSign)
{
    scap::ScapInputParser parser;
    const auto parsed = parser.parseFile(fixturePath("DLL test/TEST_1.IN"));

    QVERIFY2(parsed.ok, "Expected TEST_1.IN to parse");
    QCOMPARE(scap::str::mapValue(parsed.input.cases.front().stringFields, std::string("FDCFGI")),
             std::string("CONF 1+F"));
}

TEST_CASE(parsesXmlInputFixture)
{
    scap::ScapXmlParser parser;
    const auto parsed = parser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-EXE/examples/SCAP-TAKEOFF.xml"));

    QVERIFY2(parsed.ok, "Expected SCAP-TAKEOFF.xml to parse");
    QCOMPARE(parsed.input.takeoffSpecVersion, std::string("17"));
    QCOMPARE(parsed.input.cases.front().type, scap::CaseType::Takeoff);
    QCOMPARE(scap::str::mapValue(scap::str::mapValue(parsed.input.cases.front().numericBlocks, std::string("POPT")), 24), 85000.0);
}

TEST_CASE(parsesTextOutputFixture)
{
    scap::ScapOutputParser parser;
    const auto parsed = parser.parseTextOutputFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/SCAP-TAKEOFF.OUT"));

    QVERIFY2(parsed.ok, "Expected SCAP-TAKEOFF.OUT to parse");
    QVERIFY(!parsed.result.mainResults.empty());
    QVERIFY(mapContains(parsed.result.sections, std::string("CLIMIT")));
    QCOMPARE(parsed.result.mainResults.front().label, std::string("MAXIMUM TAKE-OFF WEIGHT"));
}

TEST_CASE(parsesConfigDirectory)
{
    scap::ConfigParser parser;
    const auto parsed = parser.parseDirectory(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/config"));

    QVERIFY2(parsed.ok, "Expected config directory to parse");
    QCOMPARE(parsed.config.productFamily, std::string("OCTOPUS"));
    QCOMPARE(parsed.config.productVersion, std::string("38.0.0"));
    QCOMPARE(parsed.config.octocnf.standardInputUnit, 5);
    QCOMPARE(parsed.config.octocnf.standardOutputUnit, 6);
    QVERIFY(vectorContains(parsed.config.octocnf.availableLogicalUnits, 30));
    QCOMPARE(parsed.config.octocnf.errorTraceFile, std::string("errors.tra"));
    QVERIFY(scap::str::contains(parsed.config.octocnf.errorsConfigPath, "errors.cnf"));
    QVERIFY(parsed.config.errors.size() > 100);
    QVERIFY(parsed.config.limits.size() > 100);

    bool foundAirfil = false;
    bool foundChecksumError = false;
    bool foundWeightLimit = false;
    for (const scap::ErrorPackage &package : parsed.config.errorPackages) {
        if (package.name == "AIRFIL") {
            foundAirfil = true;
            QCOMPARE(package.packageCode, 1);
            QVERIFY(package.errors.size() >= 60);
        }
    }
    for (const scap::ErrorMessage &error : parsed.config.errors) {
        foundChecksumError = foundChecksumError
            || (error.code == "BCKAAF"
                && error.packageName == "AIRFIL"
                && error.numericCode == -33
                && scap::str::contains(error.text, "Bad checksum"));
    }
    for (const scap::LimitRule &limit : parsed.config.limits) {
        foundWeightLimit = foundWeightLimit
            || (limit.id == 11
                && limit.minimum == 0.0
                && limit.maximum == 300000.0
                && scap::str::contains(limit.description, "Aircraft weight"));
    }
    QVERIFY(foundAirfil);
    QVERIFY(foundChecksumError);
    QVERIFY(foundWeightLimit);
}

TEST_CASE(validatesConfigDirectory)
{
    scap::ConfigParser parser;
    const auto parsed = parser.parseDirectory(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/config"));
    QVERIFY(parsed.ok);

    scap::ConfigValidator validator;
    const auto diagnostics = validator.validate(parsed.config);
    for (const scap::Diagnostic &diagnostic : diagnostics) {
        QVERIFY2(diagnostic.severity != scap::Diagnostic::Severity::Error, diagnostic.message.c_str());
    }
}

TEST_CASE(scansDataDirectory)
{
    scap::DataInventory inventory;
    const auto scanned = inventory.scanDirectory(fixturePath("Data"));

    QVERIFY2(scanned.ok, "Expected Data directory to contain performance files");
    QVERIFY(scanned.files.size() > 50);
    QVERIFY(scanned.summary.totalBytes > 0);
    QVERIFY(scap::str::mapValue(scanned.summary.countsByFamily, scap::DataFileFamily::AircraftDatabase) > 0);
    QVERIFY(scap::str::mapValue(scanned.summary.countsByFamily, scap::DataFileFamily::NeuralPrecalc) > 0);
    QVERIFY(!scanned.files.front().sha256.empty());
}

TEST_CASE(computesFixtureWithoutGoldenReplay)
{
    scap::ScapInputParser inputParser;
    scap::ScapOutputParser outputParser;
    scap::ScapEngine engine;

    const std::string outputPath = fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/SCAP-TAKEOFF.OUT");
    const auto input = inputParser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/SCAP-TAKEOFF.IN"));
    const auto expected = outputParser.parseTextOutputFile(outputPath);
    const auto actual = engine.run(input.input);

    QVERIFY(input.ok);
    QVERIFY(expected.ok);
    QVERIFY(actual.ok);
    QVERIFY(actual.result.rawOutput.empty());

    QVERIFY(std::fabs(expected.result.mainResults.front().value - actual.result.mainResults.front().value) < 800.0);
}

TEST_CASE(discoversGoldenFixtures)
{
    scap::GoldenHarness harness;
    const auto fixtures = harness.discoverFixtures(fixturePath("SCAP_LINUX+WIN"));

    QVERIFY(fixtures.size() >= 10);
    const auto results = harness.runFixtures(fixtures);
    QCOMPARE(results.size(), fixtures.size());
    for (const auto &result : results) {
        QVERIFY2(result.ok, result.fixture.inputPath.c_str());
    }
}

TEST_CASE(discoversExeTestXmlInFixtures)
{
    scap::GoldenHarness harness;
    const auto fixtures = harness.discoverFixtures(fixturePath("EXE test"));

    QCOMPARE(fixtures.size(), 4u);
    const auto results = harness.runFixtures(fixtures);
    QCOMPARE(results.size(), fixtures.size());
    // Most of this folder was captured as XML, but TEST_4 came in as the plain
    // text report, so the harness has to take either form.
    std::size_t xmlCount = 0;
    for (const auto &result : results) {
        QVERIFY2(result.ok, result.fixture.inputPath.c_str());
        const std::string &expected = result.fixture.expectedOutputPath;
        if (scap::str::endsWith(expected, ".OUT.xml"))
            ++xmlCount;
        else
            QVERIFY2(scap::str::endsWith(expected, ".OUT"), expected.c_str());
    }
    QCOMPARE(xmlCount, 3u);
}

TEST_CASE(writesTextInput)
{
    scap::ScapInputParser parser;
    scap::ScapInputWriter writer;

    const auto parsed = parser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/SCAP-TAKEOFF.IN"));
    QVERIFY(parsed.ok);

    const std::string serialized = writer.writeTextInput(parsed.input);
    QVERIFY(scap::str::startsWith(serialized, "1\n"));
    QVERIFY(scap::str::contains(serialized, "POPT"));
    QVERIFY(scap::str::contains(serialized, "ACMDBI"));
}

TEST_CASE(loadsPerformanceDataFile)
{
    scap::PerformanceDataLoader loader;
    const auto loaded = loader.loadFile(fixturePath("Data/ac211k01.bdc"));

    QVERIFY2(loaded.ok, "Expected .bdc performance data file to load");
    QCOMPARE(loaded.file.info.family, scap::DataFileFamily::AircraftDatabase);
    QVERIFY(!loaded.file.info.header.empty());
    QVERIFY(!loaded.file.info.sha256.empty());
    QVERIFY(!loaded.file.payload.empty());
}

TEST_CASE(parsesPerformanceDataHeaders)
{
    scap::PerformanceDataLoader loader;
    scap::DataFormatParser parser;

    const auto aircraft = loader.loadFile(fixturePath("Data/ae214g02"));
    QVERIFY(aircraft.ok);
    const auto aircraftHeader = parser.parse(aircraft.file.info, aircraft.file.payload);
    QVERIFY(aircraftHeader.ok);
    QCOMPARE(aircraftHeader.format.aircraftDatabase.aircraftId, std::string("AE214G02"));
    QCOMPARE(aircraftHeader.format.aircraftDatabase.format, 1);
    QVERIFY(aircraftHeader.format.aircraftDatabase.codeCount > 100);
    QVERIFY(vectorContains(aircraftHeader.format.aircraftDatabase.modules, std::string("AERO")));
    QVERIFY(!aircraftHeader.format.aircraftDetails.moduleRecords.empty());
    QVERIFY(!aircraftHeader.format.aircraftDetails.cksum2.empty());

    const auto aeroBank = loader.loadFile(fixturePath("Data/ac211k01.bdc"));
    QVERIFY(aeroBank.ok);
    const auto aeroHeader = parser.parse(aeroBank.file.info, aeroBank.file.payload);
    QVERIFY(aeroHeader.ok);
    QCOMPARE(aeroHeader.format.aircraftDatabase.databaseKind, std::string("AERO"));
    QVERIFY(!aeroHeader.format.aircraftDetails.labels.empty());
    scap::AircraftDataIndex aeroIndex(aeroHeader.format.aircraftDetails);
    double weightReference = 0.0;
    QVERIFY(aeroIndex.scalarValue("A*WREFCR00ALL", &weightReference));
    QCOMPARE(weightReference, 70000.0);
    const scap::AircraftLabelRecord *liftLimit = aeroIndex.findLabel("A*Z**MXPERALL");
    QVERIFY(liftLimit != nullptr);
    QCOMPARE(liftLimit->recordType, std::string("CO"));
    QVERIFY(liftLimit->numericValues.size() > 20);
    QCOMPARE(liftLimit->axes.size(), 2u);
    QCOMPARE(liftLimit->axes.front().name, std::string("MACH"));
    QCOMPARE(liftLimit->axes.front().minimum, 0.0);
    QCOMPARE(liftLimit->axes.front().maximum, 0.86);
    QVERIFY(liftLimit->tableValues.size() > 20);
    QVERIFY(aeroIndex.tableValues("A*Z**MXPERALL").size() > 20);
    double interpolated = 0.0;
    QVERIFY(aeroIndex.interpolate1D("A*Z**MXPERALL", 0.5, &interpolated));
    QCOMPARE(interpolated, 1.003);
    QVERIFY(!aeroIndex.interpolate2D("A*Z**MXPERALL", 0.5, 0.0, &interpolated));
    bool foundWeightReference = false;
    for (const scap::AircraftLabelRecord &label : aeroHeader.format.aircraftDetails.labels) {
        foundWeightReference = foundWeightReference
            || (label.name == "A*WREFCR00ALL"
                && label.recordType == "SC"
                && scap::str::contains(label.description, "WEIGHT REFERENCE")
                && label.unitOrAxis == "kg");
    }
    QVERIFY(foundWeightReference);

    const auto precalc = loader.loadFile(fixturePath("Data/xe214g02.pre"));
    QVERIFY(precalc.ok);
    const auto precalcHeader = parser.parse(precalc.file.info, precalc.file.payload);
    QVERIFY(precalcHeader.ok);
    QCOMPARE(precalcHeader.format.precalc.aircraftId, std::string("AE214G02"));

    const auto cpdf = loader.loadFile(fixturePath("Data/CP32FM01_01.clsd"));
    QVERIFY(cpdf.ok);
    const auto cpdfHeader = parser.parse(cpdf.file.info, cpdf.file.payload);
    QVERIFY(cpdfHeader.ok);
    QCOMPARE(cpdfHeader.format.genCdl.magic, std::string("1131838176"));
    QCOMPARE(cpdfHeader.format.genCdl.labelsVersion, std::string("34.0.0"));
    QVERIFY(vectorContains(cpdfHeader.format.genCdl.sections, std::string("BEGINNING_COMMENTS_AREA")));
    QVERIFY(!cpdfHeader.format.genCdl.multiFileParts.empty());

    const auto cdl = loader.loadFile(fixturePath("Data/CDLA320F.cdl"));
    QVERIFY(cdl.ok);
    const auto cdlHeader = parser.parse(cdl.file.info, cdl.file.payload);
    QVERIFY(cdlHeader.ok);
    QCOMPARE(cdlHeader.format.genCdl.magic, std::string("17002104"));
    QVERIFY(!cdlHeader.format.genCdlDetails.levels.empty());
    QCOMPARE(cdlHeader.format.genCdlDetails.levels.front().branch, std::string("SA"));
    QCOMPARE(cdlHeader.format.genCdlDetails.levels.front().addCount, 25);
    QVERIFY(!cdlHeader.format.genCdlDetails.items.empty());
    QCOMPARE(cdlHeader.format.genCdlDetails.items.front().operation, std::string("NEGL"));
    QVERIFY(cdlHeader.format.genCdlDetails.items.front().numericPayload.size() >= 5);

    const auto lim = loader.loadFile(fixturePath("Data/AE214G02.LIM"));
    QVERIFY(lim.ok);
    const auto limHeader = parser.parse(lim.file.info, lim.file.payload);
    QVERIFY(limHeader.ok);
    QCOMPARE(scap::str::mapValue(limHeader.format.lim.aircraft, std::string("Datafile")), std::string("AE214G02"));
    QCOMPARE(scap::str::mapValue(limHeader.format.lim.aircraft, std::string("OLD Datafile")), std::string("LSAE06.fail"));
    QVERIFY(!limHeader.format.lim.inputZones.empty());
    QVERIFY(!limHeader.format.lim.inputMappings.empty());
    QVERIFY(mapContains(limHeader.format.lim.labelDefinitions, std::string("AICFGT")));
    QCOMPARE(scap::str::mapValue(limHeader.format.lim.labelDefinitions, std::string("AICFGT")).description,
             std::string("Takeoff configuration"));
    QCOMPARE(scap::str::mapValue(limHeader.format.lim.labelDefinitions, std::string("V1VRMN")).labelCode,
             std::string("F01_000"));
    QVERIFY(!scap::str::mapValue(limHeader.format.lim.labelDefinitions, std::string("V1VRMN")).numericRanges.empty());
    QCOMPARE(scap::str::mapValue(limHeader.format.lim.labelDefinitions, std::string("V1VRMN")).numericRanges.front().minimum, 0.840);
    QCOMPARE(scap::str::mapValue(limHeader.format.lim.labelDefinitions, std::string("V1VRMN")).numericRanges.front().maximum, 1.000);
    bool foundConf2 = false;
    for (const scap::LimEnumValue &value : scap::str::mapValue(limHeader.format.lim.labelDefinitions, std::string("AICFGT")).enumValues) {
        foundConf2 = foundConf2 || value.label == "CONF 2";
    }
    QVERIFY(foundConf2);
    bool foundV1Mapping = false;
    for (const scap::LimInputMapping &mapping : limHeader.format.lim.inputMappings) {
        foundV1Mapping = foundV1Mapping
            || (mapping.mnemonic == "V1VRMN" && mapping.labelCode == "F01_000");
    }
    QVERIFY(foundV1Mapping);
}

TEST_CASE(appliesReverseEngineeredActivations)
{
    // Exact formulas recovered from sigeto_/sigtto_/sigrto_ in scap_octopus_linux.so.
    const double x = 0.37;
    const double logistic = 1.0 / (1.0 + std::exp(-x));
    const double arctan = (std::atan(x * M_PI / 4.0) / (M_PI / 2.0) + 1.0) / 2.0;
    const double softsign = (x / (std::fabs(x) + 2.0) + 1.0) / 2.0;

    QVERIFY(std::fabs(scap::applyActivation(scap::NeuralActivation::Logistic, x) - logistic) < 1e-9);
    QVERIFY(std::fabs(scap::applyActivation(scap::NeuralActivation::ArcTan, x) - arctan) < 1e-9);
    QVERIFY(std::fabs(scap::applyActivation(scap::NeuralActivation::SoftSign, x) - softsign) < 1e-9);

    // All squash into (0, 1) and pass through 0.5 at x == 0.
    for (scap::NeuralActivation a :
         {scap::NeuralActivation::Logistic, scap::NeuralActivation::ArcTan, scap::NeuralActivation::SoftSign}) {
        QVERIFY(std::fabs(scap::applyActivation(a, 0.0) - 0.5) < 1e-9);
        QVERIFY(scap::applyActivation(a, 5.0) > 0.5);
        QVERIFY(scap::applyActivation(a, -5.0) < 0.5);
    }
}

TEST_CASE(decodesPrecalcNeuralBank)
{
    const std::string path = fixturePath("Data/xe214g02.pre");
    if (!std::filesystem::exists(path))
        QSKIP("xe214g02.pre precalc bank not present");

    scap::PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(path);
    QVERIFY2(loaded.ok, "Expected precalc bank to load");

    const scap::PrecalcBank &bank = loaded.bank;
    QCOMPARE(bank.aircraftId, std::string("AE214G02"));
    QCOMPARE(bank.networks.size(), 4067u);
    QCOMPARE(bank.groups.size(), 35u);

    // Network ids are contiguous 1..N.
    QCOMPARE(bank.networks.front().id, 1);
    QCOMPARE(bank.networks.back().id, 4067);

    // First network topology and ranges match the decoded file layout.
    const scap::NeuralNetwork &n1 = bank.networks.front();
    QCOMPARE(n1.topology, std::vector<int>({9, 21, 21, 1}));
    QCOMPARE(n1.inputRanges.size(), 9u);
    QVERIFY(std::fabs(n1.outputRange.first - 50.023) < 1e-2);
    QVERIFY(std::fabs(n1.outputRange.second - 103.206) < 1e-2);

    // Weight stream fully consumed: every network holds exactly its expected count.
    for (const scap::NeuralNetwork &net : bank.networks)
        QCOMPARE(static_cast<long long>(net.weights.size()), net.weightCount());

    // The first group carries the input variable codes for its grid nodes.
    const scap::PrecalcGroup &g0 = bank.groups.front();
    QCOMPARE(g0.inputCodes.size(), static_cast<std::size_t>(n1.inputCount()));

    // Groups are classified by output quantity; this bank has speed, distance
    // and gradient groups.
    int speeds = 0, distances = 0, gradients = 0;
    for (const scap::PrecalcGroup &group : bank.groups) {
        switch (group.outputKind()) {
        case scap::PrecalcOutputKind::Speed: ++speeds; break;
        case scap::PrecalcOutputKind::Distance: ++distances; break;
        case scap::PrecalcOutputKind::Gradient: ++gradients; break;
        case scap::PrecalcOutputKind::Unknown: break;
        }
    }
    QVERIFY(speeds > 0);
    QVERIFY(distances > 0);
    QVERIFY(gradients > 0);
    QCOMPARE(g0.outputKind(), scap::PrecalcOutputKind::Speed);

    // A linear output neuron may slightly exceed its training envelope; it must
    // remain finite. Exact forward-pass fidelity is checked below against a
    // captured original exe1ne_ call.
    std::vector<double> mid(static_cast<std::size_t>(n1.inputCount()));
    for (int i = 0; i < n1.inputCount(); ++i)
        mid[static_cast<std::size_t>(i)] = 0.5 * (n1.inputRanges.at(static_cast<std::size_t>(i)).first + n1.inputRanges.at(static_cast<std::size_t>(i)).second);
    const double y = n1.evaluate(mid, scap::NeuralActivation::SoftSign);
    QVERIFY(std::isfinite(y));

    // Network #143 and these normalized inputs were captured at the exe1ne_
    // boundary of scap_octopus_linux.so. The original linear output was
    // 0.659204125; matching it validates normalization, weight order, hidden
    // activation, and the linear output layer independently of perfne_.
    const scap::NeuralNetwork &oracleNet = bank.networks.at(143);
    const std::vector<double> normalized{
        -0.9999258518218994, 1.0, -0.03287196904420853,
        -0.5319138169288635, -0.02857142686843872, 1.0, -1.0, -1.0};
    std::vector<double> physical(normalized.size());
    for (std::size_t i = 0; i < normalized.size(); ++i) {
        const auto range = oracleNet.inputRanges.at(i);
        physical[i] = range.first + 0.5 * (normalized[i] + 1.0) * (range.second - range.first);
    }
    const double oraclePhysical = oracleNet.evaluate(physical, scap::NeuralActivation::SoftSign);
    const double uncorrectedPhysical = oraclePhysical / (1.0 + 0.01 * oracleNet.tolerance);
    const double oracleNormalized = 8.0 * (uncorrectedPhysical - oracleNet.outputRange.first)
        / (oracleNet.outputRange.second - oracleNet.outputRange.first) - 4.0;
    QVERIFY(std::fabs(oracleNormalized - 0.659204125) < 2e-6);
}

TEST_CASE(allEngineDistanceGroupsIgnoreTheV1VrRatio)
{
    const std::string path = fixturePath("Data/xe214g02.pre");
    if (!std::filesystem::exists(path))
        QSKIP("xe214g02.pre precalc bank not present");

    scap::PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(path);
    QVERIFY(loaded.ok);
    const scap::PrecalcBank &bank = loaded.bank;

    // perfne_ writes its third argument into input variable 8, so a group that
    // does not list code 8 cannot depend on V1. The engine-out distances do
    // list it and the all-engine pair does not, which is what lets slots 25 and
    // 26 be reported before the V1 window is solved.
    for (const int groupCode : {11, 12, 13, 14, 17})
        QVERIFY2(bank.groupByCode(groupCode) != nullptr,
                 "expected the distance group to be present");
    const auto listsRatio = [&](int groupCode) -> bool {
        const std::vector<int> &codes = bank.groupByCode(groupCode)->inputCodes;
        return std::find(codes.begin(), codes.end(), 8) != codes.end();
    };
    QVERIFY(!listsRatio(11)); // all-engine take-off distance
    QVERIFY(!listsRatio(13)); // all-engine take-off run
    QVERIFY(listsRatio(12));  // engine-out take-off distance
    QVERIFY(listsRatio(14));  // engine-out take-off run
    QVERIFY(listsRatio(17));  // accelerate-stop distance

    // TEST_1 at its reported take-off weight, the query the engine builds for
    // that case. Only variable 8 moves between the two evaluations.
    std::unordered_map<int, double> in{
        {2, 2.0},     {3, 15.4635}, {4, 71.3084}, {5, 1.0289},
        {6, 0.0040},  {7, 74000.0}, {9, 1.16878}, {14, 1.0},
        {16, 1.0},    {29, 0.0414}, {11, 0.0},    {12, 0.0},
        {30, 1.0},    {31, 1.0},    {32, 0.0}};

    const auto evaluateAt = [&](int groupCode, double ratio) -> double {
        in[8] = ratio;
        bool ok = false;
        const double value = bank.evaluateGroup(groupCode, in, &ok,
                                                scap::NeuralActivation::SoftSign);
        return ok ? value : std::numeric_limits<double>::quiet_NaN();
    };

    // The V1/VR window TEST_1 reports runs from 0.89567 to 1.0.
    for (const int groupCode : {11, 13}) {
        const double low = evaluateAt(groupCode, 0.89567);
        const double high = evaluateAt(groupCode, 1.0);
        QVERIFY(std::isfinite(low));
        QCOMPARE(low, high);
    }
    // The engine-out run moves by well over a hundred metres across the same
    // window, so the invariance above is a property of those groups and not of
    // the query.
    QVERIFY(std::fabs(evaluateAt(14, 0.89567) - evaluateAt(14, 1.0)) > 100.0);
}

TEST_CASE(queriesPrecalcGroupByCode)
{
    const std::string path = fixturePath("Data/xe214g02.pre");
    if (!std::filesystem::exists(path))
        QSKIP("xe214g02.pre precalc bank not present");

    scap::PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(path);
    QVERIFY(loaded.ok);
    const scap::PrecalcBank &bank = loaded.bank;

    // Group code 35 is the first group; assemble a physical query from its codes.
    const scap::PrecalcGroup *g = bank.groupByCode(35);
    QVERIFY(g != nullptr);
    QVERIFY(!g->inputCodes.empty());

    std::unordered_map<int, double> query;
    query[8] = 0.84;     // Mach / speed ratio
    query[9] = 1.20;     // V2/Vs ratio
    query[7] = 70000.0;  // weight
    query[3] = 15.0;     // temperature
    query[4] = 200.0;    // pressure altitude
    query[6] = 0.0;      // slope
    query[16] = 1.0;
    query[14] = 1.0;
    query[2] = 4.0;      // config

    bool ok = false;
    const double value = bank.evaluateGroup(35, query, &ok);
    QVERIFY2(ok, "Expected group 35 to evaluate");
    QVERIFY(std::isfinite(value));

    // A missing input code is reported rather than silently guessed.
    std::unordered_map<int, double> incomplete = query;
    incomplete.erase(7);
    bool ok2 = true;
    bank.evaluateGroup(35, incomplete, &ok2);
    QVERIFY(!ok2);

    // An unknown group code is reported too.
    bool ok3 = true;
    bank.evaluateGroup(9999, query, &ok3);
    QVERIFY(!ok3);
}

TEST_CASE(resolvesScapDataBundle)
{
    scap::ScapInput input;
    scap::ScapCase scapCase;
    scapCase.type = scap::CaseType::Takeoff;
    scapCase.stringFields["ACMDBI"] = "C:\\Airbus\\PEP\\Data\\ae214g02";
    scapCase.stringFields["MISCLA"] = "C:\\Airbus\\PEP\\Data\\xe214g02.pre";
    input.cases.push_back(scapCase);

    scap::ScapDataResolver resolver;
    const auto resolved = resolver.resolve(input, fixturePath("Data"));

    QVERIFY(resolved.ok);
    QVERIFY(resolved.bundle.files.size() >= 3);
    bool foundAircraft = false;
    bool foundLim = false;
    bool foundPrecalc = false;
    bool foundLimFailure = false;
    bool foundAeroSubbank = false;
    for (const scap::ResolvedDataFile &file : resolved.bundle.files) {
        foundAircraft = foundAircraft || file.role == "aircraft";
        foundLim = foundLim || file.role == "limits_sidecar";
        foundPrecalc = foundPrecalc || file.role == "precalc";
        foundLimFailure = foundLimFailure || file.role == "lim_landing_failure";
        foundAeroSubbank = foundAeroSubbank
            || (file.role == "aero_subbank"
                && file.parsedFormat.aircraftDatabase.databaseKind == "AERO"
                && !file.parsedFormat.aircraftDetails.labels.empty());
    }
    QVERIFY(foundAircraft);
    QVERIFY(foundLim);
    QVERIFY(foundPrecalc);
    QVERIFY(foundLimFailure);
    QVERIFY(foundAeroSubbank);
}

TEST_CASE(runsDataDrivenTakeoffEstimate)
{
    scap::ScapInput input;
    scap::ScapCase scapCase;
    scapCase.type = scap::CaseType::Takeoff;
    scapCase.numericBlocks["RWYD"][1] = 796.0;
    scapCase.numericBlocks["RWYD"][3] = 3000.0;
    scapCase.numericBlocks["XMET"][1] = 30.0;
    scapCase.numericBlocks["POPT"][8] = 1.13;
    scapCase.numericBlocks["POPT"][9] = 35.0;
    scapCase.numericBlocks["POPT"][24] = 85000.0;
    scapCase.stringFields["ACMDBI"] = "C:\\Airbus\\PEP\\Data\\ae214g02";
    scapCase.stringFields["MISCLA"] = "C:\\Airbus\\PEP\\Data\\xe214g02.pre";
    input.cases.push_back(scapCase);

    scap::ScapEngine engine;
    scap::ScapEngine::RunOptions options;
    options.dataDirectory = fixturePath("Data");
    const auto run = engine.run(input, options);

    QVERIFY(run.ok);
    QCOMPARE(run.result.type, scap::CaseType::Takeoff);
    QVERIFY(run.result.mainResults.size() >= 3);
    QVERIFY(run.result.mainResults.at(2).value > 100.0);
    QVERIFY(mapContains(run.result.sections, std::string("CLIMIT")));
    const auto values = scap::str::mapValue(run.result.sections, std::string("CLIMIT")).values;
    QVERIFY(values.size() >= 30);
    QVERIFY(values.at(3) > 1.0);
    QVERIFY(values.at(4) > 100.0);
    QCOMPARE(values.at(29), 70000.0);
}

TEST_CASE(computesDllTestInputWithoutGoldenReplay)
{
    scap::ScapInputParser inputParser;
    scap::ScapEngine engine;
    scap::ScapOutputParser outputParser;

    const std::vector<std::string> fixtureNames{"TEST_1", "TEST_2", "TEST_3"};

    for (const std::string &fixtureName : fixtureNames) {
        const auto parsedInput = inputParser.parseFile(fixturePath("DLL test/" + fixtureName + ".IN"));
        QVERIFY2(parsedInput.ok, fixtureName.c_str());

        scap::ScapEngine::RunOptions options;
        options.dataDirectory = fixturePath("Data");
        const auto run = engine.run(parsedInput.input, options);

        QVERIFY2(run.ok, fixtureName.c_str());
        QVERIFY(run.result.rawOutput.empty());
        QVERIFY(run.result.mainResults.size() >= 28);
        QCOMPARE(run.result.mainResults.front().label, std::string("MAXIMUM TAKE-OFF WEIGHT"));
        QVERIFY(mapContains(run.result.sections, std::string("CLIMIT")));
        QVERIFY(scap::str::mapValue(run.result.sections, std::string("CLIMIT")).values.size() >= 100);
        QVERIFY(mapContains(run.result.sections, std::string("RWYSEG")));
        QVERIFY(mapContains(run.result.sections, std::string("FIRSEG")));
        QVERIFY(mapContains(run.result.sections, std::string("SECSEG")));

        scap::ScapOutputWriter writer;
        const std::string generated = writer.writeTextOutput(run.result);
        QVERIFY(scap::str::contains(generated, "**************** MAIN RESULTS"));
        QVERIFY(scap::str::contains(generated, "MAXIMUM TAKE-OFF WEIGHT"));
        QVERIFY(scap::str::contains(generated, "---------- CLIMIT"));
        QVERIFY(scap::str::contains(generated, "---------- RWYSEG"));

        const auto golden = outputParser.parseTextOutputFile(fixturePath("DLL test/" + fixtureName + ".OUT"));
        QVERIFY(golden.ok);
        QVERIFY(std::fabs(golden.result.mainResults.at(0).value - run.result.mainResults.at(0).value) < 100.0);
        QVERIFY(std::fabs(golden.result.mainResults.at(1).value - run.result.mainResults.at(1).value) < 0.001);
        QVERIFY(std::fabs(golden.result.mainResults.at(2).value - run.result.mainResults.at(2).value) < 5.0);
        QVERIFY(std::fabs(golden.result.mainResults.at(3).value - run.result.mainResults.at(3).value) < 1.0);
        QVERIFY(std::fabs(golden.result.mainResults.at(4).value - run.result.mainResults.at(4).value) < 0.02);
        // On these fixtures the brake-energy weights come out equal to the
        // take-off weight, so they inherit its tolerance rather than a tighter
        // one of their own.
        for (const std::size_t brakeIndex : {std::size_t{8}, std::size_t{14}, std::size_t{20}}) {
            const double expected = golden.result.mainResults.at(brakeIndex).value;
            const double actual = run.result.mainResults.at(brakeIndex).value;
            QVERIFY((expected > 1e20 && actual > 1e20) || std::fabs(expected - actual) < 100.0);
        }
        // Tire speed saturates at the XE214 bank ceiling.
        QVERIFY(std::fabs(golden.result.mainResults.at(22).value - run.result.mainResults.at(22).value) < 0.05);
        // TEST_1's field limit carries 58 kg since the declared distances were
        // put in their right slots. That moved the bank solve across the gate
        // that used to hand this case back to the fitted heuristic, so the
        // number is now the bank's own rather than a fitted one.
        QVERIFY(std::fabs(golden.result.mainResults.at(23).value - run.result.mainResults.at(23).value) < 100.0);
        // FSG still drifts ~76 kg on TEST_3; the heuristic gradient path is
        // what the biroot_/siopta_ reverse is meant to replace.
        QVERIFY(std::fabs(golden.result.mainResults.at(25).value - run.result.mainResults.at(25).value) < 100.0);
        QVERIFY(std::fabs(golden.result.mainResults.at(26).value - run.result.mainResults.at(26).value) < 20.0);
    }
}

TEST_CASE(solvesWeightLimitRootsByBisection)
{
    scap::WeightLimitSolver solver;
    scap::WeightRootProblem problem;
    problem.lowerWeightKg = 37000.0;
    problem.upperWeightKg = 90000.0;
    problem.targetValue = 1.0;
    problem.weightToleranceKg = 0.001;
    // Monotone decreasing residual that crosses the target at 62000 kg.
    problem.valueAtWeight = [](double weight) { return 2.0 - weight / 62000.0; };
    const double solved = solver.solve(problem);
    QVERIFY(std::fabs(solved - 62000.0) < 0.05);

    problem.valueAtWeight = [](double) { return 5.0; };
    QVERIFY(std::isnan(solver.solve(problem)));
}

// One recorded run of the original biroot_ solve for WEIGHT LIMITED BY FSG:
// the bracket it started from, the trial weights it evaluated in order with
// their residuals, and the weight the run went on to report. Sorted samples
// let the replay interpolate the residual between the recorded points.
struct BirootRun {
    const char *name;
    std::vector<std::pair<double, double>> samples;
    std::vector<double> trials;
    double reportedWeightKg;
};

TEST_CASE(replaysBirootFirstSegmentIteration)
{
    // biroot_ drives wflita_ over [XLOW, XUP] towards Y0 = 1798 with
    // PRECIX = PRECIY = 1. Both cases stop on the ordinate: the first trial
    // whose residual lands within 1 of the target is the answer, and it is
    // exactly what the run prints as WEIGHT LIMITED BY FSG.
    const std::vector<BirootRun> runs = {
        {"TEST_1",
         {{78755.3672, 752.306274},
          {82967.3359, 1191.74951},
          {84351.6953, 1572.31506},
          {84752.9375, 1756.62195},
          {84822.8516, 1794.64014},
          {84828.5078, 1797.77661},
          {86163.8281, 2591.5835}},
         {82967.3359, 84351.6953, 84752.9375, 84822.8516, 84828.5078},
         84828.508},
        {"TEST_2",
         {{74012.4688, 589.75122},
          {80492.9922, 1011.51178},
          {82638.6953, 1459.01355},
          {83291.6641, 1716.35730},
          {83434.6016, 1795.73584},
          {83438.5625, 1798.10700},
          {84860.0156, 2612.19873}},
         {80492.9922, 82638.6953, 83291.6641, 83434.6016, 83438.5625},
         83438.555},
    };

    for (const BirootRun &run : runs) {
        std::vector<double> visited;
        scap::WeightLimitSolver solver;
        scap::WeightRootProblem problem;
        problem.lowerWeightKg = run.samples.front().first;
        problem.upperWeightKg = run.samples.back().first;
        problem.targetValue = 1798.0;
        problem.weightToleranceKg = 1.0;
        problem.valueTolerance = 1.0;
        problem.valueAtWeight = [&](double weight) {
            visited.push_back(weight);
            const auto &samples = run.samples;
            for (std::size_t i = 1; i < samples.size(); ++i) {
                if (weight <= samples[i].first) {
                    const double span = samples[i].first - samples[i - 1].first;
                    const double share = (weight - samples[i - 1].first) / span;
                    return samples[i - 1].second
                        + share * (samples[i].second - samples[i - 1].second);
                }
            }
            return samples.back().second;
        };

        const double solved = solver.solve(problem);

        // Two bracket probes, then exactly the trials the original made:
        // false position with no bisection safeguard.
        QCOMPARE(visited.size(), run.trials.size() + 2);
        for (std::size_t i = 0; i < run.trials.size(); ++i)
            QVERIFY(std::fabs(visited.at(i + 2) - run.trials.at(i)) < 0.05);
        QVERIFY(std::fabs(solved - run.reportedWeightKg) < 0.05);
    }
}

// Two calls into dwcata_ recorded from the TEST_1 feasibility loop: the 45
// constraint margins and per-kilogram rates it was handed, and the step and
// limitation code it produced. Both steps were confirmed independently by
// watching setwai_, which shows the run moving 63500 -> 75090.12 and then
// 77856.35 -> 78001.40.
struct DwcataCall {
    const char *name;
    std::vector<double> margins;
    std::vector<double> rates;
    double stepKg;
    int limitationCode;
};

TEST_CASE(selectsWeightStepTheWayDwcataDoes)
{
    const std::vector<DwcataCall> calls = {
        {"first feasibility step",
         {-0.269989967, 0.0, -2682.51294, -2407.15576, -26.2557907, -28.7795944, -7.63920975,
          -8.46567154, 0.61967504, -1e+10, -0.0351371244, -0.0333528966, -1964.67004,
          -2040.72009, -0.350035727, -0.413123369, -10.0734749, -2585.41455, -2419.81152,
          -0.160000026, 0.0, -1e+10, -1e+10, -1e+10, -1475.77893, -16.8772354, -1e+10,
          -103.641396, -1e+10, -1397.93677, -0.523593724, -0.523593724, -0.523593724, -1e+10,
          -34.7379684, -9999932.0, -9999932.0, -10000066.0, -70.394104, -10000066.0,
          -70.394104, -928.007996, -70.9919891, -1e+10, -123.460648},
         {0.0, 0.0, 0.0435412601, 0.0378674306, 0.000583267189, 0.000601692183,
          -0.000656433112, -0.000584259047, -1.91721319e-05, 0.0, 2.22945596e-06,
          2.1960027e-06, 0.0583679192, 0.0574182123, 1.73938279e-05, 1.69211635e-05,
          -0.000714759808, 0.0497753918, 0.0420397967, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0733679235,
          -0.000656433112, 0.0, 7.21740726e-05, 0.0, 0.0135301212, 0.0, 0.0, 0.0, 0.0,
          0.000449562067, 0.000656433112, 0.0, 0.0, -0.000584259047, -0.000656433112,
          -0.000584259047, 0.000587348943, -0.000587348943, 0.0, 0.0106522366},
         11590.1151, 45},
        {"third feasibility step",
         {-0.263610482, -0.00637948513, -1979.38745, -1716.9541, -17.9052353, -20.1166992,
          -16.9651451, -16.7600899, -0.030451579, -1e+10, -0.00950902328, -0.00798363425,
          -1005.98853, -1100.45508, -0.071008265, -0.141444027, -19.9585228, -1596.22363,
          -1644.60986, -0.160000026, 0.0, -1e+10, -1e+10, -1e+10, -526.921997, -26.2031708,
          -1e+10, -102.609879, -1e+10, -999.348022, -0.523593724, -0.523593724, -0.523593724,
          -1e+10, -27.9359818, -9999923.0, -9999923.0, -10000075.0, -78.6885223, -10000075.0,
          -78.6885223, -919.646362, -79.3536224, -1e+10, -0.945505142},
         {0.0, 0.0, 0.0534948744, 0.0511993393, 0.000516166678, 0.000542106631, -0.00057121279,
          -0.000421714794, -1.16652345e-05, 0.0, 1.48941763e-06, 1.48534775e-06, 0.0707165524,
          0.0693786591, 2.01928615e-05, 1.91289182e-05, -0.000595893885, 0.112319335,
          0.0750744641, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0629644766, -0.00057121279, 0.0,
          0.000149497981, 0.0, 0.0675366223, 0.0, 0.0, 0.0, 0.0, 0.000435943599, 0.00057121279,
          0.0, 0.0, -0.000421714794, -0.00057121279, -0.000421714794, 0.000426101673,
          -0.000426101673, 0.0, 0.0065186834},
         145.045415, 45},
    };

    for (const DwcataCall &call : calls) {
        const scap::WeightStep step =
            scap::selectWeightStep(call.margins.data(), call.rates.data(),
                                   static_cast<int>(call.margins.size()));
        QCOMPARE(step.limitationCode, call.limitationCode);
        QVERIFY(std::fabs(step.deltaKg - call.stepKg) < 0.001);
    }

    // Slot 20 in both calls carries the V1/VR floor, a margin of -0.16 against
    // a rate of zero. Weight cannot move it, so dwcata_ skips it rather than
    // dividing by zero, and with every rate flat nothing binds at all.
    std::vector<double> flat(calls.front().rates.size(), 0.0);
    const scap::WeightStep idle =
        scap::selectWeightStep(calls.front().margins.data(), flat.data(),
                               static_cast<int>(flat.size()));
    QCOMPARE(idle.limitationCode, 0);
    QCOMPARE(idle.deltaKg, scap::NoSolutionSentinel);
}

// A group's networks are cut into one block per runway condition, and a run
// answers out of a single block throughout. This pins the block arithmetic and
// the condition each traced run selected.
TEST_CASE(cutsPrecalcGroupsIntoOneBlockPerRunwayCondition)
{
    scap::PrecalcNetworkLoader loader;
    const auto loaded = loader.loadFile(fixturePath("Data/xe214g02.pre"));
    QVERIFY(loaded.ok);
    const scap::PrecalcBank &bank = loaded.bank;

    for (const scap::PrecalcGroup &group : bank.groups)
        QCOMPARE(group.networksPerBlock() * group.blockCount(), group.networkCount);

    // The groups the takeoff run asks its questions of cover all thirteen
    // conditions; the ones that do not depend on the runway hold one block.
    const scap::PrecalcGroup *field = bank.groupByCode(11);
    QVERIFY(field != nullptr);
    QCOMPARE(field->blockCount(), 13);
    QCOMPARE(field->networksPerBlock(), 11);
    const scap::PrecalcGroup *stopping = bank.groupByCode(17);
    QVERIFY(stopping != nullptr);
    QCOMPARE(stopping->blockCount(), 13);
    QCOMPARE(stopping->networksPerBlock(), 22);
    const scap::PrecalcGroup *vmu = bank.groupByCode(9);
    QVERIFY(vmu != nullptr);
    QCOMPARE(vmu->blockCount(), 1);

    // The condition codes the traced runs landed on: a dry runway answers out
    // of the block listed under code 1, a wet one under code 2, and the two
    // contaminated states that could be traced under codes 7 and 9.
    QCOMPARE(stopping->blockForConditionCode(1), 0);
    QCOMPARE(stopping->blockForConditionCode(2), 1);
    QCOMPARE(stopping->blockForConditionCode(7), 6);
    QCOMPARE(stopping->blockForConditionCode(9), 8);

    struct AsdCase {
        const char *name;
        double qnhHpa, elevationFt, oatC, headwindKt, slopePercent;
        double configCode, packs, antiIce, obstacleM;
        double weightKg, v2VsRatio, v1VrRatio;
        double tracedEngineOut;
        int conditionCode;
    };

    // Both rows are the value the original stored for group 17 at the weight it
    // reports, recovered by pairing traced perfne_ calls with the aadine_ that
    // files each answer away.
    const AsdCase cases[] = {
        {"TEST_1", 1019, 621, 15, -2, -0.030, 2.0, 2.0, 1.0, 1785,
         78755.359, 1.1755266, 1.0, 2961.191, 1},
        {"TEST_4", 960, 1463, 44, -15, -1.0, 4.0, 2.0, 1.0, 1678,
         49740.32, 1.2071048, 0.96894759, 2495.345, 2},
    };

    for (const AsdCase &c : cases) {
        const double pressureAltM =
            scap::pressureAltitudeM(c.qnhHpa * 100.0, c.elevationFt * 0.3048);
        std::unordered_map<int, double> in;
        in[2] = c.configCode;
        in[3] = c.oatC - (15.0 - 0.0065 * pressureAltM);
        in[4] = pressureAltM;
        in[5] = -c.headwindKt * 0.514444;
        in[6] = c.slopePercent / 100.0;
        in[7] = c.weightKg;
        in[8] = c.v1VrRatio;
        in[9] = c.v2VsRatio;
        in[11] = c.obstacleM;
        in[12] = c.obstacleM;
        in[14] = c.antiIce;
        in[16] = c.packs;
        in[30] = 1.0;
        in[31] = 1.0;
        in[32] = 0.0;
        bool ok = false;
        const double gradient = bank.evaluateGroup(22, in, &ok);
        in[29] = ok ? gradient : 0.024;

        const int block = stopping->blockForConditionCode(c.conditionCode);
        QVERIFY2(block >= 0, c.name);
        bool got = false;
        const double value =
            bank.evaluateGroup(17, in, &got, scap::NeuralActivation::SoftSign, block);
        QVERIFY2(got, c.name);
        const double relativeMiss = std::fabs(value - c.tracedEngineOut) / c.tracedEngineOut;

        // On a dry runway the block network is the whole answer and lands on
        // the traced value exactly. On the wet one the runway refinement runs
        // on top of it and brings a sixth back, leaving well under a percent
        // against inputs that are themselves reconstructed.
        QVERIFY2(relativeMiss < (c.conditionCode == 1 ? 0.001 : 0.01), c.name);
    }

    // Of the groups a takeoff run asks, the four that carry a runway refinement
    // are exactly the four that any traced run ever refined, and it sits in the
    // same place in each. The two landing groups carry one too, which no
    // takeoff reaches.
    for (const scap::PrecalcGroup &group : bank.groups) {
        const bool braking = group.code == 17 || group.code == 18 || group.code == 19
            || group.code == 20;
        const bool landing = group.code == 58 || group.code == 59;
        const scap::PrecalcGroup::Refinement *refinement = group.runwayRefinement();
        if (!braking && !landing) {
            QVERIFY(refinement == nullptr);
            continue;
        }
        QVERIFY(refinement != nullptr);
        QCOMPARE(refinement->offsetInBlock, braking ? 6 : 5);
        QCOMPARE(static_cast<int>(group.refinements.size()), group.networksPerBlock() - 1);
    }
}

// Two calls into qnhpat_ recorded from traced runs, with the arguments as the
// original received them — pressure already in pascals, elevation already in
// metres — and the value it returned in st(0).
TEST_CASE(convertsQnhToPressureAltitudeTheWayQnhpatDoes)
{
    struct QnhpatCall {
        const char *name;
        double pressurePa;
        double elevationM;
        double pressureAltitudeM;
    };

    const QnhpatCall calls[] = {
        {"TEST_1, QNH 1019 above a 621 ft field", 101900.0, 189.2808, 141.525925},
        {"TEST_4, QNH 960 above a 1463 ft field", 96000.0, 445.9224, 898.928711},
    };

    for (const QnhpatCall &call : calls) {
        const double answer = scap::pressureAltitudeM(call.pressurePa, call.elevationM);
        QVERIFY(std::fabs(answer - call.pressureAltitudeM) < 1e-3);
    }

    // A pressure above standard puts the field below its own elevation, and
    // TEST_1 is the case that shows it: 1019 hPa pulls 189.28 m down to 141.53.
    QVERIFY(calls[0].pressureAltitudeM < calls[0].elevationM);
    // TEST_4 is the opposite and is why it diverges most: 960 hPa adds 453 m.
    QVERIFY(std::fabs((calls[1].pressureAltitudeM - calls[1].elevationM) - 453.0) < 1.0);

    // Standard pressure must leave the elevation untouched.
    QVERIFY(std::fabs(scap::pressureAltitudeM(101325.0, 500.0) - 500.0) < 1e-2);

    // The two branches meet at the tropopause without a step.
    const double justAbove = scap::pressureAltitudeM(22632.04, 0.0);
    const double justBelow = scap::pressureAltitudeM(22632.03, 0.0);
    QVERIFY(std::fabs(justAbove - justBelow) < 1.0);
}

// Two calls into molita_ recorded from TEST_1, one per report field: the
// constraint margins and the bounds from calcta_ it was handed, the relative
// closeness it computed, and the two lists it came out with. The first call
// carries a seed of 45 that the priority order cannot produce on its own,
// because ouprta_ found it with its own scan; the second is the one that
// leaves a constraint in the close list rather than the active one.
struct MolitaCall {
    const char *name;
    std::vector<double> margins;
    std::vector<double> bounds;
    std::vector<double> relative;
    int seed;
    std::vector<int> active;
    std::vector<int> close;
};

TEST_CASE(ranksLimitationsTheWayMolitaDoes)
{
    const std::vector<MolitaCall> calls = {
        {"first report field, seeded from the scan",
         {-0.224473715, -0.0455162525, -1798.91968, -1527.0166, -14.8280563, -16.8948746,
          -20.3300591, -19.9443092, -2.77299333, -1e+10, -0.00997995399, -0.00905167125,
          -738.70874, -832.211426, 0, -0.0734698176, -23.3958549, -1477.34131, -1509.69385,
          -0.160000026, 0, -1e+10, -0.0168613121, -1e+10, -597.5177, -1e+10, -1e+10,
          -102.429184, -0.60225445, -1045.69373, -0.523593724, -0.523593724, -0.523593724,
          -1e+10, -25.1697845, -9999920, -9999920, -10000078, -81.8727417, -10000078,
          -81.8727417, -916.436096, -82.5639267, -1e+10, -0.0153007507},
         {-1.39999998, 1.13001001, -4099.8999, -3699.8999, -100.574165, -100.574165, 59.1235008,
          61.9384346, 0, 0, 4.99999987e-06, 0.0240003932, -3699.8999, -3699.8999, -0.999949992,
          -0.999949992, 55.2006798, -4099.8999, -3699.8999, 0.839999974, -1, 0.00200000009,
          0.0120044248, 0.0120044248, 457.300018, 49.8854752, 0, -100, 0.101000004, -1798,
          -0.523593724, -0.523593724, -0.523593724, 17.0065899, -110.595551, -9999999,
          0.00999999978, -0.00999999978, 0.00999999978, -9999999, 0.00999999978, -999, 0,
          10.7180004, 10.7180004},
         {0.160338372, 0.0402795114, 0.438771605, 0.412718356, 0.147434041, 0.167984232,
          0.343857497, 0.322002143, 0.277299345, 1e+09, 0.498997688, 0.37714678, 0.199656412,
          0.224928096, 0, 0.0734734908, 0.423832744, 0.360335946, 0.408036411, 0.190476224, 0,
          4.99999991e+12, 1.40459144, 8.33026195e+11, 1.30662072, 200459152, 1e+09, 1.02429187,
          5.96291494, 0.581587195, 1, 1, 1, 588007360, 0.227584064, 0.999992073, 999992000,
          1.00000781e+09, 8.18727398, 1.00000787, 8.18727398, 0.917353451, 8.25639248, 0, 0},
         45, {15}, {}},
        {"third report field, which fills the close list",
         {0, 0, -1423.91333, -1158.17358, -212.81926, -214.746674, -23.7737694, -23.2433739,
          -2.9524138, -1e+10, -1e+10, -0.048773855, -355.531982, -454.376465, -1.89132798,
          -1.96592355, -25.7192497, -4.96435547, -577.604248, -0.144102097, -0.0158979297,
          -1e+10, -1e+10, -1e+10, -1e+10, -1e+10, -1e+10, -102.284538, -0.368039936,
          -0.0122070312, -0.523593724, -0.523593724, -0.523593724, -1e+10, -22.4471893,
          -9999917, -9999916, -10000082, -85.1718063, -10000082, -85.1718063, -913.110474,
          -85.8895493, 0, 0},
         {-1.17552626, 1.17552626, -4099.8999, -3699.8999, -301.742493, -301.742493, 59.1235008,
          61.9384346, 0, 0, -99.9999924, -0.0239903945, -3699.8999, -3699.8999, -2.99994993,
          -2.99994993, 55.2006798, -4099.8999, -3699.8999, 0.839999974, -1, 0.00200000009,
          -0.0119944243, -0.0119944243, -457.100006, 49.8854752, 0, -100, 0.101000004, -1798,
          -0.523593724, -0.523593724, -0.523593724, 17.0065899, -110.595551, -9999999,
          0.00999999978, -0.00999999978, 0.00999999978, -9999999, 0.00999999978, -999, 0,
          -89.3064041, 0},
         {0, 0, 0.347304404, 0.313028365, 0.705300927, 0.711688519, 0.402103543, 0.375265777,
          0.295241386, 1e+09, 100000008, 2.03305769, 0.096092321, 0.122807771, 0.630453169,
          0.655318797, 0.465922713, 0.00121084799, 0.156113476, 0.171550125, 0.0158979297,
          4.99999991e+12, 8.33720746e+11, 8.33720746e+11, 21877050, 200459152, 1e+09,
          1.02284539, 3.64395952, 6.78922743e-06, 1, 1, 1, 588007360, 0.202966481, 0.999991775,
          999991616, 1.00000819e+09, 8.51718044, 1.00000834, 8.51718044, 0.914024472,
          8.58895493, 0, 0},
         0, {30}, {18}},
    };

    for (const MolitaCall &call : calls) {
        const int count = static_cast<int>(call.margins.size());
        const std::vector<double> relative =
            scap::relativeMargins(call.margins.data(), call.bounds.data(), count);
        QCOMPARE(relative.size(), call.relative.size());
        // The original works in single precision, so compare relatively; the
        // entries span twelve orders of magnitude.
        for (std::size_t i = 0; i < relative.size(); ++i) {
            const double expected = call.relative.at(i);
            const double scale = std::max(std::fabs(expected), 1e-6);
            QVERIFY(std::fabs(relative.at(i) - expected) <= 1e-5 * scale);
        }

        const scap::LimitationLists lists = scap::selectLimitations(relative, call.seed);
        std::vector<int> expectedActive;
        if (call.seed > 0)
            expectedActive.push_back(call.seed);
        for (int position : call.active)
            expectedActive.push_back(position);
        QCOMPARE(lists.active, expectedActive);
        QCOMPARE(lists.close, call.close);
    }

    // Position 11 is the one place a bound too small to divide by is scaled up
    // rather than down. In the first call its bound is 5e-6, and molita_ puts
    // 0.499 in the slot instead of dividing by something near zero.
    const MolitaCall &seeded = calls.front();
    QVERIFY(std::fabs(seeded.bounds.at(10)) < 1e-4);
    QVERIFY(std::fabs(seeded.relative.at(10)
                      - std::fabs(seeded.margins.at(10) * 50.0)) < 1e-6);

    // Position 9's bound is zero in the same call, and there the fallback runs
    // the other way, dividing by ten.
    QCOMPARE(seeded.bounds.at(8), 0.0);
    QVERIFY(std::fabs(seeded.relative.at(8)
                      - std::fabs(seeded.margins.at(8) / 10.0)) < 1e-6);
}

TEST_CASE(translatesConstraintPositionsTheWayScaptaDoes)
{
    // Every pair below is a constraint molita_ left in ACTCON on a fixture set
    // against the code that fixture's report prints, so the table is anchored
    // at both ends rather than read off the binary alone.
    QCOMPARE(scap::reportedLimitationCode(45), 19);  // TEST_1, first
    QCOMPARE(scap::reportedLimitationCode(15), 12);  // TEST_1, second
    QCOMPARE(scap::reportedLimitationCode(46), 19);  // TEST_2, first
    QCOMPARE(scap::reportedLimitationCode(13), 6);   // TEST_2 and TEST_3, second

    // Distinct constraints collapsing onto one printed code is the table's
    // whole point, and it is why the printed code cannot be inverted.
    QCOMPARE(scap::reportedLimitationCode(5), scap::reportedLimitationCode(6));
    QCOMPARE(scap::reportedLimitationCode(7), scap::reportedLimitationCode(8));
    QCOMPARE(scap::reportedLimitationCode(15), scap::reportedLimitationCode(16));

    // The obstacle band has no fixed length: scapta_ tests the position against
    // its lower edge instead of indexing a table that ends somewhere.
    for (int constraint = scap::FirstObstacleConstraint;
         constraint < scap::FirstObstacleConstraint + 40; ++constraint)
        QCOMPARE(scap::reportedLimitationCode(constraint), 19);

    // Positions the report never names come back zero, and nothing outside the
    // vector resolves to a code at all.
    QCOMPARE(scap::reportedLimitationCode(1), 0);
    QCOMPARE(scap::reportedLimitationCode(10), 0);
    QCOMPARE(scap::reportedLimitationCode(0), 0);
    QCOMPARE(scap::reportedLimitationCode(-3), 0);
}

TEST_CASE(turnsTest4sOwnMarginsIntoItsPrintedCodes)
{
    // siopta_$TABOPT and siopta_$MARGIN, watched at the last balota_ call of
    // TEST_4, so this runs the whole chain on the original's own numbers
    // rather than on a stage of it we reconstructed.
    static const double value[] = {
        1.20709884, -1.20709884, 1354.73303, 1233.89014, 80.0439606, 77.5909958, -58.2556839,
        -61.9085503, -3.80842233, -1e+10, -0.0554256141, -0.0759848058, 2499.57397, 2281.052,
        0.542181969, 0.483369619, -54.3893318, 1272.59583, 1272.59583, -0.968945622, 0.968945622,
        -1e+10, -1e+10, -1e+10, -2238.42627, -56.4465904, -1e+10, -3.65286636, -1e+10, 311.284027,
        0, 0, 0, -1e+10, 67.1487198, 56.4465904, -9999941, -10000057, -61.9085503, -58.2556839,
        -61.9085503, 68.509697, -68.509697, -1e+10, -140.404846, -151.115402};
    static const double margin[] = {
        0, 0, -865.16687, -986.009766, -20.5303879, -22.9833527, -0.0157203674, -0.895729065,
        -3.80842233, -1e+10, -100.05542, -0.0999751985, -0.325927734, -218.8479, -0.457768023,
        -0.516580343, -0.00516891479, -947.304077, -947.304077, -0.128945649, -0.0310543776,
        -1e+10, -1e+10, -1e+10, -2695.52637, -5.31723785, -1e+10, -103.652863, -1e+10, -1486.71594,
        -0.523593724, -0.523593724, -0.523593724, -1e+10, -28.013504, -9999943, -9999941,
        -10000057, -61.8985519, -10000057, -61.8985519, -930.490295, -68.509697, -1e+10,
        -123.590851, -134.301407};
    constexpr int count = static_cast<int>(sizeof value / sizeof *value);
    static_assert(count == static_cast<int>(sizeof margin / sizeof *margin), "paired vectors");

    // A margin is the value less its limit, which is what makes the vector
    // readable: slot 13 is the accelerate-stop distance against the declared
    // 2500, and slots 20 and 21 are the two sides of the V1/VR window.
    std::vector<double> bound(count);
    for (int i = 0; i < count; ++i)
        bound[i] = static_cast<float>(value[i] - margin[i]);
    QVERIFY(std::fabs(bound.at(12) - 2499.8999) < 1e-3);
    QVERIFY(std::fabs(bound.at(19) + 0.840) < 1e-6);   // -K1MIN from the deck
    QVERIFY(std::fabs(bound.at(20) - 1.000) < 1e-6);   //  K1MAX from the deck

    // The report prints 0.96894759. This is watched at balota_'s entry, a step
    // short of that, so it agrees to six figures rather than bit for bit.
    QVERIFY(std::fabs(value[20] - 0.96894759) < 3e-6);

    const std::vector<double> relative = scap::relativeMargins(margin, bound.data(), count);
    const scap::LimitationLists lists = scap::selectLimitations(relative, 0);

    // Nothing binds by being nearest zero: slot 17 is the tightest of the
    // three and still prints second, because the priority order puts the
    // accelerate-stop slot ahead of it.
    QCOMPARE(lists.active, (std::vector<int>{13, 17, 7}));
    QVERIFY(lists.close.empty());
    QCOMPARE(scap::reportedLimitationCode(lists.active.at(0)), 6); // FIRST  in TEST_4.OUT
    QCOMPARE(scap::reportedLimitationCode(lists.active.at(1)), 9); // SECOND in TEST_4.OUT
}

TEST_CASE(picksTheObstacleTheReportLeadsWith)
{
    // The obstacle band of siopta_$TABOPT and siopta_$MARGIN, watched at the
    // last balota_ call of each fixture the harness can run. The band is one
    // entry per obstacle in the deck, so its length varies; TEST_4's deck
    // declares OBSD(1) = 4 and fills four slots.
    struct Band {
        const char *fixture;
        std::vector<double> values;
        std::vector<double> margins;
        int wantedSeed; // 0 when no obstacle is near enough to lead the report
    };
    const std::vector<Band> bands = {
        {"DLL TEST_1", {-10.7333012}, {-0.0153007507}, 45},
        {"DLL TEST_2", {-17.3310566, -16.814043}, {-0.517057419, -4.38690186e-05}, 46},
        {"DLL TEST_3", {-16.8285351, -40.8467255}, {-0.0145359039, -24.0327263}, 45},
        {"EXE TEST_4",
         {-140.404846, -151.115402, -154.595566, -172.791092},
         {-123.590851, -134.301407, -137.78157, -155.977097},
         0},
    };

    for (const Band &band : bands) {
        const int count = scap::FirstObstacleConstraint - 1
            + static_cast<int>(band.values.size());
        std::vector<double> margins(static_cast<std::size_t>(count), 0.0);
        std::vector<double> bounds(static_cast<std::size_t>(count), 0.0);
        for (std::size_t i = 0; i < band.values.size(); ++i) {
            const std::size_t at = static_cast<std::size_t>(scap::FirstObstacleConstraint - 1) + i;
            margins[at] = band.margins.at(i);
            bounds[at] = static_cast<float>(band.values.at(i) - band.margins.at(i));
        }
        QCOMPARE(scap::obstacleSeed(margins.data(), bounds.data(), count), band.wantedSeed);
    }

    // TEST_1's obstacle is 0.00143 from its bound, outside the active threshold
    // of 0.001, and the report still leads with it. So the scan is held only to
    // the wider threshold, which is what separates it from the priority walk.
    const std::vector<double> lone = {-0.0153007507};
    const double loneBound = static_cast<float>(-10.7333012 + 0.0153007507);
    std::vector<double> margins(scap::FirstObstacleConstraint, 0.0);
    std::vector<double> bounds(scap::FirstObstacleConstraint, 0.0);
    margins.back() = lone.front();
    bounds.back() = loneBound;
    QVERIFY(std::fabs(lone.front() / loneBound) > 0.001);
    QCOMPARE(scap::obstacleSeed(margins.data(), bounds.data(), scap::FirstObstacleConstraint),
             scap::FirstObstacleConstraint);

    // Every obstacle prints the same code, which is why the report names the
    // obstacle separately from the code.
    QCOMPARE(scap::reportedLimitationCode(45), 19);
    QCOMPARE(scap::reportedLimitationCode(48), 19);
}

TEST_CASE(addsTwentyFeetWhenTheScreenIsFifteen)
{
    // incota_$Z15FT / $M20FT. After ind5ta_ the base at obstta_+0x25c is
    // 10.668 m (35 ft). extra + base is 10.668 / 16.764; PRECHK(44) then
    // adds 0.05 m to the filed bound.
    QCOMPARE(scap::obstacleClearanceExtraMetres(35.0f), 0.0f);
    QCOMPARE(scap::obstacleClearanceExtraMetres(15.0f), scap::ScreenHeight20FtMetres);
    QVERIFY(std::fabs(scap::ScreenHeight35FtMetres - 10.668f) < 1e-4f);
    QVERIFY(std::fabs(scap::ScreenHeight35FtMetres +
                      scap::obstacleClearanceExtraMetres(35.0f) - 10.668f) < 1e-4f);
    QVERIFY(std::fabs(scap::ScreenHeight35FtMetres +
                      scap::obstacleClearanceExtraMetres(15.0f) - 16.764f) < 1e-4f);
}

TEST_CASE(filesComplementaryTakeoffWeightsFromSioptaPasses)
{
    // siop4.trace: last pass-1 files 49740.324 under slot 13 (printed 6);
    // first pass-2 files 62356.812. Linux .OUT then has MTOW = FLLW =
    // 49740.324 and OBS = 62356.812.
    const auto fieldLimited = scap::reportTakeoffWeights(49740.3242f, 13, 62356.8125f);
    QCOMPARE(scap::reportedLimitationCode(13), 6);
    QVERIFY(std::fabs(fieldLimited.mtowKg - 49740.3242f) < 1e-3f);
    QVERIFY(std::fabs(fieldLimited.fieldLengthLimitedKg - 49740.3242f) < 1e-3f);
    QVERIFY(std::fabs(fieldLimited.obstacleLimitedKg - 62356.8125f) < 1e-3f);

    // TEST_1: last pass-1 78755.367 under an obstacle slot (printed 19);
    // first pass-2 84828.891 is FLLW. OBS copies MTOW.
    const auto obstacleLimited = scap::reportTakeoffWeights(78755.367f, 45, 84828.891f);
    QCOMPARE(scap::reportedLimitationCode(45), 19);
    QVERIFY(std::fabs(obstacleLimited.mtowKg - 78755.367f) < 1e-3f);
    QVERIFY(std::fabs(obstacleLimited.fieldLengthLimitedKg - 84828.891f) < 1e-3f);
    QVERIFY(std::fabs(obstacleLimited.obstacleLimitedKg - 78755.367f) < 1e-3f);

    // TEST_2 last pass-1 used slot 46, same printed-19 copy as TEST_1.
    const auto test2 = scap::reportTakeoffWeights(74012.461f, 46, 81080.406f);
    QCOMPARE(scap::reportedLimitationCode(46), 19);
    QVERIFY(std::fabs(test2.mtowKg - 74012.461f) < 1e-3f);
    QVERIFY(std::fabs(test2.fieldLengthLimitedKg - 81080.406f) < 1e-3f);
    QVERIFY(std::fabs(test2.obstacleLimitedKg - 74012.461f) < 1e-3f);

    // siop4.trace balota_ arg3: 47, 13, 999, 999. 999 is the unpinned sentinel.
    QCOMPARE(scap::UnconstrainedConstraintTarget, 999);
    const int test4Targets[] = {47, 13, 999, 999};
    QCOMPARE(test4Targets[2], scap::UnconstrainedConstraintTarget);
    QCOMPARE(test4Targets[3], scap::UnconstrainedConstraintTarget);
    QVERIFY(test4Targets[1] != scap::UnconstrainedConstraintTarget);
}

TEST_CASE(startsFeastaAtTheAfmRangeMidpoint)
{
    // FINDINGS TEST_1 feasta_ loop opens at 63500 from (37000+90000)/2.
    QCOMPARE(scap::feastInitialWeightKg(37000.0f, 90000.0f, 37000.0f, 90000.0f),
             63500.0f);
    QCOMPARE(scap::feastInitialWeightKg(37000.0f, 90000.0f, 37000.0f, 60000.0f),
             60000.0f);
    QCOMPARE(scap::feastInitialWeightKg(37000.0f, 90000.0f, 70000.0f, 90000.0f),
             70000.0f);
}

TEST_CASE(probesCasntaWeightAtDuWThenShrinksToAfmMax)
{
    // casnta_$DUW / $DUK1 / $DUK2 DATA words at 0x6a6ccc / 0x6a6cc8 / 0x6a6cc4.
    QCOMPARE(scap::CasntaWeightProbeKg, 200.0f);
    QCOMPARE(scap::CasntaK1Probe, 0.001f);
    QCOMPARE(scap::CasntaK2Probe, 0.001f);

    // TEST_1 last reported MTOW 78755.37 sits 11244.63 kg below AFM max, so
    // DUW stays 200 and the trial is 200 kg above the base (FINDINGS: the
    // final latata_ weight is 200.01 above the printed answer).
    const auto midRange = scap::casntaWeightProbe(78755.367f, 90000.0f);
    QCOMPARE(midRange.deltaKg, 200.0f);
    QCOMPARE(midRange.trialWeightKg, 78755.367f + 200.0f);
    QCOMPARE(midRange.rateSign, 1.0f);

    // Remaining room smaller than DUW: shrink, land on AFM max, sign +1.
    const auto nearMax = scap::casntaWeightProbe(89950.0f, 90000.0f);
    QCOMPARE(nearMax.deltaKg, 50.0f);
    QCOMPARE(nearMax.trialWeightKg, 90000.0f);
    QCOMPARE(nearMax.rateSign, 1.0f);

    // At or above AFM max: casnta_+0x30e subtracts DUW and uses -1.0.
    const auto atMax = scap::casntaWeightProbe(90000.0f, 90000.0f);
    QCOMPARE(atMax.deltaKg, 200.0f);
    QCOMPARE(atMax.trialWeightKg, 89800.0f);
    QCOMPARE(atMax.rateSign, -1.0f);
}

TEST_CASE(dampsFeastaNewtonByAfmRoomAndHorizon)
{
    // feasta_$WEPRE / $MAXNBI / $NBITMA DATA words.
    QCOMPARE(scap::FeastHalf, 2.0f);
    QCOMPARE(scap::FeastWeightPrecisionKg, 100.0f);
    QCOMPARE(scap::FeastDampHorizon, 10);
    QCOMPARE(scap::FeastMaxOuterCount, 15);

    // +0x24f at the TEST_1 opening weight: (63500-37000)/2.
    QCOMPARE(scap::feastInitialStepScaleKg(63500.0f, 37000.0f), 13250.0f);

    // FINDINGS: 63500 -> 75090.12, remaining to 90000 is 26500, horizon
    // cap is 2*13250 = 26500, so the traced +11590 passes through.
    const float firstStep = 75090.12f - 63500.0f;
    QCOMPARE(scap::feastDampedNewtonKg(firstStep, 63500.0f, 90000.0f, 13250.0f, 0),
             firstStep);

    // Remaining room smaller than the Newton step: cap at AFM max.
    QCOMPARE(scap::feastDampedNewtonKg(200.0f, 89950.0f, 90000.0f, 13250.0f, 0),
             50.0f);

    // After 0xcc has been replaced by 2.0, iter=1: cap is 4*(10-1)/10 = 3.6.
    QCOMPARE(scap::feastDampedNewtonKg(200.0f, 78000.0f, 90000.0f, 2.0f, 1),
             4.0f * 9.0f / 10.0f);

    QVERIFY(scap::feastKeepIterating(100.0f, 1));
    QVERIFY(!scap::feastKeepIterating(99.0f, 1));
    QVERIFY(!scap::feastKeepIterating(100.0f, 15));
}

TEST_CASE(relaxesStictaNewtonByPointNineFiveThenAfmRoom)
{
    QCOMPARE(scap::StictaNewtonRelax, 0.95f);
    QCOMPARE(scap::StictaFineStopFraction, 0.001f);
    QCOMPARE(scap::StictaCoarseStopFraction, 0.006f);
    QCOMPARE(scap::StictaMaxInnerSteps, 10);

    // +0xafa: 1000 * 0.95, remaining to 90000 is huge, so 950 stands.
    QCOMPARE(scap::stictaRelaxedNewtonKg(1000.0f, 78000.0f, 90000.0f),
             1000.0f * 0.95f);
    // Remaining room smaller than the relaxed step: cap at AFM max.
    QCOMPARE(scap::stictaRelaxedNewtonKg(1000.0f, 89950.0f, 90000.0f), 50.0f);

    // Fine stop: jae when dW <= 0.001 * AFM span.
    QVERIFY(scap::stictaNewtonConverged(53000.0f * 0.001f, 53000.0f,
                                        scap::StictaFineStopFraction));
    QVERIFY(!scap::stictaNewtonConverged(53000.0f * 0.001f + 1.0f, 53000.0f,
                                         scap::StictaFineStopFraction));
    // Coarse stop at +0x3de uses 0.006 of the same span.
    QVERIFY(scap::stictaNewtonConverged(53000.0f * 0.006f, 53000.0f,
                                        scap::StictaCoarseStopFraction));
    QVERIFY(!scap::stictaNewtonConverged(400.0f, 53000.0f, scap::StictaCoarseStopFraction));
}

TEST_CASE(capsBalotaNewtonByAfmRoomThenThreeQuarters)
{
    QCOMPARE(scap::BalotaFineStopFraction, scap::StictaFineStopFraction);
    QCOMPARE(scap::BalotaNewtonRelax, scap::StictaNewtonRelax);
    QCOMPARE(scap::BalotaWeightPrecisionKg, 100.0f);
    QCOMPARE(scap::BalotaFicotaTen, 10.0f);
    QCOMPARE(scap::BalotaMaxOuterCount, 40);
    QCOMPARE(scap::balotaFicotaToleranceKg(), 10.0f);

    // +0x1275: remaining to 90000 is 11244.63, so a 200 kg step stands.
    QCOMPARE(scap::balotaCappedNewtonKg(200.0f, 78755.367f, 90000.0f), 200.0f);
    QCOMPARE(scap::balotaCappedNewtonKg(200.0f, 89950.0f, 90000.0f), 50.0f);

    // Fine threshold on this aeroplane: 0.001 * 53000, same jae as sticta_.
    QVERIFY(scap::balotaNewtonIsFine(53000.0f * 0.001f, 53000.0f));
    QVERIFY(!scap::balotaNewtonIsFine(53000.0f * 0.001f + 1.0f, 53000.0f));

    // +0x344a on a coarse step: 200 * 3/4 before the trial tocata_.
    QCOMPARE(scap::balotaThreeQuarterNewtonKg(200.0f), 150.0f);

    QVERIFY(scap::balotaKeepIterating(40));
    QVERIFY(!scap::balotaKeepIterating(41));
}

TEST_CASE(replaysDkcotaKStepBoundsAndTheStepsTheyClamp)
{
    QCOMPARE(scap::DkcotaStepOffset, 1.0e-4f);
    QCOMPARE(scap::DkcotaAgainstDivisor, 2.0f);
    QCOMPARE(scap::DkcotaWithDivisor, 4.0f);

    const auto close = [](float actual, float expected) {
        return std::fabs(actual - expected) <= 5.0e-9f + 1.0e-6f * std::fabs(expected);
    };

    // r_T4.trace 663: dkcota_(+0.009605646, -0.01074663). Both output pairs
    // are read back off the next call's enter, which prints the same slots.
    const scap::KStepBounds first = scap::dkcotaStepBounds(0.009605646f);
    QVERIFY(close(first.upward, 0.002501412f));
    QVERIFY(close(first.downward, 0.004902823f));
    const scap::KStepBounds second = scap::dkcotaStepBounds(-0.01074663f);
    QVERIFY(close(second.upward, 0.005473313f));
    QVERIFY(close(second.downward, 0.002786657f));

    // 1646: a positive move, and 1750: a negative one small enough that the
    // 1e-4 offset is most of the answer.
    const scap::KStepBounds third = scap::dkcotaStepBounds(0.02603711f);
    QVERIFY(close(third.upward, 0.006609277f));
    QVERIFY(close(third.downward, 0.01311855f));
    const scap::KStepBounds fourth = scap::dkcotaStepBounds(-0.000953176f);
    QVERIFY(close(fourth.upward, 0.000576588f));
    QVERIFY(close(fourth.downward, 0.000338294f));

    // A margin that did not move leaves only the offset, both ways.
    const scap::KStepBounds still = scap::dkcotaStepBounds(0.0f);
    QCOMPARE(still.upward, 1.0e-4f);
    QCOMPARE(still.downward, 1.0e-4f);

    // The three traced mokkta_ steps that land exactly on their cap. The
    // step's own sign picks the end, so a fall is held by downward and a
    // rise by upward.
    QVERIFY(close(scap::dkcotaClampStep(-0.006f, first), -0.004902823f));
    QVERIFY(close(scap::dkcotaClampStep(0.0006090685f,
                                        scap::dkcotaStepBounds(-0.001018137f)),
                  0.0006090685f));
    QVERIFY(close(scap::dkcotaClampStep(0.001f, still), 1.0e-4f));

    // Steps that traced under their cap pass through untouched.
    QVERIFY(close(scap::dkcotaClampStep(-0.004670373f, first), -0.004670373f));
    QVERIFY(close(scap::dkcotaClampStep(0.005473057f, second), 0.005473057f));
}

// mokkw_T2.trace, fourth mokkta_ call, rate and margin vectors as dumped on
// entry. Slots 44 and 45 are the ones whose margins are positive.
static const float Mokkta2Rate[] = {
    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    7426.51318f, 7322.26514f, 1.21819973f, 1.18136406f, -80.2841187f,
    -7360.83936f, -7360.83936f, -1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    -79.8797607f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    79.8797607f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    -62.0908699f, -169.009201f,
};
static const float Mokkta2Margin[] = {
    0.0f, 0.0f, -877.139771f, -840.418396f, -214.021835f, -216.219177f,
    -22.0225658f, -20.8353195f, -0.563111842f, -1.0e10f, -1.0e10f,
    -0.0513909943f, 0.0f, -182.227554f, -2.12930846f, -2.20518875f,
    -17.4525242f, -200.10759f, -0.107592784f, -0.00166135491f,
    -0.00299558812f, -1.0e10f, -1.0e10f, -1.0e10f, -1.0e10f, -23.0027046f,
    -1.0e10f, -101.567047f, -1.0e10f, -698.001892f, -0.523593724f,
    -0.523593724f, -0.523593724f, -1.0e10f, -25.8673115f, -9999926.0f,
    -9999919.0f, -10000079.0f, -81.4297028f, -10000079.0f, -81.4297028f,
    -912.554138f, -86.4458542f, -1.0e10f, 1.84045959f, 4.57730675f,
};

TEST_CASE(replaysMokktaRatioTestAndMarginMarch)
{
    QCOMPARE(scap::MokktaRateGate, 1.0e-10f);
    QCOMPARE(scap::MokktaRatioSeed, 1.0e10f);

    const auto close = [](float actual, float expected) {
        return std::fabs(actual - expected) <= 1.0e-9f + 2.0e-5f * std::fabs(expected);
    };
    const int width = static_cast<int>(sizeof Mokkta2Rate / sizeof *Mokkta2Rate);

    // The residual handed in is +7.570728e-05 and the count read off the apply
    // loop is 26. What comes back opposes the residual and is smaller than it,
    // so a constraint bound the move rather than the residual running out.
    std::vector<float> margins(Mokkta2Margin, Mokkta2Margin + width);
    const float applied =
        scap::mokktaApplyResidual(7.570728e-05f, Mokkta2Rate, margins.data(), 26);
    QVERIFY(close(applied, -1.46169187e-05f));

    // Slot 18 is the binder, and the march lands it exactly on zero.
    QVERIFY(std::fabs(margins[18]) < 1.0e-7f);
    QVERIFY(close(margins[20], -0.00301020499f));
    // Slots past the count are left alone even though their rates are large.
    QCOMPARE(margins[44], Mokkta2Margin[44]);
    QCOMPARE(margins[45], Mokkta2Margin[45]);

    // The count is load-bearing, not cosmetic: taken all the way to 46, the
    // positive margins in 44 and 45 win the ratio test and shut the step,
    // which is not what the original did on this call.
    std::vector<float> wide(Mokkta2Margin, Mokkta2Margin + width);
    QCOMPARE(scap::mokktaApplyResidual(7.570728e-05f, Mokkta2Rate, wide.data(), width),
             0.0f);
    QCOMPARE(wide[18], Mokkta2Margin[18]);

    // A residual of zero is the one case that skips both halves outright.
    std::vector<float> still(Mokkta2Margin, Mokkta2Margin + width);
    QCOMPARE(scap::mokktaApplyResidual(0.0f, Mokkta2Rate, still.data(), 26), 0.0f);
    QCOMPARE(still[18], Mokkta2Margin[18]);
}

TEST_CASE(refptaSeedsTheAccumulatorWithTheCappedResidual)
{
    const auto close = [](float actual, float expected) {
        return std::fabs(actual - expected) <= 1.0e-9f + 2.0e-5f * std::fabs(expected);
    };
    const int width = static_cast<int>(sizeof Mokkta2Rate / sizeof *Mokkta2Rate);

    // Bounds off a traced dkcota_ input, the one refpta_ was handed on the
    // second and third calls of TEST_4.
    const scap::KStepBounds bounds = scap::dkcotaStepBounds(0.009605646f);
    QVERIFY(close(bounds.upward, 0.0025014116f));
    QVERIFY(close(bounds.downward, 0.0049028229f));

    // A residual that fits under the cap passes through untouched, so the
    // trial is the base plus what survives mokkta_.
    std::vector<float> margins(Mokkta2Margin, Mokkta2Margin + width);
    const float small = scap::refptaKTrial(1.0f, 7.570728e-05f, bounds, Mokkta2Rate,
                                           margins.data(), 26);
    QVERIFY(close(small, 1.00006104f));
    QVERIFY(std::fabs(margins[18]) < 1.0e-7f);

    // The same vectors with a residual seven times the cap. The constraint
    // binds either way, so mokkta_ removes the same amount; what differs is
    // how much of the residual reached it, and the trial moves with it. That
    // only holds because the cap is applied before the ratio test, not after.
    std::vector<float> capped(Mokkta2Margin, Mokkta2Margin + width);
    const float large = scap::refptaKTrial(1.0f, 0.0175844f, bounds, Mokkta2Rate,
                                           capped.data(), 26);
    QVERIFY(close(large, 1.00248682f));
    QVERIFY(close(margins[20], capped[20]));

    // Nothing to remove leaves the base exactly where it was.
    std::vector<float> idle(Mokkta2Margin, Mokkta2Margin + width);
    QCOMPARE(scap::refptaKTrial(0.9412913f, 0.0f, bounds, Mokkta2Rate, idle.data(), 26),
             0.9412913f);
    QCOMPARE(idle[18], Mokkta2Margin[18]);
}

TEST_CASE(replaysIncotaPrecheckPadOntoObstacleBound)
{
    // dest1s.trace / dest4s.trace: calcta_+0x2a0 is 0.05 on every incota_
    // enter, which is ind1ta_$PRECHK(44). Leave 0xac is extra+base+that pad.
    QCOMPARE(scap::ObstaclePrecheckMetres, 0.0500000007f);
    const float dry = scap::obstacleClearanceBoundMetres(35.0f, scap::ScreenHeight35FtMetres);
    const float wet = scap::obstacleClearanceBoundMetres(15.0f, scap::ScreenHeight35FtMetres);
    QVERIFY(std::fabs(dry - 10.7180004f) < 1e-6f);
    QVERIFY(std::fabs(wet - 16.8139992f) < 1e-6f);
}

TEST_CASE(mapsPopt10OntoIndobs)
{
    // sidtsa_ / seobta_: 15 ft -> 2, 35 ft -> 3, anything else left unset.
    QCOMPARE(scap::obstacleClearanceIndobs(15.0f), scap::ObstacleClearanceIndobs15Ft);
    QCOMPARE(scap::obstacleClearanceIndobs(35.0f), scap::ObstacleClearanceIndobs35Ft);
    QCOMPARE(scap::obstacleClearanceIndobs(0.0f), 0);
}

TEST_CASE(replaysInd5taMartabPair)
{
    // Live MARTAB(4..7) and obstta_+0x25c / +0x260 leave dumps from
    // vmcg1r.trace / vmcg4r.trace. INDOBS=3 always leaves 10.668 / 15.24,
    // whether the second argument selected MARTAB 4/6 or 5/7.
    const auto fromFourAndSix =
        scap::obstacleHeightPair(1, scap::ObstacleClearanceIndobs35Ft);
    QVERIFY(std::fabs(fromFourAndSix.primaryM - 10.668f) < 1e-5f);
    QVERIFY(std::fabs(fromFourAndSix.secondaryM - 15.24f) < 1e-5f);

    const auto fromFiveAndSeven =
        scap::obstacleHeightPair(2, scap::ObstacleClearanceIndobs35Ft);
    QVERIFY(std::fabs(fromFiveAndSeven.primaryM - 10.668f) < 1e-5f);
    QVERIFY(std::fabs(fromFiveAndSeven.secondaryM - 15.24f) < 1e-5f);

    const auto noOverwrite = scap::obstacleHeightPair(2, 0);
    QVERIFY(std::fabs(noOverwrite.primaryM - scap::ScreenHeight15FtMetres) < 1e-6f);
    QVERIFY(std::fabs(noOverwrite.secondaryM - scap::ScreenHeight30FtMetres) < 1e-6f);
}

TEST_CASE(reproducesCbeltaBrakeEnergySlots)
{
    scap::BrakeEnergySolver solver;

    scap::BrakeEnergyInputs e214Single;
    e214Single.precalcFile = "XE214G02.pre";
    e214Single.currentLimitWeightKg = 78755.359;
    e214Single.obstacleCount = 1.0;
    const auto single = solver.solve(e214Single);
    QCOMPARE(single.v1MinWeightKg, 78755.359);
    QCOMPARE(single.v1MaxWeightKg, 78755.359);
    QVERIFY(single.v1BalancedWeightKg > 1e20);

    scap::BrakeEnergyInputs e214Multiple = e214Single;
    e214Multiple.obstacleCount = 2.0;
    const auto multiple = solver.solve(e214Multiple);
    QCOMPARE(multiple.v1MinWeightKg, 90000.0);
    QCOMPARE(multiple.v1MaxWeightKg, 90000.0);
    QCOMPARE(multiple.v1BalancedWeightKg, 90000.0);

    scap::BrakeEnergyInputs d132;
    d132.precalcFile = "XD132A06.pre";
    const auto nominal = solver.solve(d132);
    QCOMPARE(nominal.v1MinWeightKg, 85000.0);
    QCOMPARE(nominal.v1MaxWeightKg, 85000.0);
    QCOMPARE(nominal.v1BalancedWeightKg, 85000.0);

    d132.fourthSegmentActive = true;
    const auto fourthSegment = solver.solve(d132);
    QCOMPARE(fourthSegment.v1MinWeightKg, 85000.0);
    QCOMPARE(fourthSegment.v1MaxWeightKg, 83390.195);
    QCOMPARE(fourthSegment.v1BalancedWeightKg, 85000.0);

    scap::BrakeEnergyInputs callbackDriven;
    callbackDriven.precalcFile = "XE214G02.pre";
    callbackDriven.obstacleCount = 2.0;
    callbackDriven.v1MinProblem = {
        [](double weight) { return weight / 80000.0; },
        37000.0, 90000.0, 1.0, 0.001};
    // Ceiling already meets the target, so cbelta_ keeps the bank upper bound
    // instead of the intermediate calcbr_ crossing.
    callbackDriven.v1MaxProblem = {
        [](double weight) {
            const double ratio = weight / 82000.0;
            return ratio * ratio;
        },
        37000.0, 90000.0, 1.0, 0.001};
    // Ceiling itself is still short of the target: report the saturated upper.
    callbackDriven.v1BalancedProblem = {
        [](double weight) { return weight / 100000.0; },
        37000.0, 90000.0, 1.0, 0.001};
    const auto solved = solver.solve(callbackDriven);
    QCOMPARE(solved.v1MinWeightKg, 90000.0);
    QCOMPARE(solved.v1MaxWeightKg, 90000.0);
    QCOMPARE(solved.v1BalancedWeightKg, 90000.0);

    // When the ceiling ratio is still below target but the callback decreases
    // through one, calcbr_ keeps the interior root.
    scap::BrakeEnergyInputs limiting;
    limiting.precalcFile = "XD132A06.pre";
    limiting.obstacleCount = 2.0;
    limiting.v1MaxProblem = {
        [](double weight) { return 2.0 - weight / 50000.0; },
        37000.0, 85000.0, 1.0, 0.001};
    const auto limited = solver.solve(limiting);
    QVERIFY(std::fabs(limited.v1MaxWeightKg - 50000.0) < 0.05);
}

TEST_CASE(computesLandingInputsWithoutGoldenReplay)
{
    scap::ScapInputParser inputParser;
    scap::ScapEngine engine;
    scap::ScapOutputParser outputParser;

    const std::vector<std::string> fixtureNames{
        "SCAP-LDDISPATCH",
        "SCAP-LDINFLIGHT",
        "SCAP-LDINFLIGHT_CHECK_OBSTACLE",
    };

    for (const std::string &fixtureName : fixtureNames) {
        const auto parsedInput = inputParser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/" + fixtureName + ".IN"));
        QVERIFY2(parsedInput.ok, fixtureName.c_str());

        scap::ScapEngine::RunOptions options;
        options.dataDirectory = fixturePath("Data");
        const auto run = engine.run(parsedInput.input, options);

        QVERIFY2(run.ok, fixtureName.c_str());
        QVERIFY(run.result.rawOutput.empty());
        QVERIFY(run.result.mainResults.size() >= 12);
        QCOMPARE(run.result.mainResults.front().label, std::string("MAXIMUM LANDING WEIGHT"));
        QVERIFY(mapContains(run.result.sections, std::string("CLIMIL")));
        QVERIFY(scap::str::mapValue(run.result.sections, std::string("CLIMIL")).values.size() >= 100);
        QVERIFY(mapContains(run.result.sections, std::string("IFCNUM")));

        scap::ScapOutputWriter writer;
        const std::string generated = writer.writeTextOutput(run.result);
        QVERIFY(scap::str::contains(generated, "MAXIMUM LANDING WEIGHT"));
        QVERIFY(scap::str::contains(generated, "---------- CLIMIL"));
        QVERIFY(scap::str::contains(generated, "---------- IFCNUM"));

        const auto golden = outputParser.parseTextOutputFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/" + fixtureName + ".OUT"));
        QVERIFY(golden.ok);
        QVERIFY(std::fabs(golden.result.mainResults.at(0).value - run.result.mainResults.at(0).value) < 3500.0);
        QVERIFY(std::fabs(golden.result.mainResults.at(1).value - run.result.mainResults.at(1).value) < 0.1);
        QVERIFY(std::fabs(golden.result.mainResults.at(6).value - run.result.mainResults.at(6).value) < 300.0);
        QVERIFY(std::fabs(golden.result.mainResults.at(7).value - run.result.mainResults.at(7).value) < 80.0);
    }
}

TEST_CASE(computesExeXmlInputWithoutGoldenReplay)
{
    scap::ScapXmlParser inputParser;
    scap::ScapEngine engine;
    scap::ScapOutputParser outputParser;

    const std::vector<std::string> fixtureNames{"TEST_1", "TEST_2", "TEST_3"};

    for (const std::string &fixtureName : fixtureNames) {
        const auto parsedInput = inputParser.parseFile(fixturePath("EXE test/" + fixtureName + ".IN"));
        QVERIFY2(parsedInput.ok, fixtureName.c_str());

        scap::ScapEngine::RunOptions options;
        options.dataDirectory = fixturePath("Data");
        const auto run = engine.run(parsedInput.input, options);

        QVERIFY2(run.ok, fixtureName.c_str());
        QVERIFY(run.result.rawOutput.empty());
        QVERIFY(mapContains(run.result.sections, std::string("CLIMIT")));

        scap::ScapOutputWriter writer;
        const std::string generatedXml = writer.writeXmlOutput(run.result);
        const auto generatedParsed = outputParser.parseXmlOutput(generatedXml, fixtureName);
        QVERIFY(generatedParsed.ok);
        QVERIFY(mapContains(generatedParsed.result.sections, std::string("CLIMIT")));

        const auto golden = outputParser.parseXmlOutputFile(fixturePath("EXE test/" + fixtureName + ".OUT.xml"));
        QVERIFY(golden.ok);
        QVERIFY(mapContains(golden.result.sections, std::string("CLIMIT")));
        const double goldenMtow = scap::str::value(scap::str::mapValue(golden.result.sections, std::string("CLIMIT")).values, 0);
        const double actualMtow = scap::str::value(scap::str::mapValue(generatedParsed.result.sections, std::string("CLIMIT")).values, 0);
        QVERIFY(std::fabs(goldenMtow - actualMtow) < 6000.0);
    }
}

TEST_CASE(computesAllDllExampleInputsWithoutGoldenReplay)
{
    scap::ScapInputParser inputParser;
    scap::ScapEngine engine;
    scap::ScapOutputParser outputParser;

    const std::vector<std::string> takeoffFixtures{
        "SCAP-TAKEOFF",
        "SCAP-TAKEOFF-AECG-NO-CONSTRAINT",
        "SCAP-TAKEOFF-AECG-2-CONSTRAINTS",
        "SCAP-TAKEOFF-4TH SEGMENT",
        "SCAP-TAKEOFF-CDL",
    };
    for (const std::string &fixtureName : takeoffFixtures) {
        const std::string inputSuffix = fixtureName == "SCAP-TAKEOFF-4TH SEGMENT" ? ".IN" : ".in";
        const std::string inputName = fixtureName == "SCAP-TAKEOFF" ? "SCAP-TAKEOFF.IN" : fixtureName + inputSuffix;
        const auto parsedInput = inputParser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/" + inputName));
        QVERIFY2(parsedInput.ok, fixtureName.c_str());

        scap::ScapEngine::RunOptions options;
        options.dataDirectory = fixturePath("Data");
        const auto run = engine.run(parsedInput.input, options);
        QVERIFY2(run.ok, fixtureName.c_str());
        QVERIFY(run.result.rawOutput.empty());
        QVERIFY(mapContains(run.result.sections, std::string("CLIMIT")));

        const auto golden = outputParser.parseTextOutputFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/" + fixtureName + ".OUT"));
        QVERIFY(golden.ok);
        QVERIFY(std::fabs(golden.result.mainResults.at(0).value - run.result.mainResults.at(0).value) < 800.0);
        for (const std::size_t brakeIndex : {std::size_t{8}, std::size_t{14}, std::size_t{20}})
            QVERIFY(std::fabs(golden.result.mainResults.at(brakeIndex).value
                              - run.result.mainResults.at(brakeIndex).value) < 0.05);
        // XD132 tire/bank ceiling is 85 t (was hardcoded 90 t). Without the
        // missing xd132 .pre bank the neural tire root is unavailable, so the
        // family ceiling is the correct non-fixture fallback.
        if (fixtureName == "SCAP-TAKEOFF") {
            QVERIFY(std::fabs(run.result.mainResults.at(22).value - 85000.0) < 0.05);
            QVERIFY(std::fabs(golden.result.mainResults.at(22).value
                              - run.result.mainResults.at(22).value) < 0.05);
            // No obstacles: OBS slots are the large-weight sentinel, not a
            // phantom field-minus-penalty limit.
            QVERIFY(std::fabs(run.result.mainResults.at(9).value - 9999999.0) < 0.05);
            QVERIFY(std::fabs(golden.result.mainResults.at(9).value
                              - run.result.mainResults.at(9).value) < 0.05);
        } else {
            QVERIFY(std::fabs(run.result.mainResults.at(22).value - 85000.0) < 0.05);
        }
    }

    const std::vector<std::string> landingFixtures{
        "SCAP-LDDISPATCH",
        "SCAP-LDINFLIGHT",
        "SCAP-LDINFLIGHT_CHECK_AVERAGE",
        "SCAP-LDINFLIGHT_CHECK_OBSTACLE",
        "SCAP-LDINFLIGHT_WithFailures",
    };
    for (const std::string &fixtureName : landingFixtures) {
        const auto parsedInput = inputParser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/" + fixtureName + ".IN"));
        QVERIFY2(parsedInput.ok, fixtureName.c_str());

        scap::ScapEngine::RunOptions options;
        options.dataDirectory = fixturePath("Data");
        const auto run = engine.run(parsedInput.input, options);
        QVERIFY2(run.ok, fixtureName.c_str());
        QVERIFY(run.result.rawOutput.empty());
        QVERIFY(mapContains(run.result.sections, std::string("CLIMIL")));

        const auto golden = outputParser.parseTextOutputFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/" + fixtureName + ".OUT"));
        QVERIFY(golden.ok);
        QVERIFY(std::fabs(golden.result.mainResults.at(0).value - run.result.mainResults.at(0).value) < 250.0);
    }
}

TEST_CASE(computesAllExeExampleInputsWithoutGoldenReplay)
{
    scap::ScapXmlParser inputParser;
    scap::ScapEngine engine;
    scap::ScapOutputParser outputParser;

    const std::vector<std::string> fixtureNames{
        "SCAP-TAKEOFF",
        "SCAP-TAKEOFF-CONF",
        "SCAP-TAKEOFF-4TH SEGMENT",
        "SCAP-TAKEOFF-AECG-NO-CONSTRAINTS",
        "SCAP-TAKEOFF-AECG-2-CONSTRAINTS",
        "SCAP-LDDISPATCH",
        "SCAP-LDINFLIGHT",
        "SCAP-LDINFLIGHT-CHECK-AVERAGE",
    };

    for (const std::string &fixtureName : fixtureNames) {
        const auto parsedInput = inputParser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-EXE/examples/" + fixtureName + ".xml"));
        QVERIFY2(parsedInput.ok, fixtureName.c_str());

        scap::ScapEngine::RunOptions options;
        options.dataDirectory = fixturePath("Data");
        const auto run = engine.run(parsedInput.input, options);
        QVERIFY2(run.ok, fixtureName.c_str());
        QVERIFY(run.result.rawOutput.empty());

        const std::string sectionName = parsedInput.input.cases.front().type == scap::CaseType::Takeoff
            ? std::string("CLIMIT")
            : std::string("CLIMIL");
        QVERIFY(mapContains(run.result.sections, sectionName));

        scap::ScapOutputWriter writer;
        const auto generated = outputParser.parseXmlOutput(writer.writeXmlOutput(run.result), fixtureName);
        QVERIFY(generated.ok);
        const auto golden = outputParser.parseXmlOutputFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-EXE/examples/" + fixtureName + ".OUT.xml"));
        QVERIFY(golden.ok);
        QVERIFY(mapContains(golden.result.sections, sectionName));
        const double goldenValue = scap::str::value(scap::str::mapValue(golden.result.sections, sectionName).values, 0);
        const double generatedValue = scap::str::value(scap::str::mapValue(generated.result.sections, sectionName).values, 0);
        QVERIFY(std::fabs(goldenValue - generatedValue) < 800.0);
    }
}

TEST_CASE(buildsTakeoffInputDictionary)
{
    scap::ScapInputParser inputParser;
    const auto parsedInput = inputParser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/SCAP-TAKEOFF.IN"));
    QVERIFY(parsedInput.ok);

    scap::PerformanceDataLoader loader;
    scap::DataFormatParser formatParser;
    const auto loadedLim = loader.loadFile(fixturePath("Data/AE214G02.LIM"));
    QVERIFY(loadedLim.ok);
    const auto parsedLim = formatParser.parse(loadedLim.file.info, loadedLim.file.payload);
    QVERIFY(parsedLim.ok);

    scap::ScapInputDictionary dictionary;
    const auto fields = dictionary.build(parsedInput.input.cases.front(), &parsedLim.format.lim);
    QVERIFY(fields.size() >= 10);

    bool foundConfig = false;
    bool foundTemperature = false;
    bool foundWeight = false;
    for (const scap::ScapInputField &field : fields) {
        if (field.block == "CONF" && field.index == 1) {
            foundConfig = true;
            QCOMPARE(field.mnemonic, std::string("AICFGT"));
            QCOMPARE(field.labelCode, std::string("F03_001"));
            QVERIFY(field.hasValue);
            QCOMPARE(field.value, 4.0);
            QVERIFY(!field.enumValues.empty());
        } else if (field.block == "XMET" && field.index == 1) {
            foundTemperature = true;
            QCOMPARE(field.mnemonic, std::string("ATTEMP"));
            QCOMPARE(field.labelCode, std::string("F01_008"));
            QVERIFY(field.hasValue);
            QCOMPARE(field.value, 30.0);
        } else if (field.block == "POPT" && field.index == 24) {
            foundWeight = true;
            QCOMPARE(field.mnemonic, std::string("AIWEMX"));
            QCOMPARE(field.labelCode, std::string("F01_004"));
            QVERIFY(field.hasValue);
            QCOMPARE(field.value, 85000.0);
            QVERIFY(!field.numericRanges.empty());
            QCOMPARE(field.numericRanges.front().minimum, 37.0);
            QCOMPARE(field.numericRanges.front().maximum, 90.0);
        }
    }

    QVERIFY(foundConfig);
    QVERIFY(foundTemperature);
    QVERIFY(foundWeight);
}

TEST_CASE(buildsLandingInputDictionary)
{
    scap::ScapInputParser inputParser;
    const auto parsedInput = inputParser.parseFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-DLL/examples/SCAP-LDDISPATCH.IN"));
    QVERIFY(parsedInput.ok);
    QCOMPARE(parsedInput.input.cases.front().type, scap::CaseType::Landing);

    scap::PerformanceDataLoader loader;
    scap::DataFormatParser formatParser;
    const auto loadedLim = loader.loadFile(fixturePath("Data/AE214G02.LIM"));
    QVERIFY(loadedLim.ok);
    const auto parsedLim = formatParser.parse(loadedLim.file.info, loadedLim.file.payload);
    QVERIFY(parsedLim.ok);

    scap::ScapInputDictionary dictionary;
    const auto fields = dictionary.build(parsedInput.input.cases.front(), &parsedLim.format.lim);
    QVERIFY(fields.size() >= 10);

    bool foundConfig = false;
    bool foundTemperature = false;
    bool foundWeight = false;
    for (const scap::ScapInputField &field : fields) {
        if (field.block == "CONFL" && field.index == 1) {
            foundConfig = true;
            QCOMPARE(field.mnemonic, std::string("LANDCF"));
            QCOMPARE(field.labelCode, std::string("F03_039"));
            QVERIFY(field.hasValue);
            QCOMPARE(field.value, 4.0);
            QVERIFY(!field.enumValues.empty());
        } else if (field.block == "XMETL" && field.index == 1) {
            foundTemperature = true;
            QCOMPARE(field.mnemonic, std::string("LATEMP"));
            QCOMPARE(field.labelCode, std::string("F01_055"));
            QVERIFY(field.hasValue);
            QCOMPARE(field.value, 30.0);
        } else if (field.block == "POPTL" && field.index == 9) {
            foundWeight = true;
            QCOMPARE(field.mnemonic, std::string("AIWELA"));
            QCOMPARE(field.labelCode, std::string("F01_046"));
            QVERIFY(field.hasValue);
            QCOMPARE(field.value, 85000.0);
            QVERIFY(!field.numericRanges.empty());
            QCOMPARE(field.numericRanges.front().minimum, 37.0);
            QCOMPARE(field.numericRanges.front().maximum, 90.0);
        }
    }

    QVERIFY(foundConfig);
    QVERIFY(foundTemperature);
    QVERIFY(foundWeight);
}

TEST_CASE(validatesInputDictionaryRanges)
{
    scap::ScapCase scapCase;
    scapCase.type = scap::CaseType::Takeoff;
    scapCase.numericBlocks["POPT"][24] = 95000.0;

    scap::PerformanceDataLoader loader;
    scap::DataFormatParser formatParser;
    const auto loadedLim = loader.loadFile(fixturePath("Data/AE214G02.LIM"));
    QVERIFY(loadedLim.ok);
    const auto parsedLim = formatParser.parse(loadedLim.file.info, loadedLim.file.payload);
    QVERIFY(parsedLim.ok);

    scap::ScapInputDictionary dictionary;
    scap::ScapInputValidator validator;
    const auto diagnostics = validator.validate(dictionary.build(scapCase, &parsedLim.format.lim));

    bool foundWeightWarning = false;
    for (const scap::Diagnostic &diagnostic : diagnostics) {
        foundWeightWarning = foundWeightWarning || scap::str::contains(diagnostic.message, "AIWEMX");
    }
    QVERIFY(foundWeightWarning);
}

TEST_CASE(describesTakeoffResultFields)
{
    scap::ScapOutputParser parser;
    const auto parsed = parser.parseXmlOutputFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-EXE/examples/SCAP-TAKEOFF.OUT.xml"));
    QVERIFY(parsed.ok);

    scap::ScapResultDictionary dictionary;
    const auto fields = dictionary.describe(parsed.result);

    bool foundMtow = false;
    for (const scap::ScapResultField &field : fields) {
        if (field.section == "CLIMIT" && field.index == 1) {
            foundMtow = true;
            QCOMPARE(field.description, std::string("Maximum take-off weight"));
            QCOMPARE(field.unit, std::string("UNIT(8)"));
            QVERIFY(field.value > 70000.0);
        }
    }
    QVERIFY(foundMtow);
}

TEST_CASE(describesLandingResultFields)
{
    scap::ScapOutputParser parser;
    const auto parsed = parser.parseXmlOutputFile(fixturePath("SCAP_LINUX+WIN/SCAP-WIN-EXE/examples/SCAP-LDDISPATCH.OUT.xml"));
    QVERIFY(parsed.ok);

    scap::ScapResultDictionary dictionary;
    const auto fields = dictionary.describe(parsed.result);

    bool foundMlw = false;
    for (const scap::ScapResultField &field : fields) {
        if (field.section == "CLIMIL" && field.index == 1) {
            foundMlw = true;
            QCOMPARE(field.description, std::string("Max landing weight"));
            QCOMPARE(field.unit, std::string("UNITL(8)"));
            QVERIFY(field.value > 70000.0);
        }
    }
    QVERIFY(foundMlw);
}

TEST_CASE(interpolatesLinearly)
{
    const std::vector<double> x{0.0, 10.0, 20.0};
    const std::vector<double> y{0.0, 100.0, 200.0};
    QCOMPARE(scap::Interpolation::linear(x, y, 5.0), 50.0);
    QCOMPARE(scap::Interpolation::linear(x, y, -1.0), 0.0);
    QCOMPARE(scap::Interpolation::linear(x, y, 30.0), 200.0);

    const std::vector<double> surfaceX{0.0, 10.0};
    const std::vector<double> surfaceY{0.0, 20.0};
    const std::vector<double> surfaceValues{0.0, 10.0, 20.0, 30.0};
    QCOMPARE(scap::Interpolation::bilinear(surfaceX, surfaceY, surfaceValues, 5.0, 10.0), 15.0);
    QCOMPARE(scap::Interpolation::bilinear(surfaceX, surfaceY, surfaceValues, -1.0, 30.0), 20.0);
}

TEST_CASE(interpolatesAircraftTables)
{
    scap::AircraftLabelRecord label;
    label.name = "SYNTH2D";
    label.recordType = "CO";
    label.tableValues = {
        2.0, 0.0, 10.0,
        2.0, 0.0, 20.0,
        0.0, 10.0,
        20.0, 30.0,
    };

    scap::AircraftDatabaseDetails details;
    details.labels.push_back(label);

    scap::AircraftDataIndex index(details);
    double value = 0.0;
    QVERIFY(index.interpolate2D("SYNTH2D", 5.0, 10.0, &value));
    QCOMPARE(value, 15.0);
    QVERIFY(!index.interpolate2D("UNKNOWN", 5.0, 10.0, &value));
}

int main()
{
    return testing::runAll();
}
