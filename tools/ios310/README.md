# 原生 iOS 3.10.0

只接受本次提供的 `COD Warzone_3.10.0.ipa`（iPhoneOS，202409120）。这个目录使用原版 `game`、四个内嵌框架和 iOS 资源。它独立于仓库根目录的重编译流程，无需 APK、MoltenVK 或旧版游戏数据。

## v0.2.5 通用版

v0.2.5 对应构建 75。请从仓库根目录运行，使用 Xcode、Python 3.11 或更新版本及 LIEF。脚本只接受指定原包和经过校验的启动资源。临时目录应不存在，发布目录中如果已经有该文件，脚本会停止以保护已发布版本。

```sh
python3 tools/ios310/release.py "../COD Warzone_3.10.0.ipa" \
  ../out-ios/3.10.0-native/engine/work/new-release \
  ../out-ios/3.10.0-native/engine/resources ../out-ios/v0.2.5
```

通用版在本地进行 ad hoc 签名，分发前确认发布目录中只有通用 IPA。个人签名、测试脚本、设备日志和用户档案不入包。安装者自行签名，真机使用 Increased Memory Limit 权限。手机和平板的验证版本使用独立标识，原版游戏和旧工程存档不受测试影响。

主应用的 ad hoc 签名只保留 `com.apple.developer.kernel.increased-memory-limit`，框架不带权限。重签后请同时核对以下两条命令输出，权限值都应为 true。应用签名和描述文件缺少任一项都不符合真机测试条件。

```sh
codesign -d --entitlements :- "$APP" | plutil -p -
security cms -D -i "$APP/embedded.mobileprovision" | plutil -extract Entitlements xml1 -o - - | plutil -p -
```

构建资源目录还需包含校验过的 rebirth-202409120.bin 与 verdansk-202409120.bin。前者为两张战区地图提供 18,475 个候选资源标识，后者为佛丹斯科另外提供 8,145 个。两表只含标识及分配元数据。运行时仍需逐项验证引用数量、类型和长度。原始引擎和框架的代码段校验记录在 verification.json 中。

佛丹斯科采用原生运输机开场和大逃杀规则，房间最多 32 人，三人小队最多 30 人。以设备端资源列表中的地图标识和安装完成状态为准。选择尚未安装的地图会打开资源页，下载由用户发起。重生岛继续使用直升机和独立的复生模式选择。

## 启动检查与日志恢复

只为匹配的 202409120 游戏入口延后初始化。读取当前主程序签名的布尔声明，不以剩余内存或描述文件代替最终签名。仅 DER 权限、未知布局或读取失败都按“无法确认”处理。出现提示时，点击“继续启动游戏”前不创建下一轮日志。分享使用临时副本，确认或取消后移除该副本。恢复检测兼容 v0.2.1 的日志头、致命信号和前后台记录。

在本目录运行以下检查，APP 指向构建产物中的 game.app。

```sh
clang -Wall -Wextra -Werror test_map_steps.c -o /tmp/wzm-steps && /tmp/wzm-steps
clang -Wall -Wextra -Werror test_recovery.c -o /tmp/wzm-recovery-check && /tmp/wzm-recovery-check
clang -fobjc-arc -framework Foundation test_memory.m -o /tmp/wzm-memory-check
/tmp/wzm-memory-check "$APP/game" true
/tmp/wzm-memory-check "$APP/Frameworks/LocalPlay.framework/LocalPlay" missing
node test_local.mjs
```

## 早期启动测试记录

`--local` 将包内 `discdata/bootstrap/index.html` 换成本地启动页，使用包内图像，移除开屏页的远程图标。页面不下载远程脚本，也不把加载网页当作进入大厅。页面向原生接口报告就绪，使用具名回调读取安装状态。04 版使用与现有离线工程相同的本地启动流程。它显示引擎提供的资源状态码和文字，并等到界面就绪、资源安装完成且状态值为 24，才请求关闭网页并交回原生界面。游戏在同一轮查询里先后上报各字段，交还界面前会再次检查三项状态。没有实现本地玩家档案、建房、地图载入或开火。原生进程仍可能请求资源索引和其他在线服务，完全断网测试需要设备处于离线状态。

## 构建和复测

从 WZM-RC62 目录运行。Mac 需要能调用 Xcode、Python 3.9 或以上版本、可用的 Apple 开发证书和包含目标设备的开发描述文件。使用独立测试标识，覆盖安装前核对目标。两台实测设备在缺少 Increased Memory Limit 的开发签名下都曾在启动阶段崩溃。使用具有该能力的描述文件后通过了相同的启动阶段。本次未启用 Extended Virtual Addressing。

```sh
python3 -B tools/ios310/inventory.py '../COD Warzone_3.10.0.ipa'
python3 -B -m unittest discover -s tools/ios310 -p 'test*.py'
node tools/ios310/test_local.mjs
```

### 复用本机的独立测试工程

