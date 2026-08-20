#include "scap/SimpleXml.h"

#include "scap/Str.h"

#include <cctype>
#include <cstdlib>

namespace scap::xml {

namespace {

std::string decodeEntities(const std::string &raw)
{
    std::string out;
    out.reserve(raw.size());
    for (std::size_t i = 0; i < raw.size();) {
        if (raw[i] == '&') {
            const std::size_t semi = raw.find(';', i);
            if (semi != std::string::npos) {
                const std::string entity = raw.substr(i + 1, semi - i - 1);
                if (entity == "lt") {
                    out.push_back('<');
                    i = semi + 1;
                    continue;
                }
                if (entity == "gt") {
                    out.push_back('>');
                    i = semi + 1;
                    continue;
                }
                if (entity == "amp") {
                    out.push_back('&');
                    i = semi + 1;
                    continue;
                }
                if (entity == "quot") {
                    out.push_back('"');
                    i = semi + 1;
                    continue;
                }
                if (entity == "apos") {
                    out.push_back('\'');
                    i = semi + 1;
                    continue;
                }
                if (entity.size() > 1 && entity[0] == '#') {
                    bool ok = false;
                    long code = 0;
                    if (entity.size() > 2 && (entity[1] == 'x' || entity[1] == 'X')) {
                        code = std::strtol(entity.c_str() + 2, nullptr, 16);
                        ok = true;
                    } else {
                        code = std::strtol(entity.c_str() + 1, nullptr, 10);
                        ok = true;
                    }
                    if (ok && code > 0 && code < 128) {
                        out.push_back(static_cast<char>(code));
                        i = semi + 1;
                        continue;
                    }
                }
            }
        }
        out.push_back(raw[i]);
        ++i;
    }
    return out;
}

class Parser {
public:
    explicit Parser(const std::string &text) : m_text(text) {}

    bool parse(Element &root, ParseError *error)
    {
        skipProlog();
        skipWhitespaceAndMisc();
        if (!atElementStart()) {
            fail(error, "Expected root element");
            return false;
        }
        if (!parseElement(root)) {
            if (error)
                *error = m_error;
            return false;
        }
        return true;
    }

private:
    const std::string &m_text;
    std::size_t m_pos = 0;
    int m_line = 1;
    int m_column = 1;
    ParseError m_error;

    bool atEnd() const { return m_pos >= m_text.size(); }
    char peek() const { return m_text[m_pos]; }

    void advance()
    {
        if (atEnd())
            return;
        if (m_text[m_pos] == '\n') {
            ++m_line;
            m_column = 1;
        } else {
            ++m_column;
        }
        ++m_pos;
    }

    void fail(ParseError *error, const std::string &message)
    {
        m_error = {message, m_line, m_column};
        if (error)
            *error = m_error;
    }

    bool startsWithAt(std::size_t pos, const std::string &token) const
    {
        return m_text.compare(pos, token.size(), token) == 0;
    }

    void skipWhitespace()
    {
        while (!atEnd() && std::isspace(static_cast<unsigned char>(peek())))
            advance();
    }

    void skipProlog()
    {
        skipWhitespace();
        if (startsWithAt(m_pos, "\xEF\xBB\xBF")) {
            m_pos += 3;
        }
        skipWhitespace();
        if (startsWithAt(m_pos, "<?")) {
            const std::size_t end = m_text.find("?>", m_pos);
            const std::size_t target = (end == std::string::npos) ? m_text.size() : end + 2;
            while (m_pos < target)
                advance();
        }
    }

    void skipWhitespaceAndMisc()
    {
        while (true) {
            skipWhitespace();
            if (startsWithAt(m_pos, "<!--")) {
                const std::size_t end = m_text.find("-->", m_pos);
                const std::size_t target = (end == std::string::npos) ? m_text.size() : end + 3;
                while (m_pos < target)
                    advance();
                continue;
            }
            if (startsWithAt(m_pos, "<?")) {
                const std::size_t end = m_text.find("?>", m_pos);
                const std::size_t target = (end == std::string::npos) ? m_text.size() : end + 2;
                while (m_pos < target)
                    advance();
                continue;
            }
            if (startsWithAt(m_pos, "<!")) {
                // Handles both plain markup declarations (<!DOCTYPE foo>,
                // <!ELEMENT ...>) and a <!DOCTYPE foo [ ... ]> with an
                // internal subset, whose terminator is "]>" rather than the
                // first '>' (which would land inside the subset).
                const std::size_t bracket = m_text.find('[', m_pos);
                const std::size_t firstGt = m_text.find('>', m_pos);
                std::size_t target;
                if (bracket != std::string::npos && (firstGt == std::string::npos || bracket < firstGt)) {
                    const std::size_t closeBracket = m_text.find("]>", bracket);
                    target = (closeBracket == std::string::npos) ? m_text.size() : closeBracket + 2;
                } else {
                    target = (firstGt == std::string::npos) ? m_text.size() : firstGt + 1;
                }
                while (m_pos < target)
                    advance();
                continue;
            }
            break;
        }
    }

    bool atElementStart() const
    {
        return !atEnd() && peek() == '<' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] != '/';
    }

    static bool isNameChar(char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == ':';
    }

    std::string parseName()
    {
        const std::size_t start = m_pos;
        while (!atEnd() && isNameChar(peek()))
            advance();
        return m_text.substr(start, m_pos - start);
    }

