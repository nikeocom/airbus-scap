#include "scap/FileIo.h"

#include <fstream>
#include <sstream>

namespace scap::io {

std::string readFile(const std::string &path, bool *ok)
{
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        if (ok)
            *ok = false;
        return {};
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    if (ok)
        *ok = true;
    return buffer.str();
}

std::string readFileHeader(const std::string &path, std::size_t maxBytes, bool *ok)
{
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open()) {
        if (ok)
            *ok = false;
        return {};
    }
    std::string buffer(maxBytes, '\0');
    file.read(&buffer[0], static_cast<std::streamsize>(maxBytes));
    buffer.resize(static_cast<std::size_t>(file.gcount()));
    if (ok)
        *ok = true;
    return buffer;
}

bool writeFile(const std::string &path, const std::string &content, std::string *errorMessage)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        if (errorMessage)
            *errorMessage = "unable to open file for writing";
        return false;
    }
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!file.good()) {
        if (errorMessage)
            *errorMessage = "write failed";
        return false;
    }
    return true;
}

} // namespace scap::io
