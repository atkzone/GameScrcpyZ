# GameScrcpy 功能扩展开发手册

- 仓库：`https://github.com/atkzone/GameScrcpyZ`（GameScrcpy 2.2.x 分支线）
- 基线提交：`6bcf2db`（`Changelog: 2.2.1 is dated 2026-11-17`）
- 本文档的作用：把「鼠标快捷键 / 熄屏亮屏 / 文件管理强化 / Android·data 免 root 访问 / 文件夹同步」五组需求，落成开发 AI 不需要再提问就能施工的规格
- 施工目标分支：`feature/files-sync`
- 施工顺序：第 12 章里程碑，逐阶段交付，每阶段跑完第 13 章门禁才算完成

> 开工前先读仓库自带的 `AGENTS.md` 与 `CONTRIBUTING.md`。本文档只补充「这批需求怎么做」，不覆盖仓库既有规约；两者冲突时以仓库规约为准。

---

## 1. 需求与现状对照

### 1.1 五组需求 × 现状 × 差距 × 落点

| # | 需求 | 仓库现状（真实文件/类） | 差距 | 落点 |
|---|---|---|---|---|
| M1 | 快捷键支持鼠标按钮：左/中/右/X1/X2；点击、长按 | `Commands`（`src/app/Commands.*`）只认 `QKeyCombination`；`ShortcutDispatcher`（`src/app/ShortcutDispatcher.cpp:81`）只过滤 `KeyPress/KeyRelease`；`src/ui/controls/KeyCaptureField.qml:20` 已发射 `mouseCaptured(button, modifiers)`，**全仓库无人接收** | 绑定模型、序列化、派发、长按语义、UI 行渲染全部缺失 | 第 5 章 |
| M2 | 投屏后自动熄屏；投屏时双击画面切换熄屏/亮屏 | `device.screenOff` 命令已存在（`src/app/DeviceCommands.cpp:178`），走协议 `SetDisplayPower`（能力位 3），手机端 `ScreenPower.java` 实现"投屏时关显示、画面继续"；`MirrorInputItem::mouseDoubleClickEvent`（`src/app/MirrorInputItem.cpp:347`）存在但只做 `setAccepted`，无动作 | 自动熄屏触发点、双击切换动作、防误触档位、设置项缺失 | 第 6 章 |
| M3 | 收藏夹 + 右上角菜单 + 常驻收藏区 + 上次目录 + 多标签 + 分栏 | `FilesPage.qml`（38 KB）单目录、单视图；`PhoneFiles`（`src/app/PhoneFiles.*`）是 `QML_SINGLETON`，一台设备一个实例、一个 `m_folder` | 收藏/标签/分栏/记忆全部缺失；模型需从"单目录"扩到"每窗格一目录" | 第 7 章 |
| M4 | 免 root 访问 `/sdcard/Android/data` 并增删改 | `filesRoot()="/sdcard"`，`phoneFolder()` 只做路径规范化，`AdbClient::list/pushFile/pullFile/removePaths/renamePath/makeFolders` 走 adb sync 协议（`LIS2`/`LIST`），adbd 以 shell 身份运行，**本身就能读写 Android/data** | 缺显式入口、缺权限/机型探测、缺失败文案、缺 Shizuku 备用后端 | 第 8 章 |
| M5 | 多组同步文件夹、批量、双向、冲突、增量、文件锁、保留属性、胶囊区按钮 | `SyncGroups`（`src/app/SyncGroups.*` + `SyncDialog.qml`）是**多台手机同步操作**，与文件夹同步无关；`FileTransfers` 提供 push/pull 队列 | 文件夹同步引擎、配置、基线、冲突策略、隔离区全部从零 | 第 9 章 |

### 1.2 必须复用的既有资产（不要重造）

| 资产 | 位置 | 用途 |
|---|---|---|
| adb 原生客户端 | `src/adb/include/gs/adb/AdbClient.h` | `list/stat/pushFile/pullFile/removePaths/renamePath/makeFolders/features` |
| 传输队列 | `src/app/FileTransfers.*` | 单文件进度、取消、3 并发 worker |
| 文件模型 | `src/app/PhoneFiles.*` | `PhoneFileModel`（含多选锚点）、`TransferListModel` |
| 命令系统 | `src/app/Commands.*`、`CommandTable.*`、`DeviceCommands.*` | 命令注册、快捷键、可用性、勾选态 |
| 快捷键捕获控件 | `src/ui/controls/KeyCaptureField.qml` | 已支持键/鼠标/滚轮捕获与冲突提示 |
| 主题令牌 | `src/ui/theme/*.qml` | 颜色/尺寸/间距/圆角/字体/动效唯一来源 |
| 控件库 | `src/ui/controls/*.qml`（45 个） | 新页面只许组合，不许自绘 |
| 图标 | `src/ui/icons/IconPaths.js`（110 个，`tools/gen_icons.py` 生成） | 新增图标走 `custom/*.svg` |
| 原子写 | `src/platform/include/gs/platform/AtomicFile.h` | 同步基线/配置落盘 |
| 设置存储 | `src/app/AppSettings.*`、`Settings.h/.cpp` | 增量字段、按设备分桶 |

---

## 2. 技术基线与环境

### 2.1 工具链（版本不可漂移）

| 工具 | 版本 | 说明 |
|---|---|---|
| Windows | 10 / 11 x64 | 本机 Win10 19045 |
| Visual Studio | 2022 或更新（MSVC，含"使用 C++ 的桌面开发"） | 本机**未安装**，需装 Build Tools |
| Qt | 6.10.x `msvc2022_64`（Qt Quick / Quick Controls 2 / Shader Tools / Test） | 本机**未安装** |
| CMake | ≥ 3.28，生成器 Ninja | Qt 安装器可勾选 |
| Python | ≥ 3.10 | 本机可用 3.13.12 |
| JDK | 17 | 本机 `D:\jdk-17\jdk-17.0.20.1+1` |
| Android SDK | platforms 35 / 36，build-tools 35 / 36 | 本机 `C:\Users\Arthurs\AppData\Local\Android\Sdk` |

依赖全部在 `third_party/`（固定版本，配置阶段不联网，禁止 `FetchContent`、禁止新增下载）。

### 2.2 构建与门禁（每个阶段收尾都要跑）

```powershell
$env:GS_QT_DIR = 'C:\Qt\6.10\msvc2022_64'
. .\tools\dev-env.ps1
cmake --workflow --preset msvc-debug          # 配置 + 构建 + CTest
cmake --build --preset msvc-debug --target all_qmllint
python tools/check_source_rules.py
python tools/gen_icons.py --check             # CTest gs_icons_generated 同义
```

- 只跑相关用例：`ctest --preset msvc-debug -R Files`
- 手机相关用例只在设置 `GS_ADB_TEST_SERIAL` 时运行，否则显示跳过（**跳过≠通过**，见 K1）
- 界面无手机预览：`GameScrcpy.exe --demo-device tests\data\video\emulator_h265.media`
- Android 端只在动协议时才需要：`cd android; .\gradlew.bat build`

### 2.3 本机环境缺口（先补齐再动手）

1. 装 VS 2022 Build Tools + "使用 C++ 的桌面开发"工作负载（含 Windows SDK）。
2. 装 Qt 6.10.x `msvc2022_64`，勾选 Qt Quick、Quick Controls 2、Shader Tools、Qt Test，并勾选 CMake/Ninja。
3. `GS_QT_DIR` 指向套件目录；`JAVA_HOME` 指向 `D:\jdk-17\jdk-17.0.20.1+1`。
4. 具体命令与坑见 `Z:\wdDaily\程序调试运行手册\GameScrcpyZ-开发环境与踩坑手册.md`。

---

## 3. 全局硬约束（违反即返工）

| 编号 | 约束 | 检查方式 |
|---|---|---|
| G1 | 产品代码不跑/不解析 `dumpsys`、`wm` 这类面向人的命令输出（R5） | `tools/check_source_rules.py` |
| G2 | 不用固定延时做同步：不 `sleep`、不用带延时的单发定时器、不用 `postDelayed`（R9）。延时本身是功能时，同一行写 `source-rule-allow R9: <理由>` | 同上；本批需求的"长按判定""重试退避"属例外，必须打标记 |
| G3 | 每个 QML `Text` 必须写 `textFormat` | 同上 |
| G4 | `src/ui/controls` 里的控件只从主题取颜色/尺寸/时长，禁止裸数值 | 同上 + 人工 review |
| G5 | 界面文字写英文（`tr()`/`qsTr()`），中文只进 `src/app/i18n/gamescrcpy_zh_CN.ts`；改完跑 `update_translations` 并把新增条目全译 | `gs_source_rules` + `gs_app_tests` |
| G6 | 新增 `.cpp/.h` 必须登记进 `src/app/CMakeLists.txt`；新增 `.qml` 必须登记进 `qt_add_qml_module(... QML_FILES ...)`；新增单测文件必须登记进 `tests/CMakeLists.txt` 的对应 `gs_add_unit_test(... SOURCES ...)` | 链接/构建失败即暴露 |
| G7 | 新行为必须带测试；修缺陷先写会失败的测试 | review |
| G8 | 代码基本不写注释（文件头一句说明除外） | review |
| G9 | 设计记录与验收条目带编号：本批预留 **ADR-0120 ~ ADR-0126**（先 `grep -r "ADR-01" tests` 确认最大号，冲突则顺延）；测试名里带编号，便于追溯 | review |
| G10 | 不改协议就不动 `protocol/`；一旦动协议，先改 `protocol/SPEC.md`，再跑 `python protocol/tools/gen_vectors.py`，C++ 与 Java 两侧逐字节通过 | `gs_protocol_tests` + Gradle |

---

## 4. 命名与术语（防撞车）

仓库里已有"同步"这个词，含义是**多台手机同步操作**（`SyncGroups`/`SyncDialog`）。本批的"文件夹同步"必须换名，否则后续维护会混淆：

| 概念 | 采用名 | 禁用名 |
|---|---|---|
| 多机同步操作（既有） | `SyncGroups` / `SyncDialog` | — |
| 文件夹双向同步（新增） | `FolderSync` / `FolderSyncPair` / `FolderSyncPage` / `FolderSyncDialog` | `SyncFolder`、`SyncManager`、`SyncEngine` |
| 命令 id | `mirror.folderSync`、`device.filesFavorites`、`files.tab.new` 等 | 复用已有 `device.files` |
| 设置组 | `settings.files`、`settings.screen`、`settings.mouseShortcuts`、`settings.folderSync` | `sync.*`（已占用） |
| 数据文件 | `folder-sync.json`、`folder-sync\<pairId>.state.json` | `sync.json` |

---

## 5. 模块 M1：鼠标快捷键

### 5.1 目标行为

- 支持把命令绑到：左键、中键、右键、X1（`Qt::BackButton`）、X2（`Qt::ForwardButton`），每种键可绑"点击"和"长按"两个动作。
- 生效范围：**仅 GameScrcpy 自己的窗口内**（应用级事件过滤器已覆盖全部窗口，见 `main.cpp:688` `app.installEventFilter(&shortcutDispatcher)`）。
- 与画面输入的关系：鼠标键被命令占用时，该次事件被消费，不再下发给手机；未占用时行为完全不变。

### 5.2 数据模型（新增 `src/app/KeyBinding.h/.cpp`）

```cpp
namespace gs::app {

enum class BindingKind : std::uint8_t { None, Key, Mouse };

struct Binding {
    BindingKind kind = BindingKind::None;
    QKeyCombination keys;              // kind == Key
    Qt::MouseButton button = Qt::NoButton;  // kind == Mouse
    bool hold = false;                 // 仅在 Mouse 时有意义：长按
    Qt::KeyboardModifiers modifiers;   // kind == Mouse 时的修饰键
};

// 便携串：Key 沿用 QKeySequence::PortableText（"Ctrl+Shift+K"）；
// Mouse 用 "Mouse:<button>:<mods>:<hold>"，例：
//   Mouse:Back::click       Mouse:Forward::hold
//   Mouse:Middle:Ctrl:click Mouse:Right:Alt+Shift:click
[[nodiscard]] std::optional<Binding> parseBinding(const QString& portable);
[[nodiscard]] QString portableBinding(const Binding& binding);
[[nodiscard]] QString bindingText(const Binding& binding);      // "Mouse 5 · Hold"
[[nodiscard]] bool bindingAllowed(const Binding& binding);      // 见 5.3
}
```

- 存储沿用 `ShortcutMap`（`std::map<std::string, std::string>`，id → 便携串），不新建存储。`applyUserShortcuts` 里先尝试 `parseBinding`，失败再回落到现有的 `parseKeys`，**旧配置必须原样可用**。
- 未知命令 id 仍按既有逻辑保留（`m_kept`）。

### 5.3 合法性规则（必须在捕获时就拦住并给提示）

| 规则 | 理由 |
|---|---|
| 左键绑定**必须带** Ctrl / Alt / Win 之一 | 裸左键会被画面输入和普通点击吞掉，绑了也用不上 |
| 右键**允许裸绑**；绑了以后扩展右键菜单自动让位 | 右键原本只用于扩展菜单，该菜单由 `rightClaimed` 控制，快捷键占住就隐藏，不会互相吞 |
| 中键、X1、X2 允许裸绑 | 不与主要交互冲突 |
| 长按阈值 `hold` 默认 350 ms，取值 200–1000，可在设置里改 | 太短误触，太长手感差 |
| 长按判定：按下后 350 ms 内未抬起且移动 ≤ 4 px | 移动超阈值视为拖拽，不判定长按 |
| 同一键位的 `click` 与 `hold` 不得绑定同一命令 | 无意义，UI 直接禁用 |
| 冲突判定沿用 `Commands::match`：同一 `CommandScope` 内不可重复 | 与现有键冲突提示一致 |

### 5.4 派发改造（`src/app/ShortcutDispatcher.cpp`）

> 实施记录（P1 已落地）：长按改为**在抬起时刻判定**，不再起单次定时器。理由有两条：按住期间触发动作会让"按下还没松手就已经执行"变成常态；`QTimer::singleShot`/`setSingleShot(true)` 会被 R9 拦下，而这里本来就只是"这次按了多久"，用 `QElapsedTimer` 直接量即可。判定逻辑抽成纯函数 `classifyMouse(elapsedMs, distancePx, thresholdMs)`，测试不需要时钟也不需要 `sleep`。

1. `eventFilter` 增加 `QEvent::MouseButtonPress` / `MouseButtonRelease` / `MouseMove`（`QMouseEvent`）。
2. Press 时：用 `Commands::matchMouse(button, modifiers, hold=false/true, scope)` 分别取 click 与 hold 两个 id；都为空 → 原样放行，行为不变；命中 → 记下按下坐标 + `QElapsedTimer`，并 `return true` 消费按下。
3. Release 时：按 `classifyMouse` 判定。`None`（位移超 4 px）→ 什么都不触发；`Click` → 触发 click 绑定的命令；`Hold` → 触发 hold 绑定的命令。按下已被消费，抬起一律 `return true`。
4. 移动超过 `kHoldMoveTolerancePx`（4 px）、或应用失去激活（`ApplicationStateChange` 已处理）→ 清掉待判定的按下，不触发。
5. `Commands::matchMouse(Qt::MouseButton, Qt::KeyboardModifiers, bool hold, CommandScope)` 为新增；键路径的 `Commands::match` 签名不变。
6. `m_blocked`（键位方案占用的键）对鼠标同样生效：`DeviceManager::keymapBindsMouse` 走 `MirrorInputItem::keycodeOf` 判断该键是否已被键位方案占用；已占用则以键位方案优先（**方案优先于全局快捷键**）。
7. 捕获期间不被抢：焦点落在 `KeyCapture` 上时鼠标分支直接放行（`capturesMouse`），否则"改绑一个已存在的鼠标键"会被旧绑定吃掉。

### 5.5 UI（`src/app/qml/ShortcutRow.qml` + 快捷键页）

> 实施记录（P1 已落地）：快捷键页用的是 C++ 的 `KeyCapture`（`src/app/KeyCapture.*`），不是 QML 的 `KeyCaptureField`。鼠标支持加在 `KeyCapture::mousePressEvent/mouseReleaseEvent`：按下记时钟，抬起按 `classifyMouse` 决定 click/hold，再发 `captured("Mouse:...")`。`KeyCaptureField.mouseCaptured` 至今无人接，本次不动它。

- 捕获到鼠标键 → `Commands.setShortcut(id, portableBinding(...))`；被 5.3 规则拒绝时用 `Commands.shortcutProblem(portable)` 取原因，显示在行下方的警告文字里，并且不显示"照用"按钮。
- 行内显示：`ShortcutInfo::caps`（= `bindingCaps`）→ 键帽形式。鼠标键的键帽文案固定为英文源串 `Mouse 1/2/3/4/5` 与 `Hold`，中文译为「鼠标 1/2/3/4/5」「长按」。
- 快捷键页（Hub 卡片）顶部一段 `Theme.type.caption` 的说明文字：鼠标键可在本程序窗口内绑定，可绑单击或长按。

### 5.6 测试（`tests/unit/app/MouseBindingTests.cpp`，登记进 `gs_shortcut_tests`）

> 实施记录（P1 已落地）：`MouseBindingTests.cpp` 与 `ShortcutDispatcherTests.cpp` 一起编进 `gs_shortcut_tests`。那个目标只编 `Commands`/`CommandTable`/`DeviceCommands`/`ShortcutDispatcher`/`KeyBinding` 和 Qt，不经整个 app 库；登记进 `gs_app_tests` 会多编一份同样的用例而没有任何新覆盖。

- `parseBinding`/`portableBinding` 往返：5 种按钮 × 点击/长按 × 有无修饰，60 条断言。
- 旧格式 `"Ctrl+Shift+K"` 仍解析为 `BindingKind::Key`。
- 非法串（`"Mouse:"`、`"Mouse:Back:Ctrl"` 段数不对、`"Mouse:Back::tap"`、未知按钮、未知修饰、`"Ctrl+NotAKey"`）返回 `nullopt`。
- 合法性分层：`parseBinding` 只管结构，`bindingAllowed` 管规则——`"Mouse:Left:"` 能解析但 `bindingAllowed` 为假，这样 UI 才能说出"左键要带 Ctrl/Alt/Win"而不是默默失败。
- `bindingAllowed`：裸左键/右键拒绝（含只带 Shift），带 Ctrl/Alt/Win 通过；裸中键/X1/X2 通过。
- `sameChord`：按钮相同但 click/hold 不同、修饰不同都不算冲突。
- 长按判定：纯函数，349 ms → click、350/351 ms → hold、位移 5 px → none、阈值夹取 200–1000。
- 派发：`ShortcutDispatcherTests.cpp` 新增 5 条用例（按下不触发、抬起触发、长按走 hold、位移取消、键位方案优先、模态与缺失修饰的拦截）。

### 5.7 模拟双指缩放（`Ctrl`+拖 / `Ctrl`+滚轮）

**两指几何**：与 scrcpy v1.16（commit `198346d`）一致——鼠标是第一指，第二指是第一指**关于画面中心 `(0.5,0.5)` 的反演点**：`second = (1 − x, 1 − y)`。任意方向移动都会同时改变两指距离与角度，所以缩放和旋转一起出来；旧实现（第二指在按下点上下对称、只读竖直位移）横向拖动完全无响应，已删。

- press：chord 命中且落点在画面内 → `m_pinching = true`，两指由按下点算出，`m_pinchLast` 记住，发 `Down`。
- move：按 clamp 后的位置重算两指，更新 `m_pinchLast`，发 `Move`；release 再按落点刷新一次后发 `Up`。
- `cancel()`（失焦、被抢占、chord 改绑）用 `m_pinchLast` 发 `Cancel`，与末次 `Move` 完全一致。

**滚轮步进**：chord **带修饰键**时（`m_pinchModifiers != Qt::NoModifier`），`Ctrl`+滚轮不再转发滚动，而是发一次短捏合：

- 三帧一次事件内顺序发出：`Down → Move → Up`，**不用任何延时**（源码规则 R9 禁止固定延时；协议 `TouchFrame` 无时间戳，服务端按到达顺序逐帧处理）。
- 中点 = 光标；`base = 0.10`（两指各距指针 0.10 画面）、`step = 0.05`；上滚 `0.10 → 0.15`（放大），下滚反之。
- 光标到上下边不足 `base + step` 时，把张开方向换成水平轴，避免 clamp 把间距吃掉。
- 若某 App 忽略零时长手势，降级路径：`Up` 改 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 排到下一轮事件循环，仍不行再加一帧 `Move`。

**与双击切屏的冲突**：`Ctrl`+左键被缩放占用后，`ScreenToggle::Ctrl` 档下 `Ctrl`+双击**不再切屏**（`tryToggleScreen` 开头判 `pinchChord(button, modifiers)` 直接返回 false，两处调用点——`MirrorInputItem::mouseDoubleClickEvent`、`GridWindow::routePress`——都传按钮）。想用双击切屏请把档位改成 `Frame`/`Letterbox`。

**测试**（`tests/unit/app/MirrorInputItemTests.cpp`，`gs_mirror_input_tests`，共 9 条）：反演对称、横向/竖直/斜向都改变距离、出画面 clamp、`Up`/`Cancel` 复用末次两指、滚轮上下各三帧、无 chord 仍滚动、无修饰键的 chord 不吃滚轮、chord 命中时双击不切屏、换 chord 后双击照旧。咬合验证：把 `second` 改成竖直对称 → 3 用例 21 断言红；去掉 `stepPinch` 调用 → 1 用例红。


---

## 6. 模块 M2：熄屏与亮屏

> 状态：**已实施**（2026-11-27，提交见 `CHANGELOG.md` 的“投屏时熄屏、双击亮屏”）。以下 6.2–6.5 是落地后的实际形态，与最初草案的差异标了「原计划」。

### 6.1 现有能力（直接用，不要重复造）

- 命令 `device.screenOff`：`checked` = 当前是否熄屏（`DeviceFacts::screenOff`），执行 `host.setScreenOff(serial, !screenOff)`。
- 下发路径：`SessionController::setScreenOff` → `sendScreen()` → 协议 `SetDisplayPower{on}`，仅在 `SessionPhase::Streaming` 且握手能力位 3（`Welcome::kDisplayPower`）就绪时发送。
- 手机端：`android/server/.../ScreenPower.java` 把显示电源关掉，**投屏继续**；会话结束时 `restore()` 自动点亮。
- 已有先例：任务启动前若 `entry->wake && row.screenOff` 会自动点亮（`DeviceManager.cpp:5435`）。
- 外部对照与遗留问题：熄屏后厂商 ROM 桌面是否卡死、上游 scrcpy 各版本关屏机制的演进、以及我们自己的实测矩阵，见 [熄屏不卡桌面 · 项目跟踪手册](熄屏不卡桌面项目跟踪.md)。

### 6.2 自动熄屏

- 设置：`settings.screen.offAfterMirrorStart`（boolean，**默认 `true`**，`Scope::Device`，挂 Video 页；最初草案是 `false`，后按“投屏后自动熄屏”的产品口径改成默认开，见 `CHANGELOG.md`）。新结构 `struct Screen` 由 `Settings::visit` 自动进入设置目录与搜索，无需改 `SettingsCatalog`。
- 判据抽成纯函数 `screen::autoOffWanted(streaming, wasStreaming, wasReconnecting, done, enabled)`（`src/app/ScreenPower.h`），**不做定时器、不计时**，只回答这一次状态变化要不要熄屏。
- 触发点：`DeviceManager::sessionChanged` 里 `streaming && !wasStreaming && row.controller != nullptr` 的分支内调用；`Row::autoOffDone` 防重复，会话落到 `!active`（Stopped/Failed）时连同 `unlockHintShown` 一起清零，因此**新连接可以再触发，重连不会**。
- 只记 `qInfo`，不弹窗：部分机型没有能力位 3，此时 `SessionController::sendScreen()` 自己就不发，用户无从修复。
- `DeviceManager::setScreenOff` 现在会置 `autoOffDone = true`：任何来源（自动、胶囊菜单、双击）只要动过屏幕状态，本会话就不再自动熄屏——对应「用户手动点亮后不再强制关掉」。

### 6.3 双击画面切换

- 判定与节流在 `MirrorInputItem::tryToggleScreen(position, modifiers)`：`m_capturing` 与相对鼠标模式下不切换；内容区判定用 `normalized(m_content, position, false)`；节流用 `QElapsedTimer` + `screen::kToggleCooldownMs`（600 ms），**没有定时器**，规避 R9。
- 两个宿主，两条入口：
  - 单窗口：`MirrorInputItem::mouseDoubleClickEvent` 在左键时调用 `tryToggleScreen`。
  - 网格：`GridWindow::routePress` 的双击分支原本直接 `return !m_forwarded` 把事件吞掉，`MirrorInputItem` 收不到。因此 `!m_forwarded` 时先找指针下的窗格并调用 `tryToggleScreen`，成功才吞掉；`m_forwarded` 时仍走原路径（事件送到指针，由它自己判定）。
- 信号链：`MirrorInputItem::screenToggleWanted` → `MirrorWindow`/`GridWindow` 转发 → `DeviceManager::toggleScreenOff(serial)` → `setScreenOff(serial, !screenOff)`。与 `device.screenOff` 命令共用同一条下发路径。
- 触摸行为不变：Qt 的双击序列仍是 press→release→doubleClick→release，手机照旧只收到一次触摸；改造只额外切换电源，不吞掉那次触摸。
- 亮屏后的锁屏边界：**PC 端不注入密码、不调用任何解锁接口**。首次由熄屏转亮屏时，`toggleScreenOff` 弹一次 toast（英文源串 `Unlock on the phone with your password or face`，`Row::unlockHintShown` 每会话一次），之后靠设置页描述里的同一句话说明。

### 6.4 防误触档位（设置 `settings.screen.doubleTapToggle`，四选一）

| 值 | 行为 | 适用 |
|---|---|---|
| `frame`（默认） | 双击落在画面**内容区**内即切换 | 需求原文 |
| `letterbox` | 仅双击落在画面外的黑边区域时切换 | 游戏内双击敏感时 |
| `ctrl` | 按住 Ctrl 再双击才切换（不看位置） | 最保守 |
| `off` | 关闭双击切换 | 不用 |

- 判定逻辑集中在 `screen::doubleTapToggles(mode, onContent, ctrlHeld, cooling)`：`cooling` 为真时四档全拒，`Ctrl` 档不看位置。
- 档位是**全局**设置（未标 `Scope::Device`），`live = true`：`DeviceManager::applyLiveSettings` 会把它推给所有已开的镜像窗口与网格窗口。
- `Select` 控件直接显示 `frame`/`letterbox`/`ctrl`/`off` 原文，与 `titleBar` 等既有选项一致，没有为它新增 choiceLabels。

### 6.5 测试

- `tests/unit/app/ScreenToggleTests.cpp`：16 条档位矩阵（4 档 × 内容区/黑边 × Ctrl）+ 12 条冷却断言（3 档 × 2 × 2）。
- `tests/unit/app/ScreenPowerTests.cpp`：10 条自动熄屏断言（首次、已 streaming、重连、已做过、开关关、非 streaming）。
- 两者编进独立目标 `gs_screen_tests`（`gs_add_unit_test`，只依赖 `ScreenPower.cpp`，**不链 Qt**，比 `gs_app_tests` 快一个量级）；`gs_mirror_input_tests` 也补了 `ScreenPower.cpp`，否则 `MirrorInputItem` 会链接失败。
- 仍需真机验收：自动熄屏是否首帧后生效、四档位手感、唤醒后锁屏提示。

### 6.6 投屏窗口记住上次的位置与大小（P9a 修正）

**症状**：设了"每台手机各记一个窗口位置"之后，重新投屏还是回到默认大小、位置也不对。

**两层原因**，缺一层都修不好：

1. **尺寸被 `fitToPicture()` 覆盖**。`VideoItem::contentRectChanged` 一有画面就触发
   `fitToPicture()`，它按对比度算出 `0.85 × 屏幕` 的尺寸 `resize()`。恢复出来的几何在首帧那一刻就被
   改掉了，随后 300 ms 防抖把**改后**的尺寸存回设置——下一次自然"没记住"。
   修法：`MirrorWindow::setPlacementRestored(true)` 由 `DeviceManager::openMirror` 在
   `placeWindow()` 之后调用；`fitToPicture()` 检测到标记就只记下 `m_aspect` 然后返回，
   不 `resize`。手机转屏这种**真的比例变化**仍然照常自适应。
2. **关窗时不一定来得及保存**。位置靠 `xChanged/yChanged/...` 的 300 ms 防抖写盘，而"关窗"往往
   在同一轮事件里就把窗口 `deleteLater()` 了。修法：`AppSettings::rememberNow(which)` 直接按窗口
   当前几何写盘并 `flush()`，由 `~MirrorWindow()` 调用——**所有**销毁路径（关窗、断连、退出、
   网格拆出）都会经过析构，不依赖某一条关闭分支。

**为什么不放在 `mirrorClosed()` 里**：那里有 5 条平行的拆窗分支（关窗、断连、重连、网格、退出），
补一条就得补五条；析构只有一处。

**验证**：`SettingsTests` 覆盖 `mirrorWindows` 的存取；真实观感需手动验——拖动/缩放后关掉，
再投屏应回到同一位置与大小。

---

## 7. 模块 M3：文件管理强化

### 7.1 视图模型改造（**已实施，仅单窗格**）

`PhoneFiles` 是单例 + 单 `m_folder` + 单 `PhoneFileModel`。双窗格需要"每窗格一套目录状态"，而
那要求把 `PhoneFiles` 的列表/选中/操作全部参数化到 pane，本机无法编译、无法真机验证，风险不成比例。
所以 P4 落地为：**标签状态归 `FilePanes`，列表后端仍是 `PhoneFiles` 的单个目录**。

```cpp
// 新增 src/app/FilePanes.h/.cpp
struct FileTab { QString id; QString path; };          // id 只在 QML 里当稳定键
struct FilePaneTabs { std::vector<FileTab> tabs; int active = 0; };
struct FilePanesState {
    std::array<FilePaneTabs, 2> panes;                 // 两个窗格的状态现在就开始存
    int focus = 0;
    bool split = false;
    QString orientation = QStringLiteral("vertical");
    double ratio = 0.5;
};
```

- 纯函数（可单测，不碰 adb）：`addFileTab` / `closeFileTab` / `activateFileTab` / `setActiveFolder` /
  `activeTabPath` / `cleanFilePanes` / `clampSplitRatio` / `cleanSplitOrientation` / `tabTitle` /
  `parseFilePanes` / `writeFilePanes`。
- `FilePanes` 单例（`QML_ELEMENT` + `QML_SINGLETON`）持有两个窗格的标签组与分栏状态，并把两套
  `PhoneFiles` 后端以 `firstPane` / `secondPane` 属性交给 QML（**P4-2 已落地**，见 7.7）。
- **目录归属**：`DeviceManager` 里 `PhoneFiles::Source::lastFolder` 改成"先问 `FilePanes` 该窗格的活动标签，
  再退回 `FileBookmarks` 的上次目录"。`FilesPage` 因此在 `PhoneFiles.open()` 之前先 `FilePanes.openDevice()`。
- 迁移结果：`FilesPage.qml` 不再直接引用 `PhoneFiles` 单例，改为 `required property PhoneFiles files` +
  `required property int pane`，同一份页面既服务单窗格也服务分栏两侧。

### 7.2 数据模型（设置里，按设备存）

