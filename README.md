# AgentSession

**Search across every AI coding agent session on your machine — in one page.**

> 「我那个话题，到底是在哪个 Agent 里问的？什么时候问的？问了什么？」
>
> AgentSession 把本机所有 AI Agent 的会话记录统一索引，用一个网页检索。

纯 **C++17** 实现，**零第三方依赖**（手写 JSON 解析器 + WinSock HTTP 服务器 + 二进制索引）。
编译产物是单个静态链接 exe，不依赖任何运行时。

<p>
  <a href="https://github.com/1476989162/AgentSession/releases/latest">
    <img src="https://img.shields.io/github/v/release/1476989162/AgentSession?label=%E4%B8%8B%E8%BD%BD&style=for-the-badge" alt="Download">
  </a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%2B-blue?style=for-the-badge" alt="Platform">
  <img src="https://img.shields.io/badge/dependencies-none-brightgreen?style=for-the-badge" alt="No deps">
  <img src="https://img.shields.io/badge/license-MIT-green?style=for-the-badge" alt="MIT">
</p>

<p align="center">
  <img src="docs/screenshots/web-home.png" alt="AgentSession Web UI" width="900">
</p>

<p align="center">
  <sub>网页版：13 个 Agent 会话统一索引，多关键词检索 + 来源/角色/时间筛选，命中词高亮</sub>
</p>

---

## 下载即用

