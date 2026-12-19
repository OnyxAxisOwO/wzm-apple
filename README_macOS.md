# WZM-Apple — macOS（Apple Silicon）傻瓜式安装与运行指南

> **版权与免责声明**：本仓库仅包含静态重编译工具链与 Apple 平台（macOS ARM64 / iOS ARM64）运行时适配代码，**不包含任何游戏本体、APK、纹理或资源文件**。你需要自备正版《Warzone Mobile 3.10》安卓安装包（`.apkm` / `.apks` / `.xapk`）并在本地自行编译运行。

---

## 核心特性（macOS Apple Silicon 专项优化）

- **原生 ARM64 + Metal / MoltenVK 渲染**：无需虚拟机或转译，直接运行在 Apple Silicon（M1–M5）上。
- **高清晰度 + 安全 HiDPI Retina**：macOS 默认内部渲染倍率 `100%`（告别原版 ~768p 糊画），支持 `WZM_HIDPI=1` 窗口化直出 **2K（`2560×1440`）** / **3.2K（`3200×1800`）**，自动适配屏幕工作区并精确映射 Retina 鼠标/触控坐标。
- **安全解锁高帧率（120–190 FPS）**：自动探测显示器刷新率并安全解锁帧率（突破原版主菜单 30 / 对局 60 锁帧），默认保持 **Metal FIFO（V-Sync 开）**——兼顾满血高刷与零撕裂，彻底杜绝无上限死循环饿死 macOS `WindowServer`；即使手动关 V-Sync 也有防饿死安全上限保护。
- **零冲突右上角实时 FPS 浮层**：采用游戏引擎原生 LUI 渲染（不叠加 Cocoa `NSView`，与 Metal/MoltenVK 零冲突、鼠标点击完全穿透），支持**精简 FPS 模式**与**完整监控面板（FPS / 帧时 / 分辨率 / CPU / 内存 / 60 帧柱图）**，按 `Shift+F12` 随时开关。
- **彻底修复 Apple Silicon 渲染与卡顿缺陷**：
  - **R↔B 全屏偏色根治**：通过虚拟交换链 `VSwap` 硬件 1:1 `RGBA(37) -> BGRA(44)` 转换，彻底修复人物变蓝、天空海洋变橙、黄字变青等问题；
  - **物体闪烁 & 337→0 条失败管线根治**：自动修正导致 MoltenVK 1.4.2 缓存投毒的 `R16G16_UINT` 顶点属性失配与 Metal 不支持的 `VkFormat 58`，并对旧缓存投毒条目自动自愈；
  - **墙面/头盔暗斑消除**：macOS 默认开启高精度阴影与深度修复三件套（`shadow_compare_fix`、`depth24_emulation`、`linear_depth32`）；
  - **卡顿与锁竞争优化**：开启 MoltenVK 并发编译、用 `sched_yield()` 消除千万级 `nanosleep(0)` 内核陷阱、解除渲染热路径互斥锁争抢、异步化 60 秒管线缓存保存。
- **双层全简体中文化**：打通官方原生 `sch_*` 语言包（内置 18.8 MB 简中 CJK 字库，零方块字）+ 自制 PC 主菜单 / F10 高级图形设置全中文化；macOS 默认自动识别系统语言，并支持中英文随时往返切换。

---

## 零门槛：macOS 一键傻瓜式部署与运行（3 步搞定）

### 环境要求
- **机型**：Apple Silicon Mac（M1 / M2 / M3 / M4 / M5，macOS ARM64）
- **磁盘空间**：首次编译约需 **10 GB** 可用空间（含生成代码与缓存）
- **自备文件**：官方《Warzone Mobile 3.10》安卓安装包（`.apkm`、`.apks`、`.xapk` 或解压后的 split APK 文件夹）

### 第 1 步：克隆本仓库
```sh
git clone https://github.com/OnyxAxisOwO/wzm-apple.git
cd wzm-apple
```

### 第 2 步：运行一键傻瓜脚本
**方式 A（推荐，最简单）**：直接在访达（Finder）里双击仓库根目录的 **`mac-setup-and-run.command`**。  
**方式 B（终端运行）**：
```sh
chmod +x ./mac-setup-and-run.command
./mac-setup-and-run.command
```

