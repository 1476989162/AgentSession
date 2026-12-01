// adapters.h - 各 AI Agent 会话格式适配器
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "model.h"
#include "util.h"

namespace sb {

// 解析结果
enum class ParseOutcome {
    Ok,          // 成功解析出会话
    NoContent,   // 文件有效但没有任何人类/AI 对话（如仅工具回执、空会话），属正常情况
    Failed,      // 读取或解析出错
};

// 适配器：把某个 Agent 的会话文件解析成统一的 Session
class IAdapter {
public:
    virtual ~IAdapter() = default;

    // 来源唯一标识（落盘用，勿改）
    virtual const char* sourceId() const = 0;
    // 展示名
    virtual const char* sourceName() const = 0;
    // 该来源的根目录（不存在则该来源跳过）
    virtual std::string rootDir() const = 0;
    // 递归深度
    virtual int maxDepth() const { return 6; }
    // 需要遍历的扩展名（小写，带点）
    virtual std::vector<std::string> extensions() const { return {".jsonl"}; }
    // 文件是否属于该来源（可再按路径特征过滤）
    virtual bool acceptFile(const std::string& path) const { (void)path; return true; }
    // 解析单个文件；成功返回 true，out 填好
    virtual bool parseFile(const std::string& path, Session& out) const = 0;

    // 带原因的解析（默认实现：读不出内容或没有消息都算 NoContent）
    virtual ParseOutcome parse(const std::string& path, Session& out) const {
        return parseFile(path, out) ? ParseOutcome::Ok : ParseOutcome::NoContent;
    }

protected:
    // 读取文件；读失败返回 false
    static bool loadFile(const std::string& path, std::string& data) {
        if (!readFileAll(path, data)) return false;
        return !data.empty();
    }
};

// 全部内置适配器（按需构建，只返回目录存在的）
std::vector<std::shared_ptr<IAdapter>> createAdapters();

}  // namespace sb
