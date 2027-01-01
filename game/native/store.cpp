#include "store.h"

#include <sys/stat.h>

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

long long storeTime(const std::string& path) {
    struct stat st {};
    return stat(path.c_str(), &st) == 0 ? static_cast<long long>(st.st_mtime) : 0;
}

}  // namespace illyria::native