    bool parseElement(Element &element)
    {
        if (peek() != '<') {
            fail(nullptr, "Expected '<'");
            return false;
        }
        advance();
        element.tag = parseName();
        if (element.tag.empty()) {
            fail(nullptr, "Expected element name");
            return false;
        }

        while (true) {
            skipWhitespace();
            if (atEnd()) {
                fail(nullptr, "Unexpected end of document in tag " + element.tag);
                return false;
            }
            if (peek() == '/' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '>') {
                advance();
                advance();
                return true;
            }
            if (peek() == '>') {
                advance();
                break;
            }
            const std::string attrName = parseName();
            if (attrName.empty()) {
                fail(nullptr, "Malformed attribute in tag " + element.tag);
                return false;
            }
            skipWhitespace();
            std::string attrValue;
            if (!atEnd() && peek() == '=') {
                advance();
                skipWhitespace();
                if (atEnd() || (peek() != '"' && peek() != '\'')) {
                    fail(nullptr, "Expected quoted attribute value");
                    return false;
                }
                const char quote = peek();
                advance();
                const std::size_t start = m_pos;
                while (!atEnd() && peek() != quote)
                    advance();
                attrValue = decodeEntities(m_text.substr(start, m_pos - start));
                if (atEnd()) {
                    fail(nullptr, "Unterminated attribute value");
                    return false;
                }
                advance();
            }
            element.attributes[attrName] = attrValue;
        }

        std::string textBuffer;
        while (true) {
            if (atEnd()) {
                fail(nullptr, "Unexpected end of document, missing </" + element.tag + ">");
                return false;
            }
            if (startsWithAt(m_pos, "<!--")) {
                const std::size_t end = m_text.find("-->", m_pos);
                const std::size_t target = (end == std::string::npos) ? m_text.size() : end + 3;
                while (m_pos < target)
                    advance();
                continue;
            }
            if (peek() == '<' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '/') {
                element.text += decodeEntities(textBuffer);
                textBuffer.clear();
                advance();
                advance();
                const std::string closeName = parseName();
                skipWhitespace();
                if (atEnd() || peek() != '>') {
                    fail(nullptr, "Malformed closing tag for " + element.tag);
                    return false;
                }
                advance();
                if (closeName != element.tag) {
                    fail(nullptr, "Mismatched closing tag: expected " + element.tag + ", got " + closeName);
                    return false;
                }
                return true;
            }
            if (atElementStart()) {
                element.text += decodeEntities(textBuffer);
                textBuffer.clear();
                Element child;
                if (!parseElement(child))
                    return false;
                element.children.push_back(std::move(child));
                continue;
            }
            textBuffer.push_back(peek());
            advance();
        }
    }
};

void collectByTag(const Element &element, const std::string &name, std::vector<const Element *> &out)
{
    if (element.tag == name)
        out.push_back(&element);
    for (const Element &child : element.children)
        collectByTag(child, name, out);
}

void collectText(const Element &element, std::string &out)
{
    out += element.text;
    for (const Element &child : element.children)
        collectText(child, out);
}

void appendEscaped(std::string &out, const std::string &value, bool isAttribute)
{
    for (char c : value) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"':
            if (isAttribute)
                out += "&quot;";
            else
                out.push_back(c);
            break;
        default:
            out.push_back(c);
        }
    }
}

} // namespace

std::string Element::attribute(const std::string &name, const std::string &fallback) const
{
    const auto it = attributes.find(name);
    return it == attributes.end() ? fallback : it->second;
}

std::string Element::allText() const
{
    std::string out;
    collectText(*this, out);
    return out;
}

std::vector<const Element *> Element::elementsByTagName(const std::string &name) const
{
    std::vector<const Element *> out;
    for (const Element &child : children)
        collectByTag(child, name, out);
    return out;
}

bool parseDocument(const std::string &xmlText, Element &root, ParseError *error)
{
    Parser parser(xmlText);
    return parser.parse(root, error);
}

std::string escapeText(const std::string &value)
{
    std::string out;
    appendEscaped(out, value, false);
    return out;
}

std::string escapeAttribute(const std::string &value)
{
    std::string out;
    appendEscaped(out, value, true);
    return out;
}

Writer::Writer(bool autoFormat)
    : m_autoFormat(autoFormat)
{
}

void Writer::indent()
{
    if (!m_autoFormat)
        return;
    m_out += '\n';
    m_out.append(m_stack.size() * 1, '\t');
}

void Writer::closeStartTagIfNeeded()
{
    if (m_startTagOpen) {
        m_out += '>';
        m_startTagOpen = false;
    }
}

void Writer::startDocument()
{
    m_out += R"(<?xml version="1.0" encoding="UTF-8"?>)";
}

void Writer::startElement(const std::string &name)
{
    closeStartTagIfNeeded();
    indent();
    m_out += '<';
    m_out += name;
    m_stack.push_back(name);
    m_startTagOpen = true;
}

void Writer::writeAttribute(const std::string &name, const std::string &value)
{
    m_out += ' ';
    m_out += name;
    m_out += "=\"";
    m_out += escapeAttribute(value);
    m_out += '"';
}

void Writer::writeTextElement(const std::string &name, const std::string &text)
{
    startElement(name);
    closeStartTagIfNeeded();
    m_out += escapeText(text);
    m_out += "</";
    m_out += name;
    m_out += '>';
    m_stack.pop_back();
}

void Writer::endElement()
{
    const std::string name = m_stack.back();
    m_stack.pop_back();
    if (m_startTagOpen) {
        m_out += "/>";
        m_startTagOpen = false;
        return;
    }
    indent();
    m_out += "</";
    m_out += name;
    m_out += '>';
}

void Writer::endDocument()
{
    closeStartTagIfNeeded();
    if (m_autoFormat)
        m_out += '\n';
}

} // namespace scap::xml
