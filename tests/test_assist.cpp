// Standalone tests for the timing logic and the macro file format.
// Build & run: g++ -std=c++17 -Wall -Wextra -Werror -Isrc tests/test_assist.cpp src/Assist.cpp src/MacroFile.cpp -o /tmp/test_assist && /tmp/test_assist
#include "Assist.hpp"
#include "MacroFile.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace macroassist;

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++checks;                                                                \
        if (!(cond)) {                                                           \
            ++failures;                                                          \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                        \
    } while (0)

// Simulates a frame loop: `frames` steps of `dt` seconds, with player clicks
// injected at given times. Returns the delivered events in order: (time, down).
struct Click {
    double time;
    bool down;
};

struct Delivered {
    double time;
    bool down;
};

static std::vector<Delivered> simulate(Assist& assist, std::vector<Click> const& clicks, double end, double dt) {
    std::vector<Delivered> delivered;
    size_t next = 0;
    assist.seek(0.0);
    // Clicks arrive between frames: processed at the frame whose start is <= their time.
    for (double now = 0.0; now <= end; now += dt) {
        // Player input that happened before this frame.
        while (next < clicks.size() && clicks[next].time <= now) {
            auto verdict = assist.onPlayerInput(clicks[next].down, clicks[next].time);
            if (verdict == InputVerdict::PassThrough) {
                delivered.push_back({clicks[next].time, clicks[next].down});
            }
            ++next;
        }
        for (bool down : assist.collectDue(now, now + dt * 0.5)) {
            delivered.push_back({now, down});
        }
    }
    return delivered;
}

static std::vector<MacroEvent> macro(std::vector<std::pair<double, bool>> const& list) {
    std::vector<MacroEvent> out;
    for (auto const& [t, d] : list) {
        out.push_back(MacroEvent{t, d});
    }
    return out;
}

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

static void testEarlyClickIsSnappedToMacroTime() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(false);
    assist.setMacro(macro({{1.00, true}, {1.05, false}}));
    // Click 60 ms early for the press and 40 ms early for the release.
    auto out = simulate(assist, {{0.94, true}, {1.01, false}}, 2.0, 1.0 / 240.0);
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(out[0].down && near(std::round(out[0].time * 240) / 240, 1.00));
        CHECK(!out[1].down && near(std::round(out[1].time * 240) / 240, 1.05));
    }
}

static void testLateClickWithAutoFireDoesNotDoubleJump() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(true);
    assist.setMacro(macro({{1.00, true}, {1.05, false}}));
    // Click 80 ms late: macro already fired on time, the click is absorbed.
    auto out = simulate(assist, {{1.08, true}, {1.12, false}}, 2.0, 1.0 / 240.0);
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(out[0].down && near(std::round(out[0].time * 240) / 240, 1.00));
        CHECK(!out[1].down && near(std::round(out[1].time * 240) / 240, 1.05));
    }
}

static void testMissedClicksAreFilledWithAutoFire() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(true);
    assist.setMacro(macro({{0.5, true}, {0.6, false}, {0.9, true}, {1.0, false}}));
    auto out = simulate(assist, {}, 2.0, 1.0 / 240.0);
    CHECK(out.size() == 4);
}

static void testNoAutoFireMissedClickNeverFires() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(false);
    assist.setMacro(macro({{0.5, true}, {0.6, false}}));
    auto out = simulate(assist, {}, 2.0, 1.0 / 240.0);
    CHECK(out.empty());
}

static void testNoAutoFireLateClickPassesThroughLate() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(false);
    assist.setMacro(macro({{0.5, true}, {0.6, false}}));
    auto out = simulate(assist, {{0.56, true}, {0.63, false}}, 2.0, 1.0 / 240.0);
    CHECK(out.size() == 2);
    if (out.size() == 2) {
        CHECK(out[0].down && near(out[0].time, 0.56));
        CHECK(!out[1].down && near(out[1].time, 0.63));
    }
}

static void testStrayPressSwallowedStrayReleasePassesThrough() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(true);
    assist.setMacro(macro({{5.0, true}, {5.1, false}}));
    CHECK(assist.onPlayerInput(true, 1.0) == InputVerdict::Swallow);
    CHECK(assist.onPlayerInput(false, 1.0) == InputVerdict::PassThrough);
}

