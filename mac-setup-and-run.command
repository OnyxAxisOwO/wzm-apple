#!/usr/bin/env bash
# ==============================================================================
# WZM-Apple (macOS Apple Silicon) 傻瓜式一键部署与启动脚本
# ------------------------------------------------------------------------------
# 用法：
#   1) 在访达（Finder）中直接双击本文件；或在终端中运行：
#        ./mac-setup-and-run.command
#   2) 首次运行会自动检测并安装 Homebrew 依赖（llvm / sdl2 / molten-vk 等），
#      然后让你拖入自备的官方 Warzone Mobile 3.10 安装包（.apkm/.apks/.xapk）自动编译。
#   3) 编译完成后，以后每次运行只需 1 秒选画质预设直接开玩！
# ==============================================================================

set -euo pipefail

# 定位仓库目录与输出目录（自动兼容「仓库内 ./out」与「父目录 ../out」两种常见布局）
REPO_DIR="$(cd "$(dirname "$0")" && pwd)"
if [ -d "$REPO_DIR/../out/WZM" ] || [ -d "$REPO_DIR/../out/work" ]; then
  WORK_ROOT="$(cd "$REPO_DIR/.." && pwd)"
else
  WORK_ROOT="$REPO_DIR"
fi
OUT_DIR="$WORK_ROOT/out"
GAME_DIR="$OUT_DIR/WZM"
BUILD_DIR="$OUT_DIR/work/build"
WORK_DIR="$OUT_DIR/work"
LOCAL_TMP="$WORK_ROOT/tmp"

# 彩色输出辅助
C_CYAN='\033[1;36m'
C_GREEN='\033[1;32m'
C_YELLOW='\033[1;33m'
C_RED='\033[1;31m'
C_DIM='\033[2m'
C_RESET='\033[0m'

info()  { printf "${C_CYAN}[信息]${C_RESET} %s\n" "$*"; }
ok()    { printf "${C_GREEN}[完成]${C_RESET} %s\n" "$*"; }
warn()  { printf "${C_YELLOW}[提示]${C_RESET} %s\n" "$*"; }
err()   { printf "${C_RED}[错误]${C_RESET} %s\n" "$*"; }

