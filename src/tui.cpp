#include "tui.h"

#include <windows.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "util.h"

namespace sb {
namespace {

// ---------------------------------------------------------------------------
// 屏幕抽象：真实控制台 / 内存缓冲 都实现它。
// 这样同一套渲染代码既能跑真 TUI，也能被自动化测试截帧。
// ---------------------------------------------------------------------------
class Screen {
public:
    virtual ~Screen() = default;
    virtual void moveTo(int row, int col) = 0;
    virtual void put(const std::string& utf8) = 0;   // 写文本（含 ANSI 序列）
    virtual void setFg(int color) = 0;
    virtual void setBg(int color) = 0;
    virtual void setBold(bool on) = 0;
    virtual void reset() = 0;
    virtual void showCursor(bool show) = 0;
    virtual void clear() = 0;
    virtual int width() const = 0;
    virtual int height() const = 0;
};

// 颜色（256 色）
namespace Color {
constexpr int kBg = 235;
constexpr int kBar = 237;
constexpr int kBarActive = 33;
constexpr int kFg = 252;
constexpr int kFgDim = 244;
constexpr int kFgFaint = 240;
constexpr int kAccent = 39;
constexpr int kSun = 220;
constexpr int kMint = 42;
constexpr int kSelBg = 238;
constexpr int kSelFg = 255;
}  // namespace Color

// 判断是否 ANSI 转义序列的起始
inline bool isAnsiStart(const std::string& s, size_t i) {
    return i + 1 < s.size() && s[i] == '\x1b' && s[i + 1] == '[';
}

// 取一个 ANSI 序列的结束位置（返回序列后一位）
inline size_t skipAnsi(const std::string& s, size_t i) {
    size_t j = i + 2;
    while (j < s.size() && !(s[j] >= 0x40 && s[j] <= 0x7E)) ++j;
    return (j < s.size()) ? j + 1 : s.size();
}

// 剥离所有 ANSI 序列，得到纯文本
std::string stripAnsi(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (isAnsiStart(s, i)) {
            i = skipAnsi(s, i);
            continue;
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

// 按显示宽度截断，但保留 ANSI 序列完整（不会切出半个转义）
std::string truncateAnsiToWidth(const std::string& s, int maxCells) {
    if (maxCells <= 0) return std::string();
    std::string out;
    int w = 0;
    bool truncated = false;
    for (size_t i = 0; i < s.size();) {
        if (isAnsiStart(s, i)) {
            size_t e = skipAnsi(s, i);
            out.append(s, i, e - i);
            i = e;
            continue;
        }
        // 取一个 UTF-8 字符
        size_t len = 1;
        unsigned char c = static_cast<unsigned char>(s[i]);
        if ((c >> 5) == 0x6) len = 2;
        else if ((c >> 4) == 0xE) len = 3;
        else if ((c >> 3) == 0x1E) len = 4;
        if (i + len > s.size()) break;

        std::string ch = s.substr(i, len);
        int cw = displayWidth(ch);
        if (w + cw > maxCells) {
            truncated = true;
            break;
        }
        w += cw;
        out += ch;
        i += len;
    }
    // 只有真的截断了才补 reset，避免误清掉调用方设置的整行颜色
    if (truncated) out += "\x1b[0m";
    return out;
}

// 按显示宽度补齐（ANSI 安全）
std::string padAnsiToWidth(const std::string& s, int targetCells) {
    std::string out = truncateAnsiToWidth(s, targetCells);
    int w = displayWidth(stripAnsi(out));
    if (w < targetCells) out.append(static_cast<size_t>(targetCells - w), ' ');
    return out;
}


// ---------------------------------------------------------------------------
// 真实控制台
// ---------------------------------------------------------------------------
class ConsoleScreen : public Screen {
public:
    bool init() {
        hOut_ = GetStdHandle(STD_OUTPUT_HANDLE);
        hIn_ = GetStdHandle(STD_INPUT_HANDLE);
        if (hOut_ == INVALID_HANDLE_VALUE || hIn_ == INVALID_HANDLE_VALUE) return false;

        DWORD mode = 0;
        GetConsoleMode(hOut_, &mode);
        SetConsoleMode(hOut_, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);

        GetConsoleMode(hIn_, &origInMode_);
        DWORD inMode = origInMode_;
        inMode &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
        inMode |= ENABLE_WINDOW_INPUT;
        SetConsoleMode(hIn_, inMode);

        SetConsoleOutputCP(CP_UTF8);
        GetConsoleTitleW(origTitle_, 512);
        SetConsoleTitleW(L"AgentSession - 终端检索");
        return true;
    }

    void restore() {
        if (hIn_ && hIn_ != INVALID_HANDLE_VALUE) SetConsoleMode(hIn_, origInMode_);
        SetConsoleTitleW(origTitle_);
        putW(L"\x1b[0m\x1b[2J\x1b[H");
        showCursor(true);
    }

    void moveTo(int row, int col) override {
        wchar_t buf[32];
        swprintf(buf, 32, L"\x1b[%d;%dH", row, col);
        putW(buf);
    }
    void put(const std::string& utf8) override { putW(utf8ToWide(utf8)); }
    void setFg(int c) override {
        wchar_t b[24];
        swprintf(b, 24, L"\x1b[38;5;%dm", c);
        putW(b);
    }
    void setBg(int c) override {
        wchar_t b[24];
        swprintf(b, 24, L"\x1b[48;5;%dm", c);
        putW(b);
    }
    void setBold(bool on) override { putW(on ? L"\x1b[1m" : L"\x1b[22m"); }
    void reset() override { putW(L"\x1b[0m"); }
    void showCursor(bool show) override { putW(show ? L"\x1b[?25h" : L"\x1b[?25l"); }
    void clear() override { putW(L"\x1b[2J\x1b[H"); }

    int width() const override {
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        if (GetConsoleScreenBufferInfo(hOut_, &csbi)) {
            int w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
            return w < 40 ? 40 : w;
        }
        return 100;
    }
    int height() const override {
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        if (GetConsoleScreenBufferInfo(hOut_, &csbi)) {
            int h = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
            return h < 12 ? 12 : h;
        }
        return 30;
    }

    enum class Key {
        None, Enter, Esc, Backspace, Tab, Up, Down, Left, Right,
        PageUp, PageDown, Home, End, Char, CtrlC, CtrlR, Unknown
    };
    struct KeyEvent {
        Key key = Key::None;
        wchar_t ch = 0;
    };

    KeyEvent readKey() {
        while (true) {
            INPUT_RECORD rec;
            DWORD n = 0;
            if (!ReadConsoleInputW(hIn_, &rec, 1, &n)) return {Key::Unknown, 0};
            if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) return {Key::Unknown, 0};
            if (rec.EventType != KEY_EVENT) continue;

            KEY_EVENT_RECORD& k = rec.Event.KeyEvent;
            if (!k.bKeyDown) continue;

            if (k.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) {
                switch (k.wVirtualKeyCode) {
                    case 'C': return {Key::CtrlC, 0};
                    case 'R': return {Key::CtrlR, 0};
                    default: break;
                }
            }

            switch (k.wVirtualKeyCode) {
                case VK_RETURN: return {Key::Enter, 0};
                case VK_ESCAPE: return {Key::Esc, 0};
                case VK_BACK: return {Key::Backspace, 0};
                case VK_TAB: return {Key::Tab, 0};
                case VK_UP: return {Key::Up, 0};
                case VK_DOWN: return {Key::Down, 0};
                case VK_LEFT: return {Key::Left, 0};
                case VK_RIGHT: return {Key::Right, 0};
                case VK_PRIOR: return {Key::PageUp, 0};
                case VK_NEXT: return {Key::PageDown, 0};
                case VK_HOME: return {Key::Home, 0};
                case VK_END: return {Key::End, 0};
                default: break;
            }
            if (k.uChar.UnicodeChar != 0) return {Key::Char, k.uChar.UnicodeChar};
        }
    }

private:
    void putW(const std::wstring& w) {
        DWORD n = 0;
        WriteConsoleW(hOut_, w.c_str(), static_cast<DWORD>(w.size()), &n, nullptr);
    }
    void putW(const wchar_t* w) { putW(std::wstring(w)); }

    HANDLE hOut_ = INVALID_HANDLE_VALUE;
    HANDLE hIn_ = INVALID_HANDLE_VALUE;
    DWORD origInMode_ = 0;
    wchar_t origTitle_[512] = {0};
};

// ---------------------------------------------------------------------------
// 内存屏幕：按行缓冲纯文本，用于自检 / 自动化测试
// ---------------------------------------------------------------------------
class BufferScreen : public Screen {
public:
    BufferScreen(int w, int h, bool keepAnsi = false) : w_(w), h_(h), keepAnsi_(keepAnsi) {
        lines_.assign(static_cast<size_t>(h), std::string());
        curRow_ = 1;
        curCol_ = 1;
    }

    void moveTo(int row, int col) override {
        curRow_ = std::max(1, row);
        curCol_ = std::max(1, col);
    }
    void put(const std::string& utf8) override {
        if (curRow_ < 1 || curRow_ > h_) return;
        std::string& line = lines_[static_cast<size_t>(curRow_ - 1)];
        // 按显示列定位：用空格补齐到目标列（颜色码不占显示宽度）
        int curW = displayWidth(stripAnsi(line));
        if (curW < curCol_ - 1) line.append(static_cast<size_t>(curCol_ - 1 - curW), ' ');
        // 默认剥离颜色控制码；keepAnsi 模式下保留，供截图还原真实着色
        line += keepAnsi_ ? utf8 : stripAnsi(utf8);
    }
    void setFg(int) override {}
    void setBg(int) override {}
    void setBold(bool) override {}
    void reset() override {}
    void showCursor(bool) override {}
    void clear() override { lines_.assign(static_cast<size_t>(h_), std::string()); }

    int width() const override { return w_; }
    int height() const override { return h_; }

    std::string dump() const {
        std::string out;
        for (const auto& l : lines_) {
            out += l;
            if (!keepAnsi_) {
                // 去掉行尾多余空格
                while (!out.empty() && out.back() == ' ') out.pop_back();
            }
            out.push_back('\n');
        }
        return out;
    }

private:
    int w_;
    int h_;
    bool keepAnsi_ = false;
    std::vector<std::string> lines_;
    int curRow_ = 1;
    int curCol_ = 1;
};

// ---------------------------------------------------------------------------
// 绘制辅助
// ---------------------------------------------------------------------------

void fillLine(Screen& s, int row, int width, const std::string& text, int fg, int bg,
              bool bold = false) {
    s.moveTo(row, 1);
    // 先铺满整行背景（含空白区域），再写文字，避免右侧留白无色
    s.setFg(fg);
    s.setBg(bg);
    s.setBold(bold);
    s.put(padAnsiToWidth(text, width));
    s.reset();
}

// 按显示宽度折行。优先在空格/标点处断行，避免把英文单词切成两半。
std::vector<std::string> wrapText(const std::string& text, int maxWidth) {
    std::vector<std::string> out;
    if (maxWidth <= 0) return out;

    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        std::string para =
            (nl == std::string::npos) ? text.substr(start) : text.substr(start, nl - start);
        while (!para.empty() && (para.back() == '\r' || para.back() == '\t')) para.pop_back();

        if (para.empty()) {
            out.push_back(std::string());
        }

        size_t i = 0;
        while (i < para.size()) {
            std::string_view rest = std::string_view(para).substr(i);
            if (displayWidth(rest) <= maxWidth) {
                out.push_back(std::string(rest));
                break;
            }
            // 先按宽度切一刀
            std::string piece = truncateToWidth(rest, maxWidth);
            if (piece.empty()) {
                out.push_back(utf8Truncate(rest, 1));
                i += 1;
                continue;
            }
            // 尝试回退到最近的断行点（空格、常见标点、路径分隔符）
            size_t cut = piece.size();
            {
                size_t lastBreak = std::string::npos;
                for (size_t k = piece.size(); k > 0; --k) {
                    char c = piece[k - 1];
                    if (c == ' ' || c == '\t' || c == ',' || c == ';' || c == ')' ||
                        c == ']' || c == '}' || c == '/' || c == '\\' || c == '-' || c == '|') {
                        lastBreak = k;
                        break;
                    }
                }
                // 只在断点靠后（不至于浪费太多空间）时才采用
                if (lastBreak != std::string::npos && lastBreak > piece.size() / 2) {
                    cut = lastBreak;
                }
            }
            std::string line = piece.substr(0, cut);
            // 去掉行尾空白
            while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
            if (line.empty()) line = piece;
            out.push_back(line);
            i += cut;
            // 跳过行首空格
            while (i < para.size() && (para[i] == ' ' || para[i] == '\t')) ++i;
        }

        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return out;
}

// 高亮关键词：只加"加粗 + 换色"，结束后恢复到调用方指定的前景色。
// restoreFg 传 -1 表示恢复到默认色。
std::string highlight(const std::string& text, const std::string& keyword, int restoreFg = -1) {
    if (keyword.empty()) return text;
    std::vector<std::string> words;
    {
        std::string cur;
        for (char c : keyword) {
            if (c == ' ' || c == '\t') {
                if (!cur.empty()) {
                    words.push_back(cur);
                    cur.clear();
                }
            } else {
                cur.push_back(c);
            }
        }
        if (!cur.empty()) words.push_back(cur);
    }
    if (words.empty()) return text;
    std::sort(words.begin(), words.end(),
              [](const std::string& a, const std::string& b) { return a.size() > b.size(); });

    std::string restore;
    if (restoreFg >= 0) {
        restore = "\x1b[24m\x1b[22m\x1b[38;5;" + std::to_string(restoreFg) + "m";
    } else {
        restore = "\x1b[24m\x1b[22m\x1b[39m";
    }

    std::string out;
    size_t i = 0;
    while (i < text.size()) {
        bool matched = false;
        for (const auto& w : words) {
            if (w.empty() || i + w.size() > text.size()) continue;
            if (text.compare(i, w.size(), w) == 0) {
                // 加粗 + 橙色 + 下划线，三重强调，深色背景上也足够醒目
                out += "\x1b[38;5;" + std::to_string(Color::kSun) + "m\x1b[1m\x1b[4m";
                out += w;
                out += restore;
                i += w.size();
                matched = true;
                break;
            }
        }
        if (!matched) {
            out.push_back(text[i]);
            ++i;
        }
    }
    return out;
}

std::string shortTime(int64_t ms) {
    std::string t = formatLocalTime(ms);
    if (t.size() >= 16) return t.substr(5, 11);
    return t;
}

// ---------------------------------------------------------------------------
// 应用状态
// ---------------------------------------------------------------------------
struct App {
    SessionStore& store;
    std::string keyword;
    std::string sourceId;
    std::string role;
    SearchResult result;
    int sel = 0;
    int listScroll = 0;
    const StoredSession* detail = nullptr;
    int detailScroll = 0;
    bool inDetail = false;
    bool focusSearch = true;
    std::string status;

    explicit App(SessionStore& s) : store(s) {}

    void doSearch() {
        SearchQuery q;
        q.keyword = keyword;
        q.sourceId = sourceId;
        q.role = role;
        q.limit = 500;
        q.offset = 0;
        result = store.search(q);
        sel = 0;
        listScroll = 0;
        detail = nullptr;
        inDetail = false;
        detailScroll = 0;
    }

    void openDetail() {
        if (result.hits.empty()) return;
        if (sel < 0 || sel >= static_cast<int>(result.hits.size())) return;
        const auto& h = result.hits[sel];
        detail = store.findByPath(h.filePath);
        if (!detail) detail = store.findSession(h.sourceId, h.sessionId);
        detailScroll = 0;
        if (detail) inDetail = true;
    }
};

// ---------------------------------------------------------------------------
// 界面绘制（Screen 无关，真控制台和缓冲共用）
// ---------------------------------------------------------------------------
void drawHeader(App& app, Screen& s) {
    int W = s.width();

    // 第 1 行：品牌 + 结果数
    {
        std::string left = " \xe2\x97\x88 AgentSession";
        std::string right = " " + std::to_string(app.result.total) + " 个会话 ";
        s.moveTo(1, 1);
        s.setFg(Color::kAccent);
        s.setBg(Color::kBar);
        s.setBold(true);
        s.put(left);
        s.reset();
        s.setBg(Color::kBar);
        s.setFg(Color::kFgDim);
        int rest = W - displayWidth(left);
        if (rest > 0) s.put(padToWidth(right, rest));
        s.reset();
    }

    // 第 2 行：搜索框
    {
        bool active = app.focusSearch;
        std::string label = " 搜索 ";
        s.moveTo(2, 1);
        s.setFg(active ? 231 : Color::kFgDim);
        s.setBg(active ? Color::kBarActive : Color::kBar);
        s.put(label);

        int inputW = W - displayWidth(label) - 1;
        if (app.keyword.empty()) {
            s.setFg(active ? 195 : Color::kFgFaint);
            s.put(padToWidth("输入关键词，空格分隔多个词…", inputW));
        } else {
            std::string kw = app.keyword;
            while (displayWidth(kw) > inputW - 1 && !kw.empty()) {
                kw.erase(0, 1);
                while (!kw.empty() && (static_cast<unsigned char>(kw[0]) & 0xC0) == 0x80) kw.erase(0, 1);
            }
            s.setFg(active ? 231 : Color::kFg);
            s.put(padToWidth(" " + kw, inputW));
        }
        s.reset();
    }

    // 第 3 行：快捷键提示
    {
        std::string hint = " 来源:";
        hint += app.sourceId.empty() ? "全部" : app.sourceId;
        hint += "  角色:";
        hint += app.role.empty() ? "全部" : (app.role == "user" ? "我的提问" : "AI 回答");
        hint += "  [Tab]切换 [↑↓]移动 [Enter]打开 [Ctrl+R]重建 [q]退出";
        fillLine(s, 3, W, hint, Color::kFgFaint, Color::kBar);
    }

    fillLine(s, 4, W, std::string(static_cast<size_t>(W), '-'), Color::kFgFaint, Color::kBar);
}

void drawList(App& app, Screen& s) {
    int W = s.width();
    int H = s.height();
    int top = 5;
    int bottom = H - 1;
    int listH = bottom - top + 1;

    if (app.result.hits.empty()) {
        fillLine(s, top, W, "  没有匹配的会话。换个关键词，或按 Ctrl+R 重建索引。", Color::kFgDim,
                 Color::kBg);
        for (int r = top + 1; r <= bottom; ++r) fillLine(s, r, W, "", Color::kFg, Color::kBg);
        return;
    }

    if (app.sel < app.listScroll) app.listScroll = app.sel;
    if (app.sel >= app.listScroll + listH) app.listScroll = app.sel - listH + 1;

    int total = static_cast<int>(app.result.hits.size());
    for (int i = 0; i < listH; ++i) {
        int idx = app.listScroll + i;
        int row = top + i;
        if (idx >= total) {
            fillLine(s, row, W, "", Color::kFg, Color::kBg);
            continue;
        }
        const auto& h = app.result.hits[idx];
        bool selected = (idx == app.sel) && !app.focusSearch;

        // 列宽：来源 15 格（含方括号）+ 角色 3 格（中文占 2 格 + 1 空格）+ 标题 + 时间 12 格
        constexpr int kSrcW = 15;
        constexpr int kRoleW = 3;
        constexpr int kTimeW = 12;
        int titleW = W - kSrcW - kRoleW - kTimeW;
        if (titleW < 8) titleW = 8;

        // 来源列：超出就截断并补省略号，保证不挤占后续列
        std::string srcText = "[" + h.sourceName + "]";
        if (displayWidth(srcText) > kSrcW - 1) {
            srcText = truncateToWidth(srcText, kSrcW - 2) + "\xe2\x80\xa6";  // …
        }
        std::string srcCell = padToWidth(" " + srcText, kSrcW);

        std::string roleTag = (h.hitRole == "user") ? "问" : (h.hitRole == "assistant" ? "答" : "题");
        std::string roleCell = padToWidth(" " + roleTag, kRoleW);

        std::string time = shortTime(h.hitTsMs > 0 ? h.hitTsMs : h.endMs);
        std::string timeCell = padToWidth(" " + time, kTimeW);

        int srcFg = selected ? Color::kSelFg : Color::kAccent;
        int roleFg = h.hitRole == "user" ? Color::kAccent : Color::kMint;
        int titleFg = selected ? Color::kSelFg : Color::kFg;
        int timeFg = selected ? Color::kFgDim : Color::kFgFaint;

        std::string titleCell =
            padAnsiToWidth(" " + highlight(h.title, app.keyword, titleFg), titleW);

        s.moveTo(row, 1);
        s.setBg(selected ? Color::kSelBg : Color::kBg);

        // 每列自带颜色码，避免前一段的 reset 影响后一段
        s.put("\x1b[38;5;" + std::to_string(srcFg) + "m" + srcCell);
        s.put("\x1b[38;5;" + std::to_string(roleFg) + "m" + roleCell);
        s.put("\x1b[38;5;" + std::to_string(titleFg) + "m" + titleCell);
        s.put("\x1b[38;5;" + std::to_string(timeFg) + "m" + timeCell);

        s.reset();
    }
}

void drawDetail(App& app, Screen& s) {
    int W = s.width();
    int H = s.height();
    const StoredSession* d = app.detail;
    if (!d) return;

    int top = 5;
    int bottom = H - 1;
    int viewH = bottom - top + 1;

    struct Line {
        std::string text;
        int kind;
    };
    std::vector<Line> lines;
    lines.push_back({"  " + d->title, 1});
    lines.push_back({"  " + d->sourceName + "   " + formatLocalTime(d->startMs) + " ~ " +
                         formatLocalTime(d->endMs) + "   " + std::to_string(d->messages.size()) +
                         " 条消息",
                     2});
    if (!d->projectPath.empty()) lines.push_back({"  " + d->projectPath, 2});
    lines.push_back({"", 0});

    int innerW = W - 4;
    for (const auto& m : d->messages) {
        bool isUser = (m.role == 0);
        std::string head = "  " + std::string(isUser ? "我" : "AI") + "  " + formatLocalTime(m.tsMs);
        if (!m.model.empty()) head += "  " + m.model;
        lines.push_back({head, isUser ? 3 : 4});
        for (const auto& w : wrapText(m.text, innerW)) {
            lines.push_back({"    " + w, isUser ? 5 : 6});
        }
        lines.push_back({"", 0});
    }

    int total = static_cast<int>(lines.size());
    int maxScroll = std::max(0, total - viewH);
    if (app.detailScroll > maxScroll) app.detailScroll = maxScroll;
    if (app.detailScroll < 0) app.detailScroll = 0;

    for (int i = 0; i < viewH; ++i) {
        int idx = app.detailScroll + i;
        int row = top + i;
        if (idx >= total) {
            fillLine(s, row, W, "", Color::kFg, Color::kBg);
            continue;
        }
        const auto& ln = lines[idx];
        int fg = Color::kFg;
        bool bold = false;
        switch (ln.kind) {
            case 1: fg = Color::kAccent; bold = true; break;
            case 2: fg = Color::kFgDim; break;
            case 3: fg = Color::kAccent; bold = true; break;
            case 4: fg = Color::kMint; bold = true; break;
            default: break;
        }
        std::string text = (ln.kind >= 5) ? highlight(ln.text, app.keyword, fg) : ln.text;
        fillLine(s, row, W, text, fg, Color::kBg, bold);
    }
}

void drawStatus(App& app, Screen& s) {
    int W = s.width();
    int H = s.height();
    std::string t;
    if (!app.status.empty()) {
        t = " " + app.status;
    } else if (app.inDetail && app.detail) {
        t = " 详情: " + truncateToWidth(app.detail->title, 50) + "   [Esc]返回 [↑↓]滚动";
    } else {
        t = " 就绪 · " + std::to_string(app.result.total) + " 条结果";
    }
    fillLine(s, H, W, t, Color::kFgDim, Color::kBar);
}

void renderAll(App& app, Screen& s) {
    s.clear();
    drawHeader(app, s);
    if (app.inDetail) {
        drawDetail(app, s);
    } else {
        drawList(app, s);
    }
    drawStatus(app, s);
    s.showCursor(app.focusSearch);
}

}  // namespace

// ---------------------------------------------------------------------------
// 自检：渲染一帧到文本
// ---------------------------------------------------------------------------
std::string tuiRenderSnapshot(SessionStore& store, const std::string& keyword, int width,
                              int height, bool keepAnsi) {
    if (width < 40) width = 40;
    if (height < 12) height = 12;

    App app(store);
    app.keyword = keyword;
    app.doSearch();

    BufferScreen buf(width, height, keepAnsi);
    renderAll(app, buf);
    return buf.dump();
}

std::string tuiRenderDetailSnapshot(SessionStore& store, const std::string& keyword, int openIndex,
                                    int width, int height, int scroll, bool keepAnsi) {
    if (width < 40) width = 40;
    if (height < 12) height = 12;

    App app(store);
    app.keyword = keyword;
    app.doSearch();
    if (openIndex >= 0 && openIndex < static_cast<int>(app.result.hits.size())) {
        app.sel = openIndex;
        app.openDetail();
    }
    app.detailScroll = scroll;

    BufferScreen buf(width, height, keepAnsi);
    renderAll(app, buf);
    return buf.dump();
}

// ---------------------------------------------------------------------------
// 主循环
// ---------------------------------------------------------------------------
int runTui(SessionStore& store) {
    ConsoleScreen con;
    if (!con.init()) {
        return 1;
    }

    App app(store);
    app.doSearch();
    renderAll(app, con);

    while (true) {
        auto ev = con.readKey();

        if (ev.key == ConsoleScreen::Key::CtrlC) break;

        if (ev.key == ConsoleScreen::Key::CtrlR) {
            fillLine(con, con.height(), con.width(), " 正在重建索引，请稍候…", Color::kSun,
                     Color::kBar);
            auto st = store.syncAll(false, "");
            std::string serr;
            store.save(&serr);
            app.status = "索引已更新: " + std::to_string(st.totalSessions) + " 会话 / " +
                         std::to_string(st.totalMessages) + " 消息";
            app.doSearch();
            renderAll(app, con);
            continue;
        }

        // 详情面板
        if (app.inDetail) {
            int viewH = con.height() - 6;
            switch (ev.key) {
                case ConsoleScreen::Key::Esc:
                case ConsoleScreen::Key::Tab:
                    app.inDetail = false;
                    app.detail = nullptr;
                    break;
                case ConsoleScreen::Key::Up:
                    app.detailScroll -= 1;
                    break;
                case ConsoleScreen::Key::Down:
                    app.detailScroll += 1;
                    break;
                case ConsoleScreen::Key::PageUp:
                    app.detailScroll -= viewH;
                    break;
                case ConsoleScreen::Key::PageDown:
                    app.detailScroll += viewH;
                    break;
                case ConsoleScreen::Key::Home:
                    app.detailScroll = 0;
                    break;
                case ConsoleScreen::Key::End:
                    app.detailScroll = 1 << 28;
                    break;
                case ConsoleScreen::Key::Char:
                    if (ev.ch == L'q' || ev.ch == L'Q') return 0;
                    break;
                default:
                    break;
            }
            renderAll(app, con);
            continue;
        }

        bool needRender = true;
        switch (ev.key) {
            case ConsoleScreen::Key::Tab:
                app.focusSearch = !app.focusSearch;
                break;

            case ConsoleScreen::Key::Esc:
                if (!app.focusSearch) {
                    app.focusSearch = true;
                } else if (!app.keyword.empty()) {
                    app.keyword.clear();
                    app.doSearch();
                } else {
                    return 0;
                }
                break;

            case ConsoleScreen::Key::Char: {
                if (app.focusSearch) {
                    app.keyword += wideToUtf8(std::wstring(1, ev.ch));
                    app.doSearch();
                } else {
                    if (ev.ch == L'q' || ev.ch == L'Q') return 0;
                    if (ev.ch == L'j') {
                        if (app.sel + 1 < static_cast<int>(app.result.hits.size())) ++app.sel;
                    } else if (ev.ch == L'k') {
                        if (app.sel > 0) --app.sel;
                    } else if (ev.ch == L'/') {
                        app.focusSearch = true;
                    } else if (ev.ch == L'u') {
                        app.role = (app.role == "user") ? "" : "user";
                        app.doSearch();
                    } else if (ev.ch == L'a') {
                        app.role = (app.role == "assistant") ? "" : "assistant";
                        app.doSearch();
                    }
                }
                break;
            }

            case ConsoleScreen::Key::Backspace:
                if (app.focusSearch && !app.keyword.empty()) {
                    size_t i = app.keyword.size();
                    while (i > 0 && (static_cast<unsigned char>(app.keyword[i - 1]) & 0xC0) == 0x80) --i;
                    if (i > 0) --i;
                    app.keyword.erase(i);
                    app.doSearch();
                }
                break;

            case ConsoleScreen::Key::Enter:
                app.openDetail();
                break;

            case ConsoleScreen::Key::Up:
                if (app.sel > 0) --app.sel;
                break;
            case ConsoleScreen::Key::Down:
                if (app.sel + 1 < static_cast<int>(app.result.hits.size())) ++app.sel;
                break;
            case ConsoleScreen::Key::PageUp:
                app.sel = std::max(0, app.sel - (con.height() - 8));
                break;
            case ConsoleScreen::Key::PageDown:
                app.sel = std::min(std::max(0, static_cast<int>(app.result.hits.size()) - 1),
                                   app.sel + (con.height() - 8));
                break;
            case ConsoleScreen::Key::Home:
                app.sel = 0;
                break;
            case ConsoleScreen::Key::End:
                app.sel = std::max(0, static_cast<int>(app.result.hits.size()) - 1);
                break;
            default:
                needRender = false;
                break;
        }

        if (needRender) renderAll(app, con);
    }

    con.restore();
    return 0;
}

}  // namespace sb