| 键 | 类型 | 默认 | 含义 |
|---|---|---|---|
| `files.favorites` | `list<{name, path}>` | `[]` | 收藏夹条目，手动增删、可重命名 |
| `files.pinnedFavorites` | `bool` | `false` | 是否常驻文件管理顶部（收藏区） |
| `files.rememberLast` | `bool` | `true` | 打开时恢复到上次目录 |
| `files.lastFolder` | `string` | `/sdcard` | 上次所在目录（自动写） |
| `files.tabs` | `list<{id, path}>` | `[]` | 已打开的标签（自动写，上限 12） |
| `files.activeTab` | `int` | `0` | 活动标签下标 |
| `files.splitEnabled` | `bool` | `false` | 是否分栏 |
| `files.splitOrientation` | `string` | `vertical` | `vertical`（左右）/`horizontal`（上下） |
| `files.splitPath` | `string` | `""` | 第二窗格目录 |

- 作用域：设备级，不同手机各自记住自己的。
- **落地偏差**：这一整组最后都没进 `settings.json`，而是 `files.json` 的按设备字段（理由见 7.3.1）。
  实际字段名是 `favorites` / `lastFolder` / `pinned` / `rememberLast` / `panes`（`panes` 里是
  `[{tabs:[path…], active:n}, …]` + `focus` / `split` / `orientation` / `ratio`）。
- 上限与清洗：标签 ≤ 12，收藏 ≤ 64；路径一律过 `phoneFolder()` 校验，非法值在读取时丢弃。

### 7.3 收藏夹 + 右上角菜单（**已实施**）

- 入口：`FilesPage.qml` 头部右上角 `filesMore`（`iconName: "ellipsis"`，`toolTip: qsTr("More")`），点开 `filesMoreMenu`：
  - `Add to favorites` / `Remove from favorites`（当前目录，按 `FileBookmarks.contains(PhoneFiles.folder)` 切换文案）
  - `Favorites…`（`description` 显示「N 个收藏文件夹」或「还没有」），打开 `favoritesDialog`
  - 分隔线
  - `Show favorites at the top`（`choice: true` + `chosen`，**不要用 `checkable`**：MenuItem 的 checkable 会在 triggered 前自行翻转并把绑定打断）
  - `Remember last folder`（同上）
- 收藏夹本体是 `favoritesDialog`：逐条 `folder-open` + 目录名（`toolTip` 给完整路径），右侧 `x` 删除；底部「收藏当前文件夹」+「完成」。**没有**把收藏塞进 `Menu` 里用 `Repeater` 铺开 —— 仓库里没有这种先例，Controls 的 `Menu` 对 `Repeater` 的内容模型不保证，宁可开一个 Dialog。
- 标签操作不在这个菜单里：标签条自带 `+` 与关闭按钮，多出来的菜单项只是重复入口。分栏开关已进这个菜单
  （"分栏" / "改为上下分栏"）；同步（P6/P7）落地后再往这里加，现在不放占位项。

### 7.3.1 存储位置（与 7.2 的偏差，已定案）

`files.favorites` 之类**没有**进 `settings.json`：设置系统的 `Value` 变体只有 bool/int/string，装不下 `list<{name,path}>`，硬塞要改整条解析链。改为独立小文件 `dataDirectory()/files.json`：

```json
{"format":"gamescrcpy.files","version":1,"devices":{"<serial>":{
  "favorites":["/sdcard/DCIM"],
  "lastFolder":"/sdcard/DCIM/Camera",
  "pinned":true,
  "rememberLast":true,
  "panes":{"panes":[{"tabs":["/sdcard/DCIM/Camera","/sdcard"],"active":0}],"ratio":0.6,"split":true}}}}
```

- `version` 仍是 1：`panes` 是新增的可选键，老版本读到不认识就丢，新版本读到没有就用默认——不需要升版本。
- 读：`parseFileMemory()`，任何不可用的东西（非 `/sdcard` 下、含 `.`/`..`、超长、重复、超 64 条收藏 / 12 个标签）静默丢弃；`format` 不对或版本更新则整份不认。`panes` 只在这一趟真的要用时清洗（`cleanFilePanes`），没写过的设备保持默认空值，不会凭空多出一条 `/sdcard` 标签。
- 写：每次用户动作立即 `QSaveFile` 落盘（文件只有几百字节，不做防抖；目录浏览触发的 `rememberFolder` / `setPanes` 在值未变时直接返回，不写盘）。浏览一个目录会写两次（`lastFolder` 与 `panes` 各一次），因为二者语义不同：前者是"上次看哪"，后者是"每个标签在哪"。
- 名字不单独存：`favoriteTitle()` / `tabTitle()` 取路径最后一段，根目录返回空串，QML 显示「手机存储」。改目录名等于换路径，收藏与标签自然失效——比存一个会过期的名字诚实。

### 7.4 常驻收藏区（**已实施**）

- 开启 `FileBookmarks.pinned` 后，路径栏下方固定一条 `filesFavoritesBar`，高 `Theme.size.toolbar`（44）：横向 `ListView`（`filesFavoriteChips`）每个条目是 `Button{ small, tone:"ghost", iconName:"folder-open", height: Theme.size.chip }`，`toolTip` 给完整路径，点击 `PhoneFiles.openFolder()`。
- 条目样式交给 `Button` 控件，**不自绘 pill 背景**：自绘要自己补 hover / 键盘焦点 / 无障碍，和主题会漂。
- 该条不随列表滚动；`columns` 的 `anchors.top` 在「收藏条 / 告警条 / 路径栏」三者里取最下面那个可见的，间距 `Theme.space.sm`。
- 空态：`Theme.type.caption` 的 `No favorites yet` + 一个 `star` 图标的 `Add current folder` 文字按钮。
- 只在 `PhoneFiles.online` 时显示——离线时点了也进不去，不如不显示。

### 7.5 上次目录恢复（**已实施**）

- 恢复点在 `PhoneFiles::open(serial)`，不在 QML：`Source::lastFolder(serial)` 给出记忆目录（空则根），`m_restoring` 记下「这一趟是在恢复」，只有恢复失败才启用向上爬逻辑。
- **P4 之后**：`Source::lastFolder` 先问 `FilePanes::activePath(serial)`（活动标签），空才退回 `FileBookmarks::lastFolderFor`。所以标签优先于"上次目录"，且 `rememberLast` 关掉时标签照样记得住（标签是导航，不是"上次看哪"）。`FilesPage` 必须**先** `FilePanes.openDevice()` **再** `PhoneFiles.open()`，否则读到的是上一台手机的标签。
- 每次成功列表后回调 `Source::rememberFolder(serial, folder)`，由 `FileBookmarks` 决定写不写（`rememberLast` 关掉、或值没变，都不写盘）。**不再做 500 ms 防抖**：文件只有几百字节，且 `rememberFolder` 已经过滤掉重复值。
- 目录被删（`list()` 失败且正在恢复）→ `restoreFallback()` 上一级重试，最多 8 次（`kMostRestoreHops`），第一次失败时 `notice(tr("Folder no longer exists"), "warn")`。到根还是失败就照常报错，不吞问题。
- 用户自己点进某个目录后 `m_restoring` 清零，之后的失败不会再自动往上爬（那才是真的权限/连接问题）。

### 7.6 多标签（**已实施**）

- 标签条位置：工具栏下方（`header` 与路径栏之间），高 `Theme.size.toolbar`（44）；标签项高度 `Theme.size.control`（32），最小宽 120、最大宽 220，间距 `Theme.space.xs`。离线时整条隐藏（`PhoneFiles.online && FilePanes.count > 0`）。
- 视觉规范（与主题一致）：
  - 未选中：底色透明，文字 `Theme.colors.textSecondary`，`Theme.type.label`，圆角 `Theme.radius.md`，仅 hover 时底色 `Theme.colors.stateHover`。
  - 选中：底色 `Theme.colors.bgElevated`，文字 `Theme.colors.textPrimary`，底部指示条 `Theme.size.tabIndicator`（= 2 px）`Theme.colors.accent`，圆角同上。
  - 关闭按钮：`x` 图标，`Theme.size.iconSmall`（16），仅 hover 或选中时可见。关闭用的 `MouseArea` 声明在整行 `MouseArea` **之后**，否则点击会被整行吃掉。
- 交互：中键点击标签 = 关闭；`Ctrl+T` 新建、`Ctrl+W` 关闭、`Ctrl+Tab` / `Ctrl+Shift+Tab` 前后切换（用 `QtQuick.Shortcut`，页面随 Loader 加载/销毁，不会泄漏到别的页面）。
  - **`Ctrl+1..9` 没做**：`Shortcut` 不能放进 `Repeater`（不是 Item），手写 9 个不值当；需要时再加。
  - **没走命令系统注册**：`Commands` 的新增命令要同时改 `DeviceCommands.cpp`（注册）+ `Main.qml`（分发）+ 页面（接收）三处，而页面已经有一整套自己的 `Keys.onPressed`（Delete/F2/Backspace…），沿用它更一致。
- 标签持久化：任何增删/切换/目录变化后写 `files.json` 的 `panes` 字段（`FileBookmarks::setPanes` 值未变就不写盘）。`tab.id` 不存，读回来按顺序重编成 `tab-1..N`。
- 新建标签 = 复制当前目录（可重复）；去重只在 `addFileTab(..., reuse = true)` 时生效，留给日后的"在新标签中打开"。
- 上限 12：`+` 按钮 `enabled: FilePanes.canAdd`。**禁用态的 tooltip 在 Qt 里出不来**，所以上限原因只能从 `Accessible.name` 读到——要让用户看见，得改成"点了弹 toast"，但那与"禁用"矛盾，暂按禁用处理。
- 关掉最后一个标签不产生空标签条：它变回 `/sdcard`（`closeFileTab` 的约定）。
- 切到已被删除的目录：`restoreFallback` 只覆盖"启动恢复"这一条路径，点标签失败会照常显示 `This folder could not be read`，用户自己删标签。**不做**自动丢标签——那会悄悄吞掉用户的操作。

### 7.7 分栏（**P4-2 已实施**）

- **做法**：`PhoneFiles` 从 QML 单例改成"每个窗格一个实例"（`QML_UNCREATABLE`，由 `DeviceManager` 造两个，
  以 `FilePanes.firstPane` / `secondPane` 交给 QML）。没有把 `m_folder/generation/model` 揉进 `std::array<Pane,2>`：
  那是不改语法的前提下 300 行机械改动，而"两个实例"是零改动的等价物，adb 队列、传输、拖拽各自独立，互不影响。
- 页面复用：`FilesPage.qml` 改成 `required property PhoneFiles files` + `required property int pane`，
  原来的 116 处单例引用全部改为 `page.files.*`；标签条按 `page.pane` 走 `FilePanes.*In(pane, ...)`
  与 `tabs`/`tabsSecond` 这套成对属性（QML 绑定需要 `NOTIFY`，`Q_INVOKABLE` 拿不到依赖）。
- 布局：新增 `FilesWorkspace.qml`（`DevicesPage` 的 Loader 改指向它）。窗格 A 常驻，窗格 B 用
  `Loader.active: FilePanes.split` 按需加载——不分栏时不额外开一条 adb 列举。
  - `vertical`（左右）：A 宽 = `ratio * width - grip/2`，中间分隔条 `Theme.space.sm` 宽；
  - `horizontal`（上下）：等高逻辑相同；
  - 分隔条 hover/按住时 `Theme.colors.accentLine`，双击回 0.5，拖动被 `clampSplitRatio` 夹在 0.25–0.75。
- 拖动不写盘：`previewRatio()` 只改内存并发 `changed`，松手时 `setRatio()` 落盘一次。
  否则一次拖动会写几十次 `files.json`。
- 第二窗格用 `compact: true`：保留标签条、路径栏、列表、收藏条，收起"设备 › 文件"面包屑、大标题与
  "新建文件夹/上传"按钮，传输面板不重复出现；上传与新建文件夹改从右上角 `More` 菜单进入。
- 快捷键只有一个窗格响应：`Ctrl+T/W/Tab/Shift+Tab` 在 `FilePanes.split` 时按 `FilePanes.focus` 判定，
  焦点靠 `ListView.onActiveFocusChanged → FilePanes.setFocus(pane)` 更新。两个页面同时注册同一 `sequence`
  会被 Qt 当成歧义快捷键、两边都不触发，所以必须二选一。
- 选择不跨窗格共享（各自一套 `PhoneFileModel` 与选中）。标签、目录、滚动位置也各自独立。
- 分栏状态（`split` / `orientation` / `ratio` / 两窗格标签）写在 `files.json` 的 `panes` 里，理由同 7.3.1。
- **未做（P4-3）**：跨窗格拖拽互拷（同设备两个远端目录之间的 `adb shell mv/cp`，需
  `AdbClient::moveRemote/copyRemote`，参考 `renamePath` 的拼命令方式；落点高亮用 `Theme.colors.accentSubtle`）。
  现在从任一窗格拖出去都是"导出到电脑"，不会误删。

### 7.8 测试

- `tests/unit/app/FileBookmarksTests.cpp`（**已实施**，进 `gs_app_tests`）：坏 JSON / 错 format / 更高 version 全被拒且给 problem；80 条收藏灌进去只留 64 且去重（`/sdcard/DCIM/` 与 `/sdcard/DCIM` 算同一个）；`sdcard/Nope`、`/sdcard/../etc`、空串全丢；只存默认值的设备不落盘；写→读往返相等；默认值不写进文件；`addFavorite` 重复/超上限/非法路径返回 false；`favoriteTitle` 根目录为空；`rememberedFolder` 四态；`restoreFallback` 一级一级爬到根；两段式构造 `FileBookmarks` 验证真正落盘与「另一台手机是空的」。
- `tests/unit/app/FilePanesTests.cpp`（**已实施**，进 `gs_app_tests`，17 个用例）：比例夹取（含 NaN/Inf）、方向规整、`tabTitle`、标签增删/上限 12/去重与复用、关最后一个回到根、关活动标签后邻居接上、`setActiveFolder` 跟随目录、两窗格互不干扰且换方向不丢、坏 `panes` 数据清洗（非法路径/重复/越界 active/越界 focus）、空 pane 补根、写→读往返、第二窗格未用时不再多写、从未开过标签的设备不写 `panes`、两段式构造验证按设备记忆 + 另一台手机是空的 + `rememberLast` 关掉时标签仍独立记忆。P4-2 追加 3 个用例：两窗格标签各管各的（含越界 pane 被忽略）、分栏/方向/比例重启后还原、拖动分隔条只在松手时落盘（`previewRatio` 不写文件）。
- QML：`tests/ui/controls/FilesTabsTests.cpp`（Qt Quick Test）**未做**：新增用例要能在无 Qt 的机器上登记却没被跑过，只会让人误以为有覆盖；等环境就绪与界面一起补。

---

## 8. 模块 M4：免 root 访问 Android/data（**P5 已实施，Shizuku 仍属 P9**）

### 8.1 结论先行

`/sdcard/Android/data` 之所以"普通 App 打不开"，是 scoped storage 对**应用**的限制；`adbd` 与 `Shizuku` 都以 **shell(uid 2000)** 身份运行，不受该限制。本程序已内置原生 adb 客户端，所以主路线**不需要 root、不需要 Shizuku、不需要手机端任何改造**。

### 8.2 主路线：adb 直连（默认）

- 放开路径：`phoneFolder()` 当前已允许 `/sdcard/Android/data/...`（只做规范化与 `..` 拦截），**无需改校验**；需要补的是入口与可观测性：
  1. 面包屑根节点旁增加快捷跳转：`Phone storage` / `Android/data` / `Android/obb` / `Download`（`Menu` 形式，图标 `folder-open`）。
  2. 首次进入 `Android/data` 时做一次能力探测：`AdbClient::list(serial, "/sdcard/Android/data")` 成功 → 记 capability `canAndroidData=true`（进程内缓存，per serial）；返回 `FAIL` → 展示 8.4 的降级文案。
  3. `Android/obb` 同法探测。
- 增删改：`makeFolders`/`renamePath`/`removePaths`/`pushFile`/`pullFile` 已覆盖。注意 `removePaths` 是 `rm -rf` 语义，UI 必须二次确认（沿用现有删除确认）。
- 机型差异必须在实现里容忍：部分 ROM（HyperOS/ColorOS/EMUI）对 `Android/data` 的 FUSE 访问会间歇失败，重试一次即可（见 K4）。

### 8.2.1 落地情况（P5）

- **后端抽象**：新增 `src/app/PhoneFileBackend.h/.cpp`。
  - `FileBackendKind{None, Adb, Shizuku}` + `chooseFileBackend(availability)`：adb 优先，其次 Shizuku，都不行才是 None。纯函数，可在没有第二条传输时就测住"选择顺序"。
  - `AdbFileBackend`：`list` / `remove` / `rename` / `mkdirs` 四个方法，签名与 `AdbClient` 一一对应、内部纯转发。`PhoneFiles` 的成员从 `const adb::AdbClient m_adb` 改成 `const AdbFileBackend m_backend`，`operate()` 的参数类型也随之从 `adb::AdbClient` 换成 `AdbFileBackend`——**行为零变化**，但远端操作从此只有一个入口，P9 加第二条传输时不用碰页面。
  - 没有采纳 8.3 里那份 `PhoneFileBackend` 虚基类草稿：只有一个实现时，虚接口换来的是每个调用点多一层间接和一个"永远只有一种实现"的 vtable。等到 Shizuku 真的落地再抽象成虚类，`AdbFileBackend` 可以直接成为其中一个实现。
- **能力探测不额外发命令**：一次列举本身就是探测。`classifyListing(folder, listed, message)` 把手机回的原文归类成 `Allowed / Blocked / Missing / Failed`（认 `Permission denied`、`EACCES`、`Operation not permitted`、`No such file`、`Not a directory`、`ENOENT`），其它错误一律 `Failed`，不硬说成"被限制"。
- **记忆**：`FileAccessMemo` 按 `serial + 目录` 记结论，只记 `Android/data` / `Android/obb` 及其子目录（`isProtectedFolder`），实现在 `DeviceManager` 里、随进程存活，两个窗格共用。下次进同一个目录时先按记忆给出提示，不必等列举回来；列举成功则把结论改回 `Allowed`（用户可能刚修好手机）。
- **提示文案**：`PhoneFiles::alert`（`NOTIFY stateChanged`）。它比 `problem`（"This folder could not be read: …"）更具体，`FilesPage` 的 `InlineAlert` 优先显示它；普通目录读不出来时不产生 alert，仍旧只显示 `problem`。
- **跳转入口**：`More` 菜单最上方四项——`Phone storage` / `Android/data` / `Android/obb` / `Download`（`filesGoStorage` / `filesGoAndroidData` / `filesGoAndroidObb` / `filesGoDownload`），走现有的 `openFolder()`，标签随目录走。
  - **偏差**：原计划放在面包屑根节点旁。分栏的窄窗格（`compact`）隐藏了面包屑，菜单在两栏里都在，所以只保留菜单这一处入口，不重复放两处。
- **未做**：Shizuku 路线（P9）；写单个文件被拒仍只有一条 toast（8.4 第三行），没有额外文案。

### 8.3 备用路线：Shizuku（独立里程碑 M4b，可延后）

> 成本提示：这条路线要动协议与手机端，工作量约等于其余模块之和。**排期放在主路线全部验收之后**，不要与主路线并行。

- 前提：手机安装 Shizuku 并激活（无线调试授权），授权伴侣应用（`android/companion`）使用。
- 实现：
  1. 伴侣应用通过 `Shizuku.newProcess` 以 shell 身份执行文件命令（`ls -la`、`stat`、`cat`、`cp`、`mv`、`rm`）；
  2. PC 与伴侣应用之间复用既有 Wi-Fi 链路（`CompanionLink`），新增消息族 `0x2xxx`：`FsList / FsStat / FsRead / FsWrite / FsMove / FsDelete / FsMkdir`；
  3. 握手能力位新增 **bit 14 = 文件操作（经 Shizuku）**（`protocol/SPEC.md` 4.2 里 14–31 现为保留）；
  4. 按 G10 流程：改 `SPEC.md` → 改 `protocol/tools/gen_vectors.py` → 生成向量 → C++（`src/protocol`）与 Java（`android/protocol`）同时通过，再改 `android/companion` 实现。
- 后端抽象（两条路线共用一个接口，先做抽象再加第二条实现）：

```cpp
// 新增 src/app/PhoneFileBackend.h
class PhoneFileBackend {
public:
    virtual ~PhoneFileBackend() = default;
    virtual QString name() const = 0;                       // "adb" | "shizuku"
    virtual bool available(const QString& serial) const = 0; // 能力探测结果
    virtual adb::AdbResult<std::vector<adb::RemoteEntry>> list(const QString& serial, const QString& dir) = 0;
    virtual adb::AdbResult<void> remove(const QString& serial, const std::vector<std::string>& paths) = 0;
    virtual adb::AdbResult<void> rename(const QString& serial, const QString& from, const QString& to) = 0;
    virtual adb::AdbResult<void> mkdirs(const QString& serial, const std::vector<std::string>& dirs) = 0;
    // 传输沿用小流式接口；Shizuku 后端用 cat + 分块，落成 pushFile/pullFile 等价物
};
```

`AdbFileBackend` 包装现有 `AdbClient`（行为零变化）；`ShizukuFileBackend` 走伴侣链路。选择顺序：adb 可用 → adb；否则 shizuku 可用 → shizuku；都不可用 → 文件页只读公开目录并在顶部显示 `InlineAlert`。

### 8.4 降级与文案（必须覆盖）

| 情况 | 判定 | UI |
|---|---|---|
| 无 adb（未连接/未授权） | `PhoneFiles::online == false` | 现有离线态 + `InlineAlert`「Connect the phone with USB debugging」 |
| `Android/data` 列表 `FAIL: Permission denied` | 探测返回失败 | `InlineAlert`（warning）：`This phone does not let adb read this folder. Some ROMs restrict Android/data and Android/obb; the phone's own file manager can still open it.`（**已实施**，走 `PhoneFiles::alert`） |
| 写入单个文件 `Permission denied` | 操作失败 | toast + 只在报告里列失败路径，不整页报错 |
| Shizuku 未激活 | 伴侣回报 not authorized | 设置页给出跳转说明（不自动拉起商店） |

> 第二行的文案改过一次：初稿让人"装 Shizuku 并授权伴侣 App"，但程序现在并不支持 Shizuku，
> 让用户去装一个装好也没用的东西不算降级提示、算撒谎。改成指向手机自带的文件管理器；P9 落地后
> 再把这句补成"装 Shizuku 可以在这里直接读写"。

### 8.5 合规提示（写进帮助文档）

- 只访问用户可见的 `/sdcard`；不尝试 `/data/data`、不尝试提权到 root。
- 不做"绕过系统权限"的隐藏手段；失败即如实告知。
- 手机端 Shizuku 为第三方工具，需在帮助里说明其风险由用户自担。

---

## 9. 模块 M5：文件夹同步

### 9.1 概念

- **Pair（同步对）**：一条配置 = 手机 + 远端目录 + 本机目录 + 方向 + 过滤 + 策略。
- **State（基线）**：上次成功同步后的双方快照，用于三方对比（本地 / 远端 / 基线）。
- **Run（一次运行）**：对一个或多个 Pair 批量执行，产出 Report。

### 9.2 数据文件

`%APPDATA%\GameScrcpy\folder-sync.json`（便携版为 `data\folder-sync.json`，走 `dataDirectory()`）：

```json
{
  "format": "gamescrcpy.folder-sync",
  "version": 1,
  "pairs": [
    {
      "id": "p-01HX9Z3K7Q",
      "name": "Screenshots",
      "serial": "R58M12345AB",
      "local": "D:\\PhoneSync\\Screenshots",
      "remote": "/sdcard/DCIM/Screenshots",
      "direction": "two-way",
      "enabled": true,
      "preserveAttributes": true,
      "deletePolicy": "quarantine",
      "filters": { "include": ["**"], "exclude": [".thumbnails/**", "*.tmp"] },
      "lastRunAt": 0
    }
  ]
}
```

- `direction`: `two-way` | `up` | `down`
- `deletePolicy`: `quarantine`（默认，进隔离区）| `propagate`（直接删对面）| `keep`（不传播删除，只报告）
- `preserveAttributes`: 副本是否沿用对面的修改时间与权限；手机时钟不准、或同步目录放在会被 NAS 改写的盘上时关掉
- `id`：创建时生成，本地唯一，不复用
- 顶层还有一个 `tuning` 对象：`keepReports` / `lockRetries` / `quarantineDays` / `mtimeSlack`（第九轮新增，默认 2，`clamp` 到 `0..60`）。老文件里没有这个对象，逐键回落默认值；`cleanSyncTuning()` 是唯一夹取点。

以上四项都能在配对详情里改（`deletePolicy` 与 `preserveAttributes` 见第十一轮），手改文件仍然有效，两边读同一把尺子。

`%APPDATA%\GameScrcpy\folder-sync\<pairId>.state.json`：

```json
{
  "format": "gamescrcpy.folder-sync.state",
  "version": 1,
  "pairId": "p-01HX9Z3K7Q",
  "generatedAt": 1764260000,
  "entries": {
    "2026/11/a.png": {
      "local":  { "size": 184320, "mtime": 1764250000, "mode": 420 },
      "remote": { "size": 184320, "mtime": 1764250000, "mode": 420 },
      "syncedAt": 1764260000
    }
  }
}
```

- `mode` 用 POSIX 权限十进制（420 = 0644），远端来自 `RemoteEntry::mode`，本地由 `std::filesystem::status().permissions()` 映射。
- 基线只保留"上次同步成功"的条目；删除的对端条目在确认删除后从基线移除。
- 写盘用 `platform::AtomicFile`（先写临时文件再改名）。

### 9.3 增量扫描

- 本地：`std::filesystem::recursive_directory_iterator`，跳过符号链接、`.gamescrcpy-sync` 目录、过滤规则命中的条目；只取 `size/mtime/type`，不读内容。
- 远端：`AdbClient::list` 递归；每层一次请求，深度优先、串行（adb sync 通道不建议并发）。目录深度上限 32，条目上限 200000（超限中止并报 `Too many files`）。
- 过滤：`include`/`exclude` 用 `**` 通配（自己实现 12 行匹配器，不引第三方）。
- mtime 容差 `kMtimeSlack = 2` 秒（adb push 后秒级取整；小于容差视为未变）。
- 大文件进度：复用 `FileTransfers` 的 `TransferProgress`，单文件 > 8 MB 才上报进度，避免刷 UI。

### 9.4 三方对比决策表（**实现必须严格照此表**）

记号：`b/l/r` 表示基线/本地/远端是否存在；`L` = 本地自基线以来有变化；`R` = 远端有变化。

| # | b | l | r | 条件 | 动作 |
|---|---|---|---|---|---|
| 1 | 0 | 1 | 0 | — | 上传（push），写基线 |
| 2 | 0 | 0 | 1 | — | 下载（pull），写基线 |
| 3 | 0 | 1 | 1 | 尺寸相同且 mtime 差 ≤ 容差 | 视为同内容，仅写基线 |
| 4 | 0 | 1 | 1 | 否则 | 冲突：保留远端原名，本地改名为冲突名 |
| 5 | 1 | 1 | 1 | `!L && !R` | 无动作 |
| 6 | 1 | 1 | 1 | `L && !R` | 上传 |
| 7 | 1 | 1 | 1 | `!L && R` | 下载 |
| 8 | 1 | 1 | 1 | `L && R` | 冲突（见 9.5） |
| 9 | 1 | 0 | 1 | `!R` | 本地删除传播到远端（远端副本进手机 `$TRASH` 目录） |
| 10 | 1 | 0 | 1 | `R` | 冲突：远端改、本地删 → 保数据，下载回来 |
| 11 | 1 | 1 | 0 | `!L` | 远端删除传播到本地（本地副本进隔离区） |
| 12 | 1 | 1 | 0 | `L` | 冲突：本地改、远端删 → 保数据，上传回去 |
| 13 | 1 | 0 | 0 | — | 两侧都删，移除基线条目 |

方向过滤（在第 9.4 表之后应用）：

- `up`：只执行「上传 / 删除远端」两类动作；遇到表 2/7/9/10 的下载或删除本地动作 → 跳过并在报告记 `skipped (one-way up)`。
- `down`：对称处理。
- 冲突在单向模式下仍按冲突处理（保护数据），不静默覆盖；用户可在报告里一键"以本地为准/以远端为准"重跑。
- **实现偏差**：表 10/12 不造冲突副本，按"保护性下载 / 上传"执行；表 4 与 9.5 的命名冲突统一取 9.5。理由见 9.11。

### 9.5 冲突

- 命名：`<name>.sync-conflict-<local|remote>-<yyyyMMdd-HHmmss><ext>`，如 `a.png.sync-conflict-remote-20261127-221530.png`。
- 规则：**两个版本都保留**，冲突改名的一方按"本地优先保留原名、远端另存"处理；基线暂不更新该条目（下次跑会再次对比，直到用户处理）。
- 报告里列出冲突，并提供两种操作：`Keep local`（上传覆盖远端）、`Keep remote`（下载覆盖本地）。这是唯一允许覆盖的入口，需二次确认。

### 9.6 文件锁

三种锁，逐层落实：

1. **运行锁（防并发）**：每个 Pair 同时只允许一个 Run；进程内 `std::mutex` + 目录内标记文件 `.gamescrcpy-sync.lock`（内容含 pid + 时间）。启动时若发现标记且未超过 24 h → 提示「This folder is being synced by another session」，允许用户强制接手（删标记）。
2. **本地文件锁探测**：传输前用 Win32 `CreateFileW(path, GENERIC_READ|GENERIC_WRITE, 0, ...)`（不共享）探测；`ERROR_SHARING_VIOLATION` → 该文件本轮跳过，报告 `locked`；重试 3 次，退避 200/400/800 ms（**必须**同行打 `source-rule-allow R9: 等待占用文件释放`）。
3. **远端占用**：Android 无法可靠探测；判定依据是 adb 返回的错误文本（`Permission denied` / `Text file busy` / `Device or resource busy`）→ 记 `locked`，同样重试 3 次。

### 9.7 属性保留（`preserveAttributes: true` 时）

| 方向 | 属性 | 实现 |
|---|---|---|
| 本地 → 远端 | 权限位 | push 后 `adb shell chmod <octal> <remotePath>`；文件默认 0644，目录 0755，本地只读（无 owner write）→ 0444 |
| 本地 → 远端 | 修改时间 | push 后 `adb shell touch -t YYYYMMDDhhmm.ss <remotePath>`（`adb push` 不保留 mtime） |
| 远端 → 本地 | 权限位 | 映射 `RemoteEntry::mode` → `std::filesystem::permissions`（只区分 owner/group/other 的 rwx，不设 ACL） |
| 远端 → 本地 | 修改时间 | `SetFileTime(lastWrite)`；创建时间只在目标不存在时设置 |
| 双向 | 目录时间 | 最后处理（先文件后目录），否则子项写入会改掉目录 mtime |

- Windows 只读属性与 POSIX 权限双向映射：`readonly` ⇄ 去掉 owner write。
- 属性设置失败不算失败：记 `attribute-skipped` 到报告，不回滚数据。

### 9.8 批量与调度

- 队列：`FolderSyncRunner`（新类）持有 `struct RunRequest { QString pairId; }` 队列，**并发度 1**（避免 adb 通道互相拖慢），可用 `std::stop_token` 取消当前 Pair。
- 批量入口：同步页多选 Pair → `Sync selected`；胶囊区按钮 → 同步当前设备的所有 enabled Pair。
- 每个 Pair 一次运行产出：`addedUp / addedDown / updatedUp / updatedDown / deletedLocal / deletedRemote / conflicts / locked / failed / skipped` 计数 + 明细（最多保留 2000 行，超出截断并注明）。

### 9.9 报告与日志

