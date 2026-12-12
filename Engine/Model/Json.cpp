#include "Model/Json.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace sf::model {
namespace {

constexpr int kMaxDepth = 128;

struct Parser {
    const std::string& text;
    std::size_t position = 0;
    std::string error;
    int depth = 0;

    explicit Parser(const std::string& source) : text(source) {}

    bool fail(const std::string& message) {
        if (error.empty()) {
            error = message + " at byte " + std::to_string(position);
        }
        return false;
    }

    bool atEnd() const { return position >= text.size(); }

    void skipWhitespace() {
        while (!atEnd()) {
            const char c = text[position];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++position;
            } else {
                break;
            }
        }
    }

    static void appendUtf8(std::string* out, unsigned int code) {
        if (code <= 0x7Fu) {
            out->push_back(static_cast<char>(code));
        } else if (code <= 0x7FFu) {
            out->push_back(static_cast<char>(0xC0u | (code >> 6)));
            out->push_back(static_cast<char>(0x80u | (code & 0x3Fu)));
        } else if (code <= 0xFFFFu) {
            out->push_back(static_cast<char>(0xE0u | (code >> 12)));
            out->push_back(static_cast<char>(0x80u | ((code >> 6) & 0x3Fu)));
            out->push_back(static_cast<char>(0x80u | (code & 0x3Fu)));
        } else {
            out->push_back(static_cast<char>(0xF0u | (code >> 18)));
            out->push_back(static_cast<char>(0x80u | ((code >> 12) & 0x3Fu)));
            out->push_back(static_cast<char>(0x80u | ((code >> 6) & 0x3Fu)));
            out->push_back(static_cast<char>(0x80u | (code & 0x3Fu)));
        }
    }

