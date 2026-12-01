// main.cpp - 会话管理器入口：命令行 + HTTP API
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>

#include "adapters.h"
#include "http.h"
#include "json.h"
#include "store.h"
#include "tui.h"
#include "util.h"

namespace {

using namespace sb;

struct Options {
    std::string host = "127.0.0.1";
    int port = 8321;
    bool doSync = false;
    bool force = false;
    bool tui = false;
    std::string sourceFilter;
    bool showHelp = false;

    // 自检（自动化测试用）
    bool doSnapshot = false;
    std::string snapshotKeyword;
    int snapshotWidth = 100;
    int snapshotHeight = 30;
    bool snapshotAnsi = false;
    int snapshotDetail = -1;
    int snapshotScroll = 0;

    std::string indexPath;   // 自定义索引路径（演示/测试用）
};

std::string exeDir() {
    char buf[MAX_PATH];
    DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (n == 0) return ".";
    std::string p(buf, n);
    return dirNameOf(p);
}

std::string dataDir() {
    std::string d = joinPath(exeDir(), "data");
    CreateDirectoryA(d.c_str(), nullptr);
    return d;
}

// 输出前统一清洗非法 UTF-8，避免生成非法 JSON
inline void jsonSafe(std::string& out, std::string_view raw) {
    jsonAppendString(out, utf8Sanitize(raw));
}

// 把索引结果拼成 JSON
std::string hitsToJson(const std::vector<SessionHit>& hits) {
    std::string out = "[";
    for (size_t i = 0; i < hits.size(); ++i) {
        const auto& h = hits[i];
        if (i) out += ",";
        out += "{";
        out += "\"sourceId\":"; jsonSafe(out, h.sourceId);
        out += ",\"sourceName\":"; jsonSafe(out, h.sourceName);
        out += ",\"sessionId\":"; jsonSafe(out, h.sessionId);
        out += ",\"title\":"; jsonSafe(out, h.title);
        out += ",\"projectPath\":"; jsonSafe(out, h.projectPath);
        out += ",\"filePath\":"; jsonSafe(out, h.filePath);
        out += ",\"startMs\":" + std::to_string(h.startMs);
        out += ",\"endMs\":" + std::to_string(h.endMs);
        out += ",\"startTime\":"; jsonSafe(out, formatLocalTime(h.startMs));
        out += ",\"endTime\":"; jsonSafe(out, formatLocalTime(h.endMs));
        out += ",\"messageCount\":" + std::to_string(h.messageCount);
        out += ",\"score\":" + std::to_string(h.score);
        out += ",\"snippet\":"; jsonSafe(out, h.snippet);
        out += ",\"hitRole\":"; jsonSafe(out, h.hitRole);
        out += ",\"hitTime\":"; jsonSafe(out, formatLocalTime(h.hitTsMs));
        out += "}";
    }
    out += "]";
    return out;
}

std::string sessionDetailJson(const StoredSession& s) {
    std::string out = "{";
    out += "\"sourceId\":"; jsonSafe(out, s.sourceId);
    out += ",\"sourceName\":"; jsonSafe(out, s.sourceName);
    out += ",\"sessionId\":"; jsonSafe(out, s.sessionId);
    out += ",\"title\":"; jsonSafe(out, s.title);
    out += ",\"projectPath\":"; jsonSafe(out, s.projectPath);
    out += ",\"projectName\":"; jsonSafe(out, s.projectName);
    out += ",\"filePath\":"; jsonSafe(out, s.filePath);
    out += ",\"startTime\":"; jsonSafe(out, formatLocalTime(s.startMs));
    out += ",\"endTime\":"; jsonSafe(out, formatLocalTime(s.endMs));
    out += ",\"messageCount\":" + std::to_string(s.messages.size());
    out += ",\"messages\":[";
    for (size_t i = 0; i < s.messages.size(); ++i) {
        const auto& m = s.messages[i];
        if (i) out += ",";
        out += "{";
        out += "\"role\":"; jsonSafe(out, m.role == 0 ? "user" : "assistant");
        out += ",\"time\":"; jsonSafe(out, formatLocalTime(m.tsMs));
        out += ",\"model\":"; jsonSafe(out, m.model);
        out += ",\"text\":"; jsonSafe(out, m.text);
        out += "}";
    }
    out += "]}";
    return out;
}

// 找不到 web/index.html 时的兜底页面
const char* kFallbackHtml = R"HTML(<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8"><title>会话管理器</title>
<style>body{font:15px/1.7 "Segoe UI","Microsoft YaHei",sans-serif;background:#f7f9fc;
color:#1f2937;display:grid;place-items:center;height:100vh;margin:0}
.c{background:#fff;border:1px solid #e3e9f0;border-radius:14px;padding:32px 40px;
box-shadow:0 8px 30px rgba(31,41,55,.08);max-width:520px}
h1{margin:0 0 10px;font-size:19px}p{margin:8px 0;color:#5a6b7d;font-size:13.5px}
code{background:#f1f5f9;padding:2px 7px;border-radius:5px;font-size:12.5px}
a{color:#2f8fef}</style></head><body><div class="c">
<h1>会话管理器已启动</h1>
<p>但没找到前端页面文件 <code>web\index.html</code>。</p>
<p>请确认该文件与 <code>sessions.exe</code> 一起放在项目目录下，
或把它复制到 <code>build\web\index.html</code>。</p>
<p>接口仍可直接使用：<a href="/api/stats">/api/stats</a> ·
<a href="/api/search?q=%E7%8B%90%E8%A1%A8">/api/search?q=狐表</a></p>
</div></body></html>)HTML";

// 前端页面：优先读外部文件（便于改界面不用重编译），失败则用兜底页。
// 缓存按「文件 mtime」失效：改了 index.html 刷新浏览器即可生效，无需重启服务。
std::string loadIndexHtml() {
    static std::string cached;
    static std::string cachedPath;
    static int64_t cachedMTime = -1;

    // 依次尝试三个位置：exe 同级的 web 目录、上一级的 web 目录、当前工作目录
    std::vector<std::string> candidates = {
        joinPath(exeDir(), "web\\index.html"),
        joinPath(dirNameOf(exeDir()), "web\\index.html"),
        "web\\index.html",
    };

    for (const auto& c : candidates) {
        int64_t mt = fileMTimeMs(c);
        if (mt == 0) continue;   // 文件不存在

        // 同一个文件且没改过 -> 直接用缓存
        if (c == cachedPath && mt == cachedMTime && !cached.empty()) return cached;

        std::string data;
        if (readFileAll(c, data) && data.size() > 200) {
            cached = std::move(data);
            cachedPath = c;
            cachedMTime = mt;
            return cached;
        }
    }

    // 一个都没找到：用兜底页（不写缓存，下次仍会尝试读文件）
    return kFallbackHtml;
}

#ifdef SB_HEADLESS
// 无窗口版没有命令行，不需要帮助文本
#else
void printHelp() {    std::printf(
        "会话管理器 - 多 Agent 会话统一检索\n\n"
        "用法: sessions.exe [选项]\n\n"
        "  --port <端口>       HTTP 端口，默认 8321\n"
        "  --host <地址>       监听地址，默认 127.0.0.1（局域网用 0.0.0.0）\n"
        "  --tui               终端界面模式（不启动网页服务）\n"
        "  --snapshot [关键词] 把一帧界面渲染成文本输出（自检用）\n"
        "  --snapshot-size W H 自检渲染尺寸，默认 100x30\n"
        "  --snapshot-ansi     快照保留 ANSI 颜色码（生成截图用）\n"
        "  --snapshot-detail N 快照打开第 N 条结果的详情视图\n"
        "  --snapshot-scroll N 详情视图滚动到第 N 行\n"
        "  --index <路径>      使用指定索引文件（演示/测试用）\n"
        "  --sync              启动前先扫描索引\n"
        "  --force             强制全量重建索引\n"
        "  --source <id>       只处理某个来源（claude/codex/qoder/...）\n"
        "  --help              显示帮助\n\n"
        "索引文件: <exe目录>\\data\\sessions.idx\n");
}
#endif

}  // namespace

// 日志输出：控制台版打到 stdout，无窗口版写日志文件
void logf(const char* fmt, ...);

// 快照模式下抑制日志，保证 stdout 只有界面内容
static bool g_quietLog = false;

// Windows 下 argv 是 ANSI(GBK) 编码，程序内部统一用 UTF-8。
// 不转换的话中文关键词会查不到任何结果。
#ifdef SB_HEADLESS
// 无窗口版不解析命令行
#else
static std::string argvToUtf8(const char* a) {
    if (!a || !*a) return std::string();
    // 先按 UTF-8 严格解码，成功说明本来就是 UTF-8
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a, -1, nullptr, 0);
    std::wstring w;
    if (n > 1) {
        w.resize(static_cast<size_t>(n - 1));
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a, -1, w.data(), n);
    } else {
        // 回退 ANSI 代码页
        n = MultiByteToWideChar(CP_ACP, 0, a, -1, nullptr, 0);
        if (n <= 1) return std::string(a);
        w.resize(static_cast<size_t>(n - 1));
        MultiByteToWideChar(CP_ACP, 0, a, -1, w.data(), n);
    }
    int u = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    if (u <= 0) return std::string(a);
    std::string out(static_cast<size_t>(u), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), u, nullptr,
                        nullptr);
    return out;
}
#endif

