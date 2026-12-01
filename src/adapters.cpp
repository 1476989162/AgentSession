#include "adapters.h"

#include <algorithm>
#include <cstring>

#include "json.h"
#include "util.h"

namespace sb {
namespace {

// 单条消息正文上限，防止超大工具输出撑爆索引
constexpr size_t kMaxTextBytes = 8000;
// 单会话最多收录的消息条数（避免巨型会话拖慢索引）
constexpr int kMaxMessages = 4000;

std::string baseName(const std::string& path) {
    return fileNameOf(path);
}

std::string stripExt(const std::string& name) {
    size_t p = name.find_last_of('.');
    return p == std::string::npos ? name : name.substr(0, p);
}

// 从 Claude/Codex 风格的 project 目录名还原路径：C--Users-Administrator-Foo
std::string projectNameFromDir(const std::string& dirName) {
    std::string s = dirName;
    if (s.size() >= 2 && s[1] == '-' && s[0] != '-') {
        s = std::string(1, s[0]) + ":" + s.substr(2);
    }
    for (char& c : s) {
        if (c == '-') c = '\\';
    }
    std::string name = fileNameOf(s);
    if (name.empty()) name = dirName;
    return name;
}

std::string projectNameFromPath(const std::string& p) {
    if (p.empty()) return std::string();
    std::string s = p;
    while (!s.empty() && (s.back() == '\\' || s.back() == '/')) s.pop_back();
    std::string name = fileNameOf(s);
    return name.empty() ? s : name;
}

// 提取 content 里的所有文本片段，兼容多种字段命名：
//   {type:"text", text:"..."}        Claude/Codex/Cursor 风格
//   {content:"..."}                  Qoder transcript 风格
//   {thinking:"..."}                 模型思考（单独处理，默认不要）
std::string joinAnyText(const JsonValue& content, bool includeThinking = false) {
    if (content.isString()) return content.asString();
    if (!content.isArray()) return std::string();
    std::string out;
    for (const auto& part : content.items()) {
        if (!part.isObject()) continue;
        std::string t = part.getString("type");
        std::string txt;
        if (t == "text" || t == "input_text" || t == "output_text") {
            txt = part.getString("text");
        } else if (t == "thinking" || t == "reasoning") {
            if (includeThinking) txt = part.getString("thinking");
            if (txt.empty() && includeThinking) txt = part.getString("text");
        } else if (t.empty() || t == "tool_result") {
            // Qoder transcript 的正文片段没有 type，只有 content 字段
            if (t != "tool_result") txt = part.getString("content");
        }
        if (txt.empty()) continue;
        if (!out.empty()) out.push_back('\n');
        out += txt;
    }
    return out;
}

// 消息正文提取：把 content 数组里的 text 片段拼起来
std::string joinTextParts(const JsonValue& content, const char* textType1, const char* textType2 = nullptr) {
    std::string out;
    if (content.isString()) return content.asString();
    if (!content.isArray()) return out;
    for (const auto& part : content.items()) {
        if (!part.isObject()) continue;
        std::string t = part.getString("type");
        if (t == textType1 || (textType2 && t == textType2)) {
            std::string txt = part.getString("text");
            if (!txt.empty()) {
                if (!out.empty()) out.push_back('\n');
                out += txt;
            }
        }
    }
    return out;
}

// 是否是噪声提问（命令、系统注入、纯图片占位、工具回执）
bool isNoiseUserText(const std::string& t) {
    if (t.empty()) return true;
    if (t.size() < 2) return true;
    if (t[0] == '/') return true;                 // slash 命令
    if (startsWith(t, "Caveat:")) return true;    // 系统注入
    if (startsWith(t, "[Image")) return true;     // 图片占位
    if (startsWith(t, "task-notification")) return true;
    if (startsWith(t, "<")) return true;          // XML 注入
    return false;
}

// 统一的会话收尾：补时间、补标题、补项目名
void finalizeSession(Session& s, const std::string& fallbackProject) {
    if (s.messages.empty()) return;

    int userCount = 0;
    for (auto& m : s.messages) {
        m.text = utf8Sanitize(m.text);
        if (m.text.size() > kMaxTextBytes) m.text = utf8Truncate(m.text, kMaxTextBytes);
        if (m.role == "user") ++userCount;
        if (m.tsMs > 0) {
            if (s.startMs == 0 || m.tsMs < s.startMs) s.startMs = m.tsMs;
            if (m.tsMs > s.endMs) s.endMs = m.tsMs;
        }
    }
    s.messageCount = static_cast<int>(s.messages.size());
    s.userCount = userCount;

    if (s.startMs == 0) s.startMs = s.fileMTimeMs;
    if (s.endMs == 0) s.endMs = s.fileMTimeMs;

    if (s.title.empty()) {
        for (const auto& m : s.messages) {
            if (m.role != "user") continue;
            std::string t = firstLine(m.text, 200);
            if (isNoiseUserText(t)) continue;
            s.title = utf8Truncate(t, 600);
            break;
        }
    }
    // 仍找不到合适的用户提问时，退而取任意首行
    if (s.title.empty()) {
        for (const auto& m : s.messages) {
            std::string t = firstLine(m.text, 200);
            if (t.empty()) continue;
            s.title = utf8Truncate(t, 600);
            break;
        }
    }
    if (s.title.empty()) s.title = "(无标题会话)";

    if (s.projectPath.empty()) s.projectPath = fallbackProject;
    if (s.projectName.empty()) {
        s.projectName = projectNameFromPath(s.projectPath);
        if (s.projectName.empty()) s.projectName = fallbackProject.empty() ? "(未知项目)" : fallbackProject;
    }
}

// ---------------------------------------------------------------------------
// Claude Code: ~/.claude/projects/<proj>/<session>.jsonl
//   行类型 user/assistant，message.content 为字符串或 [{type:text}]
// ---------------------------------------------------------------------------
class ClaudeAdapter : public IAdapter {
public:
    const char* sourceId() const override { return "claude"; }
    const char* sourceName() const override { return "Claude Code"; }
    std::string rootDir() const override { return joinPath(homeDir(), ".claude\\projects"); }
    int maxDepth() const override { return 2; }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        std::string projDir = fileNameOf(dirNameOf(path));
        s.projectPath = projectNameFromDir(projDir);

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;

