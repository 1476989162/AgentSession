#include "util.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <system_error>

namespace sb {
namespace {

// 把本地窄字符串（Windows 下通常是 GBK/ANSI）转成宽字符串。
// 注意：本机中文路径是 ANSI 编码，直接用 u8path 会抛 "Illegal byte sequence"。
std::wstring toWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    // 先按 UTF-8 严格解码，成功则认为是 UTF-8
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n > 0) {
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), static_cast<int>(s.size()), w.data(), n);
        return w;
    }
    // 回退到 ANSI 代码页
    n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

// 宽字符转 UTF-8 窄字符串（内部统一用 UTF-8 存储路径）
std::string toUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::filesystem::path toPath(const std::string& s) { return std::filesystem::path(toWide(s)); }
}  // namespace

std::string toLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) out.push_back(static_cast<char>(std::tolower(ch)));
    return out;
}

bool startsWith(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool endsWith(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

bool contains(std::string_view s, std::string_view p) {
    return s.find(p) != std::string_view::npos;
}

std::string trim(std::string_view s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return std::string(s.substr(b, e - b));
}

std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t pos = s.find(sep, start);
        if (pos == std::string_view::npos) {
            out.emplace_back(s.substr(start));
            break;
        }
        out.emplace_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

size_t findNoCase(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return 0;
    if (needle.size() > hay.size()) return std::string_view::npos;
    const size_t last = hay.size() - needle.size();
    for (size_t i = 0; i <= last; ++i) {
        size_t k = 0;
        while (k < needle.size()) {
            unsigned char a = static_cast<unsigned char>(hay[i + k]);
            unsigned char b = static_cast<unsigned char>(needle[k]);
            if (a < 0x80 && b < 0x80) {
                if (std::tolower(a) != std::tolower(b)) break;
            } else if (a != b) {
                break;
            }
            ++k;
        }
        if (k == needle.size()) return i;
    }
    return std::string_view::npos;
}

bool containsNoCase(std::string_view hay, std::string_view needle) {
    return findNoCase(hay, needle) != std::string_view::npos;
}

size_t utf8Length(std::string_view s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            i += 1;
        } else if ((c >> 5) == 0x6) {
            i += 2;
        } else if ((c >> 4) == 0xE) {
            i += 3;
        } else if ((c >> 3) == 0x1E) {
            i += 4;
        } else {
            i += 1;
        }
        ++n;
    }
    return n;
}

std::string utf8Truncate(std::string_view s, size_t maxBytes) {
    if (s.size() <= maxBytes) return std::string(s);
    size_t cut = maxBytes;
    // 回退到字符起始字节
    while (cut > 0) {
        unsigned char c = static_cast<unsigned char>(s[cut]);
        if ((c & 0xC0) != 0x80) break;
        --cut;
    }
    return std::string(s.substr(0, cut));
}

bool utf8Valid(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t need = 0;
        if (c < 0x80) {
            need = 0;
        } else if ((c >> 5) == 0x6) {
            need = 1;
        } else if ((c >> 4) == 0xE) {
            need = 2;
        } else if ((c >> 3) == 0x1E) {
            need = 3;
        } else {
            return false;
        }
        if (i + need >= s.size() + 0 && need > 0 && i + need > s.size() - 1) return false;
        for (size_t k = 1; k <= need; ++k) {
            unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) return false;
        }
        i += need + 1;
    }
    return true;
}

std::string utf8Sanitize(std::string_view s) {    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        size_t need = 0;
        if (c < 0x80) {
            need = 0;
        } else if ((c >> 5) == 0x6) {
            need = 1;
        } else if ((c >> 4) == 0xE) {
            need = 2;
        } else if ((c >> 3) == 0x1E) {
            need = 3;
        } else {
            out.push_back('?');
            ++i;
            continue;
        }
        bool ok = (i + need) < s.size() + 1 && (i + need) <= s.size() - 1 + 1;
        if (ok) {
            for (size_t k = 1; k <= need; ++k) {
                if (i + k >= s.size()) {
                    ok = false;
                    break;
                }
                unsigned char cc = static_cast<unsigned char>(s[i + k]);
                if ((cc & 0xC0) != 0x80) {
                    ok = false;
                    break;
                }
            }
        }
        if (!ok) {
            out.push_back('?');
            ++i;
            continue;
        }
        out.append(s.data() + i, need + 1);
        i += need + 1;
    }
    return out;
}

