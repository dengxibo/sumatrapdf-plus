# Free Text 专项实现与验收记录（2026-10-09）

## 交付状态

本轮是可测试的阶段成果，不能视为五项全部验收通过。

| 任务 | 状态 | 本轮结果及缺口 |
| --- | --- | --- |
| 浮动属性工具栏及同步 | 部分完成 | PDF/EPUB 共用字体、字号、字色、背景、边框、对齐入口，直接读写选中对象；缺完整属性 Undo/Redo 事务，与上游富文本样式支持仍有差距 |
| 字体选择器、重置按钮 | 实现完成，验收有限 | 原生及自绘字体按钮左对齐；重置图标、间距、按下/禁用状态修正；四主题查看通过，跨显示器及禁用态仍需专项人工验收 |
| Issue #103 | 部分完成 | 右键 Ask AI 改用与选择浮栏相同的命令；外部划词弹窗取消选区尚未复现、未修复，不应关闭 Issue |
| EPUB Free Text | 最小可靠方案已实现 | 复用现有持久化文本锚点；创建、双击编辑、保存重开、正文改字号后的锚定已实测；其他章节、旋转及跨 DPI 仍需验收 |
| 本地编辑及尺寸 | 核心缺陷已修复，验收有限 | 外框唯一尺寸来源，固定宽度换行，溢出编辑时垂直滚动；PDF 连续编辑保存尺寸稳定；EPUB 编辑/显示换行修正；PDF GDI/MuPDF 字体度量仍不是同一排版引擎 |

## 基线与上游

- 原分支 `main`，原 HEAD `2663dd8de`。有大量用户既有修改，未清理、覆盖或在 main 上提交。
- 保护检查点 `refs/checkpoints/free-text-20261009`：`a3b464d699122dc00bb8b65f62a0815c9282b799`。通过 `git stash create` + `update-ref` 建立，工作区及用户索引未被 stash/pop。
- `out/free-text-special/before.patch`、`before-status.txt` 保存原有差异/清单。检查点包含原有 tracked 工作内容；原有 untracked 文件未删除，也未打包进 Git 检查点。
- 实际 upstream 为 origin `https://github.com/sumatrapdfreader/sumatrapdf.git`，研究时 origin/master 为 `012d997f6`。
- 上游 `src/AnnotEditToolbar.cpp` 使用 VirtHost/Gfx/PlatformFont；本分支是旧 wingui/Wnd，不能直接搬入单个文件。因此适配其“选中对象为唯一状态源、紧凑属性行、附近定位”的设计，使用本分支原生 Wnd。
- 上游 `c410d0ecae586739bfade5a9cb9f3a787de80682` 增加粗斜体/下划线和字体支持；本地没有完整 /DS 富文本及配套字体实现，未放置无效的 B/I/U 激活按钮。
- 上游 `237f0494b97b5a23e63ef47d570c50b1df52a5df` 将一个批注手势合并为一条 MuPDF journal 操作。本地缺相应操作基础设施；本轮没有伪造属性 Undo，原生 EDIT 的文字 Undo 仍可使用。

## 根因及实现

### 尺寸和排版

旧实现同时使用批注矩形、编辑框最小尺寸、无约束文字测量与提交时的矩形合并。用户缩窄后，双击重新测量会再次扩宽。现在进入编辑、滚动、缩放及提交均以持久化矩形为准，取消无约束横向增长。编辑控件不带 ES_AUTOHSCROLL，长内容换行并按 caret 垂直滚动，提交不改变矩形。Esc 仅取消本次文字草稿。

编辑内容 inset 按边框和字号计算，去掉原生编辑框重复的一像素边距及额外左右 margin。边框属性变化也立即重设内容区域。

EPUB 原来显示用 GDI+ DrawString，编辑用 GDI EDIT，字距、glyph padding 不同。EPUB 改用相同整数字体高度和 GDI DT_EDITCONTROL 换行，按可见区域双缓冲并 AlphaBlend，保留透明度、颜色及四主题映射。实际中文/长英文样本的换行已一致。PDF 最终外观仍由 MuPDF 写入，不能宣称所有 Windows 字体的 GDI/MuPDF 字距严格一致。

### 浮动属性及生命周期

浮栏直接从 selectedAnnotation/selectedEbookAnnotation 取值，不维护第二套属性对象。修改后更新模型、侧栏控件、编辑字体与页面缓存。PDF/EPUB 草稿同步侧栏时加更新保护，Esc 恢复侧栏显示。

字体对话框及菜单回调核对 tab/对象身份，避免切换对象后修改新对象。删除、文档替换、关闭、选中对象变化均结束编辑。浮栏限制在 canvas 可见区域，窄窗口换行，无法避免遮挡输入时隐藏。编辑时 F6 进入浮栏，左右/Tab 切换入口，Enter/Space 打开，F6/Esc 返回编辑；鼠标操作要求在同一入口按下和松开。

### 连续保存引出的严重缺陷

实际测试发现两次原地增量保存可能产生损坏的 xref /Prev 链：旧 MuPDF 输入仍描述保存前的文件，第二次增量写覆盖了上一次新增部分。恢复上游的成功保存后 ReloadDocument 路径，并用页号+PDF object number 恢复选中对象。

重载中还暴露旧引擎批注指针残留于 pdfMarkupOverlays，WM_PAINT 访问已释放上下文。现在在控制器替换前结束编辑并清除借用的 overlay/选中指针。连续保存及重载已实测不再崩溃，文件可重新读取。

### 侧栏

字体按钮使用 BS_LEFT，Warm/暗色自绘路径共享 AnnotLeftAligned 标记及现有文字 inset。重置图标调整圆弧与箭头连接、线宽和光学位置，保留右侧 gutter；增加按下、捕获丢失、禁用处理，仅按下后在按钮内部松开才执行。

