/**
 * @file json.cpp
 * @brief Recursive-descent JSON parser and string quoting.
 */
#include "json.hpp"

#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace sttrpsd {
namespace json {

const Value* Value::find(const std::string& key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& member : members) {
        if (member.first == key) return &member.second;
    }
    return nullptr;
}

namespace {

/** @brief Maximum nesting depth, to avoid stack overflow on hostile input. */
constexpr int kMaxDepth = 64;

/** @brief Cursor over the input text with error reporting. */
class Parser {
public:
    explicit Parser(const std::string& input) : s_(input) {}

    /** @brief Parses the whole document; trailing non-space text is an error. */
    bool parse_document(Value& out, std::string& error) {
        // Optional UTF-8 byte-order mark (some Windows editors add one).
        if (s_.compare(0, 3, "\xEF\xBB\xBF") == 0) pos_ = 3;
        if (!parse_value(out, 0)) {
            error = message_;
            return false;
        }
        skip_spaces();
        if (pos_ != s_.size()) {
            fail("unexpected text after the JSON document");
            error = message_;
            return false;
        }
        return true;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;
    std::string message_;

    bool fail(const std::string& what) {
        if (message_.empty()) message_ = "JSON error at byte " + std::to_string(pos_) + ": " + what;
        return false;
    }

    void skip_spaces() {
        while (pos_ < s_.size() &&
               (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool parse_value(Value& out, int depth) {
        if (depth > kMaxDepth) return fail("nesting too deep");
        skip_spaces();
        if (pos_ >= s_.size()) return fail("unexpected end of input");
        const char c = s_[pos_];
        if (c == '{') return parse_object(out, depth);
        if (c == '[') return parse_array(out, depth);
        if (c == '"') {
            out.type = Value::Type::String;
            return parse_string(out.text);
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
        if (s_.compare(pos_, 4, "true") == 0) {
            out.type = Value::Type::Bool;
            out.boolean = true;
            pos_ += 4;
            return true;
        }
        if (s_.compare(pos_, 5, "false") == 0) {
            out.type = Value::Type::Bool;
            out.boolean = false;
            pos_ += 5;
            return true;
        }
        if (s_.compare(pos_, 4, "null") == 0) {
            out.type = Value::Type::Null;
            pos_ += 4;
            return true;
        }
        return fail("unexpected character");
    }

    bool parse_object(Value& out, int depth) {
        out.type = Value::Type::Object;
        ++pos_;  // '{'
        skip_spaces();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (true) {
            skip_spaces();
            if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected an object key");
            std::string key;
            if (!parse_string(key)) return false;
            skip_spaces();
            if (pos_ >= s_.size() || s_[pos_] != ':') return fail("expected ':'");
            ++pos_;
            Value value;
            if (!parse_value(value, depth + 1)) return false;
            out.members.emplace_back(std::move(key), std::move(value));
            skip_spaces();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return fail("expected ',' or '}'");
        }
    }

    bool parse_array(Value& out, int depth) {
        out.type = Value::Type::Array;
        ++pos_;  // '['
        skip_spaces();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            Value item;
            if (!parse_value(item, depth + 1)) return false;
            out.items.push_back(std::move(item));
            skip_spaces();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return fail("expected ',' or ']'");
        }
    }

    /** @brief Reads 4 hex digits after "\u". */
    bool parse_hex4(unsigned& code) {
        if (pos_ + 4 > s_.size()) return fail("truncated \\u escape");
        code = 0;
        for (int k = 0; k < 4; ++k) {
            const char h = s_[pos_++];
            code <<= 4;
            if (h >= '0' && h <= '9') code |= static_cast<unsigned>(h - '0');
            else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned>(h - 'a' + 10);
            else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned>(h - 'A' + 10);
            else return fail("invalid hex digit in \\u escape");
        }
        return true;
    }

    /** @brief Appends the UTF-8 encoding of a Unicode code point. */
    static void append_utf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    bool parse_string(std::string& out) {
        ++pos_;  // opening quote
        out.clear();
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
            if (c != '\\') {
                out += c;  // raw UTF-8 bytes are copied unchanged
                continue;
            }
            if (pos_ >= s_.size()) break;
            const char e = s_[pos_++];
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
                    unsigned cp = 0;
                    if (!parse_hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {  // high surrogate: expect a low one
                        unsigned low = 0;
                        if (s_.compare(pos_, 2, "\\u") != 0) return fail("unpaired surrogate");
                        pos_ += 2;
                        if (!parse_hex4(low)) return false;
                        if (low < 0xDC00 || low > 0xDFFF) return fail("invalid low surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return fail("unpaired surrogate");
                    }
                    append_utf8(out, cp);
                    break;
                }
                default: return fail("invalid escape sequence");
            }
        }
        return fail("unterminated string");
    }

    bool parse_number(Value& out) {
        const size_t start = pos_;
        if (s_[pos_] == '-') ++pos_;
        bool integer_token = true;
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c >= '0' && c <= '9') {
                ++pos_;
            } else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
                integer_token = false;
                ++pos_;
            } else {
                break;
            }
        }
        const std::string token = s_.substr(start, pos_ - start);
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size() || token == "-") return fail("invalid number");
        if (!std::isfinite(value)) return fail("number out of range");
        out.type = Value::Type::Number;
        out.number = value;
        if (integer_token) {
            errno = 0;
            const long long exact = std::strtoll(token.c_str(), &end, 10);
            if (errno == 0) {
                out.is_integer = true;
                out.integer = static_cast<std::int64_t>(exact);
            }
        }
        return true;
    }
};

}  // namespace

bool parse(const std::string& input, Value& result, std::string& error) {
    result = Value();
    Parser parser(input);
    return parser.parse_document(result, error);
}

std::string quote(const std::string& text) {
    static const char* hex = "0123456789abcdef";
    std::string out = "\"";
    for (char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (u < 0x20) {
            out += "\\u00";
            out += hex[u >> 4];
            out += hex[u & 0xF];
        } else {
            out += c;  // printable ASCII and UTF-8 bytes are written unchanged
        }
    }
    out += '"';
    return out;
}

}  // namespace json
}  // namespace sttrpsd