namespace {

bool isDigits(std::string_view s, size_t pos, size_t n) {
    if (pos + n > s.size()) return false;
    for (size_t i = 0; i < n; ++i) {
        if (s[pos + i] < '0' || s[pos + i] > '9') return false;
    }
    return true;
}

int toInt(std::string_view s, size_t pos, size_t n) {
    int v = 0;
    for (size_t i = 0; i < n; ++i) v = v * 10 + (s[pos + i] - '0');
    return v;
}

// 把 Y/M/D h:m:s 视为 UTC 转 epoch 毫秒
int64_t toEpochMsUtc(int y, int mo, int d, int h, int mi, int s, int ms) {
    // days from civil algorithm (Howard Hinnant)
    int yy = y - (mo <= 2 ? 1 : 0);
    int era = (yy >= 0 ? yy : yy - 399) / 400;
    unsigned yoe = static_cast<unsigned>(yy - era * 400);
    unsigned doy = static_cast<unsigned>((153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
    int64_t secs = days * 86400 + h * 3600 + mi * 60 + s;
    return secs * 1000 + ms;
}

}  // namespace

int64_t parseTimestampMs(const std::string& raw) {
    std::string s = trim(raw);
    if (s.empty()) return 0;

    // 纯数字：epoch（秒 / 毫秒 / 微秒）
    bool allDigits = true;
    for (char c : s) {
        if (c < '0' || c > '9') {
            allDigits = false;
            break;
        }
    }
    if (allDigits && s.size() >= 9) {
        double v = std::atof(s.c_str());
        if (s.size() >= 16) return static_cast<int64_t>(v / 1000.0);  // 微秒
        if (s.size() >= 12) return static_cast<int64_t>(v);           // 毫秒
        return static_cast<int64_t>(v * 1000.0);                      // 秒
    }

    // ISO8601: 2026-11-04T10:32:42.760Z / 2026-11-04T10:32:42+08:00 / 2026-11-04 10:32:42
    if (s.size() >= 19 && isDigits(s, 0, 4) && s[4] == '-' && isDigits(s, 5, 2)) {
        int y = toInt(s, 0, 4);
        int mo = toInt(s, 5, 2);
        int d = toInt(s, 8, 2);
        int h = 0, mi = 0, sec = 0, ms = 0;
        size_t p = 10;
        while (p < s.size() && (s[p] == 'T' || s[p] == 't' || s[p] == ' ')) ++p;
        if (p + 1 < s.size() && isDigits(s, p, 2)) {
            h = toInt(s, p, 2);
            p += 2;
            if (p < s.size() && s[p] == ':') ++p;
            if (p + 1 < s.size() && isDigits(s, p, 2)) {
                mi = toInt(s, p, 2);
                p += 2;
                if (p < s.size() && s[p] == ':') ++p;
                if (p + 1 < s.size() && isDigits(s, p, 2)) {
                    sec = toInt(s, p, 2);
                    p += 2;
                    if (p < s.size() && s[p] == '.') {
                        ++p;
                        int mul = 100;
                        while (p < s.size() && s[p] >= '0' && s[p] <= '9' && mul > 0) {
                            ms += (s[p] - '0') * mul;
                            mul /= 10;
                            ++p;
                        }
                    }
                }
            }
        }
        // 时区
        int64_t t = toEpochMsUtc(y, mo, d, h, mi, sec, ms);
        if (p < s.size()) {
            char z = s[p];
            if (z == 'Z' || z == 'z') {
                return t;
            }
            if (z == '+' || z == '-') {
                int oh = 0, om = 0;
                if (p + 2 < s.size() && isDigits(s, p + 1, 2)) oh = toInt(s, p + 1, 2);
                if (p + 4 < s.size() && s[p + 3] == ':' && isDigits(s, p + 4, 2)) om = toInt(s, p + 4, 2);
                else if (p + 4 < s.size() && isDigits(s, p + 3, 2)) om = toInt(s, p + 3, 2);
                int64_t off = (oh * 3600 + om * 60) * 1000LL;
                return (z == '+') ? (t - off) : (t + off);
            }
        }
        // 无时区标记：按本地时间处理
        return t;
    }
    return 0;
}

std::string formatLocalTime(int64_t ms) {
    if (ms <= 0) return std::string();
    int64_t secs = ms / 1000;
    time_t t = static_cast<time_t>(secs);
    struct tm tmv;
    localtime_s(&tmv, &t);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d", tmv.tm_year + 1900, tmv.tm_mon + 1,
                  tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    return std::string(buf);
}

std::string formatLocalDate(int64_t ms) {
    if (ms <= 0) return std::string();
    int64_t secs = ms / 1000;
    time_t t = static_cast<time_t>(secs);
    struct tm tmv;
    localtime_s(&tmv, &t);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    return std::string(buf);
}

int64_t nowMs() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    // 100ns since 1601 -> ms since 1970
    return static_cast<int64_t>(u.QuadPart / 10000ULL) - 11644473600000LL;
}

bool readFileAll(const std::string& path, std::string& out, size_t maxBytes) {
    std::error_code ec;
    std::filesystem::path p = toPath(path);
    if (!std::filesystem::is_regular_file(p, ec)) return false;
    auto sz = std::filesystem::file_size(p, ec);
    if (ec) return false;
    size_t toRead = static_cast<size_t>(sz);
    if (toRead > maxBytes) toRead = maxBytes;
    out.clear();
    out.resize(toRead);
    FILE* f = _wfopen(p.wstring().c_str(), L"rb");
    if (!f) return false;
    size_t got = fread(out.data(), 1, toRead, f);
    fclose(f);
    out.resize(got);
    return true;
}

bool fileExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(toPath(path), ec);
}

