// What a probe's command line needs besides its checks, shared by slopcap-sonyprobe and slopcap-nikonprobe: everything
// said going to the console and into the text report, the report files' names, and the window kept open when the
// program was started from Explorer.
#pragma once

#include <cctype>
#include <cstring>
#include <ctime>
#include <iostream>
#include <streambuf>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace sonyprobe {

/// Everything said goes to the console, as it is said, and into the text report.
struct Tee : std::streambuf {
    int overflow(int c) override {
        if (c == EOF) return 0;
        const char ch = static_cast<char>(c);
        return xsputn(&ch, 1) == 1 ? c : EOF;
    }
    std::streamsize xsputn(const char* s, std::streamsize n) override {
        std::cout.write(s, n);
        text.append(s, static_cast<std::size_t>(n));
        if (std::memchr(s, '\n', static_cast<std::size_t>(n))) std::cout.flush();
        return n;
    }
    std::string text;
};

/// The time now for a file name: "20261204-213000".
inline std::string stamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm);
    return b;
}

/// A camera's name as part of a file name.
inline std::string safe(std::string s) {
    for (auto& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-') c = '_';
    return s.empty() ? "camera" : s;
}

/// Started from Explorer (a console of its own): wait before the window closes.
inline void pauseIfOwnConsole() {
#ifdef _WIN32
    DWORD ids[2];
    if (GetConsoleProcessList(ids, 2) == 1) {
        std::cout << "\nPress Enter to close this window." << std::endl;
        std::string line;
        std::getline(std::cin, line);
    }
#endif
}

}  // namespace sonyprobe
