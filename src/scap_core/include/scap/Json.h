#pragma once

// Minimal dependency-free JSON string builder, just enough to serialize the
// ScapResult/Diagnostic shapes exposed across the C API boundary. Not a
// general-purpose JSON library: values are appended in the order they are
// written (object member order is caller-controlled and not validated).

#include <string>
#include <vector>

namespace scap::json {

std::string escape(const std::string &s);
// Formats a double for JSON output; non-finite values become "null" (bare,
// unquoted) so JSON.parse still succeeds for the surrounding structure.
std::string number(double value);

class Writer {
public:
    Writer &beginObject();
    Writer &endObject();
    Writer &beginArray();
    Writer &endArray();

    // Emits `"key":` before the next value, handling commas between members.
    Writer &key(const std::string &key);

    Writer &value(const std::string &v);
    Writer &value(const char *v);
    Writer &value(double v);
    Writer &value(long long v);
    Writer &value(int v);
    Writer &value(bool v);
    Writer &nullValue();

    std::string take();

private:
    void beforeValue();

    std::string m_out;
    std::vector<bool> m_needComma; // one per open container (object/array)
    std::vector<bool> m_isObject;
};

} // namespace scap::json
