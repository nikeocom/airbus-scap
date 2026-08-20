#pragma once

#include <string>

namespace scap {

// Minimal, dependency-free SHA-256. Returns the lowercase hex digest of the
// given bytes.
std::string sha256Hex(const std::string &data);

} // namespace scap
