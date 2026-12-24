#pragma once

// Macro file format (plain text, one event per line):
//
//     # comments start with '#'
//     1.2345 down
//     1.3012 up
//
// Time is in seconds on the level clock (the level starts at 0). Accepted actions:
// down / press / on / 1 / d  and  up / release / off / 0 / u. Commas also work as
// separators, so "1.2345,down" is fine.

#include "Assist.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace macroassist {

struct ParsedMacro {
    bool ok = false;
    std::vector<MacroEvent> events;
    std::string error;
};

inline constexpr std::size_t maxMacroEvents = 500000;

ParsedMacro parseMacro(std::string const& text);
std::string serializeMacro(std::vector<MacroEvent> const& events, std::string const& comment);

} // namespace macroassist
