// Added in 2026 by willailora for the Windows (MSVC) build: `serve` listens on POSIX sockets in http.cpp, which this
// build does not have yet, so the command is refused here; `worker` and `say` are the ways in on Windows.
#include "http.h"

#include <stdexcept>

namespace irodori::http {

bool Reply::disconnected() const { return true; }
void Reply::begin(int, const std::string &, const std::string &) {}
void Reply::send(int, const std::string &, const std::string &) {}
void Reply::file(const std::string &, const std::string &, FILE *, size_t) {}
void Reply::stream(const std::string &, bool) {}
void Reply::chunk(const std::string &) {}
void Reply::finish() {}
void Reply::fail(const Error &) {}

void listen(const Config &, const Handler &) { throw std::runtime_error("serve is not supported on Windows yet; use worker or say"); }

}  // namespace irodori::http