// 运行主循环。headless=true 时把日志写文件而不写控制台。
static int runServer(Options opt, bool headless) {
    // 快照模式：stdout 只输出界面内容，不混入日志
    if (opt.doSnapshot || !opt.snapshotKeyword.empty()) g_quietLog = true;

    std::string idxPath = opt.indexPath.empty() ? joinPath(dataDir(), "sessions.idx") : opt.indexPath;

    SessionStore store;
    std::string err;
    if (!store.open(idxPath, &err)) {
        logf("[warn] %s\n", err.c_str());
    }

    // 首次运行或指定 --sync 时执行索引
    if (opt.doSync || store.sessionCount() == 0) {
        logf("[info] 开始扫描 Agent 会话文件…\n");
        auto st = store.syncAll(opt.force, opt.sourceFilter);
        logf("[info] 扫描 %d 个文件，更新 %d 个，跳过 %d 个，空会话 %d 个，失败 %d 个\n",
             st.scannedFiles, st.parsedFiles, st.skippedFiles, st.emptyFiles, st.failedFiles);
        logf("[info] 共 %d 个会话 / %d 条消息，耗时 %.2fs\n", st.totalSessions, st.totalMessages,
             st.elapsedMs / 1000.0);
        if (!st.errors.empty()) {
            logf("[warn] 以下文件解析失败（可能正在写入）:\n");
            for (size_t i = 0; i < st.errors.size() && i < 5; ++i) {
                logf("        %s\n", st.errors[i].c_str());
            }
        }
        std::string serr;
        if (!store.save(&serr)) {
            logf("[warn] 索引保存失败: %s\n", serr.c_str());
        }
    } else {
        logf("[info] 已加载索引: %zu 个会话 / %zu 条消息\n", store.sessionCount(),
             store.messageCount());
    }

    // 索引读写互斥（sync 期间阻塞查询，避免数据竞争）
    std::mutex storeMutex;
    std::atomic<bool> syncing{false};

    // TUI 模式：不启动 HTTP，直接在终端里跑界面
    if (opt.tui) {
        return runTui(store);
    }

    // 自检：渲染一帧 TUI 到标准输出（用于自动化测试/生成截图，不接管控制台）
    if (!opt.snapshotKeyword.empty() || opt.doSnapshot) {
        std::string text;
        if (opt.snapshotDetail >= 0) {
            text = tuiRenderDetailSnapshot(store, opt.snapshotKeyword, opt.snapshotDetail,
                                           opt.snapshotWidth, opt.snapshotHeight, opt.snapshotScroll,
                                           opt.snapshotAnsi);
        } else {
            text = tuiRenderSnapshot(store, opt.snapshotKeyword, opt.snapshotWidth,
                                     opt.snapshotHeight, opt.snapshotAnsi);
        }
        std::fwrite(text.data(), 1, text.size(), stdout);
        std::fflush(stdout);
        return 0;
    }

    HttpServer server;
    if (!server.listen(opt.host, opt.port, &err)) {
        logf("[error] %s\n", err.c_str());
        // 端口被占用：多半是已有一个实例在跑，明确提示而不是静默失败
        logf("[hint] 若已有一个实例在运行，直接访问 http://127.0.0.1:%d\n", opt.port);
        logf("[hint] 要停止旧实例，运行 停止服务.bat 或 taskkill /f /im sessions.exe\n");
        return 1;
    }

    logf("\n  会话管理器已启动\n");
    logf("  → http://%s:%d\n", (opt.host == "0.0.0.0" ? "127.0.0.1" : opt.host.c_str()), opt.port);
    logf("  按 Ctrl+C 退出\n\n");

    auto handler = [&](const HttpRequest& req) -> HttpResponse {
        // 静态首页
        if (req.path == "/" || req.path == "/index.html") {
            return HttpResponse::text(loadIndexHtml(), "text/html; charset=utf-8");
        }
        if (req.path == "/favicon.ico") {
            return HttpResponse::text("", "image/x-icon", 204);
        }

        if (req.path == "/api/stats") {
            std::lock_guard<std::mutex> lk(storeMutex);
            std::string out = "{";
            out += "\"sessionCount\":" + std::to_string(store.sessionCount());
            out += ",\"messageCount\":" + std::to_string(store.messageCount());
            out += ",\"indexTime\":";
            jsonSafe(out, formatLocalTime(fileMTimeMs(idxPath)));
            out += ",\"sources\":[";
            auto stats = store.sourceStats();
            for (size_t i = 0; i < stats.size(); ++i) {
                if (i) out += ",";
                out += "{";
                out += "\"sourceId\":"; jsonSafe(out, stats[i].sourceId);
                out += ",\"sourceName\":"; jsonSafe(out, stats[i].sourceName);
                out += ",\"sessions\":" + std::to_string(stats[i].sessions);
                out += ",\"messages\":" + std::to_string(stats[i].messages);
                out += ",\"lastTime\":"; jsonSafe(out, formatLocalTime(stats[i].lastMs));
                out += "}";
            }
            out += "],\"projects\":[";
            auto projs = store.projectStats(25);
            for (size_t i = 0; i < projs.size(); ++i) {
                if (i) out += ",";
                out += "{\"name\":";
                jsonSafe(out, projs[i].first);
                out += ",\"count\":" + std::to_string(projs[i].second) + "}";
            }
            out += "]}";
            return HttpResponse::json(out);
        }

        if (req.path == "/api/search") {
            SearchQuery q;
            // 输入可能是非法 UTF-8（如外部脚本按 GBK 传参），统一清洗后再用
            q.keyword = utf8Sanitize(req.getQuery("q"));
            q.sourceId = req.getQuery("source");
            q.project = utf8Sanitize(req.getQuery("project"));
            q.role = req.getQuery("role");
            q.limit = req.getQueryInt("limit", 30);
            q.offset = req.getQueryInt("offset", 0);
            q.titleOnly = req.getQuery("titleOnly") == "1";

            std::string from = req.getQuery("from");
            std::string to = req.getQuery("to");
            if (!from.empty()) q.fromMs = parseTimestampMs(from + " 00:00:00");
            if (!to.empty()) q.toMs = parseTimestampMs(to + " 23:59:59");

            std::lock_guard<std::mutex> lk(storeMutex);
            SearchResult r;
            if (q.keyword.empty() && q.sourceId.empty() && q.project.empty()) {
                // 空条件 -> 最近会话
                auto hits = store.recent(q.limit + q.offset);
                r.total = static_cast<int>(hits.size());
                int off = std::min<int>(q.offset, static_cast<int>(hits.size()));
                hits.erase(hits.begin(), hits.begin() + off);
                if (q.limit > 0 && static_cast<int>(hits.size()) > q.limit) hits.resize(q.limit);
                r.hits = std::move(hits);
                r.total = static_cast<int>(store.sessionCount());
            } else {
                r = store.search(q);
            }
            std::string out = "{\"total\":" + std::to_string(r.total) + ",\"hits\":";
            out += hitsToJson(r.hits);
            out += "}";
            return HttpResponse::json(out);
        }

        if (req.path == "/api/session") {
            std::string src = req.getQuery("source");
            std::string sid = req.getQuery("id");
            std::string fp = req.getQuery("path");
            std::lock_guard<std::mutex> lk(storeMutex);
            // 优先用文件路径精确定位：同一 sessionId 可能对应多个会话文件
            const StoredSession* s = nullptr;
            if (!fp.empty()) s = store.findByPath(fp);
            if (!s && !sid.empty()) s = store.findSession(src, sid);
            if (!s) return HttpResponse::json("{\"error\":\"会话不存在\"}", 404);
            return HttpResponse::json(sessionDetailJson(*s));
        }

        if (req.path == "/api/sync") {
            if (syncing.exchange(true)) {
                return HttpResponse::json("{\"error\":\"索引正在进行中\"}", 503);
            }
            bool force = req.getQuery("force") == "1";
            std::string srcFilter = req.getQuery("source");
            SessionStore::SyncStats st;
            {
                std::lock_guard<std::mutex> lk(storeMutex);
                st = store.syncAll(force, srcFilter);
                std::string serr;
                store.save(&serr);
            }
            syncing = false;
            std::string out = "{";
            out += "\"scannedFiles\":" + std::to_string(st.scannedFiles);
            out += ",\"parsedFiles\":" + std::to_string(st.parsedFiles);
            out += ",\"skippedFiles\":" + std::to_string(st.skippedFiles);
            out += ",\"failedFiles\":" + std::to_string(st.failedFiles);
            out += ",\"emptyFiles\":" + std::to_string(st.emptyFiles);
            out += ",\"totalSessions\":" + std::to_string(st.totalSessions);
            out += ",\"totalMessages\":" + std::to_string(st.totalMessages);
            out += ",\"elapsedMs\":" + std::to_string(st.elapsedMs);
            out += ",\"errors\":[";
            for (size_t i = 0; i < st.errors.size(); ++i) {
                if (i) out += ",";
                jsonSafe(out, st.errors[i]);
            }
            out += "]}";
            return HttpResponse::json(out);
        }

        if (req.path == "/api/adapters") {
            std::string out = "[";
            auto ads = createAdapters();
            for (size_t i = 0; i < ads.size(); ++i) {
                if (i) out += ",";
                out += "{\"id\":";
                jsonSafe(out, ads[i]->sourceId());
                out += ",\"name\":";
                jsonSafe(out, ads[i]->sourceName());
                out += ",\"root\":";
                jsonSafe(out, ads[i]->rootDir());
                out += "}";
            }
            out += "]";
            return HttpResponse::json(out);
        }

        return HttpResponse::json("{\"error\":\"not found\"}", 404);
    };

    server.run(handler);
    return 0;
}

