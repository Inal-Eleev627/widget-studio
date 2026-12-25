#include "widgets/drop/motion.hpp"
#include "platform/frame_cadence.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace std::chrono_literals;
using studio::drop::Motion;

namespace {

void require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(EXIT_FAILURE);
    }
}

bool near(double actual, double expected) {
    return std::abs(actual - expected) < 1e-8;
}

void idle_has_no_frame_demand() {
    Motion m;
    require(m.progress() == 0.0 && !m.needs_frame(), "collapsed starts idle");
    require(!m.advance(24h), "no repaint while closed");

    m.set_expanded(true);
    require(m.needs_frame(), "enter requests a frame");
    require(m.advance(840ms), "paint the final expanded frame");
    require(m.progress() == 1.0 && !m.needs_frame(), "expanded stops scheduling");
    m.set_expanded(true);
    require(!m.needs_frame() && !m.advance(1h), "repeat enter stays idle");

    m.set_expanded(false);
    require(m.advance(672ms), "paint the final collapsed frame");
    require(m.progress() == 0.0 && !m.needs_frame(), "collapsed stops scheduling");
}

void reverse_without_jumps() {
    Motion m;
    m.set_expanded(true);
    require(!m.advance(-1ms) && !m.advance(0ms), "nonpositive time is ignored");
    require(m.advance(420ms) && near(m.progress(), 0.5), "halfway into opening");
    m.set_expanded(false);
    require(near(m.progress(), 0.5), "leave preserves the current position");
    require(m.advance(168ms) && near(m.progress(), 0.25), "return from this position");
    m.set_expanded(true);
    require(near(m.progress(), 0.25), "reentry does not jump");
    require(m.advance(2h) && m.progress() == 1.0, "delayed frame clamps at target");
    require(!m.needs_frame(), "a delayed frame cannot start a render loop");
}

void independent_instances() {
    Motion first;
    Motion second;
    first.set_expanded(true);
    require(first.advance(15ms), "first widget advances");
    require(!second.needs_frame() && second.progress() == 0.0, "second widget stays idle");
}

void frame_rate_independence() {
    Motion m;
    m.set_expanded(true);
    for (int step = 0; step < 84; ++step) {
        require(m.advance(10ms), "each step before the endpoint changes the frame");
    }
    require(m.progress() == 1.0 && !m.needs_frame(), "split time has the same endpoint");
    m.set_expanded(false);
    m.set_expanded(true);
    require(!m.needs_frame(), "cancelling a pending close keeps the widget idle");
}

void refresh_cadence() {
    studio::FrameCadence cadence;
    for (double hz : {60.0, 120.0, 165.0, 60000.0 / 1001.0}) {
        cadence.reset(10.0, hz);
        require(near(cadence.next(), 10.0 + 1.0 / hz), "first frame follows monitor refresh");
        for (int i = 1; i < 1000; ++i)
            cadence.advance(cadence.next());
        require(near(cadence.next(), 10.0 + 1000.0 / hz), "fractional refresh does not drift");
        const double delayed = cadence.next() + .2;
        cadence.advance(delayed);
        require(cadence.next() > delayed,
                "slow rendering skips missed frames instead of catch-up bursts");
    }
    cadence.reset(0, 0);
    require(near(cadence.next(), 1.0 / 60), "unknown refresh falls back to 60 Hz");
    cadence.reset(0, 165);
    cadence.reset(.25, 120);
    require(near(cadence.next(), .25 + 1.0 / 120), "monitor changes replace cadence");
}

} // namespace

int main() {
    idle_has_no_frame_demand();
    reverse_without_jumps();
    independent_instances();
    frame_rate_independence();
    refresh_cadence();
}