不想编译？直接下打包好的：[**Releases → v1.0.1**](https://github.com/1476989162/AgentSession/releases/latest)

1. 下载 `AgentSession-v1.0.1-win64.zip`（1.6 MB）
2. 解压到任意目录
3. 双击 `启动.bat`，选 `1`（网页版）或 `2`（终端版）

**无需安装任何运行时**：不需要 .NET、VC++ Redistributable、Python、Node。
两个 exe 都是静态链接的单文件程序。

首次启动会自动扫描本机所有 Agent 会话并建索引（约 1 分钟），之后启动毫秒级。

---

## 解决的问题

你同时用 Claude Code、Codex、Cursor、Qoder、WorkBuddy、Trae、Lingma、ZCode……
时间一长，几百上千个会话散落在各自的隐藏目录里，想找回一个月前问过的某个问题，只能一个个翻。

AgentSession 把这些会话统一解析、建立索引，提供关键词检索、来源筛选、时间筛选，
点开就能看到完整对话，并自动定位到你搜的那句话。

---

## 支持的 Agent

| Agent | 会话位置 |
|---|---|
| Claude Code / Claude Desktop | `~/.claude/projects/<project>/*.jsonl` |
| Codex | `~/.codex/sessions/YYYY/MM/DD/rollout-*.jsonl` |
| Qoder | `~/.qoder/projects/**/*.jsonl` + `transcript/*.jsonl` |
| Qoder CN | `~/.qoder-cn/projects/**` |
| QwenWork CN | `~/.qwenworkcn/projects/**` |
| Cursor | `~/.cursor/projects/<project>/agent-transcripts/**` |
| WorkBuddy / WorkBuddy AI | `~/.workbuddy*/projects/**` |
| Trae CN | `~/.trae-cn/memory/**/session_memory_*.jsonl` |
| ZCode | `~/.zcode/cli/agents/sess_*/agent_*/transcript.jsonl` |
| Lingma | `~/.lingma/cache/projects/**/conversation-history/**` |

新增一个 Agent 只需实现一个 `IAdapter` 子类（约 60 行），然后在 `createAdapters()` 注册。
见 [`src/adapters.cpp`](src/adapters.cpp)。

---

## 特性

- **多关键词检索**：空格分隔，AND 语义，例如 `狐表 打印`
- **来源 / 角色 / 时间筛选**：只看某个 Agent、只看自己的提问、限定日期区间
- **命中定位**：打开会话自动滚动到第一条命中消息并高亮
- **三处高亮**：标题、摘要片段、详情正文
- **增量索引**：按「文件 mtime + 大小」跳过未变更文件，1600+ 文件仅 0.4 秒
- **并行解析**：2~8 线程，2GB 会话数据全量建索引约 1 分钟
- **无窗口模式**：`sessionsw.exe` 为 GUI 子系统，双击不弹控制台
- **纯本地**：只读会话文件，不联网、不上传任何数据

---

## 快速开始

### 编译

需要 MinGW-w64 g++ 与 CMake（Windows）。

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

> **中文路径注意**：MinGW 的 ninja/make 无法处理含中文的路径，会报 `Illegal byte sequence`。
> 若项目在中文目录下，用 8.3 短路径构建：
> ```bat
> for %I in ("F:\你的中文目录") do @echo %~sI
> cmake -S F:\短名~1 -B F:\短名~1\build -G Ninja -DCMAKE_BUILD_TYPE=Release
> cmake --build F:\短名~1\build -j 8
> ```

### 运行

**推荐：双击 `启动.bat`**，会出现菜单让你选：

```
   ==========================================
              A g e n t S e s s i o n
   ==========================================

     检索本机所有 AI Agent 的会话记录

     [1]  网页版    浏览器界面，排版完整
     [2]  终端版    不弹窗口，纯键盘操作

     [Q]  退出

  请选择 (1/2/Q):
```

也可以跳过菜单直接启动：

```bat
启动.bat web                       :: 直接开网页版（启动服务 + 打开浏览器）
启动.bat tui                       :: 直接开终端版（TUI）
```

或者直接跑程序：

```bat
build\sessions.exe                 :: 控制台版，默认 http://127.0.0.1:8321
build\sessionsw.exe                :: 无窗口版（GUI 子系统，双击不弹 cmd）
build\sessions.exe --tui           :: 终端界面版（TUI，不启动网页服务）
```

然后打开 <http://127.0.0.1:8321>（`--tui` 模式除外）

> 网页版服务已在运行时，再次启动不会重复拉起，直接打开页面。
> 首次运行会自动扫描全部 Agent 会话并建索引（约 1 分钟），之后启动直接读索引（毫秒级）。

### 桌面快捷方式

把两个入口放到桌面，双击即用：

| 快捷方式 | 等价命令 | 行为 |
|---|---|---|
| `AgentSession 网页版` | `启动.bat web` | 启动服务 + 打开浏览器 |
| `AgentSession 终端版` | `启动.bat tui` | 直接进入 TUI |

重新创建（换了目录时用）：

```powershell
$d = [Environment]::GetFolderPath('Desktop')
$w = New-Object -ComObject WScript.Shell
foreach ($p in @(@('AgentSession 网页版','web'), @('AgentSession 终端版','tui'))) {
    $s = $w.CreateShortcut((Join-Path $d ($p[0] + '.lnk')))
    $s.TargetPath       = 'F:\会话管理器\启动.bat'
    $s.Arguments        = $p[1]
    $s.WorkingDirectory = 'F:\会话管理器'
    $s.Save()
}
```

---

## 两种界面

| 界面 | 启动方式 | 适用场景 |
|---|---|---|
| **Web** | `sessions.exe` / `sessionsw.exe` | 想要完整排版、长对话阅读、多窗口对比 |
| **TUI** | `sessions.exe --tui` | 不想弹窗口、SSH 远程、纯键盘操作 |

TUI 就是在终端里用字符画的界面（像 `vim`、`htop`、`lazygit` 那样）。
不占内存、启动快、全程键盘操作。

### 界面预览

#### 网页版

<table>
<tr>
<td width="50%">
<img src="docs/screenshots/web-search.png" alt="网页版关键词检索">
<br>
<sub><b>关键词检索</b>：命中词黄色高亮，来源/角色/时间三重筛选</sub>
</td>
<td width="50%">
<img src="docs/screenshots/web-detail.png" alt="网页版会话详情">
<br>
<sub><b>会话详情</b>：右侧抽屉展示完整对话，自动滚动到命中位置</sub>
</td>
</tr>
</table>

#### 终端版（TUI）

<table>
<tr>
<td width="50%">
<img src="docs/screenshots/tui-list.png" alt="TUI 最近会话">
<br>
<sub><b>最近会话</b>：来源、角色、标题、时间四列对齐，中文按双宽字符渲染</sub>
</td>
<td width="50%">
<img src="docs/screenshots/tui-detail.png" alt="TUI 会话详情">
<br>
<sub><b>会话详情</b>：按「我 / AI」分段，带时间与模型名，长文自动折行</sub>
</td>
</tr>
</table>

<p align="center">
  <img src="docs/screenshots/tui-search.png" alt="TUI 关键词检索" width="900">
  <br>
  <sub><b>TUI 关键词检索</b>：命中词橙色加粗 + 下划线，标题与正文同时高亮</sub>
</p>

> 所有截图都用 `tools/make_demo_index.py` 生成的**脱敏演示索引**（13 个虚构会话），
> 不含任何真实会话内容或私人路径。
> TUI 截图由 `tools/render_tui_png.py` 从程序真实字节流渲染，非手绘。

### TUI 快捷键

| 按键 | 作用 |
|---|---|
| 直接输入 | 在搜索框输入关键词（实时搜索） |
| `Tab` | 搜索框 ↔ 结果列表 切换焦点 |
| `↑` `↓` / `j` `k` | 上下移动选中项 |
| `PgUp` `PgDn` `Home` `End` | 快速翻页 / 跳到首尾 |
| `Enter` | 打开选中会话详情 |
| `Esc` | 详情返回列表 → 清空关键词 → 退出 |
| `Ctrl+R` | 重建索引 |
| `u` / `a` | 只看我的提问 / 只看 AI 回答 |
| `q` | 退出（焦点在列表时） |

### 参数

| 参数 | 说明 |
|---|---|
| `--port <n>` | HTTP 端口，默认 8321 |
| `--host <addr>` | 监听地址，默认 `127.0.0.1`；局域网用 `0.0.0.0` |
| `--tui` | 终端界面模式（不启动网页服务） |
| `--sync` | 启动前先增量扫描 |
| `--force` | 强制全量重建索引 |
| `--source <id>` | 只处理某个来源 |
| `--help` | 帮助 |

---

## 架构

```
  Agent 会话文件（10 种格式）
        │
        ▼
  ┌──────────────┐   每个 Agent 一个 IAdapter
  │  adapters    │   把异构 jsonl 归一化成 Session / Message
  └──────┬───────┘
         ▼
  ┌──────────────┐   二进制索引 + 增量同步（mtime+size）
  │    store     │   并行解析，原子写盘（.tmp → rename）
  └──────┬───────┘
         ▼
  ┌──────────────┐   手写 HTTP/1.1（WinSock2，多线程）
  │    http      │   JSON API
  └──────┬───────┘
         ▼
  web/index.html     原生 HTML/CSS/JS，无框架
```

### 代码结构

| 文件 | 职责 | 行数 |
|---|---|---|
| `src/adapters.cpp` | 10 个 Agent 格式适配器 | 864 |
| `src/tui.cpp` | 终端界面（TUI） | 800 |
| `src/store.cpp` | 索引存储、增量同步、检索 | 619 |
| `src/util.cpp` | UTF-8 / 时间 / 路径 / 终端宽度 | 700 |
| `src/main.cpp` | 入口、命令行、HTTP 路由 | 520 |
| `src/json.cpp` | 手写 JSON 解析器 | 341 |
| `src/http.cpp` | WinSock2 HTTP 服务器 | 339 |
| `web/index.html` | 前端页面 | 674 |

合计约 3,800 行 C++ + 674 行前端。

### 测试

```bat
:: 终端宽度算法（中文/emoji 双宽字符）
g++ -std=c++17 -o test_width.exe tests/test_width.cpp src/util.cpp -static
test_width.exe

:: TUI 渲染（列表/详情/滚动/窄终端/无结果，含溢出检测）
g++ -std=c++17 -o test_tui.exe tests/test_tui_render.cpp src/tui.cpp src/store.cpp ^
    src/util.cpp src/json.cpp src/adapters.cpp -static -lws2_32
test_tui.exe build/data/sessions.idx
```

TUI 提供 `--snapshot` 自检模式，可把一帧界面渲染成纯文本，便于自动化验证：

```bat
sessions.exe --snapshot 狐表 --snapshot-size 110 30
sessions.exe --snapshot 狐表 --snapshot-ansi          :: 保留颜色码
sessions.exe --snapshot 狐表 --snapshot-detail 0      :: 详情视图
sessions.exe --index demo.idx --snapshot ""           :: 用指定索引
```

### 重新生成文档截图

**TUI 截图**（从程序真实输出渲染）：

```bat
:: 1. 生成脱敏演示索引（13 个虚构会话）
python tools/make_demo_index.py demo.idx

:: 2. 从程序真实输出抓取快照
sessions.exe --index demo.idx --snapshot "" --snapshot-size 118 13 --snapshot-ansi > recent.txt
sessions.exe --index demo.idx --snapshot 数据库 --snapshot-size 118 13 --snapshot-ansi > search.txt
sessions.exe --index demo.idx --snapshot 登录 --snapshot-size 118 22 --snapshot-ansi --snapshot-detail 0 > detail.txt

:: 3. 渲染成 PNG
python tools/render_tui_png.py recent.txt docs/screenshots/tui-list.png
python tools/render_tui_png.py search.txt docs/screenshots/tui-search.png
python tools/render_tui_png.py detail.txt docs/screenshots/tui-detail.png
```

**Web 截图**（用脱敏索引启动，浏览器截图）：

```bat
:: 用演示索引起服务，避免暴露真实会话
build\sessions.exe --index demo.idx --port 8401

:: 浏览器打开 http://127.0.0.1:8401，窗口设为 1400x985
::   首页     -> docs/screenshots/web-home.png
::   搜「接口」-> docs/screenshots/web-search.png
::   点开详情 -> docs/screenshots/web-detail.png
```

TUI 渲染要点：终端里中文占 2 格、ASCII 占 1 格。为严格还原排版，渲染器用
Consolas 20pt（ASCII，11px/格）+ 微软雅黑 22pt（CJK，22px/汉字）双字体混排，
比例精确 2:1。字体缺字形时会自动回退，避免出现豆腐块。

---

## HTTP API

| 接口 | 说明 |
|---|---|
| `GET /` | 前端页面 |
| `GET /api/stats` | 会话数、消息数、来源与项目分布 |
| `GET /api/search?q=&source=&role=&from=&to=&limit=&offset=` | 检索 |
| `GET /api/session?source=<id>&id=<sid>&path=<file>` | 会话详情 |
| `GET /api/sync?force=0\|1` | 触发索引更新 |
| `GET /api/adapters` | 当前可用适配器与根目录 |

```bash
curl "http://127.0.0.1:8321/api/search?q=keyword&limit=5"
```

> 命令行传中文参数时注意编码（`curl` 在 Windows 可能按 GBK 发送）。
> 服务端会对非法 UTF-8 做清洗，但建议直接用网页检索。

---

## 隐私

- **只读**：不修改、不删除任何 Agent 的会话文件
- **不联网**：无遥测、无上传
- **索引是本地文件**：`build/data/sessions.idx`，内含你的对话内容，**已在 `.gitignore` 中排除**
- 默认只监听 `127.0.0.1`；用 `--host 0.0.0.0` 暴露到局域网时无鉴权，请自行评估

---

## 已知限制

- 仅支持 Windows（HTTP 层用 WinSock2，路径用 Win32 API）
- 检索是内存线性扫描，1600 会话 / 5.5 万消息下 < 50ms；数据量再大一个量级需换倒排索引
- 单条消息截断 8000 字节，单会话上限 4000 条
- Codex 的 `.jsonl.zst` 压缩包未解析，只读同名 `.jsonl`
- 部分会话文件只含工具回执、无人类提问，会被判定为「空会话」跳过（正常现象）

---

## 贡献

欢迎提交 PR 添加新的 Agent 适配器。步骤：

1. 在 `src/adapters.cpp` 实现 `IAdapter` 子类
2. 在 `createAdapters()` 里注册（目录不存在会自动跳过）
3. 确保 `parseFile()` 只收录真实的人类提问与 AI 回复，过滤工具回执与系统注入

---

## 发布打包

发布新版本时：

```bat
:: 1. 编译
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8

:: 2. 组装绿色版目录（只含运行必需文件，自动做泄漏检查）
python packaging\make_package.py

:: 3. 压缩
powershell -Command "Compress-Archive -Path 'dist\AgentSession' -DestinationPath 'dist\AgentSession-v1.0.1-win64.zip' -CompressionLevel Optimal -Force"

:: 4. 发布
gh release create v1.0.1 "dist\AgentSession-v1.0.1-win64.zip" --title "v1.0.1" --notes-file dist\RELEASE_NOTES.md
```

`packaging\make_package.py` 会拒绝打包 `.idx`、`.log`、`src/`、`tests/`、`tools/`，
避免把本地索引（内含真实对话）误传上去。

---

## License

[MIT](LICENSE)