- 落盘：`%APPDATA%\GameScrcpy\folder-sync\logs\<pairId>-<yyyyMMdd-HHmmss>.json`（结构：`{format, pairId, startedAt, finishedAt, counts, items:[{rel, action, reason}]}`）。
- UI 展示：同步页右侧详情面板，按 action 分组，颜色一律取自令牌：冲突 `Theme.colors.warningText`、失败 `Theme.colors.dangerText`、跳过 `Theme.colors.textTertiary`、成功 `Theme.colors.textSecondary`。
- 隔离区：`<localRoot>\.gamescrcpy-sync\trash\<yyyyMMdd>\<相对路径>`。清理由 `SyncTuning.quarantineDays` 控制（默认 `0` = 不自动删，只在报告里说明）；设了天数后每次跑完清掉窗口外的日期目录，只动本机侧。
- 报告保留：`SyncTuning.keepReports`（默认 20）份，每次跑完在写盘之后清理，刚跑完的那份不会被自己删掉。

### 9.10 测试

- `tests/unit/app/FolderSyncPlanTests.cpp`：13 行决策表逐行断言（含方向过滤 ×2、deletePolicy ×3），至少 40 条断言。
- `tests/unit/app/FolderSyncStateTests.cpp`：基线读写往返、原子写、损坏文件回落空基线、超大 state 截断。
- `tests/unit/app/FolderSyncLockTests.cpp`：运行锁互斥、陈旧锁 24 h 后接管。
- `tests/integration/app/FolderSyncAdbTests.cpp`（需 `GS_ADB_TEST_SERIAL`）：真实设备上跑 8 个场景——新增、修改、删除、冲突、只读属性、mtime 保留、锁定文件跳过、取消。
- 测试夹具：`tests/fakes` 里新增 `FakeFileTree`（内存树 + 可注入 mtime/mode），**不要**在单测里连真机。

### 9.11 落地情况（P6，纯引擎，无 UI）

这一轮只做"能算的部分"，一行 adb 也没有盲改——本机没有 Qt6 与编译器，真机执行这一层必须等环境就绪。

| 文件 | 内容 |
|---|---|
| `FolderSync.h/.cpp` | `SyncDirection` / `SyncDeletePolicy`、`SyncEntry` / `SyncTree`、`SyncPair`、`cleanSync*Root`、`**` 匹配器、`folder-sync.json` 读写（`QSaveFile`）、模式 ⇄ `std::filesystem::perms`、`chmod` / `touch` 命令、隔离区路径 |
| `FolderSyncPlan.h/.cpp` | 9.4 决策表、方向过滤、删除策略、冲突文件命名、报告计数 |
| `FolderSyncState.h/.cpp` | 基线结构、读写与截断、`recordSynced` |
| `FolderSyncScan.h/.cpp` | 本地遍历（`std::filesystem`）、远端遍历（`SyncLister` 回调）、过滤/深度/条目上限 |
| `FolderSyncLock.h/.cpp` | 进程内 `SyncRunGuard`、`.gamescrcpy-sync.lock` 标记、24 h 陈旧判定 |

**与前面章节的偏差（实现里都有注释，这里记账）**：

1. **9.4 表第 10/12 行不产生冲突副本。** 这两行只剩一份数据（另一侧删了），若按"冲突"执行会凭空造一份 `sync-conflict-*`，而其实只要把活着的那份拉回来（10）或推回去（12）。实现里它们是 `Pull` + `remote-changed-local-deleted` / `Push` + `local-changed-remote-deleted`，报告仍归"保数据"一类。
2. **9.4 表第 4 行与 9.5 的命名规则互相矛盾**（表说"保留远端原名"、9.5 说"本地优先保留原名"）。统一按 9.5：本地保留原名，远端那份另存 `sync-conflict-remote-*`。
3. **目录不比较 mtime。** 写子文件会改目录 mtime，比较它等于每轮都"有变化"。`syncEntriesAgree` 对两个目录只比"都是目录"。
4. **配置与基线用 `QSaveFile` 落盘**，不是 `platform::AtomicFile`：前者本来就是"写临时文件再改名"，与 `FileBookmarks` 同一套，且不必给测试目标多接一个库。
5. **`touch -t` 前加 `TZ=UTC`。** `touch -t` 按设备本地时区解释时间戳，不加会把 mtime 挪几个小时，基线与真机永远对不上。
6. **`SyncRunGuard` 与标记文件分工。** 前者管同进程双击，后者管另一个 session；标记读不出来时按"陈旧"处理（宁可让用户确认一次，也不要一个坏字节把目录永久锁死）。

**没做（P7b 及以后）**：`FolderSyncRunner` 队列、UI 页面、胶囊按钮。

### 9.12 落地情况（P7a，执行层）

决策表算完之后必须有人真的去搬文件。这一层把"计划"接到"文件"上，同时保持可测：真正碰手机的
部分全部走 `SyncTransport`，单测塞假的进去，一行 adb 也不用连。

| 文件 | 内容 |
|---|---|
| `FolderSyncRun.h/.cpp` | `SyncOutcome`（done/skipped/failed/locked/cancelled）、`SyncRunItem`、`SyncTransport`、`executeSyncPlan`、`countSyncItems`、`SyncReport` 与 JSON 读写、报告落盘与列表 |
| `FolderSyncAdb.h/.cpp` | `makeAdbSyncTransport`：把 `AdbClient` 的 pushFile/pullFile/shell/makeFolders/removePaths/renamePath 包成 `SyncTransport`；shell 的失败从 exit code 与 stderr 里取 |
| `FolderSyncBatch.h/.cpp` | `planSyncBatch`（页面多选 / 全部）、`planDeviceSyncBatch`（胶囊按钮：当前设备的 enabled pair），顺序按配置顺序，被拒绝的点名而不是静默丢弃 |

**执行顺序**：先建后删、浅的先建、深的先删。目录属性（chmod/touch）统一推到所有子项之后，否则
写子文件会把刚设好的目录 mtime 又改掉（9.7 的"最后处理"）。

**冲突的实际做法**（与 9.5 的一句话描述有出入，记在这里）：

1. 把远端那份下载到本地 `X.sync-conflict-remote-<stamp>.<ext>`；
2. 把本地原名那份推回远端，两端原名重新一致；
3. 本轮结束就收敛，不会下一轮再吵一次；冲突副本留在本地（下一轮会被当作新文件推到远端，
   两端都能看见，不影响收敛）。

**属性失败不算失败**：`attribute-skipped` 写在 item 上，`outcome` 仍是 `done`——数据到了，
只是模式或时间没跟上。

**锁**：本地文件在 push 前用 Win32 `CreateFileW`（不共享）探一次，只有 `ERROR_SHARING_VIOLATION`
才算"被占用"，只读文件不会被误判；三次退避 200/400/800 ms 后仍占用则记 `locked`，本轮跳过。
非 Windows 平台该探测恒为"没占用"。

**取消**：`std::stop_token` 在每个 step 之间检查；已开始的 step 跑完，剩下的记 `cancelled`，
报告里与 `skipped` 一起计数（两者都是"这轮没做"，但 detail 写明是取消）。

**报告**：`{format:"gamescrcpy.folder-sync.report", version:1, pairId, pairName, startedAt,
finishedAt, counts, truncated, problem, items:[{rel, action, reason, outcome, detail?,
attributeSkipped?}]}`，最多 2000 行，超出置 `truncated` 而计数仍然完整。文件名
`<pairId>-<yyyyMMdd-HHmmss>.json`，pairId 里任何不安全字符换成 `_`；列表按名字倒序，也就是最新在前。

### 9.13 落地情况（P7b，队列 + 页面 + 胶囊按钮）

| 文件 | 内容 |
|---|---|
| `FolderSyncService.h/.cpp` | QML 单例 `FolderSync`：读 `folder-sync.json`、增删/开关/方向、队列、取消、跑一组、读最近报告 |
| `qml/FolderSyncPage.qml` | 左侧组列表（勾选 + 详情选中）、右侧报告（计数 + 逐条结果）、新建/删除/开关 |
| `qml/FolderSyncDialog.qml` | 选手机、选电脑目录（`FolderDialog`）、填手机目录与名称；错误就地显示 |
| `src/ui/controls/StatusCapsule.qml` | 尾部 `sync` 按钮插槽（`syncAvailable` + `syncRequested`），用 `MouseArea` 避免点穿到窗口 |

**队列语义**：并发度 1（一个 `std::jthread` + `deque`），同一组不重复入队，正在跑的组再点一次不会重入。
`cancel()` 只停当前一组，排队的保留。被点名的组不存在或已关闭 → 返回一句原因让页面弹 toast，
而不是静默什么都不做。

**线程边界**（这一层最容易出错的地方）：工作线程只做扫描、执行、写基线与报告；`m_config` / `m_runningId` /
`m_queue` 一律走 `m_mutex`；**信号与配置文件写入只在主线程发生**，工作线程通过
`QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 把报告交回去。第一次实现在 worker 里直接
`storeConfig()`（会 `emit`），已改回主线程——QObject 不能在自己的线程之外发信号。

**导航**：`NavRail` 与 `PageHost` 同时插入 Sync（第 3 项），Extensions 3→4、Settings 4→5。Main.qml 里
十余处硬编码索引（`showExtension`、三条 `replayTour`、`tourTarget`、两处扩展安装、`hub.extensions`、
`hub.settings`、`settings.search`、扩展兼容提示）逐条改过——**插入一项导航的代价在这里，不在页面上**。

**胶囊按钮的偏差**：手册 11.2 写"点击打开同步面板"，实现改成"就地同步这台手机的所有 enabled 组 + toast"。
理由：投屏窗口是独立的 Window，从那里切主窗口的页面要新增一条跨窗口通道；而按钮本身的价值是"一键同步"，
跳页反而多一步。要在主窗口看报告，走左侧导航的 Sync。这条记在此处，等 P8 统一决定是否补跳页。

**未做**（P8b 已把前三条补上，见 9.14）：~~文件页 `More` 菜单的"同步这个文件夹"入口~~、
~~设置页的同步分组（隔离天数、重试次数）~~（改为同步页的选项弹窗，理由见 9.14）、~~历史报告列表~~、
i18n 补全（`.ts` 未跑 lupdate，存量另有百余条欠账）、真机验收。

### 9.14 落地情况（P8b，历史报告 + 选项 + 文件页入口）

**三个旋钮**（`SyncTuning`，存在 `folder-sync.json` 的 `tuning` 对象里）：

| 键 | 默认 | 范围 | 作用 |
|---|---|---|---|
| `keepReports` | 20 | 1–200 | 每次跑完保留的报告份数，超出按名字（时间戳）丢弃最旧 |
| `lockRetries` | 3 | 0–10 | 本地文件被占用时的重试次数，退避 200 ms 起翻倍 |
| `quarantineDays` | 0 | 0–3650 | `0` = 永不自动清理；`n` = 每次跑完清掉第 n 天之前的日子（今天算第一天） |

- 越界值**拉回**而不是拒收：`cleanSyncTuning` 把 5000 夹到 200、-4 夹到 0、`keepReports=0` 抬到 1
  （0 份会让页面没东西可看）。老文件没有 `tuning` 对象时三个键全走默认。
- **为什么不做成设置页的一个分组**：这三项的语义只对同步成立，存在 `folder-sync.json` 里与 pairs 同源，
  放进 `settings.json` 会让一个功能的状态分居两个文件、两处写盘、两套"改完什么时候生效"。设置页的
  `SettingsCatalog` 还要求每条设置登记 `Facets` 才会被搜索到，代价换不来收益。UI 因此落在同步页右上角的
  齿轮里（`NumberField` ×3，"完成"即关——没有可取消的东西，值在提交时就落盘）。
- 隔离区清理只管 `.gamescrcpy-sync/trash/<yyyyMMdd>` 里 8 位日期的目录（P8c 起两侧都清，见 9.15）。
- 报告清理在**写完本次报告之后**跑：刚跑完的那一份永远不会被自己删掉。

**历史报告**：`reportHistory(pairId)` 返回最多 30 行（每行要解一份 JSON 才有计数，30 份是页面可接受的
上限），`openReport(pairId,name)` 只接受 `listSyncReports` 里真实存在的名字——否则页面能借文件名读盘上任意
文件。报表上方的“以前的运行”下拉在有多于一次运行时才出现，选一次就换成那次的计数与逐条结果。
`reportVariant` 里多了 `name`，值是 `syncReportFileName(pairId, startedAt)`，页面用它判断"现在显示的是哪一次"，
不用服务端记状态。

**文件页入口**：`FilesPage` 的 `More` 菜单在"下载"之后加一项“同步这个文件夹…”，
把当前窗格的 `serial` 与 `files.folder` 塞进 `FolderSyncDialog` 的 `presetSerial` / `presetRemote`，
对话框只问电脑上那一侧。**不做跨页跳转**：跳过去还要让同步页知道要预选哪个远端目录，多一条隐式通道，
而就地弹窗一样能把事办完。

### 9.15 落地情况（P8c，手机侧隔离区清理）

**上一轮为什么只清了本机**：远端 `TrashRemote` 先把手机上的那份 `rename` 进
`<远端根>/.gamescrcpy-sync/trash/<yyyyMMdd>/`。要清理它得先列举、再逐个删；而 adb 的 `LIST` 在目录
**还不存在**时会回 `FAIL`——直接把这次失败当问题报，会给每一台"还没删过东西"的手机挂一条假警告。

**三层，各管一件事**：

- `staleSyncTrashDays(names, keepDays, now)`（`FolderSync.h`，纯函数）：从名字列表里挑出该删的日期。
  本机侧 `pruneSyncTrash` 改成先走它后，"哪几天该走"只有一处判断，两侧不可能给出不同答案。
  名字必须**正好 8 位**且是合法日期：`notes`、`2025112`、`2025112401`、`20251301` 以及同名的
  普通文件一律不动——隔离区里不是本程序写的东西就是用户的。
- `sweepRemoteSyncTrash(trashRoot, keepDays, now, lister, transport)`（`FolderSyncRun.h`）：
  列举 → 只留目录项 → 命名 → 逐个 `removeRemote`。**单个失败不中断**，第一条原因留在 `problem`，
  已经删掉的日期仍在 `removed` 里（页面照样能说"清掉了 N 个"）。`keepDays <= 0` 或空 root
  时**连列举都不做**：手机上一次列举是一次往返，而答案已知是"不用动"。
- `FolderSyncService::runPair`：只在 `quarantineDays > 0` 时先探一次
  `test -d <trashRoot> || exit 3`。"目录还不存在"（退出码 3，靠本程序自己拼出来的
  `shell exited with 3` 那句识别）＝安静跳过；**别的失败**（断连、权限）才写进报告。
  **不认设备端的措辞**：不同 ROM、中文 ROM 的 `No such file or directory` 说法都不一样，拿文本判定
  迟早出错。

**报告多了两个键**：`trashedDays`（数组，实际删掉的日期目录名）与 `trashProblem`（第一处失败原因）。
两者都只在非空时写进 JSON，老报告照常读（`SyncReport::operator==` 里是默认空值，既有往返用例不受影响）。
页面在详情里显示"顺手清掉了手机隔离区里的 N 个日期目录"（`textTertiary`），失败时用 `warningText`
写原因——整轮同步里这是**唯一**不落在电脑磁盘、用户看不见的部分，报告不写就等于没发生。

**失败面与预期**：手机断开 → `probe` 失败 → 只写 `trashProblem`，`report.problem` 仍为空
（同步本身可能完全成功，不该整轮判红）；某一天的目录被别的程序占着 → 其余照删；隔离区根本不存在 →
报告里什么也不写。`pruneSyncReports` 仍在写盘之后，顺序不变。

### 9.16 译文门禁与被推翻的"百余条欠账"（P8d）

**先纠错**：手册从 P8 起一直写着"存量百余条旧文案没有中文"，P8c 那轮我又报成 75 条。两个数都是
**测量错误**，真实缺口是 **5 条**，而且全部出自同一个原因：`FolderSyncBatch.cpp` 里那五句
`QCoreApplication::translate("FolderSyncService", …)` 在整个 `.ts` 里**连 context 都没建**。

错在哪儿：`.ts` 是 XML，`The phone&apos;s screen` 这种行里的 `&apos;` 反解前后长度不同；我拿
`<source>` 原文（未反解）去和 QML 字面量比，凡是带撇号、引号、`&`、`<` 的串都被判成"缺"。
"百余条"里九成是这种假阳性。**结论：凡是拿 XML 当文本做集合比较，比较前必须反解实体**；
更稳的是交给 `xml.etree` 解析（本脚本就是这么做的）。

**新门禁 `tools/check_translations.py`**（CTest `gs_translations`，另有 `--self-test` 9 例）：

- 扫 `src/**/*.qml` 的 `qsTr(...)`，context 取**文件基名**（Qt 运行时就是这么查的）。
- 扫 `src/**/*.cpp|*.h` 的 `QCoreApplication::translate("Ctx", …)` 与 `GS_TRANSLATE_NOOP("Ctx", …)`，
  context 用调用里写死的那个。**只管写明了 context 的形式**：裸 `tr(...)` 的 context 是所在类，
  正则认不出来，硬猜只会制造假红。
- 源串先还原转义（`\"`、`\\`、`\n`、`\u2191`、`\xE9`）再比，`.ts` 用 `ElementTree` 读（实体由它反解）。
- 跨行 `"a " + "b"` **直接把字面量连起来**，中间不加空格——`qsTr(", ")` 这种尾随空格本身就带在
  第一段里，加空格就永远比不中。
- 变量来源（`qsTr(title)`）跳过：它没有静态源串可比，lupdate 也收不到。

**与 `check_source_rules.py` 的 I18N 规则不重叠**：那条管的是"已存在的条目不能留 `unfinished`，
且源串必须是英文"。一条**根本没进 .ts** 的字符串它看不见——因为那不是"未完成"，是"不存在"。
两者合起来才闭环：有条目、条目有译文、源串该是英文。

**这轮补了什么**：`gamescrcpy_zh_CN.ts` 新建 `FolderSyncService` context，5 条
（`%1 requested pair(s) cannot run` / `nothing to sync` / `no phone` / `this phone has no sync pairs` /
`every pair of this phone is switched off`）。全是同步页与胶囊按钮失败时的 toast 文案，之前一直显示英文。

### 9.17 落地情况（P9a，预览 + 逐条决定 + Beyond Compare）

**动机**：P7b 的页面只有"跑"，用户看不到这一轮到底会动哪些文件，冲突也只能事后从报告里读。
SyncBackPro 的做法是**先出清单、清单上每行都能改主意、再执行**，本节把这个流程搬过来。

**决策层（纯函数，`FolderSyncPlan.*`）**

- `SyncChoice`：`Follow`（按方案）/ `Push`（复制到手机）/ `Pull`（复制到电脑）/
  `DeleteBoth`（删两份）/ `Skip`（这次不动）。
- `applySyncChoices(steps, choices, pair, local, remote)`：只改被点名的行。
  **做不到的决定直接丢弃**——本地没有就不能 Push、手机没有就不能 Pull、单向组不能逆着方向复制、
  路径不在方案里就凭空造不出一条。这样"预览开着一半、文件夹已经变了"不会让一次运行做出不存在的事。
- `DeleteBoth` **展开成两条 step**（本地一条、手机一条），因为执行层本来就只会删单侧；报告因此
  会出现同一路径的两行，正对应"两份都不在了"。删除动作仍按 pair 的 `deletePolicy` 决定是进隔离区
  还是真删，用户不需要重新选一遍策略。
- `SyncReason::Chosen` 标记"这是用户定的，不是方案推出来的"，报告和预览都能看出来。

**读两边（`FolderSyncService::previewPair`）**：`planOnly` 的作业进同一条队列（和运行共用那条
单线程，永远不会两个请求同时跟 adb 说话），扫两侧 + 三方对比后发 `preview` 信号，**一个文件都不动**。
`preview` 里带 `counts`（仅电脑有 / 仅手机有 / 冲突 / 复制 / 删除 / 一致 / 跳过）与逐行
`rel/action/reason/group/hasLocal/hasRemote/size/mtime`，页面不再需要认识 action 名。

**执行（`syncChosen(id, choices)`）**：决定表随作业带进工作线程，在 `planFolderSync` 之后套一层
`applySyncChoices` 再交给 `executeSyncPlan`——执行层零改动。

**比较（`compareFile` + `setCompareTool`）**

- 路径存在 `folder-sync.json` 的顶层 `compareTool`；空表示没设，预览里就不显示比较按钮。
  写入前校验"文件存在且不超过 512 字符"；读取时**带换行的手写值直接丢弃**，因为它只会被送进
  进程启动参数。
- 比较也是一个作业：先把手机上那份 pull 到 `<data>/folder-sync/compare/<pairId>/`（相对路径里的
  `/` 换成 `_`，同名不同目录不会互相盖掉），再 `QProcess::startDetached(tool, {本地路径, 取回副本})`。
  取回失败或程序起不来走 `compareProblem` 信号，页面用 toast 说清楚，不静默。

**UI**：`FolderSyncPreview.qml`（对话框）——顶部统计胶囊、逐行选择器（选项按 `hasLocal/hasRemote`
裁掉无意义的）、每行一个比较按钮、"照这个方案执行"直接把决定表交给 `syncChosen`。
选项页新增"用来比较文件的程序"一行：输入框 + 浏览（`QtQuick.Dialogs` 的 `FileDialog`）。

**测试**：`FolderSyncPlanTests` 新增 4 例（决定不外溢、删两份拆两条且随策略、做不到的决定被丢弃、
选项名往返）；`FolderSyncConfigTests` 新增 1 例（比较程序存读 + 换行值被丢弃）。

**已知取舍**：`DeleteBoth` 在两边都有该文件时会写两条报告行；"只删一侧"没有单独提供，因为在三方
对比模型里"本地没了"下一轮就会被当成删除传播，意义含糊——真要做需要一张"只此一次"的例外表，
留到冲突策略那一轮一起设计。

---

## 10. 存储与迁移

- `settings.json` 顶层 `format/version` 保持 `gamescrcpy.settings` / `1`，**只做增量**：新增 `files`、`screen`、`mouseShortcuts`、`folderSync` 四个对象；老文件缺这些键时用默认值，未知键保留原样写回。
- 新增设置页需要扩枚举：`settings::Page` 追加 `Files`、`Sync`（`src/app/Settings.h:17`），同步更新：
  - `src/app/SettingsCatalog.cpp` 的 `kPageNames` 数组与 `static_assert`（现在是 9 项）；
  - `src/app/qml/SettingsPage.qml:23` 的 `groups` 数组（加两组，图标 `folder-open` 与 `sync`）；
  - 每条设置的 `Facets{title, description, keywords, scope}` 都要有，否则设置搜索搜不到。
- 迁移不需要写版本升级代码，但必须保证：删掉设置里新键后程序能正常回默认值。

---

## 11. UI 规范（保证与现有主题一致）

### 11.1 令牌（唯一来源，禁止写死数值）

| 用途 | 令牌 |
|---|---|
| 页面底/卡片/浮层 | `Theme.colors.bgBase` / `bgRaised` / `bgElevated` / `bgOverlay` / `bgFrosted` |
| 描边 | `strokeSubtle` / `strokeDefault` / `strokeStrong` |
| 交互态 | `stateHover` / `statePress` / `stateSelected` |
| 文字 | `textPrimary` / `textSecondary` / `textTertiary` / `textDisabled` |
| 强调 | `accent` / `accentSubtle` / `accentLine` / `accentRing` / `accentText` |
| 语义 | `warning`/`warningSubtle`/`warningText`、`danger`/`dangerSubtle`/`dangerText`、`success`/`successText` |
| 间距 | `Theme.space.xs/sm/md/lg/xl`（4/8/12/16/20） |
| 圆角 | `Theme.radius.sm/md/lg/pill`（6/8/10/999） |
| 控件尺寸 | `Theme.size.toolbar`(44) / `toolbarButton`(36) / `control`(32) / `controlSmall`(26) / `chip`(28) / `icon`(18) / `iconSmall`(16) / `menuItem`(32) / `listItem` |
| 字体 | `Theme.type.title/subtitle/heading/body/label/caption/micro` |
| 动效 | `Theme.motion.fast`(120) / `base`(200) / `standard` 曲线；`reduced` 时自动为 0 |

### 11.2 新页面/新区域清单

| 区域 | 类型 | 位置 | 关键规范 |
|---|---|---|---|
| 标签条 | 新组件 `src/ui/controls/TabStrip.qml` | 文件管理工具栏下 | 高 44；标签高 32；选中 `bgElevated` + 2 px `accent` 下划线 |
| 收藏条 | 内联区域（`FilesPage.qml`） | 内容区顶部 | 高 44；条目 chip 28；`radius.pill` |
| 分栏分隔条 | 新组件 `SplitHandle.qml` | 两窗格之间 | 6 px；hover `accentLine`；拖动改比例 |
| 右上角菜单 | 复用 `Menu`/`MenuItem`/`MenuLabel`/`MenuSeparator` | 文件页工具栏最右 | 服从 `Theme.size.menuItem`，最小宽 `menuMinWidth`(200) |
| 同步页 | 新页面 `FolderSyncPage.qml`（**已实施**） | 左侧导航（Tasks 之后、Extensions 之前），图标 `sync` | 列表 + 右侧详情，双栏用 `ContentPanel` 内嵌 |
| 同步对话框 | `FolderSyncDialog.qml`（**已实施**，入口：同步页“添加组”、文件页 `More` →“同步这个文件夹…”） | 两处 | 复用 `src/ui/controls/Dialog.qml`；`presetSerial` / `presetRemote` 让文件页只问电脑那一侧 |
| 同步选项 | 同步页内联 `Dialog`（**已实施**） | 同步页右上齿轮 | 三个 `NumberField`（1–200 / 0–10 / 0–3650），提交即落盘，只有“完成”一个按钮 |
| 历史报告 | 详情面板上方 `Select`（**已实施**） | 同步页右侧 | 多于一次运行时才出现；最多 30 行；标签由文件名时间戳推出 |
| 胶囊区按钮 | `StatusCapsule` 尾部插槽 | 投屏窗口状态胶囊右侧 | 图标按钮 20 px；hover `stateHover`；点击**就地同步**（见 9.13） |
| 帮助条目 | `help/index.json` + 四份 `.md`（**已实施**） | 帮助首页「使用指南」，`profiles` 之后 | `files`、`folder-sync`；`mirror-window` 补两节与胶囊按钮 |

### 11.3 组件复用（不许自绘）

`Button`、`ToolbarButton`、`Menu`/`MenuItem`、`Dialog`、`SearchField`、`SegmentedControl`、`Switch`、`Select`、`TextField`、`NumberField`、`InlineAlert`、`Toast`、`StatusPill`、`Card`、`SettingsGroup`/`SettingsRow`、`Tabs`、`InfoButton`、`Tooltip`、`FocusRing`。

### 11.4 必须覆盖的状态（每个新页面/区域都要有）

空（无收藏/无标签/无 Pair/无冲突）、加载（`loader-circle` + `Theme.colors.textTertiary`，不做骨架屏）、离线（`InlineAlert` info）、错误（`InlineAlert` danger + 重试按钮）、只读（禁用态 `Theme.disabledOpacity`）、超限（新建按钮禁用 + tooltip）。

### 11.5 图标

- 已有可直接用：`sync`、`folder-open`、`panel-top`、`pin`、`heart`、`plus`、`x`、`ellipsis`、`refresh-cw`、`trash-2`、`pencil`、`history`、`mouse`、`mouse-pointer-click`、`power`、`settings-2`、`layers`、`layout-grid`。
- 缺的（`columns` 左右分栏、`rows` 上下分栏、`star` 收藏）：`star` 用 `heart` 代替即可；分栏方向图标放 `src/ui/icons/custom/split-columns.svg`、`split-rows.svg`（24 网格、1.5 描边、stroke 不用 fill），然后跑 `python tools/gen_icons.py`。

### 11.6 与主题一致性自检（提交前逐条打勾）

1. 没有裸 `#RRGGBB`、裸 px 间距/圆角/字号。
2. 每个 `Text` 有 `textFormat`。
3. hover / press / selected / disabled / focus 五态齐全。
4. 浅色主题（`theme.dark == false`）下对比度 OK（`bgElevated` + `textPrimary`）。
5. `Theme.reducedTransparency` 时不使用 `bgFrosted`。
6. `Theme.reducedMotion` 时动效自动为 0（用 `Theme.motion.*` 就自动满足）。
7. 窗口缩到 900×600 不出现横向溢出。
8. 所有文案走 `qsTr()` 且已翻译。

---

## 12. 里程碑与任务拆解

| 阶段 | 目标 | 主要改动 | 验收 |
|---|---|---|---|
| P0 | 骨架与契约 | `KeyBinding.*`、`PhoneFileBackend.h`、`FilePanes.*`、`FolderSync*` 头文件、CMake 注册、ADR 0120–0126 草案 | 能编译、空实现单测全绿、`all_qmllint` 0 |
| P1 | 鼠标快捷键（**已实施**） | Binding 解析/序列化/合法性、ShortcutDispatcher 鼠标分支、快捷键页 UI | 20+ 断言；手动：中键触发命令、长按触发另一个命令、画面内 X1 透传 |
| P2 | 熄屏/亮屏（**已实施**） | 自动熄屏触发、双击切换四档、设置项 | `ScreenToggleTests`/`ScreenPowerTests` 全绿；真机：投屏自动熄屏、双击切换、亮屏后锁屏提示 |
| P3 | 文件管理基础（**已实施**） | 收藏/常驻/上次目录/右上角菜单 | `FileBookmarksTests` 全绿（本机未跑）；手动：重启程序后回到上次目录 |
| P4 | 多标签 + 分栏（**已实施**，跨窗格拖拽待做） | `FilePanes` 状态层与持久化、双 `PhoneFiles` 实例、标签条、`FilesWorkspace` 分栏容器与分隔条 | 标签恢复、上限 12、方向切换不丢、两窗格互不影响（单测）；跨窗格拖拽未做 |
| P5 | Android/data 直连（**已实施**，Shizuku 待 P9） | 快捷跳转（`More` 菜单）、`classifyListing` 能力探测、`FileAccessMemo` 记忆、`PhoneFiles::alert` 降级文案、`AdbFileBackend` 单一入口 | `PhoneFileBackendTests` 全绿（本机未跑）；三种机型矩阵（Android 11/13/15）手动待做 |
| P6 | 同步引擎（**核心已实施**） | 决策表、基线、两端扫描、运行锁、属性映射与隔离区路径；执行器、报告落盘、UI 属 P7 | 决策表 98 断言、配置 105、基线 45、扫描 42、锁 21（均未跑）；真机 8 场景待做 |
| P7a | 同步执行层（**已实施**） | `FolderSyncRun`（执行器 + 报告）、`FolderSyncAdb`（真 adb 装配）、`FolderSyncBatch`（批量选择） | 执行器 15 用例 / 99 断言、批量 5 用例 / 23 断言（均未跑）；真机 8 场景待做 |
| P7b | 同步 UI + 胶囊按钮（**已实施**） | `FolderSyncService`（队列 + 取消）、`FolderSyncPage`、`FolderSyncDialog`、`StatusCapsule` 插槽、导航插入 | 多选批量、取消、报告可读、胶囊一键同步（本机未编译）；真机验收待做 |
| P8 | 收尾（**已实施**） | 帮助文档（`src/app/help/index.json` + `en/`、`zh_CN/` 的 `files.md` / `folder-sync.md`，并补进 `mirror-window.md`）、i18n 补全、`CHANGELOG.md`、性能与内存自查 | 静态门禁全绿 + 帮助里能查到新功能；`gs_app_tests` 仍需编译后跑 |
| P8b | 收尾补漏（**已实施**） | `SyncTuning`（报告份数 / 占用重试 / 隔离天数）与两处清理、`reportHistory` + `openReport` + 历史下拉、文件页“同步这个文件夹”、新文案译文 | 配置 14 用例 / 142 断言、执行器 16 用例 / 112 断言（均未跑）；真机验收待做 |
| P8c | 远端隔离区（**已实施**） | `staleSyncTrashDays`（两侧共用的日期判断）、`sweepRemoteSyncTrash`（列举 + 逐个删 + 失败不中断）、报告新增 `trashedDays` / `trashProblem`、页面状态行与帮助/译文 | 配置 15 用例 / 148 断言、执行器 18 用例 / 135 断言（均未跑）；真机验收待做 |
| P8d | 译文门禁（**已实施**） | `tools/check_translations.py`（按 (context, source) 比对全部 `qsTr` 与显式 context 的 `translate`，XML 实体与 `\uXXXX` 转义都还原后再比）+ CTest `gs_translations` / `gs_translations_selftest`；补 `FolderSyncService` 整个 context 的 5 条译文 | 自检 9 例全绿；真实仓库 5 条 → 0 条。**此前"存量百余条"的说法作废**，见 9.16 |
| P9（可选） | Shizuku 路线 | 协议 `0x2xxx` + 能力位 14 + companion 实现 | 向量双端通过；无 adb 场景可读写 Android/data |

