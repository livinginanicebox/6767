#include "MacroFile.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <sstream>

namespace macroassist {
namespace {

std::string trim(std::string const& text) {
    auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    auto end = text.find_last_not_of(" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return text;
}

} // namespace

ParsedMacro parseMacro(std::string const& text) {
    ParsedMacro result;
    std::string normalized = text;
    std::replace(normalized.begin(), normalized.end(), ',', ' ');

    std::istringstream stream(normalized);
    stream.imbue(std::locale::classic());

    std::string rawLine;
    std::size_t lineNumber = 0;
    while (std::getline(stream, rawLine)) {
        ++lineNumber;
        std::string line = trim(rawLine);
        if (line.empty() || line[0] == '#') {
            continue;
        }

        std::istringstream tokens(line);
        tokens.imbue(std::locale::classic());
        std::string timeToken;
        std::string actionToken;
        tokens >> timeToken >> actionToken;

        auto fail = [&](std::string const& why) {
            result.ok = false;
            result.events.clear();
            result.error = "line " + std::to_string(lineNumber) + ": " + why;
            return result;
        };

        if (actionToken.empty()) {
            return fail("expected '<seconds> down' or '<seconds> up'");
        }

        std::istringstream timeStream(timeToken);
        timeStream.imbue(std::locale::classic());
        double time = 0.0;
        timeStream >> time;
        if (timeStream.fail() || !timeStream.eof() || !std::isfinite(time) || time < 0.0) {
            return fail("invalid time '" + timeToken + "'");
        }

        std::string action = lower(actionToken);
        bool down = false;
        if (action == "down" || action == "press" || action == "on" || action == "1" || action == "d") {
            down = true;
        }
        else if (action == "up" || action == "release" || action == "off" || action == "0" || action == "u") {
            down = false;
        }
        else {
            return fail("unknown action '" + actionToken + "'");
        }

        if (result.events.size() >= maxMacroEvents) {
            return fail("macro has too many events (limit " + std::to_string(maxMacroEvents) + ")");
        }
        result.events.push_back(MacroEvent{time, down});
    }

    if (result.events.empty()) {
        result.ok = false;
        result.error = "no clicks found in this file";
        return result;
    }

    std::stable_sort(result.events.begin(), result.events.end(), [](MacroEvent const& a, MacroEvent const& b) {
        return a.time < b.time;
    });
    result.ok = true;
    return result;
}

std::string serializeMacro(std::vector<MacroEvent> const& events, std::string const& comment) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "# " << comment << "\n";
    out << "# format: <seconds> down|up\n";
    out.setf(std::ios::fixed);
    out.precision(4);
    for (auto const& event : events) {
        out << event.time << (event.down ? " down" : " up") << "\n";
    }
    return out.str();
}

} // namespace macroassist
