#pragma once
#include <string>
#include <vector>
#include <utility>

// Very small JSON reader used for the Panategwa Hub network answers.
// It only reads; the game never needs to build JSON from values.
struct JsonValue
{
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolValue = false;
    double numberValue = 0.0;
    std::string stringValue;
    std::vector<JsonValue> items;                          // Array
    std::vector<std::pair<std::string, JsonValue>> members; // Object

    // Object lookup. Returns nullptr when the key is missing or this is not an object.
    const JsonValue* Find(const std::string& key) const;
    std::string GetString(const std::string& key, const std::string& fallback = "") const;
    bool GetBool(const std::string& key, bool fallback = false) const;
    double GetNumber(const std::string& key, double fallback = 0.0) const;
};

bool ParseJson(const std::string& text, JsonValue& out);

// Escapes text so it can be placed inside a JSON string literal.
std::string JsonEscape(const std::string& text);
