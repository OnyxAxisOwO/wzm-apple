#!/usr/bin/env bash
# ==============================================================================
# 战区手游 Mac 启动器 —— 点我运行.command
# ------------------------------------------------------------------------------
# 给 Mac 小白准备的图形化一键启动器（无需敲命令）：
#   1) 访达里直接双击本文件，会弹出原生 Mac 图形菜单窗口；
#   2) 第一次用：自动帮你装好依赖，再点一下选你的安卓安装包即可自动编译；
#   3) 以后每次：双击本文件 → 点「开始游戏」直接开玩！
# ==============================================================================

set -euo pipefail

# 自动识别项目目录与游戏输出目录（兼容 ./out 和 ../out）
REPO_DIR="$(cd "$(dirname "$0")" && pwd)"
if [ -d "$REPO_DIR/../out/WZM" ] || [ -d "$REPO_DIR/../out/work" ]; then
  WORK_ROOT="$(cd "$REPO_DIR/.." && pwd)"
else
  WORK_ROOT="$REPO_DIR"
fi
OUT_DIR="$WORK_ROOT/out"
GAME_DIR="$OUT_DIR/WZM"
WORK_DIR="$OUT_DIR/work"
BUILD_DIR="$WORK_DIR/build"
LOCAL_TMP="$WORK_ROOT/tmp"

APP_TITLE="战区手游 Mac 启动器"

# ------------------------------------------------------------------------------
# 原生 macOS 图形弹窗封装（基于系统自带 osascript，无需安装任何额外 UI 库）
# ------------------------------------------------------------------------------
has_gui() {
  [ -z "${SSH_CONNECTION:-}" ] && command -v osascript >/dev/null 2>&1
}

ui_alert() {
  local title="$1"
  local msg="$2"
  echo "[$title] $msg"
  if has_gui; then
    osascript - "$title" "$msg" <<'APPLESCRIPT' >/dev/null 2>&1 || true
on run argv
  set t to item 1 of argv
  set m to item 2 of argv
  display dialog m with title t buttons {"知道了"} default button "知道了"
end run
APPLESCRIPT
  fi
}

ui_confirm() {
  local title="$1"
  local msg="$2"
  local yes_btn="${3:-好的，继续}"
  local no_btn="${4:-取消}"
  if has_gui; then
    local out
    out="$(osascript - "$title" "$msg" "$yes_btn" "$no_btn" <<'APPLESCRIPT' 2>/dev/null || true
on run argv
  set t to item 1 of argv
  set m to item 2 of argv
  set y to item 3 of argv
  set n to item 4 of argv
  try
    set r to button returned of (display dialog m with title t buttons {n, y} default button y cancel button n)
    return r
  on error
    return ""
  end try
end run
APPLESCRIPT
)"
    [ "$out" = "$yes_btn" ]
    return $?
  else
    read -r -p "$msg [Y/n]: " ans
    ans="${ans:-Y}"
    [[ "$ans" =~ ^[Yy]$ ]]
    return $?
  fi
}

ui_pick_list() {
  local title="$1"
  local prompt="$2"
  local default_item="$3"
  shift 3
  if has_gui; then
    osascript - "$title" "$prompt" "$default_item" "$@" <<'APPLESCRIPT' 2>/dev/null || true
on run argv
  set t to item 1 of argv
  set p to item 2 of argv
  set d to item 3 of argv
  set opts to items 4 thru -1 of argv
  try
    set picked to choose from list opts with title t with prompt p default items {d} OK button name "确定" cancel button name "返回"
    if picked is false then return ""
    return item 1 of picked
  on error
    return ""
  end try
end run
APPLESCRIPT
  else
    echo "" >&2
    echo "=== $title ===" >&2
    echo "$prompt" >&2
    local i=1
    for item in "$@"; do
      echo "  [$i] $item" >&2
      i=$((i + 1))
    done
    local idx=""
    read -r -p "输入序号（直接回车选第 1 项，0 返回）: " idx
    idx="${idx:-1}"
    if [ "$idx" = "0" ]; then return 0; fi
    local cur=1
    for item in "$@"; do
      if [ "$cur" = "$idx" ]; then
        printf '%s' "$item"
        return 0
      fi
      cur=$((cur + 1))
    done
  fi
}