每个阶段结束必须：`git commit`（英文、≤72 字符首行）→ 跑 4 条门禁 → 更新 `CHANGELOG.md`。

---

## 13. 测试与验收

### 13.1 单测清单（新增文件都要登记 `tests/CMakeLists.txt`）

| 文件 | 目标 | 最小断言数 |
|---|---|---|
| `tests/unit/app/MouseBindingTests.cpp` | 解析/序列化/合法性/长按判定 | 20 |
| `tests/unit/app/ScreenToggleTests.cpp` | 四档位 × 内容区/黑边 × Ctrl | 12 |
| `tests/unit/app/ScreenPowerTests.cpp` | 自动熄屏触发次数 | 6 |
| `tests/unit/app/FilePanesTests.cpp` | 标签/分栏状态 | 15 |
| `tests/unit/app/FilesLastFolderTests.cpp` | 目录恢复 | 8 |
| `tests/unit/app/FolderSyncPlanTests.cpp` | 决策表 | 40（**已实施**：15 用例 / 11 子用例 / 98 断言） |
| `tests/unit/app/FolderSyncConfigTests.cpp` | 过滤匹配、根路径清洗、配置读写与落盘、模式与命令、旋钮默认与夹取、隔离区按天清理与日期命名 | 40（**已实施**：15 用例 / 148 断言） |
| `tests/unit/app/FolderSyncStateTests.cpp` | 基线读写 | 12（**已实施**：7 用例 / 4 子用例 / 45 断言） |
| `tests/unit/app/FolderSyncScanTests.cpp` | 本地遍历、远端遍历、上限、坏名字 | 24（**已实施**：8 用例 / 42 断言） |
| `tests/unit/app/FolderSyncLockTests.cpp` | 锁 | 8（**已实施**：4 用例 / 21 断言） |
| `tests/unit/app/FolderSyncRunTests.cpp` | 执行器：动作落地与顺序、属性、失败/锁定/取消、报告往返与落盘、报告按份数清理、手机侧隔离区清扫 | 60（**已实施**：18 用例 / 135 断言） |
| `tests/unit/app/FolderSyncBatchTests.cpp` | 批量选择：配置顺序、点名被拒、设备批量 | 15（**已实施**：5 用例 / 23 断言） |
| （P7b 无新增单测） | 队列与页面是接线层：QObject、线程、adb 都在里面，单测搭不出这套；它下面的判断已由 Plan/Scan/State/Run/Batch 的断言覆盖 | — |
| `tests/unit/app/PhoneFileBackendTests.cpp` | 后端选择、受保护目录判定、失败归类、按机按目录记忆 | 8（**已实施**：5 用例 / 55 断言） |
| `tests/unit/app/HelpLibraryTests.cpp` | 帮助索引与文件一一对应、链接与图标可解析、按语言取文 | 既有 17 用例（P8 更新 slug 表为 15 条与 `guides.size()==15`） |

### 13.2 手工验收矩阵（真机，至少 1 台 Android 13 + 1 台 Android 15）

| 场景 | 期望 |
|---|---|
| 投屏 → 自动熄屏开 | 首帧后手机显示关闭，画面继续 |
| 双击画面（frame 档） | 熄屏/亮屏切换，游戏只收到一次触摸 |
| 双击黑边（letterbox 档） | 内容区双击无反应，黑边双击切换 |
| 熄屏时双击 → 亮屏 | 画面恢复；若已锁屏显示系统锁屏，提示在手机解锁 |
| 文件管理重开 | 回到上次目录；被删目录则回到存在的祖先 |
| 开 4 个标签后重启 | 4 个标签恢复，活动标签正确 |
| 上下/左右分栏切换 | 两栏目录与标签不丢，比例夹取生效 |
| 跨窗格拖文件 | 目标栏出现文件，源栏刷新 |
| 进入 Android/data | 可列目录、可建目录、可改名、可删（二次确认） |
| 同步：本地新增/远端新增/双侧改/单侧删/双侧删 | 与 9.4 表逐条一致 |
| 同步：冲突 | 出现 `.sync-conflict-*` 两份，报告可 `Keep local/remote` |
| 同步：被占用文件 | 记 locked，重试后仍失败则跳过，不影响其它文件 |
| 同步：属性保留 | 远端 `stat` 的 mode/mtime 与本地一致（±2 s） |
| 同步：批量 3 组 | 串行执行，可取消当前组 |
| 同步：隔离天数 = 3，两端各有 4 天前的目录 | 跑一轮后两侧过期日期目录消失，报告写"清掉 N 个"；手机上 `ls` 复核 |
| 同步：手机侧从未删过东西 | 隔日目录不存在时**不报错**，报告里没有清理那一行 |
| 胶囊区按钮 | 点击**就地同步**当前设备的 enabled 组并 toast（不跳页，见 9.13 偏差） |

### 13.3 收尾门禁（缺一不算完成）

```powershell
cmake --workflow --preset msvc-debug            # 全绿
cmake --build --preset msvc-debug --target all_qmllint   # 0 警告
python tools/check_source_rules.py              # 0 违规
python tools/check_translations.py              # 0 条源串缺条目（CTest gs_translations）
python tools/gen_icons.py --check              # 图标已生成
```

本机没有 Qt 6 与 C++ 编译器，前两条跑不了。P8 实际跑到的只有后两条，加上下面这些静态检查：
帮助索引与文件的一一对应、`help:` 链接目标存在、`:icon:` 名字在 `IconPaths.js` 里、新 `.md` 已进
`qt_add_resources`、QML 括号平衡与 `Theme.*` 令牌存在、`.ts` 是合法 XML 且新页面的每条 `qsTr`
都有条目（跨行拼接的串要把字面量拼起来再比）。

### 13.4 性能与内存自查（P8）

| 处 | 现在是什么样 | 结论 |
|---|---|---|
| 两端扫描 | 深度 32、20 万条目，超限中止并报 `Too many files` | 坏目录不会把内存吃光 |
| 三份树同时在内存 | 本地 / 远端 / 基线各一份；按每条 ~200 B 估，20 万条约 3 × 40 MB | 上限内可接受；再放大要改成"扫一层比一层" |
| 配置 | `folder-sync.json` 4 MB 封顶、id ≤ 64 字节 | 组数由此有界，队列不会无限长 |
| 报告 | 落盘最多 2000 行，计数全量；读取只按文件名 | 页面 `ListView` 惰性渲染，不一次建 2000 项 |
| 队列 | `deque` + 单 worker，同组不重入 | 连点只会多排别的组，不会并发开 adb |
| 拖分隔条 | 只改内存并发 `changed`，松手才落盘 | 一次拖动不写几十次 `files.json` |
| 文件页轮询 | 列表按 `generation` 刷新，不按定时器 | 不占 CPU（R9 也禁了随手定时器） |

---

## 14. 风险与坑（踩之前先看）

| # | 坑 | 现象 | 处置 |
|---|---|---|---|
| K1 | CTest 里需要真机的用例"跳过"被当成通过 | 看着全绿，实际没跑 | 检查输出里是否 `skipped`；要跑就设 `GS_ADB_TEST_SERIAL` |
| K2 | QML 生产构建静默吞模板错误 | 界面某块不渲染，控制台干净 | 第一怀疑模板引用了未导出变量；用 `--demo-device` 起窗口实看 + `all_qmllint` |
| K3 | 新 `.qml` 忘进 `qt_add_qml_module` | 运行时 `module ... is not installed` | 按 G6 登记 |
| K4 | 部分 ROM 的 `Android/data` 访问间歇失败 | 偶尔 `Permission denied`，再试就好 | 探测 + 一次重试；失败按 8.4 给文案，不重试到底 |
| K5 | adb sync 不保留 mtime | 同步后每次都"有变化"，无限重传 | 基线对比加 2 s 容差；push 后 `touch -t` |
| K6 | `rm -rf` 语义的删除不可逆 | 误删远端目录 | 删除走二次确认；同步删除默认 `quarantine` |
| K7 | R9 误伤 | 长按/重试用到定时器被规则拦下 | 同一行写 `source-rule-allow R9: <理由>`，不要关闭规则 |
| K8 | i18n 漏译 | `gs_source_rules` 或 `gs_app_tests` 红 | 改完文案跑 `update_translations`，补齐 `zh_CN` |
| K9 | 双击被画面吞掉 | 感觉"没反应" | 只在 `MirrorInputItem` 的 `mouseDoubleClickEvent` 里做；别在 QML 层再叠 TapHandler |
| K10 | X1/X2 在别的程序里是"后退/前进" | 用户以为全局生效 | 明确"仅本程序窗口内"，设置页写清 |
| K11 | 标签/分栏状态写设置过于频繁 | 设置文件抖动、卡顿 | 合并写（500 ms 节流）+ 关闭页 flush |
| K12 | 同步大目录内存 | 20 万条目爆内存 | 条目上限 + 分批写基线 |
| K13 | 基线文件损坏 | 启动后全量重传 | 解析失败回落空基线并备份坏文件为 `.bak` |
| K14 | Shizuku 常驻需重新激活 | "上次能用这次不行" | 帮助里写清激活步骤；不可用时自动回落 adb |
| K15 | 主题裸数值 | review 打回 | 逐条走 11.6 自检 |

---

## 15. 交付检查单

- [ ] 5 组需求 × 13.2 矩阵全部通过，记录机型与 Android 版本
- [ ] 新增单测文件 ≥ 9 个，全部登记进 CMake，断言数达标
- [ ] 4 条门禁全绿（含 `all_qmllint` 0 警告）
- [ ] 所有新文案有英文源串 + 中文译文（`gamescrcpy_zh_CN.ts`）
- [ ] 帮助文档：`src/app/help/index.json` 增条目，`en/` 与 `zh_CN/` 各一份，`gs_app_tests` 通过
- [ ] `CHANGELOG.md` 增一行
- [ ] ADR-0120 ~ ADR-0126 落进测试名与文档
- [ ] 无注释、无裸数值、无 `FetchContent`、无新增网络依赖
- [ ] `git log` 提交信息英文、首行 ≤ 72 字符

---

## 16. 附录

### A. 给开发 AI 的投喂顺序

1. 先读仓库 `AGENTS.md` + `CONTRIBUTING.md`（规约优先）。
2. 读本文档第 1–4 章（范围、环境、硬约束、命名）。
3. 按第 12 章从 P0 开始，**一次只做一个阶段**；每阶段先出改动清单再改代码。
4. 每阶段收尾跑第 13.3 门禁，把命令输出原样贴回。
5. 遇到本文档未覆盖的问题，停下来提问，不要自行设计。

### B. 变更记录模板（写入仓库根 `CHANGE_LOG.md`，不存在则新建）

```markdown
## 2026-11-27 · P1 鼠标快捷键
- 改了什么：新增 Binding 模型与鼠标派发
- 为什么：需求 M1
- 影响文档：本文档第 5 章
- 测试：gs_app_tests 新增 24 断言，全绿
- 是否已提交：是（commit abc1234）

## 2026-11-27 · P2 熄屏与亮屏
- 改了什么：新增 `settings.screen` 组；`screen::autoOffWanted` / `doubleTapToggles` 纯函数；
  `MirrorInputItem::tryToggleScreen` + `screenToggleWanted` 信号；`DeviceManager::toggleScreenOff`；
  网格窗口双击兜底（`GridWindow::routePress`）
- 为什么：需求 M2
- 影响文档：本文档第 6 章
- 测试：新增 `gs_screen_tests`（28 断言），本机缺 Qt6 未执行
- 是否已提交：是（本次提交）

## 2026-11-27 · P3 文件管理基础
- 改了什么：新增 `FileBookmarks`（`files.json`，按设备存收藏/上次目录/两个开关）与纯函数
  `parseFileMemory` / `writeFileMemory` / `addFavorite` / `favoriteTitle` / `rememberedFolder`；
  `PhoneFiles::Source` 增加 `lastFolder` / `rememberFolder`，`PhoneFiles::open` 恢复上次目录、
  `restoreFallback` 逐级上爬；`FilesPage` 加右上角 `More` 菜单、`favoritesDialog`、常驻收藏条；
  新增 `star` 图标（`gen_icons.py` 重新生成）
- 为什么：需求 M3 前三项
- 影响文档：本文档 7.3 / 7.3.1 / 7.4 / 7.5 / 7.8
- 测试：新增 `FileBookmarksTests.cpp`（约 40 断言），登记进 `gs_app_tests`；本机仍缺 Qt6 与编译器，未执行
- 是否已提交：是（本次提交）

## 2026-11-27 · P4 多标签
- 改了什么：新增 `FilePanes.h/.cpp`（纯状态层 + 单例）：`FileTab` / `FilePaneTabs` / `FilePanesState`、
  `addFileTab` / `closeFileTab` / `activateFileTab` / `setActiveFolder` / `cleanFilePanes` /
  `clampSplitRatio` / `cleanSplitOrientation` / `tabTitle` / `parseFilePanes` / `writeFilePanes`；
  `FilePlace` 增加 `panes`，`FileBookmarks` 增加 `panesFor` / `setPanes`，`favoriteTitle` 改为复用 `tabTitle`；
  `DeviceManager` 创建 `FilePanes` 并把 `Source::lastFolder` 改成"活动标签优先"；
  `FilesPage` 加标签条（`filesTabBar` / `filesTabs` / `filesNewTab`）、`Ctrl+T` / `Ctrl+W` / `Ctrl+Tab` /
  `Ctrl+Shift+Tab`、`onFolderChanged` 里 `FilePanes.syncFolder`
- 为什么：需求 M3 第四项（多标签）
- 影响文档：本文档 7.1 / 7.2 / 7.3 / 7.3.1 / 7.5 / 7.6 / 7.8 / 12
- 测试：新增 `FilePanesTests.cpp`（14 用例、约 60 断言）登记进 `gs_app_tests`；本机缺 Qt6 与编译器，
  只跑了 `check_source_rules.py`（0 违规）、`.ts` XML 解析、QML 括号平衡自检，全部通过
- 未做：分栏 UI 与跨窗格拖拽（见 7.7，阻塞在 `PhoneFiles` 多窗格化，需能编译的环境）
- 是否已提交：是（本次提交）

## 2026-11-27 · P4-2 分栏
- 改了什么：`PhoneFiles` 去掉 `QML_SINGLETON` / `create()` / `s_instance`，改为
  `QML_ELEMENT + QML_UNCREATABLE`，由 `DeviceManager` 造两个实例（拖拽临时目录名加计数器，避免两实例
  同毫秒撞名）；`FilePanes` 增加 `split` / `orientation` / `ratio` / `focus` / `firstPane` / `secondPane`
  属性与 `setSplit` / `setOrientation` / `setRatio` / `previewRatio` / `setFocus` / 六个 `*In(pane, …)`
  方法（旧的 pane-0 方法保留为薄包装，原测试不用改）；新增 `qml/FilesWorkspace.qml`（两窗格 +
  可拖动分隔条）；`FilesPage` 参数化为 `files` / `pane` / `compact`，116 处单例引用改为 `page.files.*`；
  `DevicesPage` 的 Loader 改指向 `FilesWorkspace`；`More` 菜单加"分栏""改为上下/左右分栏"
- 为什么：需求 M3 第五项（分栏），P4 的剩余一半
- 影响文档：本文档 7.1 / 7.6 / 7.7 / 7.8 / 12 / 附录 C
- 测试：`FilePanesTests.cpp` 追加 3 个用例（共 17）；仍无法编译执行，实跑的是 `check_source_rules.py`
  （0 违规）、两个 `.ts` 的 XML 解析、QML 与 7 个 C++ 文件的括号平衡自检
- 未做：跨窗格拖拽互拷（P4-3）；分栏开关没进命令面板
- 是否已提交：是（本次提交）

## 2026-11-27 · P5 Android/data 直连
- 改了什么：新增 `src/app/PhoneFileBackend.h/.cpp`——`FileBackendKind` / `FileBackendAvailability` /
  `chooseFileBackend` / `fileBackendName`、`FolderAccess` / `isProtectedFolder` / `classifyListing`、
  `FileAccessMemo`、`AdbFileBackend`（`list/remove/rename/mkdirs`，纯转发）。`PhoneFiles` 的
  `m_adb` 换成 `m_backend`，`operate()` 形参随之改成 `const AdbFileBackend&`；`Source` 增加
  `knownAccess` / `rememberAccess`，`DeviceManager` 持有的 `FileAccessMemo m_access` 接进去；
  新增 `Q_PROPERTY(QString alert)`，在 `open` / `openFolder` 时按记忆预置、在列举失败时按归类赋值；
  `FilesPage` 的 `InlineAlert` 优先显示 `alert`，`More` 菜单顶部加 `Phone storage` / `Android/data` /
  `Android/obb` / `Download` 四个跳转
- 为什么：需求 M4（无 root 访问 Android/data）的主路线；Shizuku 仍归 P9
- 影响文档：本文档 8.1 / 8.2.1 / 8.4 / 12 / 13.1 / 附录 C
- 测试：新增 `PhoneFileBackendTests.cpp`（5 用例 / 55 断言）登记进 `gs_app_tests`；本机仍缺 Qt6 与编译器，
  实跑 `check_source_rules.py`（0 违规）、两个 `.ts` 的 XML 解析、QML 与 7 个 C++ 文件的括号平衡、
  `page.files.*` 46 个标识符的存在性检查
- 未做：Shizuku 路线（P9）；写单文件被拒仍只有 toast
- 是否已提交：是（本次提交）

## 2026-11-28 · P6 同步引擎核心（无 UI）
- 改了什么：新增 5 对文件——`FolderSync.h/.cpp`（方向/删除策略、`SyncEntry`/`SyncTree`、`SyncPair`、
  根路径清洗、`**` 匹配器、`folder-sync.json` 读写、模式 ⇄ `perms`、`chmod`/`TZ=UTC touch`、
  隔离区路径）、`FolderSyncPlan.h/.cpp`（9.4 决策表、方向过滤、删除策略、冲突命名、报告计数）、
  `FolderSyncState.h/.cpp`（基线读写与截断、`recordSynced`、两侧快照）、`FolderSyncScan.h/.cpp`
  （本地 `std::filesystem` 遍历、远端 `SyncLister` 回调遍历、深度/条目上限）、`FolderSyncLock.h/.cpp`
  （`SyncRunGuard`、标记文件、24 h 陈旧）
- 为什么：需求 M5（文件夹同步）的引擎层，P6；执行器与 UI 留 P7
- 影响文档：本文档 9.4 / 9.11 / 12 / 13.1 / 附录 B
- 测试：新增 `FolderSyncPlanTests`（98 断言）、`FolderSyncConfigTests`（105）、`FolderSyncStateTests`（45）、
  `FolderSyncScanTests`（42）、`FolderSyncLockTests`（21），全部登记 `gs_app_tests`；本机仍无 Qt6 与编译器，
  实跑 `check_source_rules.py`（0 违规）、15 个新文件的括号与字符串平衡、头文件声明与实现的对照
- 未做：执行器（push/pull、隔离区搬移）、报告落盘、UI、胶囊按钮
- 不改 `CHANGELOG.md`：用户还看不到这个功能，写进去只会让人去找一个不存在的入口
- 是否已提交：是（本次提交）

## 2026-11-28 · P7a 同步执行层（仍无 UI）
- 改了什么：新增三对文件——`FolderSyncRun.h/.cpp`（`SyncOutcome`、`SyncRunItem`、`SyncTransport`、
  `executeSyncPlan`、`countSyncItems`、`SyncReport` 与 JSON 往返、`saveSyncReport` / `listSyncReports`）、
  `FolderSyncAdb.h/.cpp`（`makeAdbSyncTransport` 把 `AdbClient` 的六个调用包成 transport）、
  `FolderSyncBatch.h/.cpp`（`planSyncBatch` / `planDeviceSyncBatch`）
- 为什么：P6 只算了计划，没人真的搬文件；这一层把计划接到文件与 adb 上，同时保持单测不需要真机
- 几个决定：① 执行顺序"先建后删、浅建深删"，目录属性推到所有子项之后；② 冲突改为"远端版本存成本地
  `sync-conflict-remote-*`，本地版本推回远端"，一轮收敛；③ 属性失败只标 `attributeSkipped`，不改 outcome；
  ④ 本地占用探测只在 Windows 上做，只认 `ERROR_SHARING_VIOLATION`；⑤ 报告按文件名倒序列出，不依赖 mtime
- 影响文档：本文档 9.12 / 12 / 13.1 / 附录 B
- 测试：新增 `FolderSyncRunTests`（15 用例 / 99 断言）与 `FolderSyncBatchTests`（5 用例 / 23 断言），
  均登记 `gs_app_tests`；本机仍无 Qt6 与编译器，实跑 `check_source_rules.py`（0 违规）、8 个文件的
  括号/字符串平衡与 include 存在性、`SyncEntry`/`SyncStep` 指定初始化器顺序、声明与定义对照
- 未做：`FolderSyncRunner` 队列与取消、同步页、胶囊按钮（P7b）；两套新测试一次都没编译过
- 是否已提交：是（本次提交）
```

### C. 新增命令/设置 id 清单（避免重复定义）

| id | 类型 | 说明 |
|---|---|---|
| `device.screenOff` | 既有命令 | 熄屏/亮屏切换（复用） |
| `mirror.folderSync` | 新命令 | 打开当前设备的文件夹同步面板 |
| `files.newTab` / `files.closeTab` / `files.nextTab` | **未注册** | 标签操作；改用 `QtQuick.Shortcut`（`Ctrl+T/W/Tab`）在 `FilesPage` 内实现，理由见 7.6 |
| `files.splitToggle` / `files.splitOrientation` | **未注册** | 分栏开关只在 `More` 菜单里（理由同上），未进命令面板 |
| `files.favoriteAdd` / `files.favoriteRemove` | 新命令 | 收藏 |
| `settings.screen.offAfterMirrorStart` | 新设置 | 自动熄屏 |
| `settings.screen.doubleTapToggle` | 新设置 | `frame\|letterbox\|ctrl\|off` |
| `settings.mouseShortcuts.holdMs` | 新设置 | 长按阈值 200–1000，默认 350 |
| `settings.files.*` | 新设置组 | 见 7.2 |
| `settings.folderSync.*` | 新设置组 | 隔离天数、重试次数、校验方式 |

## 2026-11-28 · P7b 队列 + 同步页 + 胶囊按钮
- 改了什么：新增 `FolderSyncService.h/.cpp`（QML 单例 `FolderSync`，一个 `std::jthread` + `deque` 串行跑组，
  `cancel()` 只停当前组）、`qml/FolderSyncPage.qml`（组列表 + 报告详情 + 新建/删除/开关）、
  `qml/FolderSyncDialog.qml`（选手机、选目录、填手机路径）；`StatusCapsule` 加 `syncAvailable` +
  `syncRequested` 尾部按钮；`Main.qml` 的 `NavRail` 与 `PageHost` 各插入一项 Sync
- 为什么：P7a 只能算和搬，没有任何入口；这一轮把队列、页面、按钮接上，需求 M5 才算能看到
- 几个决定：① 并发度 1，同组不重复入队；② 工作线程只碰文件与扫描，信号和配置写盘回主线程
  （初版在 worker 里 `storeConfig()` 触发 `emit`，已修）；③ 胶囊按钮**就地同步**而不是跳页——
  投屏窗口是独立 Window，切主窗口页面要新开一条通道，不值当；④ 导航插入后逐条改掉十余处硬编码索引
- 影响文档：本文档 9.13 / 11.2 / 12 / 13.1 / 附录 B；`CHANGELOG.md` 增加一条用户视角说明
- 测试：P7b 是接线层，没有新增单测；跑了 `check_source_rules.py`（0 违规）、5 个 QML 文件的括号平衡与
  `Theme.*` 令牌存在性、`FolderSync.*` 的 16 个被调用成员与头文件逐一对照、`objectName` 无重复、
  C++ 两个新文件的括号/include/声明-定义对照。**仍未编译**
- 未做：文件页 `More` 菜单入口、设置页同步分组、历史报告列表、i18n（`.ts` 未跑 lupdate）、真机验收
- 是否已提交：是（本次提交）

## 2026-11-28 · P8 收尾：帮助、译文、性能自查
- 改了什么：
  - 帮助新增 `files.md`（文件管理：收藏、标签、分栏、Android/data、上传下载、删除）与
    `folder-sync.md`（组、运行与停止、计数含义、冲突命名、隔离区、扫描范围、胶囊按钮、报告位置），
    `en/` 与 `zh_CN/` 各一份；`index.json` 在 `profiles` 之后插入这两条（共 15 篇）；四份 `.md`
    都进了 `qt_add_resources`（漏这一步运行时会说找不到页面，K3）
  - `mirror-window.md` 中英各补两节：**熄屏与亮屏**（自动熄屏、双击四档、电源按钮、唤醒后是系统锁屏），
    以及鼠标键当快捷键（左/中/右/X1/X2、点击与长按、只在本程序窗口、方案优先）；状态胶囊补同步按钮一句
  - `HelpLibraryTests.cpp` 的 slug 表加 `files`、`folder-sync`，`guides.size()` 13 → 15；
    `mirror-window` 的 `previous` 仍是 `capture-card`（新条目插在它后面），既有断言不受影响
  - i18n：新增 `FolderSyncPage`（28 条）、`FolderSyncDialog`（15 条）两个 context，`Main` 补 `Sync`，
    `MirrorOverlay` 补胶囊 toast 一句；`addPair` 的 5 条拒绝原因与 `planSyncBatch` 的 5 条 problem
    原来写死英文、只进 toast/InlineAlert，改成 `tr()` / `QCoreApplication::translate("FolderSyncService", …)`，
    并补了这 10 条译文
- 为什么：P1–P7 的功能用户已经能看到，帮助里却只有旧文章；文案进不了 `.ts` 等于中文用户永远看到英文
- 几个决定：
  1. **不跑 lupdate**：本机没有 Qt 工具链。用脚本按 context 逐条比对"QML 里每个 `qsTr` 是否在 `.ts` 里"，
     跨行拼接的字面量先拼起来再比（第一遍正则只认单行，漏了 `FolderSyncPage` / `FolderSyncDialog` 各一条长句）
  2. **只补本批新增的 context**，不动历史欠账：全量扫下来还有 100 余条旧文案没有中文（AboutPage、AiCorner、
     DevicesPage 等），那是历次 lupdate 停更的存量，一并改会把这次提交变成不可 review 的巨型 diff；
     已记在下面「未做」
  3. 帮助文章不用 `figure:`：新增插图要同步改 `HelpFigure.qml` 的 `case`，收益不抵风险；改用表格与 `:icon:`
  4. 文章放在 `profiles` 之后、`scripts` 之前：文件与同步是"怎么用"，脚本是"怎么折腾"，顺序上更自然
- 影响文档：本文档 11.2 / 12（P8 行）/ 13.1 / 13.3 补实测说明 / 新增 13.4 性能与内存自查；
  `CHANGELOG.md` 无需新增（5 组需求的用户视角说明在 P1–P7b 已写齐）
- 性能与内存自查结论（详见 13.4）：扫描 20 万条目 / 32 层封顶；三份树同时驻留，上限内约 120 MB；
  配置 4 MB 封顶使组数有界；报告 2000 行、页面 `ListView` 惰性渲染；队列单 worker 串行
- 测试：`check_source_rules.py` 0 违规、`gen_icons.py --check` 通过、`.ts` 是合法 XML（195 context）、
  帮助索引 15 条与两语言文件一一对应、`help:` 链接与 `:icon:` 名字都能解析、QML 括号平衡与
  `Theme.*` 令牌存在。**`gs_app_tests` 仍未编译**——`HelpLibraryTests` 的改动同样只做了静态核对
- 未做：存量 100 余条旧文案的中文（需 lupdate 或下一轮专批）、设置页同步分组（隔离天数 / 重试次数 /
  校验方式，目前固定 quarantine、不自动清理）、文件页 `More` 的"同步这个文件夹"入口、历史报告列表、
  真机验收（13.2 全表）、`all_qmllint`
- 是否已提交：是（本次提交）

## 2026-11-28 · P8b 收尾补漏：历史报告、选项、文件页入口
- 改了什么：
  - `FolderSync.h/.cpp`：新增 `SyncTuning{keepReports=20, lockRetries=3, quarantineDays=0}`、
    `cleanSyncTuning`（夹取而非拒收）、`pruneSyncTrash`；`FolderSyncConfig` 多一个 `tuning`，
    `folder-sync.json` 多一个 `tuning` 对象（缺键走默认，老文件照常读）
  - `FolderSyncRun.h/.cpp`：`SyncRunContext` 加 `lockRetries`（默认 3），`waitForUnlock` 按次数循环；
    新增 `pruneSyncReports(logFolder, pairId, keep)`
  - `FolderSyncService`：`tuning` 属性 + `setTuning`、`reportHistory`、`openReport`；`reportVariant` 多 `name`；
    `showLastReport` 改为复用 `openReport`；跑完在写盘之后清理报告与隔离区
  - `FolderSyncPage.qml`：右上齿轮 → 选项弹窗（三个 `NumberField`）；详情上方“以前的运行”下拉
  - `FolderSyncDialog.qml`：`presetSerial` / `presetRemote`
  - `FilesPage.qml`：`More` →“同步这个文件夹…”，带 toast
  - 帮助 `folder-sync.md` 中英各补“选项”“以前的运行”“从文件页建组”，`CHANGELOG.md` 扩写同步条目
- 为什么：9.13 列的三个缺口是这件事看着"没做完"的地方——报告只有最近一份、隔离区只增不减、
  建组必须先去同步页。
- 几个决定：
  1. **旋钮不进设置页**：它们只对同步成立，放 `folder-sync.json` 与 pairs 同源；设置页还要为每条设置登记
     `Facets` 才搜得到。代价记在 9.14，UI 落在同步页齿轮。
  2. **夹取而不是拒收**：手改的 5000 变 200，别让一个数字把整份配置判死；`keepReports=0` 抬到 1。
  3. **隔离区清理只动本机**：远端 `TrashRemote` 得先列举再删，留给以后；界面直说"手机上的那份不动"。
  4. **清理排在写盘之后**：刚跑完那份报告永远不该被自己删掉。
  5. **`openReport` 只认 `listSyncReports` 里的名字**：否则页面能借文件名读盘上任意文件。
  6. **历史只列 30 行**：每行要解一份 JSON 才有计数，100 份会在页面上卡一下。
- 影响文档：本文档 9.9 / 9.13 / 新增 9.14 / 11.2 / 12（P8b 行）/ 13.1；帮助两篇；`CHANGELOG.md`
- 测试：`FolderSyncConfigTests` 12 用例/105 断言 → 14/142（旋钮默认与夹取、往返、隔离区按天清理与
  "不是日期的目录不动"）；`FolderSyncRunTests` 15/99 → 16/112（按份数清理、别的组不受影响、重复清理不蔓延）。
  **均未编译**。静态门禁：`check_source_rules.py` 0 违规、8 个 C++ 文件括号/include 平衡、
  3 个 QML 文件括号与 `Theme.*` 令牌、`FolderSync.*` 19 个被调用成员与头文件对照、`objectName` 无重复、
  `.ts` 合法 XML（195 context）且新页面 `qsTr` 全部有译文
