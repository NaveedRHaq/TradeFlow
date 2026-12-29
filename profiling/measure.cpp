#include "measure.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <libproc.h>
#include <os/signpost.h>
#include <pthread/qos.h>
#include <sys/resource.h>
#include <unistd.h>

namespace profiling {

namespace {

os_log_t signpostLog() {
    static os_log_t log = os_log_create("tradeflow.profiling", OS_LOG_CATEGORY_POINTS_OF_INTEREST);
    return log;
}

}  // namespace

double nanosecondsSince(Clock::time_point start) {
    return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
}

CpuUsage cpuUsage() {
    rusage_info_v4 usage{};
    const int error = proc_pid_rusage(getpid(), RUSAGE_INFO_V4,
                                      reinterpret_cast<rusage_info_t*>(&usage));
    require(error == 0, "macOS did not report cycles and instructions");
    return {usage.ri_cycles, usage.ri_instructions};
}

CpuUsage cpuUsageOverhead() {
    std::vector<double> cycles;
    std::vector<double> instructions;
    for (int i = 0; i < 1'001; ++i) {
        const CpuUsage before = cpuUsage();
        const CpuUsage after = cpuUsage();
        cycles.push_back(static_cast<double>(after.cycles - before.cycles));
        instructions.push_back(static_cast<double>(after.instructions - before.instructions));
    }
    return {static_cast<std::uint64_t>(median(cycles)),
            static_cast<std::uint64_t>(median(instructions))};
}

std::uint64_t pageFaults() {
    rusage usage{};
    require(getrusage(RUSAGE_SELF, &usage) == 0, "macOS did not report page faults");
    return static_cast<std::uint64_t>(usage.ru_minflt + usage.ru_majflt);
}

double median(std::vector<double> values) {
    require(!values.empty(), "there is no median without values");
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

void preferPerformanceCores() {
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
}

// The macros of Apple use casts and extensions that our strict warnings refuse.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wold-style-cast"
#pragma clang diagnostic ignored "-Wpedantic"
ProfiledRegion::ProfiledRegion() {
    os_signpost_interval_begin(signpostLog(), OS_SIGNPOST_ID_EXCLUSIVE, "profiled");
}

ProfiledRegion::~ProfiledRegion() {
    os_signpost_interval_end(signpostLog(), OS_SIGNPOST_ID_EXCLUSIVE, "profiled");
}
#pragma clang diagnostic pop

void fail(const std::string& message) {
    std::fprintf(stderr, "error: %s\n", message.c_str());
    std::exit(1);
}

void require(bool condition, const char* message) {
    if (!condition) fail(message);
}

std::size_t numberArgument(int argc, char** argv, int index, const char* usage) {
    char* end = nullptr;
    const unsigned long long number =
        index < argc ? std::strtoull(argv[index], &end, 10) : 0;
    if (number == 0 || *end != '\0') fail(std::string{"usage: "} + usage);
    return static_cast<std::size_t>(number);
}

}  // namespace profiling