ui_choose_package() {
  if has_gui; then
    local mode
    mode="$(osascript - "$APP_TITLE" <<'APPLESCRIPT' 2>/dev/null || true
on run argv
  set t to item 1 of argv
  try
    set b to button returned of (display dialog "还没编译过游戏！请选择你的《Warzone Mobile 3.10》安卓安装包：\n\n• 如果是单个文件（.apkm / .apks / .xapk），点「选安装包文件」\n• 如果已经解压成一堆 .apk 文件夹，点「选文件夹」" with title t buttons {"取消", "选文件夹", "选安装包文件"} default button "选安装包文件" cancel button "取消")
    return b
  on error
    return ""
  end try
end run
APPLESCRIPT
)"
    if [ "$mode" = "选安装包文件" ]; then
      osascript <<'APPLESCRIPT' 2>/dev/null || true
try
  set f to choose file with prompt "请选择 Warzone Mobile 3.10 安卓安装包（.apkm / .apks / .xapk）"
  return POSIX path of f
on error
  return ""
end try
APPLESCRIPT
    elif [ "$mode" = "选文件夹" ]; then
      osascript <<'APPLESCRIPT' 2>/dev/null || true
try
  set d to choose folder with prompt "请选择解压后的 APK 文件夹"
  return POSIX path of d
on error
  return ""