- 未做：远端隔离区清理、存量百余条旧文案、真机验收、`all_qmllint`、P9（Shizuku）
- 是否已提交：是（本次提交）

## 2026-11-28 · P8c 手机侧隔离区清理
- 改了什么：
  - `FolderSync.h/.cpp`：抽出 `syncTrashRoot()`；新增 `staleSyncTrashDays(names, keepDays, now)`，
    `pruneSyncTrash` 改为复用它（"哪几天该走"只有一处判断）
  - `FolderSyncRun.h/.cpp`：新增 `SyncTrashSweep{removed, problem}` 与
    `sweepRemoteSyncTrash(trashRoot, keepDays, now, lister, transport)`；`SyncReport` 加
    `trashedDays` / `trashProblem`，JSON 只在非空时写入（老报告照常读）
  - `FolderSyncService.cpp`：`runPair` 里只在 `quarantineDays > 0` 时用 `test -d … || exit 3` 探一次，
    存在才列举并清扫；结果塞进报告；`reportVariant` 交出 `trashedDays` / `trashProblem`
  - `FolderSyncPage.qml`：详情新增两行（清掉的天数 / 失败原因）；选项弹窗底部那句"只清电脑这侧"
    改成"两侧都清"
  - 帮助 `folder-sync.md` 中英各改隔离区段；`gamescrcpy_zh_CN.ts` 改 1 条、加 1 条；`CHANGELOG.md` 补一句
- 为什么：隔离天数只在电脑侧生效，手机上的 `.gamescrcpy-sync/trash` 只增不减，而用户以为设了天数两边都清。
- 几个决定：
  1. **日期判断只写一处**：两侧共用 `staleSyncTrashDays`；否则本机"今天算第一天"、远端"昨天算第一天"
     这种偏差只会在真机上现形。
  2. **不认设备端文本**：`LIST` 对不存在的目录回 `FAIL`，措辞随 ROM 变；用 `test -d … || exit 3`
     的退出码区分"还没有隔离区"与真失败。
  3. **失败不中断、只留第一条原因**：一天的目录被占用，不该让其余过期目录永远留着。
  4. **报告加两个键而不是塞进 items**：清理不是同步计划的一步，记成 `Failed` 会把"失败 1"错算到文件上。
- 影响文档：本文档 9.14（那句改口径）/ 新增 9.15 / 12（P8c 行）/ 13.1；帮助两篇；`CHANGELOG.md`
- 测试：`FolderSyncConfigTests` 14/142 → 15/148（日期命名与窗口边界、非法名字不动）；
  `FolderSyncRunTests` 16/112 → 18/135（正常清扫与收敛、单条失败不中断、零窗口不列举、列举失败上报、
  空 root 不问手机、报告往返带清扫结果）。**均未编译**
- 静态门禁：`check_source_rules.py` 0 违规、7 个改动文件括号/字符串平衡、头文件新声明都能在 .cpp 找到定义、
  QML 括号与 `Theme.*` 令牌、`FolderSync.*` 成员对照、`.ts` 合法 XML（195 context，`FolderSyncPage` 40 条
  全部有译文）
- 未做：存量百余条旧文案、真机验收（含手机侧清扫）、`all_qmllint`、P9（Shizuku）
- 是否已提交：是（本次提交）

## 2026-11-28 · P8d 译文门禁，以及"百余条欠账"是测量错误
- 改了什么：
  - 新增 `tools/check_translations.py`（`--self-test` 9 例）：按 `(context, source)` 比对
    `qsTr` 与显式 context 的 `translate` / `GS_TRANSLATE_NOOP`，`.ts` 用 `ElementTree` 读
  - `tests/CMakeLists.txt`：登记 `gs_translations` 与 `gs_translations_selftest`
  - `src/app/i18n/gamescrcpy_zh_CN.ts`：新建 `FolderSyncService` context，补 5 条
  - `AGENTS.md`：规则列表加一条，说清它与 `gs_source_rules` 的 I18N 规则不重叠
  - 本文档 13.3 命令块、12 章 P8d 行、新增 9.16
- 为什么：P8 起一直记着"存量百余条旧文案没有中文"，P8c 那轮报成 75 条。**两个数都是错的**，
  真实缺口 5 条，全部来自 `FolderSyncBatch.cpp` 里五句 `translate("FolderSyncService", …)`——
  整个 context 在 `.ts` 里不存在。
- 错的根因：拿 `<source>` 原文（`&apos;` 未反解）与 QML 字面量做集合比较，凡带撇号/引号/`&`/`<`
  的串都被判成缺。"百余条"九成是假阳性。**XML 不能当纯文本比**，交给 `ElementTree`。
- 几个决定：
  1. **context 按运行时的口径取**：QML 用文件基名，C++ 只认写明了 context 的调用。裸 `tr(...)`
     的 context 是所在类，正则认不出类名，硬猜只会制造假红——宁可漏报，不可误报。
  2. **转义先还原再比**：`\u2191` 这类在 `.ts` 里存的是真字符 `↑`，不还原就永远比不中
     （`KeyLabels.cpp` 的 4 条就是这样被误报的）。跨行拼接**不加空格**：`qsTr(", ")` 的尾随空格
     就在第一段里。
  3. **不检查译文内容**：只保证"有条目"，中文写得好不好归 review；`unfinished` 归 `gs_source_rules`。
  4. **不放进 `check_source_rules.py`**：那是"评审守不住的规则"，而这条是"构建守不住的一致性"，
     混在一起会让一个 400 行的脚本变成两种职责。
- 影响文档：本文档 9.16（新增）/ 12（P8d 行）/ 13.3（命令块）/ 本节；`AGENTS.md`
- 测试：`--self-test` 9 例全绿（4 条读全、全已知、未登记被报、C++ context/source 被报、转义匹配、
  变量来源跳过）；真实仓库 **5 条 → 0 条**
- 静态门禁：`check_source_rules.py` 0 违规（新 .py 也在它的 EVERYWHERE 扫描范围内）
- 构建（本轮首次真编译）：`CMakePresets.json` 的 `msvc-base` 补 `/EHsc`——`CMAKE_CXX_FLAGS_INIT`
  会把 MSVC 默认 flags 整串替换掉，Debug 的 `/RTC1` 于是没有异常展开语义，`<chrono>` 报
  `C4530`，叠加 `/WX` 直接把 `src/platform` 编挂。`core-only` 实测 **416 目标全过**，
  `ctest` **179 个 / 178 过**（3 个需真机 skip；唯一红是 `gs_blueprint_tests` 的 BP-014
  性能断言——Debug `/Od` 下 131.8 ms > 100 ms，与改动无关，release/ci 才绿）
- 未做：真机验收、`all_qmllint`（需 Qt）；P8c 遗留的四项功能缺口不变；Android 包因沙箱
  拦 `~/.gradle` 与 `android/*/build` 写入未出
- 是否已提交：是（本次提交）

## 2026-11-28 · 修 ADR-0112：节点预算把宿主自己的 I/O 也算进去了
- 改了什么：
  - `src/exthost/src/InProcess.cpp`：新增 `thread_local` 宿主耗时累加器与 RAII 守卫 `HostTime`，
    盖在会等外部世界的宿主入口上（`store_get/set`、`setting_get`、`claim/release`、
    `call_service`、`device_list/open/write/control/close`）；`InProcessModule::call` 把这段
    从 `took` 里减掉（夹到 0 以上）再和 `kNodeBudget`（100 ms）比
  - `src/exthost/src/Hosted.cpp`：新增 `Impl::answerWait()` = `max(budget, hangLimit)`，
    `HostedModule::call` 与 `Impl::ask` 都按它等答案；超时的提示里报真实等待值
  - `tests/unit/app/NativeExtensionTests.cpp`：两条回归用例（见下）
  - `docs/extensions/native.md`：`store_get/set` 那行补一句"读写等待不算在节点预算里"
  - `CHANGELOG.md`：未发布 → 修复
- 为什么：本机第一次把 `GS_BUILD_APP` 打开后，ADR-0112 那条 store 用例红，且**红的用例会漂**。
  症状（`remember` 返 true 但 `recall` 空串、加载超深文件后 `remember` 恒 false、`recall` 不存在的键
  却正常）指向 JSON 嵌套解析，实测 `nlohmann::json::accept` 对 8/30/64/100 层全部接受，排除。
- 真因：**节点预算被算了两遍**，两个计时器都不合理。
  1. guest 侧 `call` 用墙钟把节点整段调用计入，而节点里调 `store_set` 的**写盘等待也在里面**；
     本机首次落盘实测 704 ms（`patiently` 为共享冲突睡 50/100/150/250…，杀软占文件时就这样），
     于是节点被判 `TooSlow`，可它自己什么都没算。
  2. host 侧等答案只等 `budget`(100 ms)，而看门狗杀进程用 `hangLimit`(2 s)：答案晚到就整个丢掉，
     节点白干；一个慢调用还会把后续调用一起拖成超时——这就是"红会漂"。
- 几个决定：
  1. **预算只有一个口径**：只算节点自己的耗时（guest 量、减掉宿主回调），host 只负责别把答案等丢。
     "太慢"的判定权归量到数的那一侧，报的也是它的数字（"the node took 150 ms"），
     而不是 host 的"did not answer within"。
  2. **host 侧等 `hangLimit` 而不是另设一个魔数**：看门狗本来就是"多久没答就杀"，等得比它短
     只会制造"答案到了却没人接"。真挂死的节点仍会被杀。
  3. **守卫用 RAII 而不是在 `call` 里判断"当前是否在宿主回调内"**：后者要维护状态机，
     而守卫放在函数第一行，任何 return 路径都覆盖，还能自动嵌套累加。
  4. **只盖会等外部世界的入口**：`log`/`notify`/`emit_event` 这些是队列操作，微秒级，加了反而噪声。
- 测试：`gs_app_tests` **1288/1289 过**（48839/48840 断言）。新增两条，都做过"撤掉修法必变红"验证：
  - `the store a node was given is not charged to the node's own budget`：假 `HostServices` 的
    `storeGet/storeSet` 各睡 160 ms，节点仍须返回成功（撤掉减法 → 报 "the node took 160 ms"）
  - `a node that overruns its budget is reported by the guest, not as a silent process`：节点睡 150 ms，
    必须是 guest 的"the node took …"（撤掉 `answerWait` → 变成 host 的 "did not answer within"）
  - 剩下那条红是 `ExtensionUpdatesTests` 往 `%APPDATA%\WorkDaddy\...` 解包时报
    `archive-write-failed`，单独复跑通过，属本机沙箱/杀软偶发
- 静态门禁（四条全绿）：`check_source_rules.py` 0 违规、`check_translations.py` 0 缺失、
  `check_qml_aot.py build/msvc-debug` 223 个 QML 文件 0 次"对无 metaobject 类型取属性"、
  `gen_icons.py --check` 通过
- 构建：`msvc-debug` 全量绿；`msvc-release`（LTO）`BUILD=0`
- 测试（release）：`ctest --test-dir build/msvc-release -j 4` → **196 项 100% 通过**
  （192 实跑、3 个真机用例 skip、`gs_endurance_smoke` 127 s、`gs_app_tests` 266 s）。
  debug 下那条 `ExtensionUpdatesTests` 的偶发红在 release 复跑未再出现。
- 出包：`tools/package.ps1 -NoSetup -Smoke` →
  `dist/GameScrcpy-2.2.1-portable.zip`（78.1 MB）、`dist/GameScrcpy-2.2.1-symbols.zip`（138.6 MB）；
  脚本自检 `imports: all 99 programs and DLLs find what they import`、
  `gs.exe --version` = `gs 2.2.1`、`GameScrcpy.exe --smoke-test` = `first frame shown`。
  **安装包没出**：本机没有 Inno Setup，`-NoSetup` 跳过 `setup.exe`（要出就装 Inno Setup 6/7 或设 `GS_ISCC`）。
- Android：`:companion:assembleDebug`（10.0 MB）与 `:server:assembleRelease`（215 KB，
  只为桌面包里那份 `gs-server.apk` 的 dex）均 `BUILD SUCCESSFUL`
- 未做：真机验收、`all_qmllint`；P9 Shizuku 与跨窗格拖拽等四项功能缺口不变
- 是否已提交：是（本次提交）

## 2026-11-28 · 右键快捷键提示、双击亮屏改成手机端翻转、文件右键剪切/复制/粘贴
- 改了什么：
  - `src/app/KeyBinding.h/.cpp`：把"为什么不能绑"抽成 `bindingProblem()`，和 `bindingAllowed()` 放一起，
    `Commands::shortcutProblem()` 直接复用它。规则没变（裸左/右键不许、中键/X1/X2 随便绑，
    Ctrl/Alt/Win/Meta 任一即可，Shift 单独不算），但提示换成用户能懂的那句
    "Left and right also click the picture, so they need Ctrl, Alt or Win."
  - 协议新增 `ToggleScreen`（`0x030C`，无负载）：`protocol/SPEC.md` 第 7 章补语义与状态行，
    `protocol/tools/gen_vectors.py` 加无负载消息与 golden vector，重生成后
    `wrote 372 vectors covering 68 message types`；C++ 侧 `Messages.h` / `Codec.h`，
    Java 侧 `MessageType` / `Messages`；`GoldenVectorTests` 覆盖数 67 → 68
  - 手机端：`InputController.screenOn()` 读 `PowerManager.isInteractive()`，`wake()` 注入
    `KEYCODE_WAKEUP` 的 down/up；`ServerSessionHandler.toggleScreen()` 按真实状态翻转
    （灭着就唤醒，亮着才关显示）；`SetDisplayPower(true)` 也先 `wake()`，
    `backOrScreenOn()` 复用同一个 `wake()`
  - 桌面端：`SessionController::toggleScreen()` 在 Streaming 且握手带 `kDisplayPower` 时发
    `ToggleScreen`；`DeviceManager::toggleScreenOff()` 不再按本地 `screenOff` 推算开关方向，
    只翻图标提示并注明"真正翻转由手机决定"
  - `src/app/Settings.h`：`screen.offAfterMirrorStart` 默认 `false` → `true`（仍是 `Scope::Device`，
    Video 页有开关，关掉即恢复旧行为）
  - 文件页右键（`src/app/qml/FilesPage.qml`）：文件行菜单加"加入收藏 / 取消收藏"、"同步这个文件夹"、
    "剪切"、"复制"（收藏与同步只在选中是文件夹时出现）；空白处菜单加"粘贴"与
    "粘贴 %1 项"，描述用 `page.files.clipboardText`
  - `PhoneFiles`：新增 `clipboardCount/clipboardIsCut/clipboardText/selectedFolder` 与
    `copySelection(cut)/paste()/forgetClipboard()`；跨手机拒绝、同目录拒绝、
    剪切落地后（`operated()` 成功分支）清空剪贴板
  - `FileTransfers::pasteTargets(sources, folder)` 抽成纯函数，供 `paste()` 与测试共用
  - `AdbClient::copyPaths/movePaths` + `copyCommand/moveCommand`：每对都写
    `if [ -e <target> ]; then echo 'already exists' >&2; exit 1; fi; cp -a <src> <dst>;`，
    目标已存在即整批失败；`removablePath()` 限制绝对路径；`cp -a` 保留权限与时间戳
  - 图标：新增 `src/ui/icons/custom/scissors.svg`、`clipboard-paste.svg`，
    `gen_icons.py` 重生成 `IconPaths.js`（113 个）
  - 译文：补 `Cut/Copy/Paste/Paste %1 items/Could not paste: %1/Those files were copied on another phone/
    Those files are already in this folder` 以及 6 条复数条目，全部带 `numerus="yes"`
- 为什么：
  1. "双击投屏窗口没亮屏"的真因不是手势没触发，而是**客户端拿自己记忆的开关去发命令**。
     手机自己睡下去以后（超时熄屏），电脑还记着"亮着"，于是双击发的是"关屏"。
     现在只发"翻转"，由手机按真实电源状态决定，客户端状态退回成纯图标提示。
  2. issue #9（NuoRan/GameScrcpy）里的关键是 `SurfaceControl.setDisplayPowerMode` 在 DOZE 下
     顶不过系统策略，必须先 `KEYCODE_WAKEUP`。本仓库 `backOrScreenOn()` 早就有这个注入，
     所以方案可行，只是要把它提成公用的 `wake()` 并接到翻转与 `SetDisplayPower(true)` 上。
  3. "投屏后没有自动熄屏"是默认值问题：功能在（`screen::autoOffWanted` + `setScreenOff`），
     但 `offAfterMirrorStart` 默认关，用户装完就看不到效果。改成默认开后，功能与承诺一致，
     想保留常亮的按设备关掉即可。
  4. 粘贴不覆盖：手机上的 `cp`/`mv` 默认会覆盖同名文件，误操作不可撤销。
     沿用 `renameCommand` 的守卫写法，让冲突变成一次明确失败。
- 测试：
  - `gs_adb_tests` 69/69（535 断言）：新增复制/移动用例——`cp -a` 后内容/时间/权限都在且源还在，
    `mv` 后源消失，目标已存在时报 `already exists`，
    以及数量不等 / 相对路径 / 根目录三条协议守卫
  - `gs_app_tests` 全绿（单独跑 509 s）：新增"粘贴目标"纯函数用例、跨文件夹复制与剪切粘贴流程
    （复制后剪贴板保留、剪切落地后清空、同目录拒绝）、"双击发 `ToggleScreen` 且手机没能力时不发"、
    "默认熄屏开"四条
  - `gs_shortcut_tests` 25/25（290 断言）：裸左/右键与 Shift+右键被拒、提示语、Ctrl/Alt/Meta 放行
  - `gs_screen_tests` 6/6、`gs_protocol_tests`、`gs_session_tests` 均绿
  - 夹具修正：`FakeAdbServer::words()` 以前只按空格断词，`cp -a 'a' 'b';` 的目标会带一个分号，
    复制"成功"却没落地；现在按真实 shell 也按 `;` 断词
  - 已知红不变：`gs_blueprint_tests` BP-014（Debug `/Od` 下 134.9 ms > 100 ms，release/ci 才绿）；
    `NativeExtensionTests` 的 AppContainer 用例在 `-j 4` 并发下偶发 2 s 超时，单跑通过
- 静态门禁（四条全绿）：`check_source_rules.py` 0 违规、`check_translations.py` 0 缺失、
  `check_qml_aot.py build/msvc-debug` 223 个 QML 文件 0 次越界取属性、`gen_icons.py --check` 通过
- 未做：真机验收（双击亮屏、自动熄屏必须真机确认）；Android 端本轮只改源码未编译
  （本轮只出 Windows，Java 侧 `ToggleScreen`/`wake()` 需靠 `BYA` 编一次验证）
- 是否已提交：是（本次提交）

## 2026-11-28（第三轮）· 同步删除方向修正、右键单独绑定、投屏窗口记位置
- 改了什么：
  - `src/app/FolderSyncState.cpp`：`saveFolderSyncState` 先 `create_directories(parent_path)`。
    首跑时 `<data>/folder-sync` 目录还不存在，`QSaveFile` 只会在目标旁边开临时文件，写不进去就
    返回 false —— 报告里那句 "the record of it could not be saved" 就是这么来的。
  - `src/app/FolderSyncPlan.cpp`：9.4 表第 9/11 行的动作对调。
    `here == nullptr`（本地删了）→ `TrashRemote` + `DeletedLocal`；
    `there == nullptr`（远端删了）→ `QuarantineLocal` + `DeletedRemote`；
    `Propagate` 时 `DeletedLocal ? DeleteRemote : DeleteLocal`。原来的实现反了：用户在本机删掉
    文件，程序去 `rename` 一个已经不存在的本地文件，报 "cannot move to trash"（首跑基线丢了的
    情况下更糟——整台手机被当成新文件重新拉回本地）。
  - `src/app/KeyBinding.cpp`：`bindingAllowed` 只拒绝**裸左键**；裸右键放行。
    `bindingProblem` 改成 "The left button clicks the picture, so it needs Ctrl, Alt or Win."，
    非左键的鼠标问题给单独的 "This app cannot bind that mouse button."。
  - `src/app/Commands.h/.cpp`：新增 `usesMouse(button, scope)`（任意修饰/手势是否用到该键）。
  - `src/app/MirrorWindow.cpp`：`applyClaims` 把命令快捷键也算进 `rightClaimed`，并在
    `Commands::shortcutsChanged` 时重算（`UniqueConnection`），绑了右键之后扩展菜单自动隐藏。
  - `src/app/Settings.h`：新增 `std::map<std::string, WindowPlacement> mirrorWindows`
    （key = 手机 serial，`v.map` + `kMaxWindowKeyLength = 128`）。
  - `src/app/AppSettings.h/.cpp`：`placeWindow`/`capture` 支持 `mirror:<serial>` 前缀
    （`windowSlot` 两个重载），新增 `rememberedWindow(which)` 供调用方区分"恢复过"与"没有记录"。
  - `src/app/DeviceManager.cpp`：`openMirror` 在 `placeInGrid` 为假时先 `placeWindow(...,
    "mirror:" + serial)`；有记录就直接用记录的位置，没有才 `stepAside`；返回最大化则
    `showMaximized()`。
- 为什么：
  1. 用户实测"电脑上删了文件，再同步又被恢复"。日志里第一轮就写着基线保存失败，第二轮
     `addedDown: 6` 正是被删的那 6 个。根因不是删除策略，而是**首跑基线没落盘** → 全部当"新远端"拉回。
  2. 即使基线在，删除方向也是反的：动作名按"谁的副本被移走"命名，但赋值时把两侧调换了，
     于是 `QuarantineLocal` 去移一个不存在的文件。手册 9.4 表第 9/11 行的中文描述也跟着写反了，
     这次一并改。
  3. 右键的第二个用途只是扩展菜单，而菜单早就有 `rightClaimed` 开关；把右键从"必须带修饰键"
     里摘出来，既满足"右键当快捷键"，也不会两边抢同一次按下。
  4. 投屏窗口的位置此前每次都由 `stepAside` 重新算，多屏用户每次都要重新摆。复用主窗口那套
     `WindowPlacement` + `fitWindow`（含"屏幕不在了就回主屏居中"的夹取），按手机分别记。
- 测试：
  - `FolderSyncPlanTests`：9/11 两行、单向 up/down 的删除方向、deletePolicy 三种、计数用例
    全部按正确方向改写（`counts.deletedRemote` 现在记"手机那份被移走"）
  - `FolderSyncStateTests`：新增"首跑时状态目录不存在也能写进去并读回"
  - `FolderSyncRunTests`：新增"删掉整个文件夹时，本地那份不会被挪进它自己的回收站副本里"
    （子项先移走会建出 `trash/<日期>/<目录>`，Windows 的 `rename` 拒绝已存在的目标 → 先删空壳）
  - `SettingsTests`：新增"每台手机的窗口位置各自保存，且不影响 hubWindow"
  - `MouseBindingTests`：裸右键可绑、裸左键与 Shift+左键被拒、提示语
- 已知限制：手机侧回收站里的同名目录（删整个文件夹时）会让 `mv` 把空目录嵌一层
  （`trash/<日期>/<目录>/<目录>`）；文件不会丢，只是目录层级多一层，本轮未处理。
- 未做：冲突处理策略（用户要求后续参考 SyncBackPro 的操作逻辑再加，本轮不做）

## 2026-11-28（第四轮）· 同步列表改成两栏对比、拖入落点可配、APK 拖入问一次、平板尺寸投屏

### 1. 同步预览改成"两栏对比列表"

原先是一行一条 `rel + 状态胶囊 + 下拉框`，看不出"本地有什么、手机有什么"。现在照参考图
（`同步文件对比列表.png`）改成文件管理器式的两栏表：

| 本地 | 大小(字节) | 修改时间 | 动作 | 手机 | 大小(字节) | 修改时间 | 类型 |
|---|---|---|---|---|---|---|---|
| 只有本地的那份高亮 | 3,291,871 | 2026-11-27 21:10 | → 复制到手机 | （空） | | | .prt |
| 两边都有且不同 | 5,006,181 | 2026-11-27 17:20 | ⚠ 冲突 | 5,006,181 | 2026-11-16 03:.. | .7z |
| 只有手机上的 | （空） | | | ← 复制到电脑 | 50,624 | 2026-11-27 20:58 | .pdf |

- 颜色沿用"复制=绿、冲突=黄、删除=红、一致=灰"，与表格底色一致（`successSubtle` /
  `warningSubtle` / `dangerSubtle`），文字用对应的 `*Text` 令牌，深色主题下照样可读。
- 动作列里放图标（→ / ← / ⚠ / 🗑 / ✓）+ 文案，**点击整格弹菜单**逐条改主意
  （Follow / 复制到手机 / 复制到电脑 / 删除两份 / 这次先不动），已改过的行底色换成 `accentSubtle`。
- 类型列由 `syncExtensionOf()` 算（最后一段扩展名、小写；目录、`.gitignore`、结尾带点的名字没有）；
  目录行名字前有文件夹图标。
- 表头分三段：左半"本地路径"、中间"动作"、右半"手机路径"，一眼知道哪边是这边。
- 顶部四个胶囊：复制 / 删除 / 冲突 / 一致 的计数（原来的六个合并了，"仅本地/仅手机"其实在列表里
  就能看出来）。

服务层只多了两个字段（`directory`、`ext`），`QVariantMap` 结构不变，QML 侧不认识动作名的问题
仍然由 `syncGroupOf()` 在 C++ 里解决。

### 2. 拖到投屏窗口的文件去哪：可配，默认 `Download/gamescrcpy`

- 新增设置项 `files.dropFolder`（**按手机**可覆盖）。留空 = `/sdcard/Download/gamescrcpy`。
- 落盘前先 `adb shell mkdir -p`，所以第一次往一个还不存在的文件夹里拖也不会失败。
- 设置里是"拖入的文件"卡片：只读输入框 + `更改…`，点开是**手机文件夹浏览器**
  （`PhoneFolderPicker.qml`：上一层、子文件夹列表、当前路径），选完写回设置。
- 手机文件夹列举走 `QThreadPool` + `Qt::QueuedConnection` 回投（`DeviceManager::listPhoneFolders`
  → `phoneFoldersListed`），`adb shell ls` 不占 GUI 线程。

### 3. 拖入 APK 会问一次：安装，还是只复制

以前拖入 APK 一律直接安装。现在松开后弹一个对话框：

- **安装**（默认，回车）：走原安装流程；
- **只复制**：APK 当普通文件推到落点文件夹（"把别人的安装包放进手机"这种用法）；
- 同一次拖入里的非 APK 文件不管选哪个都照样复制。

拖放提示文案也改了，会显示当前落点（`Drop to copy to /sdcard/Download/gamescrcpy`）。

### 4. 多应用分别投屏 + 平板尺寸

- 一个应用一个窗口的能力早就有（每个窗口一条独立会话，`ConfigureVideo.source = 1`，
  服务端建虚拟显示器、`StartApp.onVideoDisplay = 1`），这次补齐"同时开多个"的可用性：
  同一个包只在**同样的显示尺寸**下复用窗口（`Row.appTablet`），换尺寸会另开一个，
  所以同一应用可以同时有"手机尺寸"和"平板尺寸"两个窗口。
- 新增 **平板尺寸** 选项（应用列表右键菜单 / 工具条"更多操作"菜单）：
  `1280×800 @ 160 dpi`，即 1280×800 dp，超过 600 dp 的 tablet 阈值，浏览器之类会画平板布局
  （标签栏与工具栏占屏更小）。这条只是给 `ConfigureVideo` 填 `virtualWidth/Height/Density`，
  协议与 Android 端零改动。

### 5. 规则：所有路径设置都用选择器

以前有些路径是手输的（比较程序、同步组远端文件夹）。手输错一个字符，错误要等到很后面
（复制开始、比较器启动不了）才暴露。现在统一成：

- Windows 侧路径 → `FolderDialog` / `FileDialog`（录像位置、比较程序）；
- 手机侧路径 → `PhoneFolderPicker`（拖入落点、同步组远端文件夹）；
- 输入框一律 `readOnly`，只显示当前值。

这条已写进开发手册（`GameScrcpyZ-开发环境与踩坑手册.md` 第 37 条）。

### 测试与门禁

- `FolderSyncPlanTests`：新增"类型列是文件自己的扩展名"（大小写、多段、目录、dotfile、结尾点）。
- `SettingsTests`：新增"拖入落点是设置、空值不落盘、按手机可覆盖、类型错误被记诊断"。
- `SessionControllerTests`：新增"每个应用一个窗口要独立显示器；平板尺寸带 1280×800@160，
  不带尺寸时三个字段仍是 0（服务端取手机自己的尺寸）"。
- `AppCatalogTests`：启动参数多一个 `tablet`，断言 `tablet` 单独为真不会绕开独立显示器。
- 译文：新增 42 条（`PhoneFolderPicker`、`DropFolderSetting` 两个新 context + 各页新增文案）。

## 2026-11-28（第五轮）· 冲突处理策略（SyncBackPro 式）、同步组的方向可选

用户要求"冲突处理参考 SyncBackPro 的操作逻辑"。SyncBackPro 的做法是：每个作业先定一条
"两边都改过时听谁的"的规矩，跑的时候按规矩走，而不是把冲突堆给人逐条点。

### 1. 策略是**计划层**的，不是运行层的

`SyncConflictPolicy` 放在 `SyncPair` 上，`planFolderSync()` 在出计划时就把冲突改写成
`Push` / `Pull`：

```cpp
enum class SyncConflictPolicy : std::uint8_t {
    KeepBoth,   // 保持原行为：两份都留，手机那份改名
    LocalWins,  // 电脑的覆盖手机的
    RemoteWins, // 手机的覆盖电脑的
    NewerWins,  // 改得晚的赢；分不出来就还是冲突
};
```

这样做的三个好处：

- 运行层（`FolderSyncRun.cpp`）**零改动**：它本来就只会"上传 / 下载 / 搬走 / 删"，
  策略只是让计划吐出不同的 action；
- 预览页照原样显示结果（绿的是要复制），用户看到的就是真要发生的事；
- 报告能说清来由：新增 `SyncReason::ConflictLocalWon` / `ConflictRemoteWon`
  （`"conflict-local-won"` / `"conflict-remote-won"`），而不是让 action 说"上传"、
  reason 说"两边都改过"，读者自己去猜为什么。

### 2. 三条边界，都是"宁可不做"

1. **方向优先于策略**：策略在 `pair.direction` 检查**之前**应用，所以"只下载"的组即使
   选了"以电脑为准"，冲突仍然变成 `Skipped / OneWayDown`。承诺"电脑赢"不能把单向组
   变成上传组。
2. **目录 vs 文件不参与**：`here->directory == there->directory` 才应用策略。一边是文件夹、
   一边是同名文件时，"覆盖"会毁掉一整棵树，这种行永远留作冲突。
3. **`NewerWins` 的平局不猜**：adb 只报整秒，差距 `<= mtimeSlack`（2 秒）算分不出高下，
   继续保留两份。这是唯一不会丢版本的读法。

### 3. 顺手补上"方向"下拉

`setPairDirection()` 早就存在，但**从来没有 UI 入口**（只有 `addPair` 的默认值双向）。
这次把两个下拉放在同步页详情面板同一行：

- `Direction`：双向 / 只上传 / 只下载 → `setPairDirection`；
- `Both changed`（两边都改过时）：都保留 / 以电脑为准 / 以手机为准 / 以较新的为准
  → 新增的 `setPairConflictPolicy`。

