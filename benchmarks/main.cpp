#include "benchmarks.hpp"
#include "latency.hpp"

#include <benchmark/benchmark.h>

#include <cstdio>
#include <exception>
#include <iostream>
#include <string>

#ifdef __APPLE__
#include <pthread/qos.h>
#include <sys/sysctl.h>
#endif

namespace {

#ifdef __APPLE__
std::string readSystemValue(const char* name) {
    char value[256]{};
    std::size_t size = sizeof(value) - 1;
    return sysctlbyname(name, value, &size, nullptr, 0) == 0 ? value : "unknown";
}

std::string threadQualityOfService() {
    switch (qos_class_self()) {
        case QOS_CLASS_USER_INTERACTIVE: return "user interactive";
        case QOS_CLASS_USER_INITIATED:   return "user initiated";
        case QOS_CLASS_DEFAULT:          return "default";
        case QOS_CLASS_UTILITY:          return "utility";
        case QOS_CLASS_BACKGROUND:       return "background";
        case QOS_CLASS_UNSPECIFIED:      return "unspecified";
    }
    return "unknown";
}
#endif

// The "context" of the output: what is needed to judge and compare the numbers.
void addContext() {
    bench::ClockProperties clock = bench::measureClock();
    for (int i = 0; i < 5; ++i) {
        clock = bench::measureClock();  // the first rounds are slower: the core speeds up
    }
    char overhead[32];
    std::snprintf(overhead, sizeof(overhead), "%.1f", clock.overhead);
    benchmark::AddCustomContext("clock_step_ns", std::to_string(clock.step));
    benchmark::AddCustomContext("clock_overhead_ns", overhead);
    benchmark::AddCustomContext("compiler", __VERSION__);
#ifdef __APPLE__
    benchmark::AddCustomContext("cpu", readSystemValue("machdep.cpu.brand_string"));
    benchmark::AddCustomContext("macos", readSystemValue("kern.osproductversion"));
    benchmark::AddCustomContext("thread_qos", threadQualityOfService());
#endif
}

}  // namespace

int main(int argc, char** argv) {
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv)) {
        return 1;
    }
    try {
        addContext();
        bench::registerOrderBenchmarks();
        bench::registerSnapshotBenchmarks();
        bench::registerHistoryBenchmarks();
        bench::registerMemoryBenchmarks();
        benchmark::RunSpecifiedBenchmarks();
    } catch (const std::exception& error) {
        std::cerr << "Benchmark stopped: " << error.what() << "\n";
        return 1;
    }
    benchmark::Shutdown();
}