### 第 3 步：按提示操作即可开玩
1. **自动装依赖**：脚本会自动检测 Xcode Command Line Tools 和 Homebrew 依赖（`llvm`、`sdl2`、`molten-vk`、`vulkan-loader`、`vulkan-headers`、`pkg-config`），缺啥直接按回车自动装。
2. **首次自动构建**：如果还没编译过游戏，脚本会让你把自备的 `.apkm` / `.apks` / `.xapk` **直接从访达拖进终端窗口按回车**，自动完成解包、翻译与编译（首次编译约需数分钟到十几分钟，之后永远不用重编）。
3. **选画质直接启动**：进入交互菜单后，**直接按回车选 `[1]`** 即可开启推荐配置：
   - **窗口化 2K Retina（`1280×720` 逻辑窗口 → `2560×1440` 实际清晰度）**
   - **自动高刷解锁（最高匹配显示器刷新率）+ Metal FIFO 稳定防卡死**
   - **自动简体中文 + 右上角实时 FPS 浮层**

> **提示**：如果想在纯离线状态下也完整保留官方简中文本，首次进过一次主菜单后，在傻瓜脚本菜单里选 **`[8]`** 即可一键补齐并备份缺失的 `3.5 MB` 简中分片。

---

## 游戏内常用快捷键速查

| 快捷键 | 功能说明 |
|---|---|
| **`F10`** | 打开 / 关闭 **高级图形与语言设置（PC 设置）** 菜单（可实时调渲染倍率、帧率上限、语言、阴影/深度开关等） |
| **`Shift + F12`** | 实时显示 / 隐藏 **右上角 FPS 浮层** |
| **`F11`** | 窗口模式 ↔ 桌面全屏切换 |
| **`Option`（`Alt`）** | 对局中按住临时释放鼠标光标，方便点击屏幕 UI |
| **`X` / `T`** | 主菜单快速切换阵营（`SpecGru` / `KorTac`） |

---

## 全部可配环境变量标注表

既可通过 `mac-setup-and-run.command` 菜单选择，也可以直接在 `out/WZM/` 下用环境变量自定义启动：

```sh
cd out/WZM
# 示例：窗口化 2K HiDPI + 完整监控面板 + 120 FPS 上限
WZM_WIDTH=1280 WZM_HEIGHT=720 WZM_HIDPI=1 WZM_FPS_LIMIT=120 WZM_OVERLAY_MODE=2 ./start-wzm.sh
```

### 1. 显示与清晰度
| 环境变量 | 默认值（macOS） | 可选值与说明 |
|---|---|---|
| `WZM_WIDTH` / `WZM_HEIGHT` | `1600` / `900` | 逻辑窗口尺寸（单位：点）；超出屏幕可用工作区时自动按比例适配 |
| `WZM_WINDOW_MODE` | `windowed` | `windowed`（推荐窗口模式）/ `borderless`（无边框全屏） |
| `WZM_HIDPI` | `0` | `1` 开启 2× Retina 高分屏（例如 `1280×720` 窗口实际渲染 `2560×1440`；`1600×900` 实际 `3200×1800`） |
| `WZM_RENDER_SCALE` | `100` | 内部 3D 渲染倍率 `25..100`（`100` = 原生清晰度；`0` = 恢复游戏自带移动端低分预设） |
| `WZM_UPSCALER` | `fsr1` | `fsr1`（AMD FSR 1 锐化缩放）/ `linear`（线性缩放） |

### 2. 帧率、同步与稳定性
| 环境变量 | 默认值（macOS） | 可选值与说明 |
|---|---|---|
| `WZM_FPS_LIMIT` | `auto` | `auto`（自动匹配显示器刷新率，钳位 `60..240`；未知回退 `120`）/ `20..1000` / `0`（恢复游戏自带 30/60 锁帧） |
| `WZM_VSYNC` | `1` | `1` = Metal **FIFO**（强烈推荐：支持 120–190 Hz 满血高刷、无撕裂、不卡死 `WindowServer`）；`0` = `IMMEDIATE`（内置防饿死安全上限） |
| `WZM_SKIP_GAME_PCACHE` | `0` | `1` = 跳过读取游戏自带 `pipeline_cache.psob`（不删磁盘文件）。若长期游玩后缓存涨到 `>200 MB` 导致启动加载慢，设为 `1` 可 ~25 秒秒进 |
| `WZM_HITCH` | `0` | `1` = 开启轻量慢帧日志诊断（默认记录 `>= 50 ms` 帧，可用 `WZM_HITCH_MS` 调阈值） |

### 3. 右上角实时 FPS 浮层
| 环境变量 | 默认值（macOS） | 可选值与说明 |
|---|---|---|
| `WZM_OVERLAY` | `1` | `1` 开启 / `0` 关闭（游戏中可按 `Shift+F12` 实时切换） |
| `WZM_OVERLAY_MODE` | `1` | `1` / `fps` = 右上角精简 `FPS \| ms`；`2` / `full` = 完整监控面板（FPS、帧时、分辨率、CPU、内存、60 帧柱图） |
| `WZM_OVERLAY_POS` | `1` | 显示位置：`0`/`tl` 左上、**`1`/`tr` 右上（默认）**、`2`/`bl` 左下、`3`/`br` 右下 |
| `WZM_OVERLAY_SIZE` | `100` | 浮层缩放比例 `60..160` |
| `WZM_OVERLAY_OPACITY` | `65` | 背景不透明度 `0..100` |

