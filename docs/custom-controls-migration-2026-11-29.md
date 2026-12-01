# 自绘控件迁移检查点

用户确定的范围：撤掉原生滚动条的绘制拦截，逐步使用自己的控件；保留按钮、输入框等主题适配。没有授权本轮提交或发布。

## 已替换

- 标注列表、搜索结果、命令面板、标签组管理：`SumatraList`，不再创建 Windows LISTBOX。
- 模型选择、语言选择、设置分类：资源直接创建 `SumatraList`；模态和非模态对话框均先注册窗口类。
- 自绘列表自己存储条目、选择、顶部行和滚动范围，批量更新不关闭窗口可见性。双缓冲并逐行裁剪绘制，提供鼠标、滚轮、键盘和 MSAA 无障碍接口。
- 收藏夹树改用与目录相同的 `SumatraTocTree`，不再使用原生目录树。
- 独立字体选择器、AI 目录识别缩略图区：原本已有自绘内容，现在也自己存储滚动状态，使用自绘侧栏滚动条。
- 设置与页面调整工具的独立滚动条改为 `SumatraScrollbar`。既有 SetScrollInfo/GetScrollInfo 的 SB_CTL 调用通过 SBM 消息交给此自绘窗口处理，不会创建原生滚动条。完整跟踪位置支持超过 65535。
- 公共侧栏滚动条已删除读取原生滚动状态、直接操作原生树首行及监听原生绘制的分支；自绘内容发布自己的范围。

## 后续输入控件迁移（已完成）

- 字体、音色等下拉列表改用自己的 `SumatraList` 弹出窗口和统一主题边框，保留字体预览、条目数据和选择通知。删除原生 ComboLBox 绘制及滚动条拦截。
- 问问 AI、翻译、标注笔记等文本区域使用自己的滚动条和预留区域，通过编辑器公开接口滚动文本，保留文本编辑、选择及富文本布局。
- `ImeCustom.cpp` 在输入框内绘制预输入文字、下划线与光标，背景随主题变化。组字期间不写入正文，提交时只插入一次，取消恢复原有选择。删除原来的系统组字窗口颜色拦截。
- 实机微软五笔验证：`khlg` 预输入暖色背景、空格提交“中国”、继续组字后 Esc 取消、Ctrl+Z 撤销均正常。微软五笔仍负责候选词与候选面板。

## 仍待迁移或单独验收

- Explorer PDF 预览插件的滚动代码尚未改动，需单独验证 Shell 宿主兼容性。

文本编辑引擎仍使用 Windows Edit/RichEdit；自绘部分为滚动条与预输入显示，不是重新实现全部文本编辑器。以上清单不代表整套软件已完成视觉验收。

## 验证入口

- `SUMATRA_TEST_CUSTOM_LISTS=1`：类名与样式、5000 条更新、选择通知、键盘、滚轮、删除、四种主题、无障碍、真实资源对话框、自绘独立滚动条及 32 位跟踪位置。
- `SUMATRA_TEST_CUSTOM_TOC=1`：目录/收藏夹共用的自绘树回归。
- `SUMATRA_TEST_CUSTOM_LIST_UI=1`：隔离配置下打开真实设置窗口，核对分类切换和布局。
- 测试程序仍使用 `-render 1 -appdata <隔离目录>` 启动。日志位于 `out/custom-controls-test.log`、`out/custom-controls-tree.log`。

第一批测试程序：`out/dbg64/SumatraPDF-Plus-CustomControls.exe`。早期 `CustomLists.exe` 不包括后续字体选择器、缩略图区和独立滚动条迁移。

后续测试程序：`out/dbg64/SumatraPDF-Plus-CustomInput.exe`。

- `SUMATRA_TEST_CUSTOM_IME=1`：预输入未提交、取消、提交一次及撤销。
- `SUMATRA_TEST_DIALOG_LISTS=1`：自绘弹出列表、滚轮、提交、取消与动态条目刷新。
- `SUMATRA_TEST_AI_CHAT=1`：输入区滚动、富文本流式更新与 DPI 回归。
- 本轮最终回归日志：`out/final-CUSTOM_IME.log`、`out/final-DIALOG_LISTS.log`、`out/verify-CUSTOM_LISTS.log`、`out/final-CUSTOM_TOC.log`、`out/verify-AI_CHAT.log`、`out/verify-CANVAS_MODES.log`，均通过。