            // 快速跳过明显无关行
            if (line.find("\"type\":\"user\"") == std::string_view::npos &&
                line.find("\"type\": \"user\"") == std::string_view::npos &&
                line.find("\"type\":\"assistant\"") == std::string_view::npos &&
                line.find("\"type\": \"assistant\"") == std::string_view::npos &&
                line.find("\"cwd\"") == std::string_view::npos &&
                line.find("\"sessionId\"") == std::string_view::npos) {
                continue;
            }

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            if (!j.isObject()) continue;

            if (s.sessionId.empty()) s.sessionId = j.getString("sessionId");
            if (s.projectPath.empty()) s.projectPath = j.getString("cwd");

            std::string type = j.getString("type");
            if (type != "user" && type != "assistant") continue;

            const JsonValue* msg = j.find("message");
            if (!msg || !msg->isObject()) continue;

            // user 行只保留真实人类输入：
            //   origin.kind == "human"，或没有 origin 但内容不是系统注入
            if (type == "user") {
                const JsonValue* origin = j.find("origin");
                std::string originKind;
                if (origin && origin->isObject()) originKind = origin->getString("kind");
                if (!originKind.empty() && originKind != "human") continue;
            }

            // 过滤掉工具结果回传（user 角色但内容是 tool_result）
            std::string text;
            const JsonValue* content = msg->find("content");
            if (content) {
                if (content->isString()) {
                    text = content->asString();
                } else if (content->isArray()) {
                    // 若全是 tool_result，则跳过
                    bool hasToolResult = false;
                    bool hasText = false;
                    for (const auto& part : content->items()) {
                        if (!part.isObject()) continue;
                        std::string pt = part.getString("type");
                        if (pt == "tool_result") hasToolResult = true;
                        if (pt == "text") hasText = true;
                    }
                    if (hasToolResult && !hasText) continue;
                    text = joinTextParts(*content, "text");
                }
            }
            if (text.empty()) continue;

