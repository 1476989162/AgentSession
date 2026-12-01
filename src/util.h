// util.h - 通用工具：字符串、时间、文件、文本清洗
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace sb {

// ---- 字符串 ----
std::string toLowerAscii(std::string_view s);
bool startsWith(std::string_view s, std::string_view p);
bool endsWith(std::string_view s, std::string_view p);
bool contains(std::string_view s, std::string_view p);
std::string trim(std::string_view s);
std::vector<std::string> split(std::string_view s, char sep);

// 大小写不敏感的子串查找（ASCII 折叠，中文原样比较）
size_t findNoCase(std::string_view hay, std::string_view needle);
bool containsNoCase(std::string_view hay, std::string_view needle);

// ---- UTF-8 ----
// 截断到不超过 maxBytes 且不切断 UTF-8 字符
std::string utf8Truncate(std::string_view s, size_t maxBytes);
// 统计字符数（码点）
size_t utf8Length(std::string_view s);
// 把非法 UTF-8 字节替换为 '?'
std::string utf8Sanitize(std::string_view s);
// 判断是否以合法 UTF-8 起始字节开头
bool utf8Valid(std::string_view s);

// UTF-8 <-> 宽字符（Windows 控制台输出必须用宽字符）
std::wstring utf8ToWide(std::string_view s);
std::string wideToUtf8(std::wstring_view w);

// 终端显示宽度：CJK 汉字/全角符号算 2 格，组合符算 0 格
int displayWidth(std::string_view s);
// 单个码点的显示宽度（供换行算法使用）
int codepointWidth(uint32_t cp);
// 按显示宽度截断（不切断 UTF-8 字符，也不会留下半个双宽字符）
std::string truncateToWidth(std::string_view s, int maxCells);
// 按显示宽度右侧补空格，使总宽恰为 targetCells
std::string padToWidth(std::string_view s, int targetCells);

// ---- 时间 ----
// ISO8601 / epoch 毫秒 统一转成 epoch 毫秒（UTC）
int64_t parseTimestampMs(const std::string& raw);
// epoch 毫秒 -> "YYYY-MM-DD HH:MM:SS"（本地时间）
std::string formatLocalTime(int64_t ms);
// epoch 毫秒 -> "YYYY-MM-DD"
std::string formatLocalDate(int64_t ms);
int64_t nowMs();

// ---- 文件 ----
bool readFileAll(const std::string& path, std::string& out, size_t maxBytes = 512ull * 1024 * 1024);
bool fileExists(const std::string& path);
bool dirExists(const std::string& path);
int64_t fileSize(const std::string& path);
int64_t fileMTimeMs(const std::string& path);
std::string joinPath(const std::string& a, const std::string& b);
std::string fileNameOf(const std::string& path);
std::string dirNameOf(const std::string& path);
std::string homeDir();
// 递归列目录，返回匹配扩展名的文件（扩展名小写，如 ".jsonl"）
void walkFiles(const std::string& root, const std::vector<std::string>& extensions, int maxDepth,
               std::vector<std::string>& out);

// ---- 文本清洗 ----
// 去掉 XML 标签块（如 <system-reminder>...</system-reminder>）与常见上下文前缀
std::string stripContextNoise(const std::string& text);
// 取首行摘要
std::string firstLine(const std::string& text, size_t maxChars);

}  // namespace sb
