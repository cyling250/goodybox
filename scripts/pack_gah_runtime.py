#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""pack_gah_runtime.py —— GAH 侧车运行时打包铺设脚本。

用途：
    ISCC 打包安装程序之前，把 gah/ 侧车运行所需文件铺入打包源目录
    （默认 build/Release）的 gah/ 子目录。GoodyBox.iss 只整拷
    build/Release，若不先铺 gah/，净构建/换机打出的安装包侧车起不来
    （src/app/modules/GahModule.cpp 的 gahSourceRoot() 找不到 src/main.ts）。

布局契约（读自 GahModule.cpp，勿凭记忆改）：
    gahSourceRoot() 三级候选，判定条件均为「候选目录下存在 src/main.ts」：
      1) 环境变量 GOODYBOX_GAH_ROOT 覆盖；
      2) <exe目录>/../../gah   —— 开发树（exe 在 build/Release 时=仓库根 gah/）；
      3) <exe目录>/gah         —— 打包位（安装包内 exe 旁的 gah/）。
    gahNodeExe() 三级解析：
      1) 环境变量 GOODYBOX_GAH_NODE 覆盖；
      2) <exe目录>/gah-node/node.exe —— 随包副本（--node 参数铺入此位）；
      3) 系统 PATH 的 node（须 Node >= 24，原生跑 TS）。

用法：
    python scripts/pack_gah_runtime.py                    # 铺入 build/Release/gah/
    python scripts/pack_gah_runtime.py --dry-run          # 只列计划不落盘
    python scripts/pack_gah_runtime.py --node D:\\nodejs  # 同时铺随包 node 运行时
    python scripts/pack_gah_runtime.py --npm-ci           # 联网 npm ci 重装依赖
    python scripts/pack_gah_runtime.py --target <目录>    # 自定义打包源目录

铺入内容（<target>/gah/ 下）：
    src/           侧车 TS 源（含入口 main.ts）
    web/           七栏目网页（含 index.html）
    package.json   模块解析与包元数据
    node_modules/  运行时依赖（默认离线拷现有 gah/node_modules）
可选（<target>/gah-node/ 下）：
    node.exe       --node 指定时铺入；不指定时侧车回退系统 node

依赖：
    仅 Python 标准库（pathlib / shutil / argparse / subprocess / tempfile）。
    --npm-ci 需本机 npm 与网络（走 npm 默认源）。

安全边界：
    只清理并重铺 <target>/gah/（本脚本自管理的唯一子目录），绝不触碰
    <target> 下其他内容；gah-node/ 仅在 --node 时覆盖写入单个 node.exe，
    不做删除。重复运行幂等（清后重铺，结果一致）。
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

# 拷贝时忽略的垃圾文件（跨平台卫生，不影响功能）
IGNORE_PATTERNS = shutil.ignore_patterns("__pycache__", ".DS_Store", "*.pyc")

# 运行所需的最小文件集（相对 gah/ 根）
COPY_ITEMS = ("src", "web", "package.json", "node_modules")

# npm ci 需要 package.json + package-lock.json
NPM_CI_MANIFESTS = ("package.json", "package-lock.json")

# 拷贝后自检的关键文件（相对 <target>/gah/）
SELF_CHECK = (
    ("src/main.ts", "侧车入口"),
    ("web/index.html", "七栏目网页"),
    ("node_modules/@modelcontextprotocol/sdk", "MCP SDK 依赖"),
)


def repo_root() -> Path:
    """仓库根 = 本脚本所在 scripts/ 的上一级（不依赖 cwd）。"""
    return Path(__file__).resolve().parent.parent


def find_node_exe(node_arg: str) -> Path:
    """--node 值可为 node.exe 文件本身或含 node.exe 的目录。"""
    p = Path(node_arg).expanduser()
    if p.is_file():
        if p.name.lower() != "node.exe":
            raise SystemExit(f"[错误] --node 指定了文件但不是 node.exe：{p}")
        return p.resolve()
    if p.is_dir():
        candidate = p / "node.exe"
        if candidate.is_file():
            return candidate.resolve()
        raise SystemExit(f"[错误] --node 目录下未找到 node.exe：{p}")
    raise SystemExit(f"[错误] --node 路径不存在：{p}")


def npm_command() -> str:
    """定位 npm 可执行文件（Windows 下 which 返回 npm.cmd）。"""
    npm = shutil.which("npm")
    if not npm:
        raise SystemExit("[错误] 未找到 npm（--npm-ci 需要本机 npm 与网络）")
    return npm


