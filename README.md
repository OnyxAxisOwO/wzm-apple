# 🍎 WZM-Apple — 傻瓜式 Mac 玩《战区手游》教程

> **一句话看懂**：在 **M1 / M2 / M3 / M4 / M5 芯片的 Mac** 上直接原生运行《Call of Duty: Warzone Mobile 3.10》——不装虚拟机、不装模拟器，支持 **2K / 3.2K 超清、高帧率（最高 190 FPS）、全简体中文、右上角实时 FPS 显示**，双击 **`点我运行.command`** 弹出图形界面直接开玩！

> [!IMPORTANT]
> **声明**：本仓库**不包含游戏安装包、APK 或任何游戏素材**，仅提供开源的编译与 Mac/iOS 运行适配代码。你需要自己准备正版《Warzone Mobile 3.10》安卓包（`.apkm` / `.apks` / `.xapk`）在自己电脑上编译运行。

---

## 第一步：确认你的 Mac 满足这 3 条

1. **苹果芯片 Mac**：M1 / M2 / M3 / M4 / M5 都行（老款 Intel 芯片不行）。
2. **硬盘剩 15 GB 以上空间**。
3. **自备安卓安装包**：把你自己的《Warzone Mobile 3.10》安装包（`.apkm` / `.apks` / `.xapk` 或解压后的 APK 文件夹）放到桌面上，待会儿直接用鼠标点选。

---

## 第二步：装好 Mac 基础工具（装过直接跳过）

> **不知道“终端”在哪？** 同时按键盘 **`Command (⌘) + 空格`**，打 **`终端`** 回车就打开了。

1. **装苹果编译工具**：在终端里粘贴下面这行按回车，弹出系统窗口就点“安装”（如果提示已经装过就不用管）：
   ```sh
   xcode-select --install
   ```
2. **装 Homebrew**（输 `brew -v` 如果有版本号就跳过）：粘贴下面这行按回车（**输入开机密码时屏幕不显示星号，输完直接按回车就行**）：
   ```sh
   /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
   ```

---

## 第三步：下载代码，双击 `点我运行.command`！

1. 点击本页面右上角绿色 **`<> Code` → `Download ZIP`** 下载并解压（或者在终端里执行 `git clone https://github.com/OnyxAxisOwO/wzm-apple.git`）。
2. 打开解压后的文件夹，**直接双击 `点我运行.command`**！

> 💡 **如果 Mac 弹窗说“无法验证开发者 / 打不开”**：  
> 对着 `点我运行.command` **右键 → 打开 → 再点一次打开** 就行！  
> （或者在终端进入该文件夹粘贴一行：`xattr -dr com.apple.quarantine ./点我运行.command; chmod +x ./点我运行.command && ./点我运行.command`）

### 弹窗出来后，跟着点 3 下就能玩：
1. **自动装环境**：如果缺运行组件，弹窗会问你是否自动安装 → 点 **「自动安装」** 等它装完。
2. **选安装包（仅第一次）**：弹出文件选择窗口 → 点选你桌面上的 **`.apkm` / `.apks` / `.xapk`** → 泡杯茶等 **5–15 分钟** 编译完成（**以后再玩永远不用等，1 秒直开！**）。
3. **开始游戏**：弹出图形启动器，直接点蓝色的 **「开始游戏」** 就弹出游戏窗口开玩了！

---

## 怎么选画质？（启动器里点「选画质启动」）

- **M1 / M2 / M3 基础版（Air / 入门 Pro）**：选 **「流畅：普通高清窗口」**（`1600×900`，帧率更稳）
- **M1 / M2 / M3 / M4 / M5 Pro / Max（推荐）**：直接点 **「开始游戏」**（默认 **2K 超清 `2560×1440`** + 高帧率 + 全中文 + 右上角 FPS）
- **Max 芯片 + 4K 屏**：选 **「极致：3.2K 极清窗口」**（`3200×1800`）
- **想看 CPU / 内存 / 帧率曲线**：选 **「性能监控」**

---

## 进游戏后只需要记这 4 个键

| 按键 | 干嘛用的 |
|---|---|
| **`F10`** | 打开设置菜单（随时调画质、帧率上限、切换中文/英文） |
| **`Shift + F12`** | 显示 / 隐藏右上角的实时 FPS 帧率 |
| **`F11`** | 窗口 / 全屏切换 |
| **`Option`（`Alt`）** | 对局中按住可临时唤出鼠标点地图/按钮 |

> 🇨🇳 **断网也能全中文的小技巧**：先正常进一次游戏主菜单，下次在启动器里点 **「更多功能...」→「补齐简体中文包」**（只需下载 3.5 MB），以后完全断网也能显示全套官方简体中文！

---

## 遇到小问题怎么办？（全都做成按钮了）