### EPUB 存储与锚定

复用本地已有 EbookAnnotations 层，不向 EPUB ZIP 写入 PDF 批注，也不使用仅屏幕坐标的临时覆盖。

存储为应用数据目录 `Annotations/<normalized-source-path-md5>.json`，便携测试实例位于 exe 同目录的 `Annotations`。现有格式 version=1，记录 sourcePath/sourceSize、章节、规范化源文字 start/end、exact/prefix/suffix、相对锚点 offsetX/Y、width/height、note、font/size/color/background/border/alignment。分页布局变化后重新解析文字锚点，再应用批注相对偏移及尺寸。正文改字号不修改锚点文字或 EPUB 原内容。移动/改名文件、修改 EPUB 源文本后的跨版本迁移不在本轮实现范围内。

工具栏、命令可用状态、拖拽创建和右键创建接入现有持久化模型；双击编辑不再被 PDF-only 判断提前拒绝。高亮/便笺等批注继续走原有侧栏。

## Issue #103 调查

已完整读取正文、两个演示视频、评论及 timeline，研究时仍 open，评论和关联事件为空。

1. 外部划词工具出现后选区和浮栏消失：当前 PDF 测试可拖选并显示浮栏，但未触发报告中的外部弹窗，因而没有证实根因。UIA GetText 使用独立 TextSelection，主窗口 WM_ACTIVATE 不清选区。拟加的无来源 mouse-up 保护本来就存在，复查后移除了重复代码。不能将此问题标记修复。
2. 浮栏 Ask AI 正常，右键只打开侧栏：右键菜单绑定 CmdOpenAskAi，浮栏绑定 CmdAnalyzeSelectionWithDoubao。右键已统一为后者；全局“打开 AI”命令保持原行为。未实际发送网络请求，需用测试配置验收完整问答。

研究材料在 `out/free-text-special/issue-103.json`、comments/timeline JSON 和两个视频/截图中。

## 构建与自动检查

修改的 C++/头文件已 clang-format。完整程序使用隔离输出，避免覆盖正在运行的用户程序：

```powershell
bun ./cmd/build.ts --out-dir out/free-text-special/app
out/free-text-special/app/test_util.exe
python tools/test_free_text_artifacts.py --pdf-before out/free-text-qa/inline-test.pdf --pdf-after out/free-text-special/repeated-save.pdf --expected-suffix "first second third" --ebook-sidecar out/free-text-special/app/Annotations/1c04ae92ecbe5c7601a9f30ebc4b6d29.json
```

保存产物检查要求 pypdf，检测批注 object identity、固定 Rect、提交文字、xref /Prev 无环及合法偏移，以及 EPUB 锚点/文字/样式字段。测试输出与早期损坏 PDF 分别验证成功和失败路径。它不替代 GUI 测试，也不覆盖 Issue #103。

## GUI 验收记录及待测步骤

已实际操作本轮独立程序，使用测试副本，未修改用户原 PDF/EPUB。

| 场景 | 结果 |
| --- | --- |
| PDF 多行中文/英文、Esc、Ctrl+Enter、缩窄外框后反复双击 | 已实测，外框保持固定 |
| PDF 同一会话反复保存、重载恢复选中、持久化内容/Rect | 已实测，结构检查通过 |
| EPUB 新建输入、关闭保存、重开恢复、正文 A+ 重排 | 已实测，文字锚定恢复，TOC 保留 |
| EPUB 已有对象双击、字号浮栏→侧栏、侧栏→浮栏、重置 | 已实测 |
| EPUB 显示/编辑中文及长英文换行 | GDI 修正后已实测一致，无横向增长 |
| Warm/White/Dracula/Dark 下侧栏字体、浮栏、重置可读性 | 已查看，White 左对齐修正后验证 |
| 编辑草稿实时同步、取消、浮栏 F6/Tab、边框实时 inset | 最新版本需复核部分交互 |
| 中文 IME 正在组合时 Enter/Esc、剪贴板大文本、Undo/Redo | 有组合态保护；尚未完成真实 IME/撤销矩阵验收 |
| 旋转、跨显示器 DPI、极窄窗口、页面四角、只读 PDF、锁定创建 | 未完成完整矩阵，不计通过 |
| 外部划词弹窗、Ask AI 实际提问 | 未完成，详见 Issue 调查 |

人工验收：分别在 PDF/EPUB 创建含中文、长英文、空行的 Free Text；缩窄/缩高后双击、修改、外点提交、重复双击、保存重开。比较 Rect、换行及位置；固定框溢出时用方向键访问末尾。依次在浮栏和侧栏改每个属性，检查另一入口、渲染和保存值；输入中切换主题/标签/侧栏/缩放，删除或关闭，检查残留。四主题各做一轮；100%、125%、150%、200% DPI 及多显示器移动单独验收。使用启用外部划词的应用重复 Issue 视频路径，记录具体应用及输入事件后再继续根因修复。

## Git 记录和回退

任务记录放在独立 `codex/free-text-special-20261009` 分支，以上述安全检查点为父提交，仅任务差异进入后续提交。main 和用户索引保持原位。检查点保存用户原有 tracked 状态，因此不要把它误当成干净 upstream 基线。

检查任务差异：`git diff refs/checkpoints/free-text-20261009 codex/free-text-special-20261009`。

回退时先导出这份任务差异，使用 `git apply -R --check <任务补丁>` 核对，再反向应用；如有后续修改冲突需逐块处理。不要用 reset --hard、clean 或整文件 restore 覆盖用户后续工作。测试程序与日志留在 out/free-text-special，未纳入任务提交。
