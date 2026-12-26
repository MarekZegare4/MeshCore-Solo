// strtod() and strtof() for the builds short of flash (SMALL_STRTOD, [solo_nrf52]
// in platformio.ini): the linker takes these in place of newlib's, whose exact
// arithmetic and hexadecimal floats cost 6 KB. atof() goes through them too.
#ifdef SMALL_STRTOD
#include <stdlib.h>
#include "ui-core/DecimalNumber.h"

extern "C" double strtod(const char* s, char** end) { return decimal::parse(s, end); }
extern "C" float strtof(const char* s, char** end) { return (float)decimal::parse(s, end); }
#endif
