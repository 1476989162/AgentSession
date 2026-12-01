"""
生成用于截图/演示的脱敏索引文件（demo.idx）。

不读取任何真实会话，全部是虚构示例数据，可直接用于开源项目展示。
格式必须与 src/store.cpp 的 saveBinary 一致：
  magic(8) + version(u32=1) + count(u32)
  每个会话: 6 个字符串 + 4 个 i64 + msgCount(u32) + 消息数组
  每条消息: role(u32) + tsMs(i64) + text(str) + model(str)
  字符串 = len(u32) + bytes(utf8)
"""
import struct
import sys
import datetime

MAGIC = b'SBIDX001'
VERSION = 1


def s(v):
    b = v.encode('utf-8')
    return struct.pack('<I', len(b)) + b


def i64(v):
    return struct.pack('<q', v)


def u32(v):
    return struct.pack('<I', v)


def ts(y, mo, d, h, mi, se):
    """本地时间 -> epoch ms（与 C++ localtime 一致，这里按 UTC+8 处理）"""
    dt = datetime.datetime(y, mo, d, h, mi, se)
    return int(dt.timestamp() * 1000)


# ---------------------------------------------------------------------------
# 虚构会话数据（完全脱敏，不含任何真实路径/项目/人名）
# ---------------------------------------------------------------------------
SESSIONS = [
    {
        'sourceId': 'claude', 'sourceName': 'Claude Code',
        'sessionId': 'a1b2c3d4-1111-4aaa-9bbb-000000000001',
        'filePath': 'C:\\Users\\demo\\.claude\\projects\\demo-webapp\\a1b2c3d4.jsonl',
        'title': '重构用户登录流程，把 token 刷新改成静默重试',
        'projectPath': 'C:\\Users\\demo\\projects\\webapp',
        'projectName': 'webapp',
        'start': ts(2026, 11, 28, 10, 12, 5), 'end': ts(2026, 11, 28, 11, 40, 22),
        'messages': [
            (0, ts(2026, 11, 28, 10, 12, 5),
             '登录过期后用户体验很差，每次都要重新登录。帮我看看能不能改成静默刷新 token。'),
            (1, ts(2026, 11, 28, 10, 12, 48),
             '我先看一下当前的鉴权实现。', 'claude-sonnet'),
            (0, ts(2026, 11, 28, 10, 15, 30),
             '对，重点是 401 的时候不要直接跳登录页，先尝试用 refresh token 换新的。'),
            (1, ts(2026, 11, 28, 10, 16, 12),
             '明白。方案是把 401 拦截器改成：先调用 refresh 接口，成功则重放原请求；'
             '失败再清理登录态并跳转。并发请求要做去重，避免同时发起多次刷新。', 'claude-sonnet'),
            (0, ts(2026, 11, 28, 10, 22, 3),
             '并发去重这点很关键，我这边确实遇到过同时刷新把 refresh token 用废的情况。'),
            (1, ts(2026, 11, 28, 10, 23, 40),
             '那就用一个 promise 缓存：第一个 401 触发刷新时把 promise 存起来，'
             '后续 401 直接 await 同一个 promise。刷新完成后清空缓存。', 'claude-sonnet'),
            (0, ts(2026, 11, 28, 11, 38, 10), '改完了，测试通过。谢谢。'),
        ],
    },
    {
        'sourceId': 'codex', 'sourceName': 'Codex',
        'sessionId': 'rollout-2026-11-27T14-05-11-b2c3d4e5',
        'filePath': 'C:\\Users\\demo\\.codex\\sessions\\2026\\11\\27\\rollout-b2c3d4e5.jsonl',
        'title': '把这个 Python 脚本改成支持增量处理，避免每次全量重跑',
        'projectPath': 'C:\\Users\\demo\\projects\\etl-pipeline',
        'projectName': 'etl-pipeline',
        'start': ts(2026, 11, 27, 14, 5, 11), 'end': ts(2026, 11, 27, 15, 20, 45),
        'messages': [
            (0, ts(2026, 11, 27, 14, 5, 11),
             'etl 脚本每次跑全量太慢了，能改成增量吗？只处理新增或变更的数据。'),
            (1, ts(2026, 11, 27, 14, 6, 30),
             '可以。先确认几个点：数据源有没有可靠的 updated_at 字段？'
             '目标表能不能记录上次同步的时间水位？', 'gpt-5'),
            (0, ts(2026, 11, 27, 14, 8, 2),
             'updated_at 有，但历史数据里有些是空的。目标表可以加一个 sync_state 表。'),
            (1, ts(2026, 11, 27, 14, 9, 15),
             '那空 updated_at 的行要单独兜底：首次全量时把它们标记成已处理，'
             '之后增量只按水位拉取。建议水位存成 (last_sync_time, last_id) 复合键，'
             '防止同一秒内的数据被漏掉。', 'gpt-5'),
            (0, ts(2026, 11, 27, 15, 18, 20),
             '复合水位这个思路好，我原来只存时间确实会漏数据。'),
        ],
    },
    {
        'sourceId': 'cursor', 'sourceName': 'Cursor',
        'sessionId': 'c3d4e5f6-2222-4bbb-8ccc-000000000002',
        'filePath': 'C:\\Users\\demo\\.cursor\\projects\\demo-api\\agent-transcripts\\c3d4e5f6.jsonl',
        'title': '数据库查询变慢了，帮我分析这个慢查询',
        'projectPath': 'C:\\Users\\demo\\projects\\api-server',
        'projectName': 'api-server',
        'start': ts(2026, 11, 26, 9, 30, 0), 'end': ts(2026, 11, 26, 10, 12, 30),
        'messages': [
            (0, ts(2026, 11, 26, 9, 30, 0),
             '这个列表接口最近变慢了，数据量到 50 万之后要 3 秒。慢查询日志在这里：\n'
             'SELECT * FROM orders WHERE status = ? ORDER BY created_at DESC LIMIT 20'),
            (1, ts(2026, 11, 26, 9, 31, 20),
             '这个查询有两个问题：一是 status 和 created_at 上没有联合索引，'
             '二是 SELECT * 会回表。建议加 (status, created_at DESC) 联合索引，'
             '并且只取需要的列。', 'gpt-4.1'),
            (0, ts(2026, 11, 26, 9, 45, 10), '加了索引，降到 40ms 了。'),
            (1, ts(2026, 11, 26, 9, 46, 0),
             '很好。注意如果 status 区分度很低（比如只有 3 种值），'
             '联合索引要把区分度高的列放前面，或者用覆盖索引避免回表。', 'gpt-4.1'),
        ],
    },
    {
        'sourceId': 'qoder', 'sourceName': 'Qoder',
        'sessionId': 'd4e5f6a7-3333-4ccc-9ddd-000000000003',
        'filePath': 'C:\\Users\\demo\\.qoder\\projects\\demo-mobile\\d4e5f6a7.jsonl',
        'title': '移动端列表滚动卡顿，帮我定位性能问题',
        'projectPath': 'C:\\Users\\demo\\projects\\mobile-app',
        'projectName': 'mobile-app',
        'start': ts(2026, 11, 25, 16, 20, 0), 'end': ts(2026, 11, 25, 17, 5, 0),
        'messages': [
            (0, ts(2026, 11, 25, 16, 20, 0),
             '列表有一千多条数据，滚动的时候明显掉帧，怎么优化？'),
            (1, ts(2026, 11, 25, 16, 21, 30),
             '先确认是不是全量渲染。如果一次性渲染一千个节点，肯定卡。'
             '建议用虚拟列表，只渲染可视区域加缓冲区的十几条。', 'qwen-max'),
            (0, ts(2026, 11, 25, 16, 25, 0),
             '现在是 v-for 全量渲染。虚拟列表会不会导致滚动跳动？'),
            (1, ts(2026, 11, 25, 16, 26, 40),
             '只要行高固定就能精确计算位置，不会跳。如果行高不固定，'
             '需要做高度预估 + 动态测量，复杂度高一些。建议先把行高统一。', 'qwen-max'),
        ],
    },
    {
        'sourceId': 'workbuddy', 'sourceName': 'WorkBuddy',
        'sessionId': 'e5f6a7b8-4444-4ddd-8eee-000000000004',
        'filePath': 'C:\\Users\\demo\\.workbuddy\\projects\\demo-docs\\e5f6a7b8.jsonl',
        'title': '帮我把这份技术方案整理成评审文档',
        'projectPath': 'C:\\Users\\demo\\projects\\docs',
        'projectName': 'docs',
        'start': ts(2026, 11, 24, 11, 0, 0), 'end': ts(2026, 11, 24, 11, 35, 0),
        'messages': [
            (0, ts(2026, 11, 24, 11, 0, 0),
             '我写了一些零散的笔记，帮我整理成正式的技术评审文档。'
             '重点是背景、方案对比、风险和落地计划。'),
            (1, ts(2026, 11, 24, 11, 2, 10),
             '好的。我会按这个结构组织：\n'
             '1. 背景与目标（要解决什么问题、衡量指标）\n'
             '2. 方案对比（至少两个备选，给出取舍理由）\n'
             '3. 技术细节（数据流、接口、存储）\n'
             '4. 风险与兜底（失败回滚、监控告警）\n'
             '5. 落地计划（分阶段、里程碑）', 'hy4'),
        ],
    },
    {
        'sourceId': 'trae-cn', 'sourceName': 'Trae CN',
        'sessionId': 'session_memory_5f6a7b8c',
        'filePath': 'C:\\Users\\demo\\.trae-cn\\memory\\projects\\demo-cli\\session_memory_5f6a7b8c.jsonl',
        'title': '给命令行工具加一个进度条，支持中断恢复',
        'projectPath': 'C:\\Users\\demo\\projects\\cli-tool',
        'projectName': 'cli-tool',
        'start': ts(2026, 11, 23, 20, 10, 0), 'end': ts(2026, 11, 23, 20, 50, 0),
        'messages': [
            (0, ts(2026, 11, 23, 20, 10, 0),
             '批处理任务跑很久，想加个进度条，而且中断后能继续跑。'),
            (1, ts(2026, 11, 23, 20, 12, 0),
             '进度条可以用 \r 回到行首重绘。中断恢复需要一个 checkpoint 文件，'
             '每处理 N 条就记录已完成的位置，启动时读取并跳过。', 'doubao'),
            (0, ts(2026, 11, 23, 20, 18, 0), 'checkpoint 存什么格式比较好？'),
            (1, ts(2026, 11, 23, 20, 19, 30),
             '简单的 JSON 就行，记录最后处理的 id 和总数。'
             '写入要原子（先写临时文件再 rename），避免中断时写坏。', 'doubao'),
        ],
    },
    {
        'sourceId': 'claude', 'sourceName': 'Claude Code',
        'sessionId': 'f6a7b8c9-5555-4eee-9fff-000000000005',
        'filePath': 'C:\\Users\\demo\\.claude\\projects\\demo-webapp\\f6a7b8c9.jsonl',
        'title': '单元测试覆盖率上不去，帮我找出没覆盖到的分支',
        'projectPath': 'C:\\Users\\demo\\projects\\webapp',
        'projectName': 'webapp',
        'start': ts(2026, 11, 22, 15, 0, 0), 'end': ts(2026, 11, 22, 16, 10, 0),
        'messages': [
            (0, ts(2026, 11, 22, 15, 0, 0),
             '覆盖率只有 62%，但我觉得主要逻辑都测了。帮我看看哪里漏了。'),
            (1, ts(2026, 11, 22, 15, 2, 30),
             '我先看覆盖率报告。通常是错误分支和边界条件没测：\n'
             '- 网络请求失败的 catch 分支\n'
             '- 空数组 / 单元素数组\n'
             '- 可选参数的默认值路径', 'claude-sonnet'),
            (0, ts(2026, 11, 22, 16, 8, 0),
             '确实是错误分支，补了 12 个用例，现在 87% 了。'),
        ],
    },
    {
        'sourceId': 'codex', 'sourceName': 'Codex',
        'sessionId': 'rollout-2026-11-21T09-15-00-a7b8c9d0',
        'filePath': 'C:\\Users\\demo\\.codex\\sessions\\2026\\11\\21\\rollout-a7b8c9d0.jsonl',
        'title': 'Docker 镜像太大了，怎么瘦身',
        'projectPath': 'C:\\Users\\demo\\projects\\api-server',
        'projectName': 'api-server',
        'start': ts(2026, 11, 21, 9, 15, 0), 'end': ts(2026, 11, 21, 10, 0, 0),
        'messages': [
            (0, ts(2026, 11, 21, 9, 15, 0), '镜像 1.8G，部署很慢。有什么瘦身办法？'),
            (1, ts(2026, 11, 21, 9, 16, 40),
             '先看 Dockerfile。常见的几个大头：\n'
             '1. 用了完整的 base 镜像 → 换 alpine 或 slim\n'
             '2. 没做多阶段构建，编译产物和源码都在镜像里\n'
             '3. 没有 .dockerignore，把 node_modules、.git 都打进去了', 'gpt-5'),
            (0, ts(2026, 11, 21, 9, 58, 0), '改成多阶段构建 + alpine，降到 210M 了。'),
        ],
    },
]


