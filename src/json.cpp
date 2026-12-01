#include "json.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sb {
namespace detail {

struct JsonParser {
    struct Cursor {
        std::string_view s;
        size_t i = 0;
        std::string err;

        bool eof() const { return i >= s.size(); }
        char peek() const { return i < s.size() ? s[i] : '\0'; }

        void skipWs() {
            while (i < s.size()) {
                char c = s[i];
                if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                    ++i;
                } else {
                    break;
                }
            }
        }

        bool fail(const char* msg) {
            if (err.empty()) {
                err = std::string(msg) + " at offset " + std::to_string(i);
            }
            return false;
        }
    };

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    static bool parseHex4(Cursor& c, uint32_t& out) {
        if (c.i + 4 > c.s.size()) return c.fail("truncated \\u escape");
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) {
            char ch = c.s[c.i + k];
            v <<= 4;
            if (ch >= '0' && ch <= '9') {
                v |= static_cast<uint32_t>(ch - '0');
            } else if (ch >= 'a' && ch <= 'f') {
                v |= static_cast<uint32_t>(ch - 'a' + 10);
            } else if (ch >= 'A' && ch <= 'F') {
                v |= static_cast<uint32_t>(ch - 'A' + 10);
            } else {
                return c.fail("bad hex digit in \\u escape");
            }
        }
        c.i += 4;
        out = v;
        return true;
    }

    static bool parseString(Cursor& c, std::string& out) {
        // 调用前 c.peek() == '"'
        ++c.i;
        out.clear();
        while (true) {
            if (c.eof()) return c.fail("unterminated string");
            char ch = c.s[c.i];
            if (ch == '"') {
                ++c.i;
                return true;
            }
            if (ch != '\\') {
                // 快速路径：整段无转义字符
                size_t start = c.i;
                while (c.i < c.s.size() && c.s[c.i] != '"' && c.s[c.i] != '\\') ++c.i;
                out.append(c.s.data() + start, c.i - start);
                continue;
            }
            ++c.i;  // 跳过反斜杠
            if (c.eof()) return c.fail("bad escape");
            char e = c.s[c.i++];
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parseHex4(c, cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && c.i + 1 < c.s.size() && c.s[c.i] == '\\' &&
                        c.s[c.i + 1] == 'u') {
                        size_t save = c.i;
                        c.i += 2;
                        uint32_t lo = 0;
                        if (!parseHex4(c, lo)) return false;
                        if (lo >= 0xDC00 && lo <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        } else {
                            c.i = save;
                        }
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default:
                    return c.fail("unknown escape");
            }
        }
    }

    static bool parseNumber(Cursor& c, double& out) {
        size_t start = c.i;
        if (c.peek() == '-' || c.peek() == '+') ++c.i;
        while (c.i < c.s.size()) {
            char ch = c.s[c.i];
            if ((ch >= '0' && ch <= '9') || ch == '.' || ch == 'e' || ch == 'E' || ch == '+' || ch == '-') {
                ++c.i;
            } else {
                break;
            }
        }
        if (c.i == start) return c.fail("bad number");
        std::string tmp(c.s.data() + start, c.i - start);
        out = std::strtod(tmp.c_str(), nullptr);
        return true;
    }

    static bool parseValue(Cursor& c, JsonValue& out, int depth) {
        if (depth > 200) return c.fail("nesting too deep");
        c.skipWs();
        if (c.eof()) return c.fail("unexpected end");
        char ch = c.peek();
        switch (ch) {
            case '{': {
                ++c.i;
                out.type_ = JsonValue::Type::Object;
                c.skipWs();
                if (c.peek() == '}') {
                    ++c.i;
                    return true;
                }
                while (true) {
                    c.skipWs();
                    if (c.peek() != '"') return c.fail("expected object key");
                    std::string key;
                    if (!parseString(c, key)) return false;
                    c.skipWs();
                    if (c.peek() != ':') return c.fail("expected ':'");
                    ++c.i;
                    JsonValue child;
                    if (!parseValue(c, child, depth + 1)) return false;
                    out.obj_.emplace_back(std::move(key), std::move(child));
                    c.skipWs();
                    if (c.peek() == ',') {
                        ++c.i;
                        continue;
                    }
                    if (c.peek() == '}') {
                        ++c.i;
                        return true;
                    }
                    return c.fail("expected ',' or '}'");
                }
            }
            case '[': {
                ++c.i;
                out.type_ = JsonValue::Type::Array;
                c.skipWs();
                if (c.peek() == ']') {
                    ++c.i;
                    return true;
                }
                while (true) {
                    JsonValue child;
                    if (!parseValue(c, child, depth + 1)) return false;
                    out.arr_.push_back(std::move(child));
                    c.skipWs();
                    if (c.peek() == ',') {
                        ++c.i;
                        continue;
                    }
                    if (c.peek() == ']') {
                        ++c.i;
                        return true;
                    }
                    return c.fail("expected ',' or ']'");
                }
            }
            case '"': {
                out.type_ = JsonValue::Type::String;
                return parseString(c, out.str_);
            }
            case 't':
                if (c.s.compare(c.i, 4, "true") == 0) {
                    c.i += 4;
                    out.type_ = JsonValue::Type::Bool;
                    out.bool_ = true;
                    return true;
                }
                return c.fail("bad literal");
            case 'f':
                if (c.s.compare(c.i, 5, "false") == 0) {
                    c.i += 5;
                    out.type_ = JsonValue::Type::Bool;
                    out.bool_ = false;
                    return true;
                }
                return c.fail("bad literal");
            case 'n':
                if (c.s.compare(c.i, 4, "null") == 0) {
                    c.i += 4;
                    out.type_ = JsonValue::Type::Null;
                    return true;
                }
                return c.fail("bad literal");
            default: {
                out.type_ = JsonValue::Type::Number;
                return parseNumber(c, out.num_);
            }
        }
    }
};

}  // namespace detail

