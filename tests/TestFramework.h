#pragma once

// A tiny, dependency-free test runner that mimics just enough of the QTest
// macro surface (QVERIFY/QVERIFY2/QCOMPARE/QSKIP) to let test bodies stay
// close to their original form after the Qt -> STL port.

#include <functional>
#include <iostream>
#include <string>
#include <type_traits>
#include <vector>

namespace testing {

struct TestCase {
    std::string name;
    std::function<void()> fn;
};

std::vector<TestCase> &registry();

struct Registrar {
    Registrar(const std::string &name, std::function<void()> fn)
    {
        registry().push_back({name, std::move(fn)});
    }
};

// Per-test mutable state, reset before every test runs.
struct TestState {
    bool failed = false;
    bool skipped = false;
    std::string skipReason;
};

TestState &currentState();
void recordFailure();

template <typename T, typename = void>
struct IsStreamable : std::false_type {};

template <typename T>
struct IsStreamable<T, std::void_t<decltype(std::declval<std::ostream &>() << std::declval<T>())>> : std::true_type {};

template <typename A, typename B>
void failCompare(const char *aExpr, const char *bExpr, const A &a, const B &b, const char *file, int line)
{
    std::cerr << "  QCOMPARE failed: " << aExpr << " == " << bExpr << " at " << file << ":" << line << "\n";
    if constexpr (IsStreamable<A>::value && IsStreamable<B>::value) {
        std::cerr << "    actual:   " << a << "\n";
        std::cerr << "    expected: " << b << "\n";
    }
    recordFailure();
}

void failVerify(const char *expr, const char *message, const char *file, int line);
void skipTest(const char *reason);

int runAll();

} // namespace testing

#define QVERIFY(cond)                                                     \
    do {                                                                  \
        if (!(cond)) {                                                    \
            ::testing::failVerify(#cond, nullptr, __FILE__, __LINE__);    \
            return;                                                       \
        }                                                                 \
    } while (0)

#define QVERIFY2(cond, message)                                           \
    do {                                                                  \
        if (!(cond)) {                                                    \
            ::testing::failVerify(#cond, (message), __FILE__, __LINE__);  \
            return;                                                       \
        }                                                                 \
    } while (0)

#define QCOMPARE(actual, expected)                                        \
    do {                                                                  \
        if (!((actual) == (expected))) {                                  \
            ::testing::failCompare(#actual, #expected, (actual), (expected), __FILE__, __LINE__); \
            return;                                                       \
        }                                                                 \
    } while (0)

#define QSKIP(reason)                                                     \
    do {                                                                  \
        ::testing::skipTest(reason);                                      \
        return;                                                           \
    } while (0)

#define TEST_CASE(name)                                                   \
    static void name();                                                   \
    static ::testing::Registrar registrar_##name(#name, name);            \
    static void name()
