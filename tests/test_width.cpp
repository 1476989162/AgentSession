#include <cstdio>
#include <string>
#include "../src/util.h"

using namespace sb;

int fails = 0;
void check(const char* name, int got, int expect) {
    bool ok = (got == expect);
    if (!ok) ++fails;
    std::printf("%-42s got=%d expect=%d  %s\n", name, got, expect, ok ? "PASS" : "FAIL");
}
void checkStr(const char* name, const std::string& got, const std::string& expect) {
    bool ok = (got == expect);
    if (!ok) ++fails;
    std::printf("%-42s got=[%s] expect=[%s]  %s\n", name, got.c_str(), expect.c_str(),
                ok ? "PASS" : "FAIL");
}

int main() {
    // 纯 ASCII
    check("ascii 'abc'", displayWidth("abc"), 3);
    // 中文：每个汉字 2 格
    check("chinese 2 chars", displayWidth("会话"), 4);
    check("chinese 4 chars", displayWidth("会话管理"), 8);
    check("mixed 'a会话b'", displayWidth("a会话b"), 6);
    // 全角符号
    check("fullwidth comma", displayWidth("，"), 2);
    // emoji
    check("emoji", displayWidth("\xF0\x9F\x94\x8D"), 2);  // 🔍
    // 箭头（非宽字符）
    check("arrow up", displayWidth("↑"), 1);

    // 截断：不能切坏中文
    checkStr("truncate 2 cells from 4-cell", truncateToWidth("会话管理", 2), "会");
    checkStr("truncate 3 cells from 4-cell", truncateToWidth("会话管理", 3), "会");
    checkStr("truncate exact", truncateToWidth("会话管理", 4), "会话");
    checkStr("truncate ascii", truncateToWidth("abcdef", 3), "abc");
    checkStr("truncate 0", truncateToWidth("abc", 0), "");

    // 补齐
    checkStr("pad chinese to 6", padToWidth("会话", 6), "会话  ");
    checkStr("pad ascii to 5", padToWidth("ab", 5), "ab   ");
    checkStr("pad exact", padToWidth("会话", 4), "会话");
    checkStr("pad overflow truncates", padToWidth("会话管理", 4), "会话");

    // 宽度必须等于目标（这是 TUI 不错位的硬要求）
    for (int target = 0; target <= 12; ++target) {
        std::string p = padToWidth("会话管理abc", target);
        if (displayWidth(p) != target) {
            std::printf("FAIL: padToWidth to %d produced width %d\n", target, displayWidth(p));
            ++fails;
        }
    }
    std::printf("%-42s %s\n", "padToWidth width invariant 0..12", fails == 0 ? "PASS" : "SEE ABOVE");

    std::printf("\n%s (%d failures)\n", fails == 0 ? "ALL PASS" : "HAS FAILURES", fails);
    return fails == 0 ? 0 : 1;
}
