// tui.h - 终端界面（TUI）：不弹窗口，纯键盘操作
#pragma once

#include <string>

#include "store.h"

namespace sb {

// 运行 TUI 主循环。
int runTui(SessionStore& store);

// 自检：把一帧界面渲染成纯文本（不接管控制台），用于自动化测试。
// keyword 为空时列出最近会话。每行以 \n 结尾。
std::string tuiRenderSnapshot(SessionStore& store, const std::string& keyword, int width,
                              int height);

// 自检：渲染详情视图（打开第 openIndex 条搜索结果）
std::string tuiRenderDetailSnapshot(SessionStore& store, const std::string& keyword, int openIndex,
                                    int width, int height, int scroll = 0);

}  // namespace sb