end try
APPLESCRIPT
    fi
  else
    local raw=""
    read -r -p "请拖入安装包路径（.apkm/.apks/.xapk 或文件夹）后回车: " raw
    raw="${raw#"${raw%%[![:space:]]*}"}"
    raw="${raw%"${raw##*[![:space:]]}"}"
    if [[ "$raw" == \'*\' ]]; then raw="${raw:1:${#raw}-2}"; fi
    if [[ "$raw" == \"*\" ]]; then raw="${raw:1:${#raw}-2}"; fi
    raw="${raw//\\ / }"
    printf '%s' "$raw"
  fi
}

# ------------------------------------------------------------------------------
# 1. 环境自检（自动补装缺失的 Homebrew 依赖）
# ------------------------------------------------------------------------------
check_env() {
  if [ "$(uname -s)" != "Darwin" ] || [ "$(uname -m)" != "arm64" ]; then
    ui_alert "$APP_TITLE" "只支持 Apple Silicon（M1 / M2 / M3 / M4 / M5）芯片的 Mac 哦，老款 Intel Mac 无法运行。"
    exit 1
  fi

  # 双击 .command 时自动把 Homebrew 加入 PATH
  if [ -x /opt/homebrew/bin/brew ]; then
    eval "$(/opt/homebrew/bin/brew shellenv)"
  elif [ -x /usr/local/bin/brew ]; then
    eval "$(/usr/local/bin/brew shellenv)"
  fi

  if ! xcode-select -p >/dev/null 2>&1; then
    xcode-select --install >/dev/null 2>&1 || true
    ui_alert "$APP_TITLE" "你的 Mac 还没装苹果命令行工具，刚刚已经帮你弹出系统安装窗口了。\n\n请点「安装」等它装完，再重新双击「点我运行.command」即可！"
    exit 1
  fi

  if ! command -v brew >/dev/null 2>&1; then
    ui_alert "$APP_TITLE" "还没安装 Homebrew（Mac 必备软件工具）。\n\n请打开终端粘贴下面这行安装完后再回来双击本文件：\n/bin/bash -c \"\$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\""
    exit 1
  fi

  local need_pkgs=()
  for pkg in llvm sdl2 molten-vk vulkan-loader vulkan-headers pkg-config; do
    if ! brew list --versions "$pkg" >/dev/null 2>&1; then
      need_pkgs+=("$pkg")
    fi
  done

  if [ "${#need_pkgs[@]}" -gt 0 ]; then
    if ui_confirm "$APP_TITLE" "还需要装几个运行必需的组件：\n${need_pkgs[*]}\n\n点「自动安装」后会在黑框里自动下载安装（只需要这一次）。" "自动安装" "取消"; then
      echo "==> 正在安装依赖：${need_pkgs[*]} ..."
      brew install "${need_pkgs[@]}"
      echo "==> 依赖全部安装完成！"
    else
      exit 0
    fi
  fi

  if [ -z "${VK_ICD_FILENAMES:-}" ]; then
    if [ -f /opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json ]; then
      export VK_ICD_FILENAMES=/opt/homebrew/etc/vulkan/icd.d/MoltenVK_icd.json
    elif [ -f /usr/local/etc/vulkan/icd.d/MoltenVK_icd.json ]; then
      export VK_ICD_FILENAMES=/usr/local/etc/vulkan/icd.d/MoltenVK_icd.json
    fi
  fi
}

# ------------------------------------------------------------------------------
# 2. 首次选包编译
# ------------------------------------------------------------------------------
first_time_build() {
  local pkg_path
  pkg_path="$(ui_choose_package)"
  if [ -z "$pkg_path" ] || [ ! -e "$pkg_path" ]; then
    return 1
  fi

  mkdir -p "$LOCAL_TMP" "$OUT_DIR"
  export TMPDIR="$LOCAL_TMP"

  echo ""
  echo "=============================================================="
  echo "  正在把安卓安装包编译成 Mac 原生游戏（首次约需 5–15 分钟）"
  echo "  安装包：$pkg_path"
  echo "  编译期间请不要关闭本窗口，泡杯茶稍等一下就好！"
  echo "=============================================================="
  echo ""

  python3 "$REPO_DIR/tools/builder.py" "$pkg_path" --target macos --out "$OUT_DIR"
  ui_alert "$APP_TITLE" "太棒了，编译完成！以后每次双击直接 1 秒开玩，不用再等编译了。"
  return 0
}

# ------------------------------------------------------------------------------
# 3. 增量快速重编（更新代码后仅需几秒）
# ------------------------------------------------------------------------------
incremental_rebuild() {
  if [ ! -f "$WORK_DIR/libgame.so" ] || [ ! -d "$BUILD_DIR/gen" ]; then
    first_time_build
    return
  fi

  mkdir -p "$LOCAL_TMP"
  export TMPDIR="$LOCAL_TMP"

  local extra_args=()
  [ -f "$WORK_DIR/libzgslppm.so" ] && extra_args+=(--extra "$WORK_DIR/libzgslppm.so:1")
  [ -f "$WORK_DIR/libvmpc.so" ]    && extra_args+=(--extra "$WORK_DIR/libvmpc.so:2")

  echo "==> 正在快速增量重编（不重编 1063 个旧文件，大约 10 秒）..."
  python3 "$REPO_DIR/build.py" \
    --target macos \
    --game "$WORK_DIR/libgame.so" \
    --out "$BUILD_DIR" \
    "${extra_args[@]}" \
    --skip-translate

  cp "$BUILD_DIR/wzm" "$GAME_DIR/wzm"
  chmod +x "$GAME_DIR/wzm"
  ui_alert "$APP_TITLE" "更新编译完成！现在可以点「开始游戏」了。"
}

# ------------------------------------------------------------------------------
# 4. 修复移动文件夹后 apk_paths.txt 里的旧路径
# ------------------------------------------------------------------------------
fix_apk_paths() {
  local quiet="${1:-0}"
  local apk_dir="$WORK_DIR/apks"
  if [ ! -d "$apk_dir" ]; then
    [ "$quiet" = "0" ] && ui_alert "$APP_TITLE" "找不到解包目录（$apk_dir），请先执行首次安装。"
    return 1
  fi
  find "$apk_dir" -maxdepth 2 -name '*.apk' | sort > "$GAME_DIR/apk_paths.txt"
  local cnt
  cnt="$(wc -l < "$GAME_DIR/apk_paths.txt" | tr -d ' ')"
  echo "==> 已修复 apk_paths.txt（共 $cnt 个资源包）"
  [ "$quiet" = "0" ] && ui_alert "$APP_TITLE" "路径已自动修好（已登记 $cnt 个资源包），可以正常进游戏了！"
}

# ------------------------------------------------------------------------------
# 5. 一键补齐官方简体中文文本分片（约 3.5 MB）
# ------------------------------------------------------------------------------
fetch_zh_shards() {
  if [ ! -f "$GAME_DIR/abb52c86.decoded" ]; then
    ui_alert "$APP_TITLE" "请先点「开始游戏」联网进一次主菜单，生成索引后再点这个功能就能补齐离线中文包啦！"
    return 0
  fi

  echo "==> 正在检查并下载缺失的官方简体中文分片（最多约 3.5 MB）..."
  local summary
  summary="$(python3 - "$GAME_DIR" "$WORK_DIR/apks/split_asset_pack.apk" <<'PY'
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
                sch_shards.append((sid, xh))

missing = []
for sid, xh in sch_shards:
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
    missing.append((sid, xh))

ok_cnt, fail_cnt = 0, 0
for sid, xh in missing:
    url = f"https://prod.cdni.callofduty.com/wzm/shard_cdn/android/{sid[:2]}/{sid}.shard"
    try:
        req = urllib.request.Request(url, headers={"User-Agent": "WZM-Apple/1.0"})
        blob = urllib.request.urlopen(req, timeout=20).read()
        if hashlib.sha1(blob).hexdigest().lower() != sid.lower():
            fail_cnt += 1
            continue
        open(os.path.join(shard_dir, xh), "wb").write(blob)
        open(os.path.join(parts_dir, xh), "wb").write(blob)
        ok_cnt += 1
    except Exception:
        fail_cnt += 1

print(f"简体中文分片共 {len(sch_shards)} 个：本次新补齐 {ok_cnt} 个，失败 {fail_cnt} 个，全部已备份，断网也能正常显示中文！")
PY
)"
  echo "==> $summary"
  ui_alert "$APP_TITLE" "$summary"
}

# ------------------------------------------------------------------------------
# 6. 启动游戏
# ------------------------------------------------------------------------------
launch_game() {
  local mode_name="$1"
  shift

  if [ ! -x "$GAME_DIR/wzm" ]; then
    if ! first_time_build; then
      return 0
    fi
  fi

  # 自动检测并静默修复移动目录后的 apk_paths.txt
  if [ -f "$GAME_DIR/apk_paths.txt" ]; then
    local first_apk
    first_apk="$(head -n 1 "$GAME_DIR/apk_paths.txt" || true)"
    if [ -n "$first_apk" ] && [ ! -f "$first_apk" ] && [ -d "$WORK_DIR/apks" ]; then
      fix_apk_paths 1 || true
    fi
  fi

  echo ""
  echo "=============================================================="
  echo "  正在启动《战区手游》：$mode_name"
  echo "  快捷键：[F10] 调画质与语言 | [Shift+F12] 开关右上角 FPS"
  echo "          [F11] 窗口/全屏    | [Option] 对局中临时显示鼠标"
  echo "  直接关闭游戏窗口即可退出，日志保存在：$GAME_DIR/wzm_log.txt"
  echo "=============================================================="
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

  env "$@" ./wzm libgame.so > wzm_stdout.txt 2> wzm_log.txt
  local rc=$?
  echo "==> 游戏已退出（退出码：$rc）。"
}

# ------------------------------------------------------------------------------
# 7. 图形化主菜单循环
# ------------------------------------------------------------------------------
pick_quality_and_run() {
  local o1="推荐：2K 超清窗口（画质最均衡，默认）"
  local o2="流畅：普通高清窗口（适合 M1/M2 Air，更省电）"
  local o3="极致：3.2K 极清窗口（适合 Max 芯片 + 4K 屏）"
  local o4="性能监控：2K 窗口 + 显示 CPU / 内存 / 帧率曲线"
  local o5="快速进游戏：跳过旧缓存（如果启动黑屏等很久就选这个）"
  local o6="英文版：2K 窗口 + 英文界面"

  local picked
  picked="$(ui_pick_list "$APP_TITLE" "选一个最适合你电脑的画质：" "$o1" "$o1" "$o2" "$o3" "$o4" "$o5" "$o6")"
  case "$picked" in
    "$o1")
      launch_game "2K 超清窗口（推荐）" \
        WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr
      ;;
    "$o2")
      launch_game "普通高清窗口（1600x900 流畅）" \
        WZM_WIDTH=1600 WZM_HEIGHT=900 WZM_HIDPI=0 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr
      ;;
    "$o3")
      launch_game "3.2K 极清窗口（3200x1800）" \
        WZM_WIDTH=1600 WZM_HEIGHT=900 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr
      ;;
    "$o4")
      launch_game "2K 窗口 + 完整性能监控面板" \
        WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=2 WZM_OVERLAY_POS=tr
      ;;
    "$o5")
      launch_game "2K 窗口 + 跳过旧缓存快速启动" \
        WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr WZM_SKIP_GAME_PCACHE=1
      ;;
    "$o6")
      launch_game "2K 窗口（英文界面）" \
        WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr WZM_LANG=en
      ;;
  esac
}

