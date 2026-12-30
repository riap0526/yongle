[English](../../README.md) | [繁體中文](../zh-TW/README.md) | **简体中文**

> 这是英文版 README 的翻译，内容以[英文版](../../README.md)为准。对应的英文版：Yongle 0.3.0。
>
> Yongle 不支持任何中文版的 *Emperor: Rise of the Middle Kingdom*（中文名：《皇帝：龙之崛起》），需要配合 GOG 英文版使用。我们正在规划自己重新翻译的汉化，目前还没有确定的发布时间。如果你愿意贡献汉化，欢迎联系我们。

# <img src="../../icon/icon.png" width="48" align="absmiddle" alt=""> Yongle

**为 *Emperor: Rise of the Middle Kingdom*（2002）带来现代化的画面显示，玩起来也更方便。**

| 平台            | 最新版本                                                                                                                                               |
| --------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------ |
| Windows 10 / 11 | [![Download](https://img.shields.io/github/v/release/riap0526/yongle?label=Download&color=0a7bbb)](https://github.com/riap0526/yongle/releases/latest) |

在发布页面下载 **`yongle-<version>.zip`**，不要下载“Source code (zip)”：源代码里没有 `ddraw.dll`。然后看[安装](#安装)。

Yongle 让原版游戏适合现在的电脑，而且不改动游戏安装的文件。它支持任何分辨率，还有放大文字和菜单、城市缩放、大得多的城市等功能。大部分功能都可以在 Options 窗口里调整，之后的版本也会继续增加功能。

和这一系列城市建造游戏的其他社区项目一样，它用历史人物命名：永乐皇帝（Yongle）是下令修建紫禁城的明朝皇帝。

**语言：** 英文。目前还没有语言包，但你可以[自己做一个](../LANGUAGE_PACKS.md) (English)。

如果你也玩 *Zeus + Poseidon*，你可能也会喜欢姊妹项目 [Pericles](https://github.com/riap0526/pericles)：它和 Yongle 用同一套引擎、同样的设计理念。

![使用 Yongle 的 2560×1440 城市画面（显示缩放 100%）](../../screenshots/city-1440p.webp)
*使用 Yongle 的 2560×1440 城市画面，显示缩放 100%。点击任何一张截图可以查看原尺寸。*

<details>
<summary>对照：原版游戏的 1024×768</summary>

![原版游戏的 1024×768](../../screenshots/compare-1024.webp)

</details>

## 功能与 Roadmap

每项功能的说明与截图见 **[docs/zh-CN/FEATURES.md](FEATURES.md)**。

接下来的 Roadmap 与之后要做的事见 **[docs/ROADMAP.md](../ROADMAP.md)** (English)。

每个版本改了什么见 **[CHANGELOG.md](../../CHANGELOG.md)** (English)。

- **不切换显示模式：** 游戏在无边框的全屏窗口里以桌面分辨率运行，画面放大后依然清晰。
- **流畅的画面**：画面按显示器的刷新率更新，游戏本身的速度不变。
- **任何分辨率：** 侧栏、顶栏、城市和对话框都适应你的屏幕，显示缩放（100–300% 或 *Auto*）可以让所有东西都变大，包括菜单和加载画面。
- **侧栏下方的游戏速度、暂停与信息**：游戏画面高于约 820 像素时会出现。
- **色盲模式**：放置建筑时的预览改用色盲更容易分辨的颜色（Options > Video > City）。
- **菜单、加载画面和帝国地图**显示在一个框里，背景是模糊的城市画面。
- **窗口模式**（F5 或 Alt+Enter）。窗口可以调整大小，游戏会记住它的大小和位置。
- **平滑滚动**城市画面，每一档滚动速度设置都有稳定的速度。
- **城市缩放**：用鼠标滚轮（50–150%，地图比较小时范围也比较小），以光标为中心。按鼠标中键回到 100%。
- **拖动滚动**：按住鼠标中键移动。
- **Options 窗口**（F6）：游戏的设置和 Yongle 的设置放在一起。
- **语言包：** 把翻译放进 `languages` 文件夹，再到 Options 窗口选择语言，游戏进行中也可以切换。目前还没有附带语言包。
- **重新绑定按键**：几乎每个按键都可以改，每个动作可以设两个按键。
- **Esc 关闭窗口**，在城市里打开**暂停菜单**。
- **更大的城市：** 建筑可以远远超过 4,000 座；能同时出现在地图上的人物和动物，大约是原版的四倍。
- **更好的存档管理：** 更大的读档、存档与删除窗口，可以排序与筛选；预览选中的存档（地图、日期、人口与资金）；名称框可以复制粘贴；删除的存档会移到回收站；存档可以导出给原版游戏使用。
- **Difficulty 和 Auto defend** 放进 Options：游戏本来就有这两项，但从来不让你改。
- **稳定的游戏速度：** 原版在大城市、高分辨率时会比你设置的速度慢，现在会保持你设置的速度；100% 也改成固定的速度（比 90% 快一档），不再是电脑画得多快就跑多快。
- **声音：** 主音量；切换到其他程序时，音乐和音效会暂停；环境音效以稳定的频率播放；还有原版从来没有播放过的自然音效。
- **截图**（F11）、**整个城市和小地图的截图**（F10、Shift+F10），以及**问题报告**（F12）。

## 工作原理

Yongle 的程序代码都在 `ddraw.dll` 这一个文件里，游戏启动时会从游戏文件夹加载它。安装时一起复制的还有设置文件，以及让日志能写出错误细节的文件。游戏进行时，Yongle 也会生成自己的文件，例如日志和截图（见[文件在哪里](FAQ.md#yongle-的文件在哪里)）。

Yongle 用自己的 DirectDraw（通过 SDL3 使用 Direct3D 11 或 9）取代游戏原本的 DirectDraw，而且只在内存里修改原版的 `Emperor.exe`。游戏安装的文件不会被修改。存档时，Yongle 会存成自己的格式（`.svx`）。大部分存档都可以在读档窗口里导出一份给原版游戏用的 `.sav`，但曾经超过原版上限的城市不能导出，就算之后缩小了也一样。Yongle 的某个功能遇到错误时，那个功能会自动关闭，游戏按原版的方式继续运行。

想回到原版游戏时，如果战役进行到一半，请先打完，因为有些关卡会沿用前面关卡的城市。接着导出你想保留的存档，再删除 `ddraw.dll`（完整的步骤见 [FAQ](FAQ.md#我的存档安全吗可以回到原版游戏吗)）。长期目标是完整地重新实现整个游戏，不再需要 `Emperor.exe`。

**原版的美术保持原样：** Yongle 只使用游戏自己的图像，不使用 AI 生成或 AI 放大的图像。游戏字体没有的文字（例如中文），用语言包附带的字体显示。

## 系统要求

- **英文版**的 *Emperor: Rise of the Middle Kingdom*，版本 1.0.1.0。开发和测试用的是 **GOG 版**（`Emperor.exe` SHA256 `6373328bfc5c4886d9abc9544eb706e89e7d465b18176ea8205fe27aaee53c0e`）。GOG 只卖英文版。Yongle 不支持中文版。
- 请使用未经修改的 `Emperor.exe`：被其他工具修改过的 exe（例如宽屏补丁）可能无法使用，或导致问题。如果用的不是上面那个 `Emperor.exe`，Yongle 启动时会在屏幕上方显示“Untested Emperor.exe”20 秒（见 [FAQ](FAQ.md#yongle-支持哪些版本的-emperor)）。
- Windows 10 或 11，以及支持 Direct3D 11 的显卡。

## 安装

1. 从[最新版本](https://github.com/riap0526/yongle/releases/latest)下载 `yongle-<version>.zip`（不是“Source code (zip)”）并解压。`ddraw.dll` 没有数字签名，所以杀毒软件或 SmartScreen 可能会发出警告；你可以用发布页面上的 SHA256 核对 zip。
2. 把 `ddraw.dll`、`ddraw.syms`（让日志（.log）能写出错误的细节）和 `emperor_engine.ini`（设置）复制到游戏文件夹（有 `Emperor.exe` 的那个文件夹）。如果文件夹里已经有其他工具的 `ddraw.dll`（cnc-ddraw、dgVoodoo 等），先备份：同时只能使用一个。
3. 按平常的方式启动游戏。

**升级：** 替换 `ddraw.dll` 和 `ddraw.syms`，保留你的 `emperor_engine.ini`；Yongle 第一次启动时会把它更新到最新。

**卸载：** 战役玩到一半时，先把它玩完。然后导出你想保留的存档（两件事的说明都在 [FAQ](FAQ.md#我的存档安全吗可以回到原版游戏吗)），再删除 `ddraw.dll`。Yongle 还会创建哪些文件、放在哪里，也见 **[FAQ](FAQ.md)**。

## 按键

Yongle 的按键（默认值）：

| 按键            | 动作                                                                               |
| --------------- | ---------------------------------------------------------------------------------- |
| Esc             | 关闭窗口或返回上一层。在城市里：取消建造工具，或打开暂停菜单。在主菜单：退出游戏（会先询问） |
| F6              | 打开/关闭 Options                                                                  |
| F5 或 Alt+Enter | 在全屏和窗口之间切换                                                               |
| F10             | 整个城市的截图，保存到 `shots\`                                                    |
| Shift+F10       | 小地图的截图，保存到 `shots\`                                                      |
| F11             | 截图，保存到 `shots\`                                                              |
| F12             | 问题报告（画面看起来不对时）                                                       |
| Insert          | 打开/关闭调试面板                                                                  |
| 鼠标滚轮        | 光标在城市上：放大和缩小。光标在侧栏上：切换建筑类别，和原版一样                   |
| 鼠标中键        | 光标在城市上：按住并移动可以拖动城市；单击回到 100%                               |

游戏本身的按键和原版一样。这些按键几乎都可以在 **Options > Hotkeys** 里更改，上面 Yongle 的按键也可以，每个动作还可以再设第二个按键。不能更改的有：多人游戏和开发者用的按键、输入文字时用的按键，以及 Esc、Enter、F5、Alt+Enter、鼠标滚轮和鼠标中键。

## 设置

大部分设置在 **Options** 里（在主菜单、城市的 Options 菜单里，或按 F6），和游戏本身的选项放在一起。**调试面板**（Insert）有测试用的设置，以及画面出问题时用来修正的设置。Yongle 的所有设置也都在 `emperor_engine.ini` 里，每一项都有说明；文件或某个设置不存在时，就用默认值。

## 已知问题

想知道 Yongle 的文件在哪里，或片头动画、渲染器的事？请先看 **[FAQ](FAQ.md)**。

完整列表在 **[docs/KNOWN_ISSUES.md](../KNOWN_ISSUES.md)** (English)。要点：

- 在笔记本电脑和比较慢的电脑上，**调高显示缩放**（或用 *Auto*）对性能的帮助最大，因为游戏会用比较低的分辨率来绘制。
- 自己把游戏复制到 `C:\Program Files (x86)` 下时：Yongle 自己的文件（设置、日志等）在 **`Documents\My Games\Yongle`**，不在游戏文件夹里。用 GOG Galaxy 安装的游戏会把文件留在游戏文件夹（见 [FAQ](FAQ.md)）。
- 目前只在 AMD 显卡和 Intel 集成显卡上测试过；NVIDIA 显卡、真正的 4K 显示器和多显示器都还没有测试过。
- 目前不支持多人游戏（见 [FAQ](FAQ.md#多人游戏可以用吗campaign-creator-呢)）。

## 报告问题

请在 GitHub 用 [**Bug report** 表单](https://github.com/riap0526/yongle/issues/new/choose)报告问题。简单来说：先关闭游戏，删除 Yongle 文件夹里的 `ddraw_proxy.log`（游戏文件夹，或 `Documents\My Games\Yongle`；见 [FAQ](FAQ.md)），再启动游戏、重现问题，看到问题的那一刻按 **F12**，然后附上新的 `ddraw_proxy.log`、`shots` 文件夹里文件名开头是 `report` 的图片，以及你的 `emperor_engine.ini`，并写明你做了什么、看到了什么、你的屏幕分辨率、Windows 版本和显卡。

## 构建与参与贡献

工具、构建步骤、离线测试和代码结构见 **[docs/BUILDING.md](../BUILDING.md)** (English)。

怎样提出修改，以及贡献要遵守的规则，见 **[CONTRIBUTING.md](../../CONTRIBUTING.md)** (English)。

怎样把游戏和 Yongle 翻译成你的语言，见 **[docs/LANGUAGE_PACKS.md](../LANGUAGE_PACKS.md)** (English)。

## 致谢

- **[Augustus](https://github.com/Keriew/augustus)** 和 **[Julius](https://github.com/bvschaik/julius)**（都是 AGPL-3.0）：Yongle 的平滑滚动和存档用了两者的代码。许多功能也以 Augustus 为范本。
- **[OpenRCT2](https://github.com/OpenRCT2/OpenRCT2)** 和 **[Akhenaten](https://github.com/dalerank/Akhenaten)**：从原版程序内部着手的做法，以及怎么读取游戏自己的图像。
- *Emperor: Rise of the Middle Kingdom* 由 BreakAway Games 和 Impressions Games 制作，Sierra 发行。

完整的清单在 **[docs/CREDITS.md](../CREDITS.md)** (English)：其他项目和库、图标、译者，以及报告问题或提出建议的人。

## 免责声明

Yongle 是非官方的爱好者项目，和 *Emperor: Rise of the Middle Kingdom* 的版权方没有关系，也没有得到他们的认可。你需要自己拥有这款游戏；Yongle 不包含游戏的任何文件。

开发时使用了 AI 协助。每个开发阶段的成果，发布前都会在游戏里实际试玩。使用风险自负，并请备份你的存档。

## 许可证

Yongle 采用 **GNU Affero General Public License v3.0** 许可证，见 [LICENSE](../../LICENSE) (English)。第三方组件保留各自的许可证，见 [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md) (English)。
