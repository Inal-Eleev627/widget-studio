#pragma once
#include <algorithm>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <vector>

namespace bench {
inline void check(bool result, const char* message) {
    if (!result)
        throw std::runtime_error(message);
}
inline void value(const char* name, size_t count) {
    std::cout << name << ",count,1," << count << ',' << count << std::endl;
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
    std::cout << name << ",us," << trials << ',' << std::fixed << std::setprecision(3) << samples[trials / 2]
              << ',' << samples[(trials * 95 - 1) / 100] << std::endl;
}
void editor();
void runtime(bool stress);
} // namespace bench
