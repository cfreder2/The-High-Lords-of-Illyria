// No film on this system yet (film.h).

#include "film.h"

namespace illyria::native::film {

bool available() { return false; }
void setMuted(bool) {}
void open(float) {}
void resume() {}
void close() {}
State state() { return State::Over; }
unsigned picture(int&, int&) { return 0; }

}  // namespace illyria::native::film
