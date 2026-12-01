#include <cstdio>
#include <string>
#include "../src/store.h"
#include "../src/tui.h"
#include "../src/util.h"

using namespace sb;

int fails = 0;
void expectContains(const std::string& hay, const char* needle, const char* label) {
    bool ok = hay.find(needle) != std::string::npos;
    if (!ok) ++fails;
    std::printf("[%s] %s : %s\n", ok ? "PASS" : "FAIL", label, needle);
}
void expectNotContains(const std::string& hay, const char* needle, const char* label) {
    bool ok = hay.find(needle) == std::string::npos;
    if (!ok) ++fails;
    std::printf("[%s] %s : 不应包含 %s\n", ok ? "PASS" : "FAIL", label, needle);
}
void expectTrue(bool cond, const char* label) {
    if (!cond) ++fails;
    std::printf("[%s] %s\n", cond ? "PASS" : "FAIL", label);
}

// 检查每一行的显示宽度都不超过终端宽度
void checkNoOverflow(const std::string& snap, int width, const char* label) {
    int lineNo = 0;
    size_t start = 0;
    bool ok = true;
    while (start < snap.size()) {
        size_t nl = snap.find('\n', start);
        std::string line = snap.substr(start, (nl == std::string::npos ? snap.size() : nl) - start);
        ++lineNo;
        if (displayWidth(line) > width) {
            std::printf("  溢出: 第%d行 宽度=%d > %d  [%s]\n", lineNo, displayWidth(line), width,
                        line.c_str());
            ok = false;
        }
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    if (!ok) ++fails;
    std::printf("[%s] %s : 所有行不超出 %d 列\n", ok ? "PASS" : "FAIL", label, width);
}

int main(int argc, char** argv) {
    SessionStore store;
    std::string err;
    const char* idx = (argc > 1) ? argv[1] : "build/data/sessions.idx";
    if (!store.open(idx, &err)) {
        std::printf("open failed: %s\n", err.c_str());
        return 1;
    }
    std::printf("loaded: %zu sessions / %zu messages\n\n", store.sessionCount(),
                store.messageCount());

    // ---- 1. 列表视图 ----
    std::printf("========== LIST: keyword=狐表, 110x14 ==========\n");
    std::string list = tuiRenderSnapshot(store, "狐表", 110, 14);
    std::printf("%s\n", list.c_str());
    expectContains(list, "AgentSession", "品牌名存在");
    expectContains(list, "搜索", "搜索框存在");
    expectContains(list, "狐表", "关键词回显");
    expectContains(list, "就绪", "状态栏存在");
    expectNotContains(list, "\x1b", "无 ANSI 转义残留");
    expectNotContains(list, "\xe2\x80\x8b", "无零宽字符");
    checkNoOverflow(list, 110, "列表视图");

    // ---- 2. 空关键词（最近会话）----
    std::printf("========== LIST: recent, 110x10 ==========\n");
    std::string recent = tuiRenderSnapshot(store, "", 110, 10);
    std::printf("%s\n", recent.c_str());
    expectContains(recent, "个会话", "显示会话总数");
    checkNoOverflow(recent, 110, "最近会话视图");

    // ---- 3. 窄终端 ----
    std::printf("========== LIST: narrow 50x10 ==========\n");
    std::string narrow = tuiRenderSnapshot(store, "狐表", 50, 10);
    std::printf("%s\n", narrow.c_str());
    checkNoOverflow(narrow, 50, "窄终端视图");

    // ---- 4. 无结果 ----
    std::printf("========== LIST: no match ==========\n");
    std::string none = tuiRenderSnapshot(store, "zzz_nonexistent_zzz", 110, 8);
    std::printf("%s\n", none.c_str());
    expectContains(none, "没有匹配", "无结果提示");
    checkNoOverflow(none, 110, "无结果视图");

    // ---- 5. 详情视图 ----
    std::printf("========== DETAIL: 狐表 第0条, 110x20 ==========\n");
    std::string detail = tuiRenderDetailSnapshot(store, "狐表", 0, 110, 20, 0);
    std::printf("%s\n", detail.c_str());
    expectContains(detail, "详情", "详情状态栏");
    expectNotContains(detail, "\x1b", "详情无 ANSI 残留");
    checkNoOverflow(detail, 110, "详情视图");

    // ---- 6. 详情滚动 ----
    std::printf("========== DETAIL: 滚动到 200 ==========\n");
    std::string scrolled = tuiRenderDetailSnapshot(store, "狐表", 0, 110, 20, 200);
    std::printf("%s\n", scrolled.c_str());
    expectTrue(scrolled != detail, "滚动后内容变化");
    checkNoOverflow(scrolled, 110, "详情滚动视图");

    // ---- 7. 极小尺寸 ----
    std::printf("========== LIST: minimal 40x12 ==========\n");
    std::string tiny = tuiRenderSnapshot(store, "狐表", 40, 12);
    std::printf("%s\n", tiny.c_str());
    checkNoOverflow(tiny, 40, "极小尺寸视图");

    std::printf("\n%s (%d failures)\n", fails == 0 ? "ALL PASS" : "HAS FAILURES", fails);
    return fails == 0 ? 0 : 1;
}
