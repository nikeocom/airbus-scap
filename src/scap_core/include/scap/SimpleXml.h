#pragma once

// A tiny dependency-free XML reader/writer covering exactly the subset of XML
// this codebase relies on (elements, attributes, text content, no
// namespaces/DTDs/CDATA). Replaces QDomDocument/QXmlStreamWriter.

#include <map>
#include <string>
#include <vector>

namespace scap::xml {

struct Element {
    std::string tag;
    std::map<std::string, std::string> attributes;
    std::vector<Element> children;
    std::string text;

    std::string attribute(const std::string &name, const std::string &fallback = {}) const;
    // Concatenation of this element's own text and all descendant text,
    // mirroring QDomElement::text().
    std::string allText() const;
    // Recursively collects every descendant (and self) element with the
    // given tag name, in document order, mirroring
    // QDomElement::elementsByTagName().
    std::vector<const Element *> elementsByTagName(const std::string &name) const;
};

struct ParseError {
    std::string message;
    int line = 0;
    int column = 0;
};

// Parses `xmlText` into `root` (the document element). Returns false and
// fills `error` on malformed input.
bool parseDocument(const std::string &xmlText, Element &root, ParseError *error = nullptr);

// --- Writer -----------------------------------------------------------

class Writer {
public:
    explicit Writer(bool autoFormat = true);

    void startDocument();
    void startElement(const std::string &name);
    void writeAttribute(const std::string &name, const std::string &value);
    void writeTextElement(const std::string &name, const std::string &text);
    void endElement();
    void endDocument();

    const std::string &result() const { return m_out; }

private:
    void indent();
    void closeStartTagIfNeeded();

    std::string m_out;
    std::vector<std::string> m_stack;
    bool m_autoFormat;
    bool m_startTagOpen = false;
};

std::string escapeText(const std::string &value);
std::string escapeAttribute(const std::string &value);

} // namespace scap::xml
