#include "scap/Json.h"

#include <cmath>
#include <cstdio>

namespace scap::json {

std::string escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    return out;
}

std::string number(double value)
{
    if (!std::isfinite(value))
        return "null";
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.10g", value);
    return buf;
}

void Writer::beforeValue()
{
    if (m_needComma.empty())
        return;
    if (m_isObject.back())
        return;
    if (m_needComma.back())
        m_out += ',';
    m_needComma.back() = true;
}

Writer &Writer::beginObject()
{
    beforeValue();
    m_out += '{';
    m_needComma.push_back(false);
    m_isObject.push_back(true);
    return *this;
}

Writer &Writer::endObject()
{
    m_out += '}';
    if (!m_needComma.empty()) {
        m_needComma.pop_back();
        m_isObject.pop_back();
    }
    return *this;
}

Writer &Writer::beginArray()
{
    beforeValue();
    m_out += '[';
    m_needComma.push_back(false);
    m_isObject.push_back(false);
    return *this;
}

Writer &Writer::endArray()
{
    m_out += ']';
    if (!m_needComma.empty()) {
        m_needComma.pop_back();
        m_isObject.pop_back();
    }
    return *this;
}

Writer &Writer::key(const std::string &k)
{
    if (!m_needComma.empty()) {
        if (m_needComma.back())
            m_out += ',';
        m_needComma.back() = true;
    }
    m_out += '"';
    m_out += escape(k);
    m_out += "\":";
    return *this;
}

Writer &Writer::value(const std::string &v)
{
    beforeValue();
    m_out += '"';
    m_out += escape(v);
    m_out += '"';
    return *this;
}

Writer &Writer::value(const char *v)
{
    return value(std::string(v ? v : ""));
}

Writer &Writer::value(double v)
{
    beforeValue();
    m_out += number(v);
    return *this;
}

Writer &Writer::value(long long v)
{
    beforeValue();
    m_out += std::to_string(v);
    return *this;
}

Writer &Writer::value(int v)
{
    return value(static_cast<long long>(v));
}

Writer &Writer::value(bool v)
{
    beforeValue();
    m_out += v ? "true" : "false";
    return *this;
}

Writer &Writer::nullValue()
{
    beforeValue();
    m_out += "null";
    return *this;
}

std::string Writer::take()
{
    return std::move(m_out);
}

} // namespace scap::json
