# AgentSession v1.0.0

> 检索本机所有 AI Agent 的会话记录 —— 下载解压即用，无需安装。

## 快速开始

1. 解压到任意目录（**不要放在含中文的路径下**，否则增量索引可能异常）
2. 双击 `启动.bat`
3. 选 `1` 开网页版，或选 `2` 进终端版

首次启动会自动扫描本机所有 Agent 会话并建索引，约 1 分钟。
之后启动直接读索引，毫秒级。

## 包含什么

```
AgentSession\
├── 启动.bat              菜单式启动（网页版 / 终端版）
├── 停止服务.bat          停止后台服务
├── build\
│   ├── sessions.exe      控制台版（可看日志，排错用）
│   ├── sessionsw.exe     无窗口版（GUI 子系统，双击不弹黑框）
│   └── web\index.html    前端页面
└── README.txt            本说明
```

两个 exe 都是**静态链接**，不需要装 .NET / VC++ 运行时 / Python / Node。

## 支持的 Agent

| Agent | 会话位置 |
|---|---|
| Claude Code / Claude Desktop | `~\.claude\projects\` |
| Codex | `~\.codex\sessions\` |
| Qoder / Qoder CN | `~\.qoder\projects\` `~\.qoder-cn\projects\` |
| QwenWork CN | `~\.qwenworkcn\projects\` |
| Cursor | `~\.cursor\projects\` |
| WorkBuddy / WorkBuddy AI | `~\.workbuddy\projects\` `~\.workbuddy-ai\projects\` |
| Trae CN | `~\.trae-cn\memory\` |
| ZCode | `~\.zcode\cli\agents\` |
| Lingma | `~\.lingma\cache\projects\` |

没装的 Agent 会自动跳过，不需要配置。

## 界面

**网页版**：浏览器里检索，支持多关键词、来源筛选、时间筛选、命中高亮、自动定位。

**终端版（TUI）**：不弹窗口，纯键盘操作。

| 按键 | 作用 |
|---|---|
| 直接输入 | 实时搜索 |
| `Tab` | 搜索框 ↔ 结果列表 |
| `↑` `↓` / `j` `k` | 移动选中项 |
| `Enter` | 打开会话详情 |
| `Esc` | 返回 / 清空 / 退出 |
| `Ctrl+R` | 重建索引 |
| `u` / `a` | 只看我的提问 / 只看 AI 回答 |
| `q` | 退出 |

## 命令行参数

```bat
build\sessions.exe --port 9000        换端口（默认 8321）
build\sessions.exe --host 0.0.0.0     局域网可访问（注意无鉴权）
build\sessions.exe --tui              终端界面
build\sessions.exe --force            强制全量重建索引
build\sessions.exe --help             查看全部参数
```

## 隐私

- **只读**：不修改、不删除任何 Agent 的会话文件
- **不联网**：无遥测、无上传
- **索引在本地**：`build\data\sessions.idx`，内含你的对话内容，请勿分享
- 默认只监听 `127.0.0.1`；用 `--host 0.0.0.0` 暴露到局域网时无鉴权，请自行评估

## 常见问题

**Q: 双击启动.bat 一闪而过？**
从命令行运行 `build\sessions.exe --port 8321` 看具体报错。

**Q: 端口被占用？**
换端口：`build\sessions.exe --port 9000`

**Q: 某些会话搜不到？**
按 `Ctrl+R` 或运行 `build\sessions.exe --force` 重建索引。

**Q: 杀毒软件报警？**
静态链接的自编译 exe 常被误报，源码在 GitHub 可自行编译核对。

## 系统要求

- Windows 10 及以上（用到 Win32 控制台 API 与 WinSock2）
- 无需任何运行时依赖

## 源码

https://github.com/1476989162/AgentSession

MIT License