// ---------------------------------------------------------------------------
// 入口选择
//   sessions.exe    控制台版：便于查看日志与排错
//   sessionsw.exe   无窗口版：双击不弹 cmd 窗口，日志写 data\runtime.log
// 用宏 SB_HEADLESS 区分（CMake 里为第二个目标定义）。
// ---------------------------------------------------------------------------

#ifdef SB_HEADLESS

// 无窗口版：日志写文件，出错时弹对话框（不弹控制台）
#define WIN32_LEAN_AND_MEAN
static FILE* g_logFile = nullptr;

void logf(const char* fmt, ...) {
    if (!g_logFile) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_logFile, fmt, ap);
    va_end(ap);
    fflush(g_logFile);
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    // 日志文件（覆盖写，只保留本次运行）
    std::string logPath = joinPath(dataDir(), "runtime.log");
    fopen_s(&g_logFile, logPath.c_str(), "w");
    if (g_logFile) {
        // 行缓冲：进程被强杀时也不至于丢掉全部日志
        setvbuf(g_logFile, nullptr, _IOLBF, 0);
    }

    Options opt;
    opt.port = 8321;

    int rc = runServer(opt, true);

    if (g_logFile) fclose(g_logFile);

    if (rc != 0) {
        // 启动失败：用对话框告诉用户，而不是静默退出
        std::string msg = "会话管理器启动失败，端口 " + std::to_string(opt.port) +
                          " 可能已被占用。\n\n详细日志见：\n" + logPath +
                          "\n\n若已有一个实例在运行，直接打开 http://127.0.0.1:" +
                          std::to_string(opt.port);
        MessageBoxA(nullptr, msg.c_str(), "会话管理器", MB_OK | MB_ICONWARNING);
    }
    return rc;
}