const JsonValue* JsonValue::find(std::string_view key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& kv : obj_) {
        if (kv.first.size() == key.size() && std::memcmp(kv.first.data(), key.data(), key.size()) == 0) {
            return &kv.second;
        }
    }
    return nullptr;
}

std::string JsonValue::getString(std::string_view key, const std::string& def) const {
    const JsonValue* v = find(key);
    if (!v) return def;
    if (v->isString()) return v->asString();
    if (v->isNumber()) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%g", v->asNumber());
        return std::string(buf);
    }
    return def;
}

bool JsonValue::getBool(std::string_view key, bool def) const {
    const JsonValue* v = find(key);
    return v ? v->asBool(def) : def;
}

double JsonValue::getNumber(std::string_view key, double def) const {
    const JsonValue* v = find(key);
    if (!v) return def;
    if (v->isNumber()) return v->asNumber();
    if (v->isString()) return std::atof(v->asString().c_str());
    return def;
}

const JsonValue* JsonValue::findPath(std::string_view path) const {
    const JsonValue* cur = this;
    size_t pos = 0;
    while (pos <= path.size()) {
        size_t dot = path.find('.', pos);
        std::string_view seg = (dot == std::string_view::npos) ? path.substr(pos)
                                                              : path.substr(pos, dot - pos);
        if (!cur) return nullptr;
        cur = cur->find(seg);
        if (dot == std::string_view::npos) break;
        pos = dot + 1;
    }
    return cur;
}

bool JsonValue::parse(std::string_view text, JsonValue& out, std::string* errorOut) {
    detail::JsonParser::Cursor c;
    c.s = text;
    out = JsonValue();
    // 跳过 UTF-8 BOM
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        c.i = 3;
    }
    bool ok = detail::JsonParser::parseValue(c, out, 0);
    if (!ok && errorOut) *errorOut = c.err;
    return ok;
}

std::string jsonEscape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 16);
    for (unsigned char ch : raw) {
        switch (ch) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
        }
    }
    return out;
}

void jsonAppendString(std::string& out, std::string_view raw) {
    out.push_back('"');
    out += jsonEscape(raw);
    out.push_back('"');
}

}  // namespace sb
