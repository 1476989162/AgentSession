// model.h - 领域模型：会话、消息、来源
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sb {

// 单条消息（只保留可检索的关键内容，工具调用等噪声丢弃）
struct Message {
    std::string role;        // "user" / "assistant"
    std::string text;        // 清洗后的正文（可能被截断）
    int64_t tsMs = 0;        // 时间戳
    std::string model;       // 模型名（可选）
};

// 一个会话（= 一个 jsonl 文件或一份会话记录）
struct Session {
    std::string sourceId;    // 来源标识，如 "claude"
    std::string sourceName;  // 展示名，如 "Claude Code"
    std::string sessionId;   // 会话唯一 id（优先取文件内 sessionId）
    std::string filePath;    // 源文件路径
    int64_t fileMTimeMs = 0; // 文件修改时间（增量索引用）
    int64_t fileSize = 0;

    std::string title;       // 标题（首条用户提问或来源自带标题）
    std::string projectPath; // 工作目录 / 项目
    std::string projectName; // 项目显示名（目录名）
    int64_t startMs = 0;     // 首条消息时间
    int64_t endMs = 0;       // 末条消息时间
    int messageCount = 0;    // 用户+助手消息数
    int userCount = 0;
    bool parseError = false;  // 解析过程出错（区别于"文件正常但没有对话"）

    std::vector<Message> messages;  // 仅索引时使用，落盘后由索引库按需读取
};

// 检索命中的会话摘要
struct SessionHit {
    std::string sourceId;
    std::string sourceName;
    std::string sessionId;
    std::string title;
    std::string projectPath;
    std::string filePath;
    int64_t startMs = 0;
    int64_t endMs = 0;
    int messageCount = 0;
    int score = 0;
    std::string snippet;     // 命中片段
    std::string hitRole;     // 命中片段所属角色
    int64_t hitTsMs = 0;     // 命中消息时间
};

// 检索结果
struct SearchResult {
    int total = 0;
    std::vector<SessionHit> hits;
};

}  // namespace sb
