# codex-proxy-switcher-qt (Qt 跨平台版)

用 Qt 6 + CMake 重写的 [hloolx/codex-proxy-switcher-win](https://github.com/hloolx/codex-proxy-switcher-win)，
把原来只面向 Windows 商店版 Codex 的启动器，做成 Windows / macOS / Linux 三平台同一套代码、同一套界面的工具。

核心行为保持不变：**启动 Codex 前，只在它自己的进程链上注入代理环境变量，启动后立即恢复，不修改系统全局代理。**

## 下载 / Download

Windows x64 免安装版，解压即用，目标机器不需要装 Qt，也不需要 .NET 运行时：

**[下载 CodexProxySwitcher-0.0.1-win-x64-mingw.zip](https://github.com/tzhang1119/codex-proxy-switcher-qt/releases/download/v0.0.1/CodexProxySwitcher-0.0.1-win-x64-mingw.zip)**（14.1 MB）

- 版本列表与更新记录：[Releases](https://github.com/tzhang1119/codex-proxy-switcher-qt/releases)
- SHA256：`A73362C9D11526AB71D1D427EBDA953060E30537D04394E1E3D9DE8A3514C5F6`

下载后可自行校验：

```powershell
Get-FileHash .\CodexProxySwitcher-0.0.1-win-x64-mingw.zip -Algorithm SHA256
```

> 包未做代码签名，首次运行若被 SmartScreen 拦截，点「更多信息」→「仍要运行」即可。

目前只提供 Windows x64 构建，macOS / Linux 请按下方「构建」一节自行编译。

************************************
我已经把项目的目录变为C:\0prs\codex-start-pre-proxy项目
请调整:
1. 去掉"启动目标"的标签,把"手动指定"下拉框的列表增加"系统默认"的选项,且默认是 "系统默认" ,并把位置调整到最左侧(原来的"启动目标"的标签位置);
2. 把"重新检测"下面的"路径名"标签改为只读可复制的编辑框,并放到"重新检测"按钮的左侧,且充满原"手动指定"下拉框右侧边至"重新检测"的左侧边的所有位置,三个空间在同一位置;
3.把 "原生启动" 和 "代理启动"的背景颜色互调,且默认是  "代理揿动"

4.在"原生启动"的下一行增加一个带边框的groupbox,该groupbox仅仅在windows下显示
5.在groupbox的首行 "浏览目录"按钮,右侧只读可复制的编辑框,为空时默认是$HOME,下次记录键值term-path的在配置文件里,作为下次启动时的默认值
6.groupbox的下一行增加一个含代理的checkbox(默认时选中)和两个按钮 "启动终端" 和 "启动终端-管理",功能都是启动一个终端
   达到  Start-Process wt -Verb RunAs -ArgumentList "-d", ${term-path} 的效果

*****************************


## 和原版的区别

| | 原版 (.NET 9 / WinForms) | 本项目 (Qt 6 / C++17) |
|---|---|---|
| 平台 | 仅 Windows | Windows / macOS / Linux |
| 界面 | WinForms 原生控件 | Qt Widgets，自绘图标 + 托盘常驻 |
| 配置 | `%APPDATA%\CodexProxySwitcher\settings.json` | 同路径（Windows），其余平台走各自的标准配置目录 |
| 启动方式 | AppUserModelID 激活 + 临时改用户环境变量 | 三平台各自的后端，见下 |
| 依赖 | 需要 .NET 9 运行时（或自包含包） | 无额外运行时，windeployqt / macdeployqt 收全依赖 |
| 授权 | MIT | MIT |

## 功能

- **多预设管理**：每个预设含名称、地址、端口、`NO_PROXY`，下拉框切换，托盘菜单也能切
- 首次运行输入本地代理端口，写入 `settings.json`，之后自动读取（旧版单端口配置会自动迁移成预设）
- **手动指定 Codex 位置**：Codex 装在非默认路径时，用「手动指定」选可执行文件或安装目录；可随时「恢复自动检测」
- **命令行模式**：`--launch proxy|native`、`--preset`、`--port`、`--host`、`--path`、`--list`、`--detect`，带退出码，方便写进脚本或快捷方式
- 「原生启动」：不注入任何变量，按系统默认网络环境启动
- 「代理启动」：用当前预设注入 `HTTP_PROXY` / `HTTPS_PROXY` / `ALL_PROXY` / `NO_PROXY`
- 自动探测 Codex 安装位置（Windows 走 MSIX 包查询，macOS 走 .app 查找，Linux 找 `codex` 命令）
- **开机自启**：勾选即生效，登录后以 `--minimized` 启动，直接驻留托盘
- 单实例运行，第二次启动只唤起已有窗口
- 系统托盘常驻，关闭窗口最小化到托盘
- 一键创建桌面快捷方式（lnk / 符号链接 / .desktop）
- 界面内可随时改端口，运行日志留痕

## 预设

配置里保存的是一个数组，`activePreset` 指向当前选中项：

```json
{
  "schema": 3,
  "presets": [
    { "name": "本地 Clash", "scheme": "http", "host": "127.0.0.1", "port": 7897, "noProxy": "localhost,127.0.0.1,::1" },
    { "name": "公司代理",   "scheme": "http", "host": "10.0.0.8",  "port": 3128, "noProxy": "localhost,127.0.0.1,::1,.corp.internal" }
  ],
  "activePreset": 0,
  "configured": true,
  "manualCodexPath": "",
  "ProxyScheme": "http",
  "ProxyHost": "127.0.0.1",
  "ProxyPort": 7897,
  "ProxyUrl": "http://127.0.0.1:7897",
  "DesktopShortcutPrompted": false
}
```

`scheme` 支持 `http` / `socks5`，界面上没有暴露，需要时直接改 JSON。
文件末尾那组 PascalCase 键是**给原版 .NET 工具双写**的（见「配置位置」），不用手改。

操作约定：

- 切换预设 → 立刻把该预设的地址/端口/NO_PROXY 载入输入框，并写回 `activePreset`
- 改完输入框点「保存」，或者直接点启动 → 启动前会自动把输入框内容同步进当前预设（所见即所用）
- 「新建」以当前输入框的值复制一份，只额外填个名字
- 「删除」至少保留一个预设
- 托盘右键菜单里的「切换预设」与下拉框双向同步

## 手动指定 Codex 位置

自动探测的前提是 Codex 按官方默认方式安装。以下情况需要手动指定：

- Codex 装在非默认盘符或自定义目录
- 绿色版 / 便携版
- 自动探测把 Codex 的**运行时依赖包**（`OpenAI.CodexPrimaryRuntime.*`，`IsFramework=True`）误判成了主程序

点「手动指定」后可选「选择可执行文件」（`Codex.exe` / `.app`）或「选择安装目录」，工具会在目录里按
`Codex.exe` → `app/Codex.exe` → 名字含 `codex` 的 exe 依次找（macOS 支持 `.app` 包，Linux 支持 `codex` 可执行文件）。
选错了点「恢复自动检测」即可。手动路径存进 `manualCodexPath`，在 Windows 上走 `CreateProcessW` + 自建环境块，
不碰注册表，副作用最小。

## 命令行模式

不带参数是图形界面；带了参数就走命令行（不加载图形平台插件，可在无桌面环境和脚本里用）：

```bash
# 列出预设
CodexProxySwitcher --list

# 只探测 Codex 在哪，不启动
CodexProxySwitcher --detect

# 用当前预设以代理模式启动
CodexProxySwitcher --launch proxy

# 指定预设 + 临时改端口（不写回配置）
CodexProxySwitcher --launch proxy --preset "公司代理" --port 8080

# 临时指定 Codex 位置
CodexProxySwitcher --launch proxy --path "D:\\Apps\\Codex\\Codex.exe"
```

| 退出码 | 含义 |
|---|---|
| 0 | 成功 |
| 1 | 启动失败（目标进程没起来） |
| 2 | 参数错误，或没找到 Codex |

Windows 下程序是 GUI 子系统，启动时会 `AttachConsole` 接回父控制台再输出，所以 `exe --list` 在 cmd / PowerShell 里能直接看到结果，
`exe --list > out.txt` 之类的重定向也不会被截断。macOS / Linux 走标准 stdout。

## 三平台的实现差异（这是真正的工作量所在）

同一个「注入代理」的需求，三个平台的可行路径完全不同：

**Windows** — Codex 是 MSIX 商店应用，`C:\Program Files\WindowsApps` 下的 exe 直接执行会「拒绝访问」，
而且 Electron 的路径/参数解析会出问题。只能用 `IApplicationActivationManager::ActivateApplication`
按 AppUserModelID 激活，而这条接口**不接受自定义环境块**。所以只能：写 `HKCU\Environment` →
广播 `WM_SETTINGCHANGE` → 激活 → 等 1.5 秒 → 还原原值。窗口期内确实存在极短的全局可见时间，这是绕不过去的。
非商店版（独立安装的 exe）则走 `CreateProcessW` + 自建环境块，干净无副作用。

**macOS** — Codex 是普通 `.app`，最干净的做法是直接执行包内 `Contents/MacOS/<可执行文件>`，
用 `env(1)` 前缀带上变量，环境变量只作用于这个进程。`open -a` 这条路不传环境变量，只作兜底。

**Linux** — 官方没有桌面端，只有 CLI。所以后端变成「生成一个导出变量后 `exec codex` 的脚本，
再按终端类型（gnome-terminal / konsole / xfce4-terminal / xterm …）用对应的 `-e` / `--` 参数拉起来」。

## 开机自启

三平台各自用系统原生机制，没有自建守护进程：

| 平台 | 落地位置 | 方式 |
|---|---|---|
| Windows | `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\CodexProxySwitcher` | 注册表 Run 键，值形如 `"C:\...\CodexProxySwitcher.exe" --minimized` |
| macOS | `~/Library/LaunchAgents/io.github.codexproxyswitcher.plist` | LaunchAgent，`RunAtLoad=true`；勾选后立即 `launchctl bootstrap` 生效 |
| Linux | `~/.config/autostart/codex-proxy-switcher.desktop` | XDG autostart，`X-GNOME-Autostart-enabled=true` |

勾选/取消都只写当前用户级别，不需要管理员权限。所有入口统一带 `--minimized`：

- 启动时不调用 `show()`，只创建托盘图标，静默驻留
- 如果系统托盘不可用，则退化为正常显示窗口（避免程序“启动了但看不见”）
- 若已有实例在跑，自启触发的第二个实例不会弹窗，直接退出

## 目录结构

```
codex-proxy-switcher-qt/
├── CMakeLists.txt
├── src/
│   ├── main.cpp              # 入口：先判命令行，再决定用 QApplication 还是 QCoreApplication
│   ├── cli.h/.cpp            # 命令行模式：参数解析、控制台接管、退出码
│   ├── mainwindow.h/.cpp     # 界面、托盘、预设管理、手动指定、异步调度
│   ├── settings.h/.cpp       # JSON 配置持久化 + 预设列表 + 旧格式迁移/双写
│   ├── autostart.h/.cpp      # 三平台开机自启
│   ├── launcher.h            # 平台后端接口（含 setManualTarget）
│   ├── launcher.cpp          # 平台工厂
│   ├── launcher_win.cpp      # MSIX 激活 + 环境变量注入/还原 + 手动路径
│   ├── launcher_mac.cpp      # .app 包内可执行文件 + env
│   ├── launcher_linux.cpp    # 终端 + 脚本
│   ├── shortcut.h/.cpp       # 三平台桌面快捷方式
│   └── appicon.h/.cpp        # 运行期绘制图标
└── packaging/
    ├── build-windows.ps1        # MSVC 路线
    ├── build-windows-mingw.ps1  # MinGW + Ninja 路线（不需要装 VS）
    ├── build-macos.sh
    ├── build-linux.sh
    └── Info.plist.in
```

## 构建

### Windows

两条路线任选，都不需要额外装 .NET：

**路线 A：Qt 官方 MinGW 套件 + Ninja（不装 Visual Studio，本仓库实测通过）**

```powershell
.\packaging\build-windows-mingw.ps1 -QtKit C:\Qt\6.8.1\mingw_64 -Zip
```

脚本会自动在 `C:\Qt\Tools` 下找 `CMake_64` / `Ninja` / `mingw*`，构建、`windeployqt` 部署到 `dist\`，
加 `-Zip` 时额外打包 `CodexProxySwitcher-win-x64-mingw.zip`。

手动构建：

```powershell
$q='C:\Qt'
$env:PATH="$q\Tools\CMake_64\bin;$q\Tools\Ninja;$q\Tools\mingw1310_64\bin;$q\6.8.1\mingw_64\bin;$env:PATH"
cmake -S . -B build-mingw -G Ninja "-DCMAKE_BUILD_TYPE=Release" "-DCMAKE_PREFIX_PATH=$q/6.8.1/mingw_64"
cmake --build build-mingw
```

> 注意 `-D` 参数整体加引号：Windows PowerShell 5.1 里不加引号的 `-DXXX=$var` 可能被当字面量传进去。

**路线 B：Visual Studio 2022 + MSVC**

```powershell
.\packaging\build-windows.ps1 -QtDir C:\Qt\6.8.1\msvc2022_64
```

两条路线的产物都在 `dist\`，`windeployqt --compiler-runtime` 会把 Qt DLL 与编译器运行时一起收进去，目标机器不需要装 Qt。

### 用 qmake / Qt Creator 打开（可选）

工程目录的**上一级**有一个 `codexStartPreProxy.pro`，它指向本目录的 `src/`，功能与 `CMakeLists.txt` 等价：

```powershell
mkdir build-qmake; cd build-qmake
C:\Qt\6.8.1\mingw_64\bin\qmake.exe ..\codexStartPreProxy.pro
C:\Qt\Tools\mingw1310_64\bin\mingw32-make.exe -j
# 产物：build-qmake\bin\CodexProxySwitcher.exe
```

Qt Creator 里直接「打开文件」选这个 `.pro`，选 `mingw_64` 套件即可编译运行。
中间产物都落在 `build-qmake/`（`bin` / `obj` / `moc`），不会弄脏源码目录。

### macOS

```bash
brew install qt cmake          # 或使用官方 Qt 安装器
./packaging/build-macos.sh /opt/homebrew/opt/qt
```

产物：`dist/CodexProxySwitcher.app`。首次运行若被 Gatekeeper 拦，执行
`xattr -dr com.apple.quarantine dist/CodexProxySwitcher.app`。

### Linux

```bash
sudo apt install build-essential cmake qt6-base-dev libgl1-mesa-dev
./packaging/build-linux.sh
```

产物：`dist/CodexProxySwitcher`，可直接运行或自行用 linuxdeploy 打成 AppImage。

## 配置位置

| 平台 | 路径 |
|---|---|
| Windows | `%APPDATA%\CodexProxySwitcher\settings.json` |
| macOS | `~/Library/Application Support/CodexProxySwitcher/settings.json` |
| Linux | `~/.config/CodexProxySwitcher/settings.json` |

Windows 上刻意不走 `QStandardPaths::AppConfigLocation`：它指向 `%LOCALAPPDATA%`，而原版 .NET 工具用的是
`%APPDATA%`（Roaming）。只有落在同一个文件，才能读到原版配置，也才能被原版读到。

**与原版共存**：读取时按键名**大小写无关**匹配，所以原版的 `ProxyPort` / `ProxyHost` / `ProxyScheme` 都能识别；
首次读到旧版单端口配置时自动迁移成一个预设（并置 `configured=true`，不再弹首次配置）；
保存时写 `schema: 3` 的 `presets[]`，**同时双写** `ProxyScheme` / `ProxyHost` / `ProxyPort` / `ProxyUrl` /
`DesktopShortcutPrompted`，两个版本交替打开也不会互相清空设置。

字段：`presets[]`（`name` / `scheme` / `host` / `port` / `noProxy`）、`activePreset`、`configured`、
`shortcutOffered`、`closeToTray`、`lastMode`、`manualCodexPath`。
原版只有端口，这里把主机、`NO_PROXY`、`scheme` 也提出来，方便接局域网代理（例如 `192.168.1.10:7890`）或给公司内网补白名单。

## 已知限制

- **Windows 注入窗口**：使用 MSIX 激活时，环境变量会在用户级别短暂可见（约 1.5 秒）。这是激活接口的限制，不是实现问题。若这个窗口不可接受，只能改用「本地代理软件接管系统代理」的路线。
- **Windows 包名可能变**：探测逻辑依赖 `OpenAI.Codex` 这个包名和 `2p2nqsd0c76g0` 发布者 ID，官方若改名需要同步更新。
- **Windows 探测要排除依赖包**：`Get-AppxPackage -Name 'OpenAI.Codex*'` 会同时匹配到 `OpenAI.CodexPrimaryRuntime.*`
  这类 `IsFramework=True` 的运行时包，它们没有 `<Application>` 入口，拿去激活只会得到 `0x80270254`。
  本实现要求包内 `AppxManifest.xml` 里存在 `<Application>` 元素才算命中；都匹配不到时提示手动指定路径。
- **explorer 兜底会验证结果**：AUMID 无效时 `explorer shell:AppsFolder\...` 也会“成功返回”但什么都不做，
  所以兜底后会等 2 秒做一次进程快照，找不到 Codex 进程就如实报失败，而不是假报成功。
- **macOS `open` 兜底不保证代理生效**：直接执行包内可执行文件才是可靠路径，`open -a` 只是避免完全启动不了。
- **macOS 自启路径**：LaunchAgent 里写的是 `.app/Contents/MacOS/<exe>` 的绝对路径。如果把 app 从 `dist/` 移到别处，需要重新勾一次「开机自启」以刷新路径。
- **Linux 只支持 CLI**：官方没有 Linux 桌面端，所以这里实际是「带代理启动 `codex` 终端会话」。
- **Linux 自启依赖桌面环境**：XDG autostart 只对实现该规范的桌面（GNOME / KDE / XFCE 等）有效，纯窗口管理器环境下不生效。
- **不解决服务端问题**：账号、订阅、额度、OpenAI 服务端故障导致的 `Reconnecting`，这个工具无能为力。
- 不做 API Key 的创建、保存或切换——只负责启动方式。

## 许可证

MIT。界面与实现为本项目原创，思路沿用原项目；原项目同样为 MIT 授权。
