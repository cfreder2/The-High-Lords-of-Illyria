#pragma once

// What the game keeps on this device: the saved wars, the march, the settings, each a text under a name. Files in the
// preferences folder on the desktop (store.cpp); the browser's local storage in the browser (web/store_web.cpp).

#include <string>

namespace illyria::native {

bool storeRead(const std::string& path, std::string& out);
bool storeWrite(const std::string& path, const std::string& text);
void storeRemove(const std::string& path);
long long storeTime(const std::string& path);  // when it was last written (seconds since 1970); 0: not known

}  // namespace illyria::native