### 4. 语言与网络
| 环境变量 | 默认值（macOS） | 可选值与说明 |
|---|---|---|
| `WZM_LANG` | `auto` | `auto`（自动跟随 macOS 系统语言）/ `zh`（强制简体中文）/ `en`（强制英文） |
| `WZM_OFFLINE` | `0` | `0` 允许按需从官方 CDN 拉取地图/语言分片；`1` 纯离线模式（已缓存全量资源后可用） |

### 5. Apple Silicon 渲染修复开关（全部已默认开启，通常无需修改）
| 环境变量 | 默认值（macOS） | 说明 |
|---|---|---|
| `WZM_SWAPCHAIN_RGBA_BLIT` | `1` | 硬件 `RGBA(37) -> BGRA(44)` 转换，根治全屏 R↔B 偏色 |
| `WZM_VTX_FMT_FIX` | `1` | 自动修正顶点属性格式失配（`81 -> 79`、`58 -> 64` + `.zyxw`）并自愈 MoltenVK 缓存投毒 |
| `WZM_SHADOW_COMPARE_FIX` | `1` | 延迟阴影计算着色器深度比较采样修正，消除墙面/人物暗斑 |
| `WZM_D24` | `1` | 将 Apple GPU 不支持的 `X8_D24` 深度图升格为 `D32_SFLOAT` |
| `WZM_LINEAR_DEPTH32` | `1` | 将 `R16_SFLOAT` 线性深度升格为 `R32_SFLOAT`，消除近中距自阴影噪点 |

---

## 进阶：手动构建与秒级增量编译命令

### 手动安装 Homebrew 依赖
```sh
brew install llvm sdl2 molten-vk vulkan-loader vulkan-headers pkg-config
```

### 首次全量构建（从 `.apkm` / `.apks` / 目录生成 `out/WZM/`）
```sh
mkdir -p ./tmp ./out
export TMPDIR="$(pwd)/tmp"
python3 tools/builder.py /path/to/WarzoneMobile_3.10.apkm --target macos --out ./out
```

### 修改源码后的秒级增量编译（跳过 1063 个生成的 `rec_*.c`）
```sh
export TMPDIR="$(pwd)/tmp"
python3 build.py \
  --target macos \
  --game out/work/libgame.so \
  --out out/work/build \
  --extra out/work/libzgslppm.so:1 \
  --extra out/work/libvmpc.so:2 \
  --skip-translate
cp out/work/build/wzm out/WZM/wzm
```

---

## 常见问题（FAQ）

1. **Q：玩了几局之后，下次启动黑屏等很久才进主菜单？**  
   A：这是因为游戏自带的 `pipeline_cache.psob` 随游玩膨胀到 200 MB+ 后，MoltenVK 会在 `vkCreatePipelineCache` 里单线程重编缓存 MSL。直接在一键脚本里选 **`[5]`**，或加环境变量 `WZM_SKIP_GAME_PCACHE=1` 启动即可 **~25 秒进入主菜单**（不会删除你的任何存档或缓存）。
2. **Q：为什么推荐保持默认 `WZM_VSYNC=1`（FIFO）而不是关掉 V-Sync？**  
   A：MoltenVK 仅支持 `FIFO` 和 `IMMEDIATE`（无 `MAILBOX`）。在 macOS 上，`FIFO` 原生支持高刷显示器（如 ProMotion 120 Hz 或外接 144/190 Hz 显示器）满帧输出且完全不撕裂；无节制的 `IMMEDIATE` 轮询容易拖垮 `WindowServer` 合成器。
3. **Q：移动项目文件夹后启动报错找不到 `.apk`？**  
   A：在一键脚本中选择 **`[9]` 修复 `apk_paths.txt` 路径** 即可自动重写为当前绝对路径。
4. **Q：为什么仓库里没有 `tools/wzm.profdata`？**  
   A：`tools/wzm.profdata` 是上游 Windows clang 的 145 MB PGO 文件，macOS clang 无法读取它（构建脚本会自动跳过），已从 Git 历史移除以符合 GitHub 100 MB 单文件限制，完全不影响 macOS / iOS 构建。
5. **Q：怎么构建实验性 iOS 版（`.ipa`）？**  
   A：查看 `build.py --help` 中的 `--target ios`、`--ios-sdk`、`--ios-moltenvk`、`--reuse-macos-gen-objs` 选项，以及打包脚本 `tools/package_ios_ipa.py`。

---

原上游项目技术架构说明见 [README.md](./README.md)。
