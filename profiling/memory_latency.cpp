// Measures how long this Mac waits for one piece of memory.
//
// Every cache line contains the address of the next one, in random order. The CPU
// cannot guess the next address, so it has to wait for each line.

#include "measure.hpp"
#include "order_flow.hpp"

#include <cstdio>
#include <initializer_list>
#include <sys/mman.h>

using namespace profiling;

namespace {

constexpr std::size_t lineBytes = 128;
constexpr std::size_t pageBytes = 16'384;

struct Line {
    Line* next;
};

void connect(const std::vector<Line*>& lines) {
    for (std::size_t i = 0; i < lines.size(); ++i) {
        lines[i]->next = lines[(i + 1) % lines.size()];
    }
}

double nanosecondsPerLine(const std::vector<Line*>& lines) {
    connect(lines);
    const Line* line = lines[0];
    for (std::size_t i = 0; i < lines.size(); ++i) line = line->next;  // warm up

    constexpr std::size_t steps = 5'000'000;
    std::vector<double> times;
    for (int repetition = 0; repetition < 5; ++repetition) {
        const auto start = Clock::now();
        for (std::size_t i = 0; i < steps; ++i) line = line->next;
        keep(line);
        times.push_back(nanosecondsSince(start) / steps);
    }
    return median(times);
}

// `count` lines that lie `distance` bytes apart, or a little more or less.
std::vector<Line*> randomLines(void* memory, std::size_t count, std::size_t distance) {

    Random random{seed};
    std::vector<Line*> lines;
    for (std::size_t i = 0; i < count; ++i) {
        // A random line within the page, so the lines spread over the whole cache.
        const std::size_t offset =
            randomBetween(random, 0, distance / lineBytes - 1) * lineBytes;
        lines.push_back(reinterpret_cast<Line*>(static_cast<char*>(memory) + i * distance + offset));
    }
    shuffle(random, lines);
    return lines;
}

void* newMemory(std::size_t bytes) {
    void* memory = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    require(memory != MAP_FAILED, "no memory");
    return memory;
}

double measure(std::size_t count, std::size_t distance) {
    void* memory = newMemory(count * distance);
    const double result = nanosecondsPerLine(randomLines(memory, count, distance));
    munmap(memory, count * distance);
    return result;
}

// To check the hardware counters: in 256 MB, every step should miss the caches and
// the TLBs about once.
void checkCounters() {
    constexpr std::size_t bytes = std::size_t{256} * 1'024 * 1'024;
    const std::vector<Line*> lines = randomLines(newMemory(bytes), bytes / lineBytes, lineBytes);
    connect(lines);
    const Line* line = lines[0];
    for (int i = 0; i < 300; ++i) {
        const ProfiledRegion region;
        for (int step = 0; step < 100'000; ++step) line = line->next;
        keep(line);
    }
}

}  // namespace

int main(int argc, char**) {
    preferPerformanceCores();
    if (argc > 1) {
        checkCounters();
        return 0;
    }
    for (const std::size_t kilobytes :
         std::initializer_list<std::size_t>{64, 128, 256, 1'024, 4'096, 8'192, 12'288, 16'384, 24'576, 32'768, 65'536, 131'072,
          262'144}) {
        std::printf("{\"experiment\": \"latency by size\", \"kilobytes\": %zu, \"ns\": %.2f}\n",
                    kilobytes, measure(kilobytes * 1'024 / lineBytes, lineBytes));
    }
    for (const std::size_t count : std::initializer_list<std::size_t>{128, 256, 512, 1'024, 2'048, 3'072, 4'096, 8'192, 16'384}) {
        std::printf("{\"experiment\": \"latency by pages\", \"lines\": %zu, \"ns_close\": %.2f, "
                    "\"ns_one_per_page\": %.2f}\n",
                    count, measure(count, lineBytes), measure(count, pageBytes));
    }
}
