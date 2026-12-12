#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace sf::model {

/// A parsed JSON document. Small on purpose: glTF needs objects, arrays,
/// numbers, strings and booleans, and nothing else in this project needs JSON,
/// so the parser is here instead of a third-party dependency.
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members;

    bool isNull() const { return type == Type::Null; }
    bool isBool() const { return type == Type::Bool; }
    bool isNumber() const { return type == Type::Number; }
    bool isString() const { return type == Type::String; }
    bool isArray() const { return type == Type::Array; }
    bool isObject() const { return type == Type::Object; }

    /// Object member, or null when this is not an object or the key is absent.
    const JsonValue* find(const std::string& key) const;
    /// Array element, or null when out of range or not an array.
    const JsonValue* at(std::size_t index) const;

    std::size_t size() const { return isArray() ? items.size() : members.size(); }
    double numOr(double fallback) const { return isNumber() ? number : fallback; }
    int intOr(int fallback) const { return isNumber() ? static_cast<int>(number) : fallback; }
    const std::string& strOr(const std::string& fallback) const {
        return isString() ? text : fallback;
    }
};

/// Parses a complete JSON document. Returns false and fills `error` with the
/// reason and the byte offset on any syntax error, so a malformed asset is a
/// message rather than a crash. Nesting is capped so a hostile file cannot
/// exhaust the stack.
bool parseJson(const std::string& text, JsonValue* out, std::string* error);

} // namespace sf::model
