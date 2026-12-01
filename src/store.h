// store.h - 会话索引库：二进制落盘 + 增量更新 + 内存检索
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "model.h"

namespace sb {

// 一条落盘的消息记录
struct StoredMessage {
    uint8_t role = 0;   // 0=user 1=assistant
    int64_t tsMs = 0;
    std::string text;
    std::string model;
};

// 一条落盘的会话记录
struct StoredSession {
    std::string sourceId;
    std::string sourceName;
    std::string sessionId;
    std::string filePath;
    std::string title;
    std::string projectPath;
    std::string projectName;
    int64_t startMs = 0;
    int64_t endMs = 0;
    int64_t fileMTimeMs = 0;
    int64_t fileSize = 0;
    std::vector<StoredMessage> messages;
};

// 检索条件
struct SearchQuery {
    std::string keyword;       // 关键词（多词空格分隔，AND 语义）
    std::string sourceId;      // 来源过滤（空=全部）
    std::string project;       // 项目过滤（子串，空=全部）
    int64_t fromMs = 0;        // 起始时间
    int64_t toMs = 0;          // 结束时间
    std::string role;          // "user"/"assistant"/空
    int limit = 30;
    int offset = 0;
    bool titleOnly = false;    // 只搜标题
};

class SessionStore {
public:
    // 打开（不存在则新建）。返回 false 表示磁盘错误。
    bool open(const std::string& indexPath, std::string* err);
    // 保存到磁盘
    bool save(std::string* err);
    // 加载统计信息
    size_t sessionCount() const { return sessions_.size(); }
    size_t messageCount() const;

    // 增量索引：扫描所有适配器，仅重解析新增/变更文件
    struct SyncStats {
        int scannedFiles = 0;
        int parsedFiles = 0;
        int skippedFiles = 0;
        int failedFiles = 0;    // 真正出错（读不了、异常）
        int emptyFiles = 0;     // 文件正常但没有对话内容（空会话/纯工具回执）
        int totalSessions = 0;
        int totalMessages = 0;
        int64_t elapsedMs = 0;
        std::vector<std::string> errors;
    };
    SyncStats syncAll(bool forceReparse, const std::string& sourceFilter);

    // 检索
    SearchResult search(const SearchQuery& q) const;

    // 详情：用文件路径精确定位（同一 sessionId 可能对应多个文件）
    const StoredSession* findByPath(const std::string& filePath) const;
    // 详情：按 sessionId 定位（兼容旧接口，返回第一个匹配）
    const StoredSession* findSession(const std::string& sourceId, const std::string& sessionId) const;

    // 统计聚合
    struct SourceStat {
        std::string sourceId;
        std::string sourceName;
        int sessions = 0;
        int messages = 0;
        int64_t lastMs = 0;
    };
    std::vector<SourceStat> sourceStats() const;
    std::vector<std::pair<std::string, int>> projectStats(int topN) const;

    // 最近会话
    std::vector<SessionHit> recent(int limit) const;

private:
    std::vector<StoredSession> sessions_;
    // 文件路径 -> 会话下标（增量判断）
    std::unordered_map<std::string, size_t> byPath_;
    std::string indexPath_;
    bool dirty_ = false;

    void indexSession(size_t idx);
    bool loadBinary(const std::string& path, std::string* err);
    bool saveBinary(const std::string& path, std::string* err);
};

}  // namespace sb