            // 纯图片/文件占位内容没有检索价值
            if (startsWith(trim(text), "[Image")) continue;

            std::string raw = text;
            text = stripContextNoise(text);
            if (text.empty()) {
                // 清洗后为空（纯系统注入/命令），保留原文，避免整个会话丢失
                text = raw;
            }
            // 用户消息若是命令/注入，不作为标题候选（保留正文参与检索）
            if (text.find('<') != std::string::npos && text.find('>') != std::string::npos &&
                utf8Length(text) < 40) {
                continue;
            }

            Message m;
            m.role = type;
            m.text = text;
            m.tsMs = parseTimestampMs(j.getString("timestamp"));
            m.model = msg->getString("model");
            s.messages.push_back(std::move(m));
            if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
        }

        if (s.sessionId.empty()) s.sessionId = stripExt(baseName(path));
        finalizeSession(s, projDir);
        return !s.messages.empty();
    }
};

// ---------------------------------------------------------------------------
// Codex: ~/.codex/sessions/YYYY/MM/DD/rollout-*.jsonl
//   response_item + payload.type=message, payload.role=user/assistant
//   event_msg + payload.type=user_message（真实人类输入）
// ---------------------------------------------------------------------------
class CodexAdapter : public IAdapter {
public:
    const char* sourceId() const override { return "codex"; }
    const char* sourceName() const override { return "Codex"; }
    std::string rootDir() const override { return joinPath(homeDir(), ".codex\\sessions"); }
    int maxDepth() const override { return 5; }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;
            if (line.find("\"payload\"") == std::string_view::npos) continue;

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            std::string type = j.getString("type");
            const JsonValue* payload = j.find("payload");
            if (!payload || !payload->isObject()) continue;

            if (type == "session_meta") {
                s.sessionId = payload->getString("session_id");
                if (s.sessionId.empty()) s.sessionId = payload->getString("id");
                std::string cwd = payload->getString("cwd");
                if (!cwd.empty()) s.projectPath = cwd;
                continue;
            }

            if (type == "response_item") {
                if (payload->getString("type") != "message") continue;
                std::string role = payload->getString("role");
                if (role != "user" && role != "assistant") continue;

                const JsonValue* content = payload->find("content");
                if (!content) continue;
                std::string text = joinTextParts(*content, "input_text", "output_text");
                if (text.empty()) text = joinTextParts(*content, "text");
                if (text.empty()) continue;

                std::string cleaned = stripContextNoise(text);
                if (cleaned.empty()) continue;
                if (role == "user" && isNoiseUserText(firstLine(cleaned, 80))) continue;

                Message m;
                m.role = role;
                m.text = cleaned;
                m.tsMs = parseTimestampMs(j.getString("timestamp"));
                s.messages.push_back(std::move(m));
                if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
                continue;
            }

            if (type == "event_msg" && payload->getString("type") == "user_message") {
                std::string text = payload->getString("message");
                if (text.empty()) text = payload->getString("text");
                if (text.empty()) continue;
                text = stripContextNoise(text);
                if (text.empty()) {
                    // 清洗后为空（纯系统注入），保留原文以免整个会话丢失
                    text = payload->getString("message");
                    if (text.empty()) text = payload->getString("text");
                    if (text.empty()) continue;
                }
                Message m;
                m.role = "user";
                m.text = text;
                m.tsMs = parseTimestampMs(j.getString("timestamp"));
                s.messages.push_back(std::move(m));
                if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
            }
        }

        if (s.sessionId.empty()) {
            // rollout-2026-05-12T14-22-15-<uuid>.jsonl
            std::string name = stripExt(baseName(path));
            size_t dash = name.rfind('-');
            (void)dash;
            s.sessionId = name;
        }
        if (s.projectPath.empty()) {
            // 从路径 YYYY/MM/DD 反推不到项目，留空
        }
        finalizeSession(s, s.projectPath);
        return !s.messages.empty();
    }
};

