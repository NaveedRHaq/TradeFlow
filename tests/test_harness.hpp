#pragma once

// A tiny test harness shared by every test file.
//
//   CHECK(x)            records a failure if x is false, then carries on.
//   REQUIRE(x)          records a failure if x is false, then ends this test.
//                       Use it before indexing: REQUIRE(trades.size() == 2);
//   CHECK_THROWS(x, E)  records a failure unless x throws an exception of type E.
//   RUN_TEST(fn)        runs one test function and prints its name if it fails.

#include <cstdlib>
#include <exception>
#include <iostream>

namespace test {

inline int failedChecks = 0;
inline int testsRun = 0;
inline int testsFailed = 0;

// Thrown by REQUIRE to leave the current test. It does not derive from
// std::exception, so CHECK_THROWS cannot mistake it for the engine's own errors.
struct TestAborted {};

inline void fail(const char* message, const char* file, int line) {
    std::cerr << file << ":" << line << ": failed: " << message << "\n";
    ++failedChecks;
}

inline void check(bool condition, const char* expression, const char* file, int line) {
    if (!condition) {
        fail(expression, file, line);
    }
}

inline void require(bool condition, const char* expression, const char* file, int line) {
    if (!condition) {
        fail(expression, file, line);
        throw TestAborted{};
    }
}

template <typename Expected, typename Fn>
void checkThrows(Fn fn, const char* expression, const char* file, int line) {
    try {
        fn();
    } catch (const Expected&) {
        return;
    } catch (const std::exception& error) {
        fail(expression, file, line);
        std::cerr << "    threw a different exception: " << error.what() << "\n";
        return;
    }
    fail(expression, file, line);
    std::cerr << "    nothing was thrown\n";
}

template <typename Fn>
void runTest(const char* name, Fn fn) {
    const int failedBefore = failedChecks;
    ++testsRun;

    try {
        fn();
    } catch (const TestAborted&) {
        // REQUIRE has already reported the failure.
    } catch (const std::exception& error) {
        std::cerr << "unexpected exception: " << error.what() << "\n";
        ++failedChecks;
    }

    if (failedChecks != failedBefore) {
        std::cerr << "FAILED TEST: " << name << "\n\n";
        ++testsFailed;
    }
}

// Return this from main(): ctest treats any non-zero exit code as a failure.
inline int finish() {
    if (testsFailed != 0) {
        std::cerr << testsFailed << " of " << testsRun << " tests failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "all " << testsRun << " tests passed\n";
    return EXIT_SUCCESS;
}

}  // namespace test

// These are macros because only a macro can capture the text of the expression
// (#expression) and the line number of the caller (__LINE__).
#define CHECK(expression) \
    ::test::check(static_cast<bool>(expression), #expression, __FILE__, __LINE__)

#define REQUIRE(expression) \
    ::test::require(static_cast<bool>(expression), #expression, __FILE__, __LINE__)

#define CHECK_THROWS(expression, ExceptionType) \
    ::test::checkThrows<ExceptionType>(         \
        [&] { expression; }, #expression " should throw " #ExceptionType, __FILE__, __LINE__)

#define RUN_TEST(function) ::test::runTest(#function, function)