两个都在 `onActivated` 里立刻落盘，并用 `Qt.binding` 恢复 `currentIndex` 的绑定（用户交互会
打断绑定，这是这个仓库里 `Select` 的既有写法）。

`setPairConflictPolicy` 还会在**预览对话框开着**时重新跑一次 `previewPair()`：旧预览是按旧
策略算的，留着它等于给人看一份不会执行的计划。

### 4. 配置字段

`folder-sync.json` 的每组多一个 `"conflicts"`，取值 `keep-both`（默认）/ `local-wins` /
`remote-wins` / `newer-wins`。未知拼写一律回落到 `keep-both` —— 手改文件写错一个词，
不该变成"覆盖某一侧"。

### 测试与门禁

- `FolderSyncPlanTests` 新增 7 个用例：默认仍是冲突；`local-wins`→Push、
  `remote-wins`→Pull（含"两边都是新文件"这条路径）；`newer-wins` 的两种胜出与两种平局
  （同一秒、差 1 秒）；单向组不被策略掰弯（Up/Down 各一条）；目录对文件在三种策略下
  都仍是冲突；策略名的往返与未知名回落。
- `FolderSyncConfigTests`：`conflicts` 存读往返 + 手改未知值回落；"缺省键回落默认值"里
  补了一条 `conflictPolicy == KeepBoth`。
- 修一个我自己写出来的坑：测试里 `stepFor(planFolderSync(...), rel)` 把指针指进了
  **临时 vector**，语句结束就悬垂，assert 读到的是野值（`CHECK(221 == 4)`）。改成先
  具名保存 `const std::vector<SyncStep> steps = ...` 再取指针。
- 译文：新增 9 条（方向/冲突策略的标签与选项）。

## 2026-11-28（第六轮）· 分栏之间直接搬文件（不过电脑）

CHANGELOG 里那句"往另一栏拖文件目前仍是导出到电脑"是一直挂着的缺口。这一轮补上：两栏是
**同一台手机**，没有理由让文件绕一趟电脑。

### 1. 一个搬运入口，三条路共用

`PhoneFiles::carry(paths, folder, cut, done)` 是唯一实现复制/移动的地方。剪贴板粘贴
（`paste()`）、新加的 `receive()`、以及将来任何"把文件放到某目录"都走它。原来是 `paste()`
自己拼 sources/targets，现在把这段抽出来之后 `paste()` 只剩三件事：检查剪贴板属于这台手机、
设置"移动成功才清空剪贴板"、调 `carry()`。

### 2. 两条拒绝规则是新的

`carry()` 在真正调 adb 之前拦两类请求，两类都属于"宁可什么都不做"：

- **目标就是源所在目录**：`remoteParent(path) == folder`。旧 `paste()` 里已有这条，现在对
  跨栏搬运也成立；两栏指向同一个文件夹时菜单根本不出现，但 API 不能只靠 UI 挡住。
- **把文件夹搬进它自己**：`folder == path || folder.startsWith(path + '/')`。
  `mv /sdcard/a /sdcard/a/b` 在 Linux 上会失败或产生一层套一层的怪目录，而 adb 回来的错误信息
  帮不上任何忙。跨栏拖动最容易撞上这个（左栏停在 `DCIM`、右栏在 `DCIM/holiday`），所以在这里
  就拒掉并说"文件夹不能放进它自己里面"。

### 3. 谁负责刷新

`operated()` 只让**发起操作的那个对象**重新列目录。跨栏搬运时那是目标栏，源栏不会动 ——
复制没问题（源没变），移动就有问题（文件已经走了，列表还显示着）。

`operate()` 因此多了一个 `done(ok)` 回调，`receive()` 有一个带回调的重载（Q_INVOKABLE 那个
仍然只有两个参数，QML 不需要它）。`FilePanes::carryBetween()` 传的 lambda 只在**移动成功**
时刷新源栏：

```cpp
return target->receive(source->selectedPaths(), cut, [source, cut](bool ok) {
    if (ok && cut) {
        source->refresh();
    }
});
```

不刷新源栏等于让人看着一个已经不存在的文件；无条件刷新则会在 adb 还没搬完时读到旧内容，
两种都不如"移动成功才刷新"。这里**没有用定时器**碰运气 —— 项目规则本来也禁止固定延迟同步。

### 4. 为什么不是拖放

试过走 Qt 的 `Drag.Automatic`：现有"拖出到资源管理器"的前提是先把手机文件下载到临时目录
（`prepareDrag()`，还有 200 MB 上限），拖放开始时那个下载**已经发生**。要让内部搬运不下载，
就得把本地临时文件从 mimeData 里拿掉，那会同时废掉拖到资源管理器的能力。两种语义共用一个
Drag 源做不到，所以这一轮先用右键菜单；菜单本来就存在，多两项成本最低。

### 5. `canCarry()` 与菜单的联动

`FilePanes::canCarry(pane)` 判断：分栏开着、两栏都在线、有选中、另一栏目录非空且与本栏不同。
QML 侧**不直接绑这个函数**——`canCarry` 依赖选中数和另一栏目录，`FilePanes` 的 `changed`
不覆盖这两件事。菜单项绑的是页面自己的 `canCarryOver`：

```qml
readonly property bool canCarryOver: FilePanes.split && page.otherFiles !== null
                                     && page.files.selectedCount > 0
                                     && page.otherFiles.folder !== ""
                                     && page.otherFiles.folder !== page.files.folder
```

`selectedCount` 与 `folder` 都是带 NOTIFY 的属性，绑定能够自己更新；`FilePanes.carryBetween()`
被调用时再走一次 `canCarry()`，这才是唯一权威的判断。

### 测试

`PhoneFilesTests` 新增两条用例（都是两个 `PhoneFiles` 对一个 `FakeAdbServer`）：

- **复制**：选中"文件夹 + 文件"各一个 → `selectedPaths()` 是绝对路径且按列表顺序（文件夹在前）
  → `receive(cut=false)` 后目标目录两样都在、源目录两样都在；目标就是源目录时 `receive` 返回
  false 并给 warn；把 `DCIM` 搬进 `DCIM/holiday` 被拒且文件毫发无损；空列表 false。
- **移动 + 回调**：`receive(..., true, done)` 回调里断言 `ok`；目标有文件、源没有。回调是这轮
  唯一新增的异步契约，因此单独用一条用例钉住它。

## 2026-11-29（第七轮）· 拖到另一栏不再绕电脑

第六轮把"两栏互搬"做成了右键菜单，但**拖放**这条路上仍然是个坑：文件页的拖出是
`Drag.Automatic` + `text/uri-list`，mime 里只有 `prepareDrag()` 先下载到
`<data>/files/drag/<n>/` 的**本地副本**。把这份拖到另一栏，落点走的是同一个 `DropArea`，
于是 `upload(drop.urls)` 把本地副本又推回手机——一次几百兆的往返，而且如果落点就是文件原来
所在的文件夹，等于把文件原地重写一遍，mtime 变了，下一轮同步就当成改动传播。

### 1. 拖放的来源状态放在 `FilePanes`，不从 `drag.source` 里读

第一版想的是"`DropArea` 的 `drag.source` 就是那个 chip，直接读 `source.dragPaths`"。两条都不行：

- `DragEvent.source` 的静态类型是 `QObject`，qmllint 报 4 条 `missing-property`（`dragSerial` /
  `dragPaths` / `discardCopies`），而本仓库的门禁要求 `all_qmllint` 零警告；
- 更根本的是**跨实例**：分栏是两个 `FilesPage` 实例，落点那栏的 `dragChip` 是它自己的 chip，
  拿 `===` 比较对象身份永远不等，只能靠 `objectName` 字符串，脆。

改成让**两栏共用的状态层**记住"哪一栏在拖"。`FilePanes` 本来就是单例、两栏共用，正好：

```cpp
Q_INVOKABLE void beginCarry(int pane);        // chip 的 Drag.onActiveChanged 里调
Q_INVOKABLE void endCarry();
Q_INVOKABLE bool canDropCarry(int pane) const; // 落点栏问"这一拖能不能落我这里"
Q_INVOKABLE bool dropCarry(int pane);          // 真落
```

`PhoneFiles::dragPaths`（这轮新增的普通 getter，不是 QML 属性）在 `prepareDrag()` 里按
`remoteChild(m_folder, each.name)` 记下，`resetDrag()` 清掉。它和 `dragUrls` 是**同一次选择的
两种写法**：一个给资源管理器，一个给同窗口落点。

### 2. 落点做什么

`canDropCarry(pane)` 的四条拒绝：拖放来源栏不在（`m_dragPane == -1`）、目标栏不在屏幕上
（pane 1 而分栏关着）、两栏是同一栏、两栏的手机不是同一台（窗口可以中途改指向，跨手机不是
改名而是真搬运，走慢路径）。

`dropCarry(pane)` 则把 `dragPaths()` 读进局部变量（`discardDragCopies()` 会清空它们），丢掉
临时副本，再 `target->receive(paths, false)`——和右键"复制到另一栏"走同一个 `carry()`，
所以"文件夹搬进自己""目标就是源目录"两条拒绝规则自动共用，不用再写一遍。

拖放**只做复制**：Qt Quick 的 `DragEvent` 没有 modifiers，分不出"按了 Shift 想移动"，
与其猜，不如让拖放固定为复制（覆盖层也照实写"Drop to copy it here"），移动留给右键菜单。

### 3. 拖完把临时副本删掉

`PhoneFiles::discardDragCopies()` 会 `remove_all(m_dragFolder)` 再 `resetDrag()`，由
`dropCarry()` 调用。以前这些副本只在下一次 `open()` 时按"超过若干小时"清扫，一次 200 MB 的
拖出能留到重启。

外部分支（拖到资源管理器）不动，`Drag.onDragFinished` 照旧 `finishDrag()`：那一路的目标在
别的进程里，删除时机不好判断，维持原状。

### 测试

`PhoneFilesTests` 新增一条用例（两个 `PhoneFiles` + `FilePanes`，真 `FakeAdbServer`）：

- 还没 `prepareDrag()` 时 `beginCarry(0)` → `canDropCarry(1)` 为假、`dropCarry(1)` 为假；
- `prepareDrag()` 之后 `dragPaths()` 是一条绝对路径、`dragUrls()` 是一条本地副本且文件真的在；
- `beginCarry(0)` → `canDropCarry(1)` 为真，`canDropCarry(0)` / `canDropCarry(2)` 为假；
- `dropCarry(1)` 为真，目标目录出现该文件，源目录**还在**（复制），`notices` 最后一条是 ok；
- 本地副本被删、`dragPhase()==0`、`dragUrls()` 为空、`canDropCarry(1)` 又变假；
- 分栏关掉后 `canDropCarry(1)` 为假。

## 2026-11-29（第八轮）· 命令面板补上同步页与分栏

导航里有六项，命令面板里只有五项——**同步页从上线起就没有命令**。分栏也一样：`FilesPage` 的
"更多"菜单里有那一项，`Ctrl+K` 里搜不到。这轮把三条接上：`hub.sync`、`files.splitToggle`、
`files.splitSide`。

### 1. 为什么分栏命令不挂在某台手机上

`CommandTarget::Device` 的命令要一台手机作目标，`files.splitToggle` 不要：分栏是**文件页**的状态，
存在 `FilePanes` 单例里，跟当前这台手机走，但命令本身不针对某台设备。所以两条分栏命令是
`CommandScope::Global` + `CommandTarget::None`，和设备无关。

页面关着时切换也不是假动作：`FilePanes` 活得比页面久，`setSplit()` 会照常写 `files.json`，
下次进文件页就是两栏。这也是为什么不把命令做成 `request(...)` 丢回 QML 再转发——QML 那边得先
知道文件页在不在前台、当前是哪台手机，绕一圈换不来任何东西。

### 2. `enabled` 判空，`checked` 读实时状态

`FilePanes::instance()` 在 `DeviceManager` 构造时才有。命令表建得早，所以：

```cpp
split.enabled = [](const QString&) { return FilePanes::instance() != nullptr; };
split.checked = [](const QString&) {
    const FilePanes* panes = FilePanes::instance();
    return panes != nullptr && panes->split();
};
```

`files.splitSide` 的 `enabled` 多一条 `panes->split()`：只有一栏时"叠放/并排"没有意义，列出来点不动
比列出来能点更诚实。它的 `checked` 是 `orientation() == "horizontal"`，标题在
`Stack the panes` / `Put the panes side by side` 之间按状态换——用的是既有的 `checkedTitle` 机制，
和 `device.screenOff` 一样。

### 3. 勾选状态会跟菜单不同步，得接一根线

`Commands` 只在 `DeviceManager` 的模型信号、`AppSettings` 变化时 `scheduleRefresh()`。分栏状态走的是
`FilePanes::changed`，不在那组信号里——在文件页菜单里开关分栏，命令面板的勾还停在旧值（反过来
也一样）。`Main.qml` 里补一根线：

```qml
Connections {
    target: FilePanes
    function onChanged() { Commands.scheduleRefresh() }
}
```

没有把这根线放进 C++：`FilePanes` 不应该认识 `Commands`，而 `Main.qml` 两样都有。

### 4. `hub.sync` 只是补索引

`Main.qml` 的 `onUiRequested` 按 `rail.currentIndex` 切页，左侧导航的顺序是
`devices / profiles / tasks / sync / extensions / settings`，同步是 3。补一条 `case "hub.sync":
rail.currentIndex = 3`，没有别的逻辑。

### 测试

`CommandTests` 新增一条用例（`FileBookmarks` + `FilePanes` + `FakeHost`）：

- 先建 `Commands`、后建 `FilePanes`，此时 `files.splitToggle` 已注册但 `isEnabled` 为假、
  `trigger` 返回 false（命令可被搜到，但不假装切了什么）；
- `FilePanes` 建好后变可用；`isChecked` 为假，标题是 `Show two folders side by side`；
- `files.splitSide` 在只有一栏时不可用、`trigger` 为假；
- `trigger("files.splitToggle")` → `panes.split()` 为真、`isChecked` 为真、标题变 `Show one folder`、
  `files.splitSide` 变可用；
- `trigger("files.splitSide")` 两次：方向在 `horizontal` / `vertical` 之间换，`checked` 跟着换，
  标题在两句之间换；
- 再切回一栏：`split` 为假、`files.splitSide` 又不可用。

`command-ids.txt` 同步登记三条新 id（这条用例同时守住"注册了但没登记"和"登记了但没注册"两种漂移）。

### 门禁

translations 0 missing、source rules 0、QML AOT 0 lookup、`all_qmllint` 0 警告；`gs_app_tests`
1315 用例全绿。

### 5. 顺带：一次被拒的写，也算这个文件夹被拒

8.2.1 留了一句"写单个文件被拒仍只有 toast"。现在补上，判据抽成纯函数：

```cpp
// PhoneFileBackend
[[nodiscard]] bool closedAfterWrite(const QString& folder, const QString& message)
{
    return isProtectedFolder(folder) && classifyListing(folder, false, message) == FolderAccess::Blocked;
}
```

三条边界：

- **只认保护目录**。`/sdcard/DCIM` 下的 `Permission denied` 是那个目录自己的问题，套上"部分系统限制
  Android/data"的说法是错的，还会把 `FileAccessMemo` 弄脏（那个 memo 只记保护目录，但提示文案会错）。
- **只认权限字样**。`No space left on device` 不是被拒，照旧报原始错误；空消息同理。
- **记下来的地方要和列目录一致**。`rememberAccess()` 记的是**当前**目录，而上传的目标可能是它的子目录，
  所以目标等于当前目录时走 `rememberAccess(Blocked)`（顺带把 `m_alert` 挂上），否则只写 `FileAccessMemo`，
  不拿别的目录的结论去盖当前页的横幅。

提示换成一句能行动的：`This phone does not let adb write %1. Some ROMs restrict Android/data and
Android/obb; the phone's own file manager can still open it.`（`%1` 是文件名）

测试：`PhoneFileBackendTests` 加一条，覆盖保护/非保护、权限/满盘/空消息六种组合。`PhoneFiles` 里那段
分支本身依赖真 adb 的失败回包，交给真机验收（拖入或上传到 `Android/data` 会被拒的那种机型）。

## 2026-11-29（第九轮）· 命令面板能直接让一台手机开始同步

同步有两种入口：同步页上按"Sync selected"，或者投屏窗口右下角那个胶囊按钮（对这台的**全部**
已启用配对跑一遍）。第二种入口是最省事的，但它只挂在投屏窗口里——手机在前台跑着、人却在主窗口
里，就没有第三条路。这轮补一条命令 `device.syncNow`。

### 1. 为什么这条命令不走 `UiRequest`

`device.apps`、`device.files` 这些命令都是"切到某个页面"，所以 `run()` 里调 `request(id, serial)`
让 QML 去切。`device.syncNow` 不是：它不切页，动作全在 `FolderSyncService` 里（排队、找 adb、
跑执行器）。绕一圈让 QML 再转回来只会多一次跨语言调用，还得让 QML 重新判断能不能跑。

所以 `DeviceCommandHost` 多一个方法，不是多一条请求：

```cpp
// Runs every enabled folder pair of this phone, the same as the capsule button does.
virtual void syncFolders(const QString&) {}
```

默认空实现（测试里的其他假宿主不必关心它），`AppCommandHost` 覆写成
`FolderSyncService::instance()->syncDevice(serial)`——和胶囊按钮**同一个函数**，不是另写一份
"批量同步"。两条入口行为一致这件事，靠的是共用实现，而不是靠两处代码写得像。

### 2. "有没有东西可同步"这个计数放在哪

`enabled` 要判"这台手机至少有一组配对开着"，而配对住在 `FolderSyncService` 里。`DeviceFacts`
是命令层唯一看得到的东西，于是加一个字段：

```cpp
// Zero keeps "Sync now" out of the list rather than offering a command that would report
// "nothing to do".
int syncPairs = 0;
```

填它的地方**不是** `DeviceManager::factsOf()`。`DeviceManager` 到现在完全不认识同步服务，
为了一个计数把两边绑起来不值得；把它填在 `AppCommandHost::devices()/device()` 里更合适——
`AppCommandHost` 本来就是"命令层看到的世界"，它同时认识两边。

计数用 `FolderSyncService::enabledPairCount(serial)`，不是 `pairs()`：命令表每次刷新都会问一遍
`device(serial)`，而 `pairs()` 要在锁里建一整份 `QVariantList`（每对十一条字段），只为数个数太贵。

`enabled` 是 `connected && syncPairs > 0`。`connected` 不能省：同步要占这台的 adb 通道，手机没在
投屏时这条通道根本不存在（同步页自己也会排队等）。**宁可不列，也不列一条点了没反应的。**

### 3. 异步动作的答案得有出口

`Command::run` 返回 `void`。命令跑起来之后，"队列排上了"或者"这台手机没有开着的配对"这句话
没地方说——而"点了同步什么也没发生"是最糟的回答。

所以 `DeviceManager` 长了一条通用的小通道：

```cpp
void notifyUser(const QString& text, const QString& tone);   // 空文本直接不发
signals:
    void userNotice(const QString& text, const QString& tone);
```

`Main.qml` 里把它接到主窗口的 toast 上（和 `recordingNotice` 一样一行）。放在 `DeviceManager`
而不是新起一个通知单例：它已经是主窗口大部分 toast 的来源，而 `AppCommandHost` 手里正好有它。

### 4. 又一条刷新线

和上一轮分栏那条一模一样的坑：`Commands::scheduleRefresh()` 只挂在 `DeviceManager` 的模型信号和
`AppSettings` 上，`FolderSync::pairsChanged` 不在里面。后果是——在同步页新加一组配对、或者把一组
开关打开，回到命令面板那条命令还是灰的，直到别的事情碰巧触发一次刷新。

```qml
Connections {
    target: FolderSync
    function onPairsChanged() { Commands.scheduleRefresh() }
}
```

同样接在 `Main.qml`：`FolderSync` 不该认识 `Commands`。

### 测试

`CommandTests` 新增一条：三台手机——A 在投屏且有两组配对（可用）、B 在投屏但配对全关（不可用）、
C 有配对但没在投屏（不可用），外加一个不存在的序列号（不可用）。断言命令的 `target` 是
`Device`、`scope` 是 `Global`；对 B 和 C `trigger` 返回假且宿主一次都没被调用；对 A `trigger`
返回真，宿主收到的是 `sync A`。`command-ids.txt` 登记 `device.syncNow`。

### 门禁

translations 0 missing、source rules 0、QML AOT 0 lookup、`all_qmllint` 0 警告；`gs_app_tests`
1317 用例全绿。

## 2026-11-29（第十轮）· 同步的排除规则终于能在界面上填

`SyncPair` 从同步引擎第一天起就有 `include` / `exclude`，`syncPathWanted()` 也一直被 `FolderSyncScan`
和 `FolderSyncPlan` 认真调用，配置文件里连 `"filters": { "include": [...], "exclude": [...] }` 都读写
得好好的——**唯独没有任何地方能让用户改它**。想排除 `*.tmp` 只能手改 `folder-sync.json`。这轮把入口
补上，没有新增过滤能力，只是把已有的接到界面上。

### 1. 输入是"人写的一行"，存储是"程序用的列表"

两者之间需要一层规整，抽成纯函数：

```cpp
// FolderSync.h
[[nodiscard]] QStringList parseSyncFilterList(const QString& text);  // 逗号/分号/换行分隔
[[nodiscard]] QString syncFilterListText(const QStringList& patterns); // 回到字段时一行一个
```

三条边界：

- **空格不是分隔符**。`My Folder/**` 是合法的一条规则，按空格切会把文件夹名切成两半。
- **不拒绝，只丢弃**。空的、重复的、比 `kMostSyncPattern`（260）还长的、超过 `kMostSyncFilters`
  （40）条之后的，全部丢掉——但**字段紧接着按存下来的内容重画**。丢掉的东西不会还留在输入框里
  假装生效，这是这一轮的整个要点。
- **配置文件走同一把尺子**。`cleanSyncPatterns()` 在匿名命名空间里，手改的 JSON 也过一遍：
  以前只 `trimmed()` 就去重缺失，现在 cap、去重、去空都对。手写文件里重复十遍 `*.tmp` 不会变成
  十遍匹配。

### 2. 服务层是 `QString`，不是 `void`

```cpp
Q_INVOKABLE QString setPairExclude(const QString& id, const QString& text);
```

返回空串表示存下了，否则是给用户看的原因（配对已经不在了）。和 `setTuning()` 一个形状：
QML 拿到非空就弹 toast。`pairs()` 里多一个 `"exclude"` 字段（`syncFilterListText()` 的形式），
字段的显示值从这里来，所以"存了什么"只有一个来源。

改完规则会**让开着的预演失效并重新算**——预演列的就是过滤后剩下的行，规则一变它就描述了一轮不会
发生的运行。这一点和 `setPairConflictPolicy()` 一样，直接复用那段判断。

### 3. 输入框的绑定怎么回来

`TextField.text` 一被键盘改写，绑定就断了。所以 `onEditingFinished` 里提交、弹提示，然后

```qml
excludeField.text = Qt.binding(() => page.pairField(page.detailId, "exclude", ""))
```

把绑定接回去。这是在 `Select` 里已经用过的老办法（`directionSelect` / `conflictSelect`），
不用另发明。

### 测试

`FolderSyncConfigTests` 新增两条：

- **输入规整**：逗号/分号/换行都算分隔；带空格的文件夹名不被切开；空字段与全是分隔符的字段都是
  空列表；重复的只留一个；超长的一条被丢；45 条只留前 40 条；`syncFilterListText()` 一行一个、
  空列表给空串。
- **存进去再读出来**：`samplePair()` 自带的 `exclude` 经过 `writeFolderSyncConfig()` →
  `parseFolderSyncConfig()` 原样回来（整条 `SyncPair` 相等）；把写出的 JSON 手工改成"带前后空格 +
  重复 + 超长 + 空串"，读回来仍是两条干净规则。

### 门禁

translations 0 missing、source rules 0、QML AOT 0 lookup、`all_qmllint` 0 警告；`gs_app_tests`
1319 用例全绿。

## 2026-11-29（第十一轮）· 同步"对面删了怎么办"上界面

上一轮补的是 `include` / `exclude`，收尾时顺手把 `SyncPair` 剩下的两个字段也查了一遍，结果同样是
"引擎在用、配置在读写在写、界面上没有入口"：

| 字段 | 谁在用 | 界面上原来 |
|---|---|---|
| `deletePolicy` | `FolderSyncPlan.cpp` 决定删除行去哪（309、346、352） | 无 |
| `preserveAttributes` | `FolderSyncRun.cpp` 六处决定副本怎么写（405…505） | 无 |

`deletePolicy` 的默认值 `quarantine` 是三者里最安全的一个，所以放着不管也不会丢文件；但"想让删除直接
同步过去"或者"只想看报告不动文件"这两种正当需求，只能靠手改 `folder-sync.json`。

### 1. 两个开关对预演的影响不一样，别一起处理

`deletePolicy` 改的是**计划里的行**：`Quarantine` 产出「把对面那份移进回收区」，`Keep` 干脆不产出删除行。
所以改完必须让开着的预演重算，否则列表列的是这个配对不会再做的动作。

`preserveAttributes` 改的是**行执行时怎么写**（要不要 `touch -t` / `chmod`），计划里一行都不会变。
这时重扫本地和手机是纯浪费——两个文件夹都得再列一遍。

差别写进代码就是一个 `rebuildPreviewIfOpen()` 用与不用：

```cpp
void FolderSyncService::setPairDeletePolicy(const QString& id, const QString& policy)
{
    ...
    storeConfig();
    emit pairsChanged();
    rebuildPreviewIfOpen(id);   // 删除行变了
}

void FolderSyncService::setPairPreserveAttributes(const QString& id, bool on)
{
    ...
    storeConfig();
    emit pairsChanged();
    // 不用重建：它决定副本怎么写，不决定计划有哪些行。
}
```

### 2. 顺手把重复了三遍的"预演作废"收成一处

`setPairConflictPolicy`、`setPairExclude` 里各抄了一份

```cpp
bool stale = false;
{ std::lock_guard lock(m_mutex); stale = m_preview.value(...).toString() == id; }
if (stale) { (void)previewPair(id); }
```

第三遍要再抄的时候，就该抽出来：`rebuildPreviewIfOpen(pairId)`（私有）。它只做一件事——开着的预演
属于这个配对就重算，属于别的配对就什么都不做。判据只有一份，将来再加一个"影响计划"的字段时，
调用点只有一行。

### 3. 勾选框用 `toggled`，不用 `clicked`

`Checkbox` 是 `T.CheckBox`，它的 `toggled` 也会被键盘空格和 `Accessible.onToggleAction` 触发，
`clicked` 不会。写 `onClicked` 的后果是鼠标能用、键盘和读屏不能用——这类 bug 自己测不出来。

存完同样要把绑定接回去（和上一轮 `TextField` 一样的坑）：

```qml
checked: page.pairField(page.detailId, "preserveAttributes", true)
onToggled: {
    FolderSync.setPairPreserveAttributes(page.detailId, attributesCheck.checked)
    attributesCheck.checked = Qt.binding(() => page.pairField(
        page.detailId, "preserveAttributes", true))
}
```

不改 `checked` 的绑定的后果更隐蔽：勾一下，存进去了，但再点另一次点击时 `checked` 已经是"被键盘改过
的死值"，界面与配置从这一刻起各说各话。

### 4. 又一次被 `qmllint` 抓住

第一版把 `deleteNames` 的声明写漏了（只加了 `deleteLabel()` 函数），C++ 编得过、AOT 也过，只有
`all_qmllint` 报四条 `Member "deleteNames" not found on type "Item"`。这就是为什么改 QML 后必须跑
`--target all_qmllint`：`var` 属性缺失在 AOT 里是运行时 lookup，在 lint 里才是编译期错误。

### 测试

`FolderSyncConfigTests` 新增一条，16 个断言：

- 三种 `deletePolicy` × `preserveAttributes = false` 各走一遍 `writeFolderSyncConfig()` →
  `parseFolderSyncConfig()`，整条 `SyncPair` 相等（不是只比这两个字段）——这样将来加字段忘了序列化，
  这条也会红；
- 旧文件（`preserveAttributes` 还没有的年代）读回来是 `true`，即"保持原来的行为"；
- 手改成 `"deletePolicy": "remove"` 这种没人认识的拼写，读回来是 `quarantine`，不会被当成
  "propagate" 而把对面删掉。

### 门禁

translations 0 missing、source rules 0、QML AOT 0 lookup、`all_qmllint` 0 警告；`gs_app_tests`
1320 用例全绿。

## 2026-11-29（第十二轮）· "只同步"这一栏，以及命令层不该自己去摸单例
- 改了什么：
  - `src/app/FolderSync.h`：新增 `kEverythingPattern`（`"**"`）与 `parseSyncIncludeList(text)`。
    后者是前者的唯一读法：空输入 / 全空白 / 全分隔符 → `{"**"}`，其余按 `parseSyncFilterList`
    的同一把尺子（trim、去空、去重、260 字符上限、最多 40 条）。`SyncPair::include` 的默认值改成
    引用这个常量，`parseFolderSyncConfig` 里"空列表 → `**`"的那句也走同一条路，四处字符串只剩一处。
  - `FolderSyncService`：新增 `setPairInclude(id, text)`；把 `setPairExclude` 与它共用的骨架抽成私有
    `applyFilters(id, optional<QStringList> include, optional<QStringList> exclude)` —— 写盘、
    `pairsChanged`、重建开着的预演三件事只写一遍。
  - `pairs()` 的 `"include"` 字段：存的是 `{"**"}` 时输出空字符串。理由见下。
  - `FolderSyncPage.qml`："从不同步"上面加"只同步"一栏，占位符 `Everything`，提交后
    `Qt.binding` 接回绑定（`TextField.text` 被键盘改写会断绑定的老坑）。
  - 顺手修：`DeviceCommands.cpp` 里两条分栏命令原本直接调 `FilePanes::instance()`，命令层
    自己去摸单例。改成 `DeviceCommandHost` 上的五个方法（`filePanesReady/Split/Orientation`、
    `toggleFilePanesSplit/Orientation`，带默认空实现），由 `AppCommandHost` 转发。
- 为什么：
  1. 这是"能力齐全、入口为零"的第三例。`SyncPair::include` 从有这个功能起就存在，`syncPathWanted`
     在扫描和计划两层都读了它，但**没有 setter、界面上没有任何地方能填**——一组配对只能全同步。
     `exclude` 上一轮补了入口，`include` 漏了，因为排查时只看了"界面上已有输入框"的那一侧。
  2. 空字段必须归一化成 `**`。`syncPathWanted` 里空 include 等于"全部"，但存下来的空列表和
     `{"**"}` 是同一个意思的两种写法；如果原样存空列表，文件被手改成 `"include": []` 之后
     谁也说不清是"没设"还是"设空了"。统一成 `**` 之后，存储里永远有一条能读的规则，
     而界面上把 `{"**"}` 显示成空行——用户看到的"没填"和文件里的 `**` 是同一件事。
  3. 抽 `applyFilters` 的时机：`setPairExclude` 是第一遍，`setPairInclude` 是第二遍且结构完全一样
     （查 id、比较、落盘、通知、重算）。三件事里漏一件的症状都是"界面说改了、下一轮用的是旧的"，
     比多写八行更贵。
  4. 分栏命令那条修的是**链接缺口**：`gs_shortcut_tests` 只编 `DeviceCommands.cpp`，而它 include
     `FilePanes.h` 之后又需要 `FilePanes.cpp`、`PhoneFiles.cpp`、adb 一整串符号。把"有没有分栏、
     分栏开着没、朝哪边"提到 host 上之后，命令表回到只依赖 `CommandTable.h`，测试目标不再被
     文件页的整棵依赖树拖着走。这也是为什么它藏到现在：`gs_shortcut_tests` 的源不常变，
     增量构建从来不会重编 `DeviceCommands.cpp`，一编就露。