def npm_ci_node_modules(gah_src: Path) -> Path:
    """在临时目录 npm ci --omit=dev，返回产物 node_modules 路径。调用方负责清理临时目录。"""
    tmp = Path(tempfile.mkdtemp(prefix="pack_gah_npmci_"))
    for manifest in NPM_CI_MANIFESTS:
        src_manifest = gah_src / manifest
        if not src_manifest.is_file():
            shutil.rmtree(tmp, ignore_errors=True)
            raise SystemExit(f"[错误] npm ci 需要 {manifest}，gah/ 下不存在：{src_manifest}")
        shutil.copy2(src_manifest, tmp / manifest)
    cmd = npm_command()
    print(f"[npm ci] 临时目录 {tmp}")
    print("[npm ci] 需要网络（npm 默认源），开始安装生产依赖 --omit=dev ...")
    # 仅在显式 --npm-ci flag 下触网；默认路径（离线拷）完全不经过本函数
    if cmd.lower().endswith((".cmd", ".bat")):
        result = subprocess.run(["cmd.exe", "/c", cmd, "ci", "--omit=dev"], cwd=str(tmp))
    else:
        result = subprocess.run([cmd, "ci", "--omit=dev"], cwd=str(tmp))
    produced = tmp / "node_modules"
    if result.returncode != 0 or not produced.is_dir():
        shutil.rmtree(tmp, ignore_errors=True)
        raise SystemExit(f"[错误] npm ci 失败（exit={result.returncode}），已清理临时目录")
    return produced


def guard_dest(dest_gah: Path, gah_src: Path) -> None:
    """清除范围硬约束：只许动 <target>/gah，且绝不与 gah/ 源树重叠。"""
    if dest_gah.name != "gah":
        raise SystemExit(f"[错误] 清除目标必须是名为 gah 的子目录，得到：{dest_gah}")
    real_dest = dest_gah.resolve()
    real_src = gah_src.resolve()
    if real_dest == real_src or real_dest in real_src.parents or real_src in real_dest.parents:
        raise SystemExit(
            f"[错误] 目标 gah/ 与源 gah/ 重叠，拒绝操作：dest={real_dest} src={real_src}"
        )


def count_files(path: Path) -> int:
    return sum(1 for _ in path.rglob("*") if _.is_file())


def plan_copy(gah_src: Path) -> list[str]:
    """待铺条目摘要（dry-run 与正常路径共用同一份计划）。"""
    lines = []
    for item in COPY_ITEMS:
        src = gah_src / item
        if not src.exists():
            lines.append(f"  [缺] {item}（源 gah/ 下不存在，将导致自检失败）")
        elif src.is_dir():
            lines.append(f"  [目录] {item}/  ({count_files(src)} 个文件)")
        else:
            lines.append(f"  [文件] {item}")
    return lines