bool dirExists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::is_directory(toPath(path), ec);
}

int64_t fileSize(const std::string& path) {
    std::error_code ec;
    auto sz = std::filesystem::file_size(toPath(path), ec);
    return ec ? 0 : static_cast<int64_t>(sz);
}

int64_t fileMTimeMs(const std::string& path) {
    // 用 Win32 API 直接取 FILETIME，避免 std::filesystem 时钟转换在不同工具链下不稳定，
    // 否则增量索引会误判文件已变更、每次全量重解析。
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW(toWide(path).c_str(), GetFileExInfoStandard, &fad)) return 0;
    ULARGE_INTEGER u;
    u.LowPart = fad.ftLastWriteTime.dwLowDateTime;
    u.HighPart = fad.ftLastWriteTime.dwHighDateTime;
    if (u.QuadPart == 0) return 0;
    // FILETIME 是 1601 起的 100ns，转成 1970 起的毫秒
    return static_cast<int64_t>(u.QuadPart / 10000ULL) - 11644473600000LL;
}

std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    char last = a.back();
    if (last == '\\' || last == '/') return a + b;
    return a + "\\" + b;
}

std::string fileNameOf(const std::string& path) {
    size_t p = path.find_last_of("\\/");
    return p == std::string::npos ? path : path.substr(p + 1);
}

std::string dirNameOf(const std::string& path) {
    size_t p = path.find_last_of("\\/");
    return p == std::string::npos ? std::string() : path.substr(0, p);
}

std::string homeDir() {
    // 用宽字符 API 取用户目录，再统一转 UTF-8，避免 ANSI 编码歧义
    wchar_t wbuf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", wbuf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return toUtf8(std::wstring(wbuf, n));
    }
    const char* p = std::getenv("USERPROFILE");
    if (p && *p) return std::string(p);
    const char* d = std::getenv("HOMEDRIVE");
    const char* h = std::getenv("HOMEPATH");
    if (d && h) return std::string(d) + std::string(h);
    return "C:\\Users\\Public";
}