static void testClickFarFromMacroIsNotClaimed() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(false);
    assist.setMacro(macro({{1.0, true}}));
    assist.seek(0.0);
    // 300 ms early: outside the window, so the press is swallowed and nothing is claimed.
    CHECK(assist.onPlayerInput(true, 0.7) == InputVerdict::Swallow);
    auto due = assist.collectDue(1.0, 1.0);
    CHECK(due.empty());
}

static void testSeekRestartsMacroAfterDeath() {
    Assist assist;
    assist.setWindow(0.12);
    assist.setAutoFire(true);
    assist.setMacro(macro({{0.5, true}, {0.6, false}, {2.0, true}}));
    assist.seek(0.0);
    CHECK(assist.collectDue(0.7, 0.7).size() == 2);
    // Player dies and retries: the clock goes back to 0.
    assist.seek(0.0);
    auto again = assist.collectDue(0.7, 0.7);
    CHECK(again.size() == 2);
    // Checkpoint at 1.0: events before 1.0 are not replayed.
    assist.seek(1.0);
    auto afterCheckpoint = assist.collectDue(2.0, 2.0);
    CHECK(afterCheckpoint.size() == 1);
    CHECK(afterCheckpoint.size() == 1 && afterCheckpoint[0] == true);
}

static void testSweepDoesNotLoseFutureEvents() {
    Assist assist;
    assist.setWindow(0.1);
    assist.setAutoFire(true);
    std::vector<MacroEvent> events;
    for (int i = 0; i < 1000; ++i) {
        events.push_back(MacroEvent{i * 0.05, i % 2 == 0});
    }
    assist.setMacro(events);
    assist.seek(0.0);
    size_t total = 0;
    for (double now = 0.0; now < 60.0; now += 1.0 / 60.0) {
        total += assist.collectDue(now, now + 1.0 / 120.0).size();
    }
    CHECK(total == 1000);
}

static void testParserAcceptsValidAndRejectsInvalid() {
    auto ok = parseMacro("# header\n\n1.5 down\n2.25,up\n 3 PRESS \n4 release\n");
    CHECK(ok.ok);
    CHECK(ok.events.size() == 4);
    if (ok.events.size() == 4) {
        CHECK(near(ok.events[0].time, 1.5) && ok.events[0].down);
        CHECK(near(ok.events[1].time, 2.25) && !ok.events[1].down);
        CHECK(near(ok.events[2].time, 3.0) && ok.events[2].down);
        CHECK(!ok.events[3].down);
    }

    auto unsorted = parseMacro("3 up\n1 down\n2 down\n");
    CHECK(unsorted.ok && unsorted.events.size() == 3);
    CHECK(unsorted.ok && near(unsorted.events[0].time, 1.0));

    CHECK(!parseMacro("").ok);
    CHECK(!parseMacro("# nothing\n").ok);
    CHECK(!parseMacro("abc down\n").ok);
    CHECK(!parseMacro("1.0 sideways\n").ok);
    CHECK(!parseMacro("-1 down\n").ok);
    CHECK(!parseMacro("1.0\n").ok);
    CHECK(!parseMacro("1.0 down\nbad line here\n").ok);
}

static void testSerializeRoundTrip() {
    std::vector<MacroEvent> events = {{0.5, true}, {0.75, false}, {1.25, true}};
    auto text = serializeMacro(events, "test");
    auto parsed = parseMacro(text);
    CHECK(parsed.ok);
    CHECK(parsed.events.size() == 3);
    if (parsed.events.size() == 3) {
        CHECK(near(parsed.events[1].time, 0.75) && !parsed.events[1].down);
    }
}

int main() {
    testEarlyClickIsSnappedToMacroTime();
    testLateClickWithAutoFireDoesNotDoubleJump();
    testMissedClicksAreFilledWithAutoFire();
    testNoAutoFireMissedClickNeverFires();
    testNoAutoFireLateClickPassesThroughLate();
    testStrayPressSwallowedStrayReleasePassesThrough();
    testClickFarFromMacroIsNotClaimed();
    testSeekRestartsMacroAfterDeath();
    testSweepDoesNotLoseFutureEvents();
    testParserAcceptsValidAndRejectsInvalid();
    testSerializeRoundTrip();
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
