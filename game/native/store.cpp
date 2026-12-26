#include "store.h"

#include <cstdio>
#include <fstream>
#include <sstream>

namespace illyria::native {

bool storeRead(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream text;
    text << in.rdbuf();
    out = text.str();
    return true;
}

bool storeWrite(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << text;
    return static_cast<bool>(f.flush());
}

void storeRemove(const std::string& path) { std::remove(path.c_str()); }

}  // namespace illyria::native