pick_more_tools() {
  local t1="补齐简体中文包（约 3.5 MB，断网也能全中文）"
  local t2="更新代码后快速重编（约 10 秒）"
  local t3="修复移动文件夹后的路径问题"
  local t4="打开运行日志（排查问题用）"
  local t5="重新选择安装包编译"

  local picked
  picked="$(ui_pick_list "$APP_TITLE" "请选择需要的辅助功能：" "$t1" "$t1" "$t2" "$t3" "$t4" "$t5")"
  case "$picked" in
    "$t1") fetch_zh_shards ;;
    "$t2") incremental_rebuild ;;
    "$t3") fix_apk_paths 0 ;;
    "$t4")
      if [ -f "$GAME_DIR/wzm_log.txt" ]; then
        open "$GAME_DIR/wzm_log.txt"
      else
        ui_alert "$APP_TITLE" "还没有生成日志文件，请先运行一次游戏。"
      fi
      ;;
    "$t5") first_time_build || true ;;
  esac
}

main() {
  check_env

  # 第一次运行且尚未编译游戏：直接引导选安装包
  if [ ! -x "$GAME_DIR/wzm" ]; then
    if ! first_time_build; then
      exit 0
    fi
  fi

  if has_gui; then
    while true; do
      local btn
      btn="$(osascript - "$APP_TITLE" <<'APPLESCRIPT' 2>/dev/null || true
on run argv
  set t to item 1 of argv
  try
    set msg to "直接点「开始游戏」就能玩（默认 2K 超清窗口 + 简体中文 + 高帧率 + 右上角 FPS）：\n\n常用按键：\n• F10：调画质 / 切中英文\n• Shift + F12：开关右上角 FPS\n• Option (Alt)：局内按住临时显示鼠标"
    set b to button returned of (display dialog msg with title t buttons {"更多功能...", "选画质启动", "开始游戏"} default button "开始游戏")
    return b
  on error
    return ""
  end try
end run
APPLESCRIPT
)"
      case "$btn" in
        "开始游戏")
          launch_game "2K 超清窗口（推荐默认）" \
            WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_RENDER_SCALE=100 WZM_FPS_LIMIT=auto WZM_OVERLAY=1 WZM_OVERLAY_MODE=1 WZM_OVERLAY_POS=tr
          exit 0
          ;;
        "选画质启动")
          pick_quality_and_run
          ;;
        "更多功能...")
          pick_more_tools
          ;;
        *)
          exit 0
          ;;
      esac
    done
  else
    # 无图形界面（例如 SSH）时自动走终端菜单
    pick_quality_and_run
  fi
}

main "$@"