    bool parseHex4(unsigned int* value) {
        if (position + 4 > text.size()) return fail("truncated \\u escape");
        unsigned int result = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text[position++];
            result <<= 4;
            if (c >= '0' && c <= '9') {
                result |= static_cast<unsigned int>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                result |= static_cast<unsigned int>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                result |= static_cast<unsigned int>(c - 'A' + 10);
            } else {
                return fail("bad hex digit in \\u escape");
            }
        }
        *value = result;
        return true;
    }

    bool parseString(std::string* out) {
        if (atEnd() || text[position] != '"') return fail("expected a string");
        ++position;
        out->clear();
        while (true) {
            if (atEnd()) return fail("unterminated string");
            const char c = text[position++];
            if (c == '"') return true;
            if (c != '\\') {
                out->push_back(c);
                continue;
            }
            if (atEnd()) return fail("unterminated escape");
            const char escape = text[position++];
            switch (escape) {
            case '"': out->push_back('"'); break;
            case '\\': out->push_back('\\'); break;
            case '/': out->push_back('/'); break;
            case 'b': out->push_back('\b'); break;
            case 'f': out->push_back('\f'); break;
            case 'n': out->push_back('\n'); break;
            case 'r': out->push_back('\r'); break;
            case 't': out->push_back('\t'); break;
            case 'u': {
                unsigned int code = 0;
                if (!parseHex4(&code)) return false;
                if (code >= 0xD800u && code <= 0xDBFFu) {
                    if (position + 1 < text.size() && text[position] == '\\' &&
                        text[position + 1] == 'u') {
                        position += 2;
                        unsigned int low = 0;
                        if (!parseHex4(&low)) return false;
                        if (low >= 0xDC00u && low <= 0xDFFFu) {
                            code = 0x10000u + ((code - 0xD800u) << 10) + (low - 0xDC00u);
                        } else {
                            return fail("bad low surrogate");
                        }
                    } else {
                        return fail("lone high surrogate");
                    }
                }
                appendUtf8(out, code);
                break;
            }
            default:
                return fail("unknown escape");
            }
        }
    }

    bool parseNumber(double* out) {
        const std::size_t start = position;
        if (!atEnd() && (text[position] == '-' || text[position] == '+')) ++position;
        while (!atEnd() && text[position] >= '0' && text[position] <= '9') ++position;
        if (!atEnd() && text[position] == '.') {
            ++position;
            while (!atEnd() && text[position] >= '0' && text[position] <= '9') ++position;
        }
        if (!atEnd() && (text[position] == 'e' || text[position] == 'E')) {
            ++position;
            if (!atEnd() && (text[position] == '-' || text[position] == '+')) ++position;
            while (!atEnd() && text[position] >= '0' && text[position] <= '9') ++position;
        }
        if (position == start) return fail("expected a number");
        char buffer[64];
        const std::size_t length = position - start;
        if (length >= sizeof(buffer)) return fail("number too long");
        std::memcpy(buffer, text.data() + start, length);
        buffer[length] = '\0';
        *out = std::strtod(buffer, nullptr);
        if (!std::isfinite(*out)) return fail("number is not finite");
        return true;
    }

    bool parseValue(JsonValue* out) {
        if (depth > kMaxDepth) return fail("nesting too deep");
        skipWhitespace();
        if (atEnd()) return fail("unexpected end of document");
        const char c = text[position];
        if (c == '{') return parseObject(out);
        if (c == '[') return parseArray(out);
        if (c == '"') {
            out->type = JsonValue::Type::String;
            return parseString(&out->text);
        }
        if (c == 't') {
            if (text.compare(position, 4, "true") != 0) return fail("expected true");
            position += 4;
            out->type = JsonValue::Type::Bool;
            out->boolean = true;
            return true;
        }
        if (c == 'f') {
            if (text.compare(position, 5, "false") != 0) return fail("expected false");
            position += 5;
            out->type = JsonValue::Type::Bool;
            out->boolean = false;
            return true;
        }
        if (c == 'n') {
            if (text.compare(position, 4, "null") != 0) return fail("expected null");
            position += 4;
            out->type = JsonValue::Type::Null;
            return true;
        }
        out->type = JsonValue::Type::Number;
        return parseNumber(&out->number);
    }

    bool parseArray(JsonValue* out) {
        out->type = JsonValue::Type::Array;
        ++position; // '['
        ++depth;
        skipWhitespace();
        if (!atEnd() && text[position] == ']') {
            ++position;
            --depth;
            return true;
        }
        while (true) {
            JsonValue element;
            if (!parseValue(&element)) return false;
            out->items.push_back(std::move(element));
            skipWhitespace();
            if (atEnd()) return fail("unterminated array");
            if (text[position] == ',') {
                ++position;
                continue;
            }
            if (text[position] == ']') {
                ++position;
                --depth;
                return true;
            }
            return fail("expected , or ] in array");
        }
    }

    bool parseObject(JsonValue* out) {
        out->type = JsonValue::Type::Object;
        ++position; // '{'
        ++depth;
        skipWhitespace();
        if (!atEnd() && text[position] == '}') {
            ++position;
            --depth;
            return true;
        }
        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(&key)) return false;
            skipWhitespace();
            if (atEnd() || text[position] != ':') return fail("expected : after a key");
            ++position;
            JsonValue value;
            if (!parseValue(&value)) return false;
            out->members.emplace_back(std::move(key), std::move(value));
            skipWhitespace();
            if (atEnd()) return fail("unterminated object");
            if (text[position] == ',') {
                ++position;
                continue;
            }
            if (text[position] == '}') {
                ++position;
                --depth;
                return true;
            }
            return fail("expected , or } in object");
        }
    }
};

} // namespace

const JsonValue* JsonValue::find(const std::string& key) const {
    if (!isObject()) return nullptr;
    for (const auto& member : members) {
        if (member.first == key) return &member.second;
    }
    return nullptr;
}

const JsonValue* JsonValue::at(std::size_t index) const {
    if (!isArray() || index >= items.size()) return nullptr;
    return &items[index];
}

bool parseJson(const std::string& text, JsonValue* out, std::string* error) {
    if (!out) return false;
    *out = JsonValue{};
    Parser parser(text);
    if (!parser.parseValue(out)) {
        if (error) *error = parser.error.empty() ? "invalid JSON" : parser.error;
        return false;
    }
    parser.skipWhitespace();
    if (!parser.atEnd()) {
        if (error) *error = "trailing data at byte " + std::to_string(parser.position);
        return false;
    }
    return true;
}

} // namespace sf::model
