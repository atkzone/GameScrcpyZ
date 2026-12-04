# 更新日志

本文件记录每个版本的主要变化，格式参照 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循[语义化版本](https://semver.org/lang/zh-CN/)。

## [未发布]

### 新增

- **同步规则改用 .gitignore 语法，一张清单代替两张**：原来"只同步"和"永不同步"两栏合成一栏"忽略规则"，一行一条：`#` 开头是注释，`!` 把某项放回来，前导 `/` 只匹配配对根那一层，末尾 `/` 表示整个文件夹（连同里面所有东西，扫描也不会再往里走），`**` 跨层。被忽略的文件夹整棵跳过，扫描更快也更好懂。
- **点选仍然在，还多了一整块文本编辑**：忽略规则下方是等宽多行的编辑框，直接改写完切走就生效；上方两个按钮——"排除…"把选中的子文件夹或文件加进清单，"只同步…"则只留选中的那些（自动写成 `/*` 加 `!/路径` 加 `!/路径/**` 三行，这也是 git 里表达同一件事的唯一正确写法）。规则下面一条一行列成按钮，点一下删掉那条。
- **旧配置自动迁移**：读到的还是旧格式时，原先"只同步"里的每条都变成 `!` 行，忽略项原样搬过来，写完立刻按新格式保存——配对的同步范围不会因为这次升级而变。
- **快捷键按模块分开**：作用域从"全局/主窗口/投屏"扩成"全局/主窗口/投屏/文件/文件同步"，同一个组合键可以在不同模块做不同的事。文件页和同步页显示时会上报自己是哪个模块，派发时先在该模块里找、再退回全局；冲突只在同一模块内算冲突。快捷键列表里每条会带上它所属的模块。
- **同步规则可以点着选，不用手写通配符**：文件夹同步的详情页里，"只同步"和"永不同步"两栏各多一个"选择…"按钮。点开就是这台电脑上那半个文件夹的内容，文件夹在前、文件在后：点文件夹进去继续看，点左侧方格选中（可以跨文件夹累积选好几项），最后"加入规则清单"。目录自动记成 `目录/**`（整棵子树），文件只记它自己；"只同步"清单第一条选中项会顶掉默认的"全部"，否则选了等于没选。
- **规则清单看得见、点得掉**：两栏下方把当前规则一条一个按钮列出来，点一下就删掉那条；"只同步"删空会回到"全部"，不会变成一条都不同步。改动会立刻重算预览。
- **计划板里右键就有全部动作**：文件列表上点右键（单个或已多选的整批）弹出菜单，列出这批行都能用的动作，下面还有"添加到忽略清单"、"复制路径"、"全选"、"取消选择"。右键点在没选中的行上会先把它选中，和文件管理器一致。
- **每个程序可以有自己的一套启动设置**：应用页右键（或工具栏"更多"）多一项"This app's launch settings…"，给这一个程序单独定显示尺寸（跟随手机 / 平板 1280×800 / 大平板 1920×1200 / 桌面 2560×1600 / 自定义宽高与 DPI）、分辨率上限、帧率上限、码率上限、视频编码、声音开关与声音码率、投屏时是否关掉手机屏幕。每一项默认"跟随手机"，只改想改的那几项；保存在本机 `app-profiles.json`，下次启动同一程序仍然生效，右键菜单会标出"已改过"。这些设置只在程序开到独立显示器时生效，其它程序不受影响。
- **双指缩放，鼠标也能做，触发键可以改**：投屏画面上两指张开／合拢就是手机的缩放。没有触摸屏时按住 `Ctrl` 再按左键拖动：**鼠标就是第一根手指，第二根手指落在它关于画面中心对称的那一点**（scrcpy 的做法），所以往任何方向拖都会改变两指的距离和角度——靠边是放大、回到中心是缩小，斜着拖会同时带一点旋转，松手结束。两指在**同一帧**里发给手机，手机收到的是一次完整的多点手势，不是两次点击。另外 `Ctrl`+滚轮可以一格一格微调：向上滚放大、向下滚缩小，以光标为中心。画面区域还没报上来、或窗口中途不再发送鼠标移动时，拖动缩放也照常工作。两指使用两个专用的触摸编号，不与单指触摸共用——此前单指残留会让系统把捏合当成「已经有手指按着」，整段手势被丢弃。每段手势结束时日志里会留两行（`pinch: N moves …` 与 `pinch: N frames sent, M refused`），能直接看出手势走了多远、帧有没有送到手机。另外，捏合不再要求「键位方案已就绪」——那个条件只对键位映射有意义，之前它让每一次捏合都被当成「窗口已断开」而整段丢弃（日志里刷满 `the window is no longer connected to the phone`）。设置里"快捷键"多了一行"模拟双指缩放"：点"更改"按下想用的鼠标键（可带 Ctrl／Alt／Shift／Win），点"×"关掉这个手势，点"恢复默认"回到 `Ctrl` + 左键；修饰键要**完全一致**。注意 `Ctrl`+左键既然归了缩放，`Ctrl`+双击就不再切手机屏幕——要双击切屏请在设置里把"双击切图"档位改成"画面任意处"或"黑边"。
- **"置顶"改叫"添加到常用"，右键菜单里也有**：原来的"置顶到投屏列表"统一改名为"添加到常用／从常用中移除"，应用页右键菜单和工具栏"更多"里都有。
- **常用应用区：和网格一样的图标名称，可右键、可长按拖动排序**：应用页顶部是"常用"区，每个常用应用显示**和网格里相同的图标与名称**（图标取不到时同样显示首字母），点一下进入启动选择，**右键弹出和应用网格相同的菜单**，**长按后左右拖动**改顺序；顺序**按手机分别保存**，下次连上还是这个顺序。列表里没列到的旧常用项会留在末尾，不会因为顺序写回而丢掉。
- **版本号改成当天日期 + 每日重置序号**：版本串是 `<上游版本>.Modify<YYMMDD><NN>`，日期是**打包当天**，`NN` 每天从 `01` 重新数，同一天多出一次就 `02`、`03`。新增 `tools/bump_version.py` 一次改好四处（CMake、服务端与伴侣的 gradle `versionName`、服务端 `Main.java`），当前版本 `2.2.0.Modify26120101`。
- **符号包改成按需打包**：`tools/package.ps1` 默认只出便携版（和安装包），不再生成 150 MB 的 `-symbols.zip`；要查崩溃时加 `-Symbols` 才打。
- **文件列表的名称列显示完整路径**：每个文件在它自己的名字下面多一行小字，写出它在这台手机上的完整路径（`/sdcard/...`）。同一个文件夹里两个重名文件、或不同层级里同名文件，一眼就能分清是哪一个；路径和名字一样时（文件就在当前文件夹根上）不重复显示，免得白占一行。这一行只在文件列表里，不影响同步计划板和其他列表。

- **同步加版本控制**：每组配对可以打开"每个被覆盖的文件都留一份旧版"，并设置每个文件最多保留几份（默认 5，1 到 50）。打开后，一次同步里要覆盖掉某一边的副本前，会先把"即将被覆盖的旧版"存进同步文件夹里的 `.gamescrcpy-sync/versions/<父目录>/<时间戳>-<文件名>`，误覆盖了能随时找回；全新文件（对面本来没有）不存，因为没有东西被盖掉。超过保留份数时，最旧的几份在这次跑完后自动清掉。开关和份数在同步选项里改，改完立刻存盘。
- **设备列表里多了"多窗口投屏"区段**：把当前正在单独投屏的程序窗口聚成一栏（排在设备之后），每个窗口一个"聚焦"按钮（把它带到前台）和一个"关闭"按钮（收掉这个窗口）；用平板尺寸开的窗口会标一个"平板"。同时投多个程序本来就行（应用页勾选后"逐个投屏"，或菜单里"在独立显示器上启动"），现在开了几个、怎么关，一眼看得清。
- **常用程序可以置顶**：应用页选中一个应用，菜单里"添加到常用"把它放到应用页顶部的常用区，点一下就能选"本机启动 / 独立显示器 / 平板尺寸"；每台手机各记各的，同一台手机重连后还在。常用区里点"从常用中移除"就撤下，拖动可以改顺序。
- **同步预览里可以直接把文件或文件夹拉进忽略清单**：在计划板上选中的行，右键批量菜单多一项"永不同步选中项"，一次把这批加进这一组的"从不同步"规则——文件按相对路径加，文件夹自动补成 `名称/**` 把整棵子树一起排除。加完立刻存盘并重算当前预览，被忽略的行马上从计划里消失；没选中任何行、或忽略清单已满时，会直说而不是装成做过。
- **同步预览的"名称"列改成"路径"**：原来只显示文件名，现在显示它在同步根目录下的完整相对路径（不含两边各自设的同步根），不同子文件夹里同名文件一眼分清是哪一个；两侧表头同步从"名称"改为"路径"。
- **文件管理的地址栏能直接输路径跳转**：路径栏里当前所在文件夹的那段文字可以点一下，变成输入框（预填当前路径），改成想去的路径后回车就跳过去；`Esc` 或点到别处退出输入、留在原地。长目录里一步跳进深路径，不用一层层点面包屑。
- **版本号跟随上游并带本仓的构建标记**：版本号改成"上游版本 + `.Modify` + 日期(YYMMDD) + 序号"，首次落地时是 `2.2.0.Modify26113001`（上游 2.2.0，2026-11-30 第 1 次；日期与序号规则见上面那条）。便携包、符号包和复制出来的 apk 文件名都带这个版本串（`GameScrcpy-2.2.0.Modify26113001-portable.zip`、`gs-server-2.2.0.Modify26113001.apk`），`gs --version` 显示完整串；服务端、伴侣 App、`gs.exe` 三处不再各写各的版本。
- **同步预览支持 Ctrl+A 全选**：计划板里按 `Ctrl+A` 选中当前显示的所有行（受分组筛选约束，只选看得见的），随后就能用批量菜单一次给这些行设置同一个动作。
- **剪贴板里复制的文件/截图可以直接粘贴到手机**：在 Windows 上复制文件、文件夹或截图（Ctrl+C），到手机文件管理页按 `Ctrl+V` 就传进当前文件夹；在投屏窗口按 `Ctrl+V` 就传进这台手机的落点文件夹（默认 `/sdcard/Download/gamescrcpy`，可在设置里改）。文本剪贴板同步保持原样；不触碰手机系统剪贴板（app_process 进程无法把文件/图片写进系统剪贴板）。
- **文件管理的拖拽补全**：文件（夹）都能拖出到 Windows 资源管理器（文件夹连同内容一起拖出，单文件仍限 200MB）；Windows 的文件（夹）拖进文件管理页时，整页都是落点（原来只有列表区域），拖到哪都传进当前文件夹。
- **应用列表的图标改成在电脑本地解析，手机端不再画图标**：ColorOS 17 上一加 15 的 AdaptiveIcon 在手机端 `Drawable.draw` 会触发**原生崩溃**（SIGSEGV，Java 的 catch 抓不到），一个坏图标就把整个服务进程带崩、投屏跟着断。现在打开应用列表只拿包名和名称，图标改为电脑端按需拉取应用的 apk、解出 `res/mipmap-*/ic_launcher.png`（优先屏幕上看得见的应用，缓存到本地 `app-icons`）；取不到就显示应用首字母。手机端再也不碰图标绘制，这个原生崩溃点被彻底绕开。
- **文件管理的快捷键补全并独立**：新增 `Ctrl+C` / `Ctrl+X` 复制剪切、`Ctrl+F` 直接定位过滤框（不再被全局"搜索设置"抢走）；当焦点在按钮、过滤框之外时，`Delete`、`F2`、`Backspace`、上下键、`Ctrl+A`、`Ctrl+V` 仍会落回文件列表。文件页的快捷键只在文件页内生效，不与投屏窗口的键位映射混在一起。
- **同步选择器里文件夹也能点一下就算选中**：原来点文件夹是"进去看看"、勾选只能点左边那个小方格，想排除一整棵子树得先点格子再回车。现在**点一行就是勾上（再点取消）**，文件夹和文件一致：文件夹按整棵子树记成 `目录/**`，文件只记它自己。要进去下一层就双击那一行，或者点行尾的箭头；顶部面包屑任意一级都能直接跳回去；底部还有"加入当前文件夹／移除当前文件夹"，把整个当前目录一次加进清单。选中的项跨目录累积，切到别的目录再回来仍然是勾着的。
- **`.gamescrcpy-sync` 是内置忽略，不用自己加也删不掉**：这个目录里放的是冲突时留下的隔离副本、覆盖前留的旧版本和运行锁，它们只能属于本机，永远不该同步。现在它（以及 `.gamescrcpy-sync.lock`）写死在忽略判据里：规则清单里看不到、删不掉，选择器里也不列出来——放一条看起来有用、其实删不掉的规则比不给更糟。同步页的忽略规则下面加了一行说明，写清楚这两项是什么、为什么不用管。
- **文件管理器和文件夹同步的动作也进了快捷键设置，但只列不改**：设置 → 快捷键多了两张卡"文件管理器"和"文件夹同步"，把这两页里所有能做的事一条条列出来——打开、重命名、删除、剪切、复制、粘贴、全选、过滤、上一层、新建文件夹、刷新、新标签、关标签、切标签，以及同步的预览、执行当前组、比对、停止——每条都带着它现在的按键和所属模块，方便对照。这些键是随页面语义定死的（`Delete` 在文件列表里就是要删），所以这两张卡**只读**：不显示"更改／移除／恢复"，也不接受录制，避免改成一个和界面提示对不上的键。
- **"快速移动到…"／"快速复制到…"：常去的几个目录存成快捷目标，一个键就送过去**：文件管理器里选中一个或多个文件（夹），右键"快速移动到…"或"快速复制到…"，弹出的列表就是已经存好的目标目录，点一个立刻发过去。列表下方可以手输一个手机上的目录（如 `/sdcard/DCIM`）加进来，也可以按"这个文件夹，移动／复制"把此刻所在的目录直接存成目标；文件列表空白处右键的"快速路径…"打开的是同一个管理界面，能删掉不要的目标。每个目标**各自一个快捷键**，在设置 → 快捷键的"快速路径"卡里录制；目标最多 16 个，同一个路径可以同时存一条"移动"和一条"复制"（移动用剪切过去的语义，原文件在成功后才消失）。配置文件是本机的 `quick-targets.json`，路径统一存成 `/sdcard/...` 形态，相对路径和 `..` 一律拒绝。快捷键只在文件页里生效（投屏窗口的键位映射不受影响），而且会让开正在输入的文字框、打开的弹窗和已弹出的列表——打字时按到同一个键不会把文件搬走。没选中任何东西就按，只会提示一句"没有选中项"。

### 修复

- **收藏过一个应用后，其它应用的右键菜单全显示"从常用中移除"**：菜单那一项的文字读的是"当前这个应用是否已在常用里"，但它只在常用列表变化时才重新求值，而右键换到另一个应用时只更新了"当前应用"、没有通知它，于是文字停在上一个应用（已收藏）的结论上；点下去仍按新选的应用正确执行，所以表现为"写着移除、实际是添加"。现在换应用时也会通知这一项，文字和动作始终一致。
- **投屏熄屏改回系统显示电源接口，并说清 ColorOS 的限制（一加／ColorOS 17 = Android 17）**：上一版用"写系统亮度设置"来熄屏，在 ColorOS 17 上被亮度策略闭环完全无视——日志里写来写去都是 `brightness 1->1`，屏幕一点不暗。现在改回 scrcpy 官方做法，对每一块物理显示屏调 `setDisplayPowerMode` 关掉面板电源，这是 Android 15 以上唯一真正能把屏按暗的路子。已知限制：ColorOS 15/17（一加）关掉面板电源后，桌面主屏（第一、二、三屏）的左右滑动翻页和图标点击不响应——负一屏还能滑出来，下拉通知栏、状态栏、全局搜索、点通知跳转、进设置页这些系统界面和操作都照常，投屏画面也一直跟着更新，只有桌面那一层翻页被系统按"屏幕已关、省电"停掉。这是 ColorOS 的系统行为，scrcpy 上游在 Android 15 上也踩过（v3.0 用新接口关屏导致"设备锁定后输入无响应"，v3.0.1 回退到旧接口后仍在 ColorOS 上有此类限制，见 issue #6022），暂无完美解法；原生 Android 和旧系统（HarmonyOS 4.2 / Android 12）没有这个现象。设备仍靠周期"重置休眠计时器"保持唤醒。
- **打开应用列表时主投屏断开（ColorOS 17，一加 15）**：打开"应用"列出程序、图标还没加载完时，主投屏窗口忽然关掉，回到设备列表显示"手机结束了会话"。日志抓到服务端在拉 301 个应用图标时**原生崩溃**（`server exited with code 139`，即 SIGSEGV）——ColorOS 17 的 AdaptiveIcon 从包管理器共享实例直接画会触发原生绘制崩溃。现在每个图标先复制一份独立的 Drawable 再画，不再手动回收位图（在活着的 Canvas/Drawable 下回收正是崩点），绘制出错也会被接住并说明是哪个应用；客户端请求的图标尺寸从 96 降到 64、并发从 4 降到 3，减小一次性批量绘制的压力。这条和"半帧断线按断线处理"是两回事：后者让连接断了能自动重连，前者才是这次断线的真正根因。
- **同步计划板里改了"动作"列表不跟着变**：在计划板上把一行的动作从"跟随计划"改成"复制到手机""复制到这里""两边一起删"或"不管它"之后，动作那一列还停在旧文字上，只有重新打开才刷新。原因是动作列只读计划默认值、没读用户刚做的决定。现在每一行的动作文字和箭头都从"用户的选择"一处取，改完立刻变，改过的行还会加粗标出；没改的行仍按计划显示。
- **同步里左右两边大小、时间都一样却还判成"不一致"**：两边文件大小相同、修改时间也相同，计划却还要再复制一遍。原因是三方比对拿"上次同步留下的基线"去比"现在"，基线记录的那一秒和现在读到的这一秒差个一两秒，就被当成"改过了"，于是同一个文件被反复搬。现在只要两边此刻的大小和修改时间（在容差内）一致、大小相对基线没变，就判成"相同、不用动"，不再拿旧基线翻旧账；只有两边真的不一样时才继续按基线分辨是谁改的（两边都把大小改成同一个新值仍算冲突，交给冲突策略裁决）。
- **同步计划板"两边大小时间都一样却写复制到手机"的真因修掉**：真不是判定错，是**基线为空**（首次同步、或上次没跑完、或记录损坏）时，两边都有的文件被判成"采用（Adopt）"，而计划板把 Adopt 当成"复制到手机"来显示、来计数，执行时它其实只记基线、一个字节都不搬——于是看到"复制 130 / 一致 0"。现在 Adopt 显示为"两边一致"、计入"一致"，基线损坏时还会在计划板上提示一句；执行语义不变（只写基线）。
- **文件管理地址栏：点开输入框后点别处，会按输进去的路径跳转**（只有路径确实改了才跳；`Esc` 仍是取消）。上一版失焦只是把输入框收起来、留在原地。
- **应用列表图标加载不再拖垮主投屏**：根因是服务端画图标时**原生崩溃**（SIGSEGV，Java 的 catch 抓不到），整进程挂掉连带投屏断。服务端给图标单独一个线程、只画客户端要的尺寸、单个图标画失败就回一张 1×1 占位图（不再让整个列表/会话失败）；客户端改成**优先取屏幕上看得见的图标**，取不到的用应用首字母占位，而不是等全部 301 个一起拉。两项合起来，既降低了触发原生崩溃的机会，也让一个坏图标不再连累整页。

## [2.4.0] - 2026-11-29

### 新增

- **同步能校对两边的时钟，并按任一侧改正**：手机时钟偏了，每一份刚复制的文件看起来都像“改过”，同步就会反复搬同一个文件。配对详情里多了一行“手机时钟”，点“比对”同时读两边的时间（手机侧取 adb 说话前后的中点，不把 adb 那点延迟算成误差），直接说“手机比这台电脑快 3 min”或“两边一致到秒”。差得超过容差时，下面多出两个按钮：用电脑的时间改手机，或用手机的时间改电脑——先改哪一侧由你决定，不用两边都动。电脑侧改时间需要管理员权限，没有时会直说，而不是假装改过。
- **“差几秒算同一个文件”可以改了**：同步只比大小和修改时间，而 adb 只报到整秒，所以以前把 2 秒写死在代码里。现在同步选项里多一个“相差几秒仍算同一个文件”（默认 2，0 到 60），填多少，计划板和真正运行就用多少——两边读的是同一个数，不会出现“计划说冲突、跑起来又说没事”。调到 0 就是严格按秒比。
- **同步配对可以改，也可以复制一份**：配对详情右上角多出“改动…”和“复制”。改动能换名称、两边的文件夹和手机，方向和冲突策略、排除与只同步规则、删除策略这些一概照旧——以前想换一个路径只能删掉重加，顺带把所有设置重新填一遍。换文件夹时会清掉这一对旧的比对基线，新文件夹第一次跑是完整比一遍，而不会被当成“对面把整个目录都删了”。“复制”以当前设置为模板开一对新的（默认关着），想“同一台手机、同一份设置、另一个文件夹”就不用再走一遍添加对话框。
- **同步先看计划，计划板就是同步列表**：点“同步这一组”不再直接搬文件，而是打开计划板——左边电脑上的文件夹、右边手机上的、中间一列写着每行会发生什么。板上的四个计数（复制／删除／冲突／相同）同时是筛选按钮，点一下只看这一类、再点一下回到全部；按住 `Ctrl` 点行加选、`Shift` 选一段，选好以后“设为……”一次给这一批同一个动作，不适用这个动作的行会保持原样并告诉你跳了几条。列表右侧有滚动条，长计划也能拖着看。点“运行这个计划”才真的复制或删除，“返回”什么都不做。
- **点表头就能换排序**："名称""修改时间""大小"三个表头都是按钮：点一列按这一列排，再点同一列顺序反过来，旁边的小箭头指向现在读的方向。日期默认最新的在上，大小默认最大的在上，名字默认 A→Z——都是人们真正要问的那个方向，不用先点一次才发现反了。文件夹不管选哪一列都留在最上面：文件夹的大小不是大小，它的时间是里面最后一件东西的时间。排序和筛选同时生效，选中的文件在重新排序后仍然是那几个（选中按文件记，不按行号），重启程序和换窗格也都还在，因为顺序是按手机记住的。
- **文件列表能按名字筛了**：一个目录里几百上千个文件（在 `DCIM` 里翻一张照片）时，按 `Ctrl+F`，路径栏右侧出现筛选框，一边打字列表一边收窄：只留名字里含这几个字的行，不分大小写，文件夹也一起筛。筛选只收窄这一栏的列表、不动目录，换到别的目录会自动清掉，免得新目录看起来是空的；同一个目录刷新则保留。筛选中选中、删除、复制都只针对看得见的行——改一次筛词，之前的选中就清掉，不会出现"列表上 3 行、删掉 9 个文件"。`Esc` 先清筛词、再按一次清选中，标题旁的计数跟着显示成 `3 / 9`。
- **同步可以只挑一部分文件走**：每组配对的详情里，"从不同步"上面多了一栏"只同步"，填 `DCIM/**, *.jpg` 这样的名字或通配符。留空表示全部同步（存成 `**`），填了就只带这些。以前这个字段只在 `folder-sync.json` 里存在，界面上没有任何地方能改，一组配对要么全同步、要么自己手改配置。现在两栏并排放在一起，一条规则只在一处读——预演列表和真正运行看到的是同一份。填进去的内容会先规整（去空白、去重复、过长的丢掉），字段紧接着显示真正存下来的那一份；把一栏清空就是回到"全部"，不会变成一个什么都不带的空规则。
- **同步的"对面删了怎么办"和"保留时间与权限"能在界面上改**：配对详情里多了两项。"对面删了" 有三种：移入回收区（默认，副本留在同步文件夹里，误删还能找回）、两边一起删掉、只报告不删除；以前想换只能手改 `folder-sync.json`。"保留时间与权限" 可以取消勾选——手机时钟不准，或者同步目录放在会被 NAS 改写的盘上时，关掉它就不会把错的时间戳盖到文件上。改完这两项，开着的预演会按新设置重算（删除动作本就是预演里的行）；关掉"保留时间与权限"不影响预演，它只决定副本怎么写。
- **同步可以排除某些文件**：每组配对的详情里多了一栏"从不同步"，填 `*.tmp, Thumbs.db` 这样的名字或通配符，用逗号分开即可——预演列表和真正运行都不会碰到它们，手机的缓存、缩略图、系统残留文件不必再跟着来回跑。通配符规则和以前一样：写 `*.tmp` 会匹配任意位置的同名文件，写 `Cache/` 会跳过整个文件夹，写 `DCIM/**` 这种带路径的才按路径比。填进去的内容会先规整（去空白、去重复、过长的丢掉），字段紧接着显示真正存下来的那一份，所以被丢掉的东西不会悄悄地还在生效。以前这个过滤能力只在配置文件里有，程序里没有任何地方能改，现在能在界面上直接填。
- **命令面板能直接让一台手机开始同步**：`Ctrl+K` 搜"同步这台手机"，面板就会列出正在投屏、并且至少有一组文件夹配对是开着的那些手机，选中即跑——和投屏窗口里那个胶囊按钮做的事一样，不用先走到同步页。改完配对不用重启，面板里的可用状态跟着变。
- **命令面板能直接开关分栏，也能去同步页**：任意窗口按 `Ctrl+K` 搜"分栏"，就能把文件页切成两栏、改回一栏，或者在左右并排与上下叠放之间换一下；面板里的勾选状态跟文件页"更多"菜单里的那一项同源，在哪边改的另一边都跟着变。同步页在左侧导航里待了有一阵，命令面板里却一直搜不到，这次补上。
- **往另一栏拖文件也是手机内部复制**：在分栏里把选中的文件拖到另一栏，文件不再"下载到电脑再上传回去"，而是由手机自己复制一份（拖到窗口外给资源管理器仍然是导出到电脑）。想移动还是用右键菜单里的"移到另一栏"。拖回原来那个文件夹会被拒绝并提示"那些文件已经在这个文件夹里"——以前会悄悄把文件重写一遍，连带改掉修改时间，下次同步就当成了改动。

### 修复

- **投屏熄屏后第一下操作失灵（一加／ColorOS 17）**：熄屏时左右滑动没反应、右滑弹出负一屏、Home 回不到第一屏、最近任务要按两次——点亮屏幕就全好了。原因是熄屏用“把 display 电源关掉”实现的，系统随后会把熄屏后的第一个触摸或按键当成“唤醒屏幕的那一下”吃掉，后面的手势从落点重新开始。现在熄屏改成“display 保持通电、只把背光压到最暗”，输入走的就是亮屏那条路；拿不到背光接口的手机仍回落到原来的关屏方式。
- **熄屏后投屏画面不跟着动了（上一版的连带问题）**：改成压背光以后，输入确实恢复了，但背光压到 `0` 在这台机器上等同于“零亮度／关屏”，合成器直接停止出帧——桌面在手机上换了，投屏里还是原样，Home 和最近任务看着像没生效。现在背光有下限 `0.02`，屏幕在系统眼里始终是亮着的，帧照常合成，人眼看着仍是黑的；所有负值仍然按“交还背光”处理。
- **帮助里"从一栏拖到另一栏是导出到电脑"是旧说法**：分栏里的拖放早就改成手机内部直接复制（文件不经过电脑），中英两篇帮助却一直这么写着。现在按实际行为重写，并补上"拖到窗口外才是下载""两栏不是同一台手机时不允许拖"。
- **"移到另一栏"不再是个点不动的菜单项**：分栏打开时，右键菜单里那两项一直都在，可另一栏没连上手机、两栏显示同一个文件夹、或者两栏是两个不同手机时，点下去毫无反应；跨两台手机那条更糟——手机会去搬对面那台上同名文件。现在这两项能不能点、为什么不能点，都由 `FilePanes` 一处判据给出，菜单把那句话直接当说明显示（"另一个窗格没有连上手机"、"两个窗格显示的是同一个文件夹"、"另一个窗格显示的是另一台手机"），所以看到的和点下去的是同一个结论。窗口里只有一个窗格时，那两项干脆不出现。
- **写不进 Android/data 时说得更清楚**：往 `Android/data`、`Android/obb` 里上传文件被系统拒绝时，以前只留一句 `Could not upload xxx: remote Permission denied`，看不出是这台手机拦着，还是路径写错了。现在直接说这台手机不允许 adb 写这个文件夹、可以用手机自带的文件管理器，并且把结论按手机、按目录记住——下次进那个文件夹，列表上方会先挂出同样的说明，不用再试一次才知道；换个写法重试也不会改成别的说法。批量上传和单个文件（上传、粘贴、新建文件夹）走的是同一条判断，不会再出现“一次上传三个文件有横幅、只上传一个却只有一条很快就消失的提示”。

## [2.3.0] - 2026-11-28

### 新增

- **同步预览改成两栏对比列表**：一边是电脑、一边是手机，中间一列写这一轮要做什么，和文件管理器里对比两个文件夹一样看得清。行按动作上色——绿的是要复制、黄的是冲突、红的是要删、灰的是已经一致；动作列点一下就弹菜单，`按方案 / 复制到手机 / 复制到电脑 / 删除两份 / 这次先不动` 随便挑，改过的行会单独标出来。右边还有“类型”列（`.pdf`、`.7z` 这种），目录行前面带文件夹图标。表头写着两边的真实路径，不用猜哪边是这边。
- **拖进来的文件知道去哪了**：往投屏窗口拖文件，默认落到手机 `Download/gamescrcpy`，可以在设置里的“拖入的文件”卡片改，改的时候是从手机上挑文件夹（上一层、子文件夹列表），不用手打路径。每台手机可以各自设一个；文件夹不存在会先建好，第一次拖不会失败。
- **拖入 APK 会先问一句**：要装到手机上，还是只当普通文件复制过去？以前一律直接安装，想“把这个安装包放进手机，一台一台手动装”就只能绕道。同一次拖入里的其他文件不管选哪个都照样复制。
- **多个应用分别投屏，还能用平板尺寸**：应用列表的菜单里除了“在独立显示器上启动”，多了“在平板尺寸的显示器上启动”——1280×800 的宽屏，浏览器这类应用会画出平板布局，标题栏和导航栏占的地方小得多。同一个应用可以同时开手机尺寸和平板尺寸两个窗口，各自独立；开几个都行，互不影响。
- **两边都改过时，按组的规矩定**：每组可以选一次“都保留 / 以电脑为准 / 以手机为准 / 以较新的为准”，不用每次在预览里逐条拍板。选“以电脑为准”时冲突直接变成上传，手机那份被覆盖；反过来是下载；选“以较新的为准”就比修改时间，相同或只差一两秒（adb 只报到秒）仍算分不出高下，继续保留两份。文件夹对文件这种“一个是目录、一个是文件”的冲突不受影响，永远保留两份——覆盖任何一边都会毁掉一整棵树。顺带把“方向”也放到了同一行：双向、只上传、只下载，改完立刻存盘，不用删了组再加一次。

- **同步前先预览，每个文件都能改主意**：同步页多出一个“预览”，先把两边读一遍，列出这一轮会做什么——只在电脑有的、只在手机有的、两边都改过的冲突、要复制的、要删的、已经一致的，各有多少条一目了然。每一行还能单独决定：按方案处理、复制到手机、复制到电脑、删掉两份、这次先不动。点“照这个方案执行”才真正动文件；预览期间一个字节都不会被改写。做不到的决定（本地没有却要上传、单向组逆着方向复制）会被忽略而不是硬做，所以预览开着的时候文件夹变了也不会出错。
- **用 Beyond Compare 比一比**：同步选项里可以指定比较程序（Beyond Compare 或任何接受两个文件路径的程序）。预览里两边都存在的文件会出现一个比较按钮，点一下把手机上那份取回本地再并排打开，冲突时不用猜哪边改了什么。

- **文件右键就能剪切、复制、粘贴、收藏**：在文件上右键多出"加入收藏 / 取消收藏""同步这个文件夹""剪切""复制"，在空白处右键是"粘贴"，并说明剪贴板里有几项。粘贴到已有同名文件的文件夹会整批失败并说清是哪个名字占着，不会静默覆盖；剪切在手机上是移动，复制保留修改时间和权限；剪贴板只在同一台手机内有效，剪切落地后自动清空，复制可以接着粘第二处。收藏与"同步这个文件夹"只在选中的是文件夹时出现。
- **鼠标也能当快捷键**：左、中、右与两个侧键（X1/X2）都可以绑到任意命令，同一个键还能各绑一个"单击"和一个"长按"；只在 GameScrcpy 自己的窗口有焦点时生效，键位方案已经用掉的鼠标键仍然归方案。**右键可以单独绑定**——绑上以后原来"右键打开扩展菜单"自动让位，不会互相吞；只有左键必须带 Ctrl/Alt/Win，因为裸左键就是点画面。按久一点算长按，按着拖开就不算。快捷键页每行显示成键帽（`鼠标 4`、`鼠标 4 · 长按`），改绑时直接按鼠标键即可。
- **投屏时熄屏、双击亮屏**：视频页新增两项。打开“投屏时关闭手机屏幕”，画面一到手机就黑屏，画面照常传输，省电也降温；双击投屏画面切换熄屏与亮屏，唤醒后显示的是系统锁屏，在手机上输入密码或刷脸即可解锁。双击的位置可限定为画面内（默认）、只在黑边、必须按住 Ctrl，或干脆关掉，方便避开游戏里的双击操作。熄屏、亮屏在网格窗口里同样可用。
- **文件管理有了收藏夹**：右上角"更多"菜单可以把当前文件夹加入收藏，也可以打开收藏夹逐条跳转或删除；打开"顶部常驻收藏区"后，文件列表上方会一直有一条收藏条，点一下就进。每台手机各记各的。
- **文件管理回到上次的文件夹**：默认记住上次所在的目录，下次打开直接进去；如果那个文件夹已经在手机上删掉了，会向上找到最近的还存在的目录并提示一句，而不是丢一个报错。这两项都能在"更多"菜单里关掉。
- **文件管理有了标签页**：文件页多出一条标签，`+` 新建、点标签上的 `x` 或中键关闭，`Ctrl+T` / `Ctrl+W` / `Ctrl+Tab` 也能用。标签跟着浏览的目录走，切回去就是原来的文件夹；关掉最后一个标签会回到手机存储的根目录。最多 12 个，每台手机各记各的，关掉程序再开还在。
- **文件页可以分栏**：右上角"更多"菜单里打开"分栏"，同一台手机左右（或上下）并排显示两个窗格，各自有标签、目录和多选，往里拷文件时不用来回切目录。中间的分隔条可以拖，双击回到中间，左右各不会小于四分之一；在哪一栏点过，`Ctrl+T/W/Tab` 就作用在哪一栏。分栏开关、方向和比例都会记住。**在两栏之间搬文件走手机内部**：选中之后右键有"复制到另一栏""移到另一栏"，两栏是同一台手机，文件直接在这台手机上复制或移动，不下载到电脑再传回去，几百兆的视频也不用等两遍；两栏正好在同一个文件夹时这两项不出现，"移到"落地后来源那栏会自己刷新。
- **直接进手机的 Android/data**：右上角"更多"菜单最上面多了四个去处——手机存储、`Android/data`、`Android/obb`、下载。这三个目录由系统替应用保管，手机自带的文件管理器常常打不开，而 GameScrcpy 走的是调试通道，通常可以直接看、直接拷。少数系统连调试通道也挡着，这时列表上方会说清楚原因，并建议改用手机自带的文件管理器。结论按手机、按目录分别记，不会把一台手机的结论套到另一台上。
- **投屏窗口记住上次的位置和大小**：每个窗口按手机分别记住，关掉再开（或重连）回到原来的屏幕位置与尺寸；如果上次是最大化，下次也最大化。挪到已经不存在的副屏时回到主屏居中，不会开在看不见的地方。
- **文件夹同步**：左侧导航多了“同步”页。一组同步把电脑上的一个文件夹和手机上的一个文件夹连起来，两边的改动都会同步过去：新文件拷过去、改过的覆盖旧的；删掉的文件不是直接消失，而是挪进文件夹里的 `.gamescrcpy-sync/trash/<日期>`，误删还能捞回来。两边同时改同一个文件时两份都留着——手机那份另存为 `xxx.sync-conflict-remote-<时间>.xxx`，不会静默丢掉一边。同步按组排队，一次只跑一组，可以中途停下；跑完留下报告，逐条写明每个文件是上传、下载、跳过还是被别的程序占着。跑过的组能翻历史，报表上方的“以前的运行”直接切到更早那次。文件页的“更多”菜单里也能直接对当前目录点“同步这个文件夹”，不用先跳到同步页。右上角的同步选项可以改每组保留几份报告、文件被占用时重试几次、隔离区留几天（默认一直留着，不自动删；设了天数以后，电脑和手机两侧过期的那几天会一起清掉，报告里写明清掉了几个）。投屏窗口右下角的状态胶囊多了一个同步按钮，点一下就把这台手机的所有组跑一遍。

### 修复

- **投屏窗口这次真的回到上次的位置和大小**：上一版虽然把位置写进了设置，但画面一到就按比例把窗口重排成屏幕的 85%，刚恢复的尺寸当场被冲掉，随后存回去的也是被改过的尺寸；加上关窗时那次保存常常还压在 300 毫秒的防抖里没落盘。现在恢复过位置的窗口，首帧只记下画面比例、不再改尺寸（手机转屏这种真的比例变化照常自适应），关窗则在窗口销毁前直接写盘——关窗、断连、退出、从网格拆出都走同一条路径，不再依赖某一支关闭分支。
- **双击投屏画面现在真的会亮屏**：以前电脑按自己记住的开关状态去发"开屏"或"关屏"——手机自己睡下去以后，电脑还以为它亮着，于是发的又是"关屏"，双击看上去毫无反应。现在改成发一条"翻转"，由手机按自己真实的电源状态决定亮还是灭；唤醒先注入一次 `KEYCODE_WAKEUP`，因为只改显示电源模式在待机（DOZE）状态下顶不过系统策略。顺手把"投屏后自动熄屏"改成默认打开（每台设备都可以在设置里关掉），所以新装或没动过设置的手机，画面一到就会黑屏省电。
- **删掉的文件不会再自己回来**：以前把文件从电脑上删掉再同步，它会从手机被重新拉回来；更糟的是第一次同步的记录（基线）如果没写进磁盘，下一次会把整台手机当新文件重下。两个原因都修了：删除现在按正确方向传播——电脑上删的，手机那份挪进手机上的 `.gamescrcpy-sync/trash/<日期>`；手机上删的，电脑那份挪进本机的同一个隔离区（以前这两个方向写反了，会去挪一个已经不存在的文件而失败）；基线的首次写入会自动建好 `folder-sync` 目录，不再静默丢失。选择“直接删除”时同样按这个方向执行，“只报告”则什么也不删。
- **右键绑快捷键时说得更清楚**：只有左键本身要用来点画面，所以必须带上 Ctrl、Alt 或 Win 才能绑；右键不再受这个限制。拒绝时提示现在直接说这句话，而不是一句笼统的“不能绑定这个组合”。中键、X1、X2 不受限制，带 Shift 不算。
- **扩展节点偶尔被判“太慢”**：节点调自己的存储（`store_get`/`store_set`）时，等待写盘的时间以前也算在节点头上，盘慢或有杀毒软件占着文件时就会报“节点用了 704 毫秒”，哪怕节点本身什么也没算；现在这部分等待归 GameScrcpy 自己，不再算进节点的 100 毫秒预算。另外，宿主的等待以前也是 100 毫秒，比看门狗杀进程的 2 秒还短，答案稍微晚到就被当成“没回答”而丢掉；现在宿主会等到看门狗动手为止，节点真超预算时报的是它自己用了多久，而不是“没有回答”。

### 说明

- **路径一律从选择器里挑，不再手打**：电脑上的路径用系统的文件夹/文件对话框（录像位置、比较程序），手机上的路径用手机文件夹浏览器（拖入落点、同步组的远端文件夹），输入框只能看不能改。手打错一个字符的代价太高——错误往往要到复制开始、或者比较程序起不来的时候才暴露。
- 编译需要 **Qt 6.10 及以上**（`find_package(Qt6 6.10 …)`），6.9 及更早的 Qt 编不过。
- 旧的键位配置原样可用：同一个 `shortcuts` 存储里，键盘还是 `Ctrl+Shift+K` 这种写法，鼠标是 `Mouse:Back::click`。

## [2.2.1] - 2026-11-17

2.2.1 修了一批问题：方案可以改名，任务可以删除、运行记录可以清除，扩展页卡片的间距恢复正常，录像的声音与画面对齐，触控盒与 AOA 的控制窗口键鼠和转屏更顺，打开设置不再偶尔闪退，界面上常驻的说明小字也精简了。手机上的服务端随之更新（2.2.1，声音采集），伴侣 App 没有变化。

### 修复

- **方案改名**：方案卡片的菜单里选“重命名”、双击方案名，或者在键位编辑器的菜单里改；开着的编辑器跟着显示新名字。
- **扩展页**：两张卡片并排时中间不再空出一大块；每行卡片只按这一行里最高的那张排；卡片署名先写“为 GameScrcpy … 编写”。
- **录像音画同步**：导出 MP4 时声音按一条连续的时钟排在画面上，中途没声音的地方补静音，声音晚开始时从开头补静音，完全重叠的声音包丢掉，中途重连后的第二段声音不再把声音截断；手机端先把每 20 毫秒的声音读出来再等编码器，编码器忙时不再丢声音。
- **控制窗口**（没有画面，扩展提供的触控盒、AOA）：视角放开时按住 WASD 再动鼠标，按键不再失灵（鼠标移动按手机的触控频率合并后再发）；伴侣 App 报告手机转屏时窗口跟着转，竖屏转横屏不再卡住一块；视角锁定时手机光标停在角落，解锁后回到电脑鼠标所在的位置，回来之前的点击先排队。
- **扩展面板**：在输入框里打完字直接点按钮，按钮收到的就是刚打的内容（以前要先按回车或点一下别处，否则 ESP32 触控盒改名会报“名称要有 1～32 个字节”，保存 Wi‑Fi 时密码是空的）；什么也不显示的部分不再占位置。
- **打开设置时闪退**：偶尔一打开设置就闪退——Qt 6.10 的增量垃圾回收在页面创建到一半时回收了新对象的属性存储。现在每次垃圾回收一口气做完。
- **扩展被误关**：Windows 重启或注销时会结束扩展的进程，以前被算成“一分钟内停了三次”、把扩展关掉（例如手感样例）；现在不算崩溃、不重启，也不关掉。之前因此被关掉的扩展，到扩展页重新打开即可。
- **任务**：任务卡片有了“更多”菜单（也可以右键），能打开文件夹、复制示例任务和删除任务；“最近运行”可以一键清除。
- **触控盒**：设备页上的触控盒不再显示“正被 ESP32 触控盒使用”（那是它自己的扩展）。

### 界面

- 删去一大批常驻的说明小字（安装对话框、设置、工作台、AI 小助手、设备页、蓝图、投屏窗口、键位编辑器，第二轮又精简了任务页、设置里的滑块、快捷键、无线配对、键位属性与附加功能、AI 模型选择、录像与几个对话框）：细节放到旁边的 ⓘ 里，或者只在用得上时出现。

### English summary

- **Fixes**: profiles can be renamed from the card's menu, by double-clicking the name and in the key mapping editor. Two extension cards side by side no longer stand far apart, and each row is as tall as its own tallest card. Recordings keep sound and picture together: the MP4 sound track runs on one continuous clock, silence fills gaps and a late start, a second audio session no longer cuts the sound off, and the phone no longer drops sound while the encoder is busy. In the Control window of a touch box or AOA the keys keep working while the mouse moves with the camera released (mouse motion is merged at the phone's touch rate), the window turns with the rotation the companion reports, and the phone's pointer parks while the camera is locked and comes back under the computer's pointer, with clicks held until it is there. A click in an extension panel carries the text just typed into a field. Opening Settings no longer crashes now and then (Qt 6.10's incremental garbage collector freed the property storage of objects still being created; each collection now runs to the end). Extensions are no longer turned off when Windows ends their process at a restart or sign-out; one turned off that way can be switched on again on the Extensions page. Task cards have a menu (also on a right click) to open the folder, copy an example task or delete a task, and Recent runs can be cleared. A touch box on the Devices page is no longer shown as in use by its own extension.
- **Interface**: many standing explanations are gone, in a second pass also on the Tasks page, the settings sliders, shortcuts, wireless pairing, key properties and add-ons, the AI model picker, recordings and several dialogs; the details sit behind info buttons or appear only when they apply.

The server on the phone is updated (2.2.1, sound capture); the companion app is unchanged.

## [2.2.0] - 2026-11-15

2.2 让投屏更快、更稳：手机端在 120 帧时改用块模式给编码器送画面，整条链路的线程优先级、WiFi 直连与电脑端显示都重新调过；手机插网线时也能一键改走网络；可以自己设触控发送频率；AI 小助手按模型给出强度与上下文选项。手机上的服务端随之更新（2.2.0），伴侣 App 没有变化。

### 投屏延迟与流畅

- **手机端**：120 帧时改用 MediaCodec 的块模式把画面交给编码器（帧率上限或屏幕最快档高于 100 帧时自动使用），不再经安卓输入面每 10 毫秒成对送帧。Redmi K80 在和平精英里实测，采集到编码输出约 18 毫秒（原来约 22 毫秒），画面到达电脑也更均匀，游戏自己的帧率不受影响。编码、发送、接收与触控线程用视频优先级，声音用音频优先级，游戏忙时不会被挤到后面。所有编码器都要求低延迟，关键帧只在需要时才出（录像每 10 秒要一个）。
- **触控**：触控时间提前 5 毫秒交给手机，配合安卓的触控重采样，手指位置更新得更早。
- **WiFi 直连**：只唤醒有活要干的线程，触控在排队的那个线程上当场发出；大包先发完所有数据片、各组交错发送，校验数据用乘法表算；两端都把视频标成 CS5，电脑在投屏时让无线网卡保持媒体流模式并开启 HighQoS；丢包后按往返时间重新要关键帧（至少 100 毫秒，翻倍到 500 毫秒为止）。
- **电脑端**：画面在渲染线程上取出就画，不经过界面线程；刷新率低于 100 Hz 的屏幕只排一帧；控制链路卡住时只合并手指移动，不再晚到地逐条重放；看不见的界面停掉计时器与动画；更多界面代码编译成 C++；启动时能晚做的事等主窗口第一帧之后再做。
- **F4 诊断**：画面一行写明每秒收到、绘制、绘制前就被替换、被 Windows 丢掉的帧；新增每段输入延迟花在哪里、显卡画一帧要多久、等关键帧的停顿次数。

### 连接

- **通过网络连接**（实验性）：手机插着网线、没有 Wi‑Fi 时用不了无线调试。现在先用数据线连上，在手机卡片的“更多”里选“通过网络连接”，再拔掉数据线、让手机连上同一个网络（网线或 Wi‑Fi），GameScrcpy 会在这台电脑所在的网络里找到这台手机并连上，之后留在“最近连接”里。手机重启后要再用数据线点一次。Android 11 以前的手机也能这样用。
- **“自动”连接方式**改为按手机怎么连着来选：无线调试或网络调试连着的走 WiFi 直连，数据线连着的走 adb 隧道。WiFi 直连不通时直接报错，不再悄悄改走隧道。

### 输入

- 新设置“触控发送频率”（设置 › 输入与键位 › 触控，每台手机可以单独设）：默认自动，为手机屏幕刷新率的两倍（120 Hz 时每秒 240 次）；可以手动设为每秒 60～1000 次，改了立即生效。调高能让每次移动早一点到手机，但手机要多花些算力。

### AI 小助手

- 强度和上下文按模型给出：Claude 4.6 及以后（含 Claude 5 系列）的强度可以选到“超高”“最高”（按型号），用新的自适应思考与 `output_config.effort`（Claude 4.7 起服务端不再接受思考预算）；本来就有百万上下文的模型显示“长上下文：100 万 token，一直开着”。GPT 的强度按型号给出（5.2 起有“超高”，5.6 起有“最高”，GPT-5.1 起不再给“最低”）。DeepSeek V4（deepseek-flash、deepseek-v4-pro）有深度思考开关和低、高、最高三档强度，思考时调用工具不再报 400。经 OpenAI 兼容服务使用 Claude 或 Gemini 时可以选低、中、高。

### 扩展

- 扩展点 `native` 升到 2.1：AI 服务的模型能力多了 `xhigh`、`max` 两档强度与 `topEffortsThink`、`millionContext` 两项。按 2.0 写的扩展照常能用。

### English summary

- **Faster, steadier mirroring**: above 100 fps the phone hands frames to the encoder through MediaCodec's block model (capture to encoder output about 18 ms instead of 22 ms on a Redmi K80 in a game, with steadier arrival); the encoder, sending, receiving and touch threads run at video priority; every encoder is asked for low latency and key frames come on request; touches lead the clock by 5 ms. WiFi direct wakes only the thread with work, sends data shards first and interleaved, marks video CS5 and keeps the PC's WLAN in media streaming mode. The PC takes and draws frames on the render thread, queues one frame on screens below 100 Hz, merges touch moves when the control link stalls and stops hidden interface timers. F4 shows frames dropped by Windows, where each input millisecond goes, the GPU draw time and pauses for a key frame.
- **Connections**: Connect over the network (experimental) turns on network debugging for a phone on USB and finds it again on the network after it is unplugged, for phones on a network cable without Wi-Fi. Automatic now picks WiFi direct for phones on wireless or network debugging and the adb tunnel for USB, and reports an error instead of falling back.
- **Input**: a per-phone Touch send rate setting, automatic (twice the refresh rate) by default, 60 to 1000 a second.
- **AI assistant**: effort and context options follow the model: Claude 4.6 and later up to extra high and max with adaptive thinking and `output_config.effort`; GPT levels by version; DeepSeek V4 with a thinking switch and low, high and max, and tool calls work while it thinks; Claude and Gemini through OpenAI-compatible services offer low, medium and high.
- **Extensions**: the `native` extension point is 2.1; AI providers' model traits gained `xhigh`, `max`, `topEffortsThink` and `millionContext`. Extensions written for 2.0 keep working.

## [2.1.1] - 2026-11-13

2.1.1 只修了一处：没有画面的“控制”窗口里手机光标会和鼠标错开。手机上的服务端和伴侣 App 没有变化。

### 修复

- 没有画面的“控制”窗口（扩展提供的触控盒、AOA）里，鼠标移出窗口再从别处移回来，手机上的光标留在原地，两边的位置就对不上了；现在移回来时手机光标跟到鼠标所在的位置。鼠标在画面外的黑边里移动、切到别的窗口再回来、视角锁定结束后，也都会跟上。

### English summary

Fixed: in the Control window without a picture (touch boxes from extensions, AOA), the phone's pointer no longer stays behind when the mouse leaves the window and comes back somewhere else; it also catches up after the mouse moved through the letterbox, after another window was in front and after the camera lock.

## [2.1.0] - 2026-11-13

2.1 把扩展平台做到第三版：扩展可以带来设备、连接手机的方式、画面与声音、朗读与语音命令、界面语言、AI 模型服务和格式转换，安装与更新也更安全。ESP32 触控盒搬出主程序，成为社区扩展；手机上的伴侣 App 重做。

### 扩展平台第三版

- **设备与连接**：扩展可以在设备页加设备（例如触控盒），有自己的卡片、操作、带进度的长任务和面板；可以提供连接手机的新方式；可以提供画面与声音的来源，像采集卡一样给手机当画面。
- **画面与声音**：投屏窗口“更多”里的“发送到 …”把画面和声音送给扩展（例如虚拟摄像头）；扩展可以把录像导出成别的格式；扩展的原生代码可以逐帧读取投屏画面并在上面标注，每台手机分别开关；逻辑可以用 `media.frames` 取得画面的帧。
- **朗读与语音命令**：逻辑可以用 `speech.say` 朗读、用 `speech.listen` 听语音命令，默认用 Windows 自带的语音，扩展可以提供别的引擎。“设置 › 音频”多了“朗读与语音命令”。
- **界面语言**：语言包扩展添加界面语言，还可以带上帮助的译文。
- **AI 模型服务**：扩展可以提供模型服务，在“设置 › AI”里选用，小助手与 `ai.ask` 都用它。
- **识别引擎**：扩展可以给逻辑提供识别文字、物体或画面内容的引擎。
- **导入与导出**：转换器扩展把别的格式导入成方案，把方案、任务和录像导出成别的格式。
- **逻辑能做的更多**：经 GameScrcpy 发 https 请求、用 WebSocket（扩展的逻辑只能访问清单里写明的网站）；打开或保存用户选的文件、使用用户选的文件夹；在 127.0.0.1 上接受本机其他程序的连接（扩展详情里可以关掉）。
- **程序事件**：逻辑和原生扩展可以用 `events.on` 收听 GameScrcpy 自己的事件：手机连上与断开、投屏开始与结束、套用方案、前台应用变化、屏幕旋转、录像开始与结束、窗口焦点、扩展打开与关闭、设置改动。扩展的逻辑要收听别的手机或整个程序的事件，需要新权限“知道所有手机与窗口的动静”（`events.app`）。
- **更多位置**：扩展的面板可以放进设置、它自己的设置窗口、投屏窗口的工具栏、卡片的“更多”菜单和托盘菜单；扩展可以带帮助文章（帮助里的“扩展”一组）和功能引导；扩展原生代码里的输入设备（自制手柄、踏板等）可以在键位里使用；扩展之间可以互相调用、收听彼此的事件；硬件由扩展、逻辑和程序自己轮流使用，不再互相抢串口。
- **安全地安装**：扩展包可以签名，安装框和扩展卡片写明签名状态：第一次见到的公钥只说明用哪个公钥签了名，以前装过、记住了的公钥才显示“已验证的发布者”；签名不符、换了公钥或从有签名变成没签名的包都不予安装。网页上的 `gamescrcpy://` 链接可以下载扩展包，核对 SHA-256 后打开安装框，便携版在“设置 › 通用 › 扩展链接”里注册；受限的原生扩展在没有任何权限的独立进程（AppContainer）里运行；一个扩展可以为 x64 和 arm64 各带一个 DLL。
- **健康与诊断**：扩展卡片写明最近 7 天停止的次数和被自动关闭的原因，详情里有健康记录；扩展列表与 gs-exthost 的崩溃报告进诊断包。
- **更新检查**：扩展可以写明更新列表。在“设置 › 通用 › 更新”打开“检查扩展更新”后，每天启动时最多查一次（默认关闭，不会发送你装了哪些扩展），扩展页也可以随时“检查更新”。只有你点“更新”才会下载，大小、SHA-256 和签名都要对得上，再打开安装框，列出新版本多了或少了哪些权限与依赖；新版本要的权限比以前多时，更新后先保持关闭，等你重新打开。
- **原生接口第 2 版**：DLL 导出 `gs_ext_main`，可以提供带进度、日志和结果的长任务（逻辑里写 `ext.<扩展>.<任务>({ ... })`，蓝图里是一个带“进度”“完成”“失败”出口的块），给自己扩展的逻辑发事件（`events.on`），读取自己扩展的设置并在改动时得到通知，经 GameScrcpy 使用用户允许的设备。结构体都带着自己的大小，用旧一些或新一些的头文件编译的 DLL 都能加载。
- **给扩展作者**：`gs ext` 命令不开 GameScrcpy、不连手机就能测试扩展、运行它的命令、新建扩展；`gs ext keygen` 与 `gs pack --sign` 给扩展包签名；新的扩展作者指南和几个示例，示例在安装目录的 `sdk\samples` 里。

### ESP32 触控盒改为社区扩展

- ESP32 触控盒搬出主程序，成为社区扩展 `community.esp32`，在单独的项目“[GameScrcpy-ESP32](https://github.com/NuoRan/GameScrcpy-ESP32)”里发布，固件、刷写和协议都在那里。电脑和板子之间新增低功耗蓝牙连接（固件 1.1，实验性，还没有在真板子上核对过）。
- GameScrcpy 本身不再驱动任何板子，也不再附带 ESP32 的固件；触控盒都来自扩展。装上扩展后，板子以触控盒的身份出现在设备页，也可以和采集卡配对。
- 帮助里的 ESP32 文章换成通用的“触控盒”。

### 伴侣 App 2.1

- 重新设计：首页、功能、电脑、权限、关于五页，深浅色跟随手机，连上电脑后用电脑的强调色；通知里写着连着哪台电脑、连了多久。
- 手机上的光标、键位提示、电脑键盘输入和自动连接四个开关，在手机和电脑上都能改，两边同步；没连电脑时改的，连上后再发过去。键位提示的不透明度两边都能调。
- 光标可以选大小与样式，打字时的提示条可以放在底部或顶部。
- “电脑”页列出连过的电脑，可以马上重连，也可以删除。
- 旧版伴侣照旧能用，只是不同步开关。

### 扩展与界面

- 不再内置任何扩展：CRT 扫描线与石板主题改为示例，和 PC 时钟示例一起放在安装目录的 `sdk\samples` 里，需要时在扩展页“从文件安装”。
- 扩展与 GameScrcpy 的版本有了明文规范：扩展点按“主.次”定版本，程序提供的版本表只有一份。GameScrcpy 更新后第一次启动时，如果开着、却因为版本原因打不开的扩展，会弹一次提示列出它们，可以“检查更新”或“打开扩展页”；安装框对与这个 GameScrcpy 不兼容的包写明原因、不安装；扩展卡片写“为旧版 GameScrcpy 制作”或“需要更新版的 GameScrcpy”。
- 扩展的清单可以用 `gamescrcpy` 写明作者照着写的 GameScrcpy 版本（如 `"gamescrcpy": "2.1"`），卡片、详情、安装框与升级后的提示据此写“为 GameScrcpy 2.1 编写”；没写的按 `requires` 推算，兼容与否仍由 `requires` 决定，写着旧版本但兼容的扩展照常用、不提示。`gs ext init` 与“导出为扩展”写当前版本的主.次，`gs validate` 与 `gs pack` 对没写的只给 `gamescrcpy-missing` 警告。
- 帮助菜单与帮助页加了“赞助…”，弹出赞助对话框，可以去爱发电赞助。
- 帮助新增三篇：“GameScrcpy 伴侣”“扩展”“扩展带来的功能”。
- 手感样例移出仓库。

### AI

- 设置里的“模型”一栏改成下拉框加“获取”按钮；选好模型后，下面只列出这个模型支持的深度思考、思考强度和长上下文（100 万 token）选项。每个模型服务各自记住这些选项。
- 小助手输入框左下角可以给当前这段对话换模型、开关深度思考、调强度和长上下文，跟着对话一起保存；“设为默认”写回设置，新对话用设置里的默认值。
- 所有对话都保留在电脑上。“最近对话”菜单列出最新 20 段，“查看全部…”在单独的窗口里列出全部。
- 气泡和小助手卡片打开、收起时有动画；开启“减少动态效果”时只淡入淡出。

### 修复

- 没有打开投屏窗口时，从方案页“编辑逻辑…”打开较大的方案会卡死并占满内存（Qt 6.10.1 的问题，已绕开）。
- ESP32 触控盒闲置几分钟后会话断开、第一下触控失败（随社区扩展修复）：盒子不出声时会重新询问，必要时切回握手波特率再升回高速。
- 扩展的新版本要的权限比以前多、等你重新打开时，扩展卡片误写“需要的扩展没有安装”；现在写“重新打开，同意新的要求”。
- 扩展包里名为 `con .txt`（设备名后面跟空格）、`CONIN$`、`CONOUT$` 这类 Windows 设备名的文件现在也会被拒绝；从手机复制到电脑的这类文件，名字前面会加上 `_`。

### 不兼容的变化

- 原生扩展接口升到第 2 版：按第 1 版编译、只导出 `gs_ext_entry` 的 DLL 不再加载，要用新的 `sdk/include/gamescrcpy_ext.h` 重新编译，导出 `gs_ext_main`。
- 扩展点 `native` 升到 2.0：原生扩展的清单写 `"native": "^2.0"`；为 2.0 写的原生扩展在 2.1 里不打开，显示“为旧版 GameScrcpy 制作”。
- 内置的 ESP32 触控盒没有了，2.0 的 ESP32 设置也不迁移：选着 ESP32 触控方式的手机改回普通的触控方式，采集卡上选的 ESP32 触控改为不触控，`esp32.*` 设置被丢弃。装上社区扩展 `community.esp32` 后，要重新给手机选触控方式，并在扩展里重新设置一次板子的 Wi-Fi。
- 不再内置任何扩展：CRT 扫描线与石板主题改为 `sdk\samples` 里的示例，id 也从 `gamescrcpy.*` 改成了 `example.*`。正在用石板主题的回到默认主题，装上示例后要在“设置 › 外观 › 配色主题”里重新选；CRT 扫描线装上示例、打开后照常可用，但原来调过的参数接不上。
- 扩展清单里 `files.paths` 权限的固定路径 `paths` 不再给扩展任何访问，只得到警告 `permission-paths-fixed`；改用 `folders` 写明每个文件夹的用途，逻辑用 `files.folder(name)` 打开，真实的文件夹由用户第一次使用时选定。
- 设置 `general.language` 改为存语言代码（文字），不再只有 `system`、`zh_CN`、`en` 三个选项，也可以是语言包添加的语言（如 `ja`）。选了语言包的语言后再用 2.0 打开，2.0 不认这个值，界面回到跟随 Windows。

### English summary

GameScrcpy 2.1 brings the third version of the extension platform. Extensions can add devices such as touch boxes to the Devices page, new ways to connect phones, picture and sound sources, places to send the picture and sound, recording exporters and picture readers; reading aloud and voice commands for logic, with Windows speech built in; interface languages with translated help; AI model services; recognition engines; and converters that import and export other formats. Logic can make https requests, use WebSockets, open the files and folders the user picks, answer programs on this computer, take frames of the mirrored picture and hear GameScrcpy's own events with `events.on`. Native extension interface 2 adds jobs with progress (one block in blueprints), events, settings and the devices the user allows. Packages can be signed: GameScrcpy remembers each extension's publisher key and calls it a verified publisher once the key is known from an earlier install; `gamescrcpy://` links download a package, check its SHA-256 and open the install dialog; restricted native DLLs run in an AppContainer without rights; extensions report their health, bring their own help and tours, and offer newer versions from their update lists, installed only when you choose Update. Each extension names the interface versions it was built against, and GameScrcpy says when one was made for an older GameScrcpy; each extension can also say which GameScrcpy version it was written for (`"gamescrcpy": "2.1"`), which its card, its details and the install dialog show, worked out from `requires` when the field is missing, and a compatible one written for an older version keeps working; the first start after an update lists the extensions you had turned on that no longer open, with Check for updates and Open Extensions, and the install dialog refuses packages that do not fit this GameScrcpy and says why. The ESP32 touch box moved out of GameScrcpy into the community extension `community.esp32`, published in its own project [GameScrcpy-ESP32](https://github.com/NuoRan/GameScrcpy-ESP32), which adds Bluetooth LE between the computer and the board (experimental, not yet checked on a real board). The companion app 2.1 is redesigned, and its switches sync both ways between the phone and the computer. No extension is built in any more: the CRT scanlines and the slate theme are samples in `sdk\samples`, next to the PC clock and new examples for extension authors. AI settings pick the model from a drop-down with per-model thinking options, every conversation is kept, and Help offers a Sponsor dialog. Fixed: the logic editor no longer freezes on larger profiles; an ESP32 box no longer drops its session after a few idle minutes (in the community extension); an extension waiting for consent no longer claims that it needs a missing extension; Windows device names such as `con .txt` are refused in packages and get a leading `_` when copied from the phone. Breaking: native extensions must be rebuilt for interface version 2 (`gs_ext_main`) and write `"native": "^2.0"`; those made for 2.0 show as made for an older GameScrcpy; the built-in ESP32 touch box is gone and its 2.0 settings are not carried over, so after installing `community.esp32` you choose the touch method again and set up the board's Wi-Fi again; the samples use `example.*` ids, so the slate theme falls back to the default theme until you install and choose it again, and the CRT scanlines start from their default values; the fixed `paths` of `files.paths` give nothing and `folders` replaces them; `general.language` holds a language tag as text, and 2.0 falls back to following Windows when it finds a language pack's tag there.

## [2.0.0] - 2026-11-10

GameScrcpy 2.0 是一次完全重写：电脑端程序、手机端服务、通信协议和伴侣应用都是新的。

### 投屏与连接

- 新的投屏链路：显卡硬件解码，解码出的画面直接交给界面显示；支持 H.264、H.265、AV1，带宽不够时先降分辨率、再降帧率。
- 声音（Android 11 及以上）。
- USB、无线调试（配对码或二维码）与 WiFi 直连三种连接；WiFi 直连用 UDP 加纠错传画面，断线后自动续上。
- 多台手机：独立窗口或宫格，同步操作，对选中的手机一起打开应用、安装 APK、发送文件、运行任务。
- 录像：录下画面、声音和操作，导出 MP4，可以用来回放测试逻辑。
- 手机文件管理、应用管理、状态浮层，把应用开在单独的虚拟屏幕上；测真实延迟。
- 手机伴侣应用：手机上的光标与键位提示、输入法、扫码连接。

### 键位映射

- 在投屏窗口里直接编辑键位，随时试玩；撤销重做、对齐、冲突检查。
- 组件库：点击、按住、长按、连发、滑动、双指缩放、WASD 轮盘、右键行走、视角、自由视角、技能、方向轮盘、多点同按、动作轮盘、临时光标、手柄摇杆、手柄视角。
- 按游戏自动切换方案，每台手机记住自己的选择。
- 手柄（Xbox、PlayStation、Switch Pro）驱动键位。

### 蓝图与脚本

- 蓝图与 TypeScript 是同一份逻辑，两边随时切换；每个键位一个文件，默认动作可见可删；函数库。
- 识图找色、Windows OCR 文字识别、定时任务。
- 断点、单步、实时数值；用录像回放测试。
- 命令行工具 `gs`：新建、类型检查、回放测试；脚本接口文档。

### AI

- 内置 AI 小助手（接你自己的 OpenAI 或 Anthropic 兼容接口），能读当前窗口的内容、调用工具、展示思考过程。
- 本地 MCP 服务，供 Claude、Cursor 等 AI 工具操作方案、蓝图、测试与录像。

### 触控方式与硬件

- ESP32 触控盒：程序内刷写固件，S3、S2、P4 走 USB。
- 实验性（还没有在足够多的真机和硬件上验证）：AOA 触控、蓝牙 ESP32（经典 ESP32、C3、C6）、采集卡画面、手柄直通。

### 扩展

- 扩展包 `.gsext`（主题、画面滤镜、方案与补丁、逻辑扩展、原生 DLL 扩展）与整合包 `.gsbundle`；原生扩展在单独的低权限进程里运行，安装时做安全检查；可以一步步找出出问题的扩展。

### 界面

- 全新的深色优先界面，可选浅色主题与六种强调色；命令面板（Ctrl+K）、可自定义的快捷键。
- 内置图文帮助（F1）、九段新手引导；中文与英文界面。
- 安装包（默认只为当前用户安装）与便携版，都自带 adb 和运行库。

### 不兼容的变化

- 1.x 的键位方案不能导入，请在新的键位编辑器里重新摆放；常见游戏类型有现成的模板可以起步。
- 1.x 的脚本接口已经取消，2.0 的逻辑用新的 TypeScript 接口（见 `sdk/docs`）或蓝图来写。

### English summary

GameScrcpy 2.0 is a complete rewrite of the PC app, the phone server, the protocol and the companion app. Highlights: a zero-copy hardware-decoded mirroring pipeline with H.264, H.265 and AV1; audio; USB, wireless debugging and WiFi direct; several phones in windows or a grid; recording to MP4; an in-place key mapping editor with a large component library; blueprints that are the same thing as TypeScript, with vision, OCR, tasks and a debugger; a built-in AI assistant and a local MCP server; the ESP32 touch box with in-app flashing; `.gsext` extensions with sandboxed native extensions; a new dark-first interface with built-in help and guided tours; an installer and a portable build. Experimental: AOA touch, Bluetooth ESP32 boards, capture cards and gamepad passthrough. Profiles and scripts from 1.x cannot be imported.

## 1.x

1.x 的更新记录见 [v1.3.4 标签里的 CHANGELOG](https://github.com/NuoRan/GameScrcpy/blob/v1.3.4/CHANGELOG.md)。

[2.2.0]: https://github.com/NuoRan/GameScrcpy/releases/tag/v2.2.0
[2.1.1]: https://github.com/NuoRan/GameScrcpy/releases/tag/v2.1.1
[2.1.0]: https://github.com/NuoRan/GameScrcpy/releases/tag/v2.1.0
[2.0.0]: https://github.com/NuoRan/GameScrcpy/releases/tag/v2.0.0
