#include "store.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_set>

#include "adapters.h"
#include "util.h"

namespace sb {
namespace {

constexpr char kMagic[8] = {'S', 'B', 'I', 'D', 'X', '0', '0', '1'};
constexpr uint32_t kVersion = 1;

// ---------- 二进制读写 ----------
struct Writer {
    std::string buf;
    void u32(uint32_t v) { buf.append(reinterpret_cast<const char*>(&v), 4); }
    void u64(uint64_t v) { buf.append(reinterpret_cast<const char*>(&v), 8); }
    void i64(int64_t v) { buf.append(reinterpret_cast<const char*>(&v), 8); }
    void str(const std::string& s) {
        u32(static_cast<uint32_t>(s.size()));
        buf.append(s);
    }
};

struct Reader {
    const char* p = nullptr;
    size_t n = 0;
    size_t i = 0;
    bool ok = true;

    bool need(size_t k) {
        if (!ok || i + k > n) {
            ok = false;
            return false;
        }
        return true;
    }
    uint32_t u32() {
        if (!need(4)) return 0;
        uint32_t v;
        std::memcpy(&v, p + i, 4);
        i += 4;
        return v;
    }
    uint64_t u64() {
        if (!need(8)) return 0;
        uint64_t v;
        std::memcpy(&v, p + i, 8);
        i += 8;
        return v;
    }
    int64_t i64() {
        if (!need(8)) return 0;
        int64_t v;
        std::memcpy(&v, p + i, 8);
        i += 8;
        return v;
    }
    std::string str() {
        uint32_t len = u32();
        if (!need(len)) return std::string();
        std::string s(p + i, len);
        i += len;
        return s;
    }
};

// ---------- 检索辅助 ----------
std::vector<std::string> splitKeywords(const std::string& kw) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : kw) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// 以命中位置为中心取片段
std::string makeSnippet(const std::string& text, const std::string& kw, size_t radius = 60) {
    size_t pos = findNoCase(text, kw);
    if (pos == std::string::npos) {
        return utf8Truncate(text, radius * 2);
    }
    size_t start = pos > radius ? pos - radius : 0;
    // 回退到字符边界
    while (start > 0 && start < text.size() && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) --start;
    size_t end = std::min(text.size(), pos + kw.size() + radius);
    while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) ++end;
    std::string s = text.substr(start, end - start);
    // 折叠换行，便于列表展示
    for (char& c : s) {
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    }
    std::string out;
    if (start > 0) out += "...";
    out += s;
    if (end < text.size()) out += "...";
    return out;
}

int countOccurrences(const std::string& text, const std::string& kw) {
    if (kw.empty()) return 0;
    int n = 0;
    size_t pos = 0;
    while (true) {
        size_t f = findNoCase(std::string_view(text).substr(pos), kw);
        if (f == std::string::npos) break;
        ++n;
        pos += f + kw.size();
        if (n > 50) break;
    }
    return n;
}

}  // namespace

size_t SessionStore::messageCount() const {
    size_t n = 0;
    for (const auto& s : sessions_) n += s.messages.size();
    return n;
}

void SessionStore::indexSession(size_t idx) {
    if (idx >= sessions_.size()) return;
    byPath_[sessions_[idx].filePath] = idx;
}

bool SessionStore::open(const std::string& indexPath, std::string* err) {
    indexPath_ = indexPath;
    sessions_.clear();
    byPath_.clear();
    if (!fileExists(indexPath)) return true;  // 首次运行，空库
    return loadBinary(indexPath, err);
}

bool SessionStore::loadBinary(const std::string& path, std::string* err) {
    std::string data;
    if (!readFileAll(path, data)) {
        if (err) *err = "无法读取索引文件";
        return false;
    }
    Reader r;
    r.p = data.data();
    r.n = data.size();
    if (!r.need(8) || std::memcmp(r.p, kMagic, 8) != 0) {
        if (err) *err = "索引文件格式不匹配，将重建";
        return false;
    }
    r.i = 8;
    uint32_t ver = r.u32();
    if (ver != kVersion) {
        if (err) *err = "索引版本变化，将重建";
        return false;
    }
    uint32_t count = r.u32();
    sessions_.reserve(count);
    for (uint32_t k = 0; k < count && r.ok; ++k) {
        StoredSession s;
        s.sourceId = r.str();
        s.sourceName = r.str();
        s.sessionId = r.str();
        s.filePath = r.str();
        s.title = r.str();
        s.projectPath = r.str();
        s.projectName = r.str();
        s.startMs = r.i64();
        s.endMs = r.i64();
        s.fileMTimeMs = r.i64();
        s.fileSize = r.i64();
        uint32_t mc = r.u32();
        s.messages.reserve(mc);
        for (uint32_t m = 0; m < mc && r.ok; ++m) {
            StoredMessage sm;
            sm.role = static_cast<uint8_t>(r.u32());
            sm.tsMs = r.i64();
            sm.text = r.str();
            sm.model = r.str();
            s.messages.push_back(std::move(sm));
        }
        if (!r.ok) break;
        sessions_.push_back(std::move(s));
        indexSession(sessions_.size() - 1);
    }
    if (!r.ok) {
        if (err) *err = "索引文件损坏，将重建";
        sessions_.clear();
        byPath_.clear();
        return false;
    }
    return true;
}

