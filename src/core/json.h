// MineCraft-CPP: minimal JSON parser for chat components / status responses
#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace mcpp {

class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolValue = false;
    double numberValue = 0;
    std::string stringValue;
    std::vector<JsonValue> array;
    std::map<std::string, JsonValue> object;

    bool isNull() const { return type == Type::Null; }
    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }
    bool isNumber() const { return type == Type::Number; }

    const JsonValue* find(const char* key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    std::string asString(const std::string& def = "") const {
        return type == Type::String ? stringValue : def;
    }
    double asNumber(double def = 0) const {
        return type == Type::Number ? numberValue : def;
    }
};

// Parses JSON text; on failure returns Null-typed value and fills errorOut when given.
JsonValue jsonParse(const std::string& text, std::string* errorOut = nullptr);

// Walks a chat component tree, producing readable plain text:
//  - concatenates "text" and recursive "extra"
//  - for "translate" with "with": joins the parts (heuristic for chat.type.text)
// Keeps § formatting codes so the renderer can colorize.
std::string chatComponentToPlain(const JsonValue& v);

} // namespace mcpp