- 测试：
  - `FolderSyncConfigTests` +2 条（20 断言）：
    ① 空字段 / 只有分隔符 → `**`；`DCIM/**, *.jpg` 正常拆；重复项去掉；
       `syncPathWanted` 用 `{"**"}` 与 `{}` 对三个路径结果一致（"全部"不能取决于存了哪种写法）；
       具体规则照样能拦住 `Music/a.flac`。
    ② `{"**"}` 与 `{"DCIM/**","*.jpg"}` 两种 include 整条 `SyncPair` 往返相等（将来加字段忘了
       序列化这条会红）；手写成 `"include": []` 的文件读回 `{"**"}`，并用 `QJsonDocument` 确认
       写出来确实是空数组（不是靠字符串匹配 `:[ ]` 的排版）。
  - 咬合验证：把 `parseSyncIncludeList` 的空退化临时去掉，上面两条立刻红（2 个断言失败），还原后绿。
  - `CommandTests` 的 `FakeHost` 补 5 个 override 与一个 `FilePanes* panes` 成员：
    "命令面板能把分栏翻过来"这条改走 host 之后仍然能拿到真实 `FilePanes`（31 断言）。
  - 全量：`gs_app_tests` 1322 用例 / 49290 断言全绿（204 s）；`gs_shortcut_tests` 25 用例 / 291 断言、
    `gs_screen_tests` 6 / 44、`gs_protocol_tests` 全绿。
- 门禁：`check_source_rules` 0 违规、`check_translations` 0 缺失、`check_qml_aot` 226 个 QML 文件
  0 次越界取属性、`all_qmllint` 0 警告。
- 未做：真机验收；Android 端本轮零改动（只出 Windows 的话不需要 `BYA`）。

## 2026-11-29（第十三轮）· "移到另一栏"的判据只留一处，点不动的时候说清为什么
- 改了什么：
  - `src/app/FilePanes.h/.cpp`：把 `canCarry()` 拆成 `carryProblem(fromPane) -> QString`，
    `canCarry()` 退化成 `carryProblem(...).isEmpty()`。理由是翻译后的英文短句，按顺序查：
    没有分栏 / 窗格号不在屏幕上 / 对面还没打开 / 本栏没连上 / 对面没连上 / 这里没选中东西 /
    两栏同一个文件夹 / 两栏不是同一台手机。`carryBetween()` 的注释改成"当 carryProblem 说了不行时才为假"。
  - `src/app/qml/FilesPage.qml`：删掉 `canCarryOver`（它在 QML 里另抄了一份判据，还比模型少两条：
    两栏是否都连上、是不是同一台手机），换成 `carryProblem` 属性；两项菜单从
    `visible: canCarryOver` 改成 `visible: FilePanes.split` + `enabled: carryProblem === ""`，
    不能点时 `description` 直接显示那句理由。
  - 译文：新增 `FilePanes` 上下文 8 条（"两个窗格显示的是同一个文件夹"等）。
- 为什么：
  1. `canCarry()` 的注释本来就写着"界面在给出这两项之前会问它"，但 QML 从来没问过——第三例
     "能力齐全、入口为零"，只是这次零的是**判据的消费方**而不是功能本身。结果是：另一栏断线、
     或两栏是不同的两台手机时，菜单项照样在，点下去 `carryBetween()` 默默返回 false，一个字都不说。
  2. **跨两台手机不只是没反应，是会搬错文件**。`carryBetween()` 走的是对面那台的 `cp`/`mv`，
     给的却是这一台的绝对路径；对面没有那些路径时是一次难看的 adb 报错，而对面**恰好有同名文件**
     时，`mv` 会把它搬走——用户以为自己搬的是 A 机的文件。所以这条必须是硬拒绝，不能靠 adb 报错兜。
  3. 菜单项改成"常在、不能点时说理由"，而不是"不能点就消失"：这两项是分栏唯一的显式用途，
     消失会让人以为第二栏只是个摆设。
- 一个顺带清掉的死字符串：`carryProblem` 里原本还有一条"the other pane is not showing a folder"，
  写完测试才发现**永远不会出现**——`PhoneFiles::open()` 立刻把 `m_folder` 设成
  `filesRoot()`，没连上时更早就被"没连上"拦下了。删掉，连同它那条译文。
- 测试：
  - `PhoneFilesTests` +2 条（64 断言）：
    ① 正路：另一栏停在手机根目录时判据为空 → 选中后判据为空 → 两栏同一个文件夹 → 换另一台手机 →
       回到同一台，`carryBetween` 真的把文件复制过去且源还在；
    ② 反向：关闭分栏 / 窗格号 2 与 -1 / 对面没连上 / 本栏没连上 / 对面根本没打开，五种情况各拿到
       对应的那句，并且 `carryBetween` 都是 false。
  - 咬合验证：临时删掉跨机那条判断（`target->serial() != source->serial()`），上面两条断言立刻红
    （"another phone" 的判据与 `CHECK_FALSE(carryBetween)`），逐字还原后绿。
  - 全量：`gs_app_tests` 1324 用例 / 49320 断言全绿；门禁四条全绿、`all_qmllint` 0 警告（226 QML）。
- 未做：真机验收；Android 端零改动（只出 Windows 的话不需要 `BYA`）。

## 2026-11-29（第十四轮）· 目录里能筛了，而且"看得见的才动得到"
- 改了什么：
  - `PhoneFileModel`（`PhoneFiles.h/.cpp`）从"一个 vector 既是数据又是行"拆成三层：`m_entries`
    是文件夹里的全部，`m_shown` 是这一屏显示的位置，`m_rowOf` 是反向表（`dataChanged` 要用）。
    抄的是仓里已有的 `AppListModel`（`m_apps` / `m_shown`）那套，不是新发明。
  - 新增 `setFilter(text)` / `filter()` / `totalCount()`：名字子串、不分大小写，空串恢复全部。
    `reset()` 里**同一目录保留筛词、换目录丢掉**；`select` / `selectAll` / `selectNames` 全部按
    "屏幕上的行"算，锚点 `m_anchor` 也改成屏幕行号。
  - `PhoneFiles`：`filter`（READ/WRITE/NOTIFY）+ `totalCount`，`setFilter` 只做转发；把模型的
    `filterChanged` 接到属性上，于是**换目录时是模型自己清筛词、属性跟着通知、输入框跟着清空**，
    QML 不用反向对账。`itemCount` 的语义变成"这一屏有几行"，`totalCount` 是"文件夹里有多少"。
  - `FilesPage.qml`：路径栏右侧加 `SearchField`（没在用且没有筛词时隐藏，`Esc` 先清词再清选中），
    计数行在筛选中显示 `3 / 9`，空列表文案区分"文件夹是空的"与"没有匹配的"。
- 为什么 1（真正的坑是行号）：选中、`selected()`、`selectedPaths()` 全是**按下标**存的。中间插进一层
  "显示行号"以后，凡是把显示行当数据下标用的地方都会**静默指错行**——列表上看着 3 行，删掉的是另外
  3 个。所以"行号 → 数据位置"收成 `positionOf()` 一处，`data()` 与 `entry()` 都走它；`changeSelection()`
  用 `m_rowOf` 反查，只对**看得见的行**发 `dataChanged`（发一个隐藏行的 index 是发给不存在的行）。
- 为什么 2（安全规则）：筛掉的行不许留在选中里。"3 行里删 1 行"和"9 行里删 3 行"是两个完全不同的
  动作，而用户只看得见前者。所以改筛词就清选中；`selectNames()`（重命名/操作后恢复选中用）也只认
  屏幕上的行，免得顺手选中一个被藏起来的同名文件。
- 为什么 3（换目录清筛词）：不清的话，进新文件夹看到"没有匹配的"，而原因在另一个文件夹里打的字，
  页面上没有任何线索。刷新同一个目录则保留——刷新不该偷偷把列表放宽。
- 顺手还的文档欠账：中英两篇帮助 `files.md` 的 TIP 还写着"从一栏拖到另一栏是导出到电脑"，
  第七轮就改成手机内部复制了。按现在的行为重写，并补上"拖到窗口外才是下载""两栏不是同一台手机
  时不允许拖"。
- 一个翻译上的小合并：`%1 of %2` 在 `FilesPage` 上下文里本来就有（传输面板的量），新计数直接复用
  那条 `%1 / %2`，没有再造一条重复条目——`lrelease` 会为重复条目报 `dropping duplicate messages`。
- 测试：`PhoneFilesTests` +1 条（29 断言）：大小写、`totalCount` 不变、`filterChanged` 只在真变时发、
  `data(index(0), PathRole)` 跟着筛后的第一行（专咬行号映射）、筛选中 `selectAll` 只选 3 行、改筛词
  清选中、`selectNames` 选不中被藏起来的名字、同一目录刷新保留筛词、换目录清空。
- 咬合验证两处：① 去掉 `setFilter` 里的清选中 → `selected().empty()` 红；② 把 `positionOf()` 改成
  直接返回行号 → 4 条断言红；逐字还原后全绿。
- 门禁：translations 0 missing、source rules 0、`all_qmllint` 0 警告（227 QML）。
- 未做：真机验收；Android 零改动（本轮按 KFCSTX 不出包）。

## 2026-11-29（第十五轮）· 表头能点了，排序和筛选叠在同一层上
- 改了什么：
  - `PhoneFiles.h/.cpp`：新增 `FileSortKey{Name, Modified, Size}` 与 `FileSort{key, descending}`，
    配 `fileSortKey(int)`（QML 传列号）、`parseFileSortKey/fileSortKeyName`（落盘用）、
    `fileSortStartsDescending()`（一列第一次点下去的方向）。模型新增 `setSort(key, descending)`；
    上一轮的 `refilter()` 改名 `rebuildRows()`，现在**同时**做筛选和排序。
  - 排序只重排 `m_shown`，**不动 `m_entries`**：`m_entries` 永远是"名字序、文件夹在前"，
    于是① 同大小的文件、同一秒保存的文件按名字排（`stable_sort` 天然就是），
    ② 从"大小"切回"名称"不需要重新读目录，③ 上一轮那套"行号→数据位置"（`positionOf`）
    一行都不用改，排序直接挂在它上面。
  - `FilePanesState` 加 `FileSort sort`，`parseFilePanes/writeFilePanes` 读写 `sort` +
    `sortDescending`；`FilePanes` 加 `sortKey`/`sortDescending` 属性与 `Q_INVOKABLE sortBy(int)`，
    私有 `applySort()` 在 `setPanes()`、`openDevice()`、`sortBy()` 三处把顺序推给两个窗格。
  - `FilesPage.qml`：表头三个 `Text` 换成内联组件 `SortColumn`（可点、hover 变色、当前列显示箭头，
    箭头用 `chevron-down` 转 180° 表示升序，不新增图标）。
- 为什么 1（谁该记住排序）：排序不是目录的属性，是**读的人的习惯**，所以按手机记、两个窗格共用一份。
  按窗格记会让"我明明按时间排过"在另一栏不成立，而两栏摆在一起本来就是为了互相对照。
- 为什么 2（文件夹永远在前）：文件夹的 `size` 是 0、`modified` 是里面最后一件东西的时间，
  拿它们参与比较只会把文件夹塞到列表中间或末尾，而人找文件夹是直接往上看。名字反序时文件夹
  也跟着反（和资源管理器一致），但仍然全在文件上面。
- 为什么 3（选中不丢、锚点要丢）：选中是按**数据位置**存的（`m_selected` 与 `m_entries` 平行），
  所以重排后仍是同一批文件被选中——这正是"排一下再删"的用法，不能清。但 `m_anchor` 是**行号**，
  重排后那一行已经是别的文件，不清的话下一次 Shift 点击会选出一段没人点过的范围。
- 一个真实的落盘坑（测试逼出来的）：`sortDescending` 最初只在 `true` 时写。读的时候"有列名没方向"
  会回落到那一列的默认方向（大小=大在前），于是"大小、小在前"存进去再读出来变成了"大在前"。
  两条都写、并且注释说明为什么 false 也要写。
- 测试：
  - `PhoneFilesTests` +3 条（37 断言）：三列 × 两个方向的全序、文件夹置顶（含名字反序）、
    同大小/同一秒按名字、筛选与排序叠加后 `totalCount` 仍按整目录算、`PathRole` 跟着新行号、
    重排后选中不变、重排后 Shift 单击只选一行。
  - `FilePanesTests` +3 条（28 断言）：列号与名字的双向映射（含越界/大小写/空串）、
    写入-读出往返、缺方向时回落、`sortBy` 的同列翻转与换列默认方向、按手机各记各的、重开进程仍在。
  - 咬合验证两处：① 去掉 `setSort` 里的 `m_anchor = -1` → `selectedNames() == {b.jpg}` 红；
    ② 去掉比较器里的"文件夹在前" → 3 条顺序断言红；逐字还原后全绿。
  - 全量：`gs_app_tests` **1331 用例 / 49413 断言**全绿（干净 `build/atest-tmp`、前台沙箱外）。
  - 门禁：translations 0 missing、source rules 0、`all_qmllint` 0 警告；`GameScrcpy` 目标编译通过。
- 顺手记的：中文/英文帮助 `files.md` 都补了"排列顺序"一节；本轮没有新增任何 `qsTr` 串
  （表头三个词、以及 `FilePanes` 的排序都是复用已有的），所以 `.ts` 不用动。
- 未做：真机验收（排序+筛选叠加、两窗格同一顺序）；Android 端零改动。

## 2026-11-29（第十六轮）· 熄屏不再吃掉第一下输入，同步先看计划
### 一、投屏：熄屏后 Home／最近任务／第一次滑动失灵
- 报的现象（一加 15 / ColorOS 17）：熄屏后左右滑动有时没反应；有时右滑弹出负一屏（即使不在第一屏）；
  Home 键原来能回第一屏，现在没反应；最近任务第一次按没反应、第二次直接打开最近的 app；点亮屏幕后全部正常。
- 根因不在注入路径，在**熄屏方式**。`setDisplayPowerMode(token, POWER_MODE_OFF)` 不只是关背光，
  它是告诉 Android“这块屏幕关了”。输入策略随后会把熄屏后的**第一个**触摸或按键当作“唤醒屏的那一下”
  消费掉：`ACTION_DOWN` 被吞，后面的 move 落点变成手势起点（于是右滑被当成首页手势、滑出负一屏）；
  Home／Recents 属于唤醒键，第一次按只用来点亮。第二次之所以生效，是因为第一次已经把系统唤醒。
  这解释了全部四条症状，也解释了“点亮屏幕后正常”。
- 改法：**保持 display 为 NORMAL，把背光归零**（`SurfaceControl.setDisplayBrightness(token, 0f)`，
  Android 12+ 反射调用）。系统认为屏幕是亮的，输入走的就是亮屏那条路；面板是黑的，因为背后没点亮。
  点亮时用 `-1f` 把背光交回系统策略；若期间用户按了电源键把显示关了，再补一次 power normal。
- 回落：拿不到亮度接口（老系统、ROM 砍了）就还是 `POWER_MODE_OFF`，行为与之前一致——宁可丢第一下，
  也不能不熄屏。
- 代码：新增 `wrappers/DisplayBrightness.java`、`wrappers/DisplayTokens.java`（把 `DisplayPower` 里
  那套 display token 取法抽出来，两处共用）；`ScreenPower` 改成三态 `None/Dimmed/PoweredOff`，
  熄屏先保证 display 通电再压背光，失败回落 power off；`restore()` 两条路都能还原。
- 测试：`ScreenPowerTest` 10 条——熄屏只有 `brightness:0.0`（**没有** `power:off`，这是本轮的核心断言）、
  睡着时先 `power:on` 再压背光、无亮度接口回落、亮度被拒不炸并回落、点亮交回 `-1.0`、
  期间睡着要补 power on、restore 只还原做过的事、还原失败不抛、power off 失败要报。
- 未做：真机验收（需要重编 Android server，本轮出包后装上再试）。
- **追记（第十七轮）**：上面那句“把背光归零”是错的——`0f` 在 ColorOS 上等于“零亮度／关屏”，
  合成器停止出帧，投屏画面冻结。背光必须有下限，见第十七轮第一节。

### 二、文件同步：预览就是列表，计数就是筛选
- 需求原话四条：同步后直接出现预览界面、以它代替原来的界面；点“复制”等标签筛选列表；
  Ctrl/Shift 多选批量改动作；列表加滚动条。
- `FolderSyncPreview.qml` 从 `Dialog` 改成页面级 `Item`（计划板）。`FolderSyncPage` 里
  “同步这一组”与“预览”**都**打开它，打开时页面主体让位（`visible: !board.showing`）。
  只有“运行这个计划”会调 `syncChosen`，“返回”什么都不做。
- 四个计数（复制／删除／冲突／相同）变成 `GroupPill`：点一下 `filterGroup` 收窄，再点一下回到全部。
  **改筛选就清选中**——同上一轮文件列表的规则，批量动作只能落在看得见的东西上。
- 多选：行任意位置 `MouseArea` 接管点击（`Ctrl` 加选、`Shift` 从锚点连选），动作单元格自己那一层在上，
  仍然是“改这一行”。选中行有左边线 + 底色；底部出现“N 项选中 / 设为… / 清除选择”。
  批量应用时**逐行问它能不能做**（`item.choices`），做不了就跳过并告诉你跳了几条。
- `%1 of %2 shown`、计数筛选、批量菜单都在同一屏，所以列宽改成按可用宽度算（`board.nameWidth`），
  列表填满剩余高度，右侧 `ScrollRail`。
- 判据只有一份：以前 QML 自己抄了一遍“有 local 才能 push、有 remote 才能 pull”，而 C++ 的
  `applySyncChoices` 还有方向限制。本轮把答案收到 C++：新增
  `syncChoicesFor(hasLocal, hasRemote, direction)`，预览每行带 `choices`，QML 菜单与批量都读它；
  `applySyncChoices` 也用同一个函数判“这条决定还能不能做”。两层不可能再漂移。
- 滚动条：新增 `ScrollRail.qml`（`src/ui/controls`，只吃主题令牌），挂到文件页列表、同步页配对列表、
  计划板列表。`Thumb` 高度按可见比例，可拖动；列表装得下时自己隐藏。令牌新增
  `Theme.size.scrollBar / scrollThumb`。
- 测试：
  - `FolderSyncPlanTests` +2 条（17 断言）：六种 `(hasLocal, hasRemote, direction)` 组合的可选项、
    单向配对不给逆向复制、两侧都没有只剩“不动”、`Follow` 永不出现在可选项里；
    以及“菜单不给的，run 也不做”——同一对文件夹读两遍，被拒的决定保持计划原样，
    可做的决定照做（`SyncReason::Chosen`）。
  - `ScreenPowerTest` +10 条（Java/JUnit）。
  - 咬合验证：把 `applySyncChoices` 里那段 `syncChoicesFor` 检查删掉 → 2 条断言红；`cp` 还原后全绿。
- 文案：新增 10 条（`Back`、`%1 of %2 shown`、`Set them to…`、`Both folders are the same.`、
  `Nothing of this kind.`、批量不适用的两条、长提示改写等），已填中文；`check_translations` 0 missing。
- 帮助：中英 `folder-sync.md` 各加“先看计划，再让它跑 / The plan comes first”一节。

## 2026-11-29（第十七轮）· 背光要有下限，同步要能对表

### 一、投屏：把背光压到 0，画面就冻住了

- 现象：上一轮的熄屏修复后，输入恢复了，但**熄屏时滑动桌面变了、投屏画面不变**；Home 和最近任务
  看着也是“按了没反应”（其实手机上已经切了，投屏还停在原帧）。
- 根因：`SurfaceControl.setDisplayBrightness(token, 0f)` 在 ColorOS 17 上被当成 **zero-nit display**，
  合成器按“这块屏关掉了”处理，停止出帧。display 的 power mode 仍是 `NORMAL`、输入路径完全正常，
  所以症状看起来只像“画面卡住”，不像“屏幕关了”。
- 判据是三条同时成立：第一下输入有效、第二下正常、**画面持续刷新**。上一轮只验了前两条。
- 改法：给背光加下限。

```java
static final float DARKEST = 0.02f;

static float clamp(float value) {
    if (value < 0f) {
        return RESTORE;                      // 负值 = 交还背光给系统策略
    }
    return Math.min(1f, Math.max(DARKEST, value));
}
```

  `ScreenPower` 那边**不改**：它仍然向 `Brightness` 传 `0f` 表示“尽可能暗”，这是层间意图；
  安全下限放在唯一发得出去的地方（`DisplayBrightness.set()`）。这样“谁来决定多暗”和
  “多暗才是安全的”各只有一处。
- 人眼仍是黑的：`0.02` 在 OLED 上基本不可见，但它让 SurfaceFlinger 认为 display 是 active。
- 测试：新增 `DisplayBrightnessTest` 5 条——`0` 被抬到下限、`0.01` 也被抬、正常值原样透传、
  `-1` 仍是交还、`1.5` 被夹回 `1`。`ScreenPowerTest` 那条 `brightness:0.0` 的断言保留（它断言的是
  层间意图，不是最终值），注释里点名去 `DisplayBrightnessTest` 看下限。

### 二、同步：“差几秒算同一个文件”变成配置

- 以前 `planFolderSync()` 里写死 2 秒（adb 只报到整秒，1 秒容差会让每份刚拷的文件立刻显得改过）。
  现在 `SyncTuning.mtimeSlack`，默认 `2`，`clamp` 到 `0..60`（`kMostMtimeSlack`）。
- **预览和执行必须吃同一个数**：`previewPairOnWorker()` 与 `runPair()` 都写
  `SyncPlanOptions{.mtimeSlack = tuning.mtimeSlack}`。以前这类参数各写一份，最容易出的错是
  “计划说冲突、跑起来又说没事”，用户没法判断哪个是真的。
- 落盘：`tuning.mtimeSlack`；老配置没有这个键就回落默认（`readTuning()` 逐键 `toInt(default)`）。
- 测试：`FolderSyncPlanTests` 一条用例跑三遍同一个夹具——`slack=2` 时 4 秒差是 `Push/ChangedLocal`；
  `slack=5` 时同一情况是 `None/Unchanged`；`slack=0` 时 1 秒差也算 `Push`。
  `FolderSyncConfigTests` 补默认值、夹取、roundtrip。

### 三、同步：两边时钟比对，按任一侧修正

- 手机时钟偏几分钟，同步就会每轮反复搬同一批文件——因为“同一个文件”是时间判的。用户看不出这是
  时钟问题还是真的改过，所以要把两个读数并排摆出来。
- 读手机时间：`adb shell date +%s`。**不能直接用返回值**：adb 往返本身要几十到几百毫秒。
  改成在命令前后各取一次本机时间，取中点：

```cpp
std::int64_t clockReferenceMs(std::int64_t beforeMs, std::int64_t afterMs)
{
    return beforeMs + (afterMs - beforeMs) / 2;
}
```

  手机报的秒 - 中点 = 偏移。这样偶发的慢一次 adb 不会变成几百毫秒的假漂移。
- 修正手机：`cmd alarm set-time <毫秒>`（Android 的 `AlarmManager` shell 接口，比 `date -s` 在
  非 root 下可用）。失败时读 stderr 的第一行当理由，而不是笼统一句“失败”。
- 修正电脑：Windows 走 `OpenProcessToken` + `AdjustTokenPrivileges(SE_SYSTEMTIME_NAME)` +
  `SetSystemTime`。**不开管理员也能打开进程令牌**，所以必须分开报三种失败：拿不到权限（明确说
  “只有管理员能改这台电脑的时间”）、令牌调整失败、`SetSystemTime` 被拒。混成一句“改不了”
  用户会以为是程序坏了。
- 排班：时钟读取/修正和 preview、compare、run 共用**同一个 adb 工作线程**（`Job` 加
  `clockOnly` + `ClockWork{Read, Target, Source}`），不并发摸手机——两台 adb 同时说话时，
  谁先把 server 拉起来是不确定的。
- 结果是一个 map（`checked/problem/localMs/phoneMs/offsetMs/drift/matters/slack`），QML 只负责措辞。
  `drift` 是整秒，`matters` = `clockDriftMatters(offsetMs, mtimeSlack)`，即“这个差已经超出容差，
  会真的造成反复搬运”。
- **读数只代表那台手机**：map 里带 `serial`，QML 的 `clockFor(id)` 拿它和当前配对的 `serial` 比，
  不同就返回 `null`（显示“还没有比对过”），不会拿上一台手机的漂移去解释这一对。
- 改完时间会自动再读一次（`fixPhoneClock()` 里 `checkClock()`），否则界面上还挂着旧漂移，
  用户不知道到底成没成。
- 测试：`parseClockSeconds()`（前后空白、非数字、负数）、`clockReferenceMs()`（中点、零长度）、
  `clockDriftMatters()`（边界正好等于容差时不算）。

### 四、同步：配对能改，也能复制

- `updatePairTarget(id, name, local, remote, serial)` 只动这四个字段，其余（方向、冲突策略、
  删除策略、`include`/`exclude`、`preserveAttributes`、`enabled`）原样保留——这正是“其他设置不变”
  的实现方式：**不读、不写、不重建那个对象**，只在原对象上改四个键。
- 改了文件夹就删掉 `<pairId>.state.json`。不清的话，新文件夹的每个文件都会被旧基线读成
  “对面删了整个目录”，第一次运行就往外搬一堆隔离文件。
- 手机下拉里要包含**当前这一对用的 serial，即使它现在没连上**，否则对话框一打开就把配对悄悄
  挪到列表里第一台手机上。
- `duplicatePair(id)` 用 `copiedSyncPair(pair, newId, suffix)`：新 id、名字加后缀、**`enabled = false`**。
  复制出来的组默认关着，是因为两组指向同一批文件时同时跑会互相打架；让用户自己决定什么时候开。
- 对话框一个实例两种模式（`editingId` 空 = 新增），`submit()` 分派到 `addPair` / `updatePairTarget`，
  标题与确认按钮文案跟着换（`Pair added` / `Pair changed`）。

### 五、Android/data 写单个文件被拒，也要留住说明

- 上一轮只把“批量上传被拒”接到了横幅，单个文件的 `operate()` 仍然只有一条 toast。
- 现在 `operate()` 里算一次：

```cpp
const bool refused = !ok && closedAfterWrite(folder, detail);
```

  然后 `operated(serial, ok, text, refused, done)`；`refused` 为真时 `rememberAccess(Blocked)`，
  横幅就挂上了。判据仍然是 `PhoneFileBackend::closedAfterWrite()` 一处（保护目录 + 权限字样），
  普通目录里的 `Permission denied` 不会被说成“部分系统限制 Android/data”。
- 测试：`FakeAdbServer` 新增 `refuseWrites(path, message)`（命中的 shell 命令直接回 `{1, message}`），
  `PhoneFilesTests` 两条——`/sdcard/Android/data/...` 被拒后有 toast 也有 `alert()`；
  `/sdcard/DCIM` 被拒时只有 toast，没有 scoped storage 那套说辞（防止把结论记脏）。

### 六、两个构建期坑

- **`WIN32_LEAN_AND_MEAN` 重复定义**：工程的编译选项里已经定义了它和 `NOMINMAX`，源码里再
  `#define` 一次就是 `C4005`，而 `/WX` 下直接变成 `C2220`。要用 `<windows.h>` 就只 `#include`。
- **`QCoreApplication::translate()` 不能包进 helper**：为了少写几个字写了个
  `translated(const char*)`，结果 `lupdate` 扫不到字面量，新文案全部不进 `.ts`；而
  `check_translations.py` 只查“条目在不在”，查不出来。必须在调用点写字面量。
  修完 `update_translations` 又产出 34 条 `unfinished`（`source rules` 才查这个），逐条补中文。

### 测试与门禁

- `msvc-debug` 编译通过；`gs_app_tests` **1338 用例 / 49488 断言全绿**。
- Android `:server:test` 通过（`BUILD SUCCESSFUL`，含新增的 `DisplayBrightnessTest`）。
- `all_qmllint` 0 警告；`check_source_rules.py` 0 violation；`check_translations.py` 0 missing。
- 帮助：中英 `folder-sync.md` 各加“两边的时间 / The two clocks”与“改一组，或者复制一组 /
  Changing a pair, or copying one”，选项表从三个数变四个数；顺手把“手机上的文件夹手填路径”
  改成实际行为（从手机文件夹浏览器里挑）。

## 2026-11-29（第十八轮）· 熄屏回归 panel power off，同步加全量版本化

### 一、投屏：压背光这条路整个是错的，回归 scrcpy 的做法

- 现象（用户连报两次）：熄屏后滑动桌面、Home、最近任务在手机上真的切了，投屏画面却不变。
  一加 15 从 ColorOS 16 升到 ColorOS 17（**Android 17**）之后才出现；Mate40 Pro（HarmonyOS 4.2，
  Android 12）投屏后根本不熄屏。
- 上一轮的方向是「压背光到 0.02」。真机证明**连这个下限都不行**：Android 17 的亮度策略会闭环，
  把任何被压过的亮度反射回来，或者干脆把 display 判成 zero-nit／off 而停止出帧。压背光这条路
  走不通，不是下限没找对，是方法本身错了。
- 结论（和 scrcpy 一致）：**保持 `POWER_MODE_OFF` 关 panel power，同时让设备保持 awake**。
  scrcpy 源码里 `USE_ANDROID_15_DISPLAY_POWER = false`——Android 15 的 `requestDisplayPower`
  因为「不如预期」被禁用。我们照做：不碰亮度，只关 panel power，再补一个 stay-awake。
- 代码（本轮）：
  - **删掉 `wrappers/DisplayBrightness.java` 和它的测试**——上一轮的方向已废弃。
  - `PowerState.userActivity()`：反射 `IPowerManager.userActivity`（`USER_ACTIVITY_EVENT_OTHER = 0`，
    隐藏常量，自己写死），`SDK_INT >= 31` 用 4 参签名，老系统用 3 参。作用是**重置休眠计时器**，
    让手机在投屏/熄屏期间不 doze——一旦 doze，下一记 touch/key 就被当「唤醒键」吞掉，正是最初的 bug。
  - `ServerSessionHandler` 起一个 `ScheduledExecutorService`，每 20 秒调一次 `userActivity()`，
    `controlConnected()` 启动、`connectionLost()` 停。
  - `ScreenPower` 回归纯 `setDisplayPowerMode`：`set(false)` 只 `power.set(false)`（panel off）；
    若设备已睡着先 `power.set(true)` 再 `power.set(false)`；`restore()`/`turnOn()` 只恢复 panel power。
- 为什么这样能修好：输入策略只在「设备 doze」时才把下一记 touch/key 当唤醒键；panel 单独关掉
  不影响输入路径，`userActivity()` 又保证设备不 doze。Home／最近任务／桌面滑动走的是同一条
  注入路径，所以同一个根因一次修完。
- 测试：`ScreenPowerTest` 重写为 7 条，核心断言是 `set(false)` 只产生 `power:off`（**没有**先
  `power:on`，设备是醒着的）；睡着时才是 `power:on` 再 `power:off`；点亮只 `power:on`；已亮的
  屏不动作；`restore()` 只撤自己做过的事；给不回去不炸；关不掉要报出来。
- ⚠️ 真机仍需验证：一加 15 / ColorOS 17 熄屏后滑动、Home、最近任务、画面持续刷新；
  Mate40 Pro / HarmonyOS 4.2 投屏后能否熄屏。`userActivity()` 是 shell 用户反射，个别 ROM 可能
  拒掉（此时退回 `interactive()` 读 `PowerManager.isInteractive()` 的旧路径，行为不变但 doze 后
  第一下可能仍被吞）。

### 二、同步：全量版本化（开关 + 保留策略）