void walkFiles(const std::string& root, const std::vector<std::string>& extensions, int maxDepth,
               std::vector<std::string>& out) {
    std::error_code ec;
    std::filesystem::path base = toPath(root);
    if (!std::filesystem::is_directory(base, ec)) return;

    std::vector<std::pair<std::filesystem::path, int>> stack;
    stack.emplace_back(base, 0);
    while (!stack.empty()) {
        auto item = stack.back();
        stack.pop_back();
        std::filesystem::path dir = item.first;
        int depth = item.second;
        if (depth > maxDepth) continue;

        std::filesystem::directory_iterator it(dir, std::filesystem::directory_options::skip_permission_denied,
                                               ec);
        if (ec) {
            ec.clear();
            continue;
        }
        for (const auto& entry : it) {
            std::error_code ec2;
            if (entry.is_directory(ec2)) {
                std::string name = toUtf8(entry.path().filename().wstring());
                if (name == "node_modules" || name == ".git") continue;
                if (depth + 1 <= maxDepth) stack.emplace_back(entry.path(), depth + 1);
            } else if (entry.is_regular_file(ec2)) {
                std::string ext = toLowerAscii(toUtf8(entry.path().extension().wstring()));
                if (extensions.empty()) {
                    out.push_back(toUtf8(entry.path().wstring()));
                } else {
                    for (const auto& e : extensions) {
                        if (ext == e) {
                            out.push_back(toUtf8(entry.path().wstring()));
                            break;
                        }
                    }
                }
            }
        }
    }
}

namespace {

// 去掉从 openTag 到 closeTag 的所有块
void stripBlocks(std::string& s, const std::string& openTag, const std::string& closeTag) {
    while (true) {
        size_t b = s.find(openTag);
        if (b == std::string::npos) return;
        size_t e = s.find(closeTag, b);
        if (e == std::string::npos) {
            s.erase(b);
            return;
        }
        s.erase(b, e + closeTag.size() - b);
    }
}

}  // namespace

