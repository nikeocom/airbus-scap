#include "TestFramework.h"

namespace testing {

std::vector<TestCase> &registry()
{
    static std::vector<TestCase> instance;
    return instance;
}

TestState &currentState()
{
    static TestState state;
    return state;
}

void recordFailure()
{
    currentState().failed = true;
}

void failVerify(const char *expr, const char *message, const char *file, int line)
{
    std::cerr << "  QVERIFY failed: " << expr << " at " << file << ":" << line << "\n";
    if (message && *message) {
        std::cerr << "    " << message << "\n";
    }
    recordFailure();
}

void skipTest(const char *reason)
{
    currentState().skipped = true;
    currentState().skipReason = reason ? reason : std::string();
}

int runAll()
{
    int failures = 0;
    int skipped = 0;
    const auto &tests = registry();
    std::cerr << "Running " << tests.size() << " test(s)\n";
    for (const TestCase &test : tests) {
        currentState() = TestState();
        std::cerr << "RUN  " << test.name << "\n";
        test.fn();
        if (currentState().skipped) {
            ++skipped;
            std::cerr << "SKIP " << test.name;
            if (!currentState().skipReason.empty()) {
                std::cerr << " (" << currentState().skipReason << ")";
            }
            std::cerr << "\n";
        } else if (currentState().failed) {
            ++failures;
            std::cerr << "FAIL " << test.name << "\n";
        } else {
            std::cerr << "PASS " << test.name << "\n";
        }
    }
    std::cerr << tests.size() << " test(s), " << failures << " failure(s), " << skipped << " skipped\n";
    return failures == 0 ? 0 : 1;
}

} // namespace testing