// ---------------------------------------------------------------------------
// Qoder / Qoder-CN / QwenWork：workspace-directories + user(humanInput) + assistant
// ---------------------------------------------------------------------------
class QoderAdapter : public IAdapter {
public:
    QoderAdapter(std::string id, std::string name, std::string dir)
        : id_(std::move(id)), name_(std::move(name)), dir_(std::move(dir)) {}

    const char* sourceId() const override { return id_.c_str(); }
    const char* sourceName() const override { return name_.c_str(); }
    std::string rootDir() const override { return dir_; }
    bool acceptFile(const std::string& path) const override { return true; }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            std::string type = j.getString("type");

            if (type == "workspace-directories") {
                const JsonValue* dirs = j.find("directories");
                if (dirs && dirs->isArray() && !dirs->items().empty()) {
                    s.projectPath = dirs->items()[0].asString();
                }
                continue;
            }
            if (type == "session_meta") {
                if (s.sessionId.empty()) s.sessionId = j.getString("sessionId");
                if (s.projectPath.empty()) s.projectPath = j.getString("cwd");
                continue;
            }
            if (type == "runtime-config") {
                continue;
            }
            if (type != "user" && type != "assistant") continue;

            const JsonValue* msg = j.find("message");
            if (!msg || !msg->isObject()) continue;

            // 正文提取：兼容
            //   1) 老格式：humanInput.text / origin.kind=human
            //   2) transcript 格式：message.content 为字符串或 [{content:"..."}]
            std::string text;
            if (type == "user") {
                const JsonValue* hi = j.find("humanInput");
                if (hi && hi->isObject()) text = hi->getString("text");

                if (text.empty()) {
                    const JsonValue* content = msg->find("content");
                    if (content) {
                        // 数组里若含 tool_result，说明是工具回传，不是人类提问
                        bool hasToolResult = false;
                        if (content->isArray()) {
                            for (const auto& part : content->items()) {
                                if (part.isObject() && part.getString("type") == "tool_result") {
                                    hasToolResult = true;
                                    break;
                                }
                            }
                        }
                        if (!hasToolResult) text = joinAnyText(*content);
                    }
                }
            } else {
                const JsonValue* content = msg->find("content");
                if (content) {
                    // assistant 只取正文，不含 thinking，也不含工具结果
                    bool hasToolResult = false;
                    if (content->isArray()) {
                        for (const auto& part : content->items()) {
                            if (part.isObject() && part.getString("type") == "tool_result") {
                                hasToolResult = true;
                                break;
                            }
                        }
                    }
                    if (!hasToolResult) text = joinAnyText(*content);
                }
            }
            if (text.empty()) continue;
            text = stripContextNoise(text);
            if (text.empty()) continue;

            Message m;
            m.role = type;
            m.text = text;
            m.tsMs = parseTimestampMs(j.getString("timestamp"));
            m.model = msg->getString("model");
            s.messages.push_back(std::move(m));
            if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
        }

        if (s.sessionId.empty()) s.sessionId = stripExt(baseName(path));
        if (s.projectPath.empty()) s.projectPath = projectNameFromDir(fileNameOf(dirNameOf(path)));
        finalizeSession(s, projectNameFromDir(fileNameOf(dirNameOf(path))));
        return !s.messages.empty();
    }

private:
    std::string id_;
    std::string name_;
    std::string dir_;
};