#else

// 控制台版：日志直接打到控制台
void logf(const char* fmt, ...) {
    if (g_quietLog) return;
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);

    Options opt;
    for (int i = 1; i < argc; ++i) {
        // argv 是 ANSI(GBK) 编码，转成 UTF-8 再比较/使用，否则中文参数会查不到结果
        std::string a = argvToUtf8(argv[i]);
        if (a == "--help" || a == "-h") {
            opt.showHelp = true;
        } else if (a == "--port" && i + 1 < argc) {
            opt.port = std::atoi(argv[++i]);
        } else if (a == "--host" && i + 1 < argc) {
            opt.host = argvToUtf8(argv[++i]);
        } else if (a == "--sync") {
            opt.doSync = true;
        } else if (a == "--force") {
            opt.force = true;
            opt.doSync = true;
        } else if (a == "--source" && i + 1 < argc) {
            opt.sourceFilter = argvToUtf8(argv[++i]);
        } else if (a == "--tui") {
            opt.tui = true;
        } else if (a == "--snapshot") {
            opt.doSnapshot = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') opt.snapshotKeyword = argvToUtf8(argv[++i]);
        } else if (a == "--snapshot-size" && i + 2 < argc) {
            opt.snapshotWidth = std::atoi(argv[++i]);
            opt.snapshotHeight = std::atoi(argv[++i]);
        } else if (a == "--snapshot-ansi") {
            opt.snapshotAnsi = true;
        } else if (a == "--snapshot-detail" && i + 1 < argc) {
            opt.snapshotDetail = std::atoi(argv[++i]);
        } else if (a == "--snapshot-scroll" && i + 1 < argc) {
            opt.snapshotScroll = std::atoi(argv[++i]);
        } else if (a == "--index" && i + 1 < argc) {
            opt.indexPath = argvToUtf8(argv[++i]);
        }
    }
    if (opt.showHelp) {
        printHelp();
        return 0;
    }
    return runServer(opt, false);
}

#endif
