#include "json.h"

namespace mcpp {

namespace {

class Parser {
public:
    Parser(const std::string& s) : text(s) {}

    JsonValue parse(std::string* err) {
        skipWs();
        JsonValue v = parseValue();
        skipWs();
        if (!failed && pos != text.size())
            fail("trailing characters after JSON value");
        if (failed && err) *err = errorMsg;
        return v;
    }

private:
    const std::string& text;
    size_t pos = 0;
    bool failed = false;
    std::string errorMsg;
    int depth = 0;

    void fail(const char* msg) {
        if (!failed) {
            failed = true;
            errorMsg = std::string(msg) + " (at " + std::to_string(pos) + ")";
        }
    }
    void skipWs() {
        while (pos < text.size() &&
               (text[pos] == ' ' || text[pos] == '\t' || text[pos] == '\n' || text[pos] == '\r'))
            pos++;
    }
    bool consume(char c) {
        if (pos < text.size() && text[pos] == c) { pos++; return true; }
        return false;
    }
    bool peek(char c) { return pos < text.size() && text[pos] == c; }

    JsonValue parseValue() {
        JsonValue v;
        if (++depth > 64) { fail("JSON nesting too deep"); return v; }
        skipWs();
        if (failed || pos >= text.size()) { fail("unexpected end of JSON"); return v; }
        char c = text[pos];
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '"') { v.type = JsonValue::Type::String; parseString(v.stringValue); return v; }
        if (c == 't') { expectWord("true"); v.type = JsonValue::Type::Bool; v.boolValue = true; return v; }
        if (c == 'f') { expectWord("false"); v.type = JsonValue::Type::Bool; v.boolValue = false; return v; }
        if (c == 'n') { expectWord("null"); return v; }
        return parseNumber();
    }

    void expectWord(const char* w) {
        size_t n = std::char_traits<char>::length(w);
        if (text.compare(pos, n, w) != 0) fail("invalid literal");
        pos += n;
    }

    JsonValue parseObject() {
        JsonValue v;
        v.type = JsonValue::Type::Object;
        pos++; // {
        skipWs();
        if (consume('}')) return v;
        while (!failed) {
            skipWs();
            if (!peek('"')) { fail("expected key string"); return v; }
            std::string key;
            parseString(key);
            skipWs();
            if (!consume(':')) { fail("expected ':'"); return v; }
            JsonValue value = parseValue();
            v.object[key] = std::move(value);
            skipWs();
            if (consume(',')) continue;
            if (consume('}')) return v;
            fail("expected ',' or '}' in object");
            return v;
        }
        return v;
    }

    JsonValue parseArray() {
        JsonValue v;
        v.type = JsonValue::Type::Array;
        pos++; // [
        skipWs();
        if (consume(']')) return v;
        while (!failed) {
            v.array.push_back(parseValue());
            skipWs();
            if (consume(',')) continue;
            if (consume(']')) return v;
            fail("expected ',' or ']' in array");
            return v;
        }
        return v;
    }

    void parseString(std::string& out) {
        pos++; // opening quote
        out.clear();
        while (!failed) {
            if (pos >= text.size()) { fail("unterminated string"); return; }
            char c = text[pos++];
            if (c == '"') return;
            if (c == '\\') {
                if (pos >= text.size()) { fail("bad escape"); return; }
                char e = text[pos++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        if (pos + 4 > text.size()) { fail("bad \\u escape"); return; }
                        unsigned cp = 0;
                        for (int i = 0; i < 4; i++) {
                            char h = text[pos++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= unsigned(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= unsigned(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= unsigned(h - 'A' + 10);
                            else { fail("bad hex in \\u escape"); return; }
                        }
                        // encode UTF-8 (surrogate pairs folded to replacement char)
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= text.size() &&
                            text[pos] == '\\' && text[pos + 1] == 'u') {
                            unsigned lo = 0;
                            bool ok = true;
                            for (int i = 0; i < 4; i++) {
                                char h = text[pos + 2 + i];
                                lo <<= 4;
                                if (h >= '0' && h <= '9') lo |= unsigned(h - '0');
                                else if (h >= 'a' && h <= 'f') lo |= unsigned(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') lo |= unsigned(h - 'A' + 10);
                                else { ok = false; break; }
                            }
                            if (ok && lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                                pos += 6;
                            }
                        }
                        if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
                        appendUtf8(out, cp);
                        break;
                    }
                    default: fail("unknown escape"); return;
                }
            } else {
                out += c;
            }
        }
    }

    static void appendUtf8(std::string& s, unsigned cp) {
        if (cp < 0x80) s += char(cp);
        else if (cp < 0x800) {
            s += char(0xC0 | (cp >> 6));
            s += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            s += char(0xE0 | (cp >> 12));
            s += char(0x80 | ((cp >> 6) & 0x3F));
            s += char(0x80 | (cp & 0x3F));
        } else {
            s += char(0xF0 | (cp >> 18));
            s += char(0x80 | ((cp >> 12) & 0x3F));
            s += char(0x80 | ((cp >> 6) & 0x3F));
            s += char(0x80 | (cp & 0x3F));
        }
    }

    JsonValue parseNumber() {
        size_t start = pos;
        if (consume('-')) {}
        while (pos < text.size() && ((text[pos] >= '0' && text[pos] <= '9') ||
                                     text[pos] == '.' || text[pos] == 'e' || text[pos] == 'E' ||
                                     text[pos] == '+' || text[pos] == '-'))
            pos++;
        if (pos == start) { fail("invalid number"); return JsonValue{}; }
        JsonValue v;
        v.type = JsonValue::Type::Number;
        v.numberValue = strtod(text.c_str() + start, nullptr);
        return v;
    }
};

void collectChatParts(const JsonValue& v, std::string& out) {
    if (v.type == JsonValue::Type::String) {
        out += v.stringValue;
        return;
    }
    if (v.type != JsonValue::Type::Object) return;
    const JsonValue* tr = v.find("translate");
    const JsonValue* with = v.find("with");
    if (tr && tr->type == JsonValue::Type::String && with && with->type == JsonValue::Type::Array) {
        for (size_t i = 0; i < with->array.size(); i++) {
            if (i) out += ' ';
            collectChatParts(with->array[i], out);
        }
    }
    const JsonValue* t = v.find("text");
    if (t && t->type == JsonValue::Type::String) out += t->stringValue;
    const JsonValue* extra = v.find("extra");
    if (extra && extra->type == JsonValue::Type::Array)
        for (const JsonValue& e : extra->array) collectChatParts(e, out);
}

} // namespace

JsonValue jsonParse(const std::string& text, std::string* errorOut) {
    Parser p(text);
    return p.parse(errorOut);
}

std::string chatComponentToPlain(const JsonValue& v) {
    std::string out;
    collectChatParts(v, out);
    return out;
}

} // namespace mcpp