// ---------------------------------------------------------------------------
// Cursor: ~/.cursor/projects/<p>/agent-transcripts/<uuid>/<uuid>.jsonl
//   {"role":"user","message":{"content":[{"type":"text","text":...}]}}
// ---------------------------------------------------------------------------
class CursorAdapter : public IAdapter {
public:
    const char* sourceId() const override { return "cursor"; }
    const char* sourceName() const override { return "Cursor"; }
    std::string rootDir() const override { return joinPath(homeDir(), ".cursor\\projects"); }
    int maxDepth() const override { return 4; }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            std::string role = j.getString("role");
            if (role != "user" && role != "assistant") continue;

            const JsonValue* msg = j.find("message");
            if (!msg || !msg->isObject()) continue;
            const JsonValue* content = msg->find("content");
            if (!content) continue;

            std::string text = joinTextParts(*content, "text");
            if (text.empty()) continue;
            text = stripContextNoise(text);
            if (text.empty()) continue;

            Message m;
            m.role = role;
            m.text = text;
            m.tsMs = parseTimestampMs(j.getString("timestamp"));
            s.messages.push_back(std::move(m));
            if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
        }

        s.sessionId = stripExt(baseName(path));
        s.projectPath = projectNameFromDir(fileNameOf(dirNameOf(dirNameOf(path))));
        finalizeSession(s, s.projectPath);
        return !s.messages.empty();
    }
};

// ---------------------------------------------------------------------------
// Lingma: ~/.lingma/cache/projects/<proj>/conversation-history/<id>/<id>.jsonl
//   与 Cursor 同构，但 user_query 包裹在 text 内
// ---------------------------------------------------------------------------
class LingmaAdapter : public IAdapter {
public:
    const char* sourceId() const override { return "lingma"; }
    const char* sourceName() const override { return "Lingma"; }
    std::string rootDir() const override { return joinPath(homeDir(), ".lingma\\cache\\projects"); }
    int maxDepth() const override { return 5; }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            std::string role = j.getString("role");
            if (role != "user" && role != "assistant") continue;

            const JsonValue* msg = j.find("message");
            if (!msg || !msg->isObject()) continue;
            const JsonValue* content = msg->find("content");
            if (!content) continue;

            std::string text = joinTextParts(*content, "text");
            if (text.empty()) continue;

            // Lingma 把真实提问包在 <user_query> 里，优先取出来
            size_t b = text.find("<user_query>");
            if (b != std::string::npos) {
                size_t e = text.find("</user_query>", b);
                if (e != std::string::npos) {
                    text = text.substr(b + 12, e - b - 12);
                }
            }
            text = stripContextNoise(text);
            if (text.empty()) continue;

            Message m;
            m.role = role;
            m.text = text;
            m.tsMs = parseTimestampMs(j.getString("timestamp"));
            s.messages.push_back(std::move(m));
            if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
        }

        s.sessionId = stripExt(baseName(path));
        std::string proj = fileNameOf(dirNameOf(dirNameOf(dirNameOf(path))));
        s.projectPath = proj;
        finalizeSession(s, proj);
        return !s.messages.empty();
    }
};

// ---------------------------------------------------------------------------
// ZCode: ~/.zcode/cli/agents/sess_*/agent_*/transcript.jsonl
//   turn_started.payload.input = 提问；model_complete.payload.content = 回答
// ---------------------------------------------------------------------------
class ZCodeAdapter : public IAdapter {
public:
    const char* sourceId() const override { return "zcode"; }
    const char* sourceName() const override { return "ZCode"; }
    std::string rootDir() const override { return joinPath(homeDir(), ".zcode\\cli\\agents"); }
    int maxDepth() const override { return 4; }

    bool acceptFile(const std::string& path) const override {
        return endsWith(toLowerAscii(fileNameOf(path)), "transcript.jsonl");
    }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;
            if (line.find("\"turn_started\"") == std::string_view::npos &&
                line.find("\"model_complete\"") == std::string_view::npos) {
                continue;
            }

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            std::string type = j.getString("type");
            const JsonValue* payload = j.find("payload");
            if (!payload || !payload->isObject()) continue;