bool SessionStore::saveBinary(const std::string& path, std::string* err) {
    Writer w;
    w.buf.reserve(1 << 20);
    w.buf.append(kMagic, 8);
    w.u32(kVersion);
    w.u32(static_cast<uint32_t>(sessions_.size()));
    for (const auto& s : sessions_) {
        w.str(s.sourceId);
        w.str(s.sourceName);
        w.str(s.sessionId);
        w.str(s.filePath);
        w.str(s.title);
        w.str(s.projectPath);
        w.str(s.projectName);
        w.i64(s.startMs);
        w.i64(s.endMs);
        w.i64(s.fileMTimeMs);
        w.i64(s.fileSize);
        w.u32(static_cast<uint32_t>(s.messages.size()));
        for (const auto& m : s.messages) {
            w.u32(m.role);
            w.i64(m.tsMs);
            w.str(m.text);
            w.str(m.model);
        }
    }

    // 先写临时文件再替换，避免写坏索引
    std::string tmp = path + ".tmp";
    FILE* f = nullptr;
    fopen_s(&f, tmp.c_str(), "wb");
    if (!f) {
        if (err) *err = "无法写入索引临时文件: " + tmp;
        return false;
    }
    size_t wrote = fwrite(w.buf.data(), 1, w.buf.size(), f);
    fclose(f);
    if (wrote != w.buf.size()) {
        if (err) *err = "索引写入不完整";
        std::remove(tmp.c_str());
        return false;
    }
    std::remove(path.c_str());
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        if (err) *err = "索引替换失败";
        return false;
    }
    return true;
}

bool SessionStore::save(std::string* err) { return saveBinary(indexPath_, err); }