std::string stripContextNoise(const std::string& text) {
    static const char* kBlocks[][2] = {
        {"<system-reminder", "</system-reminder>"},
        {"<environment_context>", "</environment_context>"},
        {"<app-context>", "</app-context>"},
        {"<user_info>", "</user_info>"},
        {"<identity_context>", "</identity_context>"},
        {"<current_open_file>", "</current_open_file>"},
        {"<user_query>", "</user_query>"},
        {"<timestamp>", "</timestamp>"},
        {"<image_files>", "</image_files>"},
        {"<project_context>", "</project_context>"},
        {"<files_to_read>", "</files_to_read>"},
        {"<command>", "</command>"},
        {"<command-name>", "</command-name>"},
        {"<command-message>", "</command-message>"},
        {"<command-args>", "</command-args>"},
        {"<local-command-stdout>", "</local-command-stdout>"},
        {"<task-notification>", "</task-notification>"},
        {"<bash-input>", "</bash-input>"},
        {"<bash-stdout>", "</bash-stdout>"},
        {"<tool_use_error>", "</tool_use_error>"},
    };
    std::string s = text;
    for (const auto& blk : kBlocks) stripBlocks(s, blk[0], blk[1]);

    // 去掉 IDE 元数据行
    static const char* kLinePrefixes[] = {
        "current open file is:",
        "OS Version:",
        "Shell:",
        "IDE Theme:",
        "Workspace Folder:",
        "[Image:",
        "[Image]",
    };
    std::string cleaned;
    cleaned.reserve(s.size());
    size_t start = 0;
    while (start <= s.size()) {
        size_t nl = s.find('\n', start);
        std::string_view line(s.data() + start,
                              (nl == std::string::npos ? s.size() : nl) - start);
        bool drop = false;
        for (const char* pfx : kLinePrefixes) {
            if (startsWith(line, pfx)) {
                drop = true;
                break;
            }
        }
        if (!drop) {
            cleaned.append(line.data(), line.size());
            if (nl != std::string::npos) cleaned.push_back('\n');
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return trim(cleaned);
}

std::string firstLine(const std::string& text, size_t maxChars) {
    size_t b = 0;
    while (b < text.size() && (text[b] == ' ' || text[b] == '\n' || text[b] == '\r' || text[b] == '\t')) ++b;
    size_t e = b;
    while (e < text.size() && text[e] != '\n' && text[e] != '\r') ++e;
    std::string line = trim(std::string_view(text).substr(b, e - b));
    if (line.size() > maxChars * 4) {
        // 粗略按字节截断，再由 utf8Truncate 保证边界
        line = utf8Truncate(line, maxChars * 4);
    }
    return line;
}

// ---------------------------------------------------------------------------
// UTF-8 <-> 宽字符
// ---------------------------------------------------------------------------
std::wstring utf8ToWide(std::string_view s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string wideToUtf8(std::wstring_view w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// ---------------------------------------------------------------------------
// 终端显示宽度
// 终端里中日韩字符占 2 格，组合符占 0 格。算错就会整行错位，所以这里
// 按码点区间判断，覆盖常用 CJK / 全角 / 韩文 / 表情。
// ---------------------------------------------------------------------------
namespace {

// 解码一个 UTF-8 码点，返回消耗的字节数
size_t decodeCp(std::string_view s, size_t i, uint32_t& cp) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        cp = c;
        return 1;
    }
    size_t need = 0;
    if ((c >> 5) == 0x6) {
        cp = c & 0x1F;
        need = 1;
    } else if ((c >> 4) == 0xE) {
        cp = c & 0x0F;
        need = 2;
    } else if ((c >> 3) == 0x1E) {
        cp = c & 0x07;
        need = 3;
    } else {
        cp = 0xFFFD;
        return 1;
    }
    if (i + need >= s.size() + 1) {
        cp = 0xFFFD;
        return 1;
    }
    for (size_t k = 1; k <= need; ++k) {
        if (i + k >= s.size()) {
            cp = 0xFFFD;
            return 1;
        }
        unsigned char cc = static_cast<unsigned char>(s[i + k]);
        if ((cc & 0xC0) != 0x80) {
            cp = 0xFFFD;
            return 1;
        }
        cp = (cp << 6) | (cc & 0x3F);
    }
    return need + 1;
}

// 该码点在终端占几格
int cpWidth(uint32_t cp) {
    // 组合符 / 零宽
    if (cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0xFEFF) return 0;
    if (cp >= 0x0300 && cp <= 0x036F) return 0;   // 组合变音符
    if (cp >= 0xFE00 && cp <= 0xFE0F) return 0;   // 变体选择符

    // 宽字符（东亚宽）
    if ((cp >= 0x1100 && cp <= 0x115F) ||    // 韩文字母
        (cp >= 0x2E80 && cp <= 0x303E) ||    // CJK 部首、符号
        (cp >= 0x3041 && cp <= 0x33FF) ||    // 日文假名、CJK 兼容
        (cp >= 0x3400 && cp <= 0x4DBF) ||    // CJK 扩展 A
        (cp >= 0x4E00 && cp <= 0x9FFF) ||    // CJK 基本区
        (cp >= 0xA000 && cp <= 0xA4CF) ||    // 彝文
        (cp >= 0xAC00 && cp <= 0xD7A3) ||    // 韩文音节
        (cp >= 0xF900 && cp <= 0xFAFF) ||    // CJK 兼容汉字
        (cp >= 0xFE30 && cp <= 0xFE6F) ||    // CJK 兼容形式
        (cp >= 0xFF00 && cp <= 0xFF60) ||    // 全角字符
        (cp >= 0xFFE0 && cp <= 0xFFE6) ||    // 全角符号
        (cp >= 0x1F300 && cp <= 0x1F64F) ||  // 表情
        (cp >= 0x1F900 && cp <= 0x1F9FF) ||  // 补充表情
        (cp >= 0x20000 && cp <= 0x3FFFD)) {  // CJK 扩展 B 及以上
        return 2;
    }
    return 1;
}

}  // namespace

int codepointWidth(uint32_t cp) { return cpWidth(cp); }

int displayWidth(std::string_view s) {
    int w = 0;
    for (size_t i = 0; i < s.size();) {
        uint32_t cp = 0;
        size_t used = decodeCp(s, i, cp);
        i += used;
        if (used == 1 && cp == 0xFFFD) continue;  // 非法字节不占宽
        w += cpWidth(cp);
    }
    return w;
}

std::string truncateToWidth(std::string_view s, int maxCells) {
    if (maxCells <= 0) return std::string();
    int w = 0;
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp = 0;
        size_t used = decodeCp(s, i, cp);
        int cw = cpWidth(cp);
        if (w + cw > maxCells) break;
        w += cw;
        i += used;
    }
    return std::string(s.substr(0, i));
}

std::string padToWidth(std::string_view s, int targetCells) {
    std::string out = truncateToWidth(s, targetCells);
    int w = displayWidth(out);
    if (w < targetCells) out.append(static_cast<size_t>(targetCells - w), ' ');
    return out;
}

}  // namespace sb