            std::string text;
            std::string role;
            if (type == "turn_started") {
                text = payload->getString("input");
                role = "user";
            } else if (type == "model_complete") {
                text = payload->getString("content");
                role = "assistant";
            }
            if (text.empty()) continue;
            text = stripContextNoise(text);
            if (text.empty()) continue;

            Message m;
            m.role = role;
            m.text = text;
            m.tsMs = parseTimestampMs(j.getString("timestamp"));
            s.messages.push_back(std::move(m));
            if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
        }

        s.sessionId = fileNameOf(dirNameOf(dirNameOf(path)));
        s.projectPath = "ZCode";
        finalizeSession(s, "ZCode");
        return !s.messages.empty();
    }
};

// ---------------------------------------------------------------------------
// WorkBuddy / WorkBuddy-AI（CodeBuddy 系）：
//   ~/.workbuddy*/projects/<proj>/<uuid>.jsonl
//   type=message, role=user/assistant, content=[{type:input_text|output_text,text}]
//   type=ai-title, aiTitle 直接给标题
// ---------------------------------------------------------------------------
class WorkBuddyAdapter : public IAdapter {
public:
    WorkBuddyAdapter(std::string id, std::string name, std::string dir)
        : id_(std::move(id)), name_(std::move(name)), dir_(std::move(dir)) {}

    const char* sourceId() const override { return id_.c_str(); }
    const char* sourceName() const override { return name_.c_str(); }
    std::string rootDir() const override { return dir_; }
    int maxDepth() const override { return 2; }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;
            if (line.find("\"message\"") == std::string_view::npos &&
                line.find("\"ai-title\"") == std::string_view::npos) {
                continue;
            }

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            std::string type = j.getString("type");

            if (type == "ai-title") {
                std::string t = j.getString("aiTitle");
                if (!t.empty()) s.title = t;
                continue;
            }
            if (type != "message") continue;

            std::string role = j.getString("role");
            if (role != "user" && role != "assistant") continue;
            if (s.sessionId.empty()) s.sessionId = j.getString("sessionId");
            if (s.projectPath.empty()) s.projectPath = j.getString("cwd");

            const JsonValue* content = j.find("content");
            if (!content) continue;
            std::string text = joinTextParts(*content, "input_text", "output_text");
            if (text.empty()) text = joinTextParts(*content, "text");
            if (text.empty()) text = joinAnyText(*content);
            if (text.empty()) continue;
            std::string raw = text;
            text = stripContextNoise(text);
            if (text.empty()) {
                // 清洗后为空（纯系统注入），保留原文，避免整个会话被丢弃
                text = raw;
            }
            if (role == "user" && isNoiseUserText(firstLine(text, 80))) {
                // 命令类消息不作为标题候选，但保留正文参与检索
            }

            Message m;
            m.role = role;
            m.text = text;
            m.tsMs = parseTimestampMs(j.getString("timestamp"));
            const JsonValue* pd = j.find("providerData");
            if (pd && pd->isObject()) m.model = pd->getString("model");
            s.messages.push_back(std::move(m));
            if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
        }

        if (s.sessionId.empty()) s.sessionId = stripExt(baseName(path));
        std::string proj = projectNameFromDir(fileNameOf(dirNameOf(path)));
        if (s.projectPath.empty()) s.projectPath = proj;
        finalizeSession(s, proj);
        return !s.messages.empty();
    }

private:
    std::string id_;
    std::string name_;
    std::string dir_;
};

