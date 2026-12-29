#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace profiling {

using Clock = std::chrono::steady_clock;

double nanosecondsSince(Clock::time_point start);

// What the whole process has used so far, as counted by macOS.
struct CpuUsage {
    std::uint64_t cycles;
    std::uint64_t instructions;
};
CpuUsage cpuUsage();

// Cycles and instructions of one pair of cpuUsage() calls with nothing in between.
CpuUsage cpuUsageOverhead();

// How often the process used a page of memory for which macOS first had to do work.
std::uint64_t pageFaults();

double median(std::vector<double> values);

// Asks macOS for the fast cores, like the benchmarks do.
void preferPerformanceCores();

// Marks the profiled part of the program on the timeline of Instruments.
class ProfiledRegion {
public:
    ProfiledRegion();
    ~ProfiledRegion();
    ProfiledRegion(const ProfiledRegion&) = delete;
    ProfiledRegion& operator=(const ProfiledRegion&) = delete;
};

// Makes the compiler believe that `value` is used, so it cannot remove the work.
template <typename T>
void keep(const T& value) {
    asm volatile("" : : "r,m"(value) : "memory");
}

[[noreturn]] void fail(const std::string& message);
void require(bool condition, const char* message);

// Reads the positive number in argument `index`.
std::size_t numberArgument(int argc, char** argv, int index, const char* usage);

}  // namespace profiling
