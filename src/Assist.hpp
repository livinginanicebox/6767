#pragma once

// Pure timing logic for the macro assist. It has no Geode or GD dependencies so
// it can be unit-tested on any machine (see tests/test_assist.cpp).
//
// Model
// -----
// A macro is a sorted list of button events (press / release) on the game clock,
// measured in seconds since the level started. While the assist is active:
//
//  * Every macro event is due at its own time. When the game clock reaches it, the
//    mod delivers that press/release to the game (see collectDue()).
//  * A player click that lands within +/- window of a macro event of the same kind
//    is attached to that event ("realigned"):
//      - early click (before the macro event): the event is still delivered exactly
//        on the macro time, so the click is snapped to the macro timing.
//      - late click, macro event already delivered (auto-fire): the click is absorbed
//        so it cannot cause a second jump.
//      - late click, macro event not delivered (auto-fire off): the click is passed
//        straight through, because a past moment cannot be re-applied.
//  * Presses that match nothing are swallowed; releases that match nothing pass
//    through, so a button can never get stuck held down.
//
// Auto-fire: when on, unclicked macro events are delivered on their own time. This
// is what lets a late or missed click still land on the macro timing. When off,
// macro events only happen when the player clicks inside the window.

#include <cstddef>
#include <vector>

namespace macroassist {

struct MacroEvent {
    double time = 0.0; // seconds on the game clock
    bool down = false; // true = press, false = release
};

enum class InputVerdict {
    Swallow,     // do not forward the player's event to the game
    PassThrough, // forward the player's event to the game now
};

class Assist {
public:
    // Replaces the macro. Events are sorted by time. Call seek() afterwards.
    void setMacro(std::vector<MacroEvent> events);
    void clear();
    bool hasMacro() const { return !m_events.empty(); }
    std::size_t size() const { return m_events.size(); }

    void setWindow(double seconds) { m_window = seconds < 0.0 ? 0.0 : seconds; }
    void setAutoFire(bool on) { m_autoFire = on; }
    double window() const { return m_window; }
    bool autoFire() const { return m_autoFire; }

    // Call when the game clock jumps to `now` (level start, retry, checkpoint).
    // Events before `now` count as already done.
    void seek(double now);

    // Returns the press (true) / release (false) flags of macro events that must be
    // delivered now, in time order. `now` is the current game clock and `horizon` is
    // how far ahead the caller will advance (events up to horizon are returned so the
    // caller can apply them at the start of the frame).
    std::vector<bool> collectDue(double now, double horizon);

    // Decides what to do with a player click at game time `now`.
    InputVerdict onPlayerInput(bool down, double now);

private:
    enum class State {
        Pending, // not delivered yet
        Claimed, // a player click is attached; deliver at the macro time
        Fired,   // delivered to the game; a late click may still be absorbed
        Missed,  // time passed without a click (auto-fire off); a late click passes through
        Done,    // finished, ignored from now on
    };

    struct Slot {
        MacroEvent event;
        State state = State::Pending;
    };

    // Retires events that are no longer reachable by any click.
    void sweep(double now);

    std::vector<Slot> m_events;
    std::size_t m_first = 0; // all slots before this index are Done
    double m_window = 0.12;
    bool m_autoFire = true;
};

} // namespace macroassist