本次用已有的 `../out-ios/WZMSignStub` 申请描述文件。需要重新签发时，在 Xcode 中为独立测试目标勾选 Increased Memory Limit。也可使用下列命令，在临时目录中构建签名用的空白应用。仅在需要向 Apple 更新开发描述文件时使用 `-allowProvisioningUpdates`。环境变量 `TEAM_ID`、`TEST_ID`、`DEVICE` 分别指开发团队、独立测试标识和已注册设备。

```sh
signing=$(mktemp -d ../out-ios/sign310.XXXXXX)
cp -R ../out-ios/WZMSignStub "$signing/Provision"
cp tools/ios310/Memory.entitlements "$signing/Provision/"
xcodebuild -project "$signing/Provision/WZMSignStub.xcodeproj" -scheme WZMSignStub \
  -configuration Debug -destination "platform=iOS,id=$DEVICE" -derivedDataPath "$signing/Derived" \
  "PRODUCT_BUNDLE_IDENTIFIER=$TEST_ID" "DEVELOPMENT_TEAM=$TEAM_ID" CODE_SIGN_STYLE=Automatic \
  CODE_SIGN_ENTITLEMENTS=Memory.entitlements 'OTHER_LDFLAGS=-framework UIKit -framework Foundation' \
  -allowProvisioningUpdates build
PROFILE="$signing/Derived/Build/Products/Debug-iphoneos/WZMSignStub.app/embedded.mobileprovision"
```

### 安装到指定测试设备

将 `PROFILE` 设为本机专用的开发描述文件路径，`TEST_ID` 设为其绑定的应用标识，`DEVICE` 设为 Xcode 列出的设备标识。构建会创建新目录，不会覆盖旧包。

```sh
out=$(mktemp -d ../out-ios/native310.XXXXXX)
python3 -B tools/ios310/build.py '../COD Warzone_3.10.0.ipa' "$out/local" \
  --profile "$PROFILE" --bundle-id "$TEST_ID" --local --out-ipa "$out/test.ipa"
xcrun devicectl device install app --device "$DEVICE" "$out/local/Payload/game.app"
xcrun devicectl device process launch --device "$DEVICE" --console "$TEST_ID"
```

不加 `--local` 可以测试原有网页。加 `--baseline` 可复现第一组元数据配置。打包脚本会核对原 IPA 的 SHA-256、签名前后 5 个 Mach-O 的代码段摘要、签名和最终 ZIP 校验。签名 IPA 内含开发描述文件，留在本机使用。

## 读取结果

用 `xcrun devicectl device info processes` 确认目标进程是否仍在运行。观察命令超时本身不能证明程序崩溃，也不能证明已进大厅。以应用画面和系统崩溃记录为准。若有同次启动的 Apple 崩溃记录和控制台日志，可以输出不包含设备标识、寄存器、地址及原始日志的摘要。

```sh
python3 -B tools/ios310/report.py "$CRASH_IPS" --log "$CONSOLE_LOG" --bundle-id "$TEST_ID"
```

`PathCheck.m` 是单独编译的网络路径检查工具，使用 Network.framework 被动观察设备的网络路径。它不随游戏打包，也不会关闭设备网络。网页回归测试使用模拟接口，只能证明页面的状态处理逻辑正确。

### 核对 iPhone 实际读取的分片

下列命令会在手机上启动独立测试应用并录制 28 秒仅针对游戏进程的文件活动。先退出上一轮测试应用。汇总仅统计成功读到字节的文件，不把文件存在检查计为读取。WebKit 子进程不在这份跟踪内。

```sh
xcrun xctrace record --template 'File Activity' --device "$DEVICE" --time-limit 28s \
  --output "$out/startup.trace" --launch -- "$TEST_ID"
xcrun xctrace export --input "$out/startup.trace" \
  --xpath '/trace-toc/run[@number="1"]/data/table[@schema="FsSyscall"]' --output "$out/startup.xml"
python3 -B tools/ios310/activity.py "$out/startup.xml"
```

## 04 版的地图读取对照

分别对正常启动和指定地图的启动执行同样时长的 File Activity 测试。把每次导出的 XML 路径写入下面的变量，生成两份只含包内资源标识和计数的报告。

```sh
python3 -B tools/ios310/activity.py --shard-ids "$CONTROL_XML" > "$out/control.json"
python3 -B tools/ios310/activity.py --shard-ids "$MEAT_XML" > "$out/meat.json"
python3 -B tools/ios310/mapcheck.py '../COD Warzone_3.10.0.ipa' "$out/control.json" "$out/meat.json"
```

`mapcheck.py` 仅检查原包分片中可直接读到的地图名称，用于对照普通启动与指定地图时两次读取的差异。它不解释加密清单。共享索引可能同时包含多张地图名称，压缩资源中也可能找不到任何明文，因此只能用画面、游戏状态和实际输入确认进图和开枪。

旧工程在 `recomp_lab/defaultLua.lua` 中组织本地对局，`runtime/lab_offline.c` 负责进入前端会话及创建游戏房间。启动页只负责资源状态。v0.2 使用原生 LocalPlay 框架和原包菜单处理本地对局，保留 iPhoneOS 3.10.0 的引擎、场景和装备界面。没有启用公网玩家匹配或中继。
