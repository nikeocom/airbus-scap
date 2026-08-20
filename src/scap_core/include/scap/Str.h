#pragma once

// Small dependency-free string/number helpers that replace the subset of the
// QString/QStringList API this codebase relied on, so the rest of the source
// can be ported mechanically without reinventing formatting logic at every
// call site.

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace scap::str {

std::string trim(const std::string &s);
// Collapses runs of whitespace to a single space and trims the ends
// (QString::simplified()).
std::string simplify(const std::string &s);

std::string toUpper(const std::string &s);
std::string toLower(const std::string &s);

bool iequals(const std::string &a, const std::string &b);
// Case-insensitive three-way-ish compare, mirrors QString::compare(...,
// Qt::CaseInsensitive) enough for == 0 checks.
int icompare(const std::string &a, const std::string &b);

bool startsWith(const std::string &s, const std::string &prefix, bool caseInsensitive = false);
bool endsWith(const std::string &s, const std::string &suffix, bool caseInsensitive = false);
bool contains(const std::string &s, const std::string &needle);

// Splits on a single separator character. Mirrors QString::split(QChar):
// empty parts are kept unless skipEmpty is set.
std::vector<std::string> split(const std::string &s, char sep, bool skipEmpty = false);
// Splits on runs of whitespace, always skipping empty parts (mirrors
// QString::split(QRegularExpression("\\s+"), Qt::SkipEmptyParts)).
std::vector<std::string> splitWs(const std::string &s);

// Mirrors QString::section(QRegularExpression("\\s+"), start[, end]):
// whitespace-tokenizes the string and joins tokens [start..end] (inclusive,
// end == -1 means "to the last token") with single spaces. Returns "" if
// start is out of range.
std::string section(const std::string &s, int start, int end = -1);
// Mirrors QString::section(QChar sep, start[, end]): splits on a single
// character (keeping empty fields) and joins fields [start..end] with sep.
std::string sectionChar(const std::string &s, char sep, int start, int end = -1);

std::string join(const std::vector<std::string> &parts, const std::string &sep);

double toDouble(const std::string &s, bool *ok = nullptr);
float toFloat(const std::string &s, bool *ok = nullptr);
long long toInt64(const std::string &s, bool *ok = nullptr);
int toInt(const std::string &s, bool *ok = nullptr);

// QString::number(value, 'g', precision)
std::string numberG(double value, int precision = 6);
// QString::number(value, 'f', precision)
std::string numberF(double value, int precision = 2);
std::string number(long long value);
std::string number(int value);

// QString::arg(value, fieldWidth): positive pads left (right-justify),
// negative pads right (left-justify), with spaces.
std::string pad(const std::string &s, int fieldWidth);

// Returns the value at index, or `fallback` if out of range (mirrors
// QVector::value(int, T) / QList::value).
template <typename Container>
typename Container::value_type value(const Container &c, int index,
                                     typename Container::value_type fallback = {})
{
    if (index < 0 || static_cast<std::size_t>(index) >= c.size())
        return fallback;
    return c[static_cast<std::size_t>(index)];
}

// Mirrors QList::mid(pos, len): sub-range starting at pos, up to len items
// (or to the end when len < 0).
template <typename T>
std::vector<T> mid(const std::vector<T> &v, int pos, int len = -1)
{
    if (pos < 0 || static_cast<std::size_t>(pos) >= v.size())
        return {};
    const std::size_t start = static_cast<std::size_t>(pos);
    const std::size_t count = (len < 0) ? (v.size() - start) : std::min(static_cast<std::size_t>(len), v.size() - start);
    return std::vector<T>(v.begin() + static_cast<long>(start), v.begin() + static_cast<long>(start + count));
}

// Mirrors QMap::value(key, default): looks up a key, returning `fallback` if
// absent instead of default-constructing+inserting like operator[].
template <typename K, typename V>
V mapValue(const std::map<K, V> &m, const K &key, V fallback = V{})
{
    const auto it = m.find(key);
    return it == m.end() ? fallback : it->second;
}

// Removes every occurrence of `ch` from the string (QString::remove(QChar)).
std::string remove(const std::string &s, char ch);

// True if the string contains at least one alphabetic character.
bool hasLetter(const std::string &s);

} // namespace scap::str
