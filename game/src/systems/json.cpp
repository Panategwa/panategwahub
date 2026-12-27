#include "json.h"

#include <cstdio>
#include <cstdlib>

const JsonValue* JsonValue::Find(const std::string& key) const
{
    if (type != Type::Object)
        return nullptr;
    for (const auto& member : members)
    {
        if (member.first == key)
            return &member.second;
    }
    return nullptr;
}

std::string JsonValue::GetString(const std::string& key, const std::string& fallback) const
{
    const JsonValue* value = Find(key);
    if (value && value->type == Type::String)
        return value->stringValue;
    return fallback;
}

bool JsonValue::GetBool(const std::string& key, bool fallback) const
{
    const JsonValue* value = Find(key);
    if (value && value->type == Type::Bool)
        return value->boolValue;
    return fallback;
}

double JsonValue::GetNumber(const std::string& key, double fallback) const
{
    const JsonValue* value = Find(key);
    if (value && value->type == Type::Number)
        return value->numberValue;
    return fallback;
}

namespace
{
    struct Parser
    {
        const std::string& text;
        size_t pos = 0;
        int depth = 0;

        void SkipSpace()
        {
            while (pos < text.size())
            {
                char c = text[pos];
                if (c == ' ' || c == '\n' || c == '\r' || c == '\t')
                    pos++;
                else
                    break;
            }
        }

        static void AppendUtf8(std::string& out, unsigned int cp)
        {
            if (cp <= 0x7F)
            {
                out += (char)cp;
            }
            else if (cp <= 0x7FF)
            {
                out += (char)(0xC0 | (cp >> 6));
                out += (char)(0x80 | (cp & 0x3F));
            }
            else if (cp <= 0xFFFF)
            {
                out += (char)(0xE0 | (cp >> 12));
                out += (char)(0x80 | ((cp >> 6) & 0x3F));
                out += (char)(0x80 | (cp & 0x3F));
            }
            else
            {
                out += (char)(0xF0 | (cp >> 18));
                out += (char)(0x80 | ((cp >> 12) & 0x3F));
                out += (char)(0x80 | ((cp >> 6) & 0x3F));
                out += (char)(0x80 | (cp & 0x3F));
            }
        }

        bool ReadHex4(unsigned int& value)
        {
            if (pos + 4 > text.size())
                return false;
            value = 0;
            for (int i = 0; i < 4; i++)
            {
                char c = text[pos++];
                value <<= 4;
                if (c >= '0' && c <= '9') value |= (unsigned int)(c - '0');
                else if (c >= 'a' && c <= 'f') value |= (unsigned int)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') value |= (unsigned int)(c - 'A' + 10);
                else return false;
            }
            return true;
        }

        bool ParseString(std::string& out)
        {
            if (pos >= text.size() || text[pos] != '"')
                return false;
            pos++;
            out.clear();
            while (pos < text.size())
            {
                char c = text[pos++];
                if (c == '"')
                    return true;
                if (c == '\\')
                {
                    if (pos >= text.size())
                        return false;
                    char e = text[pos++];
                    switch (e)
                    {
                        case '"': out += '"'; break;
                        case '\\': out += '\\'; break;
                        case '/': out += '/'; break;
                        case 'b': out += '\b'; break;
                        case 'f': out += '\f'; break;
                        case 'n': out += '\n'; break;
                        case 'r': out += '\r'; break;
                        case 't': out += '\t'; break;
                        case 'u':
                        {
                            unsigned int cp = 0;
                            if (!ReadHex4(cp))
                                return false;
                            // Surrogate pair: high followed by \u low
                            if (cp >= 0xD800 && cp <= 0xDBFF && pos + 6 <= text.size() &&
                                text[pos] == '\\' && text[pos + 1] == 'u')
                            {
                                size_t save = pos;
                                pos += 2;
                                unsigned int low = 0;
                                if (ReadHex4(low) && low >= 0xDC00 && low <= 0xDFFF)
                                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                                else
                                    pos = save;
                            }
                            AppendUtf8(out, cp);
                            break;
                        }
                        default:
                            return false;
                    }
                }
                else
                {
                    out += c;
                }
            }
            return false;
        }

        bool ParseValue(JsonValue& out)
        {
            if (++depth > 64)
                return false;
            SkipSpace();
            if (pos >= text.size())
                return false;

            char c = text[pos];
            bool ok = false;
            if (c == '{')
            {
                out.type = JsonValue::Type::Object;
                pos++;
                SkipSpace();
                if (pos < text.size() && text[pos] == '}')
                {
                    pos++;
                    ok = true;
                }
                else
                {
                    ok = true;
                    while (ok)
                    {
                        SkipSpace();
                        std::string key;
                        if (!ParseString(key))
                        {
                            ok = false;
                            break;
                        }
                        SkipSpace();
                        if (pos >= text.size() || text[pos] != ':')
                        {
                            ok = false;
                            break;
                        }
                        pos++;
                        JsonValue value;
                        if (!ParseValue(value))
                        {
                            ok = false;
                            break;
                        }
                        out.members.emplace_back(std::move(key), std::move(value));
                        SkipSpace();
                        if (pos < text.size() && text[pos] == ',')
                        {
                            pos++;
                            continue;
                        }
                        if (pos < text.size() && text[pos] == '}')
                        {
                            pos++;
                            break;
                        }
                        ok = false;
                    }
                }
            }
            else if (c == '[')
            {
                out.type = JsonValue::Type::Array;
                pos++;
                SkipSpace();
                if (pos < text.size() && text[pos] == ']')
                {
                    pos++;
                    ok = true;
                }
                else
                {
                    ok = true;
                    while (ok)
                    {
                        JsonValue value;
                        if (!ParseValue(value))
                        {
                            ok = false;
                            break;
                        }
                        out.items.push_back(std::move(value));
                        SkipSpace();
                        if (pos < text.size() && text[pos] == ',')
                        {
                            pos++;
                            continue;
                        }
                        if (pos < text.size() && text[pos] == ']')
                        {
                            pos++;
                            break;
                        }
                        ok = false;
                    }
                }
            }
            else if (c == '"')
            {
                out.type = JsonValue::Type::String;
                ok = ParseString(out.stringValue);
            }
            else if (text.compare(pos, 4, "true") == 0)
            {
                out.type = JsonValue::Type::Bool;
                out.boolValue = true;
                pos += 4;
                ok = true;
            }
            else if (text.compare(pos, 5, "false") == 0)
            {
                out.type = JsonValue::Type::Bool;
                out.boolValue = false;
                pos += 5;
                ok = true;
            }
            else if (text.compare(pos, 4, "null") == 0)
            {
                out.type = JsonValue::Type::Null;
                pos += 4;
                ok = true;
            }
            else if (c == '-' || (c >= '0' && c <= '9'))
            {
                out.type = JsonValue::Type::Number;
                char* end = nullptr;
                out.numberValue = std::strtod(text.c_str() + pos, &end);
                if (end == text.c_str() + pos)
                    ok = false;
                else
                {
                    pos = (size_t)(end - text.c_str());
                    ok = true;
                }
            }

            depth--;
            return ok;
        }
    };
}

bool ParseJson(const std::string& text, JsonValue& out)
{
    Parser parser{ text };
    out = JsonValue{};
    if (!parser.ParseValue(out))
        return false;
    parser.SkipSpace();
    return parser.pos == text.size();
}

std::string JsonEscape(const std::string& text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text)
    {
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20)
                {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", (unsigned int)c);
                    out += buf;
                }
                else
                {
                    out += (char)c;
                }
        }
    }
    return out;
}