- **玩几局后下次开游戏黑屏等很久** → 点 **「选画质启动」→「快速进游戏：跳过旧缓存」**（约 25 秒秒进，不删存档）。
- **挪动过文件夹后提示找不到文件** → 点 **「更多功能...」→「修复移动文件夹后的路径问题」** 一键修好。
- **拉了新代码想更新游戏** → 点 **「更多功能...」→「更新代码后快速重编」**（只编改动部分，约 10 秒完成）。
- **闪退或想看报错** → 点 **「更多功能...」→「打开运行日志」** 直接打开 `wzm_log.txt`。

---

<details>
<summary>🔧 <b>开发者 / 进阶参数折叠区（全部环境变量、手动命令、iOS 实验目标、上游技术文档）</b></summary>

### 本版相比原版专门为 Apple Silicon 修复与增强的内容
- **色彩修复**：`VSwap` 硬件 1:1 `RGBA(37) -> BGRA(44)` 转换，彻底根治全屏 R↔B 偏色。
- **防闪烁 & 0 失败管线**：自动修正顶点格式失配（`81 -> 79`、`58 -> 64` + `.zyxw`）并自愈 MoltenVK 1.4.2 缓存投毒（失败管线 `337 → 0`）；macOS 默认开启 `shadow_compare_fix` / `depth24_emulation` / `linear_depth32` 消除暗斑。
- **高刷与防卡死**：自动匹配显示器刷新率并默认保持 Metal FIFO（防饿死 `WindowServer`），`sched_yield()` 消除千万级 `nanosleep(0)` 内核陷阱，拆锁消除渲染线程争抢，异步化 60s 缓存保存。
- **零冲突 FPS 浮层**：游戏内 LUI 原生绘制，点击完全穿透，支持精简/完整双模式。
- **双层全简中**：原生 `sch_*`（18.8 MB 简中 CJK 字库）+ 独立 `recomp_lab/wzmLocaleZh.lua` 词典，中英文无损双向切换。

### 全部环境变量速查（在 `out/WZM/` 下运行 `./start-wzm.sh` 时可传入）
| 环境变量 | macOS 默认 | 说明 |
|---|---|---|
| `WZM_WIDTH` / `WZM_HEIGHT` | `1600` / `900` | 逻辑窗口尺寸（自动适配桌面可用工作区） |
| `WZM_WINDOW_MODE` | `windowed` | `windowed`（窗口）/ `borderless`（无边框全屏） |
| `WZM_HIDPI` | `0` | `1` 开启 2× Retina（如 `1280×720 → 2560×1440`） |
| `WZM_RENDER_SCALE` | `100` | 内部渲染倍率 `25..100`（`0` 恢复原版低分预设） |
| `WZM_FPS_LIMIT` | `auto` | `auto`（自动匹配显示器刷新率 `60..240`）/ `20..1000` / `0`（原版 30/60） |
| `WZM_VSYNC` | `1` | `1` = Metal FIFO（推荐）；`0` = IMMEDIATE（带防饿死上限） |
| `WZM_OVERLAY` / `WZM_OVERLAY_MODE` / `WZM_OVERLAY_POS` | `1` / `1` / `1` | FPS 浮层开关 / `1`精简 `2`完整 / `0`左上 `1`右上 `2`左下 `3`右下 |
| `WZM_LANG` | `auto` | `auto`（跟随系统）/ `zh`（简体中文）/ `en`（英文） |
| `WZM_SKIP_GAME_PCACHE` | `0` | `1` 跳过读取膨胀的 `pipeline_cache.psob` 加速启动 |
| `WZM_OFFLINE` | `0` | `1` 纯离线模式 |
| `WZM_HITCH` | `0` | `1` 开启慢帧诊断日志（`WZM_HITCH_MS` 调阈值） |

### 手动构建 / 秒级增量编译命令
```sh
# 安装依赖
brew install llvm sdl2 molten-vk vulkan-loader vulkan-headers pkg-config

# 首次全量编译
mkdir -p ./tmp ./out
export TMPDIR="$(pwd)/tmp"
python3 tools/builder.py /path/to/WarzoneMobile_3.10.apkm --target macos --out ./out

# 修改源码后秒级增量编译（跳过 1063 个生成文件）
export TMPDIR="$(pwd)/tmp"
python3 build.py --target macos --game out/work/libgame.so --out out/work/build \
  --extra out/work/libzgslppm.so:1 --extra out/work/libvmpc.so:2 --skip-translate
cp out/work/build/wzm out/WZM/wzm
```

### 实验性 iOS 目标与上游文档
- 实验性 iOS ARM64 构建与 IPA 打包：`python3 build.py --help`（`--target ios`）与 `tools/package_ios_ipa.py`。
- 原上游静态重编译技术文档见 **[README_UPSTREAM.md](./README_UPSTREAM.md)** 与 **[CONTENT.md](./CONTENT.md)**。

</details>
