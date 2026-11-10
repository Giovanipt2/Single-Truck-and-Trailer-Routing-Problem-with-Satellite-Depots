/**
 * @file platform.cpp
 * @brief File input/output with portable UTF-8 paths and atomic replacement.
 */
#include "platform.hpp"

#include <cstdio>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace sttrpsd {
namespace {

#ifdef _WIN32
/** @brief Converts a UTF-8 string to UTF-16 for the Windows wide-character API. */
std::wstring utf8_to_wide(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                         nullptr, 0);
    std::wstring result(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &result[0], size);
    return result;
}
#endif

/** @brief Opens a file from a UTF-8 path (fopen semantics for @p mode). */
std::FILE* open_file(const std::string& utf8_path, const char* mode) {
#ifdef _WIN32
    return _wfopen(utf8_to_wide(utf8_path).c_str(), utf8_to_wide(mode).c_str());
#else
    return std::fopen(utf8_path.c_str(), mode);
#endif
}

/** @brief Deletes a file, ignoring errors (used to clean up temporaries). */
void remove_file(const std::string& utf8_path) {
#ifdef _WIN32
    _wremove(utf8_to_wide(utf8_path).c_str());
#else
    std::remove(utf8_path.c_str());
#endif
}

/** @brief Current process id, used to give the temporary file a unique name. */
unsigned long process_id() {
#ifdef _WIN32
    return static_cast<unsigned long>(GetCurrentProcessId());
#else
    return static_cast<unsigned long>(getpid());
#endif
}

/** @brief Replaces @p target by @p source in one step (atomic on the same volume). */
bool replace_file(const std::string& source, const std::string& target) {
#ifdef _WIN32
    return MoveFileExW(utf8_to_wide(source).c_str(), utf8_to_wide(target).c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return std::rename(source.c_str(), target.c_str()) == 0;
#endif
}

}  // namespace

#ifdef _WIN32
std::string wide_to_utf8(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return std::string();
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, &result[0], size, nullptr, nullptr);
    result.resize(static_cast<size_t>(size - 1));  // drop the terminating NUL
    return result;
}
#endif

bool read_file(const std::string& utf8_path, std::string& content) {
    std::FILE* file = open_file(utf8_path, "rb");
    if (file == nullptr) return false;
    content.clear();
    char buffer[65536];
    size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof buffer, file)) > 0) content.append(buffer, count);
    const bool ok = std::ferror(file) == 0;
    std::fclose(file);
    return ok;
}

bool write_file_atomically(const std::string& utf8_path, const std::string& content,
                           std::string& error) {
    // Same directory as the target, so the final rename never crosses volumes.
    const std::string temporary = utf8_path + ".tmp-" + std::to_string(process_id());
    std::FILE* file = open_file(temporary, "wb");
    if (file == nullptr) {
        error = "cannot create temporary file '" + temporary + "'";
        return false;
    }
    const bool written = std::fwrite(content.data(), 1, content.size(), file) == content.size();
    const bool flushed = std::fflush(file) == 0;
    const bool closed = std::fclose(file) == 0;
    if (!(written && flushed && closed)) {
        remove_file(temporary);
        error = "cannot write temporary file '" + temporary + "'";
        return false;
    }
    if (!replace_file(temporary, utf8_path)) {
        remove_file(temporary);
        error = "cannot rename temporary file onto '" + utf8_path + "'";
        return false;
    }
    return true;
}

}  // namespace sttrpsd