SessionStore::SyncStats SessionStore::syncAll(bool forceReparse, const std::string& sourceFilter) {
    SyncStats st;
    int64_t t0 = nowMs();

    auto adapters = createAdapters();

    // 收集任务：每个文件对应一个适配器
    struct Job {
        std::shared_ptr<IAdapter> adapter;
        std::string path;
        int64_t mtime = 0;
        int64_t size = 0;
    };
    std::vector<Job> jobs;

    for (const auto& a : adapters) {
        if (!sourceFilter.empty() && sourceFilter != a->sourceId()) continue;
        std::vector<std::string> files;
        walkFiles(a->rootDir(), a->extensions(), a->maxDepth(), files);
        for (const auto& f : files) {
            if (!a->acceptFile(f)) continue;
            Job j;
            j.adapter = a;
            j.path = f;
            j.mtime = fileMTimeMs(f);
            j.size = fileSize(f);
            jobs.push_back(std::move(j));
        }
    }
    st.scannedFiles = static_cast<int>(jobs.size());

    // 已索引文件集合（用于识别被删除的会话）
    std::unordered_set<std::string> seenPaths;
    seenPaths.reserve(jobs.size() * 2);

    // 需要重新解析的任务
    std::vector<Job> todo;
    todo.reserve(jobs.size());
    for (const auto& j : jobs) {
        seenPaths.insert(j.path);
        auto it = byPath_.find(j.path);
        if (!forceReparse && it != byPath_.end()) {
            const StoredSession& old = sessions_[it->second];
            if (old.fileMTimeMs == j.mtime && old.fileSize == j.size) {
                ++st.skippedFiles;
                continue;
            }
        }
        todo.push_back(j);
    }

    // 并行解析（受限线程数，避免磁盘抖动）
    struct Parsed {
        bool ok = false;
        bool hardError = false;  // 读取/解析出错（区别于"没有对话内容"）
        Session session;
        Job job;
    };
    std::vector<Parsed> results(todo.size());
    unsigned hw = std::thread::hardware_concurrency();
    unsigned workers = std::max(2u, std::min(8u, hw == 0 ? 4u : hw));
    if (todo.size() < 8) workers = 1;

    std::atomic<size_t> cursor{0};
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < workers; ++t) {
        pool.emplace_back([&]() {
            while (true) {
                size_t k = cursor.fetch_add(1);
                if (k >= todo.size()) break;
                Parsed& pr = results[k];
                pr.job = todo[k];
                Session s;
                s.sourceId = pr.job.adapter->sourceId();
                s.sourceName = pr.job.adapter->sourceName();
                s.filePath = pr.job.path;
                s.fileMTimeMs = pr.job.mtime;
                s.fileSize = pr.job.size;
                bool ok = false;
                try {
                    ok = pr.job.adapter->parseFile(pr.job.path, s);
                } catch (...) {
                    ok = false;
                    s.parseError = true;
                }
                if (ok && !s.messages.empty()) {
                    pr.ok = true;
                    pr.session = std::move(s);
                } else if (s.parseError) {
                    pr.hardError = true;
                }
            }
        });
    }
    for (auto& th : pool) th.join();

    // 合并结果
    for (auto& pr : results) {
        if (!pr.ok) {
            if (pr.hardError) {
                ++st.failedFiles;
                if (st.errors.size() < 100) {
                    st.errors.push_back(pr.job.path);
                }
            } else {
                // 文件正常但没有人类/AI 对话（空会话、纯工具回执、子 agent 记录）
                ++st.emptyFiles;
            }
            // 若该文件此前已索引，但本次解析失败（可能正在写入），保留旧记录
            continue;
        }
        ++st.parsedFiles;

        StoredSession ns;
        ns.sourceId = pr.session.sourceId;
        ns.sourceName = pr.session.sourceName;
        ns.sessionId = pr.session.sessionId;
        ns.filePath = pr.session.filePath;
        ns.title = pr.session.title;
        ns.projectPath = pr.session.projectPath;
        ns.projectName = pr.session.projectName;
        ns.startMs = pr.session.startMs;
        ns.endMs = pr.session.endMs;
        ns.fileMTimeMs = pr.session.fileMTimeMs;
        ns.fileSize = pr.session.fileSize;
        ns.messages.reserve(pr.session.messages.size());
        for (auto& m : pr.session.messages) {
            StoredMessage sm;
            sm.role = (m.role == "user") ? 0 : 1;
            sm.tsMs = m.tsMs;
            sm.text = std::move(m.text);
            sm.model = std::move(m.model);
            ns.messages.push_back(std::move(sm));
        }

        auto it = byPath_.find(ns.filePath);
        if (it != byPath_.end()) {
            sessions_[it->second] = std::move(ns);
        } else {
            byPath_[ns.filePath] = sessions_.size();
            sessions_.push_back(std::move(ns));
        }
        dirty_ = true;
    }

    // 清理已删除文件的会话
    if (sourceFilter.empty()) {
        std::vector<StoredSession> kept;
        kept.reserve(sessions_.size());
        for (auto& s : sessions_) {
            if (seenPaths.count(s.filePath)) {
                kept.push_back(std::move(s));
            } else {
                dirty_ = true;
            }
        }
        sessions_.swap(kept);
        byPath_.clear();
        for (size_t k = 0; k < sessions_.size(); ++k) indexSession(k);
    }

    st.totalSessions = static_cast<int>(sessions_.size());
    st.totalMessages = static_cast<int>(messageCount());
    st.elapsedMs = nowMs() - t0;
    return st;
}

