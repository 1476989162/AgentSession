"""
组装 AgentSession 发布包。

只打包「解压即用」必需的文件：
  - 启动.bat / 停止服务.bat
  - build/sessions.exe, build/sessionsw.exe
  - build/web/index.html
  - README.txt

绝不打包：
  - build/data/*.idx   （内含用户真实对话内容）
  - 源码、测试、工具、.git
"""
import os
import shutil
import sys

SRC = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(SRC, 'dist', 'AgentSession')
VERSION = 'v1.0.0'

# 要复制的文件：(源相对路径, 目标相对路径)
FILES = [
    ('启动.bat', '启动.bat'),
    ('停止服务.bat', '停止服务.bat'),
    ('build/sessions.exe', 'build/sessions.exe'),
    ('build/sessionsw.exe', 'build/sessionsw.exe'),
    ('build/web/index.html', 'build/web/index.html'),
    ('packaging/README.txt', 'README.txt'),
]

# 明确禁止出现在发布包里的模式
FORBIDDEN = ['.idx', '.log', '.git', 'src/', 'tests/', 'tools/']


def main():
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT, exist_ok=True)

    missing = []
    total = 0
    for src_rel, dst_rel in FILES:
        src = os.path.join(SRC, src_rel.replace('/', os.sep))
        dst = os.path.join(OUT, dst_rel.replace('/', os.sep))
        if not os.path.isfile(src):
            missing.append(src_rel)
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)
        sz = os.path.getsize(dst)
        total += sz
        print('  + %-28s %8.1f KB' % (dst_rel, sz / 1024.0))

    if missing:
        print('\nERROR: missing files:')
        for m in missing:
            print('  -', m)
        return 1

    # 安全检查：确认没有索引/日志/源码混入
    print('\n安全检查:')
    bad = []
    for root, dirs, files in os.walk(OUT):
        for f in files:
            full = os.path.join(root, f)
            rel = os.path.relpath(full, OUT)
            for pat in FORBIDDEN:
                if pat in rel.replace(os.sep, '/'):
                    bad.append(rel)
    if bad:
        print('  FAIL: 发现不应打包的文件:')
        for b in bad:
            print('   -', b)
        return 1
    print('  OK: 无索引/日志/源码泄漏')

    print('\n输出目录: %s' % OUT)
    print('文件数: %d, 总计: %.1f MB' % (len(FILES), total / 1048576.0))
    return 0


if __name__ == '__main__':
    sys.exit(main())