# 清理拖拽进终端路径时自带的引号、转义空格与首尾空白
clean_path() {
  local raw="$1"
  # 去掉首尾空白
  raw="${raw#"${raw%%[![:space:]]*}"}"
  raw="${raw%"${raw##*[![:space:]]}"}"
  # 去掉包裹的单/双引号
  if [[ "$raw" == \'*\' ]]; then raw="${raw:1:${#raw}-2}"; fi
  if [[ "$raw" == \"*\" ]]; then raw="${raw:1:${#raw}-2}"; fi
  # 还原终端拖拽生成的反斜杠转义空格
  raw="${raw//\\ / }"
  printf '%s' "$raw"
}

# 1. 环境检测（Apple Silicon / Xcode CLT / Homebrew / 必要依赖）
check_env() {
  if [ "$(uname -s)" != "Darwin" ] || [ "$(uname -m)" != "arm64" ]; then
    err "本脚本仅支持 Apple Silicon（M1/M2/M3/M4/M5）macOS ARM64。"
    exit 1
  fi

  # 确保 Homebrew 在 PATH 中（访达双击 .command 时默认 PATH 不含 /opt/homebrew/bin）
  if [ -x /opt/homebrew/bin/brew ]; then
    eval "$(/opt/homebrew/bin/brew shellenv)"
  elif [ -x /usr/local/bin/brew ]; then
    eval "$(/usr/local/bin/brew shellenv)"
  fi

  if ! xcode-select -p >/dev/null 2>&1; then
    warn "未检测到 Xcode Command Line Tools，正在触发系统安装弹窗..."
    xcode-select --install || true
    err "请在系统弹窗安装完成 Xcode Command Line Tools 后，重新运行本脚本。"
    exit 1
  fi

  if ! command -v brew >/dev/null 2>&1; then
    err "未检测到 Homebrew，请先在终端安装 Homebrew："
    printf '  /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"\n'
    exit 1
  fi

  local need_pkgs=()
  for pkg in llvm sdl2 molten-vk vulkan-loader vulkan-headers pkg-config; do
    if ! brew list --versions "$pkg" >/dev/null 2>&1; then
      need_pkgs+=("$pkg")
    fi
  done

  if [ "${#need_pkgs[@]}" -gt 0 ]; then
    warn "缺少以下 Homebrew 依赖：${need_pkgs[*]}"
    read -r -p "是否现在自动执行 brew install ${need_pkgs[*]} ？[Y/n]: " ans
    ans="${ans:-Y}"
    if [[ "$ans" =~ ^[Yy]$ ]]; then
      brew install "${need_pkgs[@]}"
      ok "依赖安装完成。"
    else
      err "缺少必要依赖，无法继续构建或运行。"
      exit 1
    fi
  fi

  # 设置 MoltenVK ICD 路径（防止 Vulkan Loader 找不到 Metal 驱动）
  if [ -z "${VK_ICD_FILENAMES:-}" ]; then
    if [ -f /opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json ]; then
      export VK_ICD_FILENAMES=/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json
    elif [ -f /usr/local/etc/vulkan/icd.d/MoltenVK_icd.json ]; then
      export VK_ICD_FILENAMES=/usr/local/etc/vulkan/icd.d/MoltenVK_icd.json
    fi
  fi
}

# 2. 首次全量构建（输入 .apkm / .apks / .xapk / 解压目录 -> 生成 out/WZM/wzm）
first_time_build() {
  echo ""
  info "未检测到已编译的游戏程序（$GAME_DIR/wzm），进入首次一键构建流程。"
  echo "  请准备你自己的正版《Warzone Mobile 3.10》安卓安装包："
  echo "  支持格式：.apkm / .apks / .xapk / 解压后的 split APK 文件夹"
  echo "  （提示：可直接把文件从访达拖进这个终端窗口，然后按回车）"
  echo ""
  local input_raw=""
  read -r -p "请拖入或输入安装包路径: " input_raw
  local input_path
  input_path="$(clean_path "$input_raw")"

  if [ -z "$input_path" ] || [ ! -e "$input_path" ]; then
    err "找不到路径：$input_path"
    exit 1
  fi

  mkdir -p "$LOCAL_TMP" "$OUT_DIR"
  export TMPDIR="$LOCAL_TMP"

  info "开始解包并静态重编译（首次编译 1063 个生成文件约需数分钟到十几分钟，视 Mac 核心数而定）..."
  python3 "$REPO_DIR/tools/builder.py" "$input_path" --target macos --out "$OUT_DIR"
  ok "首次构建完成！输出目录：$GAME_DIR"
}

# 3. 增量重编译（只重编改动过的 runtime/Lua，不重编 1063 个生成文件，仅需数秒）
incremental_rebuild() {
  if [ ! -f "$WORK_DIR/libgame.so" ] || [ ! -d "$BUILD_DIR/gen" ]; then
    warn "未检测到首次构建缓存（$BUILD_DIR/gen），将改为首次全量构建。"
    first_time_build
    return
  fi

  mkdir -p "$LOCAL_TMP"
  export TMPDIR="$LOCAL_TMP"

  local extra_args=()
  [ -f "$WORK_DIR/libzgslppm.so" ] && extra_args+=(--extra "$WORK_DIR/libzgslppm.so:1")
  [ -f "$WORK_DIR/libvmpc.so" ]    && extra_args+=(--extra "$WORK_DIR/libvmpc.so:2")

  info "正在增量编译（--skip-translate，仅重编已修改文件）..."
  python3 "$REPO_DIR/build.py" \
    --target macos \
    --game "$WORK_DIR/libgame.so" \
    --out "$BUILD_DIR" \
    "${extra_args[@]}" \
    --skip-translate

  cp "$BUILD_DIR/wzm" "$GAME_DIR/wzm"
  chmod +x "$GAME_DIR/wzm"
  ok "增量编译并更新成功：$GAME_DIR/wzm"
}

# 4. 修复移动文件夹后 apk_paths.txt 里的旧路径
fix_apk_paths() {
  local apk_dir="$WORK_DIR/apks"
  if [ ! -d "$apk_dir" ]; then
    err "未找到 APK 解包目录：$apk_dir"
    return 1
  fi
  find "$apk_dir" -maxdepth 2 -name '*.apk' | sort > "$GAME_DIR/apk_paths.txt"
  local cnt
  cnt="$(wc -l < "$GAME_DIR/apk_paths.txt" | tr -d ' ')"
  ok "已重写 $GAME_DIR/apk_paths.txt（共 $cnt 个 APK）。"
}

# 5. 一键补齐官方简体中文 sch 缺失文本分片（约 3.5 MB，并备份至 cdn_cache/parts 防止离线切语言丢失）
fetch_zh_shards() {
  if [ ! -f "$GAME_DIR/abb52c86.decoded" ]; then
    warn "尚未生成内容索引 $GAME_DIR/abb52c86.decoded。"
    warn "请先联网启动游戏进入一次主菜单（游戏会自动下载所需简中分片），或运行："
    echo "  cd \"$GAME_DIR\" && WZM_DUMP_INDEX=exit ./start-wzm.sh"
    return 0
  fi

  info "正在扫描并精准补齐缺失的官方简体中文（sch）纯文本分片（约 3.5 MB）..."
  python3 - "$GAME_DIR" "$WORK_DIR/apks/split_asset_pack.apk" <<'PY'
import hashlib, json, os, sys, urllib.request, zipfile

game_dir, asset_apk = sys.argv[1], sys.argv[2]
idx_path = os.path.join(game_dir, "abb52c86.decoded")
shard_dir = os.path.join(
    game_dir, "fs", "storage", "emulated", "0", "Android", "data",
    "com.activision.callofduty.wzm310x", "files", "shard_cache", "xxh64",
)
parts_dir = os.path.join(game_dir, "cdn_cache", "parts")
os.makedirs(shard_dir, exist_ok=True)
os.makedirs(parts_dir, exist_ok=True)

apk_shards = set()
if os.path.exists(asset_apk):
    with zipfile.ZipFile(asset_apk) as zf:
        for n in zf.namelist():
            if n.startswith("assets/shard/") and n.endswith(".shard"):
                apk_shards.add(os.path.basename(n)[:-6])

data = json.load(open(idx_path, "r", encoding="utf-8", errors="ignore"))
files = data if isinstance(data, list) else data.get("files", [])
sch_shards = []
for f in files:
    if isinstance(f, dict) and f.get("file_lang") == "sch":
        for sh in f.get("shards", []):
            sid = sh.get("shard_id") or sh.get("sha1") or sh.get("id")
            xh = sh.get("xxh64") or sh.get("hash") or sid
            if sid and xh:
                sch_shards.append((sid, xh, sh.get("size", 0)))

missing = []
for sid, xh, sz in sch_shards:
    if sid in apk_shards or xh in apk_shards:
        continue
    p1 = os.path.join(shard_dir, xh)
    p2 = os.path.join(parts_dir, xh)
    if os.path.exists(p1) and os.path.getsize(p1) > 0:
        if not os.path.exists(p2):
            open(p2, "wb").write(open(p1, "rb").read())
        continue
    if os.path.exists(p2) and os.path.getsize(p2) > 0:
        open(p1, "wb").write(open(p2, "rb").read())
        continue
    missing.append((sid, xh, sz))

print(f"sch 总分片: {len(sch_shards)} | 本地已就绪: {len(sch_shards) - len(missing)} | 待下载: {len(missing)}")
ok_cnt = 0
for i, (sid, xh, sz) in enumerate(missing, 1):
    url = f"https://prod.cdni.callofduty.com/wzm/shard_cdn/android/{sid[:2]}/{sid}.shard"
    try:
        req = urllib.request.Request(url, headers={"User-Agent": "WZM-Apple/1.0"})
        blob = urllib.request.urlopen(req, timeout=20).read()
        if hashlib.sha1(blob).hexdigest().lower() != sid.lower():
            print(f"  [{i}/{len(missing)}] 校验失败，跳过 {sid}")
            continue
        open(os.path.join(shard_dir, xh), "wb").write(blob)
        open(os.path.join(parts_dir, xh), "wb").write(blob)
        ok_cnt += 1
        print(f"  [{i}/{len(missing)}] 已下载 {xh} ({len(blob)/1024:.1f} KB)")
    except Exception as e:
        print(f"  [{i}/{len(missing)}] 下载失败 {sid}: {e}")
print(f"完成：新增补齐 {ok_cnt} 个简中分片并备份至 cdn_cache/parts。")
PY
  ok "简体中文资源检查完成。"
}

# 6. 启动游戏（带参数标注与常用快捷键速查）
launch_game() {
  local desc="$1"
  shift

  if [ ! -x "$GAME_DIR/wzm" ]; then
    err "找不到可执行文件：$GAME_DIR/wzm"
    exit 1
  fi

  # 自动检查 apk_paths.txt 是否指向了不存在的旧目录
  if [ -f "$GAME_DIR/apk_paths.txt" ]; then
    local first_apk
    first_apk="$(head -n 1 "$GAME_DIR/apk_paths.txt" || true)"
    if [ -n "$first_apk" ] && [ ! -f "$first_apk" ] && [ -d "$WORK_DIR/apks" ]; then
      warn "检测到 apk_paths.txt 指向旧目录，正在自动修复..."
      fix_apk_paths
    fi
  fi

  echo ""
  printf "${C_GREEN}==============================================================${C_RESET}\n"
  printf "${C_GREEN}  正在启动 Warzone Mobile (Apple Silicon 原生移植版)${C_RESET}\n"
  printf "${C_GREEN}==============================================================${C_RESET}\n"
  echo "  当前模式  : $desc"
  echo "  运行目录  : $GAME_DIR"
  echo "  日志文件  : $GAME_DIR/wzm_log.txt"
  echo "  快捷键    : [F10] 高级图形与语言设置 | [Shift+F12] 开关 FPS 浮层"
  echo "              [F11] 窗口/全屏切换    | [Option/Alt] 局内临时释放鼠标"
  printf "${C_DIM}  提示：关闭游戏窗口即可正常退出；如遇启动加载慢可尝试选项 [5]。${C_RESET}\n"
  printf "${C_GREEN}==============================================================${C_RESET}\n"
  echo ""

  cd "$GAME_DIR"
  export WZM_RUN_SECONDS=100000000
  export WZM_ZONE_SURVIVE=1
  export WZM_NET_BLOCK=codefusion
  export WZM_APP_TASKS=1
  export WZM_NO_EXIT=1
  export WZM_UNKNOWN_CALL=skip
  export WZM_DUMP_INDEX=0
  export WZM_OFFLINE="${WZM_OFFLINE:-0}"
  export WZM_CONSOLE=0

  # 传入本次画质预设环境变量并启动
  env "$@" ./wzm libgame.so > wzm_stdout.txt 2> wzm_log.txt
  local rc=$?
  echo ""
  ok "游戏已退出（退出码：$rc）。如需排查问题请查看：$GAME_DIR/wzm_log.txt"
}

# ==============================================================================
# 主交互菜单
# ==============================================================================
main() {
  clear 2>/dev/null || true
  printf "${C_CYAN}==============================================================${C_RESET}\n"
  printf "${C_CYAN}   WZM-Apple | macOS Apple Silicon 一键部署与启动工具${C_RESET}\n"
  printf "${C_CYAN}==============================================================${C_RESET}\n"
  echo "  仓库路径 : $REPO_DIR"
  echo "  运行目录 : $GAME_DIR"
  echo ""

  check_env

  if [ ! -x "$GAME_DIR/wzm" ]; then
    first_time_build
  fi

  while true; do
    echo ""
    echo "请选择运行预设（直接按回车默认选 [1]）："
    echo "  [1] ★ 推荐默认：2K Retina 清晰窗口（1280x720 -> 2560x1440）+ 自动高刷 + 简体中文 + 右上角 FPS"
    echo "  [2] 轻量高帧：1600x900 标准 1x 窗口 + 自动高刷 + 简体中文 + 右上角 FPS"
    echo "  [3] 极清 3.2K：1600x900 Retina 窗口（实际 3200x1800）+ 自动高刷 + 简体中文"
    echo "  [4] 性能面板：2K Retina 窗口 + 右上角完整监控（FPS / 帧时 / 分辨率 / CPU / 内存 / 柱图）"
    echo "  [5] 快速启动：2K Retina 窗口 + 跳过旧管线缓存（解决缓存 >200MB 时启动卡顿，约 25 秒进主菜单）"
    echo "  [6] 英文模式：2K Retina 窗口 + 强制英文界面（WZM_LANG=en）"
    echo "  ------------------------------------------------------------"
    echo "  [7] 仅增量重新编译（拉取新代码后秒级更新 wzm，不重编生成代码）"
    echo "  [8] 一键补齐官方简体中文文本分片（约 3.5 MB，防止离线切中文缺字）"
    echo "  [9] 修复 apk_paths.txt 路径（移动文件夹后使用）"
    echo "  [0] 退出"
    echo ""
    read -r -p "请输入编号 [1]: " choice
    choice="${choice:-1}"

    case "$choice" in
      1)
        launch_game "2K HiDPI (2560x1440) | 自动高刷 | 简中 | 精简 FPS" \
          WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr
        ;;
      2)
        launch_game "1600x900 1x | 自动高刷 | 简中 | 精简 FPS" \
          WZM_WIDTH=1600 WZM_HEIGHT=900 WZM_HIDPI=0 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr
        ;;
      3)
        launch_game "3.2K HiDPI (3200x1800) | 自动高刷 | 简中 | 精简 FPS" \
          WZM_WIDTH=1600 WZM_HEIGHT=900 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr
        ;;
      4)
        launch_game "2K HiDPI (2560x1440) | 完整性能监控面板（含 60 帧柱图）" \
          WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=2 WZM_OVERLAY_POS=tr
        ;;
      5)
        launch_game "2K HiDPI (2560x1440) | 跳过旧管线缓存快速启动" \
          WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr WZM_SKIP_GAME_PCACHE=1
        ;;
      6)
        launch_game "2K HiDPI (2560x1440) | 英文界面 (WZM_LANG=en)" \
          WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr WZM_LANG=en
        ;;
      7)
        incremental_rebuild
        ;;
      8)
        fetch_zh_shards
        ;;
      9)
        fix_apk_paths
        ;;
      0)
        echo "已退出。"
        exit 0
        ;;
      *)
        warn "无效编号：$choice，请输入 0–9。"
        ;;
    esac
  done
}

main "$@"