- 语义：每个配对共用一个全局开关 `versioning` + 保留份数 `keepVersions`。开的时候，一次 run 里
  每次要覆盖掉某一边的副本，都先把「即将被覆盖的旧版」存进 `.gamescrcpy-sync/versions/` 再覆盖，
  这样一次误覆盖能撤销。
- 落盘与字段：`SyncTuning` 加 `versioning = false`、`keepVersions = 5`（`clamp` 到 `1..kMostKeptVersions`
  =50）。`readTuning()`/`writeFolderSyncConfig()` 逐键读写，老配置没有这些键就回落默认。
- 版本目录结构：
  ```text
  .gamescrcpy-sync/versions/<父目录>/<yyyyMMdd-HHmmss>-<文件名>
  例如 .gamescrcpy-sync/versions/DCIM/20261129-143000-a.png
  ```
  一个文件一个子目录，历史按时间戳（UTC）排最旧在前，同一秒两次覆盖也不会撞名。`versions` 树
  被扫描层当 sync folder 自己的书签忽略，永远不会被同步回去。
- 执行层（`FolderSyncRun.cpp`）：`overwritesRemote()` / `overwritesLocal()` 判断「这一步是不是覆盖」，
  只有覆盖才存旧版——Push 到手机已有文件时先把手机旧版 pull 下来存进 versions（`parkRemoteVersion`），
  Pull 到本机已有文件时先把本机旧版 `copy_file` 进 versions（`parkLocalVersion`）。全新文件（对边
  没有）不存，因为没有被覆盖掉的东西。
- 清理：`pruneSyncVersions(localRoot, keep)` 按子目录分组，每组按版本文件名排序删最旧的超量项。
  `runPair()` 收尾时只在 `versioning` 开的情况下调它。
- UI（`FolderSyncPage.qml` 选项对话框）：一个 `Switch`（版本控制开关）+ 一个 `NumberField`
  （每个文件保留份数，开关关掉时禁用）。`setTuning(...)` 的签名从 4 参扩到 6 参（加 `versioning`、
  `keepVersions`），四处 `onSubmitted` 全部补齐新参。
- 测试：`FolderSyncConfigTests` 补版本路径命名与 `pruneSyncVersions` 清理；roundtrip 用例加
  `versioning`/`keepVersions` 的默认、越界拉回、序列化往返；`FolderSyncRunTests` 加三条——Pull
  覆盖前本机旧版已落盘、Push 覆盖前手机旧版先 pull（顺序断言）、全新文件不存任何旧版。

### 三、多窗口投屏（设备列表内分组 + 按设备置顶）

- 结论先行：**「同时投多个程序」和「平板模式」本来就在**。每个独立 app 投屏就是一个 `Row`
  （serial 形如 `phoneSerial#N`，`row.host == 真机 serial`、`row.appPackage` 非空），
  `DeviceManager::openAppDisplay()` 每次开一个新 `SessionController` + 新窗口；Apps 页的
  「Cast each…」批量入口本来就会对每个勾选 app 各开一个窗口。平板模式 = 同一个 `VirtualDisplay`
  给 `1280×800@160dpi`，app 读到宽屏就画平板布局（浏览器标签横排、地址栏变矮）。术语统一
  「平板模式」，不用「电脑模式」。
- 本轮补的是两个**管理缺口**：
  1. **设备列表内的「多窗口投屏」区段**（`DevicesPage.qml` footer 里，排在「其他视频设备」之后）：
     列出当前打开的程序投屏窗口，每项一个「聚焦」按钮（`showWindow` 把窗口带到前台）和一个
     「关闭」按钮（`disconnectDevice` 收掉这个 app display）。数据来自新增的
     `DeviceManager.appDisplays`（QVariantList，`openAppDisplay`/`endAppDisplay` 维护并
     `emit appDisplaysChanged`），每项 `{serial, host, package, label, tablet}`。平板窗口显示
     「平板」标签。
  2. **置顶常用程序（按设备记）**：`DeviceSettings` 加 `pinnedApps`（`std::vector<std::string>`，
     复用 `closedStarts` 的 textList 序列化，缺失键回落空、无需版本迁移）。`DeviceManager`
     暴露 `pinnedApps(serial)`/`pinApp`/`unpinApp`（按 `deviceId` 持久化），`AppCatalog` 通过
     Source 的 `pinned`/`pin`/`unpin` 回调转发，QML 侧唯一入口是 `AppCatalog.pinned`（QVariantList，
     `{package, label, icon}`）与 `AppCatalog.togglePinned(package)`。
- UI 落点：
  - Apps 页顶部（Tabs 下）加「已置顶」横条，点一个弹出现有 `appMenu`（独立屏 / 平板模式 /
    本机启动）。
  - 当前选中 app 的「Launch」菜单（`launchMenu`）加「置顶到投屏列表 / 从投屏列表取消置顶」，
    图标 `pin`，随 `AppCatalog.currentPinned` 切换文案。
- 新增 role：`DeviceManager` 的 `AppPackageRole`/`AppLabelRole`/`AppTabletRole` + roleNames 的
  `appPackage`/`appLabel`/`appTablet`，供 QML 识别 app display 行（`host` 本来就有 `HostRole`）。
- 测试：`SettingsTests` 加 `pinnedApps` 序列化往返；`AppCatalogTests` 加「置顶返回顺序、置顶调
  用 pin 回调、再次切换调 unpin、未知 app 无操作」。

### 测试与门禁

- `msvc-debug` 编译通过；`gs_app_tests` 全绿（版本化 + 置顶新增用例）。
- Android `:server:test` 通过（`ScreenPowerTest` 7 条重写，`DisplayBrightnessTest` 已删）。
- `check_source_rules.py` 0 violation；`check_translations.py` 0 missing；`all_qmllint` 0 警告
  （新增多窗口投屏与置顶文案已补中英文）。

## 2026-11-29（第十九轮）· 熄屏改系统设置压背光，应用列表断开修掉

### 一、投屏熄屏：panel power off 也会冻结画面，改走系统亮度设置

- 现象（用户第三轮反馈）：上一轮「回归 `setDisplayPowerMode` + stay-awake」真机仍失败——熄屏后
  滑动、Home、最近任务，投屏画面还是不变（手机上切了，投屏不动）。
- 根因：`POWER_MODE_OFF` 在 Android 17 / ColorOS 17 上同样让 compositor / SurfaceFlinger 停止出帧，
  和「压背光到 0」是同一类「display 被当 off」的问题。scrcpy 的 `setDisplayPowerMode` 在它自己
  支持的机型上工作，是因为它的编码路径和本仓库不同；本仓库走的是「保持 panel 通电、只压亮度」。
- 最终方案（本轮）：
  - 新增 `wrappers/Backlight.java`（接口 `dim()`/`restore()`）+ `wrappers/SettingsBacklight.java`
    （实现）：`dim()` 先存 `screen_brightness`、`screen_brightness_mode` 原值，再
    `putSystem(MODE, "0")`（切手动）+ `putSystem(BRIGHTNESS, "1")`（压到 1，**不是 0**，避免被当
    zero-nit/off）；`restore()` 写回原值。走 `SystemSettings`（settings provider shell 路径），
    而不是反射 `SurfaceControl.setDisplayBrightness`（Android 17 亮度闭环会盖掉）。
  - `ScreenPower` 从「持有 DisplayPower」改成「持有 Backlight」：`turnOff()` 调 `backlight.dim()`、
    `turnOn()`/`restore()` 调 `backlight.restore()`。panel 保持 NORMAL，画面持续出帧。
  - `ServerSessionHandler` 接线：`new ScreenPower(new SettingsBacklight(SystemSettings.create()))`。
    删掉 `DisplayPower.java`/`DisplayTokens.java`（panel power 方案废弃）。
  - `SystemSettings` 提取 `SettingsBacklight.Store` 接口（`getSystem`/`putSystem`），`SystemSettings`
    实现它，测试用 fake store 注入。
- 亮度值下限 **1（不是 0）**：`0f` 被合成器当 zero-nit/off display 停帧（第十七轮已踩），所以
  `DIM = "1"`。验收三条同时成立：第一下输入有效 + 第二下正常 + **画面持续刷新**。
- 测试：`ScreenPowerTest` 重写 7 条（dim/restore 语义，`FakeBacklight`）；新增
  `SettingsBacklightTest` 6 条（切手动+压 1、幂等、写回原值、缺原值、拒绝写不炸）。

### 二、应用列表打开时主投屏被断开（#28）

- 现象：打开主投屏 → 打开「应用」列出程序 → app 名称出现、图标还没加载完时，主投屏自动关闭，
  提示「先投屏这台手机，才能查看和启动它的应用」，回设备列表显示「手机结束了会话」。
- 根因链（全部确认）：
  1. 「手机结束了会话」= 客户端收到 `ServerGoodbye`，`FailureKind::ServerEnded`。
  2. server 端唯一主动发 goodbye 的地方是 `SessionServer.serve()` 的 `catch (DecodeException)`。
  3. `DecodeException` 里 `TRUNCATED` 表示「帧头之后、payload 读到一半连接断了」——本质是断线，
     却被当成协议错误直接 `PROTOCOL_ERROR` 结束会话（`run()` 里 `return ended`，不 LINGER 不重连）。
  4. 而同样「连接断了」的 `IOException`（干净 EOF）却走 `return null` → LINGER → 重连。
  5. 图标请求阶段（几百个 `RequestAppIcon` 高频发 control 帧）撞上 ColorOS 17 的传输抖动，某帧
     半途截断 → TRUNCATED → 主投屏被杀。
- 修复：`serve()` 里 `DecodeException(TRUNCATED)` 改走 `return null`（与 IOException 一致，LINGER
  重连），**不调** `connectionLost()`（`run()` 统一调，避免双调）；其余 DecodeError 仍 goodbye +
  `PROTOCOL_ERROR`。新增 `SessionServerTest.aFrameCutOffMidStreamLingersInsteadOfEndingTheSession`
  （写半帧 `0x0307` 头声明 100 字节只写 10 字节 + 关 socket → 断言 LINGER 后同 token 重连成功
  `resumed=true`，且不发 goodbye）。已做变异验证（回退修复 → 该测试变红）。

### 三、同步计划板「动作」改后不刷新（#27）

- 现象：计划板把一行动作从「跟随计划」改成「复制到手机」等，动作列文字/箭头不变，重新打开才刷新。
- 根因：动作单元格只读 `item.action`（计划的默认值），没读 `board.decisions[rel]`（用户刚做的决定）。
- 修复：`FolderSyncPreview.qml` 新增 `effectiveText(item)`/`effectiveIcon(item)`——先看
  `board.decided(item.rel)`，非 `follow` 就返回该选项的标签/图标，否则回落计划的
  `actionText`/`actionIcon`。动作单元格 `name`/`text` 改用它俩，`font.weight` 加粗标出「改过的行」。

### 测试与门禁

- Android `:server:testDebugUnitTest` 全绿（300 tests：`SessionServerTest` 16 条 + `SettingsBacklightTest`
  6 条 + 其余）。
- `check_source_rules.py` 0 violation；`check_translations.py` 0 missing（本轮无新文案）。
- Windows release + CTest、出包见本轮交付记录。

## 2026-11-29（第二十轮）· 系统亮度设置死路，回归 scrcpy 面板电源；图标 SIGSEGV 定案

### 一、投屏熄屏：`screen_brightness` 在 ColorOS 17 被彻底无视，改回 `setDisplayPowerMode`

- 现象（用户第四轮反馈）：一加 15 / ColorOS 17 投屏**不自动熄屏了**，点「熄屏」按钮也不熄。
- 决定性证据（`gamescrcpy.log`）：
  `dimmed screen via settings: mode 0->0, brightness 1->1` —— 写之前就是 `mode=0`、`brightness=1`，
  写之后还是 `1->1`，屏幕纹丝不动。说明 ColorOS 17 的亮度策略闭环根本不读 settings provider 里
  的 `screen_brightness`，第十九轮「写系统亮度设置」这条路整个是死的。
- 结论：Android 15 / ColorOS 17 上唯一真正能把屏按暗的，只有 scrcpy 官方的 `SurfaceControl.
  setDisplayPowerMode(POWER_MODE_OFF)`（第十八轮做过、因「冻结」被推翻）。本轮把生产路径改回它。
- 改动：
  - 恢复 `wrappers/DisplayPower.java` + `wrappers/DisplayTokens.java`（从 `6d8d6d5^` 还原），新增
    `wrappers/DisplaySwitch.java`（`set(boolean on)` 抽象，供 `ScreenPower` 测试注入）。
  - `ScreenPower` 从「持有 `Backlight`」改回「持有 `DisplaySwitch`」：`turnOff()` 调
    `displayPower.set(false)`、`turnOn()`/`restore()` 调 `set(true)`。
  - `ServerSessionHandler` 接线：`new ScreenPower(DisplayPower.create())`。`SettingsBacklight` 保留
    文件与测试，但生产路径不再走它。
  - `ScreenPowerTest` 从 `FakeBacklight` 改 `FakeDisplaySwitch`，断言 off 传 `false`、on 传 `true`。
- 已知限制（如实告知用户）：ColorOS 15/17（一加）关面板电源**可能**让 compositor 停止给投屏虚拟屏
  出帧，画面冻在最后一帧（手机仍在响应）。这是 scrcpy 上游 issue #6022 记录的系统级问题、暂无解；
  原生 Android 与旧系统（HarmonyOS 4.2 / Android 12）无此现象。若真机仍冻结，属设备限制，非回归。
- 仍保留 stay-awake（周期重置休眠计时器），避免下一记触摸/按键被当唤醒动作吞掉。

### 二、应用列表断开 #28 定案：不是协议错误，是服务端原生崩溃（SIGSEGV）

- 决定性证据（同一份日志）：
  `301 apps ... 301 icons to fetch` → `the server exited with code 139` → `connection lost while
  streaming`。`139` = 128 + 11 = **SIGSEGV**：服务端进程在批量绘制图标时**原生段错误**，不是
  `TRUNCATED`，也不是协议错误。
- 真因：ColorOS 17 的 AdaptiveIcon 从包管理器的共享实例直接 `draw(canvas)` 会触发原生图形崩溃；
  第十九轮把「半帧按断线处理」修的是重连，不是这个崩点。
- 修复（`Apps.icon()`）：
  1. `source.getConstantState().newDrawable()` 复制独立 Drawable，不再直接画共享实例。
  2. 去掉手写 `bitmap.recycle()`——在活着的 Canvas/Drawable 下回收正是原生崩点，交 GC 回收。
  3. 整段绘制包进 `catch (Throwable)`，出错报「cannot draw the icon of <包名>」，不再裸崩整个进程。
  4. 逐项 `Log.i("icon: drawing ...")`，真机再崩能定位到具体哪一个应用。
- 客户端减负（`AppCatalog.h`）：`kIconSize 96→64`、`kIconsInFlight 4→3`，降低一次性批量绘制压力。

### 三、同步：预览里直接把文件/文件夹拉进忽略清单

- 需求：可选择文件或文件夹加入「从不同步」清单。
- 实现：
  - `FolderSyncService` 新增 `Q_INVOKABLE addExclude(id, rel, directory)`：文件按相对路径加；
    文件夹自动补 `/**`（`名称/**`），把整棵子树排除；去前导 `/`；忽略清单已满/没选中报文案。
  - `FolderSyncPreview.qml` 新增 `applyIgnoreToSelection()` + 批量菜单「永不同步选中项」。
  - 加完 `storeConfig()` + `emit pairsChanged()` + `rebuildPreviewIfOpen(id)`，被忽略的行立即从计划消失。
- 文案（中）：`没有选中要忽略的内容` / `永不同步选中项` / `没有选中任何内容` / `忽略清单已满`。

### 四、同步：预览「名称」列改「路径」，显示完整相对路径

- 需求：同步预览中的「名称」改为「路径」，显示完整路径（不含设置的同步路径）。
- 实现：`FolderSyncPreview.qml` 的 `nameText(item, side)` 从 basename 改为返回 `item.rel`（同步根下
  的完整相对路径）；两侧表头 `Name` 改 `Path`（中译「路径」）。

### 测试与门禁

- Android `:server:testDebugUnitTest` 全绿（`ScreenPowerTest` 改 `FakeDisplaySwitch`、`SessionServerTest`
  保留 TRUNCATED 重连语义）。
- `all_qmllint` 0 warning；debug `GameScrcpy` 编译通过。
- `check_source_rules.py` 0 violation；`check_translations.py` 0 missing（`Path`、`Never sync the
  selection`、`nothing is chosen`、`the ignore list is full` 已补中译）。
- Windows release + CTest、出包见本轮交付记录。

## 2026-11-30（第二十一轮）· 同步一致判据修好、地址栏可输路径、图标二次加固

### 一、同步：左右大小时间都相同却仍判「不一致」

- 症状：预览计划里两边文件大小相同、修改时间也相同，计划却还要再复制一遍。
- 根因：三方比对拿「上次同步留下的基线」去比「现在」。基线记录的那一秒和现在读到的这一秒
  差个一两秒，就满足不了「没变」的判据，被当成「改过了」，于是同一个文件被反复搬。
- 修复（`FolderSyncPlan.cpp`）：`here` 和 `there` 都存在时，先用 `syncEntriesAgree(*here, *there, slack)`
  判断「此刻两边是否一致」；一致且**两边相对基线的大小都没变**（纯 mtime 漂移）就直接
  `None`/`Unchanged`，**不再翻旧账**；一致但两边都把大小改成了同一个新值，仍是 `BothChanged` 冲突，
  交给冲突策略（NewerWins 在时间打平时保留两份）。只有两边真的不一致，才继续按基线分辨 local/remote 改。
- 回归（`FolderSyncPlanTests.cpp`）新增 `both sides now agree even though the record is stale`：
  baseline 过时、但当前 local/remote 同 size 同 mtime，断言 `None/Unchanged`。4 case / 37 assertions 全绿。

### 二、文件管理：地址栏点击可输路径直接跳转

- 需求：地址栏可点击后输入路径，确认后直接跳转。
- 实现（`FilesPage.qml`）：
  - 新增 `property bool addressEditing`；`crumbList` 加 `visible: !page.addressEditing`。
  - 当前所在文件夹那段面包屑（`hereLabel`）包一层 `MouseArea`（仅 `crumb.last` 可见，`IBeamCursor`），
    点击 `addressEditing = true`。
  - 新增 `TextField`（`objectName: "filesAddress"`，`mono: true`）：显示时预填 `page.files.folder`、
    `selectAll()`、`forceActiveFocus()`；`onAccepted` 调 `page.files.openFolder(text)` 后退出编辑；
    `Keys.onEscapePressed` 退出；失焦退出编辑、留在原地。
- 无新增用户可见字符串，不需补译文。

### 三、应用列表图标二次加固（`Apps.java`）

- 上一轮已做「复制 Drawable + 去 recycle + catch(Throwable) + 逐项日志 + 客户端降尺寸/降并发」，
  真机仍反馈图标加载时断连。本轮把 `source.getConstantState().newDrawable()` 这步也纳入同一个
  `try/catch`，任何一步抛异常都报「cannot draw the icon of <包名>」，不再让进程裸崩。
- 当前日志无 `exit code 139`、无 `icon: drawing` 崩溃行，不能确认是否仍 SIGSEGV；待真机用新包复测，
  若再断连需抓新日志看 `exited with code 139` 与 `icon: drawing <包名>` 定位到具体应用。

### 四、`syncTouchCommand` 时间戳格式 `hh` → `HH`

- 顺手把 `QDateTime` 格式串从 `yyyyMMddhhmm.ss` 改成 `yyyyMMddHHmm.ss`，明确 24 小时制。
- 现有测试已证明 `hh`（无 AM/PM 标记时）在 Qt 里就是 24 小时制（`1764260000 → 202511271613.20`），
  因此这条只算可读性改进，**不作为 bug 写入 CHANGELOG**。

### 测试与门禁

- Windows debug 增量编译 107/107 通过；`all_qmllint` 0 warning。
- Android `:server:testDebugUnitTest` BUILD SUCCESSFUL。
- `FolderSyncPlanTests` 4 case / 37 assertions 全绿。
- Windows release + CTest 串行、出包见本轮交付记录。

## 2026-11-30（第二十二轮）· 版本号收敛、同步 Adopt 修复、文件/剪贴板/图标

### 一、版本号跟随上游 + 本仓构建标记

- 规则：`<上游版本>.Modify<YYMMDD><NN>`（NN 跨天重置）。当前 `2.2.0.Modify26113001`（上游 NuoRan/GameScrcpy 2.2.0）。
- `CMakeLists.txt`：`project VERSION 2.2.0`（CMake 只认纯数字）+ `set(GS_PRODUCT_VERSION "2.2.0.Modify26113001")`；
  `BuildInfo.version` 用 `GS_PRODUCT_VERSION`（`gs --version` 显示完整串）。
- `package.ps1` 读 `GS_PRODUCT_VERSION`：zip 名 `GameScrcpy-<ver>-portable.zip`；apk 复制版本名副本
  （固定名 `gs-server.apk` 保留，运行时硬编码依赖）。
- 三处对齐：`server/build.gradle.kts`、`companion/build.gradle.kts` 的 `versionName`，`Main.java` 的 `SERVER_VERSION`。
- ⚠️ 产品版本 4 段 vs 扩展系统 3 段：`ExtensionHost::hostVersion()` parse 失败回退取 major.minor；测试 helper
  `releasedVersionText()` 改「前两段 + `.0`」（与生产 `gameVersionText()` 一致）。

### 二、同步 Adopt 显示为「一致」（真因修复）

- 真因：基线为空（首次/未跑完/损坏）时，两边相同的文件被判 `Adopt`；计划板把 Adopt 显示成「复制到手机」、
  计数成「复制」，执行时却只写基线不搬字节 → 用户看到「复制 130 / 一致 0」。
- 修：`FolderSyncPreview.qml` 的 `actionText` adopt → `Same on both`；`FolderSyncService.cpp` 计数把 Adopt 归
  `same`、`syncGroupOf(Adopt)` 归 `same`（图标/颜色与文字一致）；`baselineProblem` 上抛并在计划板显示提示。

### 三、同步 Ctrl+A 全选

- `ListView` 加 `focus: true` + `Shortcut { sequence: StandardKey.SelectAll }`；`selectAllRows()` 只选 `board.items`
  （受分组筛选约束）；行点击 `forceActiveFocus()` 让快捷键生效。

### 四、文件管理

- 地址栏：失焦「仅路径有改动才跳」（`commitAddress` + `addressInitial`；`Esc` 先复位 text 再退出，防反向跳转）；
  `PhoneFiles::openFolder` 返回 bool，非法路径 `notice`。
- 拖出：放开文件夹（`prepareDrag` 去 `Folders cannot be dragged out`，只对普通文件限 200MB）。
- 拖入：`DropArea` 热区 `anchors.fill: list` → `parent`（整页）。

### 五、剪贴板：Windows 文件/截图 Ctrl+V 上传

- **不改协议**（app_process 无法签发 URI 权限写手机系统剪贴板）。新增 `ClipboardFiles::take()`：读
  `QGuiApplication::clipboard()->mimeData()`，`hasUrls()`→本地文件、`hasImage()`→临时 PNG。
- 文件页 `Ctrl+V` → `PhoneFiles::pasteFromSystemClipboard()` → `upload()` 到当前文件夹。
- 投屏窗口 `Ctrl+V` → `DeviceManager::pasteOnMirror()` → `dropOnMirror(false)` 落到 `dropFolderOf`
  （默认 `/sdcard/Download/gamescrcpy`）。

### 六、应用列表图标断连（客户端 + 服务端）

- 客户端：`AppCatalog::setViewportIndexes` + `pumpIcons` 可视优先；`AppsPage.qml` 失败（`Image.Error` 或
  `sourceSize.width <= 1`）显示首字母。
- 服务端：`AppService` 图标专用线程 `gs-icons`；`Apps.icon` `sizePx` clamp 128；`icon()` 失败/超限回 1×1 透明
  PNG 占位（`java.util.Base64` 常量，避免 JVM 单测里 `Bitmap` 是 stub）。

### 测试与门禁

- debug 编译 + `all_qmllint` 0 warning；`check_translations` 0 missing；`check_source_rules` 0 violation。
- `gs_app_tests` 全量 1345/1345、49564 断言。
- Android `:server:testDebugUnitTest` + `:companion:assembleDebug` BUILD SUCCESSFUL。
- Windows release + CTest 串行 + 出包见本轮交付记录。

## 2026-12-01（第二十三轮）· 图标本地解析 + 文件快捷键独立

### 一、应用图标改成电脑本地解析（escrcpy 方案，根治断连）

- **根因**：ColorOS 17 一加 15 的 AdaptiveIcon 在手机端 `Drawable.draw` 触发 native SIGSEGV（Java catch 抓不到），
  一个坏图标崩掉整个 server 进程 → 主投屏、独立屏全断。
- **方案**（参考 escrcpy）：设备端**不再画图标**。客户端按需 `pm path <pkg>` 拿 apk 路径 → `pullFile` 到临时 →
  `gs::ext::readArchiveFile`（miniz）从高到低找 `res/mipmap-{xxxhdpi..mdpi}{-v4,}/ic_launcher.png` → 解码显示。
- `AppCatalog` 图标改走 `resolveIcon`（Source 新回调）+ `QThreadPool m_iconPool` 异步；结果 QueuedConnection 回
  主线程 `store`+`setIcon`；失败进 `m_iconFailed` 不再重试（reload 才重试）。缓存层（`store`/`cachedIcon`/`iconFile`）
  零改动。可视优先（`setViewportIndexes`）保留。
- 服务端 `AppService.icon`/`Apps.icon`（Drawable.draw）留作死代码；协议 `RequestAppIcon`/`AppIcon` 不再发送。

### 二、文件快捷键独立

- `FilesPage.qml` 根加 `Keys.forwardTo: [list]`：焦点在按钮/空白时，Delete/F2/Backspace/上下/Ctrl+A/V 落回列表。
- 加 `Shortcut`：`Ctrl+F`（focus 过滤框，抢在全局 `settings.search` 之前）、`Ctrl+C`/`Ctrl+X`（copySelection）。
- 投屏 keymap 走 Raw Input 且入口有 `isInFront` 前台守卫，文件页前台时投屏不捕获，无需额外改动。

### 测试与门禁

- `AppCatalogTests` 补 QCoreApplication fixture（异步 invokeMethod 需要事件循环）；新增「异步 resolve + 失败不重试」。
- `gs_app_tests` 全量 1346/1346、49515 断言；`all_qmllint` 0 warning；check_translations / check_source_rules 0。
- Windows release + CTest 串行 + 出包见本轮交付记录。

## 每应用启动设置 / 版本号每日重置 / 符号包按需

### 一、每应用启动设置（`AppProfile`）

- 存储：`src/app/AppCatalog.h` 的 `struct AppProfile`（width/height/density/maxSize/maxFps/bitrateKbps/
  codec/audio/audioBitrateKbps/screenOff），`0` 或负数 = 跟随手机设置，只记"想不一样的那几项"。
  `empty()` 为真即视为没有 profile（`setProfile` 会直接抹掉条目，`clearProfile` 等价）。
- 落盘：`<data>/app-profiles.json`（`{"version":1,"apps":{"<pkg>":{...}}}`），`QSaveFile` 原子写。
  `setProfileFile()` 供测试把文件指到临时目录，避免相邻用例互相污染。
- 生效点：`DeviceManager::openAppDisplay()` —— 显示尺寸覆盖 `showAppDisplay(package, size, density)`，
  其余逐字段盖在 `settings::Settings effective = m_settings.effective(deviceId)` 上再
  `controller->start(transport, effective)`。**只对独立显示器生效**：普通"启动"复用主投屏会话，
  改码率会把正在看的画面一起改掉。
- 界面：`AppsPage.qml` 的 `launchSettings` 对话框（尺寸/自定义宽高DPI/分辨率/帧率/码率/编码/声音/声音码率/熄屏），
  右键菜单与工具栏"更多"都能进；`setProfile` 后右键菜单文案靠 `page.profileCount` 跟踪刷新
  （QML 绑定不跟随 `Q_INVOKABLE` 内部读的属性）。
- 一律用取值阶梯（720/1080/1440/1638/2160 等）而不是自由数字框：对话框里少一层校验，也少一类
  "输入非法值默默失败"的入口。

### 二、版本号：当天日期 + 每日重置序号

- 规则：`<上游版本>.Modify<YYMMDD><NN>`，日期 = 打包当天，`NN` 每天从 `01`，同一天再出 `+1`。
- `tools/bump_version.py` 一处改四处（CMake `GS_PRODUCT_VERSION`、server/companion 的 gradle
  `versionName`、`Main.java SERVER_VERSION`）；`--show` 只算不写，`--date YYMMDD` 供测试。
- `versionCode` 不动（安卓重装同一 code 允许覆盖安装），`project VERSION` 只放纯数字上游版本。

### 三、符号包按需

- `tools/package.ps1` 新增 `-Symbols`；`Symbols` 这个变量原本是 PDB 清单，已改名为 `SymbolFiles`，
  否则和开关同名互相覆盖。默认只出 portable（`-NoSetup` 时不出安装包）。

## 右键菜单弹不出来 / 常用应用区可拖动排序

### 一、右键菜单为什么整块不显示

`src/ui/controls/Menu.qml` 的宽度原先按"最宽的一项"算：

```qml
implicitWidth: { let widest = 0; for (…) widest = Math.max(widest, control.itemAt(i).implicitWidth); return widest }
```

两个坑都出在这行：

1. `control.itemAt(i)` 在菜单项还没被内容模型创建出来时返回 `null`，`null.implicitWidth` 抛异常 →
   函数返回 `undefined` → 菜单宽高变成 `NaN` → **popup 尺寸无效，整块菜单不显示**（不是"显示在屏幕外"，
   是根本没有可见矩形）。菜单项越多越容易撞上，所以是在加了两个新项之后才暴露。
2. 一项的 `description` 文本多长，菜单就多宽。上一轮加的
   `"Size, resolution, bit rate, sound and screen, just for this app"` 单项就把菜单撑到 500+ px，
   在高 DPI 下可能比窗口还宽。

修法：`itemAt()` 逐项判空 + 宽度下限 `Theme.size.menuMinWidth`；`MenuItem` 的 description 文本
`width: Math.min(implicitWidth, Theme.size.menuDescriptionMaxWidth)` + `elide`（提示文案只是提示，
该让路由它让）。**审计要点：任何"按子项尺寸求和算自己尺寸"的控件，子项都是延迟创建的。**

### 二、常用应用（原"置顶"）

- 名称：`pinned` API 保留（`AppCatalog::pinned/currentPinned/togglePinned`），**界面文案改"常用"**
  （`Favorites` / `Add to favorites` / `Remove from favorites`）。改动只在 QML 文案与译文，不动存储字段
  `DeviceSettings::pinnedApps`，老的置顶数据直接沿用。
- 位置：`AppsPage.qml` 顶部的 `favorites` 区（原 `pinnedBar`），`Repeater` 自排 `x = index * step + dragOffset`，
  不用 `Row`（Row 会覆盖拖动中的 x）。
- 拖动排序：每块挂 `DragHandler`（`target: null`，只开 x 轴），拖动中只改 `dragOffset`；松手按
  `Math.round(x / step)` 求目标槽位，调用 `AppCatalog::movePinned(from, to)`。
- 写回：`AppCatalog::movePinned` 把**界面顺序**（`pinned()`，已过滤掉不在列表里的包）交给
  `Source::orderPinned` → `DeviceManager::orderPinnedApps`，后者把"调用方没提到的旧收藏"追加在末尾，
  所以一份过期列表不会静默丢收藏；顺序按 `deviceId` 分别存。
- `movePinned` 越界的 `to` 夹到末尾；`from` 越界或 `from == to` 直接不写盘（避免每次松手都写一次设置）。
