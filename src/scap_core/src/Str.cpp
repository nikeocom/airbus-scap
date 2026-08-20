#include "scap/Str.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace scap::str {

namespace {

bool isSpace(char c)
{
    return std::isspace(static_cast<unsigned char>(c)) != 0;
}

char toLowerChar(char c)
{
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

char toUpperChar(char c)
{
    return static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
}

} // namespace

std::string trim(const std::string &s)
{
    std::size_t begin = 0;
    std::size_t end = s.size();
    while (begin < end && isSpace(s[begin]))
        ++begin;
    while (end > begin && isSpace(s[end - 1]))
        --end;
    return s.substr(begin, end - begin);
}

std::string simplify(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    bool inSpace = false;
    for (char c : s) {
        if (isSpace(c)) {
            inSpace = true;
            continue;
        }
        if (inSpace && !out.empty())
            out.push_back(' ');
        inSpace = false;
        out.push_back(c);
    }
    return out;
}

std::string toUpper(const std::string &s)
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), toUpperChar);
    return out;
}

std::string toLower(const std::string &s)
{
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), toLowerChar);
    return out;
}

bool iequals(const std::string &a, const std::string &b)
{
    return icompare(a, b) == 0;
}

int icompare(const std::string &a, const std::string &b)
{
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        const char ca = toLowerChar(a[i]);
        const char cb = toLowerChar(b[i]);
        if (ca != cb)
            return ca < cb ? -1 : 1;
    }
    if (a.size() == b.size())
        return 0;
    return a.size() < b.size() ? -1 : 1;
}

bool startsWith(const std::string &s, const std::string &prefix, bool caseInsensitive)
{
    if (prefix.size() > s.size())
        return false;
    if (!caseInsensitive)
        return s.compare(0, prefix.size(), prefix) == 0;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (toLowerChar(s[i]) != toLowerChar(prefix[i]))
            return false;
    }
    return true;
}

bool endsWith(const std::string &s, const std::string &suffix, bool caseInsensitive)
{
    if (suffix.size() > s.size())
        return false;
    const std::size_t offset = s.size() - suffix.size();
    if (!caseInsensitive)
        return s.compare(offset, suffix.size(), suffix) == 0;
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        if (toLowerChar(s[offset + i]) != toLowerChar(suffix[i]))
            return false;
    }
    return true;
}

bool contains(const std::string &s, const std::string &needle)
{
    return s.find(needle) != std::string::npos;
}

std::vector<std::string> split(const std::string &s, char sep, bool skipEmpty)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = s.find(sep, start);
        const std::string piece = s.substr(start, pos == std::string::npos ? std::string::npos : pos - start);
        if (!skipEmpty || !piece.empty())
            parts.push_back(piece);
        if (pos == std::string::npos)
            break;
        start = pos + 1;
    }
    return parts;
}

std::vector<std::string> splitWs(const std::string &s)
{
    std::vector<std::string> parts;
    std::size_t i = 0;
    const std::size_t n = s.size();
    while (i < n) {
        while (i < n && isSpace(s[i]))
            ++i;
        const std::size_t start = i;
        while (i < n && !isSpace(s[i]))
            ++i;
        if (i > start)
            parts.push_back(s.substr(start, i - start));
    }
    return parts;
}

std::string section(const std::string &s, int start, int end)
{
    const std::vector<std::string> tokens = splitWs(s);
    const int count = static_cast<int>(tokens.size());
    if (start < 0)
        start = std::max(0, count + start);
    if (start >= count)
        return {};
    int last = (end < 0) ? (count - 1) : std::min(end, count - 1);
    if (last < start)
        return {};
    std::string out;
    for (int i = start; i <= last; ++i) {
        if (i > start)
            out.push_back(' ');
        out += tokens[static_cast<std::size_t>(i)];
    }
    return out;
}

std::string sectionChar(const std::string &s, char sep, int start, int end)
{
    const std::vector<std::string> tokens = split(s, sep, false);
    const int count = static_cast<int>(tokens.size());
    if (start < 0)
        start = std::max(0, count + start);
    if (start >= count)
        return {};
    int last = (end < 0) ? (count - 1) : std::min(end, count - 1);
    if (last < start)
        return {};
    std::string out;
    for (int i = start; i <= last; ++i) {
        if (i > start)
            out.push_back(sep);
        out += tokens[static_cast<std::size_t>(i)];
    }
    return out;
}

std::string remove(const std::string &s, char ch)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c != ch)
            out.push_back(c);
    }
    return out;
}

bool hasLetter(const std::string &s)
{
    return std::any_of(s.begin(), s.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; });
}

std::string join(const std::vector<std::string> &parts, const std::string &sep)
{
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i != 0)
            out += sep;
        out += parts[i];
    }
    return out;
}

double toDouble(const std::string &s, bool *ok)
{
    const std::string t = trim(s);
    if (t.empty()) {
        if (ok)
            *ok = false;
        return 0.0;
    }
    char *end = nullptr;
    errno = 0;
    const double value = std::strtod(t.c_str(), &end);
    const bool success = end != t.c_str() && *end == '\0' && errno == 0;
    if (ok)
        *ok = success;
    return success ? value : 0.0;
}

float toFloat(const std::string &s, bool *ok)
{
    bool localOk = false;
    const double v = toDouble(s, &localOk);
    if (ok)
        *ok = localOk;
    return static_cast<float>(v);
}

long long toInt64(const std::string &s, bool *ok)
{
    const std::string t = trim(s);
    if (t.empty()) {
        if (ok)
            *ok = false;
        return 0;
    }
    char *end = nullptr;
    errno = 0;
    const long long value = std::strtoll(t.c_str(), &end, 10);
    const bool success = end != t.c_str() && *end == '\0' && errno == 0;
    if (ok)
        *ok = success;
    return success ? value : 0;
}

int toInt(const std::string &s, bool *ok)
{
    bool localOk = false;
    const long long v = toInt64(s, &localOk);
    if (ok)
        *ok = localOk;
    return static_cast<int>(v);
}

std::string numberG(double value, int precision)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*g", precision, value);
    return buffer;
}

std::string numberF(double value, int precision)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", precision, value);
    return buffer;
}

std::string number(long long value)
{
    return std::to_string(value);
}

std::string number(int value)
{
    return std::to_string(value);
}

std::string pad(const std::string &s, int fieldWidth)
{
    const int width = std::abs(fieldWidth);
    if (static_cast<int>(s.size()) >= width)
        return s;
    const std::string fill(static_cast<std::size_t>(width - static_cast<int>(s.size())), ' ');
    return fieldWidth < 0 ? (s + fill) : (fill + s);
}

} // namespace scap::str