def main(argv: list[str] | None = None) -> int:
    root = repo_root()
    parser = argparse.ArgumentParser(
        description="GAH 侧车运行时打包铺设：把 gah/ 运行所需文件铺入打包源目录的 gah/ 子目录"
        "（ISCC 前运行；布局契约见 GahModule.cpp gahSourceRoot()/gahNodeExe()）。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=(
            "示例：\n"
            "  python scripts/pack_gah_runtime.py\n"
            "  python scripts/pack_gah_runtime.py --dry-run\n"
            "  python scripts/pack_gah_runtime.py --node D:\\nodejs\n"
            "  python scripts/pack_gah_runtime.py --npm-ci --target build/Release\n"
        ),
    )
    parser.add_argument(
        "--target",
        default=str(root / "build" / "Release"),
        help="打包源目录（默认 build/Release；gah/ 铺在其下）",
    )
    parser.add_argument(
        "--gah-src",
        default=str(root / "gah"),
        help="gah/ 源根（默认仓库根 gah/）",
    )
    parser.add_argument(
        "--node",
        default=None,
        metavar="NODE_PATH",
        help="随包 node 运行时：node.exe 文件或含 node.exe 的目录，"
        "铺为 <target>/gah-node/node.exe（GahModule.gahNodeExe() 第②级；"
        "不指定时侧车回退系统 PATH 的 node，须 Node >= 24）",
    )
    parser.add_argument(
        "--npm-ci",
        action="store_true",
        help="联网用 npm ci --omit=dev 在临时目录重装生产依赖后拷入"
        "（默认离线拷现有 gah/node_modules，不联网）",
    )
    parser.add_argument(
        "--dry-run", action="store_true", help="只列铺设计划不落盘"
    )
    args = parser.parse_args(argv)

    target = Path(args.target).expanduser().resolve()
    gah_src = Path(args.gah_src).expanduser().resolve()
    dest_gah = target / "gah"

    if not gah_src.is_dir():
        raise SystemExit(f"[错误] gah/ 源根不存在：{gah_src}")
    if not (gah_src / "src" / "main.ts").is_file():
        raise SystemExit(f"[错误] {gah_src}/src/main.ts 不存在——这不是有效的 gah/ 源根")
    guard_dest(dest_gah, gah_src)

    node_src = find_node_exe(args.node) if args.node else None

    print(f"源 gah/     ：{gah_src}")
    print(f"打包源目录  ：{target}")
    print(f"铺设目标    ：{dest_gah}")
    print(f"node 随包   ：{node_src if node_src else '（未指定，侧车用系统 node）'}")
    print(f"依赖来源    ：{'npm ci --omit=dev（联网）' if args.npm_ci else '离线拷现有 gah/node_modules'}")
    print()

    plan = plan_copy(gah_src)
    print("铺设计划（<target>/gah/ 先清后铺）：")
    for line in plan:
        print(line)
    if args.npm_ci:
        print("  [npm ci] package.json + package-lock.json -> 临时目录 npm ci --omit=dev")
    if node_src:
        print(f"  [文件] gah-node/node.exe  <- {node_src}")
    print()

    if args.dry_run:
        print("[dry-run] 未落盘。")
        return 0

    # 1) 先清：只清本脚本自管理的 <target>/gah/
    if dest_gah.exists():
        print(f"[清理] {dest_gah}")
        shutil.rmtree(dest_gah)
    dest_gah.mkdir(parents=True, exist_ok=True)

    # 2) 后铺
    npm_tmp: Path | None = None
    try:
        for item in COPY_ITEMS:
            src = gah_src / item
            if not src.exists():
                raise SystemExit(f"[错误] 源缺失，中止：{src}")
            dst = dest_gah / item
            if src.is_dir():
                if item == "node_modules" and args.npm_ci:
                    npm_tmp = npm_ci_node_modules(gah_src)
                    shutil.copytree(npm_tmp, dst)
                else:
                    shutil.copytree(src, dst, ignore=IGNORE_PATTERNS)
                print(f"[铺] {item}/  ({count_files(dst)} 个文件)")
            else:
                shutil.copy2(src, dst)
                print(f"[铺] {item}")
    finally:
        if npm_tmp is not None:
            shutil.rmtree(npm_tmp, ignore_errors=True)

    # 3) 可选：随包 node 运行时（GahModule.gahNodeExe() 第②级 <exe>/gah-node/node.exe）
    if node_src is not None:
        dest_node_dir = target / "gah-node"
        dest_node_dir.mkdir(parents=True, exist_ok=True)  # 只写入单文件，不做清理
        dest_node = dest_node_dir / "node.exe"
        shutil.copy2(node_src, dest_node)
        print(f"[铺] gah-node/node.exe  <- {node_src}")

    # 4) 自检 + 清单摘要
    print()
    print("自检关键文件：")
    failed = False
    for rel, why in SELF_CHECK:
        p = dest_gah / rel
        ok = p.exists()
        failed |= not ok
        print(f"  [{'OK' if ok else 'MISSING'}] {rel}  # {why}")
    print()
    print("gah/ 顶层清单：")
    for entry in sorted(dest_gah.iterdir()):
        if entry.is_dir():
            print(f"  {entry.name}/  ({count_files(entry)} 个文件)")
        else:
            print(f"  {entry.name}")
    if node_src is not None:
        print(f"  gah-node/node.exe  ({(target / 'gah-node' / 'node.exe').stat().st_size} 字节，位于 gah/ 外)")

    if failed:
        print()
        print("[失败] 自检存在缺失项，安装包侧车将起不来，请检查源 gah/ 后重跑。")
        return 1
    print()
    print(f"[完成] GAH 侧车运行时已铺入 {dest_gah}，可运行 ISCC 打包。")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except SystemExit:
        raise
    except Exception as exc:  # 保留现场，不静默吞错
        print(f"[未预期错误] {type(exc).__name__}: {exc}", file=sys.stderr)
        raise
