/**
 * @file json.hpp
 * @brief Minimal JSON reader and string escaping (no external dependency).
 *
 * Supports everything the course files use: objects (any key order),
 * arrays, strings with escapes (including \uXXXX and surrogate pairs, decoded
 * to UTF-8), numbers, true/false/null and an optional UTF-8 byte-order mark.
 * Unknown object fields are simply kept and ignored by the callers.
 */
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sttrpsd {
namespace json {

/** @brief One JSON value; only the member matching @ref type is meaningful. */
struct Value {
    /** @brief Kind of JSON value. */
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;          ///< Numeric value (always set for numbers).
    bool is_integer = false;      ///< True if the token had no '.', 'e' or 'E' and fits int64.
    std::int64_t integer = 0;     ///< Exact value when is_integer is true.
    std::string text;             ///< String contents (UTF-8).
    std::vector<Value> items;     ///< Array elements.
    std::vector<std::pair<std::string, Value>> members;  ///< Object members, in file order.

    /**
     * @brief Looks up an object member by key.
     * @return Pointer to the value, or nullptr if absent or not an object.
     */
    const Value* find(const std::string& key) const;
};

/**
 * @brief Parses a complete JSON document.
 * @param input Document bytes (UTF-8, optional BOM).
 * @param[out] result Parsed value on success.
 * @param[out] error Message with the byte offset on failure.
 * @return true on success.
 */
bool parse(const std::string& input, Value& result, std::string& error);

/** @brief Returns @p text as a quoted JSON string literal (UTF-8 kept as is). */
std::string quote(const std::string& text);

}  // namespace json
}  // namespace sttrpsd
