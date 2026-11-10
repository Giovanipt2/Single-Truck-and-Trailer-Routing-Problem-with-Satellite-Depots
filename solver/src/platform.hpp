/**
 * @file platform.hpp
 * @brief The only place with operating-system specific code.
 *
 * Paths are carried through the program as UTF-8 std::string. On Windows,
 * command-line arguments are read as UTF-16 (wmain) and converted to UTF-8,
 * and files are opened through wide-character APIs, so that paths with
 * accents or other non-ASCII characters (e.g. "Alès", "Ω") work everywhere.
 */
#pragma once

#include <string>

namespace sttrpsd {

/**
 * @brief Reads a whole file into memory.
 * @param utf8_path File path encoded in UTF-8.
 * @param[out] content File bytes on success.
 * @return true on success, false if the file cannot be opened or read.
 */
bool read_file(const std::string& utf8_path, std::string& content);

/**
 * @brief Writes a file atomically: temporary file in the same directory, then rename.
 *
 * A reader (the harness) therefore sees either the previous file or the
 * complete new file, never a partially written one. On POSIX, rename()
 * atomically replaces an existing target. On Windows, rename fails if the
 * target exists, so MoveFileExW(MOVEFILE_REPLACE_EXISTING) is used instead.
 *
 * @param utf8_path Destination path encoded in UTF-8. Its directory must exist.
 * @param content Bytes to write.
 * @param[out] error Human-readable reason on failure.
 * @return true on success. On failure the temporary file is removed.
 */
bool write_file_atomically(const std::string& utf8_path, const std::string& content,
                           std::string& error);

#ifdef _WIN32
/** @brief Converts a UTF-16 command-line argument (from wmain) to UTF-8. */
std::string wide_to_utf8(const wchar_t* text);
#endif

}  // namespace sttrpsd
