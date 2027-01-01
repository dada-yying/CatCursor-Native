# 猫猫光标 · CatCursor Native（极低占用 Windows / macOS / Ubuntu 原生桌面宠物 & 光标版）

**简体中文** | [English](README_EN.md)

> Ultra-lightweight (~3–4 MB RAM on Windows / ~10 MB on macOS Retina, 0 MiB VRAM) native C++20 desktop pet & animated cat cursor for Windows, macOS and Ubuntu — zero .NET, zero WebView2, zero Electron.

> 🐧 本仓库是 [Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native) 的分支，在原版 Windows / macOS 的基础上新增了 **Ubuntu / Linux 版**，由 [dada-yying](https://github.com/dada-yying) 维护。

一款极低占用的 **Windows / macOS / Ubuntu 原生桌宠 / 猫猫光标（桌面宠物）**软件。参考开源项目 [SpaceX-Vision/CatCursor](https://github.com/SpaceX-Vision/CatCursor)（MIT License），使用 **纯原生 C++20 + Win32 / Cocoa API + 自研解析抗锯齿 2D 矢量光栅化引擎** 完全重写，**彻底移除了 .NET 8、WPF、WebView2 (Chromium) 与 Electron**。

📦 **下载**：前往 [**Releases**](https://github.com/dada-yying/CatCursor-Native/releases/latest) 页面下载对应平台的文件。Windows / macOS 解压后双击即可运行，Ubuntu 安装 `.deb` 即可：
- **Windows (x64)**：`CatCursor-Windows-x64.zip`（含 `CatCursor.exe` 与 `恢复系统指针.bat`）
- **macOS 通用版（Intel + Apple Silicon）**：`CatCursor-macOS-Universal.zip`（单应用包 `CatCursor.app`，支持 macOS 12+，Intel 与 M1/M2/M3/M4 芯片均零转译原生运行）
- **Ubuntu / Linux (x64)**：`catcursor_*_amd64.deb`（推荐，Ubuntu 22.04+）或便携包 `CatCursor-Linux-amd64.tar.gz`，详见 [Ubuntu / Linux 使用说明](#ubuntu--linux-使用说明)

> 🍎 **macOS 首次打开提示**：由于应用未购买 Apple 开发者公证，首次从网络下载解压打开如遇到系统安全提示，在终端执行一次即可放行：
> ```bash
> xattr -dr com.apple.quarantine CatCursor.app
> ```

---

## 核心架构与性能对比

Windows 与 macOS 共享同一套纯 **C++20 核心渲染引擎与 22 动作状态机**（`canvas2d.h`、`cat_pose.h`、`cat_clips.h`、`cat_rig.h`、`cat_controller.h`、`yarn.h`、`laser.h`、`hotkey.h`、`cursor_shape.h`）：

| 指标 | 原版 (C# WPF + WebView2) | 本原生版 · Windows (Win32) | 本原生版 · macOS 通用版 (Cocoa) |
| --- | --- | --- | --- |
| **内存占用** | ~200–350 MB（Chromium + .NET） | **~3.5–4.5 MB**（主进程）+ **~0.15 MB**（守护） | **~10 MB**（Retina 2x 物理内存 Footprint） |
| **独立显卡显存 (VRAM)** | ~80–180 MB | **0 MiB**（纯 CPU 软件光栅，无 D3D/Vulkan/GL） | **0 MiB**（无 Metal/WebKit，双显卡绝不唤醒独显） |
| **窗口合成方式** | 全屏透明大窗口（3840×2160） | 微型局部透明分层窗口（240×240 DIP） | 微型局部 click-through 透明 `NSPanel`（Retina 2x） |
| **系统盘垃圾写入** | ~100+ MB（WebView2 缓存） | **0 字节**（配置便携存于同目录） | **0 字节**（配置便携存于 `.app` 同级目录） |
| **渲染帧耗时** | 依赖 WebView2 合成 | **~1.8 ms/帧**（4K 150% DPI，静坐自动降 30 Hz） | **~4.2 ms/帧**（Retina 2x，ProMotion 最高 120 Hz / 静坐 30 Hz） |
| **发布包体积** | ~65 MB+（需 WebView2 运行时） | **~450 KB** ZIP（单文件免安装） | **~670 KB** ZIP（Intel + Apple Silicon 单包通用） |

---

## 快速使用

1. **Windows**：解压 `CatCursor-Windows-x64.zip`，直接双击运行 `CatCursor.exe`；任务栏右下角系统托盘会出现小猫图标（双击暂停/恢复，右键打开菜单）。
2. **macOS**：解压 `CatCursor-macOS-Universal.zip`，双击运行 `CatCursor.app`（可拖入「应用程序」文件夹）；顶部菜单栏会出现极简模板猫头图标（点击打开菜单，无需授任何系统权限即可完整使用全部交互）。
3. **Ubuntu**：安装 `.deb` 后从应用列表打开「猫猫光标」，详见 [Ubuntu / Linux 使用说明](#ubuntu--linux-使用说明)。
4. **托盘 / 菜单栏设置**（极简 9 行主菜单 + 2 层原生级联：Windows 11 采用实时亚克力毛玻璃，Win10/Win7 自动回退半透明；macOS 采用原生 `NSStatusBar` 级联菜单；关闭即释放缓存，零常驻显存）：
   - **猫咪花色（级联子菜单）**：切换 **黑猫 / 橘猫 / 三花猫 / 简州猫**（默认三花猫，全员统一极简贴纸画风）
   - **猫咪尺寸（级联子菜单）**：切换 **小 / 中 / 大**
   - **全局透明度（级联子菜单）**：内置原生风格 **20%–100% 连续自定义滑块**（拖动实时预览、松手自动持久化）与 `恢复默认 (100%)` 快捷项，并作为各类自动淡化效果的上限（猫猫与毛线球同步生效）
   - **指针样式（级联子菜单）**：`绿色逗猫棒`（默认，随鼠标弹性弯曲）/ `小红点激光笔` / `黑色圆点`（贴纸画风圆点）/ `保留系统指针`（缩放窗口边框时自动切换为同画风居中贴纸双箭头）
   - **互动与跟随（分组二级菜单）**：
     - **跟随指针速度**：连续滑动条支持 **`0.5×–3.0×`** 实时自由调节，搭配 `恢复默认 (1.0×)` 与 `经典跟手`（强跟手算法，大屏急甩跟得更紧，可能出现跳位）；切换即时生效且不影响系统鼠标速度或帧率上限
     - **拖动毛线球**：`拖动文件时隐藏`（默认，在桌面、资源管理器 / 访达或拖拽文件时自动隐藏毛线球、保持光标可见，小猫伸出前爪可爱地“推着文件走”）/ `始终显示` / `仅伸爪推动`（关闭毛线球，任何左键拖动均仅触发 `Stretch` 推动动画）
   - **设置（分组二级菜单）**：
     - **刷新率上限**：`自动高刷`（最高 120Hz，并随帧耗时自适应留出 CPU 余量防止卡顿）/ `60 FPS` / `30 FPS`
     - **全屏/游戏自动静默**（默认开启）：检测到独占全屏游戏或全屏视频时自动隐藏小猫、恢复系统原指针并暂停高频调度（0% CPU）；macOS 下浏览器/IDE 等生产力应用全屏最大化时照常陪伴显示
     - **趣味互动彩蛋**（默认开启）：开启全套零开销生活化小动作（系统加载头顶转圈、三连击/睡醒喵叫、远距冲刺前伏低摇屁股、睡醒弓背伸懒腰、靠屏幕左右边缘站起扒拉伸懒腰、狂奔后甩头抖毛、发呆舔爪洗脸/追尾巴、复制叼纸条与粘贴送出、任务栏 / Dock 趴边晃尾巴、戳猫头小惊吓）；可一键关闭保持极简
     - **小粉肉垫**（默认开启）：四只花色全员支持 3D 贴合脚底的嫩粉/豆沙粉肉垫（抬爪、拍击、翻滚时自然露出），可随时一键关闭恢复纯色小爪
     - **走路脚印**（默认关闭）：走路/奔跑真实落脚瞬间在桌面原地留下淡粉小梅花爪印并柔和淡出，仅极微小零显存精灵池，关闭时零额外开销
     - **选字/输入时自动半透明**（默认开启）：光标停在文本编辑区域、**WPS 表格 / Excel / Numbers / LibreOffice Calc 单元格十字光标**或第三方自绘工字光标上时平滑淡化至约 49%；**键盘打字时（零键盘钩子）自动淡化至约 31%**（兼容 Windows「键入时隐藏指针」）；拖选文字或框选单元格时淡化至约 23% 并隐藏毛线球；检测到输入法候选词框（macOS 原生拼音 / 搜狗 / 微信 / 鼠须管；Windows 搜狗 / 微信 / 小狼毫 / 讯飞 / QQ / 百度等）弹出时自动**降层让位至候选框后方**，重叠时极浅淡化至约 12%，绝不遮挡打字与选词（硬件 Alpha 通道零额外性能开销）
     - **截图/录屏时隐藏**（默认关闭）：Windows 使用 `WDA_EXCLUDEFROMCAPTURE`、macOS 使用原生 `NSWindowSharingNone`，肉眼照常可见，但在系统截图、微信/QQ 截图、OBS 录屏及会议共享屏幕中自动完全隐身
     - **开机自启动**（默认关闭）：Windows 写入当前用户注册表 `HKCU\...\CurrentVersion\Run\CatCursor`；macOS 写入用户级 `~/Library/LaunchAgents/com.catcursor.native.plist`；关闭即自动清理
     - **语言 / Language**：`跟随系统`（默认，中文系统显示简体中文，其余系统自动切换英文）/ `简体中文` / `English`
     - **检查更新**：显示当前版本号，点击后临时检查[本仓库 Releases](https://github.com/dada-yying/CatCursor-Native/releases) 的最新版本并按需打开下载页（纯手动按需联网，平时零后台请求与内存占用）
     - **项目主页 (GitHub)**：一键在浏览器中打开本仓库主页
   - **底部操作**：**暂停猫猫 / 恢复猫猫**（启用快捷键后右侧显示当前组合键）、**暂停快捷键**（默认关闭，含开关、原生毛玻璃悬浮卡自定义快捷键与恢复默认，零键盘钩子、macOS 免权限、Windows 兼容中文输入法）、**退出**
5. **便携配置持久化**：配置通过原子写入优先保存在程序同级目录的 `preferences.txt` 中（先写临时文件刷盘再替换，防止异常损坏），并自动以系统原生用户偏好兜底（Windows 注册表 `HKCU\Software\CatCursor` / macOS `NSUserDefaults`），即使放在只读目录也不会丢失设置。

---

### 和小猫互动

| 操作 | 效果 |
| --- | --- |
| 移动鼠标 | 小猫追着绿色逗猫棒走，距离远时加速奔跑；停下后坐下、趴下并睡着（冒 Zzz），靠近屏幕顶部时会自动侧身停在指针旁避免背身挡住光标 |
| 单击左键 / 右键 / 中键 | 小猫挥左爪 / 右爪 / 双爪拍击逗猫棒顶端（带打击特效） |
| 按住左键拖动 | 空白处拖动时逗猫棒暂时隐藏、小猫伸爪推起 3D 旋转毛线球（松手后惯性滚出淡出）；拖动文件（或选择「仅伸爪推动」）时隐藏毛线球、保留光标可见，小猫伸出双爪做出 `Stretch` 贴地推动画 |
| 滚动鼠标滚轮 | 小猫蜷成团向前/向后翻滚 |
| 拖动窗口边框缩放 | 光标自动变为贴纸风居中双箭头（不隐藏、不出毛线球），小猫压出专注小飞机耳、翘尾摆动，伸出双前爪陪你一起“拔河拉大 / 抵边推进” |
| 快速来回晃动或画圈 | 小猫按对应顺/逆时针方向旋转、转晕摔倒，头顶冒星星并转圈眼 |
| 轻柔来回抚摸鼠标 | 小猫开心呼噜转圈，冒小爱心 |
| 快速三连击 / 恢复唤醒 | 小猫张嘴露小虎牙，头顶冒出漫画感 `MEOW!` 气泡 |
| 静止后把光标甩到远处 | 小猫先伏低压身、快速左右摇 3 下屁股蓄力，再弹射飞奔扑过去 |
| 静坐发呆 / 睡醒 / 狂奔停下 | 随机穿插坐姿舔爪洗脸、追自己尾巴转圈、弓背伸大懒腰、甩头抖毛（一动鼠标立刻打断） |
| 复制 / 粘贴（`Ctrl/Cmd+C` / `V`） | 复制时小猫原地一蹦、嘴里叼起迷你贴纸小纸片跟着走；粘贴时双爪齐推把小纸片“嗖”地送出去（零键盘钩子）；系统忙碌加载时自动乖乖坐好头顶转圈 |
| 停在任务栏 / Dock 上沿、急戳猫头 | 鼠标停在任务栏或 Dock 边缘时小猫趴边悠闲晃尾巴；清醒静止时把逗猫棒急戳向猫头会触发短促微弹、弓背炸毛飞机耳与哈气（打盹或奔跑时不误触发） |
| 悬停托盘 / 打开菜单栏 | 实时显示近期帧率与最长帧耗时（`fps ... worstMs ...`） |

---

## 指针安全与恢复

- **Windows**：仅临时替换当前会话的系统指针，**不修改 Windows 注册表**。正常退出或暂停自动恢复；若主进程意外崩溃，极轻量守护进程（`CatCursor.exe --guard`，~0.15 MB 内存、0% CPU）会立即自动恢复指针。如双进程同时被强制结束，双击 `恢复系统指针.bat` 或运行 `.\CatCursor.exe --restore`。
- **macOS**：仅在内存中临时隐藏系统光标并绘制顶层贴纸光标（不修改任何系统文件或光标配置），内置 `CGCursorIsVisible()` 实时自愈与点击后高频防顶回检测；进程正常退出或异常终止时 macOS WindowServer 均会自动恢复系统光标，也可运行 `./CatCursor.app/Contents/MacOS/CatCursor --restore` 手动恢复。

---

## Ubuntu / Linux 使用说明

从 [Releases](https://github.com/dada-yying/CatCursor-Native/releases/latest) 下载 `catcursor_*_amd64.deb`（Ubuntu 22.04 及以上，x64），在下载目录运行：

```bash
sudo apt install ./catcursor_*_amd64.deb
```

安装后在应用列表里打开「猫猫光标」，或在终端运行 `catcursor`。顶栏右侧会出现猫头图标，单击打开菜单。

没有 root 权限时，可以解压 `CatCursor-Linux-amd64.tar.gz` 并运行其中的 `./install.sh`（卸载：`./install.sh --uninstall`）。

**更新**：先从托盘菜单退出猫猫光标，再用同样的命令安装新的 `.deb`。Wayland 会话下更新后请注销并重新登录一次，让 GNOME 加载新版扩展。

| 会话类型 | 支持情况 |
| --- | --- |
| **GNOME · Wayland**（Ubuntu 24.04 / 26.04 默认） | 支持。Wayland 不允许普通程序读取全局鼠标，所以安装包自带一个很小的 GNOME 扩展 `CatCursor Bridge`。**首次安装后请注销并重新登录一次**，扩展会在启动猫猫光标时自动启用。需要 GNOME 45+ |
| **GNOME · Xorg**（登录界面右下角齿轮选择 “Ubuntu on Xorg”） | 完整支持，不需要扩展。Ubuntu 22.04 请使用此会话 |
| 其他 X11 桌面（XFCE、KDE X11 等） | 使用标准 X11 接口，未逐一实测；托盘图标需要桌面支持 StatusNotifierItem |
| 其他 Wayland 桌面（KDE、Sway 等） | 暂不支持全局跟随 |

与 Windows / macOS 版的差异：

- 透明度和跟随速度是菜单里的分档选项（Linux 托盘协议没有滑块控件）。
- 没有「截图/录屏时隐藏」（X11 / Wayland 没有对应接口）；没有输入法候选框让位检测和表格十字光标淡化。
- Wayland 会话下不支持：滚轮翻滚、打字时自动半透明（移到文字上和拖选文字时的半透明可用）、粘贴动作、边框缩放“拔河”和系统忙碌转圈（合成器不向外提供这些信息）。

常用命令：`catcursor --toggle`（暂停/恢复，可绑定快捷键）、`catcursor --quit`、`CATCURSOR_SCALE=1.5 catcursor`（手动指定缩放）。
配置保存在 `~/.config/catcursor/preferences.txt`；若程序同目录已有 `preferences.txt` 则优先使用。
程序退出或崩溃时，X server / GNOME 扩展会自动恢复系统指针。卸载：`sudo apt remove catcursor`。

---

## 本地重新构建与验证

### Windows（需要 Visual Studio MSVC 工具链）

全部构建与临时文件均限制在项目目录下的 `build\` 内，不写入系统临时目录（C 盘）：

```powershell
# 编译单文件原生版 CatCursor.exe
powershell -ExecutionPolicy Bypass -File .\build.ps1

# 运行自动化自测（输出到本目录 test.log）
.\CatCursor.exe --self-test

# 离线导出各花色动作样图 / 托盘菜单暗亮色预览
.\CatCursor.exe --render-samples build\samples
.\CatCursor.exe --render-menu build\menu_preview

# 运行性能与内存基准测试（默认 4 秒，输出到 bench.log）
.\CatCursor.exe --bench 4
```

### macOS（需要 Xcode Command Line Tools）

一键编译并打包 **Intel (`x86_64`) + Apple Silicon (`arm64`) 通用版** `dist_mac/CatCursor.app` 与 `dist_mac/CatCursor-macOS-Universal.zip`：

```bash
# 编译、合并双架构、签名并打包通用版
./build_mac.sh

# 运行全量自测（验证零 GPU 上下文、22 动作、毛线球、透明度持久化、顶边避让等）
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --self-test

# 运行 Retina 渲染性能与内存基准测试（默认 4 秒）
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --bench 4

# 离线导出花色动作样图与光标弯曲网格样图
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --render-samples build_mac/samples
./dist_mac/CatCursor.app/Contents/MacOS/CatCursor --render-cursors build_mac/cursors.png
```

### Ubuntu / Linux

```bash
sudo apt install g++ pkg-config libx11-dev libxext-dev libxfixes-dev libxi-dev libxrandr-dev libxcursor-dev libxcomposite-dev libsystemd-dev

# 编译并生成 dist_linux/ 下的 .deb 与便携 .tar.gz
./build_linux.sh

./dist_linux/catcursor --self-test
./dist_linux/catcursor --bench 4
./dist_linux/catcursor --render-samples build_linux/samples
```

---

## 开源协议与致谢
- 素材与创意源自　@bitan_builds
- 架构与交互灵感源自 [SpaceX-Vision/CatCursor](https://github.com/SpaceX-Vision/CatCursor)（MIT License，详见 `LICENSE-upstream.txt`）。
- Windows / macOS 原生版由 [Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native) 开发，本仓库在其基础上增加 Ubuntu / Linux 版。
- 本项目基于 [MIT License](LICENSE) 开源。
