<div align="center">

<img src="docs/img/logo-light.svg#gh-light-mode-only" alt="OUIJA!" width="484">
<img src="docs/img/logo-dark.svg#gh-dark-mode-only" alt="OUIJA!" width="484">

<br><br>

**ZX Spectrum 的即时通讯。**<br>
通过 Spectranext 卡带实现大厅、实时在线状态和私聊。<br>
点对点。无需账号。无需自己运行服务器。

[English](README.md) · [Español](README.es.md) · [Français](README.fr.md) · [Deutsch](README.de.md) · [Polski](README.pl.md) · **简体中文** · [日本語](README.ja.md)

<sub>`1.0.0` &nbsp;·&nbsp; ZX Spectrum + Spectranext &nbsp;·&nbsp; GPL-2.0-only</sub>

<br>

<img src="docs/img/hero.gif" alt="OUIJA! 中的一段聊天：输入一条消息，发送，收到确认，然后得到回复" width="768">

</div>

<br>

OUIJA! 是 Spectrum 从未有过的即时通讯软件：九十年代末好友列表的感觉，装进 48K。加载一个磁带文件，你就会进入大厅，和所有做了同样事情的人在一起。看看谁在，邀请别人聊天，同时进行 12 个对话。

[Spectranext](https://docs.spectranext.net) 卡带提供 Wi-Fi 和 TLS。其余一切，从 HTTP 解析器到最后一个像素，都在 Z80 上运行。

<div align="center">

[导览](#导览) &nbsp;·&nbsp; [快速上手](#快速上手) &nbsp;·&nbsp; [操作](#操作) &nbsp;·&nbsp; [更新内容](#更新内容) &nbsp;·&nbsp; [工作原理](#工作原理) &nbsp;·&nbsp; [构建](#从源码构建) &nbsp;·&nbsp; [致谢](#致谢)

</div>

## 概览

<table>
<tr>
<td width="33%" valign="top"><b>128 个联系人</b><br>一个大厅，分为请求、已连接、收藏、其他所有人和已屏蔽几组。</td>
<td width="33%" valign="top"><b>同时 12 个聊天</b><br>每个聊天各自保留草稿、光标和 128 行历史记录。</td>
<td width="33%" valign="top"><b>先征得同意</b><br>在你按下 Y 之前，没人能和你开启聊天。</td>
</tr>
<tr>
<td valign="top"><b>在线状态</b><br>在线、离开或忙碌，除了颜色，还用形状区分。</td>
<td valign="top"><b>4 种主题</b><br>实时切换：只有颜色会变。</td>
<td valign="top"><b>无需托管</b><br>Spectranext 的公共 MATCH 服务负责找人。消息在两台机器之间直接传输。</td>
</tr>
</table>

## 导览

<table>
<tr>
<td width="528"><img src="docs/img/startup.gif" alt="霓虹标志闪烁亮起，随后欢迎卡片依次完成三个连接步骤" width="512"></td>
<td valign="middle"><b>开机即加入</b><br><br>程序加载时，标志像霓虹招牌一样闪烁亮起。接着三步就能进入：卡带表明身份，查明自己的公网地址，然后加入大厅。<br><br>无需注册任何东西。你的身份就是卡带的序列号和你给它起的名字。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>始终在变化的大厅</b><br><br>在你阅读或输入时，有人出现、改变状态、离开。离线的收藏联系人会保留最后已知的显示名称，即使你关掉 Spectrum 再重新加载 OUIJA! 也是如此。<br><br>绿色表示在线，半圆表示离开，带横杠的圆表示忙碌，空心圆环表示离线。角上的圆点标记收藏，信封表示未读消息，叉号表示已屏蔽的联系人。</td>
<td width="528"><img src="docs/img/lobby.png" alt="联系人列表滚动到大厅组和已屏蔽组" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/request.png" alt="来自 Iris 的聊天请求，等待按 Y 或 N" width="512"></td>
<td valign="middle"><b>未经邀请，没人能找你聊天</b><br><br>陌生人无法直接给你发消息。对方先发出请求，名字带着 <code>!</code> 跳到列表顶部，由你按 <kbd>Y</kbd> 或 <kbd>N</kbd> 作答。<br><br>对方总会知道结果：接受、拒绝，或一分钟后仍无应答。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>会记忆的聊天</b><br><br>聊天打到一半先放下，去回复别人再回来：草稿、光标和你正在读的那一行都还在原处。<br><br>每条消息都会显示它的结果。<code>∧</code> 表示仍在途中，<code>&gt;</code> 表示已送达，<code>!</code> 表示失败，失败的消息会回到编辑器。</td>
<td width="528"><img src="docs/img/chat.png" alt="与 Felissa 的聊天已打开，编辑器中有一份草稿" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/scroll.gif" alt="上下滚动聊天历史记录" width="512"></td>
<td valign="middle"><b>回看 128 行</b><br><br>方向键滚动当前聊天的历史记录。滚动时，边框上的四个点显示你所在的位置。<br><br><kbd>CAPS SHIFT</kbd>+<kbd>ENTER</kbd> 返回最新消息。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>一个键搞定其余一切</b><br><br><kbd>EDIT</kbd> 在底行打开菜单：你的状态、所选联系人、视图、主题、设置和帮助。<br><br>不调出它时，它不会碍事。</td>
<td width="528"><img src="docs/img/menu.png" alt="底部菜单停在 USER 组，显示 ADDFAV" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-settings.png" alt="CONFIG，设置选项卡" width="512"></td>
<td valign="middle"><b>设置</b><br><br>时区、主题、启动时的在线状态和联系人筛选在本次会话中生效。<code>NAME</code> 设置大厅里显示的名字。要跳过开场动画，把 <code>LOGO</code> 设为 <code>OFF</code> 并选择 <code>SAVE</code>。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>声音</b><br><br>连接、聊天请求、收藏联系人上线和新消息时，蜂鸣器会发出简短提示音。可以全部关闭，也可以逐个关闭。</td>
<td width="528"><img src="docs/img/config-sounds.png" alt="CONFIG，声音选项卡" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/config-friends.png" alt="CONFIG，已保存好友选项卡" width="512"></td>
<td valign="middle"><b>好友与屏蔽</b><br><br>两者各最多 32 个，保存在卡带上，在同一处管理，即使他们不在大厅中。<br><br>被屏蔽的联系人仍然可见，带有叉号，既不能给你发消息，也不能请求聊天。</td>
</tr>
</table>

<table>
<tr>
<td valign="middle"><b>内置帮助</b><br><br>所需的按键说明只隔一个菜单，就在机器上。</td>
<td width="528"><img src="docs/img/help.png" alt="HELP 面板，列出主要按键" width="512"></td>
</tr>
</table>

<table>
<tr>
<td width="528"><img src="docs/img/about.png" alt="ABOUT 面板，显示版本、作者、许可证和仓库地址" width="512"></td>
<td valign="middle"><b>关于</b><br><br>版本、作者、许可证以及本仓库的地址。</td>
</tr>
</table>

### 主题

<div align="center">

<img src="docs/img/themes.png" alt="一个画面分成四条横带，每条一种主题" width="768">

<sub>一个画面，四套配色：<b>SPCTNX</b>、<b>TERMNL</b>、<b>COMNDR</b> 和 <b>ALTOX</b>。</sub>

<br><br>

<img src="docs/img/themes.gif" alt="同一个聊天依次切换四种主题" width="512">

</div>

## 快速上手

**你需要**

- 一台 ZX Spectrum 48K、128K、+2 或 +3，插有已连上你的 Wi-Fi 的 Spectranext 卡带。卡带会让每种机型都以 48K 模式启动，OUIJA! 只需要这个模式。
- 带有 MATCH 身份的固件。参考版本为 `1.4-5217bab9`。
- 无需其他东西：卡带会从网上加载 OUIJA!。`OuijaZX.tap` 也可以在[最新版本](https://github.com/IgnacioMonge/ouija/releases/latest)页面下载，或者[自行构建](#从源码构建)。

**加载**

在 Spectranext 菜单中选择 **Load Resource URL**，然后输入以下任一地址：

- `https://ignaciomonge.github.io/ouija/` 直接从网上运行 OUIJA!，无需安装任何东西。
- `https://ignaciomonge.github.io/ouija/install/` 把 OUIJA! 安装到卡带自身的存储中并启动它。之后从本地存储启动 `OUIJA.ZX`。要更新时，再次加载该地址即可。

无论哪种方式，你的好友、屏蔽、设置和名字都保存在卡带上。[OUIJA! 页面](https://ignaciomonge.github.io/ouija/)上也有同样的步骤。

如果想手动复制 TAP，请把 `OuijaZX.tap` 放到卡带自身的存储中。Spectranext 文档介绍了如何用它的网页文件浏览器或 `spx` 工具完成：[与电脑同步](https://docs.spectranext.net/development/syncing-with-computer)。然后在 Spectrum 上输入：

```
%fs 0
%tapein "OuijaZX.tap"
LOAD ""
```

也可以从电脑上的文件夹加载。这需要在电脑上运行一个 TNFS 服务器，例如 `tnfsd`；参见[设置挂载](https://docs.spectranext.net/tutorials/setting-up-mounts)。

```
%mount 3,"tnfs://<你的电脑IP>/"
%fs 3
%tapein "OuijaZX.tap"
LOAD ""
```

**设置你在大厅中的名字**

打开 `CONFIG > SETTINGS > NAME` 并按 <kbd>ENTER</kbd>。编辑名字（最多 12 个字符），按 <kbd>ENTER</kbd> 保存，或按 <kbd>BREAK</kbd> 取消。OUIJA! 会在你保持连接的同时向大厅公布这一更改。要重新使用卡带名称，清空该字段并按 <kbd>ENTER</kbd>。

如果两个联系人同名，他们的行会显示不同的标记，例如 `ALEX·0A` 和 `ALEX·0B`。与你同名的联系人也会得到标记。同一个标记会跟随该联系人出现在请求通知和聊天标题中。

**打个招呼**

1. 等待三个连接步骤完成。标题栏变为 `ONLINE`，你的名字出现在标志下方。
2. 用 <kbd>CAPS SHIFT</kbd>+<kbd>6</kbd> / <kbd>7</kbd> 移到某个联系人并按 <kbd>ENTER</kbd>。第一次这样做会发送聊天请求。
3. 聊天打开后，标题会显示双方的名字，例如 `IGNACIO & FELISSA`。输入内容并按 <kbd>ENTER</kbd>。

**如果无法启动**

| 消息 | 处理方法 |
|---|---|
| `No Spectranext. Press ENTER to retry` | 未找到卡带。检查卡带后按 <kbd>ENTER</kbd>。 |
| `No free SRAM. Power off and reload` | OUIJA! 需要卡带冷启动后空闲的 20 个内存页中的 18 个。重新加载会释放上一次加载占用的页，但其他程序可能仍占用部分页。断电重启，并在加载其他任何程序之前先加载它。 |
| `Firmware has no MATCH identity` | 更新卡带固件。 |
| `Saved lists unreadable; retry ONLINE` | 好友、屏蔽列表、设置和已保存的名字存放在卡带的本地 XFS（槽位 0：`/OUIJAZX.FAV`、`/OUIJAZX.BLK`、`/OUIJAZX.CFG`、`/OUIJAZX.NAM`、`/OZFR00.NAM`..`/OZFR1F.NAM`）。确认槽位 0 可用，或备份并删除其中损坏的文件，然后选择 `STATUS` > `ONLINE`。 |

## 操作

在橡胶键盘的 48K 上，<kbd>EDIT</kbd> 是 <kbd>CAPS SHIFT</kbd>+<kbd>1</kbd>，方向键 <kbd>←</kbd> <kbd>↓</kbd> <kbd>↑</kbd> <kbd>→</kbd> 是 <kbd>CAPS SHIFT</kbd>+<kbd>5</kbd> <kbd>6</kbd> <kbd>7</kbd> <kbd>8</kbd>，<kbd>BREAK</kbd> 是 <kbd>CAPS SHIFT</kbd>+<kbd>SPACE</kbd>，<kbd>DELETE</kbd> 是 <kbd>CAPS SHIFT</kbd>+<kbd>0</kbd>。下文中 <kbd>CS</kbd> 代表 <kbd>CAPS SHIFT</kbd>。

| 按键 | 在联系人列表中 | 在聊天编辑器中 |
|---|---|---|
| <kbd>EDIT</kbd> | 打开或关闭菜单 | 打开或关闭菜单 |
| <kbd>↑</kbd> <kbd>↓</kbd> | 移动选择 | 滚动聊天历史记录 |
| <kbd>←</kbd> <kbd>→</kbd> | 向上或向下翻页 | 在草稿中移动光标 |
| <kbd>ENTER</kbd> | 打开聊天，或发送聊天请求 | 发送消息。输入框为空时，跳到最新消息 |
| <kbd>BREAK</kbd> | | 返回联系人列表 |
| <kbd>DELETE</kbd> | | 删除光标前的字符 |
| <kbd>CS</kbd>+<kbd>ENTER</kbd> | | 跳到最新消息 |
| <kbd>CS</kbd>+<kbd>2</kbd> | 优先选中待处理的聊天请求。没有请求时，跳到最后一个有未读消息的联系人，或回到上一个聊天 | 同左 |
| <kbd>Y</kbd> / <kbd>N</kbd> | 接受或拒绝所选的聊天请求 | |

也可以用 <kbd>CS</kbd>+<kbd>3</kbd> / <kbd>4</kbd> 或 <kbd>SYMBOL SHIFT</kbd>+<kbd>Q</kbd> / <kbd>W</kbd> 滚动历史记录，<kbd>SYMBOL SHIFT</kbd>+<kbd>I</kbd> 或 <kbd>E</kbd> 返回最新消息。

### 菜单

<kbd>EDIT</kbd> 打开菜单。<kbd>←</kbd> <kbd>→</kbd> 切换分组，<kbd>↑</kbd> <kbd>↓</kbd> 浏览该组的操作，<kbd>ENTER</kbd> 执行屏幕上显示的那一项，<kbd>EDIT</kbd> 或 <kbd>BREAK</kbd> 关闭菜单。

| 分组 | 操作 |
|---|---|
| `STATUS` | `ONLINE` 或 `DISCNT`、`AWAY`、`BUSY` |
| `USER` | `ADDFAV` 或 `REMFAV`、`BLOCK` 或 `UNBLCK`、`FORGET`、`CLOSE`。作用于所选联系人。 |
| `VIEW` | `ALL`、`FAVS` |
| `THEME` | `SPCTNX`、`TERMNL`、`COMNDR`、`ALTOX` |
| `CONFIG` | 设置、声音、已保存的好友和已屏蔽的联系人 |
| `INFO` | `HELP`、`ABOUT` |

`CLOSE` 释放一个聊天，并丢弃其历史记录和草稿。`FORGET` 还会把该联系人从你的列表中移除。`BLOCK` 让联系人保持可见，并拦截其消息和请求。

## 更新内容

每个版本都会在这里有自己的条目。完整列表采用 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/) 格式，见[更新日志](CHANGELOG.md)（英语）。

### 1.0.0 · 2026-12-11

第一个公开版本。

- **大厅与在线状态。** 最多 128 个联系人，分组并实时更新。在线、离开和忙碌。
- **聊天请求。** 只有双方都同意，聊天才会开始。请求最多等待一分钟，并且总会得到答复。
- **12 个聊天，每个 128 行。** 历史记录保存在卡带内存中，每个聊天都会恢复其草稿和阅读位置。
- **好友与屏蔽列表**保存在卡带上，各 32 个。
- **自定义名字。** 最多 12 个字符，在 CONFIG 中设置并向大厅公布。聊天标题显示双方的名字。
- **同名可区分。** 同名的联系人会带上类似 `ALEX·0A` 的标记。
- **CONFIG。** 时区、启动时的在线状态、筛选、主题、声音和可选的启动标志。保存设置，下次启动时继续使用。
- **霓虹启动画面。** 客户端加载时，标志闪烁亮起。
- **声音。** 蜂鸣器提示连接、请求、收藏联系人和消息。
- **四种主题**，实时切换。
- **滚动标记。** 历史记录滚动时，聊天边框上的四个点显示你的位置。
- **帮助与关于**，在机器上即可查看。

## 工作原理

```mermaid
flowchart LR
    A["ZX Spectrum<br/>Spectranext + OUIJA!"]
    B["ZX Spectrum<br/>Spectranext + OUIJA!"]
    M[("Spectranext MATCH<br/>公共服务")]
    A -->|"HTTPS: 大厅、在线状态、配对"| M
    B -->|"HTTPS"| M
    A <-->|"UDP: 消息、回执、保活"| B
```

每台机器通过 HTTPS 向 Spectranext 的公共 MATCH 服务报到，并读回还有谁在。只要有人发起聊天请求，MATCH 就会立即把双方的公网 IP 地址和 UDP 端口（通过 STUN 获得）返回给彼此——这发生在按 Y/N 同意之前，即使对方已被屏蔽也不例外——而客户端只会在你按下 Y 后才打开聊天并接收消息。从那以后，消息通过 UDP 直接从一台 Spectrum 发往另一台，每条都由回执确认。

没有 OuijaZX 服务器。这让它保持简单，也决定了它的限制：

- **对等端之间没有加密，也没有经过验证的身份。** MATCH 只负责路由，不做认证。屏蔽可以拦住正常请求，但无法阻止伪造自己序列号的人；冒充收藏联系人还能改写其缓存在 XFS 上的名字。
- **需要一条直接的 UDP 路径。** 没有中继。同一路由器后面的两台机器，只有在路由器支持 UDP hairpinning（回环）时才能连接。
- **历史记录只保留到会话结束。** 它保存在卡带的 RAM 中，断电或复位后就会消失。好友、屏蔽列表、设置和已保存的名字保存在 XFS 槽位 0 中。
- **没有离线信箱。** 双方都必须在线。
- **你可以输入 118 个字符**，分布在两行输入行中。写满后，删除一个字符才能腾出空间。收到的消息最多可包含 120 个字符。消息以大写字母显示，界面为英文。

## 从源码构建

你需要 Python 3.11、GNU make、位于 `PATH` 中的 [z88dk](https://github.com/z88dk/z88dk)，以及包含提交 `7b5440e`（SDK 0.15.0）的 [SpectraNext SDK](https://github.com/IgnacioMonge/SpectraNext) 检出副本。

```sh
python tools/build.py --spectranext ../SpectraNext
```

生成结果是 `build/OuijaZX.tap`，卡带和模拟器用的是同一个文件。可用 `--name`、`--service`、`--stun`、`--stun-port` 和 `--utc-offset` 进行定制。

[开发指南](docs/desarrollo.md)（西班牙语）介绍了打过补丁的 FuseX 模拟器、无需手动输入的测试循环、测试对端和各测试套件。

## 文档

| 文档 | 内容 |
|---|---|
| [更新日志](CHANGELOG.md) | 每个版本带来的变化，采用 Keep a Changelog 格式。英语。 |
| [开发指南](docs/desarrollo.md) | 构建、模拟器、测试循环和验证。西班牙语。 |
| [产品档案](specs/ouijazx.md) | 需求、决策、测量数据和覆盖情况。西班牙语。 |
| [Spectranext 后端说明](docs/spectranext-backend.md) | 卡带做什么，以及哪些调用会阻塞。英语。 |
| [第三方代码](THIRD_PARTY.md) | 复用组件的来源和许可证。西班牙语。 |

## 致谢

OUIJA! 建立在前人的工作之上：

- **[SpecTalkZX](https://github.com/IgnacioMonge/spectalkzx)**：屏幕渲染器、通知栏和键盘读取。
- **[Shatranj](https://github.com/IgnacioMonge/shatranj)**：底部菜单引擎和大厅选择器。
- **Bow Commander**，作者 Shrek / MB Maniax：64 列字体。
- **Ikkle-4**，作者 Jack Oatley：菜单和通知使用的 4 像素字体。
- **ZX0**，作者 Einar Saukas：屏幕边框和代码覆盖层（overlay）的压缩。
- **Spectranext**：卡带、其固件和 SDK，以及公共 MATCH 服务。
- **[FuseX](https://github.com/speccytools/fusex)**：用于测试的模拟器。

各组件的修订版本、许可证以及改编内容见 [THIRD_PARTY.md](THIRD_PARTY.md)。

## 许可证

Copyright © 2026 M. Ignacio Monge García.

OUIJA! 是自由软件，依据 [GNU 通用公共许可证第 2 版](LICENSE)（GPL-2.0-only）发布。

<div align="center">
<br>
<sub>OUIJA! 是横幅上的名字。OuijaZX 是开发名称，用于二进制文件和各类文件。</sub>
</div>
