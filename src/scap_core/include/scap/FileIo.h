#pragma once

#include <string>

namespace scap::io {

// Reads the whole file as raw bytes into a std::string. Sets *ok to false and
// returns "" if the file cannot be opened.
std::string readFile(const std::string &path, bool *ok = nullptr);

// Reads at most maxBytes from the start of the file (used for file-type
// sniffing). Sets *ok to false if the file cannot be opened.
std::string readFileHeader(const std::string &path, std::size_t maxBytes, bool *ok = nullptr);

// Writes `content` to path, truncating any existing file. Returns false (and
// fills *errorMessage, if given) on failure.
bool writeFile(const std::string &path, const std::string &content, std::string *errorMessage = nullptr);

} // namespace scap::io
