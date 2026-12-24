#include "Assist.hpp"

#include <algorithm>
#include <limits>

namespace macroassist {

void Assist::setMacro(std::vector<MacroEvent> events) {
    std::stable_sort(events.begin(), events.end(), [](MacroEvent const& a, MacroEvent const& b) {
        return a.time < b.time;
    });
    m_events.clear();
    m_events.reserve(events.size());
    for (auto const& event : events) {
        m_events.push_back(Slot{event, State::Pending});
    }
    m_first = 0;
}

void Assist::clear() {
    m_events.clear();
    m_first = 0;
}

void Assist::seek(double now) {
    for (auto& slot : m_events) {
        slot.state = slot.event.time < now ? State::Done : State::Pending;
    }
    m_first = 0;
    while (m_first < m_events.size() && m_events[m_first].state == State::Done) {
        ++m_first;
    }
}

void Assist::sweep(double now) {
    while (m_first < m_events.size()) {
        auto& slot = m_events[m_first];
        bool retire = slot.state == State::Done ||
            ((slot.state == State::Fired || slot.state == State::Missed) &&
             now - slot.event.time > m_window);
        if (!retire) {
            break;
        }
        slot.state = State::Done;
        ++m_first;
    }
}

std::vector<bool> Assist::collectDue(double now, double horizon) {
    sweep(now);
    std::vector<bool> out;
    for (std::size_t i = m_first; i < m_events.size(); ++i) {
        auto& slot = m_events[i];
        if (slot.event.time > horizon) {
            break;
        }
        if (slot.state != State::Pending && slot.state != State::Claimed) {
            continue;
        }
        if (m_autoFire || slot.state == State::Claimed) {
            slot.state = State::Fired;
            out.push_back(slot.event.down);
        }
        else if (slot.event.time <= now) {
            // Time passed without a click. A late click can still pass through.
            slot.state = State::Missed;
        }
    }
    return out;
}

InputVerdict Assist::onPlayerInput(bool down, double now) {
    sweep(now);

    // Find the closest macro event of the same kind this click can belong to.
    constexpr std::size_t none = std::numeric_limits<std::size_t>::max();
    std::size_t best = none;
    double bestDistance = std::numeric_limits<double>::infinity();

    for (std::size_t i = m_first; i < m_events.size(); ++i) {
        auto const& slot = m_events[i];
        if (slot.event.time > now + m_window) {
            break; // sorted, nothing further can match
        }
        if (slot.event.down != down) {
            continue;
        }
        double distance = 0.0;
        switch (slot.state) {
            case State::Pending: {
                // Early or on-time click for a future macro event.
                double delta = slot.event.time - now;
                if (delta < -m_window) {
                    continue;
                }
                distance = delta < 0.0 ? -delta : delta;
                break;
            }
            case State::Fired: {
                // Late click for an event that was already delivered.
                double delta = now - slot.event.time;
                if (delta < 0.0 || delta > m_window) {
                    continue;
                }
                distance = delta;
                break;
            }
            case State::Missed: {
                // Late click for an event that was not delivered (auto-fire off).
                double delta = now - slot.event.time;
                if (delta < 0.0 || delta > m_window) {
                    continue;
                }
                distance = delta;
                break;
            }
            case State::Claimed:
            case State::Done:
                continue;
        }
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }

    if (best == none) {
        // Stray press: swallow it so it cannot cause an unplanned jump.
        // Stray release: let it through so a held button can never stick.
        return down ? InputVerdict::Swallow : InputVerdict::PassThrough;
    }

    auto& slot = m_events[best];
    switch (slot.state) {
        case State::Pending:
            slot.state = State::Claimed;
            return InputVerdict::Swallow;
        case State::Fired:
            slot.state = State::Done;
            return InputVerdict::Swallow;
        case State::Missed:
            slot.state = State::Done;
            return InputVerdict::PassThrough;
        default:
            return InputVerdict::Swallow;
    }
}

} // namespace macroassist
