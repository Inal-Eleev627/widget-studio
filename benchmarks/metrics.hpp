#pragma once
#include <algorithm>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace bench {
inline void check(bool result, const char* message) {
    if (!result)
        throw std::runtime_error(message);
}
// Metric names are fixed ASCII identifiers. Keep output in memory until every check has passed.
inline std::ostringstream metrics;
inline void record(const char* name, const char* unit, int samples, double median, double p95) {
    if (metrics.tellp() > 0)
        metrics << ',';
    metrics << "\n    {\"metric\":\"" << name << "\",\"unit\":\"" << unit << "\",\"samples\":" << samples
            << ",\"median\":" << std::fixed << std::setprecision(3) << median << ",\"p95\":" << p95 << '}';
}
inline void value(const char* name, size_t count) {
    record(name, "count", 1, static_cast<double>(count), static_cast<double>(count));
}
template <class F> void measure(const char* name, int trials, int batch, F run) {
    using Clock = std::chrono::steady_clock;
    std::vector<double> samples;
    run();
    for (int i = 0; i < trials; ++i) {
        auto start = Clock::now();
        for (int j = 0; j < batch; ++j)
            run();
        samples.push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count() / batch);
    }
    std::sort(samples.begin(), samples.end());
    record(name, "us", trials, samples[trials / 2], samples[(trials * 95 - 1) / 100]);
}
void editor();
void runtime(bool stress);
} // namespace bench