// ---------------------------------------------------------------------------
// Trae CN 记忆摘要：~/.trae-cn/memory/**/session_memory_*.jsonl
//   每行 {intent, actions[], outcome, message_summary_time}
// ---------------------------------------------------------------------------
class TraeMemoryAdapter : public IAdapter {
public:
    const char* sourceId() const override { return "trae-cn"; }
    const char* sourceName() const override { return "Trae CN (摘要)"; }
    std::string rootDir() const override { return joinPath(homeDir(), ".trae-cn\\memory"); }
    int maxDepth() const override { return 6; }

    bool parseFile(const std::string& path, Session& s) const override {
        std::string data;
        if (!loadFile(path, data)) {
            s.parseError = true;
            return false;
        }

        size_t pos = 0;
        while (pos < data.size()) {
            size_t nl = data.find('\n', pos);
            std::string_view line(data.data() + pos,
                                  (nl == std::string::npos ? data.size() : nl) - pos);
            pos = (nl == std::string::npos) ? data.size() : nl + 1;
            if (line.size() < 2) continue;

            JsonValue j;
            if (!JsonValue::parse(line, j)) continue;
            std::string intent = j.getString("intent");
            if (intent.empty()) continue;

            std::string body = intent;
            std::string outcome = j.getString("outcome");
            if (!outcome.empty()) body += "\n结果：" + outcome;
            const JsonValue* acts = j.find("actions");
            if (acts && acts->isArray()) {
                std::string a;
                for (const auto& it : acts->items()) {
                    if (!it.isString()) continue;
                    if (!a.empty()) a += "；";
                    a += it.asString();
                }
                if (!a.empty()) body += "\n动作：" + a;
            }
            const JsonValue* learned = j.find("learned");
            if (learned && learned->isArray()) {
                std::string a;
                for (const auto& it : learned->items()) {
                    if (!it.isString()) continue;
                    if (!a.empty()) a += "；";
                    a += it.asString();
                }
                if (!a.empty()) body += "\n要点：" + a;
            }

            Message m;
            m.role = "user";
            m.text = stripContextNoise(body);
            m.tsMs = parseTimestampMs(j.getString("message_summary_time"));
            if (m.text.empty()) continue;
            s.messages.push_back(std::move(m));
            if (static_cast<int>(s.messages.size()) >= kMaxMessages) break;
        }

        s.sessionId = stripExt(baseName(path));
        // 项目名取自 memory/projects/<proj>/<date>/
        std::string d = dirNameOf(path);
        std::string proj = fileNameOf(dirNameOf(d));
        s.projectPath = projectNameFromDir(proj);
        finalizeSession(s, s.projectPath);
        return !s.messages.empty();
    }
};

}  // namespace

std::vector<std::shared_ptr<IAdapter>> createAdapters() {
    std::vector<std::shared_ptr<IAdapter>> list;
    std::string home = homeDir();

    auto add = [&](std::shared_ptr<IAdapter> a) {
        if (dirExists(a->rootDir())) list.push_back(std::move(a));
    };

    add(std::make_shared<ClaudeAdapter>());
    add(std::make_shared<CodexAdapter>());
    add(std::make_shared<QoderAdapter>("qoder", "Qoder", joinPath(home, ".qoder\\projects")));
    add(std::make_shared<QoderAdapter>("qoder-cn", "Qoder CN", joinPath(home, ".qoder-cn\\projects")));
    add(std::make_shared<QoderAdapter>("qwenwork", "QwenWork CN", joinPath(home, ".qwenworkcn\\projects")));
    add(std::make_shared<CursorAdapter>());
    add(std::make_shared<LingmaAdapter>());
    add(std::make_shared<ZCodeAdapter>());
    add(std::make_shared<WorkBuddyAdapter>("workbuddy", "WorkBuddy", joinPath(home, ".workbuddy\\projects")));
    add(std::make_shared<WorkBuddyAdapter>("workbuddy-ai", "WorkBuddy AI", joinPath(home, ".workbuddy-ai\\projects")));
    add(std::make_shared<TraeMemoryAdapter>());

    return list;
}

}  // namespace sb
