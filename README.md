# 猫猫光标 · CatCursor for Ubuntu

**简体中文** | [English](README_EN.md)

一只追着鼠标跑的桌面小猫：把系统光标换成逗猫棒，小猫会追、会扑、会玩毛线球，停下来就趴着睡觉。纯原生 C++20 编写，不依赖 Electron、GTK 或 Qt，运行内存约 10 MB，不占用显存。

> 本仓库是 [Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native) 的分支，**只维护和发布 Ubuntu / Linux 版**。
> **Windows / macOS 版由原作者维护**，请前往[原仓库](https://github.com/Nemo-TuTu/CatCursor-Native/releases/latest)下载。

---

## 安装

需要 Ubuntu 22.04 或更高版本（x64）。从 [Releases](https://github.com/dada-yying/CatCursor-Native/releases/latest) 下载 `catcursor_*_amd64.deb`，在下载目录运行：

```bash
sudo apt install ./catcursor_*_amd64.deb
```

然后在应用列表里打开「猫猫光标」，或在终端运行 `catcursor`。顶栏右侧会出现猫头图标，单击打开菜单。

**Wayland 会话（Ubuntu 默认）首次安装后，请注销并重新登录一次**，让 GNOME 加载附带的扩展。

- **没有 root 权限**：下载并解压 `CatCursor-Linux-amd64.tar.gz`，运行其中的 `./install.sh`；卸载用 `./install.sh --uninstall`。
- **更新**：点菜单「设置 → 检查并安装更新」。程序会下载并校验最新版，系统请你输入密码后开始安装，装好后小猫自动重启，不用注销。也可以用同样的命令手动安装新的 `.deb`。1.3.x 及更早的版本没有这个功能，需要手动安装一次。
- **卸载**：`sudo apt remove catcursor`

## 支持的桌面

| 会话类型 | 支持情况 |
| --- | --- |
| **GNOME · Wayland**（Ubuntu 24.04 / 26.04 默认） | 支持，需要 GNOME 45+。Wayland 不允许普通程序读取全局鼠标，所以安装包自带一个很小的 GNOME 扩展 `CatCursor Bridge`，启动猫猫光标时会自动启用 |
| **GNOME · Xorg**（在登录界面选择 “Ubuntu on Xorg”） | 功能最完整，不需要扩展。**Ubuntu 22.04 请使用此会话** |
| 其他 X11 桌面（XFCE、KDE X11 等） | 使用标准 X11 接口，未逐一实测；托盘图标需要桌面支持 StatusNotifierItem |
| 其他 Wayland 桌面（KDE、Sway 等） | 暂不支持 |

Wayland 会话下暂时没有：滚轮翻滚、打字时自动半透明和粘贴动作。合成器不向普通程序提供这些信息。

## 和小猫互动

| 操作 | 效果 |
| --- | --- |
| 移动鼠标 | 小猫追着逗猫棒走，距离远时加速奔跑；停下后坐下、趴下、睡着 |
| 单击左键 / 右键 / 中键 | 挥左爪 / 右爪 / 双爪拍击 |
| 在空白处按住左键拖动 | 推着毛线球跑，松手后毛线球滚走 |
| 拖动文件 | 收起毛线球，伸出双爪推着文件走 |
| 选中文字 | 小猫自动变淡，不挡住文字 |
| 来回晃动或画圈 | 小猫跟着转圈，转晕后头顶冒星星 |
| 轻柔来回抚摸 | 打呼噜，冒小爱心 |
| 快速三连击 | 冒出 `MEOW!` 气泡 |
| 复制 | 叼起一张小纸片 |
| 滚动滚轮（仅 X11） | 蜷成团翻滚 |
| 拖动窗口边框 | 陪你一起“拔河” |
| 按住左键不动 | 小猫凑过来蹭指针，边打呼噜边冒爱心，松手就停 |
| 停下逗猫棒 / 激光点 / 黑点 | 小猫偶尔会拍两下：逗猫棒的羽毛会被拍得晃起来；光点抓不到，小猫会歪头纳闷 |
| 一直不动 | 小猫自己找乐子：打哈欠、挠痒、招手、踩奶、翻肚皮、跳舞、抓蝴蝶；约 40 秒后才睡，睡着后会梦见小鱼，偶尔也会醒来玩一下。指针停在文字上时只做安静的动作 |

想马上看，可以用菜单「逗猫」：喂小鱼干、放蝴蝶、翻肚皮、招手、跳舞、踩奶。选好后把鼠标移到想看的地方停下，小猫坐下就开始；中途动了鼠标，它会停下来等你，再停稳就重来。

### 漫游模式

在菜单里勾选「漫游模式」，小猫就不再一直跟着鼠标，而是像桌宠一样自己生活：

| 情况 | 小猫会做什么 |
| --- | --- |
| 你不理它 | 散步、突然满屏跑、自己推毛线球、追蝴蝶，中间停下来休息、做小动作、打盹 |
| 桌面上有窗口 | 爬到窗口顶上坐着。拖动窗口它跟着走；窗口关掉、最小化或最大化，它就掉下来 |
| 它想找你 | 自己走过来，跟着鼠标玩一会儿再离开。这时的互动和平时一样 |
| 点它，或在它旁边晃鼠标 | 点它一定会过来；晃鼠标它多半会过来，偶尔跑开逗你 |
| 菜单「逗猫 → 叫它过来」 | 马上跑到鼠标旁边 |
| 它挡住了你在看的文字 | 自己走开 |

点击别处、拖动和滚轮都不会打扰它。它在鼠标所在的屏幕上活动；你去了另一块屏幕，它来找你时才会过去。窗口要离屏幕顶部有一定距离，小猫才坐得下。

### 和小老鼠玩

在菜单「指针样式」里选「小老鼠」，鼠标指针会变成一只小老鼠，鼻尖就是点击的位置，手感和普通箭头一样：

| 操作 | 效果 |
| --- | --- |
| 移动鼠标 | 小老鼠迈开小腿奔跑，小猫在后面追 |
| 停下来 | 小猫追上后连拍两下，再用双爪把小老鼠按住，小老鼠趴在猫爪下挣扎 |
| 被按住时移动鼠标 | 小老鼠挣脱逃跑，小猫继续追 |
| 被按住后一直不动 | 小猫松开爪子，和小老鼠做朋友（冒爱心） |
| 单击 | 小猫一爪拍扁小老鼠 |
| 长时间不动 | 小猫睡着，小老鼠也跟着睡着 |

看文字、选字、打字（打字检测仅 X11）和按住鼠标拖动时，小猫不会去抓小老鼠。关闭「趣味互动彩蛋」后，小老鼠只当指针用。

## 菜单设置

- **猫咪花色**：黑猫 / 橘猫 / 三花猫（默认）/ 简州猫
- **猫咪尺寸**、**全局透明度**（20%–100%）
- **指针样式**：绿色逗猫棒（默认）/ 小老鼠 / 小红点激光笔 / 黑色圆点 / 保留系统指针
  - 除「保留系统指针」外，指针会随用途变化：在文字和输入框上变成竖线，缩放窗口或分栏时变成双箭头，移动时变成四向箭头，不可用时变成禁止标志，精确选取时变成十字，颜色和所选样式一致
- **漫游模式**：小猫自己活动，不一直跟随鼠标（默认关闭）
- **逗猫**：喂小鱼干 / 放蝴蝶 / 翻肚皮 / 招手 / 跳舞 / 踩奶
- **互动与跟随**：跟随速度 0.5×–3.0× 或经典跟手；跟随距离 0.50×–3.00×；静止防遮挡（默认开启，鼠标停下后小猫转到旁边，不挡住指针）；毛线球可设为拖动文件时隐藏、始终显示或仅伸爪推动
- **设置**：
  - 刷新率上限：自动高刷（最高 120 Hz）/ 60 FPS / 30 FPS
  - 全屏/游戏自动静默、趣味互动彩蛋、小粉肉垫、走路脚印、选字/输入时自动半透明、开机自启动
  - 语言：跟随系统 / 简体中文 / English
  - 检查并安装更新：只在点击时访问本仓库的 Releases，平时不联网
  - 项目主页 (GitHub)：在浏览器中打开本仓库

设置保存在 `~/.config/catcursor/preferences.txt`；如果程序同目录已有 `preferences.txt`，则优先使用它。

## 命令行

```bash
catcursor --toggle    # 暂停 / 恢复，可以绑定到系统快捷键
catcursor --quit      # 退出
catcursor --help      # 查看全部选项
CATCURSOR_SCALE=1.5 catcursor   # 手动指定缩放
```

## 常见问题

- **Wayland 下小猫不跟随鼠标**：首次安装后还没有注销过。注销并重新登录，再启动猫猫光标。
- **Ubuntu 22.04 下不跟随鼠标**：22.04 自带的 GNOME 42 不支持附带的扩展，请在登录界面选择 “Ubuntu on Xorg”。
- **小猫不变淡、挡住了文字**：确认菜单「设置 → 选字/输入时自动半透明」已勾选。
- **系统光标会不会丢**：程序退出或崩溃时，X server / GNOME 扩展会自动恢复系统光标。

## 从源码构建

```bash
sudo apt install g++ pkg-config libx11-dev libxext-dev libxfixes-dev libxi-dev libxrandr-dev libxcursor-dev libxcomposite-dev libsystemd-dev

# 在 dist_linux/ 下生成 .deb 和便携 .tar.gz
./build_linux.sh

# 自检、性能测试、导出动作样图
./dist_linux/catcursor --self-test
./dist_linux/catcursor --bench 4
./dist_linux/catcursor --render-samples build_linux/samples
```

版本号在 `linux/VERSION`，更新记录在 [`linux/CHANGELOG.md`](linux/CHANGELOG.md)。Ubuntu 版的代码在 `linux/`，与原项目共用 `src/` 里的渲染引擎和动作逻辑。仓库中保留的 Windows / macOS 源码（`src/main.cpp`、`mac/` 等）与原项目一致，仅为方便同步上游更新，本仓库不构建也不发布。

## 开源协议与致谢

- 原项目及 Windows / macOS 版：[Nemo-TuTu/CatCursor-Native](https://github.com/Nemo-TuTu/CatCursor-Native)
- 素材与创意源自 @bitan_builds
- 架构与交互灵感源自 [SpaceX-Vision/CatCursor](https://github.com/SpaceX-Vision/CatCursor)（MIT License，详见 `LICENSE-upstream.txt`）
- 本项目基于 [MIT License](LICENSE) 开源
