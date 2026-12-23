#include "perf/OutputTimingPair.hpp"

#include <cstdio>

using hyprimate::perf::OutputTimingPair;
using Result = OutputTimingPair::Result;

namespace {
    int failures = 0;
#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expression); ++failures; \
} } while (false)
}

int main() {
    OutputTimingPair pair;
    CHECK(pair.post(11, 1) == Result::Empty);

    // A later preempts an unfinished start: the old monitor cannot complete it.
    pair.start(11, 1);
    CHECK(pair.preempt());
    CHECK(pair.post(11, 1) == Result::Empty);
    pair.start(12, 1);
    CHECK(pair.begin(11, 1, true) == Result::NonNormal);
    CHECK(pair.post(12, 1) == Result::Empty);

    pair.start(11, 1);
    CHECK(pair.post(11, 1) == Result::Unmatched); // No normal begin.
    CHECK(pair.begin(11, 1, true) == Result::Empty);
    pair.start(11, 1);
    CHECK(pair.begin(11, 1, false) == Result::NonNormal);
    CHECK(pair.post(11, 1) == Result::Empty);

    pair.start(11, 1);
    CHECK(pair.begin(11, 1, true) == Result::Ready);
    CHECK(pair.post(12, 1) == Result::Unmatched);
    CHECK(pair.post(11, 1) == Result::Empty);

    pair.start(11, 1);
    CHECK(pair.begin(11, 1, true) == Result::Ready);
    CHECK(pair.post(11, 3) == Result::Stale); // Profiling reset changed generation.
    CHECK(pair.post(11, 1) == Result::Empty);
    pair.start(11, 1);
    pair.clear(); // Runtime profiling reset explicitly clears its pending interval.
    CHECK(pair.post(11, 3) == Result::Empty);

    pair.start(11, 3);
    CHECK(!pair.remove(12));
    CHECK(pair.begin(11, 3, true) == Result::Ready);
    CHECK(pair.remove(11));
    CHECK(pair.post(11, 3) == Result::Empty);

    pair.start(11, 3);
    CHECK(pair.begin(11, 3, true) == Result::Ready);
    CHECK(pair.post(11, 3) == Result::Ready);
    CHECK(pair.finish(false) == Result::Context);
    CHECK(pair.finish(true) == Result::Empty);

    pair.start(11, 3);
    CHECK(pair.begin(11, 3, true) == Result::Ready);
    CHECK(pair.post(11, 3) == Result::Ready);
    CHECK(pair.finish(true) == Result::Ready);
    CHECK(pair.post(11, 3) == Result::Empty);
    return failures ? 1 : 0;
}
