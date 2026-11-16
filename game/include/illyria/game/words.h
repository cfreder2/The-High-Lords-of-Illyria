#pragma once

// A count and its noun, singular or plural by the count: count(1, "man", "men") is "1 man", count(3, "man", "men")
// "3 men". Every line that prints a count of things goes through it (the page's twin: countOf in game/web/palette.js).

#include <string>

namespace illyria::game {

inline std::string count(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 || n == -1 ? one : many); }

}  // namespace illyria::game