def build(path):
    out = bytearray()
    out += MAGIC
    out += u32(VERSION)
    out += u32(len(SESSIONS))

    for sess in SESSIONS:
        msgs = sess['messages']
        out += s(sess['sourceId'])
        out += s(sess['sourceName'])
        out += s(sess['sessionId'])
        out += s(sess['filePath'])
        out += s(sess['title'])
        out += s(sess['projectPath'])
        out += s(sess['projectName'])
        out += i64(sess['start'])
        out += i64(sess['end'])
        out += i64(ts(2026, 11, 28, 12, 0, 0))   # fileMTimeMs
        out += i64(4096)                          # fileSize
        out += u32(len(msgs))
        for role, t, text, *rest in [(m[0], m[1], m[2], *(m[3:4] or [None])) for m in msgs]:
            model = rest[0] if rest and rest[0] else ''
            out += u32(role)
            out += i64(t)
            out += s(text)
            out += s(model)

    with open(path, 'wb') as f:
        f.write(out)
    return len(out), len(SESSIONS), sum(len(x['messages']) for x in SESSIONS)


if __name__ == '__main__':
    dst = sys.argv[1] if len(sys.argv) > 1 else 'demo.idx'
    size, ns, nm = build(dst)
    print('wrote %s: %d bytes, %d sessions, %d messages' % (dst, size, ns, nm))