SearchResult SessionStore::search(const SearchQuery& q) const {
    SearchResult res;
    std::vector<std::string> kws = splitKeywords(q.keyword);

    for (const auto& s : sessions_) {
        if (!q.sourceId.empty() && s.sourceId != q.sourceId) continue;
        if (!q.project.empty() && !containsNoCase(s.projectName, q.project) &&
            !containsNoCase(s.projectPath, q.project)) {
            continue;
        }
        if (q.fromMs > 0 && s.endMs > 0 && s.endMs < q.fromMs) continue;
        if (q.toMs > 0 && s.startMs > 0 && s.startMs > q.toMs) continue;

        int score = 0;
        std::string snippet;
        std::string hitRole;
        int64_t hitTs = 0;

        // 标题命中
        if (!kws.empty()) {
            bool allInTitle = true;
            for (const auto& kw : kws) {
                if (!containsNoCase(s.title, kw)) {
                    allInTitle = false;
                    break;
                }
            }
            if (allInTitle) {
                score += 40 * static_cast<int>(kws.size());
                snippet = s.title;
                hitRole = "title";
                hitTs = s.startMs;
            }
        } else {
            score = 1;  // 无关键词：纯列表
        }

        if (!q.titleOnly) {
            for (const auto& m : s.messages) {
                if (!q.role.empty()) {
                    if (q.role == "user" && m.role != 0) continue;
                    if (q.role == "assistant" && m.role != 1) continue;
                }
                if (kws.empty()) break;

                bool all = true;
                int occ = 0;
                for (const auto& kw : kws) {
                    int c = countOccurrences(m.text, kw);
                    if (c == 0) {
                        all = false;
                        break;
                    }
                    occ += c;
                }
                if (!all) continue;

                int base = (m.role == 0) ? 10 : 3;
                int add = base + std::min(occ, 10);
                if (add > score) {
                    score = add;
                    snippet = makeSnippet(m.text, kws[0]);
                    hitRole = (m.role == 0) ? "user" : "assistant";
                    hitTs = m.tsMs;
                } else if (snippet.empty()) {
                    snippet = makeSnippet(m.text, kws[0]);
                    hitRole = (m.role == 0) ? "user" : "assistant";
                    hitTs = m.tsMs;
                }
            }
        }

        if (score <= 0) continue;

        SessionHit h;
        h.sourceId = s.sourceId;
        h.sourceName = s.sourceName;
        h.sessionId = s.sessionId;
        h.title = s.title;
        h.projectPath = s.projectPath;
        h.filePath = s.filePath;
        h.startMs = s.startMs;
        h.endMs = s.endMs;
        h.messageCount = static_cast<int>(s.messages.size());
        h.score = score;
        h.snippet = snippet;
        h.hitRole = hitRole;
        h.hitTsMs = hitTs;
        res.hits.push_back(std::move(h));
    }

    // 排序：得分降序 -> 最近时间降序
    std::sort(res.hits.begin(), res.hits.end(), [](const SessionHit& a, const SessionHit& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.endMs > b.endMs;
    });

    res.total = static_cast<int>(res.hits.size());
    int off = std::max(0, q.offset);
    int lim = q.limit <= 0 ? 30 : std::min(q.limit, 200);
    if (off >= static_cast<int>(res.hits.size())) {
        res.hits.clear();
        return res;
    }
    if (off + lim < static_cast<int>(res.hits.size())) {
        res.hits.resize(off + lim);
    }
    res.hits.erase(res.hits.begin(), res.hits.begin() + off);
    return res;
}

const StoredSession* SessionStore::findByPath(const std::string& filePath) const {
    auto it = byPath_.find(filePath);
    if (it == byPath_.end()) return nullptr;
    if (it->second >= sessions_.size()) return nullptr;
    return &sessions_[it->second];
}

const StoredSession* SessionStore::findSession(const std::string& sourceId,
                                              const std::string& sessionId) const {
    for (const auto& s : sessions_) {
        if (s.sourceId == sourceId && s.sessionId == sessionId) return &s;
    }
    return nullptr;
}

std::vector<SessionStore::SourceStat> SessionStore::sourceStats() const {
    std::unordered_map<std::string, SourceStat> m;
    for (const auto& s : sessions_) {
        auto& e = m[s.sourceId];
        e.sourceId = s.sourceId;
        e.sourceName = s.sourceName;
        e.sessions += 1;
        e.messages += static_cast<int>(s.messages.size());
        if (s.endMs > e.lastMs) e.lastMs = s.endMs;
    }
    std::vector<SourceStat> out;
    out.reserve(m.size());
    for (auto& kv : m) out.push_back(kv.second);
    std::sort(out.begin(), out.end(), [](const SourceStat& a, const SourceStat& b) {
        return a.sessions > b.sessions;
    });
    return out;
}

std::vector<std::pair<std::string, int>> SessionStore::projectStats(int topN) const {
    std::unordered_map<std::string, int> m;
    for (const auto& s : sessions_) {
        std::string key = s.projectName.empty() ? "(未知项目)" : s.projectName;
        m[key] += 1;
    }
    std::vector<std::pair<std::string, int>> out(m.begin(), m.end());
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second) return a.second > b.second;
        return a.first < b.first;
    });
    if (topN > 0 && static_cast<int>(out.size()) > topN) out.resize(topN);
    return out;
}

std::vector<SessionHit> SessionStore::recent(int limit) const {
    std::vector<SessionHit> out;
    out.reserve(sessions_.size());
    for (const auto& s : sessions_) {
        SessionHit h;
        h.sourceId = s.sourceId;
        h.sourceName = s.sourceName;
        h.sessionId = s.sessionId;
        h.title = s.title;
        h.projectPath = s.projectPath;
        h.filePath = s.filePath;
        h.startMs = s.startMs;
        h.endMs = s.endMs;
        h.messageCount = static_cast<int>(s.messages.size());
        h.score = 0;
        for (const auto& m : s.messages) {
            if (m.role == 0) {
                h.snippet = utf8Truncate(m.text, 200);
                h.hitRole = "user";
                h.hitTsMs = m.tsMs;
                break;
            }
        }
        out.push_back(std::move(h));
    }
    std::sort(out.begin(), out.end(), [](const SessionHit& a, const SessionHit& b) {
        return a.endMs > b.endMs;
    });
    if (limit > 0 && static_cast<int>(out.size()) > limit) out.resize(limit);
    return out;
}

}  // namespace sb
