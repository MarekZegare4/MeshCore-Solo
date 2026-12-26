#pragma once
// The network of the native tests (none by default): a test's own server,
// which answers a url with an HTTP code and, for 200, the body.
#include <stdint.h>
#include <functional>
#include <vector>

using SimServer = std::function<int(const char* url, std::vector<uint8_t>& body)>;
inline SimServer& sim_server() { static SimServer s; return s; }
