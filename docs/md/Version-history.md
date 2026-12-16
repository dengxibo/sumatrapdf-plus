# Version history

## next

## 3.7.162 (2026-12-16)

- 朗读条再实一点。底下的字只剩一层淡影，图标和文字仍是实心。
- 朗读条再小一圈，少挡页面。

## 3.7.161 (2026-12-16)

- 手写签名打开图片后，仍在签名框里调整。拖动图片改变位置，滑杆可以缩放，也可以转到任意角度。框内的部分会留下。不再弹出另一层窗口，也不会另存一份文件。
- 裁剪框写成 0 的 PDF 不再变成一张空白页。这种框没有面积，改按页面本身显示，页上的图会留下来。
- 侧栏按钮改成空心线框，左边不再铺一层阴影。
- 朗读条改成半透明纸色。底下的字还能看见，图标和文字保持实心。

## 3.7.160 (2026-12-15)

- AI 对话里，滚轮可以滚到回复的最后一行。滚动范围以前按量出来的高度截断，滚轮停在半截；把光标放进文字里按向下键仍能走到末尾。

## 3.7.159 (2026-12-15)

- Excel 的 .xlsx 和 PowerPoint 的 .pptx 不再登记成系统打开方式。已经登记过的，下次启动会去掉。这两种文件仍可以从「打开」里选。

## 3.7.158 (2026-12-15)

- 查词卡片里，词性选中改成纸色深一档，不再带一圈偏色的边。例句旁的短线也改成同一张纸的颜色。
- 备注卡片收回一点，仍比页面略亮，不再是一块浅贴纸。
- 双击弹出的备注可以拖标题栏挪开。点标题旁的色点，展开黄、绿、蓝、红和当前颜色，改的是页面上这条标注的颜色。
- 矩形线框和矩形区域改边线粗细时，外框不再跟着变大。保存后再打开，框还在原来的位置。
- PDF 书签默认收起时又只显示一级。自绘目录不认“还有下级”的标记，展开按钮画不出来，点了也不会补上下一级（3.7.156）。

## 3.7.157 (2026-12-15)

- 滚轮停在滚动条上时恢复半页滚动。自绘滚动条盖在页面上，原先只认画布右边外侧，所以这项设置勾着也不生效。
- 自由文本的样式条在这一次编辑里保持打开。打字、点回文字都不会收回。点到框外或按 Esc 结束编辑后，才回到框角上的小按钮。
- 自由文本不再悬停出笔记卡片。框里的字就是内容。高亮、下划线和便签仍会弹出。
- 自由文本的样式收成一条分组工具条，放在框的下方：字体和字号、文字、底色、边框三个圆点、线宽、对齐。收起时是框右上角的小按钮，纸色圆环里是字色，不再压在正文上。
- 自由文本再打一个字时，字留在当前行，框先变宽再显示。不再先掉到下一行，再跳回去。
- 警告三角在原来的琥珀色上略偏红，仍和错误图标的红色分开。
- 自由文本的左边缘停在点击处，往右变宽。只有贴着页面右边、剩下放不下一小句时才略向左让。输入法选字时先擦掉上一笔，不再把同一个字叠很多遍。样式圆点边缘平滑，放在框的上方。点一下就写，回车仍是换行，点到外面定稿，Esc 取消。默认深色字、无底色、无边框。写完仍可拖角改大小。
- 备注写完按回车保存并收起。Shift+回车才换行。输入框下有一行提示。输入法还在选字时，回车只确认汉字。Esc 仍取消，点到外面仍保存。
- 矩形、圆、直线、折线、墨迹、图章双击弹出备注。有备注时，纸页图标放在外框右上角或笔画终点的外面，大小跟着页面缩放，不跟着框变大。注释双击打开同一张卡片，不再加一枚图标。
- 笔记标记改成窄高的纸页。折角和里面的横线收细，不再是矮胖的方块。
- 查词的汉字字头从 Noto Serif SC Bold 改成 SemiBold。Bold 的笔画糊在一起，「依次」这类词粗了一档。
- 查词字头去掉同形序号。「参1」不再显示 1，也不按拼音改成参2、参3。cān、cēn、shēn 仍用上面的拼音切换。括号里的异体字保留。
- 悬停在带备注的标注上会弹出一张卡片。高亮、下划线、矩形、文本以及其他标注都用这一张：上面是标注色圆点和「笔记」，下面是备注，作者和时间是一行浅色小字。脚注浮窗用同一张卡片，跳转和复制放在下面。
- 暗色主题下的提示框、确认框改成和软件同一套。背景、按钮、图标不再用 Windows 自带的蓝色确定按钮。
- 最大化时双击标题栏空白处进入全屏。再双击一次回到最大化。普通窗口双击标题栏仍然是最大化。
- 全屏时双击标题栏空白处退出全屏，回到进入前的窗口大小。
- EPUB、AZW、MOBI 里写在链接属性上的脚注改为浮窗。`epub:type`、`role`、`class` 标成 noteref 的，以及 `title`、`data-note` 里的正文，点一下不再跳到文末再跳回来。
- 在高亮、下划线、波浪线、删除线上双击，在文字旁边弹出备注卡片。卡片跟查词、翻译用同一套圆角和主题色，高亮色只留一颗小圆点。点到外面或按回车保存，Shift+回车换行，Esc 取消。单击仍是选字（#154）。
- 高亮、下划线、波浪线、删除线上的笔记标记跟着文字一起放大。PDF 和电子书都是同一枚折角便签：底色跟这条线一致，右上角折起来，里面三道笔画，深色底用白、浅色底用深色。
- 右上角最小化、最大化、全屏、关闭按钮改为 Windows 11 的标准尺寸：宽 46 像素，图标 10 像素，按钮之间不再留缝（#152）。

## 3.7.156 (2026-12-14)

- 标注波浪线改为圆滑的连续波浪，不再是尖角锯齿。波高仍可调节，波长跟着变。
- 首页封面上的固定和关闭按钮跟随窗口纸色，护眼主题下不再是一块白胶囊。
- 打开目录很大的电子书时不再长时间无响应，侧栏也不会留下上一页的残影。大目录先列出顶层，点开某一册再展开下一级。

## 3.7.155 (2026-12-14)

- EPUB、AZW、MOBI 改回固定书页，不再把一页拉成整个窗口。中文约 600×820，西文约 540×760。适合宽度时放大这一页，字变大，一行的字数保持书页宽度。

## 3.7.154 (2026-12-14)

- 修复调整字体、字号或切换单双页后阅读位置跳动、朗读高亮错位的问题。暗色模式下的图片设置现已适用于转换为 EPUB 排版的 Kindle 电子书。

- 修复电子书重新分页后侧栏自动打开、切换视图后沿用旧页宽的问题。适合宽度时正文可超过 720 CSS 像素。

- EPUB、AZW、MOBI 默认按窗口分页，与 Readest 一致。上、下边距 44 像素，左、右 16 像素；一行最宽约 720 像素，窗口更宽时分成两栏。字号不随窗口放大。默认字号为 16 CSS 像素。PDF 仍用文件中的纸张。
- EPUB、AZW 的正文字号以所选字号为根。书中写死的像素、磅值和字号关键字会随这个字号一起放大或缩小，与 Readest 相同。MOBI 的 `<font size>` 也按 Readest 的 1 到 7 级比例。
- 设置 → 阅读 → 电子书字体的「覆盖正文字体」默认关闭，阅读字体只作缺字后备。打开后，EPUB、AZW、MOBI、FB2、HTML、TXT 等电子书的段落、列表和单元格改用所选字体；标题和单独成块的注释仍用书中字体。
- 电子书里较窄的左右浮动图排在正文旁边，文字绕到图侧。嵌套表格按单元格内容计算列宽。
- EPUB、AZW 和 MOBI 可以同时绕排多张左右浮动图。带图片或链接的嵌套表格仍按表格排。脚注改为不锁住书页的浮窗，可复制、跳转或关闭，点页面或按 Esc 即收起。

## 3.7.153 (2026-12-13)

- Windows 10 x64 现在可以离线使用晓晓和晓晓 HD 等自然语音。阅读器优先使用系统语音引擎，系统缺少该组件时自动加载程序目录下的 `tts/runtime`（#127）。已下载的音色可继续使用。
- 修复晓晓 HD 首次中英混读时可能漏读英文后半句、导致高亮提前结束的问题。

## 3.7.152 (2026-12-13)

- 快速和精确两种「识别所有扫描页」模式均不再自动导入本地目录，开启 OCR 自动保存时也会保留原有目录。仍可手动导入。
- 重新设计侧栏、适合宽度、单页、双页及分屏图标，将单页与双页按钮相邻排列。单页按钮的简体中文提示改为「适合高度」。
- 工具栏空间充足时增加朗读按钮与搜索框之间的留白，略微缩小退出全屏图标。
- 重新设计信息、询问、警告和错误图标，优化提示框的图文对齐和间距。Windows 高对比度模式保留系统图标。
- 改善删除 PDF 目录项、OCR、文件占用、AI 目录和更新警告等提示框的护眼主题配色，并完善文档属性、截图快捷键及颜色选择界面的主题适配。

## 3.7.151 (2026-12-12)

- PDF 和 EPUB 的波浪线默认改为大锯齿。选中标注后可独立调节波高和粗细。波高默认 3 磅，可在 1～6 磅之间调节，波长随之变化（#149）。
- 文本高亮支持在原高度的 50%～150% 之间调节，原始文字选区保持不变。波高和高亮高度都支持拖动预览，并记住上次设置。
- 暗色主题下使用「跟随主题」时，提高深色背景上对比度不足的彩色 PDF 文字的亮度，让代码中的数字和字符串更易辨认。
- 移除标签栏左上角的应用图标，收回占用的空间。右键标题栏空白处或按 Alt + Space 仍可打开系统菜单（#150）。
- 对齐主菜单图标的三条横线，减轻暗色工具栏中矩形区域图标的亮度。

## 3.7.150 (2026-12-11)

- 暗黑主题且文档颜色为跟随主题时，页面重新使用主题的纸色和文字色。高级设置里的浅色页面底色（例如 `#98a2a7`）只在浅色阅读时替换白纸和黑字；整页表格、公文扫描不再因为这层底色或版式快路径留成原稿白底。

## 3.7.149 (2026-12-10)

- 高级设置里把页面底色改成非白色（例如 `#98a2a7`）时，只替换白纸和黑色文字。照片、地图和彩色箭头保持原色，蓝紫色不再被这层底色带偏。

## 3.7.148 (2026-12-10)

- 深色主题下选择「保持原色」时，带透明蒙版的照片按白纸上的原色绘制。盖在照片上的半透明水印也不再改色，照片不再被染灰、变色。

## 3.7.147 (2026-12-10)

- 标注侧栏里选中下划线、波浪线或删除线，可以按磅调粗细，从 0.25 磅到 6 磅。没调过的线仍是原来的细线。松开以后这条线按所选磅数变粗，之后新画的同一种线也用这个粗细。点重置会把这条线收回原来的细线，这种线之后的默认粗细也一起回到细线。电子书里的这三种线同样处理。
- 整页是扫描图、文字层里只有页脚水印或印章的页面，自动识别不再被那一行字挡掉。识别完成后可以选中正文。
- 首页删除文件的确认框跟随当前主题。暖色不再是一块白底，深色主题用深色框。默认仍是「否」。
- 手动调整页面的按钮改为「应用」在左、「取消」在右，和 Windows 的提交按钮顺序一致。
- 页码框默认仍是物理页码，例如 `[6] / 164`。在后面的总页数上右键，可以选择物理页码或文档页码，PDF、电子书和其他格式都可以选。页码输入框只保留编辑菜单。有标签时改成文档页码会显示 `[v] / 164`，停在输入框上则看到另一种页码。选择会记住；没有页码标签的书仍显示物理页码。

## 3.7.146 (2026-12-10)

- 打开扫描件，或把滚动条一口气拖到后面，页面不再空白十几秒。以前每次画页都会把整页图片逐点做色彩转换，并且占着和鼠标同一把锁。
- 滚动条经过的页面不再全部排队做自动识别。先画出正在看的那一页。
- 大量色彩警告不再把日志撑过缓冲区并闪退。

## 3.7.145 (2026-12-10)

- 划词后，鼠标停在高亮、下划线、波浪线、删除线或遮盖上，弹出带尖角的颜色气泡。点工具按这个工具上次的颜色画；点色块按所选颜色立刻画，并记住。上次的颜色会圈出来。右键该工具恢复默认颜色。
- 遮盖的颜色单独记住。恢复默认后回到出厂的灰蓝色。
- 还有未保存的标注就退出时，点取消会留在当前窗口。这本书不会被一个已经看不见的窗口占住。
- 深色主题下选择「保持原色」时，照片里的色块按原像素画。天蓝不再被反转成亮青。
- 暗色主题的链接上色与 3.7.143 相同，不再使用 3.7.144 收窄后的判断。

## 3.7.143 (2026-12-09)

- 页码框按搜索框的方式画圆角和边框，当前页码会显示出来。搜索框比页码框高 3 像素，放大镜右边留白，框里的文字和图标居中。
- 进入全屏的标题栏图标保持较小，退出全屏更大，中心仍与最小化、最大化对齐。
- 划词工具条的查词图标改为书本加字母 A，遮挡图标改为上下横线加斜线矩形。
- EPUB 删除线落在小写字母的中部，不再因为一行里有没有 y、g、p 而上下飘。
- 汉字查词最多显示 10 个义项。
- 主题切到深色后，月亮按钮不再带静止的阴影和浅色圆底。
- 朗读时调整字号，EPUB、MOBI 和 AZW 都会接着读。高亮跟着新排版，视口停在正在读的那一行。MOBI 和 AZW 不再闪出封面，选中的句子也不会留下错位的阴影。
- MOBI 和 AZW 可以开启自动 OCR。正文仍是原来的文字，图片里的字补在后面，并且按正着的方向识别。
- 联网语音（包括 Emma）在窗口处于前台时会先连上并预热，第一句开口更快。
- 浅色主题下，当前标签更深，其余标签与标签栏同色。
- AI 目录第一次打开、以及切到缩略图时，不再闪一帧白。
- 全屏工具栏浮在页面上时，提示条改到工具栏下面。

## 3.7.142 (2026-12-09)

- 标题栏上的全屏图标略小，中心仍与最小化、最大化、关闭对齐。进入全屏和退出全屏用同一大小。

## 3.7.141 (2026-12-09)

- 朗读时从全屏退出，点最大化或点全屏，朗读条都会回到页面底部、任务栏上方。窗口按工作区重排，底边不再留在任务栏下面。
- 全屏右键菜单不再有「菜单」。全屏已有工具栏。演示模式仍保留「菜单」。
- 朗读条的图标和倍速与工具栏图标同一亮度：浅色主题没那么黑，深色主题没那么白。设置齿轮外圈略细。

## 3.7.140 (2026-12-08)

- 朗读工具条可以调节音量，只影响朗读，不改系统音量。图标同一套大小和线宽。音量滑块是空心圆点，颜色跟随控制条。
- 朗读工具条的跟随是眼睛图标：高亮在画面里时约三成透明度且不可点，滚出画面后才可点。音量喇叭按静音、无声纹、一层、两层、三层声纹切换。
- 全屏时工具栏上的按钮可以点击。最小化、最大化、全屏、关闭仍在工具栏右侧。
- 搜索框的放大镜贴在输入框右缘。
- 进入全屏和退出全屏图标与最小化、最大化、关闭同一大小，中心仍对齐。
- 窗口按钮从左到右是最小化、最大化/还原、全屏、关闭，间距比系统标题按钮更紧。全屏时这四个按钮在全屏工具栏最右侧，跟工具栏一起显示或隐藏。工具栏上的全屏按钮去掉，F11 仍可切换全屏。正文右上角单独悬浮的退出全屏按钮去掉。搜索框跟在最后一个功能按钮后面，右侧留空。全屏下关闭后重新打开仍是全屏；从最大化进入再退出，回到最大化。
- 全屏工具栏可在设置 → 选项里选始终显示、自动隐藏或始终隐藏。默认自动隐藏：鼠标移到屏幕顶部才以浮层出现，离开后约半秒收起，不改页面大小。演示模式不变。
- 全屏时退出再打开，窗口仍铺满屏幕，任务栏不再盖住底边。从最大化进入全屏后切换明暗主题，任务栏也不再盖住底边。

## 3.7.139 (2026-12-08)

- 主页上单击选中文件，双击或 Enter 打开。封面、列表、缩略图三种视图一样。右键菜单开着时，Ctrl+A 不再改选中；菜单关上后，Ctrl+A 仍可选中全部。
- 文档右键菜单按阅读、复制、此处、页面工具、标注分组。从光标处开始朗读放在第一条。划词工具条开着时，右键不再重复「问问 AI」。OCR、纠斜、调页和把目录项设到当前页收进「页面工具」。
- 对话框按钮按 Windows 习惯排：确定或执行在左，取消在这组的最右。
- 保存标注、覆盖文件、发送目录页等提示带上对应的 Windows 图标（警告、提示、错误、疑问）。
- 选择模型时，正在使用的模型在行尾打勾，名字仍从左边对齐。搜索框用虚色显示当前模型名，只作提示，不拿来筛选。
- MOBI 的首行缩进、段距、行距和对齐会作用到用换行分段的书。
- Ask AI 输入框更矮，边框在护眼色侧栏上更安静。AI 侧栏最窄只到左右按钮刚好不重叠。
- 工具栏矩形区域图标改轻，和空心矩形、圆形同一套画法。主页上它和其他不能用的标注按钮一样变灰。

## 3.7.138 (2026-12-08)

- 顶部工具栏去掉“页码：”标签，页码框按文档总页数收窄，翻页时后面的图标不再左右跳。
- 启动后马上在两个标签之间切换，窗口不再被最小化。
- 切换标签、页面还在重画时，不再在页角画刷新标记。
- 打开大部头 EPUB 时按 F12 展开目录，封面不再变成 `[image]` 文字。
- 文字批注嵌入所选字体时，只写入用到的字，同一套字体在文件里只放一份。
- 图片浏览时，拖动目录分隔条或改变窗口大小，关闭、上一张、下一张不再反一下并闪烁。
- 标注侧栏顶上、关闭按钮左侧增加上一条、下一条和删除。快捷键 Ctrl+Shift+↑ / Ctrl+Shift+↓ 按当前筛选列表顺序跳转；删除会清掉当前所选（含多选）。列表每行不再单独放垃圾桶，仍可用 Delete 或右键删除。
- 从目录、标注等切到 Ask AI 时，侧栏不再自动加宽，沿用当前宽度；自己拖过以后仍会记住 AI 的宽度。
- Ask AI 侧栏不再显示「Ask AI」标题，输入框也不再放「问问这篇文档...」。关闭按钮左侧是「新建对话」和「选择 AI 模型」：新建对话直接清空，不再询问；选择模型打开带搜索的列表，不显示模型名，也不进入整页 AI 设置。两个图标与缩略图工具栏同一线宽、浓淡和垂直位置。

## 3.7.137 (2026-12-08)

- 顶部工具栏去掉“页码：”标签，页码框按文档总页数收窄，翻页时后面的图标不再左右跳。
- 启动后马上在两个标签之间切换，窗口不再被最小化。
- 切换标签、页面还在重画时，不再在页角画刷新标记。
- 打开大部头 EPUB 时按 F12 展开目录，封面不再变成 `[image]` 文字。
- 文字批注嵌入所选字体时，只写入用到的字，同一套字体在文件里只放一份。
- 图片浏览时，拖动目录分隔条或改变窗口大小，关闭、上一张、下一张不再反一下并闪烁。

## 3.7.136 (2026-12-07)

- 用 Word 打开老式 .doc 时，按 Word 的印刷版面显示。手动分页和合并单元格留在原来的位置。

## 3.7.135 (2026-12-07)

- 提高 Light-Warm 和 Light-Custom 主题下侧栏可用图标的对比度。
- 上下拆分的分隔线略微加粗，滚动条隐藏时也容易看清。

## 3.7.134 (2026-12-06)

- 窗口较窄时（例如双窗口对照），文档颜色的断链按钮收入「更多工具」，栏上仍显示折叠箭头。
- 双窗口对照时，新开的窗口先画好主题再显示，启动时不再闪成一块白。

## 3.7.133 (2026-12-06)

- 公文 Word 里，「特此说明」和附件之间的空行会留下来。附件条目按字数缩进对齐，差一个字才换行的那一行仍留在同一行。
- 查词的汉字字头略放大。括号里的异体仍显示，字号和字头对齐，不再被系统字体撑得很大。
- 双窗口对照直接排到左右（或上下）的最终位置，不再先还原、再逐个挪窗口。
- 划词工具条上的图标略放大。问 AI 改用侧栏顶上那一排最后一个图标。
- 书签栏拖窄时，右侧的展开、收起等按钮碰到左侧图标就停住，不再叠在一起。
- 缩略图栏拉窄时，顶上的旋转、插入、删除等图标不再被缩得很小。
- 改电子书字号后，排版完成会自己收起「正在应用字体，重新排版…」，并立刻显示新字号。
- 工具栏搜索框的清除按钮略缩小，和上一处、下一处、详细查找更接近。搜索框右侧留白与页面滚动条同宽。
- 工具栏搜索框里，清除、上一处、下一处和详细查找排得更紧。
- 工具栏搜索框的详细查找（…）和右侧圆角之间留出一段空白。
- 工具栏搜索框向左收一点，右侧留白与页面滚动条大致同宽。有搜索词时，右侧依次是结果数、清除、上一处、下一处和详细查找。
- 划词工具条加回查词。词典图标的线宽和其他图标一致，按钮间距也拉匀。翻译仍用原来的查词图标。
- 工具栏上，标注工具改到显示增强、文档颜色和主题的前面。
- 搜索框的放大镜改到左侧。有搜索词时，右侧恢复清除文字的 ×。
- 文档颜色按钮提示改为「关联主题」和「不关联主题」。
- 标注列表多选后，Delete、行尾删除和右键「删除标注」会删掉全部所选。PDF 和 EPUB、MOBI、AZW 都一样。
- 标签右键新增「双窗口对照」。可以打开同一文档，或选择已经打开的另一份文档，再左右并排、上下排列，或在两块屏幕上各放一个窗口。也可以直接打开一份新文件，或先新建一个空窗口再把文件拖进去，不必事先打开对照文档。源标签留在原窗口，页码和缩放不变。关闭这个窗口时，如果它打开的对照窗口还在，会询问要不要一起关闭。只是被排到旁边、原先已经打开的窗口不会被一起关掉。未保存标注或目标打不开时，原窗口、标签和标注都还在。
- 评论、插入符、疑问、插入、关键、另起一段、便笺、段落这八个批注图标改为同一套透明底矢量。界面里跟着主题颜色，页面上用批注自己的颜色。新建和改过颜色或图标的批注会写成新外观；只打开旧文件不会改文件。
- 窗口变窄时（例如左右并排），工具栏先缩小搜索框，翻页、缩放、单双页和分屏按钮仍留在栏上，搜索框保持可以输入，不再收成只有一个放大镜。
- 双窗口对照可以同步滚动有页码的文档，不限 PDF，两边格式也可以不同，默认关闭。可以同时留下多组并列窗口。同步跟随这次菜单所在的窗口，以及还开着的最近一个并列窗口；关掉最新的那个之后，再打开同步会跟上之前留下的窗口。只跟随两边当时选中的阅读窗格。同一份文件按页码和页内位置对齐，两份不同的文件从打开同步时两边正在看的页面开始跟随。要换起点，先关掉同步，调好两边再打开。滚轮、滚动条和键盘翻页会带动另一边，缩放、横向位置和显示模式保持不变。切换标签、关闭绑定的分屏或窗口、重载文档会解除同步。

## 3.7.132 (2026-12-06)

- 新增六套来自上游的深色主题：Dark from 3.5、One Dark、Nord、GitHub Dark、Tokyo Night 和 Ayu。月亮按钮会记住上次选用的深色主题，文档颜色仍可独立切换原稿或跟随主题。
- 主题按钮用太阳和月亮表示当前明暗模式，箭头只列出同类主题，并提供直达「界面」设置的入口。主题名统一显示英文。暖色弹出菜单使用主题边框色，修正界面设置中错位的数值输入框。
- 标注列表支持 Ctrl 点选、Shift 连选和 Ctrl+A 全选。可以对所选标注批量修改支持的边框宽度、颜色和不透明度。
- 搜索框首次点入时全选已有文字，再点可放置光标。上一处和下一处按钮把焦点交还给文档。Esc 撤掉页面高亮和滚动条命中标记，保留搜索词。按 Enter 或点前后箭头可恢复搜索。
- 文档颜色按钮使用细线断链图标。按下时保留原稿颜色，弹起时跟随主题。
- 文本批注和插入符的颜色选成透明时，不再画出一块白底，只保留字形，页面颜色透出来。
- 文本批注默认没有底色。EPUB、MOBI、AZW 里把颜色选成透明后，不再留下黄底，只保留字形。PDF 同样默认透明。
- 划词工具栏改为图标。复制、翻译、朗读、高亮、下划线、波浪线和删除线用上游同一套图形，并按同一外框和线宽对齐。问 AI 改为同样的线框。悬停时仍显示名称。切换主题时工具栏立刻换成新颜色，不必关掉再打开。
- 保存标签组和恢复标签组跟随当前主题。底色、输入框、列表和按钮不再用系统白底，切换主题时开着的窗口也会换色。
- 手写签名窗口里，「清除」挨着「打开图片」，「取消」在「确定」左边。确定之后指针处直接显示签名，点一下就放下。按住拖动仍可调节大小。
- 文本批注和盖章不再用十字光标。指针处直接显示当前图标，点一下就按这个大小放下。
- 标注侧栏空白处右键不再弹出提取目录、校准页码、添加目录根项这些目录菜单。
- 自由文本工具条上，文字、底色、外框三个方块一样大。浅色外框不再画成纯白，暖色主题下能看清。
- 新增折线批注，画的时候和直线一样，看到的就是最终笔画。单击或拖动添加折点，双击、右键或 Enter 结束。松手后不选中，也不出现缩放手柄。PDF 和 EPUB、MOBI、AZW 都可以画。工具栏上排在直线、墨迹之后，是第三个标注按钮。
- 标注侧栏和书签、缩略图、收藏用同一行搜索。按页码、类型、摘录或笔记文字过滤列表，不再显示「标注」标题。当前这条被滤掉或没有结果时，下面的笔记和颜色等控件一并清掉。搜到时选中第一条，并显示它的笔记和颜色。
- 标注侧栏新增「导出文件」和「合并」。导出的 JSON 可以合并回当前 PDF、EPUB、MOBI 或 AZW。同一位置、同一作者、同一条文字的标注只保留一条。侧栏不再放「保存」和「另存为」。PDF 用文件菜单「将更改保存到当前 PDF 文件」写回文件；EPUB、MOBI、AZW 的未保存标注同样显示标签红点，文件菜单「保存标注」和 Ctrl+Shift+S 写入旁边的 JSON。关闭文档时仍会询问。
- 「导出笔记」按阅读顺序排成紧凑摘录，不再单独列「复习要点」，条目也不加序号。每条先是原文，自己的笔记和作者日期紧跟在下面，条目之间留一小段空隙。页眉写清摘录数量、页码和导出日期，文件地址改成可打开、可复制的「原文件」链接。不写「原文」，也不把标注类型和页码当成标题。文号不再当成章节标题。
- 另存为时，文件已存在的确认框改为跟随当前主题，不再用系统白底对话框。
- 工具栏从左到右排列「显示增强」「文档颜色」「主题」。双页视图与单页适配对调位置，单页视图移到侧栏按钮右边。
- 拖动左右或上下分屏的分隔条时，两边页面跟着窗格实时变化，不再来回抖动，也不再整页明暗闪一下。左右分屏按新宽度缩放；上下分屏在拖动过程中就按新高度重排，不必等松手。滚动条留在各自窗格的边缘。松开后重绘清晰页面，不再留下拖动时的残影。
- 显示增强增加弱、标准、强三档。点按钮仍是开关，箭头里选择。标准就是原来的效果。弱明显收回铺纸、压黑和锐化，更接近原稿。强把纸推得更白，并把笔画和线条压深、加粗，和标准档拉开。原来只做轻处理的扫描页也会跟着加重。档位跟这本书记住，关掉再打开回到上次的档。

## 3.7.131 (2026-12-05)

- 左右分屏和上下分屏的工具栏图标改为居中的单虚线。
- 词典弹窗的英文字头略缩小，并显示为首字母大写。

## 3.7.130 (2026-12-04)

- 同一标签内可左右分屏或上下分屏阅读 PDF、CHM、电子书、漫画等页面文档，两侧各自翻页和缩放。工具栏图标用双虚线表示分隔。
- 标注工具新增「矩形线框」。原「矩形批注」改称「矩形区域」。两个工具分别记住颜色、线宽和透明度。
- PDF 文本批注默认使用微软雅黑 UI、14 磅、暖色字和纸色底、无边框。新建、拖动和就地编辑时，近灰的字色和底色跟随当前页面配色。
- 词典弹窗的中文字头改用思源宋粗体，中英文字头都略放大。例句不再显示标题，并与上面的释义隔开一点。
- 较小字号的笔画边缘略收紧，减轻发虚。
- 设置中的快捷键页可以搜索命令、按分类查看，并指定或清除自定义快捷键。

## 3.7.129 (2026-12-03)

- PDF「手动调整页面」支持按页或共用旋转、倾斜、翻转和裁切设置，保留预览参考网格，写入前检查裁切框。缩略图栏可直接向左或向右旋转所选页面。
- 改善 Word 标题和附件列表的断行，修正部分中文公文落款的居中、留白和分页。
- 修复点击收藏后，收藏侧栏同步重建时可能发生的崩溃。

## 3.7.128 (2026-12-03)

- 调整电子书排版按钮和菜单图标。深色主题下排版按钮的短横更清楚，暖色主题下禁用态更容易辨认。
- PDF 缩略图侧栏增加旋转、删除、插入页面和在当前页前插入剪贴板图片的入口。PDF 目录支持直接选中条目重命名。
- 更新对话框集中显示当前版本、新版本和更新说明。离线语音管理对话框使用统一的主题控件。
- EPUB 排版复用符合条件的单字测量结果，减少中文分页时的重复测量。

## 3.7.127 (2026-12-02)

- TXT 支持按文件调整段间距、行距、首行缩进和正文对齐。按原文换行分段，保留空行，窗口自动折行仍属于同一段。

- FB2 和 ZIP 压缩的 FB2 支持按书设置段间距、行距、首行缩进和正文对齐。

- MOBI、AZW、AZW1、AZW3 和 MOBI 格式的 PRC 支持按书设置段间距、行距、首行缩进和正文对齐。

- 工具栏按钮改称「排版」，图标改为 T 加横线。菜单中的段间距、行距、首行缩进、对齐和重置带有对应图标。

- 深色主题下 TXT 正文跟随深色页面配色。词典弹窗提高深色辅文对比度，单独的词性标签和发音按钮更清楚。

- 标注侧栏底部按钮在拖动宽度时不再闪动。各主题的关闭按钮统一为相同大小。

## 3.7.126 (2026-12-01)

- 让 MOBI、AZW、FB2、PalmDoc 和 TXT 等电子书也遵循连续双页默认设置，并让 MOBI/AZW 正文跟随暖色主题。

- 修复书签展开与折叠箭头显示残缺，以及更改书签字体后工具栏页码文字或数字显示异常的问题（#140）。

- 修复部分 Windows 11 系统因语音组件版本不在白名单而无法使用离线朗读的问题。初始化失败时，当前段落自动改用 Windows 默认 SAPI 音色朗读。

- 修复用英文离线音色或英文联网音色朗读中文时提示朗读失败的问题。与系统英文音色一致，能读的英文照常朗读，读不了的中文在合成前直接跳过，不再拖慢第一句。切换到离线音色时预先加载，不听书不会在启动时占用模型内存。朗读相关提示支持多国语言。

- 修复 EPUB、DjVu、CBZ 等非 PDF 文档以及无修改权限的 PDF 在目录侧栏打开时，正文右键在调试版中触发断言的问题。切换标签页或文档时清除目录选中项。禁止修改的加密 PDF 不再显示目录编辑命令。

- 电子书的单页、双页和书本视图共用字号。新配置默认 14 磅，已有单书字号会迁移到共用设置。修复在后台分页期间切换 AZW3 标签的崩溃。
- 优化离线词典弹窗的中英文释义与例句排版、中文释义编号和主题配色。中文词条头部显示拼音，释义保留词典原有的中文词性。
- 修复 DOCX 落款换行、日期居中和表格正文对齐。CHM 正文跟随暖色页面配色，关闭标签时在界面线程释放内嵌浏览器。
- 加载提示的关闭按钮跟随主题，暖色及自定义浅色的滚动条滑块从轨道底色取色。

## 3.7.125 (2026-11-30)

- PDF 和 EPUB 支持遮盖选区（#139）。默认使用雾蓝圆角色块，悬停可临时揭开，右键可揭开或恢复全部遮盖。
- 选区右键菜单新增「复制为一段」，也可在「选项 → 阅读 → 复制文本」设为默认。
- 普通复制默认接上段内折行，尽量保留段落边界。OCR 菜单移除原「段落合并复制」开关。
- 从阅读设置移除「词典」区域，已有配置继续生效。
- 外观设置仅在「浅色暖调」主题下显示暖色强度和亮度调节。

## 3.7.124 (2026-11-29)

- 「选项 → 界面 → 外观」支持分别调整浅色暖调的暖色强度和亮度。新增可选基色的自定义浅色主题。
- 中文界面统一显示中文主题名，移除跟随系统主题。
- 改进暖色预览：保持阅读位置和版面，减少重绘闪烁，搜索、标注和 AI 侧栏同步更新配色。
- 统一对话框输入框、下拉框、复选框、单选框、按钮、进度条和工具提示的主题配色；微软五笔预输入背景跟随暖色。
- 页面调整窗口的倾斜校正滑块采用更小的游标和主题轨道；多个 PDF 工具窗口接入共用主题。
- 修复缩略图侧栏和「问问 AI」在内容无需滚动时仍显示滚动条的问题。
- 目录、标注、搜索结果和下拉列表改用自绘控件。正文滚动条跟随主题配色，拖动侧栏时正文实时适应宽度。

## 3.7.123 (2026-11-28)

- 修复单页／非连续双页模式下 Ctrl＋滚轮缩放未以鼠标位置为基准的问题（#137）。
- 改进英文 PDF 的合并段落复制，允许因完整单词换行而留下的参差行尾，继续保留明显的段落缩进和段间距。
- 修复 EPUB 缺少源段落标记时，首行缩进后回到正文左边界可能导致段内复制断开的问题。

## 3.7.122 (2026-11-26)

- EPUB 合并段落复制优先使用原文段落和显式换行，并在缺少标记时结合版面判断。

- 改进合并段落复制：同段文字在行末遇到句号时可继续合并；保留首行缩进、较大段间距、列表及表格同行之间的分隔。

## 3.7.121 (2026-11-26)

- 修复 Word 文档落款的定位：保留明确设置的居中、前导空格和首行缩进，避免日期被强制右对齐，并保留表格与落款之间的空白段。

## 3.7.120 (2026-11-26)

- 修复 Word 文档未应用压缩字距导致标题末字换行、最小行距导致文字重叠的问题。
- 修复表格单元格的垂直居中，固定行高及合并单元格正确参与对齐；保留文档明确设置的水平对齐。

## 3.7.119 (2026-11-25)

- 正式发布 3.7.118 预发布版中的缩略图滚动条和 AI 目录识别页数调整，并修正实时拖动侧栏分隔线时标题按钮和边线的重绘问题。

## 3.7.118 (2026-11-25，预发布)

- AI 识别目录移除每项任务最多选择 20 页的限制。网页识别仍按每批最多 10 张图片发送，API 识别自动逐页处理（#136）。

- 缩略图侧栏新增垂直滚动条，支持拖动滑块快速浏览大文件的缩略图（#135）。

## 3.7.117 (2026-11-24)

- AI 侧栏支持框选页面区域，添加最多四张可预览、可移除的图片，再与问题一起发送给支持图片的模型。
- AI 侧栏还可粘贴剪贴板图片，或接收从阅读区和文件管理器拖入的图片。

- EPUB 工具栏新增「排版」菜单，可按书设置段间距、行距、首行缩进和正文对齐。
- EPUB 排版菜单支持将这四项分别设为全局默认值。

- 修复暗色主题下 EPUB 彩色文字变成灰白的问题。
- AI 侧栏发送图片后，聊天记录会在对应提问下显示缩略图。

## 3.7.116 (2026-11-24，预发布)

- 阅读设置新增「新 EPUB 使用连续双页视图」。关闭后，新 EPUB 使用全局默认布局。
- EPUB 切换单页和双页时保留正在播放的朗读，重新定位高亮。

## 3.7.115 (2026-11-24)

- 修复朗读时切换单页和双页可能丢失高亮跟随的问题。

## 3.7.114 (2026-11-23)

- 修复字典中文发音及无录音英语词条未使用当前在线／离线朗读音色的问题。
- 字典 JoyInside 发音改为完整接收后播放，避免短词被网络音频分片打断；正文朗读保留流式播放。
- 字典 JoyInside 女声增加受限的尾部裁剪和淡出，减轻词尾拖音；继续跟随当前朗读音色。

## 3.7.113 (2026-11-23)

- 修复单页／双页切换图标的白色抗锯齿边缘，避免深色主题下过亮；线宽与相邻布局图标保持一致。

## 3.7.112 (2026-11-23)

- 工具栏在页面适配按钮与旋转按钮之间新增单页／双页切换，固定使用中间分栏的页面图标，按下态表示双页，保留连续滚动设置；命令为 `CmdToggleSingleFacing`。
- 修复 Mermaid Rust 静态库缺少 Windows 同步库依赖导致的 Actions 链接失败。

## 3.7.111 (2026-11-22)

- 搜索框与工具栏右边缘保持固定间距，避免 DOC 加载时随滚动条移动。
- 保存图像窗口的旋转按钮成对等宽，裁切与调整尺寸按钮等宽。

## 3.7.110 (2026-11-22)

- 修复保存图像窗口首次打开时格式下拉框比旁边按钮矮的问题。

## 3.7.109 (2026-11-22)

- 保存图像窗口统一格式下拉框、操作按钮、路径栏和底部按钮的高度，保持 DPI 缩放和窄窗口换行时的对齐。
- 新用户请先从 3.7.107 发布页下载完整包，解压后再用本版 EXE 更新；已有完整目录的用户只需替换 EXE。

## 3.7.108 (2026-11-22)

- 选项左侧分类改为无外框导航，增加行内留白，用主题配色的背景和强调线标记当前页面，并区分悬停和键盘焦点；适配四种主题。
- 统一对话框单行输入框的文字、选区和插入点垂直居中，适度收紧语言搜索及在线语音设置输入框的高度。
- 搜索框插入点按字号取高度并垂直居中，保留上下留白，避免光标贴近边框。
- EPUB 等重排电子书首次打开默认连续双页显示；单页默认 11 pt、双页默认 17 pt，每本书分别记忆两种字号，支持独立调整和重置。字号范围调整为 8–32 pt。
- 普通文字的选区、查找、朗读和新建高亮默认高度比例改为 1.0；OCR 使用独立设置 `FixedPageUI.OcrSelectionHeightRatio`，默认保留 1.35。已保存的高亮不变。
- 新用户请先在 3.7.107 发布页下载完整包，解压后再用本版 EXE 更新；已有完整程序目录的用户只需替换 EXE，保留配置及配套资源。

## 3.7.107 (2026-11-21)

- JoyInside 仅保留「沉稳男声」（原唐僧）和「温情女声」（原 F25 青年-温情范），无需加载企业音色目录。
- 取消 JoyInside 合成时立即中断网络接收，避免旧请求阻塞切换后的音色；正常切换音色和语速时复用连接。
- 增加鉴权、建连和首段音频的耗时日志，便于排查冷启动等待。

## 3.7.106 (2026-11-21)

- 修复 Light-Warm 主题下多窗口重新加载配置后，旧窗口菜单字体异常、文字被截断的问题（#129）。

## 3.7.105 (2026-11-21)

- 在线朗读新增 Azure Speech 和 JoyInside。配置由 Windows DPAPI 加密并保存到当前 `SumatraPDF-settings.txt`。
- JoyInside 支持加载企业音色，并筛去不适合图书朗读的音色。保留「成熟大叔」，提前解码音频并复用连续朗读的连接。
- 保存时检查 JoyInside 设备 ID 格式，在线朗读失败时显示实际的语音服务名称。
- 朗读中更换音色后从当前位置继续播放，修复全屏朗读时退出按钮随高亮刷新闪动的问题。

## 3.7.104 (2026-11-20)

- 修复扫描 PDF 的 OCR 文字层保存后重新打开，文字选区高度变大、偏离扫描文字的问题。
- 优化快速和精确全书 OCR 的图像预处理、识别结果解码和内存复制，减少 CPU 线程池空转竞争。

## 3.7.103 (2026-11-20)

- 修正扫描 PDF 保存后的 OCR 隐藏文本基线和字宽，使选区更贴近扫描文字。

## 3.7.102 (2026-11-20)

- 修复部分扫描 PDF 在「识别当前页」后保存时漏写正文 OCR 文本层的问题。

## 3.7.101 (2026-11-19)

- 修复恢复会话后切到后台扫描 PDF 时当前页漏调度自动 OCR 的问题。手动识别当前页后可保存 OCR 文本层。
- 修复 AI 目录生成方式对话框的取消按钮翻译、标题颜色和单选项背景。
- 解耦工具栏主题和 PDF 页面配色。深色主题下，智能模式保留原生深底的 PDF 页面。
- PDF 和 CHM 根据目录和收藏自动显示侧栏，恢复会话时保留手动显隐选择。
- 修复分离标签到独立窗口时可能发生的崩溃。

- 缩短在线和离线朗读的首段，提前准备音频设备并在连续段落间复用，闲置后自动释放。在线连接提前完成 WebSocket 握手并复用，音频更早分批播放，下一段在首批音频到达后再预合成。
- 缩短离线 HD 的 SSML 预热文本，保留中英混读初始化；移除切换在线语音时的联网确认提示。

## 3.7.100 (2026-11-19)

- 朗读支持系统语音、离线语音和在线语音，分别记住音色，菜单可直接切换来源。
- 新增离线自然语音下载和删除管理，无需安装 SAPI 适配器；支持 HD 音色。
- 离线下载和合成都集成到主程序，取消 PowerShell 脚本、辅助 EXE 和进程通信；首次安装离线语音时才创建存放模型的 `tts` 目录。
- 在线语音提供 34 个经过合成验证的选项，包含多语种、中文和英文音色。
- 改善离线与在线朗读首声等待和连续段落衔接，支持音频流式播放、预合成及离线模型预热复用。
- 调整朗读设置布局，改善确认对话框翻译和主题适配。

## 3.7.99 (2026-11-18)

- 修复大图预览放大或拖动时，左右翻图按钮遮住图片并露出方形底块的问题。

## 3.7.98 (2026-11-17)

- 图片右键菜单新增「查看大图」。双击独立插图也可在阅读区打开预览，支持滚轮缩放、拖动和左右翻图。再次双击或按 Esc 返回原阅读位置。
- 改善 EPUB 插图说明排版。单行居中，多行整块居中、文字左对齐。
- 改善 DOCX 公文排版，恢复红头和版记横线，避免模板书签名显示在正文，并修正人员名单的缩进和间距。

## 3.7.97 (2026-11-17)

- 修复 DOCX 中 `Content` 书签名显示为正文标题和侧栏条目的问题。
- 修复部分 DOCX 中单个汉字缺少东亚字体设置时误用段落字体的问题。

## 3.7.96 (2026-11-16)

- 主页竖版封面可通过 Ctrl + 滚轮放大到与横版缩略图相同的宽度上限（#125）。
- 修复部分 EPUB 的 SVG 封面只显示左上角的问题。
- EPUB 正文中的提示框会按原书指定的圆角显示。
- 提高 Word、PDF 等文档首页缩略图的分辨率，重新打开文档时刷新旧缩略图。

## 3.7.95 (2026-11-16)

- 主页缩略图保留横版，新增可切换的竖版封面网格。点击搜索框右侧的视图按钮切换，横版和竖版都可用 Ctrl + 滚轮调整大小（#125）。
- EPUB 缩略图优先读取书内封面。使用首页作为预览时，可裁掉封面图周围的大块白边。横版网格按宽度缩放，页首留白过多时会将内容上移。
- 修复 EPUB 章首图与正文重叠，避免多行段落的第一行单独留在页底，并改善中英混排两端对齐时的英文词间距。
- 按原书声明的顺序查找本机和嵌入字体，修复常规体误选粗体。EPUB 中的中文黑体在有常规体时优先使用常规字重。

## 3.7.94 (2026-11-11)

- 目录顶部“定位当前章节”图标缩小，与相邻的展开、折叠箭头大小更协调。
- 定位按钮移到“全部折叠”按钮右侧，顺序为展开、折叠、定位、校准；侧栏过窄时仍只隐藏定位按钮。

## 3.7.93 (2026-11-11)

- 目录顶部“定位当前章节”按钮换用新图标：四角对焦框加中心点，线条粗细与相邻的展开、折叠按钮一致；按钮位置不变。

## 3.7.92 (2026-11-10)

- 修复页面滚动时划词工具栏跟随不连贯、闪动的问题，滚动停止后准确更新位置。
- 划词工具栏使用双缓冲绘制，减少鼠标划过按钮时背景和文字重绘造成的闪动。

## 3.7.91 (2026-11-09)

- 修复 EPUB 标题字号和粗体被阅读器样式覆盖：保留原书标题、强调文字和表头的字重，调整阅读字号时保留标题及注释的相对大小（#121）。

## 3.7.90 (2026-11-09)

- 修复目录顶部定位当前章节图标在暗黑模式下发白、边缘杂色的问题，使背景与当前主题一致。

## 3.7.89 (2026-11-09)

- 修复 Ctrl+触控板或高精度滚轮缩放过快：默认分级缩放按累计 delta 跳级，不再将每条小 delta 消息当成完整一格（#123）。
- OCR 文字与图片链接重叠时优先选字，单击识别文字不再误触图片跳转；图片无文字区域及普通文字链接仍可在松开鼠标后跳转，拖动选字不触发链接。
- 目录新增“定位当前章节”：可从目录顶部、查看菜单或命令面板调用，清除目录筛选、展开当前章节路径并选中显示对应条目，正文保持原阅读位置。
- 缩小侧栏分隔条的鼠标命中容差，避免抢占目录关闭按钮、搜索框和滚动条；离开分隔条后恢复鼠标指针。

## 3.7.88 (2026-11-08)

- 修复 EPUB 插图尺寸和分页：保留原书的小、中、大图比例，修正块级图片百分比宽度重复计算及侧栏、并排图的尺寸参照；普通插图不再按页面高度放大或强制另起一页，能放入一页的图片与图注尽量保持在一起（#121）。

## 3.7.87 (2026-10-31)

- 修复中文搜索的 Unicode 空白判断，支持全角空格等字间空白，避免部分汉字误判为空白；纯中文查询禁用大小写和全词匹配，并忽略之前保留的全词匹配状态。

- 详细搜索新增 BM25 相关搜索开关，图标采用左侧 B、右上 25、右下 m 的组合，与相邻开关统一细线、主题颜色及选中样式。按段落相关度展示最多 100 个候选结果，支持中文单字、双字及英文整词匹配；完整词序适当加分，预览定位相关词附近，合并重叠片段的重复结果。默认仍为精确查找。

- 修复收藏夹长条目悬停提示反复激活、闪烁的问题；相关搜索提示按界面语言显示。

## 3.7.86 (2026-10-31)

- 修复工具栏查找框首次输入时插入点超出底部、偏上或高度不一致的问题，统一空框、中文输入及清空重输时的光标高度和垂直对齐。

## 3.7.85 (2026-10-30)

- 截图及图片编辑窗口在“保存”旁新增“复制”按钮，支持将当前裁剪或缩放结果复制到剪贴板；复制成功显示“已复制”，保留 Ctrl+C 快捷键（#115）。

## 3.7.84 (2026-10-29)

- 文字版 PDF 线条标注按字号统一线宽、波幅和波长；项目圆点跟随正文尺寸，修复 Wingdings 圆点下的线条偏细、偏小。
- 修复文字版 PDF 下划线、波浪线偏低的问题，改按文字基线定位；英文删除线按字体 x 高度居中。扫描 PDF 保留现有定位方式。

## 3.7.83 (2026-10-29)

- 修复原生文字 PDF 选区和高亮连块、线条标注偏移；按实际字形行框定位，新建下划线和波浪线避开文字，删除线居中。
- 修复 EPUB 英文空格导致标注位置过低的问题，统一行内字形边界，调整删除线和波浪线位置。
- 修复 OCR PDF 个别行波浪线异常变细，保持波幅、线宽和波长跟随文字大小。
- 修复竖排 PDF 创建线条标注时先闪现横排预览的问题，即时预览使用真实标注外观。
- 修复自由文本边框修改后未立即刷新、退出编辑后恢复旧颜色的问题；保存后保留新边框外观。
- 修复自由文本即时工具栏的鼠标光标受下层 PDF 影响的问题。

## 3.7.82 (2026-10-29)

- 修复竖排 PDF 新建下划线、删除线和波浪线方向错误、波浪异常放大的问题；按选中文字的实际方向生成标注，保留高亮行为。
- OCR PDF 新建下划线、波浪线改为参考实际字迹和相邻行间距定位，避免统一比例下移导致压字或跑到下一行。
- 修复 EPUB 下划线偏高、压住字底的问题；下划线按实际字框下沿绘制，点击范围同步覆盖线条。
- 修复 InDesign 等原生竖排 PDF 双击取词错位到上一个字的问题；精确字框使用实际字形轮廓，并避免旧重排文字补偿再次移动原生竖排坐标。

## 3.7.81 (2026-10-28)

- PDF 页面转图片支持 Ctrl+Shift+E 打开导出对话框；新增默认勾选并记忆选择的“导出成功后打开文件夹”，仅在全部导出成功后打开本次输出子目录。

## 3.7.80 (2026-10-28)

- 修复上层对话框被底层目录分隔条影响的问题：鼠标悬停不再误显示双箭头，按钮点击不再被截获为分隔条拖动。
- 修复关闭 PDF 或切换文档后选区浮动工具条残留的问题；命令面板中的具体电子书字体名称仅在重排电子书中显示（#119）。

## 3.7.79 (2026-10-28)

- 修复删除下划线、波浪线、删除线等文本标注时出现“annotations have no BS property”错误；错误窗口标题支持本地化，文本窗口支持 Ctrl+A、Ctrl+C 和 Ctrl+Insert，并避免主窗口快捷键截获输入（#119）。

## 3.7.78 (2026-10-27)

- 缩小“区域截图”相机图标并调整主体位置，使其与工具栏其他图标协调；修正 SVG 定位方式，确保主体偏移在程序中生效。

## 3.7.77 (2026-10-27)

- 将工具栏“区域截图”按钮改为相机图标，协调主体大小和浓淡，并跟随主题颜色。

## 3.7.76 (2026-10-26)

- 调整“区域截图”剪刀图标：刀刃左右对称、开口收窄，统一主体尺寸、细线描边及主题颜色，使其与工具栏其他图标协调。

## 3.7.75 (2026-10-26)

- 工具栏批注工具旁新增“区域截图”按钮，点击后直接拖选文档区域，松开鼠标进入图片预览与保存；按 Esc 取消（#115）。

- PDF 导出图片支持当前页、指定连续页码范围（如 30-45，包含首尾页）和全部页面，以三个单选项展示，默认选择指定范围，提供独立输入框、格式示例及有效页码提示，并检查页码有效性。

## 3.7.74 (2026-10-26)

- Markdown（.md / .markdown）支持工具栏 A+ / A− 调整字号，按文件记忆，并可右键恢复默认字号；标题和代码保留相对字号比例。

## 3.7.73 (2026-10-26)

- 修复工具栏页码数字字号变小的问题：缓冲绘制使用页码框字体，主页状态下正确处理字体更新；保持输入框原有尺寸。

## 3.7.72 (2026-10-26)

- 修复移动窗口时页码区域偶发闪烁：页码标签和总页数改为缓冲绘制，非编辑状态下避免先擦除当前页数字，跳过无变化的控件布局；跨屏 DPI 更新原位刷新工具栏，保留页码、搜索框及正在编辑的输入和选区（#117）。

- 修复调试版中，无障碍客户端读取文档文字范围时，与标签切换或关闭并发访问失效文档导致的崩溃。

- 改善标签拖出时的窗口闪动：在首次绘制前完成定位，避免重复刷新 DPI，并抑制分离时的窗口缩放动画。

- 标签拖出后在整个系统移动过程中持续保持原标签抓取点，窗口显示和跨屏 DPI 布局后重新校准位置；跨屏时刷新完整窗口及子控件，改善鼠标偏离标题栏和暗色界面残留色块。

- 精简窗口持续移动时的重复布局、滚动条样式更新和位置记录；复用标签抓取点，跨屏重绘合并处理，减少拖动路径上的同步工作。

- 新增 PDF 页面批量导出为 PNG / JPEG，支持全部页面或当前页、96–600 DPI 可选分辨率、后台进度与取消，并适配应用主题及多屏 DPI。

## 3.7.71 (2026-10-25)

- 标签拖离标签栏后立即分离为完整窗口并随鼠标移动，按跨屏鼠标位置定位，支持拖放到其他窗口的标签栏。

## 3.7.70 (2026-10-25)

- 改善 SAPI 分段朗读衔接：提前准备下一段，支持可选 HD 预合成服务，不可用时回退普通 SAPI。
- 将 SAPI 播放和取消移到工作线程，隔离停止、跳转、变速及换声后的旧事件，改善高亮衔接。
- 保留同名 HD 与普通音色，支持分别选择；变速及换声时先保存朗读位置。
- 浅色和护眼主题明确使用浅色原生菜单，避免 Windows 深色设置影响弹出菜单的绘制。偶发闪烁尚未稳定复现，需继续观察。

## 3.7.69 (2026-10-23)

- 改善调整窗口大小时正文滚动条及收藏夹、目录侧栏的闪烁。
- 批量裁剪切换到尚未单独调整的页面时，沿用当前裁剪框。
- 支持调用已安装的 Word／WPS 打开 WPS 文档，调用 PowerPoint／WPS 演示将 PPT、PPTX、DPS 转为静态 PDF 页面显示，保留页面版式；需要可用的 Office 自动化组件。
- Office 转换结果增加多文件会话缓存，并优先使用 WPS 打开金山格式；首次打开仍需要启动 Office 和导出。
- WPS／演示文档的提取目录仅保留在当前会话，点击保存会提示且不写入原文件；关闭后需重新提取。阻止派生 PDF 覆盖 Office 源文件。

## 3.7.68 (2026-10-23)

- 修复拖动和调整窗口大小时，标注侧栏标题及页码数字闪烁的问题。
- 修正 Plus CI 构建目标，并避免标签和更新元数据重复触发构建。

## 3.7.67 (2026-10-23)

- 修复 Windows 11 下拖动窗口边缘调整大小时，反复切换整窗重绘导致的界面闪烁（#117）。
- 修复调整窗口大小时，标题栏应用图标和菜单按钮先被背景擦除而闪烁的问题（#117）。

## 3.7.66 (2026-10-22)

- 修复 Mermaid 图表中多行节点标签重叠的问题，保留文字的矢量轮廓和行间位置。

- 修复 Word 中文文字误用复杂文字字号而缩小的问题，并补充直线型 VML 艺术字和线条显示，恢复公文红头。

- 修复 Markdown / HTML 排版后生成标题目录时，误将边距数据当作文本指针而崩溃的问题。

- Markdown 内置原生 Mermaid 图表渲染，无需额外 DLL、浏览器或 JavaScript；渲染失败时保留代码。

## 3.7.65 (2026-10-21)

- 修复 AI 栏多行输入时，编辑某行导致上方文字暂时消失、移动光标后才恢复的问题。

## 3.7.64 (2026-10-21)

- 改善图片裁切框移动和调整大小时的响应：拖动时避免重复布局全部控件，仅更新尺寸文字时不再重绘图片。
- 松开鼠标时按最终位置更新裁切框，避免遗漏最后一次移动。

## 3.7.63 (2026-10-21)

- 同版本更新：图片编辑窗口按 Esc 逐层取消拖动、退出裁剪／缩放模式、关闭窗口；窗口关闭不再受主窗口 EscToExit 设置限制。早期 3.7.63 用户请重新下载 EXE。

- 修复扫描 PDF 新建文字高亮比选区窄、保存前后范围不一致的问题：统一选区和高亮批注的几何处理，保留已有批注坐标。
- PDF 矩形和圆形支持 0–100% 整体不透明度；矩形、圆形、直线和墨迹支持 0.25 pt 步长的小数线宽，并按类型记住样式。
- 修复扫描页边栏、正文及旋转页面的选区误合并；长选区不再受 512 个高亮矩形的固定缓冲区限制。
- 图片裁剪支持在选框内按住鼠标中键移动，保留左键重新框选及空格加拖动移动。

## 3.7.62 (2026-10-20)

- 工具栏支持窄窗口自适应：优先保留页码、翻页和搜索，其余按钮按功能分组收入“更多工具”，放大后自动恢复；搜索输入控件保持不变（#113）。

- 框选保存扩展至所有支持分页渲染的文档（含 Word、电子书、漫画等），移除 PDF/图片格式限制；旧电子书引擎导出不再带入界面主题颜色。
- 图片保存按钮独立放在底部右侧，不再夹在旋转、裁剪等工具之间。

## 3.7.61 (2026-10-20)

- 新增 PDF 和图片页面 Alt+Shift+左键拖动框选保存，无需 OCR；支持反向框选，并限制在起始页面内。
- 改进图片裁剪：拖动重画选区、八个控制点调整大小、空格加拖动移动选区。
- 新增“保存后打开图片”选项（默认关闭），记住最近成功保存的文件夹；保存成功后关闭编辑窗口。
- 图片编辑窗口适配四种主题、不同 DPI、长文案及 RTL 布局，补充简繁中文等翻译，完善 Tab 导航。

## 3.7.60 (2026-10-19)

- 修复 Word 文档的内部书签名称（如 heading_15）被插入正文及目录的问题；保留书签跳转目标。
  Keep generated Word heading bookmark names out of body text and the outline while preserving navigation targets.

- 修复跨不同 DPI 显示器移动窗口后，AI 对话提示、输入框及朗读条文字异常变大的问题；字体缓存失效后重新获取字体。
  Refresh AI composer and read-aloud bar fonts after DPI changes and font cache invalidation when moving between monitors.

- 修复 AI 对话输入框用方向键、Home/End 移动光标时文字暂时消失的重绘问题。
  Repaint the AI composer after keyboard caret navigation so entered text remains visible.

- 修复 Helvetica 等内置字体的多行自由文本批注仍缺失部分汉字的问题（#111）：换行不再错误触发富文本字体回退。
  Fix missing Chinese characters in multiline free-text annotations using built-in fonts such as Helvetica; line breaks no longer incorrectly trigger rich-text font fallback.

## 3.7.59 (2026-10-17)

- 同步上游中文注释修复：按文字内容选择字符集合，并为日语等语言设置下缺失的汉字切换可用映射，避免自由文本部分汉字不显示。
  Port upstream CJK annotation fixes: infer the text language and fall back to a character collection that covers each glyph, including PDFs marked as Japanese.

- 修复启用 LaTeX 增强功能时，双击 EPUB 文字弹出“无法打开同步文件”而无法查词的问题。反向搜索仅处理 PDF。
  Restrict inverse search to PDF so double-click word lookup in EPUB works with TeX enhancements enabled.

## 3.7.58 (2026-10-16)

- 启动还原会话时跳过不存在的文件，避免生成载入失败的标签页。
  Skip missing files when restoring a session instead of opening failed tabs.

- 修复 AI 流式回答时对话区与滚动条闪动；更新文本时保留阅读位置和选区，避免反复重排整个侧栏。
  Stabilize streamed AI replies and scrollbar geometry while preserving the reading position and selection.

- 优化 AI 对话排版：等待提示改用小号正体，去掉问题的逐行灰底，调整正文字号、消息间距和输入框留白。
  Refine AI chat typography, use a compact upright waiting status, remove striped question backgrounds, and improve message and composer spacing.

- 目录编辑恢复统一的展开/折叠箭头，简化页码框，保存和取消按钮保持紧凑，并在两侧各增加 1 像素留白（随 DPI 缩放）。
  Restore consistent TOC editing chevrons and quieter page fields; keep Save/Cancel buttons compact with one extra pixel per side, scaled for DPI.

- PDF 和 EPUB 的高亮显示统一为小圆角矩形，替代胶囊形两端。
  Display PDF and EPUB highlights as subtle rounded rectangles instead of capsule-shaped bands.

- EPUB 暗黑模式高亮改为彩色背景、深色文字，与 PDF 保持一致。
  Match PDF highlights in dark EPUBs with colored backgrounds and dark text.

- 修复暗黑模式下 PDF 高亮文字锯齿、图片原色模式下高亮变黑，以及标注被反色或丢失的问题。
  Preserve PDF annotation colors and native highlight text antialiasing across dark image modes, including scanned pages.

## 3.7.57 (2026-10-15)

- 优化 AI 对话侧栏滚动条和四主题切换，修复亮边残留；提供独立复制菜单和可安全取消生成的新对话功能。
  Improve AI sidebar scrollbars and theme switching, fix residual bright borders, add dedicated copy actions and safely cancellable new conversations.

- 新增独立的默认对话 API / 模型配置，侧栏临时模型不影响目录识别和翻译；简化模型菜单与智能页布局。
  Add independent default chat API/model settings; temporary chat model changes leave TOC recognition and translation unchanged. Simplify the model menu and AI settings layout.

- 模型选择按能力过滤，通用模型优先显示视觉模型；一个测试按钮分别验证文本生成与图片识别。
  Filter models by capability and prioritize vision models for general AI. A single test button checks text generation and image recognition separately.

- 优化目录编辑中印刷页到 PDF 页的映射显示，隐藏无效或零偏移文字并保持箭头和输入框位置稳定。
  Refine printed-to-PDF page mapping in the TOC editor, hiding absent or zero offsets while keeping arrows and page inputs aligned.

## 3.7.56 (2026-10-15)

- 移除选项界面中过时的“使用浮动搜索窗口”开关，保留现有详细搜索入口。
  Remove the obsolete floating search window checkbox from Options while retaining the detailed search controls.

## 3.7.55 (2026-10-15)

- 目录校准中印刷页与 PDF 页无偏移时只显示箭头，不再显示“+0”。
  Show only the TOC calibration arrow when printed and PDF page numbers have zero offset.

- 修复同一窗口打开或切换多个文档时，缩略图沿用上一文档相同页码图片的问题。
  Clear sidebar thumbnail caches when switching documents in the same window so page images belong to the current document.

## 3.7.54 (2026-10-15)

- 目录校准的半边右箭头统一使用固定长度，不再随偏移文字宽度变化；有无偏移值均保持相同的长度和靠下位置。
  Use a consistent fixed length for TOC calibration half-arrows regardless of offset text, keeping their lower alignment.

## 3.7.53 (2026-10-15)

- 目录校准使用靠下的半边右箭头，与偏移文字等宽；编辑中的页码输入框跟随右侧列定位。“印刷页”占位文字进入编辑后隐藏。
  Align half-arrows with offset text, keep page editors anchored to their columns, and hide the printed-page placeholder while editing.

- 保存提取目录时保留印刷页码及特殊页码标签，重新编辑或重开 PDF 后恢复；书签编辑、移动和重排也保留这些信息。
  Persist extracted printed page numbers and labels in PDF outlines, restore them when editing or reopening, and preserve them across bookmark edits and reordering.

## 3.7.52 (2026-10-15)

- PDF 直线、任意线、方框和圆形绘制完成后不再自动选中或显示编辑外框；点击批注仍可选中编辑。
  Leave completed PDF lines, ink, rectangles and ellipses unselected without edit frames; click an annotation to select and edit it.

- PDF 批注松开鼠标后使用正式外观缓存过渡，避免整窗擦除重绘；新建圆形、方框按最终线宽重新计算边缘内缩，减少落下时的位置跳变。
  Use cached final PDF appearances during the page-render transition without erasing the whole window, and recompute new ellipse/rectangle insets from their final stroke widths.

## 3.7.51 (2026-10-15)

- 修复自由文本所选 Windows 字体无法嵌入 PDF 外观的问题。
  Allow selected Windows fonts to be embedded in PDF free-text appearances.

- EPUB 直线、任意线、圆形和方框的绘制预览读取记住的线宽，并使用与最终显示相同的取整、DPI 缩放和最小线宽。
  Match EPUB drawing previews to remembered stroke widths using the same rounding, DPI scaling, and minimum width as the final annotations.

- PDF 直线、任意线、圆形和方框的绘制预览使用与完成后相同的线宽，并按线宽对齐圆形和方框边缘。
  Match PDF line, ink, ellipse, and rectangle preview widths to their final annotation widths and align shape edges with the stroke width.

- 图章落下后立即显示缓存预览，不再只显示空选框等待整页渲染。
  Show a cached stamp preview immediately after placement while the page renders in the background.

- 优化批注拖动缩放：PDF 矩形、椭圆、直线、印章和手写批注复用缓存预览，松开鼠标后才更新正式外观；EPUB 缩放不再重复请求整页渲染。
  Reuse cached previews while resizing PDF shapes, lines, stamps, and ink, commit appearances on release, and avoid unnecessary page renders while resizing EPUB annotations.

- 绘制批注时按住 Shift，直线保持水平或竖直，矩形和椭圆保持正方形和正圆；调整矩形和椭圆尺寸时也支持 Shift 等宽高约束。
  Hold Shift when drawing annotations to constrain lines horizontally or vertically and rectangles or ellipses to squares or circles; Shift also keeps equal width and height when resizing rectangles and ellipses.

## 3.7.50 (2026-10-14)

- 修复目录校准右侧控件间隙透出标题和搜索高亮的问题；整列绘制不透明背景，并保持选中与悬停颜色一致。
  Paint an opaque background across the TOC calibration column strip so labels and search highlights cannot bleed through control gaps, preserving selection and hover colors.

## 3.7.49 (2026-10-14)

- 从正文生成目录支持选择 API 或网页版 AI，记住上次选择并允许切换；API 结果自动导入，失败时可重试或主动切换网页版。
  Body TOC generation offers API or Web AI, remembers the chosen method, imports API replies automatically, and lets users retry or switch to Web AI after failure.

- 统一四个主题下目录校准的印刷页码和 PDF 页码圆角输入框，避免进入编辑时残留黑色直角边框；倾斜校正角度输入框及箭头对齐标尺横线。
  Unify rounded TOC calibration fields across all four themes, initialize inline edits before showing them, and align the deskew angle field and spinner to the slider track.

## 3.7.48 (2026-10-14)

- 修复调整页面、选项与字体搜索框的重复边框及聚焦圆角；OCR 模型路径与运行库版本字符串改为独立拷贝，避免临时内存回收后的失效访问。
  Fix duplicate dialog borders and focused field corners; independently own OCR model paths and runtime version strings so temporary-pool reclamation cannot invalidate them.

- 文档右键菜单加入「识别当前页」，工具栏 OCR 菜单和右键菜单都将其放在「框选识别」后；缩略图多页识别共用批量 OCR 进度条。
  Add current-page OCR after region OCR in the document context menu and toolbar dropdown; selected-thumbnail batches reuse OCR progress.

- 修复选项对话框滚动后的文字残影、重叠，调整可输入下拉框的左侧圆角间距及闭合区域裁剪。
  Fix stale text and overlapping controls after scrolling Options; align editable dropdown corner padding and face clipping.
- 自动 OCR 仅预取下一页，关闭时移除待执行的自动任务；自动启用按当前扫描页判断，缩略图右键菜单支持识别选中的页面。
  Auto OCR prefetches one page without chaining through the document, cancels queued automatic work when disabled, checks the current scanned page, and supports recognizing selected thumbnails.
- OCR 保留连续识别时的内存池加速，空闲 30 秒后在后台释放模型会话；修复多槽位会话名称的共享所有权，并释放加载失败的模型会话。
  OCR keeps inference arenas for consecutive pages and releases model sessions after 30 seconds idle; fix shared IO-name ownership across slots and clean up partially loaded sessions.

## 3.7.47 (2026-10-14)

- 选项对话框里可输入的下拉框（树字体、默认缩放、西文/中日韩字体）箭头与其他下拉框一样完整；浅色主题的单行输入框改为圆角。滚轮滚到尽头不再带动整页抖动。
  Editable Options dropdowns show the same full arrow as the other boxes, light-theme single-line fields are rounded, and wheel-scrolling at the end no longer shakes the page.
- 明亮模式下，盖在嵌入图片上的小块近白矢量底不再挡住图片里的标志。
  In light mode, small near-white vector plates painted over an embedded image no longer hide the picture underneath.
- 自动识别只预读下一页；识别菜单增加「识别当前页」。深色对话框边框改用淡色描边，贴在深色主窗口上仍能看出轮廓。
  Auto OCR prefetches only the next page, the OCR menu can recognize the current page, and dark dialogs keep a visible border against the main window.

## 3.7.46 (2026-10-13)

- 修复选项对话框下拉框在鼠标悬停时抖动/闪烁（含设置页滚动定位）。
  Fix Options dialog combo boxes shaking or flashing on hover, including settings scroll-into-view.

## 3.7.45 (2026-10-13)

- 带可跳转印刷目录的 DOC/DOCX，侧栏目录优先按目录锚点提取；隐藏 OLE_LINK、`RANGE!…` 等 Word 自动书签；兼容 `1.2.` / `1.2.1.` 尾点编号。
  Prefer printed TOC anchors for hyperlinked Word tables of contents; hide OLE_LINK and Excel-style `RANGE!…` auto bookmarks; accept trailing-dot section numbers.
- 正确显示 DOCX 中的 WMF/EMF 图片（含 Aldus WMF 却命名为 `.emf` 的文件）；优化大型 DOCX 打开速度；修复个别文件首次打开缺少垂直滚动条的问题。
  Show WMF/EMF images in Word documents (including Aldus WMF named `.emf`); speed up large DOCX opens; fix missing vertical scrollbar on first open for some files.

## 3.7.44 (2026-10-12)

- AI 对话支持流式输出，收到回复内容后逐步显示，可以边生成边阅读，无需等待整段回复完成。
  Stream AI replies as they arrive so reading can begin before the full answer is complete.
- 新一轮对话从最新问题附近开始显示，回复增长及完成时保留阅读位置，长回复不再自动跳到末尾。
  Start each turn near the latest question and preserve the reading position while the answer grows and when it finishes.

## 3.7.43 (2026-10-11)

- 手动调整页面支持裁切比例锁定、批量逐页预览和本页单独调整；统一框使用 PDF 实际尺寸保存，并在应用前检查越界。
- 页面调整先写入内存，显示未保存红点，由用户保存或放弃；修复应用时窗口未响应及调整后的保存问题。
- 缩略图侧栏支持多选、删除、复制、剪切、粘贴、拖动排序和撤销；支持插入 PDF、图片与剪贴板图片，以及提取选中页。
- 统一提示框、输入框和按钮的主题风格，修正提示框标题与标准按钮的语言；按钮按 DPI 与文本尺寸布局。
- 改善调整窗口的滚动、参考网格、翻页控件、透明缩放按钮、旋转按钮及语言选择框；标签关闭按钮改为小型中性叉号和淡色悬停圆底。

- 手动调整页面将角度输入与 ± 按钮整合为紧凑组合，单位内置，预览只保留透明放大/缩小图标；统一主题刷新资源与重绘，自动裁切预览复用保存路径的内接矩形计算，显示真实页面边界且保持观察比例。

- 手动调整页面预览复用主阅读器的主题颜色配置与图片保护处理，并随页面颜色设置刷新缓存；缩短预览工具栏，改善暗色网格层次，放大旋转图标并区分 180°，补充网格提示。显示层颜色不参与 PDF 保存。

- 手动调整页面修正 SVG 图标缓存黑底、原生滑块零刻度对齐和右栏滚动范围，补齐中文翻译；新增水平线/十字网格切换，缩放信息整合为轻量工具栏，压缩设置间距并弱化分隔线。

- 页面倾斜校正区固定置顶；角度按钮支持连续长按和温和加速，保留两位小数输入；参考网格支持显示开关、三档密度和主次线，方向按钮保留微调角度。自动裁切默认关闭，并修复保存时 0.01° 微调被整角度判定忽略的问题。

- 页面手动调整窗口统一为左侧预览、右侧设置栏，支持最大化并复用主窗口标题栏按钮样式；预览支持缩放图标、Ctrl+滚轮、鼠标拖动和适合窗口，使用固定间距的细网格辅助校正。角度新增 − / + 按钮，每次微调 0.05°，调整角度时保留缩放及拖动位置。

## 3.7.42 (2026-10-10)

- 移除选项窗口右侧重复的分类标题和外层边框，避免与内部分组标题重叠。

- 设置窗口支持固定分类栏和底部按钮、右侧内容滚动及横向扩展，减少分组空白并收起隐藏区块。
- 阅读设置新增垂直滚轮行数：0 跟随 Windows，1–100 自定义。放大单页与连续阅读按相同行高计算滚动距离，整页翻页和横向滚动保持原有规则。

- 文本标注在列表中有笔记时显示笔记，没有笔记时才显示图标旁边的原文。
  A text annotation lists its note when one is written, and the words beside the icon only when the note is empty.

## 3.7.41 (2026-10-09)

- 显示增强也可用于 EPUB 等原生文字图书，避免按钮置灰后看起来像图标变细。
  Enhance Display also works on EPUB and other native-text books, so the wand is not grayed out.

- 自由文本批注的编辑框与页面显示使用同一背景色、边框色和边框粗细；边框颜色可单独设置，字体选择器记住最近三种字体，浮动工具栏与划词工具栏同一套外观。
  Free text editing now matches the page for background, border color, and border width. Border color is separate from the text color, the font picker keeps the three most recent fonts, and the floating toolbar follows the selection toolbar.

- PDF 自由文本批注支持页面内直接编辑：新建后输入、双击修改、Ctrl+Enter 提交、Esc 取消，并新增工具栏入口。
  Edit PDF Free Text annotations directly on the page, with a new toolbar button; double-click to edit, Ctrl+Enter to apply, and Esc to cancel.

- 修复连续阅读 PDF 时在高缩放下向上滚到文档顶部会跳到当前页底部、反复抖动的问题（#101）。
  Fix upward scrolling at the document top jumping to the current page bottom and jittering at high zoom in continuous PDF view (#101).

- 电子书字号调整的进度条覆盖解压、分页、阅读位置恢复及渲染，直到新字号的当前视口完整刷新才结束，避免文件刚载入就提前消失。
  Keep ebook font-change progress visible through extraction, pagination, reading-position restoration, and rendering until the current viewport has been fully painted with the new font size.

- 「识别所有扫描页」不再自动旋转页面，也不再对页面做倾斜校正。识别仍可在内部使用方向和倾斜来提高准确度，文字写回原来的页面。手动「倾斜校正」和「倾斜校正全部扫描页」保留。识别菜单去掉「识别时自动校正倾斜」。
  Recognize All Scanned Pages no longer rotates or deskews the PDF page. Orientation and deskew may still be used internally, and the text is mapped back onto the original page. Deskew Page and Deskew All Scanned Pages remain. The Deskew during OCR menu item is removed.

- 显示或隐藏侧栏时，工具栏搜索框不再一次次向左移动。
  Showing or hiding the sidebar no longer shifts the toolbar search field to the left.

- 再点工具栏搜索框上的「…」会关闭详细查找，查找文字留在工具栏里。
  Clicking the toolbar search “…” again closes Detailed Search and leaves the query in the toolbar.

- 手写签名窗口的底色与标题栏一致，签名纸保留原来的颜色。
  The handwritten-signature window matches the title bar; the signature paper keeps its own color.

- 标注恢复默认会把所选标注恢复为出厂外观，并把该外观记成这一类型下次新建时的样式。
  Restore Defaults resets the selected annotation to the factory appearance and remembers that appearance for the next annotation of the same type.

## 3.7.40 (2026-10-08)

- 调整电子书字号时保留当前缩放和显示模式（包括适合宽度／适合单页），恢复原阅读文字；连续调整及后台标签页延迟重载也保留原视图。
  Preserve the current zoom and display mode, including Fit Width and Fit Single Page, when changing ebook font size, and restore the reading text across repeated changes and deferred background-tab reloads.

- 优化大型 EPUB 调整字号后的阅读位置恢复：直接查找章节排版文本，避免从章首逐页提取文字；缓存定位结果并优先布局目标页。
  Restore the reading position faster after EPUB font-size changes by searching chapter layout text directly, caching the result, and prioritizing the target page instead of extracting every preceding page.

- 工具栏放大／缩小及字体＋／字体－改为大在前、小在后。
  Put Zoom In and Font + before Zoom Out and Font − on the toolbar.

- 优化四主题工具栏选中底色、图标及缓冲绘制，减少文档加载和按钮更新时闪烁。
  Refine toolbar selection backgrounds, icons, and buffered painting across all four themes to reduce flicker during document loading and button updates.
- 修复带软蒙版的彩色封面在夜间模式下变灰（#98）；改善暗色菜单裁切、对话框主题及主要语言翻译。
  Fix colorful covers with soft masks turning gray in night mode (#98); improve dark-menu clipping, dialog theming, and major-language translations.
- PDF 未保存提示打开时仍可切换工具栏主题。
  Keep toolbar theme switching available while the unsaved-PDF prompt is open.

- 全屏 / 演示模式下，鼠标移到右上角会出现退出按钮，单击即可退出（工具栏隐藏时）。仍可用 Esc、F11、`f`，或在右上角双击。
  In fullscreen / presentation with the toolbar hidden, move the mouse to the top-right corner to show an exit button (single-click). Esc, F11, `f`, or double-clicking that corner still work.

## 3.7.39 (2026-10-07)

- PDF / EPUB 标注编辑侧栏统一行内删除和固定底部操作栏；导出笔记靠左，保存及另存为靠右。EPUB 标注改为手动保存，关闭时提示未保存修改。
  PDF and EPUB share inline annotation deletion and a fixed footer: export on the left, save actions on the right. EPUB annotations now use explicit saving with a close-time unsaved-change prompt.
- 网页及 API 印刷目录识别共用核心提示词；保留 JSON / CSV 阶段包装，缺失页码保留 null，API 保留目录阅读顺序。
  Web and API printed-TOC recognition share semantic prompt rules while retaining JSON/CSV stage wrappers. Missing pages stay null and API extraction preserves reading order.
- 问问 AI 可临时选择模型，不改变选项里的模型或 API 目录识别配置；完整提问和选中文字显示在对话中，入口使用简洁机器人图标。
  Ask AI has a session-only model picker independent of the TOC model settings, shows the complete request and selected passage in the conversation, and uses a minimal robot icon.
- 对话框统一应用字体、原生按钮尺寸与四主题面板配色；自制 PDF 保存提示增加主题信息图标，收藏夹提示文字按实际行高布局。
  Dialogs share application fonts, native button metrics and four-theme panel colors. The PDF save prompt adds a themed information icon; the favorite prompt uses measured text height.
- 暗色菜单使用一致绘制路径减少闪烁及悬停跳动；缩略图不再显示目录编辑右键菜单。目录编辑的最小宽度限制不再影响其他侧栏。
  Dark menus use consistent rendering to reduce flicker and hover shifts. Thumbnail panes no longer show TOC-edit menus, and TOC-edit minimum widths no longer constrain other sidebar pages.
- 颜色及线段端点选项增加预览；PDF / EPUB 矩形与绘制预览统一圆角，自由文本默认字号为 21、边框为 1；不支持的工具栏功能显示为禁用。
  Color and line-ending choices include previews. PDF/EPUB rectangles and drawing previews use rounded corners; new free text defaults to size 21 and border 1. Unsupported toolbar actions remain visible but disabled.

- 新建文本批注默认图标改为 Comment（气泡），不再是 Note。设置里 `Annotations.TextIconType` 未写时也按 Comment。
  New text annotations default to the Comment bubble icon, not Note. An unset `Annotations.TextIconType` also means Comment.
- 新建盖章默认改为 Final，不再是 Draft。编辑器里选过的类型仍会记住并复用。
  New stamps default to Final, not Draft. The last type chosen in the editor is still remembered.
- Ask AI 侧栏不再在模型名旁边放一个 ×，关侧栏只用侧栏自己的关闭。输入时 Enter 发送，Shift+Enter 换行，输入框最高五行，发出去以后回到一行。发送是纸飞机，不再是向上的箭头。暗色滚动条的轨道和侧栏同一颜色。工具栏上的 AI 图标改成一个对话气泡。
  The Ask AI sidebar no longer puts a × beside the model name. The sidebar’s own close hides it. Enter sends, Shift+Enter starts a new line, the field grows to five lines and returns to one after sending. Send is a paper plane, not an up arrow. In a dark theme the scrollbar track matches the sidebar. The toolbar AI icon is one speech bubble.
- 详细查找改成和弹词同一类的浮动面板：没有「查找」标题栏，也没有会随窗口激活变红或变灰的系统关闭按钮。右上角是普通的 ×，点到正文后面板不会变灰。
  Detailed Search is a floating palette in the same family as Look Up. The “Find” title bar is gone, and so is the system close button that turned red or gray with window activation. The corner × stays neutral, and clicking the page does not gray the palette out.
- PDF 高亮在明亮主题下不再铺一块黑底。暗黑主题下用标注本来的亮色，字改成深色，不再把黄色和页底混成发脏的颜色。
  A PDF highlight no longer paints a black band in a light theme. In a dark theme it uses the mark's own bright color, with dark letters, instead of mixing the yellow into the page.
- PDF 标注侧栏里删掉当前一条后，会自动选中下一条，和 EPUB 一样。删的是最后一条时，选中新的最后一条。
  Deleting the current PDF annotation in the sidebar selects the next one, as EPUB already does. Deleting the last one selects the new last one.
- Quick Find 打开详细查找改成三个小点，点击区域仍是普通按钮大小。详细查找窗口不再显示「返回工具栏」，查找框本来就留在工具栏上。
  Quick Find opens Detailed Search from three small dots. The click target stays a normal button size. Detailed Search no longer shows “Back to toolbar”, because the find field stays in the toolbar.
- Quick Find 的「… / 总数」会自己变成「第几个 / 总数」，不用先点下一处。点上一处或下一处都会换到另一个命中；计数还在算时点的箭头，算完后按那一次跳转，不会只把序号补出来。
  Quick Find turns “… / total” into “n / total” on its own, without a Next click. Previous and Next always move to another hit. An arrow clicked while the count is still running is applied when the count finishes, instead of only filling in the number.
- Ask AI 侧栏改成阅读辅助：标题、对话、底部输入三层。对话直接铺在侧栏背景上，不再套一圈外框。标题和模型名分开，模型名较淡，窄的时候会缩略。选中文字时只显示一行「选中 · 第 N 页」。回答按窄栏排版，用户问题只有很浅的底。滚到上面时，生成结果不会把视图拉回底部。
  The Ask AI sidebar is a reading assistant: header, conversation, and a composer that stays at the bottom. The conversation sits on the sidebar background, without an outer frame. The title and the model name are separate, and the model name fades and shortens when the sidebar is narrow. A selection shows one line, “Selection · Page N”. Answers are set for a narrow column, and a question has only a light background. Scrolling up keeps the view there while an answer arrives.
- 顶部 Quick Find 改成工具栏最右侧的一个输入框。放大镜固定在最右边，结果数完整显示，上一处 / 下一处用详细查找同一套图标。点下一处会跳到这一处并高亮当前命中。Ctrl+F 停在这个框里。
  Quick Find is a field at the right of the toolbar. The magnifier stays at the right end, the result count is shown in full, and previous / next use the same icons as Detailed Find. Next moves to that hit and highlights it. Ctrl+F stays in this field.
- 标注编辑留在侧栏里时，点页面空白处或按 Esc 就退出这一条的编辑。侧栏开着不再让单击自动进入编辑；Ctrl+单击，或在列表里点一行，才会再进入。
  With the annotation editor in the sidebar, click empty page or press Esc to leave the current mark. An open sidebar no longer makes a plain click enter edit. Ctrl+click, or a row in the list, enters it again.
- 侧栏分隔线按双箭头光标的热点来拖。箭头两头对着分隔线也能拉动，标注、Ask AI、书签和缩略图用同一条热区。
  The sidebar splitter follows the <-> cursor hotspot. Either tip of the arrow can drag the line. Annotations, Ask AI, bookmarks, and thumbnails share that strip.
- 自由文本框拉窄或拉宽时，中文会按新的宽度自动换行，不再在框边被裁掉。
  Resizing a free-text box reflows Chinese onto the new width, instead of clipping it at the frame.
- 标注编辑改到侧栏。标题栏上的铅笔图标点一下就切过来，不再单独弹出一个窗口挡住页面。PDF 和 EPUB 都用这一页。
  The annotation editor moved into the sidebar. The pencil icon in the header switches to it, instead of a separate window covering the page. PDF and EPUB share that page.
- 暗黑主题下，PDF 高亮只给页面底色上一层原来的颜色，字仍是亮色。自由文本的黑字和白底跟着主题，红字、黄底这类自选颜色保持不变。
  In a dark theme, a PDF highlight tints the page background with its own color and leaves the words light. Free-text black and white follow the theme; a chosen color, such as red type or a yellow fill, stays as it is.
- 暗黑主题下，PDF 的高亮、下划线、删除线、直线、墨迹、方框、椭圆和文字批注只保留标注本身的颜色。页面上的字和底色仍是暗色，不再被一块白底盖住。
  In a dark theme, PDF highlights, underlines, strikeouts, lines, ink, squares, circles, and text notes keep the mark's own color. The page text and background stay dark, instead of a white rectangle covering them.
- 暗黑主题下，PDF 里的录音喇叭（Sound、RichMedia、Screen）不再带一块白底。图标仍是原来的颜色，白底跟着页面变成暗色。
  In a dark theme, an embedded PDF speaker (Sound, RichMedia, Screen) no longer sits on a white chip. The icon keeps its color, and the light backing follows the page.
- 自由文本框四周按字号留出空白。边框设为 0 时，PDF 和 EPUB 都不画外框；以前 PDF 会留下一条细线。
  Free text keeps a margin on every side that scales with the font size. A border of 0 draws no frame on PDF or EPUB; PDF used to keep a hairline.
- 在标注窗口里改自由文本，页面上的字马上跟着变，不再等整页重画完才出现。
  Editing free text in the annotations window updates the words on the page immediately, instead of waiting until the whole page finishes redrawing.
- 一个标签开着标注窗口时，到另一个标签确认手写签名，不会再被切回原来的标签。
  With the annotations window open on one tab, confirming a handwritten signature on another tab no longer switches back to the first tab.
- 标注编辑收在侧栏里，拖动主窗口时不会先消失，点文档也不会把它盖住。
  The annotation editor stays in the sidebar, so moving the main window no longer hides it, and clicking the document no longer covers it.
- EPUB 里单击标注不再进入编辑，也不会把它拖走。Ctrl+单击才进入编辑，之后才能拖动或拉缩放方块。
  In an EPUB, a plain click no longer edits or drags an annotation. Ctrl+click enters edit mode, and only then can the mark be dragged or resized.
- 暗黑主题下，PDF 的文字批注图标保持原来的黄底和深色图形。页面上只要有这种批注，原先整页的原色回贴会中断，图标就被反成浅色线。EPUB 本来就是原色。
  In a dark theme, a PDF text-note icon keeps its original yellow chip and dark glyph. A text note on the page used to stop the original-color restore for that page, so the icon was left as light lines. EPUB already kept the original color.
- 暗黑主题下手写签名跟着页面反色，黑笔变成主题文字色，浅底变成页面底色。文字批注、高亮、下划线、普通墨迹和印章仍保持原来的颜色。
  In a dark theme, a handwritten signature is recolored with the page: black ink becomes the theme text color and a light backing becomes the page color. Text notes, highlights, underlines, ordinary ink, and stamps keep their original colors.
- EPUB 的盖章和 PDF 用同一块章面：字留在红框里，整枚章按比例放进选中框，不再把文字拉变形后冲出边框。
  EPUB rubber stamps use the same artwork as PDF. The words stay inside the red frame, and the stamp keeps its proportions inside the selection box instead of stretching until the label spills out.
- PDF 的自由文本框可以在框内任意位置拖动，不用按住 Ctrl。四周的白方块整块都能抓住缩放，不再只有正中心几个像素有效。EPUB 原本就是这样。
  A PDF free-text box moves from anywhere inside it, without holding Ctrl. The whole white handle square resizes, not only a few pixels at its center. EPUB already worked this way.
- 暗黑主题下，文字批注、高亮、下划线、墨迹、印章这些标注保持原来的颜色。页面照常反色，标注不再被压暗或改成主题色。
  In a dark theme, text notes, highlights, underlines, ink, and stamps keep their original colors. The page is still recolored; the annotations are not darkened or shifted to the theme.
- Word 文档（doc、docx）的工具栏不再显示手写签名。EPUB 可以用同一个手写签名：画好或贴上图片后拖到页面上，和盖章、墨迹一样记在旁边的标注里。
  The handwritten-signature toolbar button is hidden for Word documents (doc, docx). The same command works in EPUB: draw or paste a signature, then drag it onto the page. It is stored with the other ebook annotations, the same way stamps and ink are.
- 文字批注的黄底色块本来就是同一大小。问号、插入、钥匙、换段和折角按便笺、段落符的外框放大并居中，线宽不变。插入的横杠加宽，避免只剩一条细线。
  The text-note chips were already one size. Help, insert, key, new paragraph, and the caret are scaled and centered to the note and paragraph box, at the same line weight. The insert mark’s bars are wider so it is no longer a thin stroke.
- 标注编辑窗口里可以直接改这一条的作者，只改当前标注。以后新建用的默认作者在选项 → 阅读 → 标注里填写：留空用 Windows 用户名，填 `(none)` 则新建时不写作者。不用再改设置文件。
  The annotation editor can change the author of the current mark only. The default for new annotations is set in Options → Reading → Annotations: empty uses the Windows user name, and `(none)` leaves new annotations without an author. The settings file does not have to be edited.
- 评论、新段落、插入符、插入、问号和钥匙的线条收细，粗细和浓淡向便笺的边、段落符的笔画看齐。便笺和段落符仍是原来的实心图形。
  Comment, new paragraph, caret, insert, help, and key use a finer line, matched to the note’s border and the paragraph mark’s strokes. The note and the paragraph stay the previous solid drawings.
- 右键菜单里不再单列插入符。它改成文字批注的一种图标，和批注、问号、便笺放在一起，仍是黄底色块上的细折角。
  Caret is no longer its own item in the right-click menu. It is an icon of the text note, next to comment, help, and note, and still a thin chevron on the color chip.
- 右键删除标注后，标注马上从页面上消失。页面还在后台重画，但不用再等那一两秒才看到它没掉。
  Delete Annotation takes the mark off the page immediately. The page still redraws in the background, without leaving the mark on screen until that finishes.
- 画完墨迹、直线、方框或圆后，笔迹留在页面上，不再先消失再等页面重画完才回来。
  After drawing ink, a line, a square, or a circle, the stroke stays on the page. It no longer vanishes until the page finishes redrawing.
- 右键菜单可以删掉光标下的签名和其他标注，不必先进入编辑。删除用的是右键时的位置，不再看菜单弹出后的鼠标。
  Delete Annotation on the right-click menu removes the signature or other annotation under the cursor without entering edit mode. It uses the right-click position, not where the mouse is after the menu opens.
- 工具栏侧栏按钮的提示改为「显示侧栏」。它开关的是整条侧栏，不只是书签。
  The toolbar sidebar button tooltip now says “Show Sidebar”. The button toggles the whole sidebar, not only bookmarks.
- 画完方框、圆、直线、墨迹、高亮和文字批注后，标注直接留在页面上，不再自动进入编辑。印章、签名和自由文本仍会进入编辑，方便接着调整。
  After drawing a square, circle, line, ink mark, highlight, or text note, the annotation stays on the page and is not opened for editing. Stamps, signatures, and free text still enter edit mode so they can be adjusted.
- 插入符改成和便笺同一套：22 点圆角色块，上面是细折角，线宽与问号、便笺相同。颜色跟便笺一样，默认是黄底深色图形。不再是又宽又扁的蓝色开口折线，也不是粗黑的实心折角。
  The caret matches the note: a 22pt rounded color chip with a thin chevron at the same line weight as the question mark and the note. It uses the note color, a yellow chip with a dark glyph by default, instead of a wide blue stroke or a heavy filled wedge.
- 文字批注的七个图标换成细线图形：圆角色块上画批注、问号、钥匙、换段、段落、插入和便笺，不再是黑框黄底里的实心小图案。色块铺满原来的方框，图形再大一号：批注在页面上是 22 点，原来是 16 点。段落是实心段落符。便笺是圆角页面加三行字。打开已有文件时按新样子显示，不改文件里存的外观，改过图标或颜色之后才会写回去。
  Text notes use a new set of line icons: comment, help, key, new paragraph, paragraph, insert, and note, drawn on a rounded color chip instead of a filled pictogram in a black frame. The chip fills the old square, and the mark is one size larger on the page: 22pt, where it was 16pt. Paragraph is a filled pilcrow. Note is a rounded page with three lines. Existing files show the new marks without rewriting the stored appearance; the file changes only after the icon or color is edited.
- 电子书上画完墨迹、方框、圆或直线后，笔迹留在页面上，选中虚框同时出现。不再整页重画，红线不会先消失再回来。
  After drawing ink, a square, a circle, or a line on an ebook, the stroke stays on the page and the selection frame appears with it. The page is not rendered again, so the mark no longer vanishes and then comes back.
- 画方框、圆、直线和墨迹时，拖动中的线就是松手后的颜色和粗细。方框和圆的线画在框内，位置和落笔后一样，不再是半透明的橙色预览。
  While drawing a square, circle, line, or ink mark, the preview uses the color and thickness of the finished stroke. Square and circle lines sit inside the drag rectangle, in the same place as after the pen lifts, instead of a translucent orange preview.
- 墨迹、直线、方框和圆圈在拖动时是多细，松手后还是多细。不再按固定 1 磅写进页面，放大阅读时落笔不会突然变粗。
  Ink, line, square, and circle keep the thickness shown while dragging. The stroke is no longer stored as a fixed 1pt, so it does not jump thicker when the pen lifts on a zoomed page.
- Ask AI 改到左侧栏，和书签、缩略图、收藏同一排。选中文字后点 Ask AI 会打开这一页并在当前文档里继续问，不再弹出大聊天窗。翻译仍是选区旁边的小弹窗，里面只显示译文，不重复原文，也没有输入框。
  Ask AI is a page in the left sidebar, next to bookmarks, thumbnails, and favorites. Choosing Ask AI on a selection opens that page and continues the conversation for the current document, instead of a large chat popup. Translate stays a small popup beside the selection. It shows only the translation, not the source text, and it has no input box.
- 查找固定在工具栏最右侧，不再是中间的放大镜，也不再弹出贴在按钮旁的小条。空着显示「在文档中查找…」和放大镜；输入后显示当前/总数、上一个、下一个、详细搜索和清除。Esc 回到文档并保留关键词，× 才清除。↗ 打开原来的悬浮搜索窗，关键词跟着走。SearchUIFloating 为 true 时 Ctrl+F 仍打开这个窗口；为 false 时只把焦点放到工具栏搜索框。搜索算法没有改。
  Find sits at the right end of the toolbar. The middle magnifier and the small overlay next to it are no longer the entry. Empty, it shows “Find in document...” and a magnifier; with a query it shows the count, previous, next, detailed search, and clear. Esc returns to the document and keeps the query; × clears it. ↗ opens the existing floating search window with the same query. When SearchUIFloating is true, Ctrl+F still opens that window; when false, Ctrl+F only focuses the toolbar box. The search engine is unchanged.
- 手写签名的纸面和笔迹跟随四套主题。暖色是米色纸深色字，纯白仍是白纸黑字，两套暗色是深色纸浅色字。放进 PDF 的仍是透明底上的黑字。
  The handwritten signature pad uses the theme for paper and ink: warm beige with dark ink, white paper in the white theme, and a dark sheet with light ink in both dark themes. The stamp stored in the PDF stays black ink on a transparent background.
- 拖动标注时，签名、图章、形状、线条和墨迹跟着光标走，松手才写入页面。不再用那个闪烁的黑色方块来标落点。
  Dragging an annotation moves the signature, stamp, shape, line, or ink with the cursor. The page is updated on mouse-up, without the flickering black square that only marked the drop point.
- 识别目录对话框里，「从正文生成目录」下面的说明按旁边按钮留出的宽度换行，整句都能看见，不再只剩一行、后半句被挡住。
  In the recognize-TOC dialog, the note under Generate TOC From Body wraps in the width beside the button, so the whole sentence stays visible instead of a single clipped line.
- 识别目录对话框里，「从正文生成目录」只比文字略宽一点，圆角不再压住字。「AI 检测目录页」和「手工指定目录页」保持原来的宽度。
  In the recognize-TOC dialog, Generate TOC From Body is only slightly wider than its label, so the rounded ends no longer sit on the text. AI Detect TOC Pages and Specify TOC Pages stay at their previous width.
- 页面带有 90° 或 270° 旋转时，手写签名图片不再被转着放上去。未旋转的页面仍按原样。
  A handwritten signature image stays upright on a page whose /Rotate is 90° or 270°. Pages without that rotation are unchanged.
- 暗黑主题下，识别目录对话框在缩略图出来前，页码说明和页码输入框不再是两道白条，改成和对话框一样的暗底，文字能看清。
  In a dark theme, the TOC-page label and page field in the recognize-TOC dialog are no longer two white bars before the thumbnails appear. They use the dialog's dark fill, and the text stays readable.
- 护眼暖色主题的菜单仍由系统绘制。白底和悬停都换成工具栏暖色，鼠标移过不会再跳回白块。箭头、勾选和子菜单结构不变。纯白和暗色主题不动。
  Warm-theme menus stay system menus. The white fill and the hover both use the toolbar warm color, so moving the pointer does not turn a row white. Chevrons, checks, and submenu structure stay as the system draws them. White and dark themes are unchanged.
- 工具栏在打开/打印、前进、旋转、缩放和标注之间有浅分隔线。翻页和历史连在一起，目录、版式和旋转连在一起，缩放和字号连在一起。
  The toolbar has light separators between open/print, forward, rotate, zoom, and annotations. Page turns and history stay together, bookmarks with layout and rotate stay together, and so do zoom and font size.
- 护眼暖色主题下，对话框按钮不再用纯白，改成和底色接近的米色，圆角外面也不再留一圈白边。纯白主题仍用系统按钮。
  In the warm theme, dialog buttons use a beige fill close to the dialog instead of pure white, with no white rim outside the rounded face. The white theme keeps the system button.
- Ask AI 选中的原文改成一行带引号的浅色提示。回答里的列表缩进收短，段与段、列表、小标题的间距分开。发送箭头改细，不再比输入文字更抢眼。
  Ask AI shows the selection as one light quoted line. Lists in the answer indent less, and paragraph, list, and heading gaps are distinct. The send arrow is a thin stroke, quieter than the input text.
- Ask AI 的回答直接铺在窗口上，不再套一层输入框；问题框和发送合成一条，发送是箭头，空内容时变淡。
  Ask AI answers sit on the popup surface instead of inside a field box. The question and send share one composer; send is an arrow that stays muted while the box is empty.
- 在页面上右键可以打开空的 Ask AI，不附带页面或选中文字，也不自动发问。
  Right-clicking the page opens an empty Ask AI panel, without attaching the page or the selection and without sending a question.
- 选区、查找和朗读共用一条高亮高度。高级设置 FixedPageUI.SelectionHeightRatio 为 0.5–1.5，默认 1.35，越小越薄。
  Selection, find, and read-aloud share one highlight height. FixedPageUI.SelectionHeightRatio is 0.5–1.5, default 1.35; smaller values make the band thinner.

## 3.7.38 (2026-10-04)

- 暗黑主题下调整标注大小，不再留下原来图形或选框的残影。
  Resizing an annotation in a dark theme no longer leaves a ghost of the old shape or of the selection frame.
- 裁剪窗口的尺寸文字保持一行，直接画在对话框底色上，不再垫一层窗口背景色，并和「向右转」拉开距离。
  The size line in the crop window stays on one line, drawn on the dialog color with no window-background plate under it, and with space after Rotate Right.
- 拖动标注外框时，圆、方块等图形跟着外框走，不再等整页重画完才跟上。
  While dragging an annotation frame, the circle, square, and other shapes stay with the frame instead of waiting for the whole page to redraw.
- 记住的签名图片改存到 sumatrapdfcache 子目录，不再直接放在程序数据目录里。以前放在外面的图片仍能读到，下次保存会挪进去。
  The remembered signature image is stored in the sumatrapdfcache folder, not directly in the program data directory. A picture left outside is still read, and the next save moves it in.
- 没有配置翻译接口时，划词翻译直接打开浏览器，不再先闪一下翻译窗口。
  With no translation API configured, translating a selection opens the browser directly, without flashing the translation window first.
- 暗黑主题下拖动标注不再卡住，窗口也不再整屏闪。页面重绘还在进行时，不再让窗口干等，也不再把工具栏和页面一起擦掉重画。
  Dragging an annotation in a dark theme no longer freezes the window or flashes the whole window. A page redraw that is still running no longer blocks the window, and the toolbar is not erased along with the page.
- 手写签名可以用手机照片。在签名窗口里选文件、粘贴，或从微信拖进来。裁剪窗口里可以左转、右转，没有调整尺寸，打开时高度约为屏幕的三分之二。路径空着时，保存会先弹出文件对话框。白纸由系统自动去掉，签名窗口没有深浅滑块。按钮是「打开图片」。签名窗口和裁剪窗口的外框跟随四套主题，签字区仍是白纸。按住拖动放到页面上。
  A handwritten signature can be a phone photo. Pick a file, paste, or drag it in from WeChat on the signature window. The crop window can rotate left or right, has no resize control, and it opens at about two thirds of the screen height. Save asks for a file when the path is empty. The paper is removed automatically, with no darkness slider. The button says Open Image. The signature window and the crop window follow the four themes around the paper, and the writing area stays white. Hold and drag to place it on the page.
- 翻译弹窗点到窗口外面会关掉，和查词一样。
  The translation popup closes when you click outside it, the same as word lookup.
- Ask AI 的回答一次性画到窗口上，窗口不再先闪一下再变高。
  An Ask AI answer is drawn in one step, so the window no longer flashes before it grows.
- 工具栏和页面菜单可以手写签名：写一次，按住拖动确定大小。放上页面后即处于编辑状态，可以拖动和缩放。点页面空白处退出编辑。签名和其他标注一样，不必按住 Ctrl 才能点选。按住 Ctrl 再单击仍会打开标注栏。
  The toolbar and the page menu can add a handwritten signature: draw it once, then hold and drag to set its size. It is selected as soon as it is placed, so it can be moved or resized. Clicking empty page leaves edit mode. A signature is selected with a click, the same as other annotations, without holding Ctrl. Ctrl+click still opens the annotation editor.
- 缩放标注时，双箭头的正中落在外框线上。拖动外框时，框里的图形会跟着刷新，不再一直停在松开鼠标之前的样子。
  When resizing an annotation, the center of the double-arrow stays on the frame. The shape inside the frame keeps updating during the drag instead of waiting until the button is released.
- 工具栏上的手写签名改为羽毛笔图标。线条粗细与旁边的标注按钮一致，图形略收进按钮里。
  The handwritten-signature toolbar button is a quill. The stroke matches the other annotation buttons, and the drawing sits a little inside the button.
- 盖章从工具栏拿掉，仍可在页面右键菜单里使用。
  The stamp button is no longer on the toolbar. It remains in the page context menu.

## 3.7.37 (2026-10-04)

- 打开文件时粘贴、或从资源管理器拖入超过 260 个字符的路径，不再把文件名截断后提示找不到文件。
  Pasting or dropping a path longer than 260 characters no longer cuts off the file name and reports that the file is missing.
- 暗色匹配主题下，半透明渐变和带蒙版的图在变色之后仍按原来的透明度合成。
  In dark Match-theme, translucent gradients and masked images keep their transparency after recoloring.
- 从光标处朗读时，点在英文单词的任意字母上，都从该单词的开头读起。汉字仍从点中的那个字开始。
  Read aloud from the cursor starts at the beginning of an English word, whichever letter was clicked. A Chinese character still starts at the character that was clicked.
- 查找界面打开时，滚动条左侧留一条位置刻度。蓝色是全部命中，橙色是当前命中。关掉查找后，页面宽度恢复。
  While the find UI is open, a position strip sits beside the scrollbar. Blue ticks are every hit, and the orange tick is the current hit. Closing find gives that width back to the page.
- 连续视图里，触控板不足一格的滚动按像素累计。鼠标滚轮一格仍按行滚动，滚到头会翻页。
  In continuous view, a precision-touchpad delta smaller than one notch accumulates into pixels. A full mouse-wheel notch still scrolls by lines, and turns the page at the edge.
- 暗色匹配主题下，叠在整页照片上的切片、文字和色块保持原色。章节首页的云朵和标题阴影不再被抠成黑块，白色标题不再反成深色；地图上的地名和图例也能看清。
  In dark Match-theme, slices, text, and shapes laid on a full-page photo keep their original colors. Chapter-opener clouds and title shadows no longer turn into black blots, and a white title stays white. Place names and legends on maps stay readable.
- 暗色匹配主题下，放在白色方块上的纯色圆章、渐变按钮等平面图形，即使被切成几块，周围的白底也会抠掉，不再留下白色矩形。
  In dark Match-theme, the white square around flat color art (a badge disc, a gradient button) is knocked out even when the art is sliced into pieces, so no white rectangle is left.
- 暗色匹配主题下，奶油色整页底变暗之后，叠在上面的徽章、标题板和按钮条会带上同一块奶油色。这些切片里的纸色会一起抠掉，不再留下白色圆角卡片或色条。
  In dark Match-theme, after a cream full-page background turns dark, flattened badges, title plates, and button strips that still carry that cream have the paper knocked out, so no white rounded card or bar is left.
- 暗色匹配主题下，浅黄、高亮一类彩色底如果保持原色，落在上面的字和线也不反色。黄底黑字的导读栏不再变成黄底白字。
  In dark Match-theme, when a light chromatic plate (a yellow sidebar, a highlight) keeps its original color, text and strokes on it stay original too. Black type on a yellow Guide-to-Reading bar is no longer inverted to white.
- 暗色匹配主题下，课文里整页奶油色若是矢量铺底，叠在上面的标题板、卡片框也会把纸色换掉。Visual Summary 后面不再留一块浅色圆角底。
  In dark Match-theme, when a chapter wash is a cream vector fill, title plates and card frames on it also remap that paper. The light rounded block behind Visual Summary is no longer left as-is.
- 暗色匹配主题下，彩色边框里的课文白纸会换成主题底色，字改成浅色。不再整页保持原样。
  In dark Match-theme, the white paper inside a colored textbook frame becomes the theme background and the type goes light, instead of leaving the whole page in its original colors.
- 收藏夹标题超出宽度时，行尾显示省略号，和书签栏一样。
  A favorite title that does not fit ends with an ellipsis, the same as a bookmark.
- 切换标签时，PDF 内嵌音频会暂停，和朗读、EPUB3 内嵌音频一样。回到该标签后可以接着播。
  Switching tabs pauses PDF embedded audio, the same as read-aloud and EPUB 3 embedded audio. Coming back to that tab can resume it.
- 没配火山翻译或 AI 接口时，划词翻译发给网页 AI。密钥被拒绝时也一样。
  When Volcengine Translate and the AI API are not set up, translating a selection sends it to the web AI. An authorization failure does the same.
- 书虫这类整页漫画，每一幅图单独成页，图和下一幅之间不再夹一页空白。
  Full-page comic panels, such as in the Bookworms omnibus, each stay on their own page, with no blank page between them.
- 朗读时点其他目录条目会留在那一页。要回到朗读位置，用朗读条上的跟随按钮。
  During read-aloud, choosing another bookmark stays on that page. The Follow button on the read-aloud bar returns to the spoken place.
- 侧栏标题上书签、缩略图、收藏三个图标的间距是 4 像素。
  The Bookmarks, Thumbnails, and Favorites icons in the sidebar title are 4 pixels apart.
- 主页封面的选中框再向外移开一点，不再贴着封面的灰影。
  The home-page cover selection box sits a little farther out, clear of the cover's gray shadow.
- 明亮主题下，主页和侧栏缩略图的选中框改成低饱和的灰蓝。
  In light themes, selection boxes on the home page and sidebar thumbnails use a muted slate blue.
- 主页第一行缩略图的选中框上边也会画出来。
  The selection box on the first row of home-page thumbnails includes its top edge.
- 主页缩略图的选中框画在封面外面的底色上，封面是蓝色时也能看出已选中。
  A selected home-page thumbnail draws its box on the page background outside the cover, so a blue cover still shows as selected.
- 主页列表的选中框左边也会封上，缩略图不再盖住这一条边。
  The home-page list selection box includes its left edge. The thumbnail no longer covers that side.
- 删除文件的确认框跟界面语言走，标题、说明和「是」「否」都使用当前语言。
  The delete-file confirmation follows the interface language, including the title, the message, and Yes and No.
- 主页右键会弹出菜单。列表方式下，暗色选中框留在本行内，与相邻条目分开。
  A right-click on the home page opens its menu. In list view, the dark-theme selection box stays inside its row and clear of the next row.
- 单页显示时，在页面两侧空白处右键，菜单与点在纸面上相同，包括当前页的收藏和在光标位置创建批注。
  In single-page view, a right-click in the blank area beside the page shows the same menu as a click on the page, including that page's favorite and creating an annotation at the cursor.
- 折叠或展开书签后，暗色选中框仍框住整行，不再只在左边留一条。
  Collapsing or expanding a bookmark keeps the dark-theme selection box around the whole row.
- 选项里「延迟加载未激活的标签页」默认关闭。
  Options defaults Lazy-load inactive tabs off.
- 目录栏标题左侧是书签、缩略图、收藏三个图标，点一个就在同一栏里切换。当前看的是哪一种，记在这份文档上，换标签会恢复。没有目录时书签图标变灰；没有页面时缩略图图标变灰。右侧关闭叉和窗口、标签页是同一套细叉。
  The sidebar title has Bookmarks, Thumbnails, and Favorites icons. Clicking one switches that column. The view is remembered per document and restored when switching tabs. Bookmarks is dimmed when there is no table of contents. Thumbnails is dimmed when there are no pages. The close mark on the right is the same thin glyph as the window and tab close buttons.
- 缩略图点一下跳到那一页。上色和印刷目录确认页的缩略图相同，跟当前正文的主题颜色走，底部只标数字页码。印刷目录确认页的缩略图同样只标数字。流式 EPUB 用已经排好的页，不为缩略图重算页数。加载时在后台出图，格子不跟着晃，当前页不变时也不把列表拽回去。
  A thumbnail click jumps to that page. Colors match the printed-TOC page picker, following the open document's theme colors, and the tag is the page number alone. The printed-TOC picker uses the same number. Reflowable EPUBs use the pages already laid out. Thumbnails render in the background while loading, so the grid does not shake, and the list is not pulled back while the current page stays the same.
- 暗色主题下，工具栏按钮按下或保持选中时的底和边，跟侧栏收藏星标选中时一样，比原来更清楚。
  In dark themes, a pressed or checked toolbar button uses the same well and edge as the selected Favorites star in the sidebar.
- 暗色主题下，书签和收藏的悬停会像亮色那样把整行变色。书签提示只在标题被栏截断时出现。
  In dark themes, bookmark and favorites rows change color on hover the way they do in light themes. A bookmark tip appears only when the title is cut off by the column.
- 收藏栏标题右侧是加号和减号，位置、大小、笔画和颜色与书签栏的展开、收起箭头相同，只有提示，没有悬停底色。加号把当前页加入收藏，减号去掉当前页的收藏；选中了某一条时减号删这一条。书签和缩略图不显示这两个按钮。侧栏的关闭叉在书签、缩略图、收藏下都关掉这一栏，悬停不再画红圈。
  The Favorites title has a plus and a minus in the same place, size, stroke, and color as the bookmark expand and collapse arrows. They show a tip only, with no hover well. Plus adds the current page. Minus removes that page's favorite, or the highlighted row when one is selected. Bookmarks and thumbnails do not show those buttons. The sidebar X closes the column from bookmarks, thumbnails, and favorites, and no longer draws a red circle on hover.
- 向右拖收藏夹分隔条时，新露出的一竖条会马上用侧栏底色补上，页面跟着走，不再闪一条黑带。
  Dragging the Favorites splitter to the right fills the newly uncovered strip with the sidebar color immediately, and the page moves with it, so a black band no longer flashes there.
- 收藏列表的悬停和选中，在四种主题下都跟书签条目同一套：整行底色、暗色选中框，文字不改成系统蓝底白字。打开收藏不会自动圈住第一行，选中框左边是连上的。点一行就跳到那一页，侧栏仍停在收藏；点展开按钮只展开。截断标题的提示在条目右下一点，样式和配色与书签提示相同。右键是「从收藏中删除」。
  Favorites rows use the same hover and selection as bookmark entries in all four themes: full-row fill, a dark-theme selection box, and text that stays off the system blue highlight. Opening Favorites does not select the first row, and the selection box includes its left edge. A click on a row jumps to that page and leaves the sidebar on Favorites. The expand button only expands. A truncated title's tip sits just to the lower right of the row, with the same look as a bookmark tip. Right-click offers Remove from favorites.
- 书签、缩略图、收藏都有搜索框。书签和缩略图共用一次按标题的搜索，切换时文字和筛出来的页都留着。缩略图只显示标题对得上的那些页。收藏按名称另筛。
  Bookmarks, thumbnails, and favorites each keep a search box. Bookmarks and thumbnails share one title search; switching keeps the text and the matching pages. Thumbnails show the pages of the matching headings. Favorites filter by name on their own.
- 主页支持 Ctrl+单击加减、Shift+单击连选、Ctrl+A 全选。搜索框有焦点时 Ctrl+A 仍只选中搜索文字。右键在多选上可以全部打开、全部移出历史，删除文件只确认一次。
  The home page supports Ctrl+click to toggle, Shift+click to select a range, and Ctrl+A to select every file. With the search box focused, Ctrl+A still selects only the search text. A right-click on a multi-selection can open all, remove all from history, and delete files with one confirmation.
- 主页和文件菜单的「删除文件」会先确认，文件进入回收站。取消则不动。「从历史记录删除」和 Del 不确认。
  Delete File on the home page and in the File menu asks first, then moves the file to the Recycle Bin. Cancel does nothing. Remove From History and Del do not ask.
- 设置 → 阅读字体里的西文、中文正文字体，改成和其他对话框一样的小窗口：标题栏可以关闭，搜索框下面是字体名单，滚动条只在名单上，底部是确定和取消。单击只选中，确定或双击才换字体。每一行用该字体画自己的名字，颜色跟着当前主题。
  Settings → Reading Font opens Western and CJK body fonts in a dialog with a title bar, a search box, a font list whose scrollbar stays on the list, and OK and Cancel. A click selects a row; OK or a double-click applies it. Each row is drawn in that font, and the window follows the current theme.

## 3.7.36 (2026-10-02)

- 查词、划词工具栏、朗读条、命令面板、文档属性、标签组、截图、图片裁剪，以及烘焙、提取、压缩、加密这些 PDF 窗口，都按所在屏幕的缩放显示。拖到另一块屏幕时会跟着变。
  Lookup, the selection toolbar, the read-aloud bar, the command palette, document properties, tab groups, screenshot, image crop, and the PDF bake, extract, compress, and encrypt windows follow the screen they are on, and update when dragged to another screen.
- 翻译和问问 AI 浮层按所在屏幕的缩放显示文字和窗口大小。拖到另一块屏幕时会跟着变。
  The translation and Ask AI popup sizes its text and window for the screen it is on, and updates when dragged to another screen.

- 选区工具栏点「复制」后，选区高亮会消失。查词、翻译、问问 AI 的窗口关掉后，打开它们时的那一段选区也会消失。
  Copy on the selection toolbar clears the highlight. Closing Lookup, Translate, or Ask AI clears the selection those windows were opened with.
- 切换明亮/暗黑主题时，翻译和问问 AI 浮层先把窗口和里面的文字框准备好，再和主窗口一起换上新颜色。
  Switching light and dark prepares the translation and Ask AI popup first, then paints it together with the main window.
- 第一次打开问问 AI 后再切换明亮/暗黑主题，界面不再卡住十几秒。回答框只改滚动条颜色，不再套用整套 Explorer 主题。
  Switching light and dark after opening Ask AI for the first time no longer stalls. The answer box only restyles its scrollbar, instead of loading the full Explorer text-services theme.
- 暗黑主题下，翻译和问问 AI 的正文区、输入框更贴近浮层底色。「发送」平时与浮层同色，只留淡边，悬停时再铺浅底。
  In dark themes, the translation and Ask AI text areas and the input sit closer to the popup background. Send matches that background with a light border, and fills only while hovered.
- 划词翻译的译文和问问 AI 的回答比界面字体大 2 磅。标题、按钮、原文摘录和输入框仍用界面字体。
  The translation and the Ask AI answer are two points larger than the UI font. The title, buttons, source excerpt, and input stay at the UI size.
- 选项 → AI 的模型是一个普通输入框，旁边的「选择」向 API 查询名单，在可滚动的列表里点一个填回去。名单里没有的模型仍可直接输入。列表上方可以按名称片段搜索。语音合成、语音识别、实时语音、图片生成和向量模型不列入名单。
  Options → AI keeps the model as a plain text field. Choose asks the API for names and fills the field from a scrolling list. A name that is not in the list can still be typed. A search box above the list filters by part of a name. Speech synthesis, speech recognition, realtime audio, image generation, and embedding models are left off the list.
- 划词翻译目标语支持多国语言（简繁中文、英、日、韩、法、德、西、俄等）。自动模式跟随界面语言，源语与目标相近时对调（中英日韩）。
  Selection translate supports many target languages (Simplified/Traditional Chinese, English, Japanese, Korean, French, German, Spanish, Russian, and more). Auto follows the UI language and flips when the source matches (Chinese, English, Japanese, Korean).
- 选项对话框把「OCR 和 AI」拆成「OCR」和「AI」两个分类。OCR 管扫描识别和智能目录详细程度；AI 管 Ask AI、划词翻译和 API。
  Options splits OCR and AI into two categories. OCR covers scan recognition and smart-contents detail; AI covers Ask AI, selection translate, and the API.
- 划词翻译：选区工具栏和菜单增加「翻译」。优先火山翻译；未配置或失败时，若已配置 AI API 则用大模型只出译文；都没有则提示去配置，菜单里的 Google / DeepL 网页翻译仍可用。目标语默认跟界面语言，源语接近目标时在中英之间对调（`TranslateTargetMode`：`auto` / `ui` / `zh` / `en`）。
  Selection translate: the selection toolbar and menu have Translate. Volcengine is preferred; if it is missing or fails and an AI API is configured, the model returns a translation only. With neither, the panel asks you to configure settings; Google / DeepL web translate remain in the menu. The target language follows the UI by default and flips between Chinese and English when the source matches (`TranslateTargetMode`: `auto` / `ui` / `zh` / `en`).
- Ask AI：已配置 AI API 时在应用内浮层对选区问答，不再默认打开浏览器；未配置 API 时仍打开豆包 / DeepSeek / ChatGPT 网页。浮层可继续追问当前选区。
  Ask AI: with an AI API configured, questions about the selection open an in-app panel instead of the browser. Without an API, Doubao / DeepSeek / ChatGPT web chat is unchanged. The panel can continue the conversation for the current selection.
- 连续模式下改缩放（如工具栏「页宽连续」、适合宽度 / 页面、开关侧栏或改窗口大小导致的重新适配）不再跳到页面中下部或别的页：以页面为锚点保持位置，从单页切换过来时停在本页顶端。PDF、EPUB 等固定版式文档都受益。
  Changing zoom in continuous mode (Fit Width and Continuous toolbar button, Fit Width / Fit Page, or a refit after toggling the sidebar or resizing the window) no longer jumps to the middle of the page or to another page. The position is kept relative to the page; switching from single page keeps the page top in view. Applies to PDF, EPUB and other fixed-layout documents.
- 选项 → AI 的火山 Secret Key 旁增加「测试」按钮，直接显示火山返回的错误码和信息。
  Options → AI has a Test button next to the Volc Secret Key; failures show Volcengine's error code and message.
- 翻译 / 问答浮层：修复点关闭会退出程序；标题栏可拖动，右下角可调大小，按内容自动长高；显示语向和引擎（火山 / AI）；一键复制译文；回车发送、Esc 关闭，输入时不再触发阅读器快捷键；未配置 AI API 时给出可点击的去设置提示；四个主题配色统一；AI 回答的 Markdown（标题、粗体、列表、引用、代码、表格）按格式显示。
  Translate / Ask AI panel: closing it no longer exits the app. Drag by the header, resize from the bottom-right, and it grows with its content. It shows the language direction and engine (Volcengine / AI) and has Copy. Enter sends and Esc closes; typing no longer triggers reader shortcuts. Without an AI API, a clickable hint opens settings. Colors match all four themes. AI answers render Markdown (headings, bold, lists, quotes, code, tables).
- 页内喇叭只负责播放。正在播放时再点同一只喇叭会从头再放，不再停止。停止仍用朗读条或工具栏。
  An in-page speaker only starts playback. Clicking the same speaker while it is playing starts the clip again instead of stopping. Stop with the read-aloud bar or the toolbar.
- 暗色模式下，教材整页的奶油色底图会换成主题背景，正文仍是矢量浅字，彩色标题和地图保持原色。取样不再只看图像顶部的灰条，所以这类底图不会整页留在浅色上。
  In dark mode, a textbook's full-page cream plate becomes the theme background. Body text stays vector and light, and colored headers and maps keep their colors. Sampling covers the whole image, so a gray band at the top no longer leaves the page in its original colors.
- 暗色模式下，雾、雪、白毛这类高调照片保持连续色调，不再被当成扫描件做成只有黑白的剪影。页边和正文仍是深底浅字，空白竖条和正文扫描不受影响。
  In dark mode, high-key photographs such as fog, snow, and white fur keep their tones instead of being flattened into a black-and-white silhouette. Page margins and body text stay light on the dark page. Blank gutters and text scans are unchanged.
- 暗色模式下，抠图的淡色边缘会沿物体收完，杯口这种弯过去的一圈不再因为路程稍长被切掉一块。紧贴文字的灰色描边不会被收进去，标题和正文仍是深底浅字。
  In dark mode, a pale cut-out edge is followed for the whole connected object, so a curved rim such as the lip of a glass is not clipped where the path runs long. Gray pixels touching body text are left alone, and headings stay light on the dark page.
- 暗色模式下，抠图伸出照片密实区域的淡色边缘（玻璃杯沿、蛋壳、玻璃盘角）仍保持原色，不再被切掉后反成黑块。页面空白和正文文字不受影响。
  In dark mode, pale edges that stick out of a photo, such as a glass rim, an eggshell, or a glass-dish corner, stay in their original color instead of being clipped and inverted to black. Page margins and body text are unchanged.
- 暗色模式下，同一行并排的抠图不再合成一个大框。较矮的那一张不再把另一张多出来的一截（如毛衣袖口）切出去反色，高光也不会被反成黑块。上下叠在一起的同一张照片仍合成一个框。
  In dark mode, side-by-side cut-outs on the same row stay separate rectangles. The taller one is no longer clipped where the shorter one ends, so a strip such as a sweater cuff is not inverted and its highlights do not turn black. Stacked slices of the same photo still merge into one rectangle.
- 选中的英文带上句号、逗号这类标点时，查词不再变灰，标点会自动去掉。查词窗口外观不变；双击释义或例句里的英文单词会改查这个词，没有悬停提示。
  Look Up stays available when a selected English word includes a period or comma; that punctuation is removed. The lookup window looks the same. Double-clicking an English word in the definition or example looks that word up, with no hover cue.
- 内嵌录音的喇叭在句末、后面没有正文时，高亮绑到喇叭前面的文字，不再从喇叭往下找而把前面的句子丢掉。喇叭后面还有正文时，仍从喇叭所在位置开始。
  When an embedded-audio speaker sits at the end of the text and nothing follows it, the highlight follows the words in front of the icon. A speaker that still has text after it starts the highlight there.
- EPUB 改变字号后直接停在当前阅读窗口第一行的文字上，重排过程中不再先闪出封面。
  Changing the EPUB font size stays on the first line of the current reading window. The cover is not shown while the book reflows.
- 选项里的朗读页不再有中文速度、英语速度和内嵌速度。语速只在朗读条上调整。
  The Read Aloud settings page no longer has Chinese speed, English speed, or embedded narration speed. Speed is changed on the read-aloud bar.
- 朗读条可以拖到页面上的其他位置。这次显示期间停在拖到的地方；关掉后再打开，回到底部居中。位置不写入设置。
  The Read Aloud bar can be dragged elsewhere on the page. It stays there while it remains open. The next time it opens, it sits at the bottom center again. The position is not saved.
- 「自动识别没有文字层的扫描页面」（`AutoOcrScanPages`）系统默认改为开启。设置里没有这一项时生效；已经保存为关闭的保持关闭。
  Automatically OCR scanned pages (`AutoOcrScanPages`) now defaults to on when the setting is missing. A saved off value stays off.
- 有声书倍速与朗读语速对齐，最慢一档为 0.25x（朗读条）。
  Narrated-book speed matches the Read Aloud range. The slowest preset is 0.25x, on the bar.
- 有内嵌录音的 PDF（喇叭、Sound / RichMedia / Screen）用朗读条做整页播放：播放、暂停、倍速、上下一页录音。工具栏上的喇叭在这一页有录音时也播放这段录音。喇叭后面还有正文时，高亮从喇叭图标所在的位置开始；句末喇叭绑到前面的文字。跳过图下较小的说明和页边页码；录音按语音能量对齐剩下的正文，句间停顿不会把高亮提前推走。没有文字层时先识别这一页。
  PDFs with embedded audio use the Read Aloud bar for page playback: play, pause, speed, and previous or next page recording. The toolbar speaker plays that recording when the page has one. When text follows the speaker, highlight starts there; a speaker at the end of the text follows the words in front. It skips smaller captions under pictures and page numbers in the margin. The clip is aligned to the remaining text by speech energy, and pauses do not push the highlight ahead. A page with no text layer is recognized first.
- 朗读条倍速改为点开菜单直接选择，系统语音和有声书都从 0.25x 到 2x，不再逐档循环。菜单底色跟浮层一样，随暖色、白色、Dracula、纯黑四种主题变化。
  The Read Aloud bar speed opens a menu. Text-to-speech and narrated books both offer 0.25x through 2x. The menu background follows the floating panels in Warm, White, Dracula, and Black.
- 朗读条中文「跟随」与同一行的图标、倍速垂直对齐。汉字字面偏高，绘制时下移约一字高的十分之一。关闭按钮改用与播放图标同尺寸的叉，不再用标题栏那个更大的叉。
  The Read Aloud bar Chinese Follow label lines up with the icons and speed. Han glyphs sit high in the em box, so the label is shifted down by about a tenth of the font height. The close button uses the same-size X as the playback icons, not the larger title-bar X.
- 选项对话框左侧分类：行距略加大；选中框上下留白一致，字不再贴着下沿。
  Options categories on the left have a little more space between rows. The selection box pads the label equally above and below.
- 查词喇叭按当前朗读模式发音，不再改掉后面的朗读音色。在线多语言（如 Brian）查没有音标的词时，不再先切到已保存的本地英文女声；系统默认、本地中英、在线中英也只使用该模式自己的音色。下一次朗读会把合成器设回当前模式。
  The dictionary speaker uses the active Read Aloud voice and no longer leaves a different voice selected. With Online multilingual (for example Brian), a word with no phonetic no longer switches to a saved local English voice. System default, local bilingual, and online bilingual each use only that mode’s voice. The next Read Aloud chunk restores the configured voice.
- 修复教材 PDF 矩阵外括号再次显示为普通方括号（[#35](https://github.com/dengxibo/sumatrapdf-plus/issues/35) 回归）：`ABCDEF+Symbol` 子集名仍走内置 Base14 Symbol，不用 Windows Symbol.ttf。
  Fix matrix outer brackets again rendering as plain square brackets ([#35](https://github.com/dengxibo/sumatrapdf-plus/issues/35) regression): subset names like `ABCDEF+Symbol` use built-in Base14 Symbol, not Windows Symbol.ttf.

- 选项对话框「OCR 和 AI」页恢复「自动识别没有文字层的扫描页面」。打开后，遇到没有文字层的扫描版 PDF 会自动打开自动 OCR。
  Options → OCR and AI again has Automatically OCR scanned pages. When on, opening a PDF with no text layer turns Auto OCR on.
- 书签栏较窄时，放不下的标题都在末尾加省略号，不只选中的那一行。能完整显示的标题不加。
  When the bookmark column is narrow, every title that does not fit ends with an ellipsis, not only the selected row. Titles that fit are unchanged.
- 暗色主题下拖书签分隔条时，选中条目的框右边会被藏滚动条的遮罩盖住一竖。这条竖线改画在遮罩左缘上，框保持闭合。
  In dark theme, dragging the bookmark splitter hides the scrollbar with a mask that used to cover the selected row's right stroke. That stroke is now drawn on the mask's left edge, so the box stays closed.
- 取词：英式和美式音标相同时只显示一次，不再出现 `/kɔːz/ /kɔːz/`。两边不同时仍都保留。
  Word lookup shows one phonetic when the British and American readings match, instead of `/kɔːz/ /kɔːz/`. Different readings are still both shown.
- 取词：一个词有多个词性时仍显示音标。多音字标签本身就是读音，不再重复一行。
  Word lookup shows the phonetic line when a word has several parts of speech. Polyphone tabs already show the reading, so that line stays hidden there.
- OCR 英文扫描页折行拼接时插入空格，双击取词和复制不再把 from/California 粘成一词。
  English OCR soft wraps insert a space, so double-click lookup and copy no longer glue fromCalifornia into one word.
- 选项对话框去掉「全文 OCR 模式」（与工具栏快速/精确重复）；OCR 页其余分区上移重排。
  Options no longer has Full-document OCR mode (toolbar Fast/Accurate already choose it). The OCR page is reflowed so nothing leaves a blank gap.
- 书签默认不换行；选项默认开启延迟加载未激活标签页。
  Bookmarks default to single-line titles. Options defaults Lazy-load inactive tabs on.
- Light-Warm 下选项对话框输入框改用主题米色，不再刺眼的纯白。
  On Light-Warm, Options dialog edit fields use the theme cream instead of pure white.
- 书签行距只收紧上下留白，字号与字体不变（仍比菜单略大 2 像素）。
  Bookmark row spacing is tighter via padding only; font face and size stay the same (still 2px above the menu size).
- 选项对话框「界面」页里，Theme 和 Default document colors 的下拉框同宽、左右对齐。
  On Options → Interface, the Theme and Default document colors dropdowns are the same width and line up.
- 书签分隔条：出现 ↔ 光标时按下就拖侧栏宽度。悬停范围与滚动条那条相同，不盖住滚动条滑块。
  Bookmark splitter: a press while the ↔ cursor is showing drags the sidebar width. The hover strip matches the scrollbar edge and does not cover the thumb.
- 选项对话框「OCR 和 AI」页里，AI 服务下拉框与分区底边留出空隙。
  On Options → OCR and AI, the AI service dropdown sits clear of the section border.
- 取词卡换词性时，上沿固定，只伸缩下沿。
  Switching part of speech on a word card keeps the top edge fixed and resizes the bottom.
- 朗读条「跟随」支持翻译（中文显示「跟随」）。朗读时页面仍会跟着读；你自己翻页或把正在读的文字滚出安全区后，跟随停下并出现「跟随」，系统语音和有声书一样。
  The Read Aloud bar Follow button is translated (Chinese: 跟随). Playback still turns pages to follow the text. Turning the page yourself, or scrolling the spoken text out of view, stops following and shows Follow, for both text-to-speech and narrated books.

## 3.7.35 (2026-09-30)

- 有声书跟读：SMIL 一段里按词高亮（按字母/汉字分时间），不再整段黄底。词级 SMIL 不变。
  Narration follow: inside a SMIL phrase the current word is highlighted by letter/character time, not the whole paragraph. Word-level SMIL is unchanged.
- 朗读条：播放中显示暂停图标；点倍速立刻作用于当前录音或系统语音。系统语音朗读（含暂停）不显示 ±10 秒，避免播放/暂停时控制条跳动。
  Read Aloud bar: Play becomes Pause while speaking; a speed tap applies to the current recording or text-to-speech right away. Text-to-speech (including while paused) does not show ±10 s, so the bar does not jump between play and pause.
- EPUB 3 有声书：从当前页或光标处开始，只在这一处有录音时放录音；没有录音的章节用系统语音从这里读，不再跳回第一章。
  EPUB 3 narration: start from the current page or cursor plays the recording only if that location has audio; later chapters without overlays use text-to-speech from here, and no longer jump to chapter 1.
- EPUB 3 有声书倍速增加 0.5x（朗读条和设置页），方便听慢一点。
  EPUB 3 narration speed presets include 0.5x on the bar and in Settings.
- 朗读统一：工具栏喇叭、菜单栏「朗读」和底部朗读条是同一套控制。书里有录音就放录音，没有就用系统语音。设置里新增「朗读」分类页（语音、语速、高亮色、自动跟随、是否使用书内录音和书内高亮色）。从当前页或光标处开始，在有声书里不再误走系统语音。
  Read Aloud is one feature: the speaker button, the Read Aloud menu and the bottom bar share the same controls. A book with recorded narration plays that audio; otherwise text-to-speech is used. Settings has a Read Aloud page (voice, speed, highlight colour, auto-follow, and whether to use the book's audio and highlight colour). Start from top or from the cursor no longer falls back to TTS on a narrated book.
- EPUB 3 有声书（Media Overlays）：书里自带真人朗读时，底部出现朗读条。点「朗读」或朗读条上的播放键，就放书里的录音，正在读的句子会高亮，页面自动跟着翻，一章读完接着读下一章。高亮颜色用书里定义的 `media:active-class`，没有就用朗读的黄色。朗读条上有上一句/下一句、后退/前进 10 秒、0.5–2 倍速和时间。手动滚走后停止跟随，点「跟随」或滚回来就接着跟。`linear="no"` 的章节不会被连播进去；没有录音的句子用系统语音读。录音只从书内读取，远程地址和指向书外的路径一律不放。普通 EPUB 不受影响。
  EPUB 3 narrated books (Media Overlays): when a book ships its own narration, a narration bar appears at the bottom. Read Aloud, or Play on the bar, plays the book's audio, highlights the sentence being read, turns pages to follow it and continues into the next chapter. The highlight uses the book's `media:active-class` colour, or the Read Aloud yellow. The bar has previous/next phrase, back/forward 10 s, 0.5–2x speed and elapsed time. Scrolling away stops following; Follow, or scrolling back, resumes it. Spine items with `linear="no"` are not played through; phrases without audio are spoken with text-to-speech. Audio is only read from inside the book: remote URLs and paths leaving the book are not played. EPUBs without narration are unchanged.
  播放中调字号会保留读到的位置；录音文件缺失的句子改用系统语音；读完后高亮消失，再按播放从当前页开始；窗口很窄时朗读条自动收起时间、倍速和 ±10 秒按钮；深色主题和近白色的出版方高亮色会自动调整，保证看得清。
  Changing the font size during playback keeps the position; phrases whose audio file is missing are spoken with text-to-speech; at the end the highlight is cleared and Play starts from the current page; in a narrow window the bar hides time, speed and ±10 s; dark themes and near-white publisher colours are adjusted so the highlight stays readable.
- 修复固定版式 EPUB 在渐进加载时追加的页面被排成 0×0、无法翻到（如 SVG 页）；平滑滚动遇到无法到达的目标位置不再一直空转。
  Fixed-layout EPUB: a page appended during progressive loading was laid out as 0x0 and could not be reached (e.g. an SVG page). Smooth scrolling no longer spins forever on an unreachable target.
- Ctrl+滚轮再次尊重高级设置：`ZoomIncrement = 0`（默认）按 `ZoomLevels` 档位步进；大于 0 时按该百分比相对缩放（并仍限制连滚过冲）。此前滚轮被写死为约 10% 相对缩放，改 `ZoomLevels` 无效。
  Ctrl+wheel again honors Advanced Options: `ZoomIncrement = 0` (default) steps through `ZoomLevels`; a positive value uses that percent relative zoom (still rate-limited). The wheel had been hard-coded to ~10% relative, so changing `ZoomLevels` did nothing.
- 提取目录：没找到印刷目录、自己输入页码后，网页 AI API 按钮也可点（以前只有网页 AI 那个键能用）。
  Extract TOC: after typing page numbers when no printed TOC was found, the web AI API button is enabled (previously only the web-AI button worked).
- 跟随主题：扫描标题上的色块不再被当成照片头发保护而留下；照片里的黑发仍然不涂成主题白。
  Match theme: fat scanned titles SharpDocument to theme white again, without undoing photo hair protection.

## 3.7.34 (2026-09-29)

- 跟随主题：RAZ 影棚绘本（如 Getting Dressed）不再因整页白底被当成连环画，黑发也不再被涂成主题白；动物园这类白卡动物图继续抠掉白底，浅色鳞片和毛边不会把整张卡退回白矩形。
  Match theme: soft studio photo books (such as Getting Dressed) are no longer treated as line art because of a full-page white mat, and dark hair is no longer painted theme-white. Zoo-style animal cards still knock out the white mat; light scales and fur AA no longer abort the cutout back to a white rectangle.
- Explorer 里 PDF 文件关联图标改用与 epub/chm 同风格的 `pdf-32bit` 色带图标，小尺寸不再糊成一团（issue #83）。
  The PDF file-association icon in Explorer uses the same sash-style `pdf-32bit` artwork as epub/chm, so it stays readable at 16–32px (issue #83).
- AI 提取目录：可配置网页 AI API（密钥用 Windows DPAPI 加密存放）；新增 AutoOcrOn 等设置；对话框底栏按钮按翻译文案自动加宽，并显示应用图标。
  AI TOC: optional web AI API profiles with keys stored via Windows DPAPI; AutoOcrOn and related settings; footer buttons size to their translated labels, and the dialog shows the app icon.
- 连续适合页面时，向上滚轮翻到上一页底部。以前 `GoToPrevPage(bottom)` 把整页高度加在上一页顶上，视口仍停在当前页。
  In continuous fit-page view, wheel-up lands on the bottom of the previous page. `GoToPrevPage(bottom)` used to add a full page height to the previous page top and leave the view on the current page.
- 跟随主题白底 flood：泡沫高光、填色矩形与椭圆照片不再被内部 flood 啃掉；啃边的户外场景会 abort，影棚白卡仍可抠底。
  Match-theme white-mat flood: foam highlights, filled rectangles, and ellipse/circle photos are not chewed by an interior flood; nibbled outdoor scenes abort while studio cards still knock out.
- 智能反色：人脸粘贴用带边距的 landmark 框，侧脸鼻子和低头的眼睛不再留下反色缺口；教材布局大图跳过重 remap，远距离目录跳转优先渲染当前页。
  Smart invert: face paste uses padded landmark bounds so profile noses and looking-down eyes are not left inverted; layout-textbook photos skip heavy remaps, and far TOC jumps prioritize the visible page.
- 发布构建复制 OCR 侧车时一并带上人脸模型文件。
  Release builds that copy the OCR sidecar also include the face-model files.

## 3.7.33 (2026-09-28)

- 魔法棒（增强显示）按下去只记在当前这本书上。关掉再打开，淡色扫描书还是按下的，别的书还是关的。换一本书，按钮跟着那本书变。
  The Enhance Display wand stays with the book it was pressed on. After a restart, a pale scan is still on and other books stay off. Switching books follows that book's own state.

- 暗黑主题的智能反色翻到新图片更快。以前每张图都要对每个像素做一整套颜色换算，照片还要逐块找人脸。现在同一套主题色只换算一次，后面的图查表；找人脸的几块同时进行。人脸仍按原来的方式保留原色。翻回已经看过的页还是用缓存。
  Smart invert in a dark theme turns onto a new picture faster. Each picture used to convert every pixel, and a photo also scanned for faces one block at a time. One theme palette is converted once and later pictures look it up; the face scan runs several blocks at once. Faces still keep their original color the same way. A page already seen still comes from the cache.

- 套装电子书里，点目录会跳到另一本书。目录页码是按大纲顺序存的，建侧边栏时每个条目把序号加了两次，越往后越对错位。维京传奇的书名页因此打开了失落的古城。同一套书里重复的「书名页」「版权页」也会串到后面的书。
  In a boxed-set ebook, a contents entry could open a different book. Page numbers are stored in outline order, but building the sidebar advanced the index twice per entry, so later entries read the wrong page. The Viking Sagas title page therefore opened Lost Cities. Repeated entries such as title page and copyright page in the same set jumped ahead the same way.
- 页面已经完整显示在窗口里时，滚轮一格翻一页。以前只有「适应宽度并连续」或「适合单页」按下时滚轮才翻页；两个都没按下（常见的是单页但不是适合页面，或连续但不是适应宽度）时，滚轮不动，只能拖右侧滚动条。页面比窗口高时，滚轮仍在页内滚动，滚到底再进入下一页。
  When the whole page already fits in the window, one wheel notch turns a page. Previously the wheel turned pages only while Fit Width and Continuous or Fit a Single Page was pressed. With neither pressed (single page at another zoom, or continuous but not fit width), the wheel did nothing and only the right scrollbar moved. A page taller than the window still scrolls inside the page, then continues to the next page.
- 自动 OCR 不再因为文件是扫描件就自己打开。工具栏上的开关完全手动，开或关记在这份文档上，下次打开还是这个状态。别的文档不受影响。
  Automatic OCR no longer turns itself on for a scanned PDF. The toolbar switch is manual, and its on or off state is stored with that document, so reopening it keeps the same choice. Other documents stay unchanged.
- 暗黑主题里，文档颜色模式按钮右边多了一个三角菜单，用来选图片怎么处理。自动仍是现在的按图判断。另外两项是：图片保持原色，以及智能反色（色相不动，明暗改落到主题背景和主题文字上）。简单反色已去掉，以前选过它的会改用智能反色。浅色主题和「原版」不受影响。
  In a dark theme, the document color button has a menu for how pictures are treated. Automatic is still the current per-picture choice. The other two leave picture pixels unchanged, or smart-invert: keep hue and reseat lightness onto the theme background and theme text. Simple invert is gone; a saved choice of it becomes smart invert. Light themes and Original document colors are unchanged.
- 自动 OCR 只补文字，不再转动页面，也不再做倾斜校正。自己点的识别仍会转正。文件菜单里的「手动调整页面」可以按任意角度转动、左右或上下翻转，并裁掉转出来的空白三角。正好 90° 时只改页面旋转标记，批注跟着转；其他角度写进页面内容，批注留在原来的位置。
  Automatic OCR only adds text. It no longer turns a page or straightens a tilt. OCR you start yourself still does. Manually Adjust Pages can turn by any angle, flip horizontally or vertically, and crop the empty corners. A multiple of 90° only changes the page rotation flag, so annotations turn with the page. Any other angle is written into the page content, and annotations stay where they are.
- 电子书暗黑模式下，白纸上已经抠好的插图会去掉这层白底，底下露出页面背景。只有四边都是白纸、主体不贴边、轮廓清楚的图才会这样；版画、整幅照片和拿不准的图保持原样。
  In a dark ebook theme, a picture that is clearly a cutout on white paper loses that paper and shows the page background. Only a picture with white on all four sides, a subject that does not touch the edge, and a clear outline is changed. Engravings, full photos, and uncertain pictures stay as they are.
- 朗读菜单里的「在线多语言语音」分成选定和设置两项，和本地、在线中英双语一样。选定用当前多语言语音，设置里再换具体的声音。
  Read Aloud’s online multilingual entry is a choice plus a settings item, like the local and online English–Chinese modes. Choosing it uses the saved multilingual voice; settings picks which voice that is.
- 文档里表格右边的线和其余边一样，是完整的黑线，角上接齐。这条竖线画在格子外侧，裁在页边里时只剩半道灰线，横线还从它右边冒出去。
  A document table's right edge is a full black line and meets the corners, like the other sides. That stroke sits just outside the cell; clipping it left a gray half-line, with the horizontal rules sticking out past it.
- 电子书放大字体后，行末的字不再被切掉。页边裁剪用的矩形少算了左边距，每一行最右边大约一个字被裁没；字号保存着，所以重启也还是缺字。
  Enlarging the ebook font no longer cuts off the last character of each line. The page clip rectangle ignored the left margin, so about one glyph at the right edge was discarded. The font size is saved, so restarting did not bring that character back.
- 电子书里写在居中段落中的定宽插图会回到段落中间。改成块级显示之后，段落的居中只作用在说明文字上，图本身贴在左边。
  A fixed-width picture inside a centered ebook paragraph sits in the middle of that paragraph again. Making pictures block-level left the centering on the caption only, so the picture stayed on the left.
- 电子书插图不再被页边切开。图排在下一页开头时，上一页的下边距里以前会露出一条，翻过去又是同一张图的开头。
  An ebook picture is no longer sliced by the page edge. A figure that starts at the top of the next page used to leave a strip in the previous page's bottom margin, then appear again in full.
- 电子书里写死宽度的插图（`width="900"` 这类）会缩进版心，整张图都看得到。以前比页面宽的部分被裁掉，表格和示意图的右边显示不全。
  Ebook figures with a fixed pixel width (`width="900"`) shrink to the page, so the whole picture stays visible. The part wider than the page used to be clipped, which cut off the right side of tables and diagrams.
- 电子书的下划线、删除线和波浪线按每一行来画。换行的段落以前合成一个大框，线按整段高度来算，所以又粗，又只出现在最后一行。
  Ebook underline, strikeout, and squiggly marks are drawn per line. A wrapped paragraph used to become one box, so the stroke was as tall as the whole paragraph and showed up only on the last line.
- 电子书暗黑模式不再把插图涂成主题色。照片、线条图、表格图各不一样，整张换色会误伤。
  Dark theme for ebooks no longer recolors pictures into the theme colors. Photos, line art, and diagram images differ too much to recolor as a group.
- 扫描页 OCR 之后复制选中文字会进剪贴板。段落合并复制以前只在遇到换行标记时才写出文字，选区末尾那一段（常常是整段）被丢掉，剪贴板因此是空的。
  Copying a text selection on an OCR'd scan puts the text on the clipboard. Paragraph-merged copy used to emit text only at a line-break marker, so the tail of the selection (often the whole selection) was dropped and the clipboard stayed empty.
- 提取目录、校准书签时，书签栏底部不再露出一块白底。校准条还没出现时不再给它留空。
  While bookmarks are being calibrated, the sidebar no longer shows a white strip at the bottom. That space is reserved only once the calibration bar is visible.
- 对准印刷目录：页差显示完整数字（`+199` 不再被截成 `+1...`）。页脚页码和当前页相同、或大于 400 时仍保留。隔得很远的页面上重复出现的同一个数字（页眉）不再当成印刷页。
  Align printed TOC: the offset shows the full number (`+199` is no longer cut down to `+1...`). A footer folio is kept when it matches the viewer page or is past 400. A digit repeated on distant pages (a running header) is not used as the printed page.
- Word 正文标题会带上样式里的自动编号（`第1章`、`1.1`、`1.1.1`）。目录页上的条目不再混进侧边栏；同一标题上后加的书签也能跳到这一节。
  Word headings show the numbering stored on the style (`第1章`, `1.1`, `1.1.1`). Printed contents lines stay out of the sidebar, and a later bookmark on the same heading still jumps to that section.
- Word 正文里的目录页会画出标题和页码之间的点线（`........`），点击一条会跳到对应标题。
  A Word document's printed contents page draws the dotted leaders between each title and its page number, and clicking an entry jumps to that heading.
- 切换标签时不再崩溃：延迟加载和异步打开各持有一份阅读进度，完成加载时只应用一次。先前两处共用同一份状态，后一次在 `displayMode` 已被释放后仍去比较，触发访问冲突。
  Switching tabs no longer crashes. A lazy restore and the async open each keep their own copy of the reading state, and the load is finished only once. They used to share one `TabState`, so the second finish compared `displayMode` after it had been freed.
- 本地提取目录：`1.1` / `1.1.1` 挂在当前 `第N节` 下，没有节时挂在 `第N章` 下，再没有章时挂在 `附件N` 下。报告标题把章压到第 2 层时，`1.1` 不再和 `第1章` 并列。Word 与公文 PDF 同一套层级。
  Local TOC extract: `1.1` / `1.1.1` nest under the open `第N节`, otherwise under `第N章`, otherwise under `附件N`. When a report title already places the chapter at level 2, `1.1` is no longer a sibling of `第1章`. Word and official PDFs share this layout.
- 对准印刷目录：印刷页和 PDF 页中间显示页差（如 `+5`），箭头在数字下面，字号与页码相同。和上一行不同的页差用正文色，其余用灰色。没有印刷页时不显示页差。
  Align printed TOC: the gap between the printed folio and the PDF page shows the offset (for example `+5`), with the arrow under that number, at the same size as the page digits. An offset that differs from the previous row uses normal text; the others stay gray. Rows without a folio show no offset.
- 对准印刷目录：双击一条目录，在已经核对并发给 AI 的那几页目录里找这条标题，落到它所在的那一页，不再总是打开目录首页。底栏「目录页」和顶上的「目录」打开这份名单的第一页。扫描书只识别这几页，不重扫全书。
  Align printed TOC: double-click a row searches only the TOC pages already checked and sent to the AI, and opens the sheet that row is printed on. The bottom TOC-page button and the top Contents entry open the first of those pages. A scan OCRs just those sheets.
- 对准印刷目录：在一条目录上右键「后面都用这个页差」，只改这一条往下的 PDF 页，印刷页保持原样。每缺一页就多一段页差，不再收成全书一个页差，因此左边的印刷页仍与正文上印的页码一致。再缺一页时，在下一条不准的地方改一次 PDF 页，再点一次。改 PDF 页时如果读不到页脚，保留原来的印刷页。
  Align printed TOC: “Apply This Page Offset Below” changes only the PDF dests from that row downward and leaves printed folios unchanged. Each missing sheet adds its own offset instead of collapsing the book to one, so the left-hand folio still matches the number on the page. After another missing sheet, correct the next bad row and run the command again. Editing a PDF page keeps the existing folio when that page has no footer text.
- 对准印刷目录：导入时若后台正在识别同一页，保留该页，不再把正在渲染的页面拆掉（否则会在 `pdf_document_output_intent` 崩溃）。
  Align printed TOC: import keeps a page that background OCR is still rendering instead of dropping it, which crashed in `pdf_document_output_intent`.
- AI 目录：超过 10 张目录页时，每批只提取本批 JSON。复制回这一批后才发下一批，程序按顺序把各批条目接上，不再让 AI 合并（合并时会编造条目）。重新发送在等待下一批时不再使用已被关掉的对话框里的文件列表。
  AI TOC: when printed TOC pages exceed 10, each batch extracts only its own JSON. The next batch is sent after that JSON is copied back, and the app joins the items in order. The AI is not asked to merge them, because that step invented entries. Resend keeps its own copy of the page images, so closing the dialog during the wait between batches no longer crashes.
- 暗黑模式：黑白照片不再被当成教材投影底板整块涂成背景色。
  Dark mode: grayscale photos are no longer filled with the page background as if they were textbook drop-shadow plates.
- 对准印刷目录：校准栏并排两个页码框，中间用箭头连成「印刷页 → PDF 页」，去掉加减和栏头。空框里是浅色提示，悬停显示「印刷页码 / PDF 页码」。没有印刷页的行左框留空，点进去不会把 PDF 序号当成印刷页。改 PDF 页只改跳转目标，再按该页页脚回填或清空印刷页。
  Align printed TOC: each row is two page boxes joined by an arrow (printed folio → PDF page), with no plus/minus and no column header. An empty box shows a faint cue; hover names the field. A row with no folio stays blank on the left, so a click cannot treat the PDF index as a printed page. Editing the PDF box sets the dest, then fills or clears the folio from that page's footer.
- 对准印刷目录：定位把标题填进查询窗后立即开始搜索，并在当前页及之后的第一个命中出现时自动翻到该页（不必再按回车或点结果行）。
  Align printed TOC: Locate starts the search as soon as the title is in the find box, and jumps to the first hit at or after the current page as soon as that hit is found.
- 对准印刷目录：正文页脚被拆碎时，不再按「最长阿拉伯段」选主正文（书后技能/附录重印常更长），改为 TOC 之后最早命中；R1/R20 等handbook页脚忽略印刷目录点线假命中，取书后真实 folio；同名 R1 可共享目标；页码栏只显示印刷页/标签。
  Align printed TOC: when body footers fragment, use the earliest post-TOC hit (not the longest run — late skills reprints often win). R1/R20 handbook folios ignore printed-TOC leader-dot false hits and prefer the real end-of-book page; duplicate R1 rows may share one PDF dest. Page field shows printed folios/labels only.
- UI: page display filter (brightness / contrast / sharpness) is per-document and opened from the toolbar; paint-time only so sliders do not re-render. Presets: Reading / Scan / Reset. Saved on the file's `FileState` (`DisplayFilterBrightness` / `Contrast` / `Sharpness`). Does not affect print or copy-page-as-image.
  界面：页面显示滤镜（亮度/对比度/锐度）按文档保存，从工具栏打开；贴屏时套用，拖滑块不重渲染。预设：阅读优化/扫描件/重置。写入该文件的 FileState。不影响打印与复制页面图。
- UI: add `TabFontSize` (0 = follow UI font) and `TabBarHeight` (0 = automatic ~24 DIP) so the tab bar can be sized independently of global `UIFontSize`; exposed in Options → Interface → Tabs and toolbar.
  界面：新增 `TabFontSize`（0=自动）与 `TabBarHeight`（0=自动约 24 DIP），标签栏可单独调字号/高度；选项对话框「界面 → 标签页和工具栏」可改。
- office: honor Word table `trHeight` (atLeast/exact) as cell height floor so blank form rows are not hairline-thin; emit vertical `textDirection` cells one glyph per line; do not apply auto line-height &lt; 1 (crushed overlapping glyphs in form labels).
  Office：表格行高 `trHeight` 生效（空白表行不再挤成一条线）；竖排单元格逐字换行；自动行距小于 1 时不再压叠字形。
- office: 公文红头 that Word packs with `w:jc=right` + character scale (`w:w`) no longer wraps into a right-aligned mess; treat as a centered banner and fit one line. Large `w:ind left` fake-centering (文号 / 副标题) maps to true `text-align:center`.
  Office：红头用右对齐+字符缩放压成一行时，不再折成右对齐多行；按居中条幅拟合。文号等大 left 假居中改为真正居中。
- OCR: region select is a temporary tool — hold `Alt` and drag with the left mouse button (modifier only needed at mouse-down). Keyboard backup `Ctrl+Shift+X` (`CmdOcrRegion` / 框选识别); `Ctrl+Shift+O` kept for compatibility. Override via Advanced Settings → Shortcuts if needed. (`Shift`+drag remains document pan.)
  OCR：框选识别改为按住 `Alt` 拖框的临时工具（仅需在按下时按住修饰键）；键盘备用 `Ctrl+Shift+X`；保留 `Ctrl+Shift+O` 兼容。`Shift`+拖仍为文档平移。
- plugin: when launched with `-plugin` (Total Commander sLister / similar), do not flash a top-level window or steal focus before embedding; force off session restore / remembered files / update checks in plugin mode (fixes dengxibo/sumatrapdf-plus#32). Prefer [TCSumatraPDF](https://totalcmd.net/plugring/wlx_TCSumatraPDF.html) over the unmaintained sLister for F3 / Quick View.
  插件：`-plugin` 嵌入（TC sLister 等）时不再先闪一个独立窗口再嵌进去，也不抢 TC 焦点；插件模式关闭会话恢复/历史文件/自动更新（#32）。F3 / 快速查看更推荐用 TCSumatraPDF。
- automation: document DDE `Open` 5th arg `inCurrentTab=1` (replace file in the current tab); add `WM_COPYDATA` magic `'Opn2'` (`SumatraOpenCopyDataEx`) for Excel VBA / SendMessage to do the same without DDE.
  自动化：文档化 DDE `Open` 第 5 参数 `inCurrentTab=1`（当前标签页替换打开）；新增 `WM_COPYDATA` 魔数 `'Opn2'`，便于 Excel VBA 用 SendMessage 在当前标签页快速预览 PDF。
- office: when a run omits w:sz, resolve size from pPr rPr / paragraph style (basedOn) / Normal; set body CSS font-size from Normal (fixes 公文 recipient lines like 省政务服务办公室： rendering at 12pt while body runs are 16pt).
  Office：run 未写字号时从段落样式链解析；body 默认字号取自 Normal（修复主送机关等行偏小）。
- office: load `word/numbering.xml` and emit real list markers (`1.` / `（1）` / `一` / bullets) with left/hanging/firstLine indent instead of blind `<ul>` bullets; typed 一、/（一）/1. outline headings use `hN.Outline` so TOC keeps structure without enlarging/bolding body text; inherit \irstLine\ from paragraph styles (e.g. Normal) when the paragraph omits \w:ind\; map Word spacing/line to CSS margin and line-height.
  Office：读取 numbering.xml，按大纲生成真实编号与悬挂缩进（不再把 numPr 一律变成无心圆点列表）；正文里手打的一、/（一）/1. 仍进书签，但不改成放大加粗标题字号；段落未写缩进时继承正文样式的首行缩进；映射 Word 段前/段后/行距到 CSS。
- office: resolve Word table borders from `tblStyle` / `tblBorders` / `tcBorders` (`insideH`/`insideV`, `w:sz` → fractional pt) instead of forcing every cell to `1px` black; seal collapsed-border paint so shared edges do not leave 1px AA gaps.
- office: 落款 (agency + date): keep the block right-aligned, but center the shorter date line under the agency name (Word pads with spaces; we use `padding-right` after stripping).
  Office：落款靠右不变，日期相对单位名称居中（不再与单位右缘齐平）。
- office: do not inject Word `lastRenderedPageBreak` page `<div>`s mid-paragraph (orphaned font-size spans made continuation text shrink / change face); same rule as mid-table — MuPDF reflow paginates.
  Office：段落中间的 Word 分页标记不再插入 page `<div>`（会拆断字号/字体 span）；与表格内一样交给排版分页。
- office: skip empty Word spacer paragraphs (they painted a blank line); a paragraph that only holds `sectPr` is a section break — omitted `w:type` means next page, so the following block gets `page-break-before:always` (附件 starts its own page). Do not wrap the body in `lastRenderedPageBreak` page `<div>`s.
  Office：跳过空白占位段落（不再画出句中空行）；只含 `sectPr` 的段落是分节符，省略类型按下一页处理，下一块 `page-break-before:always`（附件另起一页）。正文不再包 `lastRenderedPageBreak` 的 page `<div>`。
- office: a short `2.` / `4.` line with a large `w:ind left` is a real list indent, not a fake-centered title. A second `3.` run packed into the same paragraph breaks onto its own line so 附件 items share one left edge.
  Office：短的 `2.`/`4.` 大左缩进是附件条目，不再当成假居中标题。同一段里后一个 `3.` 另起一行，附件条目左缘对齐。
- office: keep table-cell `w:ind left` (form header labels are centered that way) and drop the default cell padding that wrapped them; a fake-centered title that only slightly overflows the measure stays one line.
  Office：单元格保留 `w:ind left`（表头靠它居中），并去掉默认内边距以免表头换行；略超版心的假居中标题收成一行。
- office: honor `w:ind right` so a narrow line of `1. 2. 3. 4.` wraps one marker per line; drop tracking-shim spaces (negative `w:spacing`); do not center a `2025年 月 日` line that is positioned by left indent.
  Office：右缩进生效，`1. 2. 3. 4.` 各占一行；负字距的空格不再留洞；`2025年 月 日` 按左缩进靠右，不再居中。
- office: center text in the first two table rows (表头). Word fakes that with `w:ind left`, which stays stuck to the left once the cell width is a percentage; also vertically center those header cells.
  Office：表头两行文字水平、垂直居中。Word 用左缩进假居中，格子按比例变宽后字会贴在左边。
- office: leading spaces on a heading are the indent when `w:ind` is missing (`一、` / `二、` use four spaces; `三、` uses firstLine). Keep that width as `text-indent` after the spaces are stripped for the TOC.
  Office：一级标题有的用行首空格缩进、有的用首行缩进。空格被标题去掉后，`一、` `二、` 会比 `三、` 靠左。现在按空格宽度补回缩进。
- office: keep a blank paragraph's line spacing (落款后的空行) so 附件1 starts on the next page. Outline headings do not add extra margin, so the signature and date stay on the previous page. A sectPr paragraph is still a page break, not a blank line.
  Office：落款后的空行留出行距，附件1才换页。一级标题不再额外加段前段后，落款和日期留在上一页。分节空段仍是换页。
- office: do not paint blank paragraphs that sit in front of a 落款日期. Those gaps were pushing the date onto the next page, away from the unit name. Blanks after the date (before 附件) are unchanged.
  Office：单位落款和日期之间的空行不再撑开，日期不会被顶到下一页。日期后面、附件前面的空行仍保留。
- office: size a Word drawing from its `wp:extent` in CSS pt, not the bitmap pixels and not HTML width/height (those are read as pt and come out a third too tall). A scaled screenshot was filling most of a page and leaving 落款 alone on the next page.
- display: Deskew lives with OCR — toolbar OCR dropdown and the page context menu offer Deskew Page / Deskew All Scanned Pages; Recognize All can deskew before OCR (`OcrDeskew`, default on). Manual deskew marks the tab dirty (red dot) and bakes into the PDF on Save; it does not auto-save.
  显示：倾斜校正挂在 OCR 上——工具栏 OCR 下拉和页面右键提供「倾斜校正当前页 / 全部扫描页」；全文识别可先校正再认字（`OcrDeskew`，默认开）。手动校正会标脏（小红点），保存时写入 PDF，不会自动保存。
- display: View → Deskew Page straightens a slightly tilted scan (about 0.4° to 12°). Separate from 90° rotate and PDF `/Rotate`.
  显示：视图菜单「倾斜校正」把略微歪斜的扫描页转正（大约 0.4° 到 12°）。与 90° 旋转和 PDF `/Rotate` 分开。
- display: Ctrl+Plus and Ctrl+Minus zoom by 5% of the current zoom. The mouse wheel still uses ZoomIncrement, or the preset ladder when that is 0.
  显示：Ctrl+加号和 Ctrl+减号按当前缩放的 5% 步进。滚轮仍走缩放步长；步长为 0 时用原来的固定档位。
- office: keep Word heading and title font sizes. `h1 { font-size: 1.7em }` was wrapping form titles such as `党支部委员会…整改清单` onto a second line. Bold centered titles that are only a little wider than the page are fitted onto one line.
  Office：Word 标题不再被 HTML 的 h1 放大。加粗居中、略超页宽的表题（如整改清单）缩到一行，和 Word 一样。
- office: Word `.doc` / `.docx` can extract a sidebar table of contents the same way as PDF (menu and the empty-bookmark link). The result stays in the sidebar for this session; it is not written back into the Word file.
  Office：Word 的 `.doc` / `.docx` 也可以提取目录（菜单和「暂无书签」下的链接）。结果只留在本次侧栏，不写回 Word 文件。
- office: a later section with a different page size (函 portrait, 附件横表 landscape) keeps page 1 and lays the table on its own paper, so the grid is not squeezed until the cell borders disappear. The section after that横表 uses its own paper again, so a portrait 附件 title and a large image (QR code) stay on one page.
  Office：后面的节如果纸张不同（函是竖版、附件是横表），第 1 页保持竖版，表格按横表排，格子线不会被挤没。横表之后的节再换回自己的纸张，竖版附件的标题和大图（二维码）留在同一页。
  Office：图片按 Word 里的显示尺寸排。截图被放大后，落款和日期会单独掉到下一页。
- office: an attachment line like `2.` uses `w:ind` left+hanging plus spaces in that gap so the number lines up under `1.`. Stripping the spaces for the TOC must leave the gap.
  Office：函末「2.」用左缩进加悬挂，空格填在悬挂空隙里，这样才能和「1.」对齐。标题去掉空格后要把这段空隙留住。
- office: sidebar TOC from HTML headings (not Word's TOC field); promote centered 公文文头 (`关于…的函/通知/请示`) and Word Title/标题 to `h1` so the document title appears in 书签.
  Office：书签来自 HTML 标题层级（不是 Word 目录域）；居中公文文头与 Title/标题样式升为 h1，文头进入书签。
- display: Fit Content on fixed-page reflow (docx/EPUB) no longer zooms past Fit Page on sparse pages (e.g. a short table on page 2 looking suddenly huge).
  显示：docx/EPUB 等固定页高文档在「适合内容」下，稀疏页（如第 2 页短表）不再放大超过「适合页面」。
- office/TOC: drop blank Heading paragraphs from the sidebar (empty `<hN>` / whitespace-only outline titles); strip leading Word space-padding on real headings.
  Office/书签：空的 Heading 段落不再进侧栏；标题去掉 Word 前导空格填充。
- office: do not inject `lastRenderedPageBreak` page `<div>`s inside tables (was orphaning rowspan borders and breaking HTML); use MuPDF `overflow-wrap:break-word` (not unsupported `word-wrap`); stop rowspan row-height floors from shoving later rows; do not paint cell backgrounds over suppressed shared borders.
  Office：按 OOXML 解析表格边框（表样式 / tblBorders / tcBorders，含 insideH/V 与 w:sz→pt），不再给每个单元格强加 1px 黑边；折叠边框绘制时密封接缝，避免亚像素缺口。
  Office：表格内不再插入 Word 分页 `<div>`（会拆坏 rowspan、产生孤立竖线）；单元格改用 MuPDF 支持的 overflow-wrap；修正 rowspan 行高地板；背景不再盖住共享边。
- EPUB: fix HTML box generation depth accounting so deeply nested or very large single-spine chapters no longer leak parse depth (could truncate later content or fail hard during open). Soft-cap nest depth at 100 with a balanced hard limit.
- UI: fix Warm/Light theme white gap or stray frame line between the menu bar and toolbar (rebar always paints chrome background; frame erase no longer leaves unpainted strips).
- annotations: show a small note badge on highlights/underlines that have written contents, and mark them with ✎ in the annotations list (PDF and EPUB).
- options: expand the Options dialog into General, Interface, Reading, and Advanced categories, exposing commonly used settings without editing the advanced settings file.
- options: add OCR and AI settings, theme/document colors, dictionary, sidebar font, display quality, and expert window settings to the categorized Options dialog.
- settings: remove the redundant `Settings` / `Advanced Options...` menu; open the settings file from Options → Advanced instead.
- options: rename "Document colors" to "Default document colors" (toolbar still switches the current document).
- extract TOC: keep `关于印发…的通知` as the first bookmark and nest the attached 实施方案 under it (do not rewrite the notice into a duplicate plan title).
- extract TOC: fold a bare sheet title that repeats under a named `附件N-M` (e.g. `…报告（参考格式）` next to `附件2-1 …摘要`) into that attachment and drop trailing glued `摘要`.
- extract TOC: short complete outline titles under narrative 附件 (`二、评估方式和方法` / `四、评估结论` / `一、基本情况`) are not table-column cells; truncated first-column wraps (`一、实现人社数`) still are, and salvage must not revive them.
- extract TOC: after `（一）…4.` restart `1.` under the next `（二）` even when DP has not kept `（二）` yet; Mixed 附件 short `一、窗口设置` / `一、工作流程` stay as outline, not table cells.
- extract TOC: body `1.规范经办流程` is not a 函末 attachment index just because it ends with 流程 — only strong sheet names (`申请表` / `一览表`) or a matching 附件 title drop ArabicDot as 附件N.
- extract TOC: body cites like `按照…关于印发《他文》的通知（文号）要求` under a named 附件 must not become TOC parents of `一、`; do not strip the `按照…厅` lead-in into a fake notice title.
- extract TOC: bare `附表` after numbered `附件N` stays one unnumbered bookmark — do not invent `附表4` or glue table-header cells (`财政非税`) onto the sheet name.
- extract TOC: narrative 附件 member-unit spines (`三、省财政厅` … `二十五、商业保险公司`) are not table-column cells; salvage holes from `二、` to `二十、` and trailing `二十三`…`二十五`.
- extract TOC: OCR-glued 红头+文号 (`…厅文件` / `吉人社发〔2020〕25号`) before `关于印发…的通知` is stripped — 文号 is not a bookmark, and the mash must not parent `一、`.
- office: read-only viewing of classic `.doc` (via Microsoft Word COM → temporary `.docx` when Word is installed) and improved `.docx` HTML fidelity (images, bold/italic/underline, headings, lists, tables, font size/color). `.xls` / `.ppt` still unsupported.
- office: Word sidebar TOC from heading styles (including numeric styleIds via `styles.xml`) and named bookmarks; `_Toc*` anchors preserved for navigation.
  选项：将“选项”窗口扩充为“常规、界面、阅读、高级”四个分类，常用设置无需再手工编辑高级设置文件。
  EPUB：修复超深嵌套／超大单章 HTML 解析深度计数错误（此前会泄漏 depth，打开时可能截断或崩溃）。
  界面：修复 Warm/浅色主题下菜单栏与工具栏之间白缝或细框线（缩放时忽隐忽现）。
  批注：高亮/下划线若写了备注内容，页面上显示小便签角标，标注列表里带 ✎，便于区分摘抄与批注。
  设置：去掉菜单里重复的「高级选项…」，改从「选项 → 高级」打开设置文件。
  选项：将「文档颜色」改为「默认文档颜色」（工具栏仍负责切换当前文档）。
  提取目录：保留「关于印发…的通知」为第一条，实施方案挂在其下，不再把通知改写成重复的方案标题。
  提取目录：附件N-M 已带表名时，旁边重复的裸表名（如「…报告（参考格式）」）并入该附件，并去掉粘上的「摘要」。
  提取目录：附件正文里完整的短大纲（「二、评估方式和方法」「四、评估结论」）不当成表格竖列；截断的「一、实现人社数」仍丢掉，且补洞不再救回。
  提取目录：（一）…4. 后，下一节（二）下的 1. 要重启；Mixed 附件里「一、窗口设置」「一、工作流程」等短大纲保留。
  提取目录：正文「1.规范经办流程」不以「流程」结尾就当成函末附件索引；只有申请表/一览表等强表名或与附件同名才并进附件N。
  提取目录：附件正文里「按照…关于印发《他文》的通知（文号）要求」是引用依据，不得当成一、之上的大标题。
  提取目录：正文「附表」在附件N之后仍是一条无编号书签，不编成「附表4」，也不把表头「财政非税」粘进标题。
  提取目录：附件里成员单位职责「三、省财政厅」…「二十五、商业保险公司」不当成表格竖列；二→二十的空洞和二十三…二十五也要补全。
  提取目录：OCR 把红头「…厅文件」和文号粘到「关于印发…的通知」前时剥掉红头文号，文号不做书签，也不再当一、的父节点。
  Office：只读打开老版 `.doc`（本机装有 Word 时经 COM 转为临时 `.docx`）；`.docx` 显示更接近 Word（图片、加粗斜体下划线、标题、列表、表格、字号颜色）。`.xls` / `.ppt` 仍不支持。
  Office：侧栏目录支持 Word 标题样式（含 styles.xml 里的数字 styleId）和命名书签；保留 `_Toc*` 锚点便于跳转。

## 3.7.31 (2026-09-15)

- PDF repair: documents that require lenient page-tree recovery are now marked as repaired, forcing a full rewrite when AI TOC or other PDF edits are saved instead of producing an invalid incremental update.
  PDF 修复：需要宽容页面树恢复的损坏文档现在会标记为已修复；保存 AI 目录或其他 PDF 编辑时将强制完整重写，避免生成无效的增量更新。

- PDF tools: add a command for rotating a selected range of PDF pages.
  PDF 工具：新增旋转指定 PDF 页面范围的命令。

- Text copy: paragraph-merged copy is on by default (`CmdToggleOcrCopyMerged` in the OCR menu, setting `OcrCopyMerged`). Copying from OCR results or native-text PDF pages now merges soft-wrapped lines into coherent paragraphs while keeping true paragraph breaks, and a long wrapped title copies as a single line so it no longer truncates when pasted as a file name in Windows Explorer. Uncheck the menu item to restore the old line-per-layout behavior
  文本复制默认按段落合并（OCR 菜单「段落合并复制」，`OcrCopyMerged`）：OCR 结果及原生文字 PDF 复制出来的都是连贯段落，不再按版面逐行断开；折行长标题复制为单行，另存文件名时不会再被回车截断。取消勾选可恢复旧的逐行行为

- toolbar: fullscreen button moves to the far right (after Read Aloud)
  工具栏：全屏按钮移到最右侧（朗读后面）

- bookmarks sidebar: empty “No bookmarks / Extract Table of Contents” text no longer flickers when dragging the splitter
  书签栏为空时拖分隔条，「无书签 / 提取目录」不再闪抖

- extract bookmarks: unnumbered `附件` plus `浙江省…“一本账S1”` is the real attachment (including landscape vertical titles); if the form page has no title, reuse the 函末 `附件：…` name; nest `附件` beside `（一）`–`（四）`, not under the last point; 函末 `附件：…` stays a cite
  提取目录：单独一行「附件」和「浙江省…一本账」（横页竖排也能对上）收成附件标题；表页没有标题时用函末「附件：…」的名字；附件和（一）到（四）同级，不挂在最后一点下面；函末「附件：…」仍是引用

- extract bookmarks: page-top wrap of a 公文 paragraph (`财政局、…还应报送`, leftover `请各`) is not a heading; `（一）…年报，请各` keeps only up to 年报
  提取目录：公文换页正文（「财政局、…还应报送」、标题末「请各」）不当标题；（一）只收到「年报」

- extract bookmarks: `附件4` plus the large `…任务分工表` is the attachment title; table row `1 对照全国数据共享清单` and first-column `一、实现人社数` are not (including when sequence-gap salvage tries to revive them)
  提取目录：「附件4」跟大标题「…任务分工表」收成附件名；表里「1 对照全国数据共享清单」、竖列「一、实现人社数」不当标题（补洞 salvage 也不再救回）

- extract bookmarks: split 规章 title (`江西省…国有资产` + `配置管理暂行办法`) is joined; 附件一 with 第N章 nests under it and is not merged into a later form 附件1 (`年月日` / 审批表)
  提取目录：拆开的规章标题（「江西省…国有资产」+「配置管理暂行办法」）会拼回；附件一挂上第N章，不跟后面的表单附件1（年月日/审批表）合并

- extract bookmarks: 函/附件 multi-line titles (`关于征求《…` wrap, `附件1` + `…工作要点` + `（征求意见稿）`) stay one bookmark; lone `（征求意见稿）` is not a child; title years like `2026年工作要点` are not trimmed as 落款 dates
  提取目录：函和附件多行标题（「关于征求《…」换行、「附件1」+「…工作要点」+「（征求意见稿）」）收成一条；单独的「（征求意见稿）」不当子标题；标题里的「2026年工作要点」不再被当成落款日期裁掉

- fix crash: after reload, FreeNotVisible no longer calls PageVisibleNearby on a freed DisplayModel (invisible cache tiles cleared or dm nulled)
  修崩溃：重载后 FreeNotVisible 不再对已释放的 DisplayModel 调 PageVisibleNearby（不可见图块释放或清空 dm）

- extract bookmarks: pages that already have a file text layer, or finished OCR, are not OCR'd again during extract; if accurate stext drops CJK because Song is missing, fall back to plain stext; the printed-TOC unit suite runs only with `-extract-toc-debug` / `-extract-toc-bench`
  提取目录：文件已有文字层、或已经识别过的页，提取时不再重新 OCR；缺宋体时改用不依赖字框的文字层；日常提取不再跑目录单测

- home: header view/sort icons sit closer together and use the same 1px stroke / text color as the toolbar
  首页：列表/宫格和最近/最热两个图标收紧，线宽和颜色跟工具栏一致

- home: list search no longer flashes black when deleting the query (do not resize the canvas scrollbar during paint)
  首页：列表里删搜索字不再整屏闪黑（滚动条改在画完之后再调）

- home: file names use Medium (same band as thumbnail labels), not Semibold
  首页：列表文件名用 Medium，和缩略图标签同一档，不再用 Semibold

- home: pin icon is only slightly larger than the original 1024-viewBox size
  首页：图钉只比原来大一点点

- reopen: last file paints on the first frame after incremental relayout (recalc visible pages before the first paint)
  重开上次文件：增量重排后立刻算出可见页，不再先白屏、滚一下才出内容

- extract bookmarks: RAZ printed TOC keeps each row when the font bbox is 2–3× too tall; printed-page offset 0 is a real calibration
  提取目录：RAZ 小书印刷目录在虚高 bbox 时不再把相邻行粘在一起；页码偏移 0 算有效校准，不再当成没校准丢掉

- OCR: Auto OCR turns on by default only for image-only scanned PDFs; other PDFs and EPUB/MOBI/AZW stay off until you click the toolbar
  OCR：只有几乎没有文字层的扫描 PDF 才默认开自动 OCR；其他 PDF 以及 EPUB/MOBI/AZW 默认关，需手动点工具栏

- bookmarks: next/prev/calibrate/close header icons share one darker gray (not the faint close-X gray)
  书签栏：上一项/下一项/校准/关闭四个图标用同一套更深的灰

- bookmarks: tighter gaps between the next/prev/calibrate header icons; keep a wider gap before the close button
  书签栏：上一项/下一项/校准三个图标收紧，关闭按钮前仍留一点空隙

- home: search field uses the home UI font (slightly larger than menu type) and sits on the font line height so the query is vertically centered in the chrome
  首页：搜索框用主页字号（比菜单字略大），输入高度跟行高走，文字在圆角框里垂直居中

- home: restore the two icon toggles (list/thumbnails, recent/frequent); drop the “Recently Opened” dropdown and header “Open a document…” link
  首页：恢复两个图标开关（列表/缩略图、最近/最热），不再用「最近打开」下拉和顶栏「打开文档」

- extract bookmarks: `2、设区市负担…万元` stays in the outline even when the same page lists `附件2` and a later form is `附件2`; only 函末 `2.申请表` / `2.一览表` is the same item as that attachment
  提取目录：正文「2、设区市负担…万元」不要因为同页函末清单和后面的附件2就删掉；只有「2.申请表」「2.一览表」这种才和附件2是同一条

- extract bookmarks: `附件 2` (space before the digit) is attachment 2, not a second `附件1`; glue a following large `…填写规范` title; do not remap `附件1 年度考核登记表` onto that spec
  提取目录：「附件 2」中间有空格仍是附件2，不要并进附件1；下面大号「…填写规范」收成附件2的标题，不要把附件1的跳转改到这份规范上

- OCR toolbar: Auto-save (`CmdToggleOcrAutoSave`, setting `OcrAutoSave`, default off). When checked, Recognize All Scanned Pages overwrites the current PDF after the scan, and bookmark extraction writes the outline to disk
  OCR 下拉增加「自动保存」（`OcrAutoSave`，默认关）。勾选后，识别完全文会覆盖保存当前 PDF；提取目录也会写入文件

- extract bookmarks: drop a leftover `征求〈…要点` of the 函 title; cover-list `附件1 某某` and a later large `某某` become one `附件1` at the heading
  提取目录：函标题残片「征求〈…要点」不要；函末「附件1 某某」和后面大号「某某」合成一条「附件1」，跳到大标题

- extract bookmarks: 红头 `…领导小组办公室` is not part of the title — keep `关于印发《…》的通知` so the sidebar shows the notice, not the letterhead
  提取目录：红头「…领导小组办公室」不拼进标题，书签只留「关于印发《…》的通知」，侧栏先看见通知本身

- extract bookmarks: a 通知 may mix `一、` then `1.` with `三、` then `（一）`/`（二）` then `1.`; `1.12333电话` stays a list item under `（二）`, not a `1.1` sibling
  提取目录：同一份通知里，一、下面可以直接跟 1.，三、也可以先（一）（二）再跟 1.；「1.12333电话」仍是（二）下的条目，不当成 1.1 跟（二）平级

- read aloud: vertical books turn to the next page when TTS leaves the current one (column highlights stay mid-screen, so the old 78% Y threshold never fired)
  朗读：竖版读完当前页会翻到下一页（竖栏高亮一直在画面中部，原先按纵向 78% 跟读不会触发翻页）

- home: pinned list/thumbnail pushpins go near-black (near-white in dark chrome); idle pins stay mid-gray — not the theme link color
  首页：钉住的图钉变深（深色主题变亮），未钉住仍是中灰，不再用链接色

- extract bookmarks: official TOC titles drop the issuing-agency prefix (中共…人民政府 / …厅) so the sidebar shows 关于… / 印发… / 转发… first
  提取目录：公文标题去掉发文单位（中共…人民政府 / …厅），书签栏先显示关于… / 印发… / 转发…

- home: opening the tab only loads on-screen thumbnails and does not restat every history file (missing/network paths no longer freeze the UI)
  首页：点开只加载屏幕上的封面，不再对历史里每一项做磁盘探测（缺失/网络路径不再把界面卡死）

- OCR: vertical books stay upright — do not bake a 90° page rotate. Recognize tall columns (crop 90° CCW, right-to-left order) without transposing the page. Official landscape forms still stand up.
  OCR：竖版书不再被转 90°。按竖栏识别（裁块逆时针转、从右往左排），页面保持正立。公文横表仍会立起来。

- extract bookmarks: `1.…@qq.com` is a task line, not a `600mm` spec row — keep it under 四、 when 2. 3. are already there
  提取目录：1.…@qq.com 是事项，不是 600mm 规格行；四、下已有 2. 3. 时把这条 1. 补上

- extract bookmarks: 函末 `附件：报名表` is a cite — keep one later real 附件 heading, do not keep three copies or invent 附件2
  提取目录：函末「附件：报名表」是正文引用，只留后面真正的附件标题，不再留三份或编出附件2

- extract bookmarks: CID / missing-ToUnicode titles like 人汴 / 通亦 / 部11 are not 繁体 — OCR those pages and rewrite to 人社 / 通办 / 部门
  提取目录：人汴、通亦、部11 不是繁体，是字库 ToUnicode 对错了；这类页走 OCR，并改回人社、通办、部门

- extract bookmarks: 印发《方案》的通知 stays the first TOC item; do not rewrite it to the inner 方案 name
  提取目录：印发《方案》的通知仍作第一条，不再收成书名号里的方案名

- dark mode: newly drawn shapes, lines, and stamps appear immediately (drop the match-theme page bitmap when annotations change)
  暗黑模式：画完图形、线条、印章后马上显示（改标注时丢掉跟随主题的整页缓存）

- extract bookmarks: 3-line 意见 titles (`中共…人民政府` / `关于…` / `“一号…”的意见`) become the TOC root; do not treat the issuer line as 红头 or glue the date. CID `关千` / `［程` and a basename ending `（OA）` still count as that title; do not salvage `和自我革新相结合、` as `1.`
  提取目录：三行意见标题（中共…人民政府 / 关于… / “一号…”的意见）收成目录根；签发机关行不当红头，也不要把日期拼进标题。CID「关千／［程」和文件名末「（OA）」仍算这份标题；不要把「和自我革新相结合、」补成 1.

- OCR toolbar dropdown: OCR region, Recognize All Scanned Pages (Fast) / (Accurate). Fast / Accurate clear this session's OCR and re-recognize every page.
  OCR 下拉：框选识别、识别所有扫描页（快速）/（精确）。快速 / 精确会清除本次识别结果并重新识别全部页面。

- OCR: PP-OCRv6 Tiny/Small (Fast / Balanced / experimental Hybrid) with paired dictionaries; current page uses Small, full-document OCR uses Tiny. ONNX Runtime 1.20.x so RapidOCR v6 IR 10 models load without a header patch
  OCR：支持 PP-OCRv6 Tiny/Small（Fast / Balanced / 实验 Hybrid），识别模型与字典成对；当前页用 Small，全文用 Tiny。ONNX Runtime 升到 1.20.x，直接加载 RapidOCR v6 的 IR 10 模型，不再改模型头

- extract bookmarks: two 办法 in one PDF keep their own 附件1/2/3; landscape scanned 公文 body stands up with /Rotate 270
  提取目录：同一 PDF 里两份办法各自保留附件 1/2/3；横向扫描的办法正文用 /Rotate 270 立起来，不再侧着

- toolbar: stamp after the line tools — click to place a built-in PDF stamp (Draft by default; last type chosen in the editor is reused). Drag to size. Ctrl+click to keep stamping
  工具栏：画线工具后增加图章。单击盖系统内置图章（默认 Draft，编辑器里选过的类型会记住）。拖动改大小，Ctrl+点击可连续盖章

- extract bookmarks: restore missing English word spaces (ACupofCider → A Cup of Cider)
  提取目录：补回英文词间被 OCR 吃掉的窄空格，不再粘成 ACupofCider

- home: list-view filenames use the theme text color instead of washed-out gray
  首页：列表模式的书名用主题正文色，不再发灰发淡

- extract bookmarks: still find a printed Contents page when OCR glues "Contents" to the next title (ContentsA / TableofContentsACupofCider)
  提取目录：OCR 把 Contents 和下一条标题粘在一起时仍能认出印刷目录，不再整页漏掉

- extract bookmarks: if OCR/text exists but there is no printed TOC or chapter list, say so — do not tell the user to recognize text again
  提取目录：已经有 OCR/文字、只是没有印刷目录或章节标题时，直说无法提取，不再误报「请先识别文字」

- sidebar: dragging the TOC splitter keeps the last page on screen without flashing; full relayout runs on mouse-up
  拖目录分隔条时正文保留上一帧且不再闪抖，松手后再重排

- home: recently-opened toggle uses a stroke history icon (gap 9–11 o'clock, filled arrowhead, L-shaped hands, no white tile)
  首页：「最近打开」为描边历史图标：开口 9 点到 11 点、实心箭头、中间 L 形时针分针，无白底

- home: search matches the file name only, not folders in the path
  首页搜索只匹配文件名，目录名命中不算

- home: thumbnail search highlights stay inside the filename box (no stray yellow squares in an empty slot)
  首页：缩略图搜索高亮不出文件名框，不再在空栏里画出黄块

- home: list/grid and recent/frequent are icon toggles with tooltips
  首页：列表/缩略图、最近/经常打开都是图标开关，悬停有提示

## 3.7.30 (2026-08-25)

- home: thumbnail cards have pin/remove; right-click a card for Open / Show in folder / Pin / Remove; empty canvas offers Remove missing files from home (fixed-drive only). Thumbnails grow/shrink slightly to fill the window width (`HomePageThumbnailDx`)
  首页：缩略图可钉住/删除；右键打开、在文件夹中显示、钉住、从历史删除；空白处可清掉丢失的本地文件（U 盘/网络盘不算）。缩略图略微伸缩铺满窗口宽度（`HomePageThumbnailDx`）

- home: list rows are two-line (name / path + size); list covers fill the thumb box; header view toggle and title sit on one baseline; list pin/remove capsules match the page instead of flashing white
  首页：列表改成两行（文件名 / 路径+大小）；列表封面铺满缩略图格；顶栏视图开关和标题对齐；列表钉住/删除胶囊跟页面底色，不再刺眼白块

- fullscreen: Ctrl+Tab document switcher and Alt+Tab work again. Cover leftover Win11 tray widgets with a one-shot topmost bump instead of staying always-on-top
  全屏：Ctrl+Tab 文档切换浮层和 Alt+Tab 恢复可用。进全屏时顶一下托盘残留控件，不再始终置顶

- open: landscape 图解/PPT PDFs with `/PageLayout /TwoPageRight` no longer start in book view (cover in the right slot, looking like half a page). Automatic uses single-column until you pick facing/book yourself.
  打开：横版图解/PPT 若带了双页目录标记，不再一进来就是书籍模式（封面挤在右栏、只露半张）。自动布局改用单栏，需要双页再手动选。

- open: fixed-layout EPUB covers (`<meta viewport>` larger than the reflow page) no longer layout at the placeholder 750×1025 size while rendering at 1398×2000. Opening such a book uses fit-width so the cover fills the pane; fit-page still centers a cover that fits.
  打开：固定版式 EPUB 封面不再按占位页尺寸排、按真实 viewport 画。打开时用适合宽度铺满阅读区；适合页面时能放下的封面仍居中。

- dark match-theme: Word 红头/标题 that are a 2×2 color chip plus a glyph SMask remap like ink, instead of staying black (or stretching into a red smear)
  深色「匹配主题」：Word 红头/标题若是 2×2 色块加字形软遮罩，按墨色重映射，不再黑字叠黑底，也不再拉成一条红带

- extract bookmarks: born-digital PDFs parse the printed Contents in the front and stop; scans still OCR / search the rest of the book and may refine dests. Show progress immediately.
  提取目录：电子书只从前部印刷目录取书签，不再整本扫、也不做扫描书那套页码校准；扫描书仍可 OCR、往后找、再校准。一点就显示进度。

- save PDF changes: when the open file cannot be overwritten, write a sidecar next to it and replace after close — do not reopen `%TEMP%\smpXXXX.tmp` as the document
  保存 PDF：原文件被占用写不进去时，先写到旁边再替换回去，不再把 `%TEMP%\smpXXXX.tmp` 当成当前文档打开

- save searchable PDF: do not strip a page's visible text unless it is a scanned image; a text-only page kept its hidden OCR layer and looked blank
  保存可搜索 PDF：只有扫描图页才剥掉旧文字层。纯文字页以前会留下隐形 OCR，打开就是空白

## 3.7.29 (2026-08-24)

- sidebar splitter: live drag repaints the TOC tree, footer, and canvas immediately (no leftover bits / overlay scrollbar)
  拖侧栏分隔条时立刻重绘目录树、底部栏和画布，不再留下残影或旧滚动条

- dark theme: inverted scan paper keeps the theme background (Dracula `#282A36`) instead of sharpening to near-black
  深色主题：反色扫描页的纸色保持主题背景（Dracula 为 `#282A36`），不再被锐化成近纯黑

- enhance-mode: changing the printed page box or ± updates the dest immediately, same as Link
  对准印刷目录：改页码框或加减后立刻刷新 dest，再点标题跳到新页

- enhance-mode: Save shows a short notification after writing the PDF
  对准印刷目录：点「保存」写入后弹出提示

- enhance-mode: Link updates the bookmark dest immediately; clicking the title jumps to the new page, not the old outline URI
  对准印刷目录：点「关联」后立刻改 dest，再点标题跳到新页，不再走旧书签 URI

- enhance-mode: front matter (序, i, ii, A) shows the real page label, not a negative offset such as -3
  对准印刷目录：目录前的序等用原本的页码（i / ii / A），不再用 offset 算出的负数

- PDF TOC: hovering or clicking an item after extract/edit no longer crashes when the outline dest URI is stale (`strchr` on `(char*)-1`)
  PDF 目录：提取或改书签后悬停/单击不再因过期的 outline URI 崩溃

- enhance-mode: click a TOC title to jump to its dest page; double-click jumps to that entry on the printed contents pages. Page box, ±, locate, link, merge, and delete do not change the view
  对准印刷目录：单击标题跳到关联页；双击跳到它在印刷目录里的位置。页码框、加减、定位、关联、合并、删除不跳转

- extract bookmarks (books): `(144)` / `（155）` on a printed-TOC line is that entry's page, not a heading number, and is stripped from the title (right-column page still wins when both exist)
  提取书目录：`(144)` / `（155）` 是这条的印刷页，不当编号、不留在标题里（同一行右边还有页码时用右边的）

- extract bookmarks (books, phase 4): keep OCR x-gaps so a right-side page number stays its own span; printed 目录 can start later and continue across a couple of weak pages, and titles may wrap onto the next contents page; books with no printed TOC cluster large/bold body lines as headings (still ignore 公文 `一、`)
  提取书目录（第4阶段）：OCR 大间距把右侧页码拆成独立 span；印刷目录可出现在更后面、中间隔一两页插图也接着认，标题可折到下一页目录；没有印刷目录时按正文大字/加粗聚标题（仍不把公文的 `一、` 当书的骨架）

- extract bookmarks (books): `(144)` / `（147）` at the start of a printed-TOC line is a page number, not a heading number, and does not deepen the outline (公文 `(1)(2)` still does)
  提取书目录：行首 `（144）` 这类是页码，不当目录编号、不往下缩进（公文的 `（1）（2）` 仍是条款层级）

- PDF TOC: `Ctrl+B` with text selected inserts the new item as the first child if the current bookmark has children; otherwise as the next sibling (same level, immediately below)
  PDF 目录：选定正文后 `Ctrl+B`，当前条目有子项则作为第一条子项；没有则与当前平级、插在正下方

- PDF bookmark sidebar: drag drop line is indented to the target level. Dropping after an expanded item draws the line after its last child (sibling, before the next chapter), not under the title (which looked like first child)
  书签栏：拖放线按目标层级缩进。拖到已展开条目的「下面」时，线画在它整棵子树后面（并列、插到下一章前），不再画在标题底下（看起来像第一条子项）

- PDF bookmark sidebar / enhance-mode: merge or add a TOC item keeps the sidebar scroll and expand state (no jump back to the first row)
  书签栏 / 对准印刷目录：合并或添加一条后保留侧栏滚动和展开，不再跳回第一条

- PDF bookmark sidebar: clicking a selected title no longer starts rename (too easy to trigger). Use F2; double-click still jumps
  PDF 书签栏：再点已选中标题不再改名（容易误触）。用 F2；双击仍跳转

- enhance-mode: bottom **Save** writes bookmarks and stays in calibration; **Exit** leaves. Former labels were Write bookmarks / Cancel
  对准印刷目录：底栏「保存」写入书签后不退出；「退出」离开。原先是「写入书签」/「取消」

- enhance-mode: Link / Set to current page always updates the printed-page box, even when the row already had a number (a stale 56 no longer hides the pin)
  对准印刷目录：关联 / 关联到当前页会改印刷页框，已有数字（比如错的 56）也会被当前页覆盖

- enhance-mode: a TOC row with no printed page between neighbors (e.g. 160 / empty / 162) is filled as 161; Link writes that printed page even when PDF offset is not solved yet
  对准印刷目录：夹在 160 和 162 之间的空页码会补成 161；关联时即使还没算出 PDF 偏移也会写下印刷页

- bookmark sidebar: committing an in-place rename no longer reloads the tree inside TreeView_EndEditLabelNow (crash). Enhance-mode rename stays in the session until Save
  书签栏：就地改名不再在 TreeView_EndEditLabelNow 里重载目录（会崩溃）。对准印刷目录里改名只改会话，保存才落盘

- extract bookmarks: English `Table of Contents` / `Title .... 4` printed TOCs are handled as books, not skipped as “no headings”
  提取书签：英文 `Table of Contents` / `Title .... 4` 印刷目录按书处理，不再报「没有找到标题」

- enhance-mode / extract: dests that land on printed contents pages are cleared; locate skips the whole contents range, not just the first 目录 page
  对准印刷目录 / 提取：目的页落在印刷目录上的会清掉；定位会跳过整段目录页，不只是「目录」书签那一页

- book printed TOC: keep numbered rows that are full sentences ending with `。` (e.g. `4．电视中的“知心老师”…。`)
  书的印刷目录：带 `4．` 的完整陈述句不再因句号被当成正文漏句丢掉

- extract bookmarks / enhance-mode auto-verify: if nearby match and BM25 both miss, fall back to Find (same queries as the locate button)
  提取目录和自动核对：近页和 BM25 都找不到时，改用查找（查询和定位按钮一样）

- enhance-mode: click a TOC title to jump to its dest; double-click goes to that entry on the printed contents pages (not always the first contents page)
  对准印刷目录：单击标题去关联页；双击去它在印刷目录里的那一页（不再总是目录第一页）

- TOC numbering `1.` / `1.2.3` uses halfwidth dots (`1．2．3` → `1.2.3`)
  目录编号 `1.` / `1.2.3` 统一成半角点（`1．2．3` → `1.2.3`）

- enhance-mode: if BM25 cannot locate a heading, the locate button falls back to Find (same as Ctrl+F), trying the cleaned title then 12/8/6-glyph prefixes
  对准印刷目录：BM25 找不到标题时，定位按钮改用查找（和 Ctrl+F 一样），先搜去掉页码的标题，再试 12/8/6 字前缀

- enhance-mode: Ctrl+Z undoes the last TOC edit; Ctrl+Shift+Z / Ctrl+Y redo. Text fields keep their own undo
  对准印刷目录：Ctrl+Z 撤销上一步；Ctrl+Shift+Z / Ctrl+Y 重做。输入框里的 Ctrl+Z 仍只改文字

- enhance-mode: merge appends the next title and removes that bookmark (live apply no longer restores it from the old tree)
  对准印刷目录：合并把下一条标题接到本条后面，并删掉下面那一条

- enhance-mode: merge-row icon is a rounded square with up/down chevrons, same stroke weight as locate/link/delete
  对准印刷目录：合并按钮改为方框里上下箭头，粗细与定位/关联/删除一致

- enhance-mode: do not crash TOC custom-draw after write/reload when the calib session still pointed at a freed engine
  对准印刷目录：写入书签或文件重载后不再在绘制印刷页时访问已释放的引擎

- enhance-mode: Write Bookmarks keeps promote/demote/move nesting, not just page numbers
  对准印刷目录：写入书签会保存升降级、拖动后的层级，不只是页码

- enhance-mode: changing a printed page no longer blanks and rebuilds the whole TOC tree
  对准印刷目录：改印刷页不再整树清空重建，侧栏不再猛闪

- PDF bookmark sidebar: F2 in-place rename no longer jumps or flashes a system-white edit box
  PDF 书签栏：F2 原地改名不再错位抖动，也不再闪系统白底输入框

- enhance-mode: row buttons (locate / link / merge / delete / page ±) do not jump; only the title click does
  对准印刷目录：行内按钮（定位 / 关联 / 合并 / 删除 / 页码加减）不跳转，只有点标题才跳

- enhance-mode: locate (map-pin) only jumps; a separate link button pins the current view. Long titles ellipsize so they do not run under the row controls
  对准印刷目录：水滴只定位不改页，链条按钮把当前页关联到这条；标题单行截断，不叠在右侧按钮上

- enhance-mode: remove the Offset field; printed-to-PDF offset stays majority-voted from pinned rows
  对准印刷目录：去掉底部「偏移」；印刷页到 PDF 页仍按多数条目自动算

- enhance-mode: each TOC row has a locate button that finds the heading in the body (BM25) and pins that dest; the bookmark menu **Find TOC Item in Body** still jumps without changing the page
  对准印刷目录：每条目录右侧有「定位并关联」按钮，在正文里找到标题后钉上目的页；右键「在正文中定位」仍只跳转、不改页

- extract bookmarks writes the outline and stays in the normal TOC; 对准印刷目录 is opened only from the bookmark header or `CmdPdfTocCalibrate`
  提取目录书签后直接写入，不自动进入对准印刷目录；需要时再点书签栏按钮或命令手动进入

- bookmark header tooltip and Calibrate TOC Pages menu: 对准印刷目录; bookmark context menu puts Find TOC Item in Body above linking the current page
  书签栏图标提示和「校准页码」菜单改为「对准印刷目录」；书签右键「在正文中定位」排到「将第 N 页关联到选中的目录」上面

- PDF TOC: with text selected, `Ctrl+B` adds an item under the current bookmark (first child if it has children, otherwise the next sibling); `Ctrl+Shift+B` (`CmdPdfTocReplaceFromSelection`) replaces that bookmark's title and dest. No selection: `Ctrl+B` still adds a favorite
  PDF 目录：选定正文后 `Ctrl+B` 钉在当前条目正下方（有子项则第一条子项，否则平级下一条），`Ctrl+Shift+B` 用选中文字替换当前条目（含目的页）。没选文字时 `Ctrl+B` 仍是加收藏

- book printed TOC: merge a chapter title with the next-line em-dash subtitle, and a wrapped question with its answer/page line, into one bookmark
  书的印刷目录：章节正题与下一行「——」副题、问句折行后的「不是！+(页码)」合成一条书签

- enhance-mode: if a TOC row has no printed page (or nearby verify misses), locate the heading in the body with CJK-bigram BM25; skip printed contents pages; require a clear winner. Bookmark menu **Find TOC Item in Body** jumps to that hit without changing the printed page
  校准页码：没有印刷页或附近对不上时，用中文二元组 BM25 在正文里定位标题（跳过印刷目录页，分不够高或和第二名太近则不钉）。书签菜单「在正文中定位」只跳到命中页，不改印刷页

- enhance-mode: click a TOC title to jump to its dest; editing printed page / ± stays on the current view; double-click jumps to that entry on the printed contents pages
  校准页码：单击标题去关联页；改印刷页、± 不跳页；双击去印刷目录上的那一条

- page right-click menu no longer includes Extract Table of Contents or Calibrate TOC Pages (still on View, bookmark sidebar, and command palette)
  正文右键菜单不再显示「提取目录书签」和「校准页码」（查看菜单、书签栏、命令面板仍保留）

- PDF bookmark sidebar and page right-click: **Set TOC Item to Current Page** names the page like favorites (e.g. 将第 12 页关联到选中的目录)
  PDF 书签栏和正文右键：「将第 N 页关联到选中的目录」，说法与收藏夹一致（校准模式只改会话映射；普通模式改 outline 目标页）

- bookmark header: the list/checkbox icon tooltip is Calibrate TOC (目录校准)
  书签栏标题旁清单图标的提示改为「目录校准」

- enhance-mode page calibration: every TOC row shows only the printed page (no PDF page); numbers are visible without selecting a row
  校准页码：每条目录后面只显示印刷页，不再显示 PDF 页；不用点选也会出现页码

- PDF bookmark sidebar: releasing a dragged TOC item now keeps the new order or nests it as a child of the drop target
  PDF 书签栏：拖动目录后松手会改顺序；拖到另一条中间则收成它的子项

- enhance-mode page calibration: deleting a TOC item promotes its children one level instead of removing the whole subtree
  校准页码：删除一条目录时把下一层上提一级，不再连子项一起删掉

- official-document bookmark extract: drop bare 第N节/第N章 numbering with no title (those used to write bookmarks with no dest and show as gray); treat trailing OCR `o`/`○`/`c` after CJK as a misread `。` or speckle
  公文提取：丢掉只有「第N节」没有标题的条目（写入后没有目的页，书签栏显示灰色）；标题末尾的 OCR `o`/`○`/`c` 按误识别的 `。` 或噪点去掉

- experimental: open OOXML Office files (`.docx`, `.xlsx`, `.pptx`, `.hwpx`) via MuPDF's HTML conversion. Layout is often poor; classic `.doc` / `.xls` / `.ppt` remain unsupported
  试验：用 MuPDF 的 HTML 转换打开 OOXML（`.docx` / `.xlsx` / `.pptx` / `.hwpx`）。版式往往较差；老的 `.doc` / `.xls` / `.ppt` 仍不支持

- PDF bookmark sidebar: F2 on a selected bookmark edits that item in place; it no longer opens Rename File
  PDF 书签栏：选中条目时按 F2 原地改书签名，不再弹出「重命名文件」

- Match-theme: faded gray office photocopies invert like high-contrast scans (bright text), instead of staying dim SoftCream / PictureBook gray
  「匹配主题」：发灰的办公扫描件也按公文纸反色（浅色文字），不再停在 SoftCream / 绘本路径里发暗

- PDF bookmark sidebar: Acrobat-style editing — Ctrl multi-select, Shift range-select, Delete, F2 rename, drag to reorder or nest; Ctrl+Up/Down move, Ctrl+Left/Right promote/demote, Ctrl+A select all, Insert add after
  PDF 书签栏：接近 Acrobat 的编辑 — Ctrl 多选、Shift 连选、Delete 删除、F2 重命名、拖动改变顺序和层级；Ctrl+↑/↓ 上移下移，Ctrl+←/→ 升级降级，Ctrl+A 全选，Insert 在后方添加

- official-document bookmark extraction: document heading schema, sequence scoring, and a keep/skip DP pass; advanced setting `ExtractPdfTocMode` (`conservative` / `standard` / `detailed`); `-extract-toc-debug` writes a sidecar explanation next to the PDF
  公文智能提取目录：按本文标题格式压缩层级、编号连续性打分、全局 keep/skip 校正；高级设置 `ExtractPdfTocMode`（保守/标准/详细）；`-extract-toc-debug` 在 PDF 旁写出逐条说明

- portable/debug builds output `SumatraPDF-Plus.exe` (was `SumatraPDF.exe`) so antivirus is less likely to treat the binary as a cracked official build
  便携/调试编译产物改为 `SumatraPDF-Plus.exe`，降低被免费杀毒当成官方破解版的概率

- extract PDF bookmarks from a printed table of contents or heading styles (`CmdExtractPdfToc`); View menu, bookmark sidebar, and command palette. Writes the outline so it can be edited and saved. An empty bookmark sidebar shows a short hint and a clickable extract action. If the file has no text layer, all pages are recognized automatically and bookmarks are extracted (no dialog). Scanned books can then be calibrated in enhance mode (`CmdPdfTocCalibrate`).
  从印刷目录页或标题样式提取 PDF 书签（`CmdExtractPdfToc`）：查看菜单、书签栏和命令面板。写入 outline 后可编辑并保存。空书签栏显示简短提示，可点击提取。没有文字层时自动全文识别再提取目录，不弹对话框。扫描书可再进增强模式校准页码（`CmdPdfTocCalibrate`）。

- scanned books with a printed contents page: extract writes bookmarks like official documents. Open enhance mode from the bookmark header button or `CmdPdfTocCalibrate` to set printed page numbers (PDF page is shown, not edited). Offset is taken from the majority of entries and can be overridden; front matter keeps its own page label (i, ii, A) instead of a negative offset. Save writes the file and stays in enhance mode; Exit leaves. Click a bookmark title to jump to its dest; double-click jumps to that entry on the printed contents pages.
  扫描书若有印刷目录：提取后与公文一样直接写入书签。需要校准页码时，点书签栏标题旁的小按钮或用 `CmdPdfTocCalibrate` 进入增强模式，只改印刷页（PDF 页只读）。偏移按多数条目自动测算，也可手动锁定；译者序等用原本的页码（i / ii / A），不用负数。「保存」写入后不退出；「退出」离开。单击标题去关联页；双击去印刷目录上的那一条。

- OCR scanned pages (RapidOCR / PP-OCR Chinese mobile ONNX): toolbar Auto OCR (`CmdToggleAutoOcr`, setting `AutoOcrScanPages`, default off) recognizes visible/scanned pages when enabled. The OCR dropdown lists Recognize all pages (`CmdOcrDocument`), Recognize all pages and save (`CmdSaveSearchablePdf`), and OCR region (`CmdOcrRegion`). Recognize all pages re-OCRs even when a text layer already exists. Recognize all pages and save shows scan progress, prompts before replacing an existing text layer or outline, extracts bookmarks if none exist (or if you confirm overwrite), then saves over the current PDF with no Save As dialog. `CmdOcrCancel` stops queued page OCR. Models live in `{exedir}/ocr/`.
  扫描页 OCR：工具栏「自动 OCR」（`CmdToggleAutoOcr` / `AutoOcrScanPages`，默认关闭）打开后会识别当前扫描页。下拉菜单为「全文识别」「全文识别并保存」「框选识别」。全文识别在已有文字层时仍会再扫一遍。全文识别并保存会显示扫描进度；已有文字层或目录时先询问是否覆盖；没有目录则识别后提取；然后直接覆盖保存当前 PDF，不弹另存对话框。`CmdOcrCancel` 可取消排队识别。模型在 `{exedir}/ocr/`。

## 3.7.28 (2026-08-17)

- Match-theme: oval portraits (e.g. Abraham Lincoln) use a small mat halo so poles are not eaten into rectangular bars; wrapped text on the mat still inverts
  「匹配主题」：椭圆肖像（如 Abraham Lincoln）衬纸光晕缩小，上下两极不再被啃成方块；绕排文字仍正常反色
- Match-theme: inset RAZ photos (Genetics at Work p.18) do not keep a white hairline where the photo meets body text
  「匹配主题」：嵌入照片与正文交界不再留白竖线（如 Genetics at Work 第 18 页）
- Match-theme: RAZ display-type titles on paper above a photo (SPRAK p.2) invert to theme text instead of staying black with a white halo
  「匹配主题」：照片上方纸面上的粗黑标题（如 SPRAK 第 2 页）反成主题文字色，不再黑心白边
- Match-theme: RAZ color pages whose thumbnail looks like line-art (Vincent's Bedroom p.8 red portrait) stay on the picture-book path; cream 连环画 (sat~0.16) still inverts as line art
  「匹配主题」：缩略图像线稿的 RAZ 彩色页（如 Vincent's Bedroom 第 8 页红框肖像）走绘本路径，不再公文二值化；泛黄连环画（sat≈0.16）仍按线稿反色
- Ctrl+wheel zoom: same ~10% step per notch for slow and fast wheels; cap zoom speed so a flick no longer jumps to 6400% or 20%
  Ctrl+滚轮缩放：慢滚和快滚都按每格约 10%；限制缩放速度，避免轻轻一甩就到 6400% 或 20%
- fix TOC sidebar splitter: live drag only moves windows (no per-move page Relayout / SETREDRAW); full layout on mouse-up
  修复 TOC 分隔条拖动：拖动中只挪窗口，不每次重排页面；松开后再完整布局
- fix TOC search vs. first bookmark jumping while dragging the sidebar splitter: layout the filter from WS_VISIBLE, not IsWindowVisible (false during WM_SETREDRAW)
  修复拖 TOC 分隔条时搜索框与第一条书签抢位置：按 WS_VISIBLE 留出搜索行，不再用 IsWindowVisible（整窗暂停重绘时会误判为隐藏）
- fix EPUB ink in single-page view: keep the stroke on its page instead of drawing it on every flipped page
  修复 EPUB 单页模式下自由曲线翻页后仍浮在画面上：墨迹只画在所属页
- fix Windows 11 fullscreen leftover of the taskbar volume icon: make the frame topmost and mark it fullscreen so the tray (and other topmost notify widgets) stay behind the window
  修复 Windows 11 全屏后右下角喇叭图标残影：全屏窗口置顶并通知资源管理器，任务栏和其它托盘置顶控件不再盖在页面上
- toolbar fullscreen button (`CmdToggleFullscreen`): enter or leave fullscreen reading; tooltip includes F11 (exit still works with F11 / `f` when the toolbar is hidden)
  工具栏全屏按钮：切换全屏阅读；提示含 F11（工具栏隐藏时仍可用 F11 / `f` 退出）

## 3.7.27 (2026-08-14)

- close the find window when closing the current tab (same as switching tabs)
  关闭当前标签时一并关闭查找窗口（与切换标签一致）
- find results list: stop jittering while the live match count updates
  搜索结果列表：全文计数刷新 `n/m` 时不再跟着抖动
- find results list: selected row is easier to see in dark themes (theme accent wash + left bar)
  搜索结果列表：暗色主题下当前选中行更明显（主题强调色底 + 左侧色条）
- search `n/m` and the results list use document order (1 = first hit in the book); first jump still starts from the current page; Enter from a different page starts at that page, F3 / Next / Prev keep stepping from the current hit
  搜索 `n/m` 与结果列表按全书出现顺序编号（1 = 书中第一条）；首次跳转仍从当前页起；在另一页按 Enter 从该页起跳，F3 / 下一个 / 上一个仍从当前命中继续
- toolbar quick annotation buttons (rectangle, circle, line, ink): one click to enter drag-to-draw mode, click again to exit; hide with `ShowAnnotToolbarButtons = false`
  工具栏快捷标注（矩形/椭圆/直线/画笔）：单击进入拖拽绘制，再单击退出；`ShowAnnotToolbarButtons = false` 可隐藏
- faster Match-theme render for Acrobat/PageMaker textbooks (e.g. Journey Across Time): cache per-image policy analysis; skip RAZ PictureBook lum/var planes — use cheap preserve/linear remap (Image-Conversion picture books unchanged)
  加快 Acrobat/PageMaker 教材（如 Journey Across Time）「匹配主题」渲染：缓存每图策略分析；跳过绘本 PictureBook 全图亮度/方差平面，改廉价 preserve/线性重映射（Image Conversion 绘本路径不变）
- Match-theme dark: stop “worm”/posterization on light photo textures (fur, white clothes, tile) — treat textured near-white as photo content for photo-rect seek; skip ApplySharp on moderate local luminance variance (paper/line-art paths unchanged)
  「匹配主题」暗色：减轻浅色照片纹理上的蚯蚓/色阶伪影（毛发、白衣、瓷砖）——稠密检测把带纹理近白当照片区；对中等局部亮度方差跳过 ApplySharp（纸面/线稿路径不变）
- fix freeze/beeps when opening dialogs from the hamburger/popup menus (e.g. smart bilingual settings, custom TTS speed): `CenterDialog` places on the cursor’s monitor and forces ShowWindow so DialogBox is not left invisible while the owner is disabled
  修复汉堡/弹出菜单打开对话框时卡死并系统蜂鸣（如智能双语设置、自定义语速）：`CenterDialog` 按鼠标所在显示器居中并强制 ShowWindow，避免 DialogBox 不可见而主窗已被禁用
- fix missing tooltips / dead ebook font-size buttons / native scrollbar hold-to-page: TreeWrapLabels custom-draw was calling `TreeView_SetItem` during paint (~500–850 WM_PAINT/s), starving low-priority `WM_TIMER` (tooltip, font-size debounce, and scrollbar auto-repeat); recalc item heights outside paint; restore native tab/toolbar tips and DefWindowProc scrollbar repeat (remove TimerQueue workaround)
  修复汽泡提示偶发不显示、电子书字号加减失灵、滚动条槽区按住不连续翻页：TreeWrapLabels 绘制中反复 `TreeView_SetItem` 形成每秒数百次 WM_PAINT，饿死低优先级 `WM_TIMER`（tooltip、字号防抖、滚动条自动重复）；高度改在绘制外重算；恢复原生 tip 与 DefWindowProc 滚动条按住重复（去掉 TimerQueue 绕道）
- fix sticky TOC/favorites sidebar resize with TreeWrapLabels: suspend wrap-height updates while dragging the splitter (single-line clipped paint); recalc + flush only on mouse-up
  修复开启 TreeWrapLabels 时拖 TOC/收藏侧栏宽度不跟手/残留竖线：拖动中暂停换行高度更新（单行裁剪绘制）；仅在松开鼠标时重算并 flush
- match upstream: disable custom owner-draw menus; let darkmodelib/OS theme popups (including submenu chevrons)
  与上游一致：关闭自绘菜单，弹出菜单交由 darkmodelib/系统主题绘制（含子菜单箭头）
- PDF Sound/RichMedia/Screen (e.g. RAZ speakers): click the playing icon again to stop; stop audio when switching tabs
  PDF 内嵌音频（如 RAZ 喇叭）：再点正在播放的图标即停；切换标签页时停止播放
- fix dark-theme hamburger menu: command visibility uses the current tab’s loaded state so Go/Zoom/Selection are not built empty; independent popup tree; avoid Settings freeze from live owner-draw recurse
  修复暗色汉堡菜单：命令可见性按当前标签是否已加载文档判断，避免「前往/缩放/选择」建成空菜单；独立弹出菜单树；避免设置菜单因 owner-draw 递归卡死
- fix oversized “Loading …” banner text: paint with a freshly resolved UI HFONT (cached fonts are deleted on DPI/chrome refresh while the last multi-file banner is still up); fill with GDI not Gdiplus; no full-canvas centered loading line
  修复「载入…」横幅字号过大：绘制时重新取 UI 字体（多文件打开时 DPI/界面刷新会删掉缓存 HFONT，最后一本横幅仍显示就会落到系统大字体）；背景用 GDI 填充；不再画布居中第二行
- fix duplicate “Loading …” banners when opening a file: tab selection during prepare no longer starts a second async load
  修复打开文件时出现两条「载入…」提示：准备标签时不再重复启动异步加载
- faster PDF open: skip `JoinSplitPdfImages` whole-document page parse for Acrobat/layout textbooks (e.g. Exploring Our World); abort early when the first pages show no strip-image pairs; do not re-probe Match-theme when metadata already classified the doc
  加快 PDF 打开：Acrobat/排版教材（如 Exploring Our World）跳过 `JoinSplitPdfImages` 全文档解析；前几页无细条拼图信号则提前结束；元数据已分类时不再重复 Match-theme 探测
- Match-theme dark: protect small inset B&W portraits on paper-heavy RAZ pages (e.g. Historic Peacemakers Betty Williams) so they are not ApplySharp-inverted; stop photo-rect grow from swallowing body text; warm cream SoftCream; colorful RAZ/comic picture-book protect
  「匹配主题」暗色：纸面为主的 RAZ 页上小幅黑白肖像（如 Historic Peacemakers Betty Williams）纳入照片保护，避免被陡峭重映射成负片；照片保护区不再吞正文；暖奶油 SoftCream；彩色 RAZ/漫画 picture-book 保护
- add `JoinSplitPdfImages` (default true): hide redundant thin-strip pages in Calibre-style photo PDFs so continuous view joins split images; toggle with `CmdToggleJoinSplitPdfImages`
  新增 `JoinSplitPdfImages`（默认 true）：隐藏 Calibre 写真集一类「同图细条重复页」，连续滚动时把断开的图片接起来；可用 `CmdToggleJoinSplitPdfImages` 开关
- add `TreeWrapLabels` setting (default true): bookmarks and favorites wrap long titles to multiple lines; set false for single-line labels with ellipsis and full text in tooltip
  新增 `TreeWrapLabels`（默认 true）：书签与收藏长标题多行换行；设为 false 时为单行省略 + 悬停气泡显示全文
- light match theme: stop routing colorful PDF covers through SmartDark image remap; preserve full-bleed photos and skip highlight compression on light themes
  浅色「匹配主题」：彩色封面不再走 SmartDark 图像重映射；全幅照片保留原色，浅色主题跳过高光压缩

## 3.7.26 (2026-08-06)

- PDF Match-theme dark mode: never show white manuscript scans in Match theme; route misclassified colorful scans and Acrobat Elements/PScript stacked-strip pages through PureScan bitmap recolor; fix dual/triple-layer image scans (e.g. telecom contracts); skip rects no longer skip whole-tile bitmap recolor pages
  PDF「匹配主题」暗色：扫描稿不再显示白底原稿；彩色扫描误判与 Acrobat Elements/PScript 叠条扫描走 PureScan 位图重着色；修复双层/三层图像扫描（如电信合同）；整页位图重着色页不再被 skip rects 跳过
- MOBI/AZW Chinese first-line indent: two fullwidth characters for Chinese MOBI/AZW/AZW3 in reader style
  MOBI/AZW 中文首行缩进：阅读样式下中文 MOBI/AZW/AZW3 首行缩进两个全角字符
- unify Match-theme RAZ / picture-book pages on sharp dark paper + light text (soft mid-grey paper only for true soft-cream notebook pages); route photo-ish FullPageScan misclass through picture-book protect
  「匹配主题」RAZ/绘本页统一为深色纸+浅色字（仅真软奶油手帐页保留浅灰纸面柔化）；带照片特征的 FullPageScan 误判改走绘本保护路径

## 3.7.25 (2026-08-05)

- faster Match-theme for DuXiu/Pdg2Pic scan books: metadata → whole-tile bitmap recolor; do not treat paper+ink variance as grayscale photos (avoids picture-book multi-rect)
  加快读秀/Pdg2Pic 扫描书「匹配主题」：元数据走整页位图重着色；纸面+墨迹方差不再误判为灰度照片（避开绘本多矩形）
- restore Match-theme open speed for Acrobat textbooks (e.g. Exploring Our World): do not content-probe LayoutPhoto docs with heavy vector pages
  恢复 Acrobat 教材「匹配主题」打开速度：不再对矢量极重的 LayoutPhoto 文档做内容探测
- faster Easy RL / figure-heavy LaTeX flips: Mixed pages use wrap; non-full-bleed Preserve figures draw original (no multi-MP soft remap); dense-text pages stay BitmapRecolor
  加快 Easy RL 等插图 LaTeX 翻页：Mixed 走 wrap；非全幅插图原样绘制；密文本页仍 BitmapRecolor
- soften Match-theme on soft cream illustrated pages (e.g. notebook design books): Preserve with gentle paper softening instead of steep ink remap (avoids dirty grid noise)
  「匹配主题」柔和奶油色插图页（如手帐/设计书）：轻柔纸面柔化，避免陡峭墨水映射造成的网格脏噪
- sharper Match-theme text on scanned/picture-book pages; multi photo-rect protect for RAZ B&W portraits; RGB/Gray fast remap paths
  扫描/绘本页文字更清晰；RAZ 多照片区保护；RGB/Gray 快速重映射
- show home-page vertical scrollbar when recent files overflow; compact Home tab; hide native tab UpDown arrows
  主页最近文件溢出时显示纵向滚动条；主页标签紧凑；隐藏系统标签左右箭头
- stop embedded PDF audio when closing a tab or window
  关闭标签或窗口时停止 PDF 内嵌音频
- fix 32-bit DIB `GetPixel` reading alpha as red
  修复 32 位 DIB `GetPixel` 把 alpha 当成红色

## 3.7.24 (2026-08-04)

- dictionary popup: show a speaker button for Chinese lookups and speak via TTS; polyphone tabs use the selected pinyin (SSML); hide the duplicate phonetic line when tabs are shown
  词典弹窗：中文查词支持喇叭朗读；多音字按当前拼音标签发声（SSML）；有拼音标签时不再另显一行拼音
- add optional TTS pronunciation dictionary (`tts-pronunciation.json` next to the exe or in AppData): longest-match text rewrites before WinRT/SAPI speak; see `tts-pronunciation.sample.json`
  可选 TTS 发音词典（程序目录或 AppData 下的 `tts-pronunciation.json`）：送入 WinRT/SAPI 前按最长匹配改写朗读文本；示例见 `tts-pronunciation.sample.json`
- improve PDF Match-theme dark mode routing: keep colorful picture-book art (e.g. RAZ) with grey paper softening; only AdaptiveDocument-recolor true paper scans; text-heavy literature stays on OKLab remapping
  改进 PDF「匹配主题」暗色分流：绘本彩色插图保留原色（纸面柔化为灰），仅对真扫描页做 Adaptive 重着色；文字类文学书继续 OKLab 重映射
- fix Screen annotation audio playback when the media rendition lives on an `/A` Rendition action (Media Clip `/D` filespec), e.g. RAZ-AA *The City*
  修复 Screen 注释音频：支持 `/A` Rendition 动作中的 Media Clip `/D` 内嵌 MP3（如 RAZ-AA《The City》）

## 3.7.23 (2026-08-04)

- fix PDF smart dark mode inverting colors on RAZ picture-book pages: classify large images as photo/illustration vs scanned page background so illustrations keep natural colors
  修复 PDF 智能暗色模式下 RAZ 绘本页面颜色反转：区分大图是插图/照片还是扫描页背景，插图保持正常色彩
- play embedded PDF audio from Sound, RichMedia, and Screen annotations (e.g. RAZ speaker icons); audio is read from the PDF Assets stream, no network required
  支持播放 PDF 内嵌音频（Sound、RichMedia、Screen 注释，如 RAZ 扬声器图标）；从 PDF Assets 读取 MP3，无需联网
- faster tab close and switch: detach the document and delete the engine on a background thread instead of blocking on slow synchronous teardown
  加快关闭与切换标签：异步释放文档引擎，关闭标签不再等待耗时的同步析构
- faster application exit: abort background reflow/loading and skip synchronous per-page engine teardown on quit (especially while large ebooks are still loading)
  加快退出程序：退出时中止后台重排/加载，跳过逐页同步释放（大电子书仍在加载时尤其明显）

## 3.7.22 (2026-08-03)

- add PDF table-of-contents editing: create, rename, retarget, delete, reorder and change hierarchy; preserve outline styling and save together with other PDF changes
  新增 PDF 目录编辑：可创建、重命名、修改目标、删除、排序和调整层级；保留目录样式，并与其他 PDF 修改一并保存

- fix image context menu: restore **Copy To Clipboard** on PDF images; port full **Image** submenu (copy, save, crop, resize, convert to PDF) to EPUB and other formats
  修复图片右键菜单：PDF 图片恢复「复制到剪贴板」；将完整「图像」子菜单（复制、保存、裁切、调整尺寸、转换为 PDF）移植到 EPUB 等格式
- show a progress notification while ebook font or font-size changes relayout or reload the document (wait cursor + progress bar)
  调整电子书字体或字号时显示进度通知（等待光标与进度条），避免长时间重排时误以为程序无响应
- add toolbar **Decrease Font Size** / **Increase Font Size** buttons for reflowable ebooks (EPUB/MOBI); adjusts `EBookUI.FontSize` in 2 pt steps (6–26) with scroll position preserved
  为可重排电子书（EPUB/MOBI）增加工具栏缩小/放大字号按钮；每次 2 磅（6–26），并尽量保持阅读位置
- fix cumulative search highlight drift on reflow EPUB when UTF-8 and WCHAR page text diverge; align text extraction and map search hits to selection glyphs
  修复可重排 EPUB 搜索高亮逐段错位（累积借位）：对齐 UTF-8/WCHAR 文本流并正确映射命中到字形索引
- fix vertical reflow EPUB text selection, word lookup, and search highlight offset
  修复竖排可重排 EPUB 划词、查词与搜索高亮偏移的问题
- rescan document search after progressive EPUB reflow completes; fix duplicate search results and failed jump-to-match navigation
  渐进加载完成后重新搜索全书；修复重复结果与无法跳转到匹配项

## 3.7.21 (2026-08-01)

- add **Settings** menu → **Reading Font** for EPUB/MOBI: **Western Body Font** and **CJK Body Font** separately; fonts above the separator line are from the `fonts\` folder next to the executable, fonts below are installed on the system
  设置菜单新增「字体」（EPUB/MOBI）：可分别选择西文字体与中文字体；横线上方为 `fonts\` 文件夹字体，横线下方为系统已安装字体
- upgrade from earlier builds: delete `SumatraPDF-settings.txt` before first run (portable: next to the exe; installed: `%LOCALAPPDATA%\SumatraPDF\SumatraPDF-settings.txt`)
  从旧版升级：首次运行前删除配置文件（便携版在 exe 同目录；安装版见 `%LOCALAPPDATA%\SumatraPDF\`）

## 3.7.20 (2026-07-31)

- restore synchronous PDF page layout at open (revert progressive PDF loading that slowed large textbooks and caused repeated relayout)
  恢复 PDF 打开时同步加载全部页信息，撤销误用 EPUB 渐进式加载导致的慢打开与多次重布局
- defer PDF match-theme content probe until after first paint; skip heavy probe when metadata already classifies the document; avoid loading imageless pages during probe
  暗黑+跟随下延后 PDF 主题探测至首帧之后；元数据已分类时跳过重探测；无图页用轻量检查避免整页加载
- fix crash when theme probe completed on a background thread while switching tabs (marshal UI refresh to main thread)
  修复主题探测在后台线程触发 UI 重绘、切换标签时崩溃的问题
- fix tab bar font scaling on high-DPI ultrawide monitors
  修复超宽高分屏下标签栏字体过小的问题
- fix document color mode toggle, read-aloud double-click, and text selection UX
  修复文档颜色模式切换、朗读双击与划词体验

## 3.7.19 (2026-07-28)

- rename advanced setting `PdfDocumentColorMode` to `DocumentColorMode` with clearer values `smart`, `original`, and `theme`; migrate legacy names on load
  将高级设置 `PdfDocumentColorMode` 重命名为 `DocumentColorMode`，取值改为 smart / original / theme，加载时自动迁移旧配置
- fix reflow EPUB blank gaps after the first document color mode or theme switch: relayout only after `UpdateCanvasSize`, serialize theme page-map recount, warm chapters before recount; see `docs/epub-performance-checkpoint-2026-07-17.md` (2026-07-26)
  修复可重排 EPUB 首次切换文档颜色/主题后出现大段空白：须在画布视口就绪后再排版，主题重算串行化并按章暖布局后重数页码
- reflow EPUB/MOBI in dark UI with document color mode **Match theme**: recolor the rendered page bitmap so illustrations follow theme colors (not only CSS text/background)
  暗黑界面下可重排电子书选择「匹配主题」文档颜色时，对整页位图（含插图）做主题反色，与正文一致
- fix matrix outer brackets in some textbook PDFs: use built-in Symbol for subset names like `YFLGZT+Symbol` (extensible bracket glyphs), not Windows Symbol.ttf
  修复部分教材 PDF 矩阵外括号显示为方括号：对子集 Symbol 字体使用内置 Base14 Symbol（含可伸缩矩阵括号字形）
- fix PDF URI links (e.g. DOI on references pages) not showing a hand cursor until the page was fully parsed: load link annotations on hover for PDF as for EPUB
  修复部分 PDF 外链（如参考文献页 DOI）在仅快速渲染时无法手型点击：悬停时加载链接注释
- align text selection drag with upstream SumatraPDF: same FindClosestGlyph range logic, IsDragDistance before updating selection, semi-transparent highlight instead of per-frame multiply blend
  划词行为对齐上游：恢复原版字形区间算法，拖动超过系统阈值再更新选区，半透明高亮替代整帧正片叠底
- fix right-to-left text drag excluding the anchor glyph (range now ends at startGlyph+1; drag end uses glyph under cursor)
  修复从右向左划词时选区不含按下字、左边界偏到左侧邻字的问题
- fix right-to-left drag selecting two characters when only the anchor glyph is intended (immediate left neighbor)
  修复从右向左只拖一格时误选两字、无法只选按下字的问题
- improve CJK/EPUB text selection and math formula highlights (drag row, accent marks, merged highlight bands)
  改进 CJK/EPUB 划词与公式高亮（拖动行、变音符号、合并高亮带）
- show wait cursor and a progress notification when reflow EPUB/MOBI re-pagination runs for a theme or document color change (chapter x / n); large PDFs show a similar notice while pages re-render; ignore overlapping relayout on the same document
  切换主题或文档颜色导致可重排电子书全书重算分页时显示等待光标与章进度通知；大 PDF 重着色时显示提示；同一文档重算进行中时忽略重复触发
- CrashHandler code analysis cleanups (constexpr URLs, static helpers, uninitialized struct init)
  CrashHandler 静态分析清理

## 3.7.18 (2026-07-26)

- fix EPUB reflow layout for cnepub comparison tables (table cell widths, portrait alignment) and MuPDF HTML table percent widths;
  修复萤火虫等 cnepub 对比表排版（单元格宽度、肖像居中）及 MuPDF 表格百分比宽度
- preserve continuous-view scroll position when zooming with Ctrl+wheel or resizing the canvas (e.g. closing the TOC sidebar);
  修复连续阅读模式下 Ctrl+滚轮缩放或关闭目录侧栏后页码乱跳
- improve find-match highlight alignment after zoom and layout changes; drop stale per-chapter page caches when progressive EPUB loading recounts chapters;
  修复搜索高亮错位，并在渐进加载重新统计章节后刷新该章页面缓存，避免同一页排版逐渐漂移

## 3.7.17 (2026-07-23)

- fix selection toolbar jitter and flicker while dragging text selection and during edge autoscroll;
  修复拖选文本及边缘自动滚动时划词工具栏高频抖动、闪烁的问题

## 3.7.16 (2026-07-22)

- fix illustrated PDF rendering where some books (e.g. scanned art catalogues) showed dark blotches or posterized graphics in both light and dark themes;
  修复部分插图类 PDF（如扫描版艺术画册）在浅色和深色主题下出现暗斑、画面失真的问题
- support Chinese word lookup in Traditional Chinese PDFs by converting text to Simplified before dictionary lookup;
  支持繁体中文 PDF 查词：查词典前自动繁转简，可查询《现代汉语词典》释义

## 3.7.15 (2026-07-20)

- comprehensively upgrade document search with incremental results synchronized to progressive EPUB/MOBI/AZW loading;
  全面升级文档搜索，实现搜索结果与 EPUB、MOBI、AZW 渐进式加载同步，书籍可以边解析、边分页、边检索
- unify and refine the compact and floating search interfaces for smoother result browsing, match navigation and mode switching;
  优化并统一搜索栏和悬浮搜索窗口，使结果浏览、命中跳转和模式切换更加自然流畅
- optimize search caching, page-text reuse and background task scheduling for substantially faster and more stable large-document search;
  深度优化搜索缓存、页面文本复用及后台任务调度，显著提升大文档搜索速度、响应能力和整体稳定性
- improve ebook stamp annotations and color handling;
  改进电子书印章标注及颜色处理

## 3.7.14 (2026-07-17)

- extend EPUB/MOBI/AZW annotations with PDF-style text notes, free text, stamps, carets, lines, squares and circles;
  use matching appearance controls and annotation editor options
- add PDF-style Highlight, Underline, Squiggly and Strike Out controls to ebook text-selection actions, plus a Text
  annotation action anchored at the end of the selected text
- improve annotation editing layout and interaction consistency, including point-annotation dragging and text-note icons
- set the default text selection color to Acrobat-style blue while retaining yellow as the default highlight annotation color
- refine themed menu drawing for dynamically created Read Aloud submenus and remove the unwanted native submenu gutter
- add Expand All and Collapse All controls to the Bookmarks sidebar for quickly expanding or collapsing the table of contents;
  书签侧栏新增「全部展开」和「全部折叠」按钮，可快速展开或折叠目录

## 3.7.13 (2026-07-17)

- dramatically improve large EPUB anthology performance: progressive pagination and TOC loading, responsive navigation,
  faster theme and document-color switching, stable redraws, and safer background rendering
- fix EPUB TOC entries becoming enabled only after mouse movement, selection failures on some pages, stale theme redraws,
  and crashes caused by concurrent rendering or stale link/selection data
- add a Settings shortcut to register common document and ebook formats (including PDF, EPUB, MOBI, AZW and Markdown)
  and open the Windows Default Apps page
- improve the Home page with a visible Recently Opened / Frequently Read sort menu
- make document links show the hand cursor immediately, stabilize theme-menu selection marks, and clean up read-aloud menus
- translate Back and Forward toolbar tooltips, enlarge the read-aloud icon slightly, and refine Settings menu ordering
- refine mouse-wheel behavior for zoomed single-page and horizontal scrolling modes
- fix annotation note saving and several MuPDF static-analysis warnings
- improve release auto-update reliability for first launch and long-running sessions: check daily while the app stays open,
  record only successful checks, and retry transient failures with backoff
- ask before downloading an update, then show progress and replace/relaunch the portable executable after one confirmation
- defer a declined version for seven days while allowing a newer release to prompt immediately
- users still on Plus 3.7.3, or on 3.7.4 without ever using **Check for Updates**, must upgrade manually once;
  those releases cannot discover current Plus updates automatically

## 3.7.12 (2026-07-15)

- fix EPUB progressive loading for large anthologies: cooperative background chapter counting so TOC navigation works before pagination finishes; incremental page layout during loading instead of relayouting every page on each batch
- pause background EPUB pagination while switching themes or editing annotations so the UI stays responsive (no long spinner until load completes)
- pre-build the TOC tree model on the background loader thread at end of load so the completion UI freeze is roughly halved on huge multi-book EPUBs
- fix crash when toggling light/dark theme during EPUB load (stale text-selection indices after relayout)

## 3.7.11 (2026-07-14)

- replace the toolbar find UI with a Chrome-style floating find bar: compact bar docked near the toolbar, optional pinned floating results window with snippet list, match counter, **Match whole word** toggle, debounced find-as-you-type (Enter forces search), and independent find-match vs selection highlights
- unify command visibility for toolbar and menu through `CommandAvailability`; fix hamburger menu on the Home tab (empty menu or dead clicks when no document is open)
- add a pinned **Home** tab that stays when all documents are closed; **Ctrl+W** on Home-only closes the window
- fix find bar and floating find window positioning on multi-monitor / mixed-DPI setups
- improve EPUB progressive loading: incremental page layout, throttled toolbar updates during background pagination, faster theme/document-color-mode switches while loading
- read-aloud: resync highlight after layout changes, dedicated highlight color, remove verbose diagnostic logging; speed/bilingual voice dialogs support all UI languages
- fix text selection misalignment when switching themes in continuous view

## 3.7.10 (2026-07-12)

- unify document color mode (Smart / Original / Match theme) across all themes and readable formats (PDF, EPUB, MOBI, CHM, XPS, DjVu): toolbar buttons are always available when a document is open
- Smart mode in **dark themes** preserves embedded images where object-level rendering is enabled; in **Light-Warm**, Smart applies uniform eye-care recolor to the whole page (choose Original for publisher colors)
- EPUB/MOBI/CHM respect document color mode for theme CSS injection; Original shows publisher colors
- rename document color mode command and tooltip strings from "PDF Document Color Mode" to "Document Color Mode" (all languages)
- add **Export Notes** in the PDF annotation editor to save all annotations as Markdown (page, excerpt, note, author, date), same format as EPUB/MOBI export
- Home tab and Home page strings are translatable (search cue, tips, About dialog, version labels)
- translate in-app update download progress ("Downloading update...") for all languages; show download notification during automatic update checks
- add Markdown (.md, .markdown) reading via md4c (GitHub Flavored Markdown: tables, task lists, strikethrough, footnotes, admonitions) rendered through MuPDF reflow with readable typography; supports theme switching like other reflowable documents
- fix Markdown theme switching reloading the whole document (slow flicker); update user CSS in place like EPUB
- fix Markdown theme / document color mode not updating after the fast path (reparse cached HTML with new CSS)
- fix crash when switching Markdown theme/color mode with TOC visible (stale bookmark destinations)

## 3.7.9 (2026-07-12)

- add persistent annotations for EPUB and MOBI/AZW ebooks (highlight, underline, squiggly, strike-out, and text notes). Annotations are stored as per-book JSON sidecars in the SumatraPDF data directory and survive repagination; colors and markup style match PDF annotations (`Annotations.HighlightColor` etc.)
- add **Export Notes** in the ebook annotation editor to save all annotations as Markdown (page, excerpt, note, author, date)
- ebook annotation author is the reader (Windows user name, or `Annotations.DefaultAuthor` if set), not the book author
- fix PDF text markup (highlight/underline/etc.) sometimes appearing only after a long delay: draw an immediate overlay while tiles refresh
- fix annotation editor docking and multi-monitor DPI (close/reopen on drag, width ratio vs main window, correct initial position for EPUB panel)
- fix EPUB annotation window growing onto a second monitor or shrinking when switching list items

## 3.7.8 (2026-07-10)

- fix dark-mode TOC sidebar scrollbar staying white until theme is toggled
- fix TOC scrollbar mouse capture getting stuck when the tree reloads during progressive ebook loading

## 3.7.7 (2026-07-10)

- show download speed and downloaded/total size during in-app update download
- fix Ask AI with ChatGPT: continue in the same conversation instead of starting a new chat each time
- fix Ask AI with ChatGPT: paste into an empty new-chat page when reusing an already-open ChatGPT tab
- fix Ask AI with ChatGPT: do not treat MSN, news, and other non-ChatGPT tabs as ChatGPT when reusing the browser window
- improve Ask AI with ChatGPT: faster paste when continuing an ongoing conversation

## 3.7.6 (2026-07-09)

- fix multi-monitor DPI scaling for bookmark sidebar, toolbar, menu bar, tabs, and TOC search when moving the window between displays with different scale factors
- fix bookmark sidebar tree font on cross-monitor moves: recreate tree views and apply per-monitor menu fonts via SystemParametersInfoForDpi
- fix original window toolbar fonts becoming oversized after dragging a tab out to a new window
- apply UI DPI refresh immediately during cross-monitor drag (trust WM_DPICHANGED wParam) instead of waiting until mouse release
- improve progressive ebook loading performance for large documents (throttle relayout and sidebar invalidation during page counting)

## 3.7.5 (2026-07-08)

- fix Ask AI paste missing the input box for ChatGPT, DeepSeek, and Doubao on Edge and other layouts: click in the main content pane (sidebar-aware) instead of the full window center

## 3.7.4 (2026-07-07)

- add `AiChatProvider` advanced setting (`doubao`, `deepseek`, or `chatgpt`) to choose Ask AI backend; default is `doubao`; `AiChatUseDeepSeekInsteadOfDoubao` is deprecated
- add home page list view (`HomePageViewMode = list`) showing full filename and directory path; toggle via link next to the header
- persist `PdfDocumentColorMode` advanced setting (auto, black, light) across sessions
- in PDF auto (smart dark mode), remove special-case that kept page 1 full-bleed covers at original brightness; first page now follows the same dark-mode rules as other pages
- refine read-aloud bilingual voice switching for short embedded English sentences ending in punctuation
- automatic update check runs on startup when enabled, including the first launch (no longer requires a prior manual check)
- fix portable self-update failing to replace the running exe when installing from the update dialog (especially on first check after download)

**next: 3.7**

Available in [pre-release](https://www.sumatrapdfreader.org/prerelease) builds.

- fix update check reporting "already latest" when a newer version is on GitHub: fetch update-check.txt from both GitHub raw and jsDelivr and use the highest Latest version (jsDelivr @main can lag behind)
- fix multi-monitor DPI: recreate UI fonts per monitor DPI (via SystemParametersInfoForDpi), refresh on first show and when moving between displays with different scale (issue #8)

- add `AiChatProvider` advanced setting (`doubao`, `deepseek`, or `chatgpt`) to choose Ask AI backend; `AiChatUseDeepSeekInsteadOfDoubao` is deprecated (migrates to `deepseek` when `AiChatProvider` is absent from settings)
- add `EnableAskAI` advanced setting (default true); set to false to hide Ask AI in the selection toolbar, context menu, and command palette
- add a floating selection toolbar: after selecting text in a PDF that supports annotations, a small toolbar appears near the selection with one-click `Highlight`, `Underline`, `Squiggly`, `Strike Out` and `Ask AI` actions. Disable it with `Annotations.SelectionToolbar = false` in advanced settings
- add `CmdLookupSelection` (`Look Up Selection` in selection context menu and `Ctrl + k` [command palette](Command-Palette.md)) to look up the selected text with offline dictionaries; the selection toolbar shows `Ask AI`, `Look Up`, `Copy`, then annotation actions when supported
- add **Light-White** theme (renamed from Original): neutral light UI with PDF and fixed-layout documents shown in their original colors (no eye-care yellow tint); **Light-Warm** theme (renamed from Light) still uses eye-care colors for document content
- PDF smart dark mode options (`PreservePdfImagesInDarkMode`, `PreservePdfImagesMinSize`, `PdfDarkModeRenderer`, etc.) are built into the program and are not written to the settings file; toolbar and command-palette toggles apply for the current session only
- persist `PdfDocumentColorMode` advanced setting (auto, black, light) across sessions; toolbar and command-palette choices are remembered on restart
- add home page list view (`HomePageViewMode = list`) showing full filename and directory path; toggle via link next to the header
- in PDF auto (smart dark mode), remove special-case that kept page 1 full-bleed covers at original brightness; first page now follows the same dark-mode rules as other pages
- add `CmdTogglePreservePdfImages` (`Toggle Preserve PDF Image Colors in Dark Mode` in `Ctrl + k` [command palette](Command-Palette.md))
- add `CmdToggleLightDarkTheme` (`Toggle Light/Dark Theme` in `Ctrl + k` [command palette](Command-Palette.md)) and toolbar button to switch between light and dark theme
- add `CmdSetPdfDocumentColorModeAuto`, `CmdSetPdfDocumentColorModeBlack`, and `CmdSetPdfDocumentColorModeLight` toolbar buttons (visible for PDF in dark theme) to set PDF document rendering: auto (smart dark mode), black (full dark), light (original colors)
- add `CmdToggleDoubleClickWordLookup` (`Toggle Double-Click Word Lookup` in `Ctrl + k` [command palette](Command-Palette.md)) and toolbar button to enable or disable offline dictionary lookup on double-click; default is enabled (`EnableDoubleClickWordLookup` advanced setting)
- add `CmdEbookFontSizeDecrease` and `CmdEbookFontSizeIncrease` toolbar buttons to change reflowable ebook font size and reload the document
- add `CmdEbookFontSizeReset` to restore the built-in reflowable ebook font size from the Reading Font menu or command palette
- add cmd-line tools `SumatraPDF <tool> <args>`. Tools: draw, convert, audit, bake, clean, create, extract, info, merge, pages, poster, recolor, show, trim, grep, trace
- add `CmdPdShowInfo` (`Show PDF Info` in `Ctrl + k` [command palette](Command-Palette.md))
- add `CmdDocumentShowOutline` (`Show Document Outline` in `Ctrl + k` [command palette](Command-Palette.md))
- improved overlay scrollbar
- make thumbnails on home page scrollable
- add ability to register / unregister Windows preview handler and search filter from `Ctrl + k` command palette. Use "Register Windows Preview", Un-register Windows Preview", "Register Windows Search Filter", "Un-register Windows Search Filter".
- add `CmdToggleEscToExit` (`Toggle Esc to Exit` in `Ctrl + k` [command palette](Command-Palette.md)) to toggle `EscToExit` advanced setting
- add `CmdToggleTips` (`Toggle Tips` in `Ctrl + k` [command palette](Command-Palette.md)) to toggle `ShowTips` advanced setting
- add `CmdToggleReuseInstance` (`Toggle Reuse Instance` in `Ctrl + k` [command palette](Command-Palette.md)) to toggle `ReuseInstance` advanced setting
- add `CmdToggleChmUI` (`Toggle CHM UI` in `Ctrl + k` [command palette](Command-Palette.md)) to toggle dedicated CHM UI for CHM documents
- add `CmdAnalyzeSelectionWithDoubao` (`Ask Doubao` in selection context menu and `Ctrl + k` [command palette](Command-Palette.md)) to copy selected text to the clipboard and open [Doubao](https://www.doubao.com/chat/)
- remove hover dictionary lookup; double-click an English word to look it up offline with local `SumatraDict.*` files; dictionary files default to `{exedir}/dict` (override with `OfflineDictionaryPath`)
- add `CmdSetTabColor` (`Set Tab Color`) to set a custom color for a document's tab, available from tab right-click context menu
- add `CmdPdfCompress` (`Compress PDF` in `Ctrl + k` [command palette](Command-Palette.md)) to compress a PDF file
- add `CmdPdfDecompress` (`Decompress PDF` in `Ctrl + k` [command palette](Command-Palette.md)) to decompress a PDF file
- add `CmdPdfDeletePages` (`Delete Pages From PDF` in `Ctrl + k` [command palette](Command-Palette.md)) to delete pages from a PDF file
- add `CmdPdfExtractPages` (`Extract Pages From PDF` in `Ctrl + k` [command palette](Command-Palette.md)) to extract pages from a PDF file
- add `CmdPdfEncrypt` (`Encrypt PDF` in `Ctrl + k` [command palette](Command-Palette.md)) to encrypt a PDF file with a password using AES-256
- add `CmdPdfDecrypt` (`Decrypt PDF` in `Ctrl + k` [command palette](Command-Palette.md)) to decrypt an encrypted PDF file, removing password protection
- add `CmdDocumentExtractText` (`Extract Text From Document` in `Ctrl + k` [command palette](Command-Palette.md)) to extract text from document pages to a .txt file
- add `ToolbarText` parameter for `ExternalViewers` advanced setting to show external viewer as a toolbar button
- move `Scrollbars` advanced setting from `FixedPageUI` to top-level
- add `EBookUI.BackgroundColor` advanced setting to override background color for ebook documents (epub, mobi etc.)
- add `ComicBookUI.BackgroundColor` advanced setting to override the default black background for comic book files
- add `ImageUI.BackgroundColor` advanced setting to override the default black background for image files
- background color settings (`FixedPageUI.BackgroundColor`, `EBookUI.BackgroundColor`, `ComicBookUI.BackgroundColor`, `ImageUI.BackgroundColor`) accept `checkered` value to show a checkerboard transparency pattern
- add `CmdChangeBackgroundColor` (`Change Background Color` in `Ctrl + k` [command palette](Command-Palette.md)) to change document background color per-file or for all files of the same type
- `Ctrl + click` on a PDF link opens it in a new tab (instead of navigating in the current tab)
- you can now drag&drop selected text to another application, like a text editor
- added `List Printers` (`CmdListPrinters`) command to `Ctrl + k` Command Palette to list available printers
- add `-log-to-file <file>` cmd-line flag to log to a specific file (like `-log` but with custom log file path)
- move `DefaultImageZoom` advanced setting to `ImageUI.DefaultZoom`, default to `shrink to fit`
- improve `Toggle Use Tabs` (`CmdToggleUseTabs`). You can now transition between using tabs / not using tabs witout restarting the app
- allow showing menu bar when using tabs (previously menu bar was only shown when not using tabs)
- add `CmdScreenshot` (`Take Screenshot` in `Ctrl + k` [command palette](Command-Palette.md)) to capture screenshots of the desktop and all visible windows, saved as PNG files in `Screenshots` sub-directory of SumatraPDF data directory. Global hotkey (e.g. PrtSc) requires a Shortcuts entry.
- you can drag&drop images from a browser onto SumatraPDF window. We'll download it to Downloads folder and open
- add `CmdCropImage` (`Crop Image`) command for cropping images when viewing image files
- add `CmdResizeImage` (`Resize Image`) command for resizing images when viewing image files
- `Ctrl + V` pastes image from clipboard, saves as PNG in Downloads folder and opens it
- Can save images in different formats: PNG, JPEG, BMP, GIF, TIFF.
- add `CmdPdfBake` (`Bake PDF File` in `Ctrl + k` [command palette](Command-Palette.md)) to bake interactive form and annotation content into static graphics in a new PDF file
- add `Fullscreen` advanced setting with `ShowToolbar` and `ShowMenubar` options to show toolbar and menu bar in fullscreen mode. Use `F9` / `F8` to toggle them while in fullscreen
- add `CmdSetScreenshotHotkey` (`Set Screenshot Hotkey` in `Ctrl + k` [command palette](Command-Palette.md)) to set or remove a global hotkey for taking screenshots
- add `Show Errors` in right-click context menu for PDF documents that have mupdf warnings/errors
- add `CmdToggleSmoothScroll` (`Toggle Smooth Scroll`) command to toggle `SmoothScroll` advanced setting
- replace `HideScrollbars` and `UseOverlayScrollbar` settings with `Scrollbars` setting (values: `windows`, `smart`, `overlay`, `hidden`)
- add `CmdTabGroupSave` (`Save Tab Group`) and `CmdTabGroupRestore` (`Restore Tab Group`) commands to save and restore groups of tabs. Saved groups are persisted in `TabGroups` advanced setting
- add `CmdChangeScrollbar` (`Change Scrollbar`) command to open scrollbar mode dialog
- add `CmdZoomShrinkToFit` (`Shrink To Fit`) zoom mode: shows at 100% if page is smaller than view area, otherwise fits page
- add `CmdToggleScrollbarInSinglePage` (`Toggle Scrollbar In Single Page`) command to toggle `ScrollbarInSinglePage` advanced setting
- add `TabsMru` advanced setting and `CmdToggleTabsMru` (`Toggle Tabs MRU`) command to toggle it. It changes order of navigating tabs when usint `Ctrl + Tab` (`CmdNextTabSmart`)
- improve document properties for comic book files (CBZ, CBR, CB7, CBT). We now show list of image files and per-image EXIF metadata
- improve document properties for image files: size, dimensions, DPI, exif metadata
- support encrypted .cbz, .cbr files
- you can drag&drop images from PDF documents to other applications (web apps, image editors, file explorer etc.)
- pen/stylus input now works for text selection on Windows tablets
- add **Read Aloud (TTS)** with word-by-word highlight synced to speech; start from top of page, cursor, or selection; pause, continue, and stop from toolbar and **Read Aloud (TTS)** menu. **Configure natural voices via [NaturalVoiceSAPIAdapter](Read-Aloud-TTS.md#voice-setup)** — default Windows SAPI voices sound robotic without it
- add `CmdReadAloud`, `CmdPauseReadAloud`, `CmdContinueReadAloud`, `CmdStopReadAloud`, `CmdReadAloudFromTopPage`, and `CmdReadAloudSelection` commands; voice picker under **Read Aloud (TTS) → Voice**; advanced setting `ReadAloudVoiceId`
- add **Read Aloud (TTS) → Speed** submenu with preset speaking rates (0.5×, 0.75×, 1.0×, 1.25×, 1.5×, 2.0×); advanced setting `ReadAloudSpeakingRate`
- fix Edit Annotations window not restoring to the correct monitor in multi-monitor setups
- use `GetFileAttributesEx` instead of opening files for change detection on network drives, avoiding Windows Defender re-scans
- fix toolbar page number misalignment when `PrinterAccess` is revoked in `sumatrapdfrestrict.ini`
- add a **Match whole word** toggle to the Find bar (next to **Match Case**) so a search only matches complete words (fixes #4295)
- find-as-you-type now waits briefly after typing stops; pressing Enter searches immediately (fixes #4626)
- highlight the current search match with `FixedPageUI.SelectionColor` and other matches with a secondary orange color (fixes #5740)

## 3.6.1 (2026-04-06)

- bugfixes

## 3.6 (2026-03-17)

- add `DisableAntiAlias` advanced setting and `CmdToggleAntiAlias` command
- add `CmdShowAnnotations`, `CmdHideAnnotations`, `CmdToggleShowAnnotations` commands for temporarily hiding / showing annotations
- add `CmdToggleInverseSearch` to temporarily disable mouse click invoking tex inverse search
- add `bgcolor`, `opacity`, `textsize`, `borderWidth` arguments to `CmdCreateAnnot*` commands
- add `Annotations.FreeTextBackgroundColor` and `Annotations.FreeTextOpacity` advanced settings
- sort thumbnails on home page by most recently used date. Set advanced setting `HomePageSortByFrequentlyRead = true` to revert to pre-3.6 behavior of sorting by frequency of use.
- support brotli compression in PDF files
- in Command Palette, if you start search with `:` we show everything (like in 3.5)
- in Command Palette, when viewing opened files history (`#`), you can press Delete to remove the entry from history
- improved zooming:
  - zooming with pinch touch screen gesture or with ctrl + scroll wheel now zooms around the mouse position and does continuous zoom levels. Used to zoom around top-left corner and progress fixed zoom levels shown in menu
- include manual (`F1` to launch browser with documentation)
- add `LazyLoading` advanced setting, defaults to true. When restoring a session lazy loading delays loading a file until its tab is selected. Makes SumatraPDF startup faster.
- new commands in command palette (`Ctrl + K`):
  - `CmdCloseAllTabs` : "Close All Tabs"
  - `CmdCloseTabsToTheLeft` : "Close Tabs To The Left"
  - `CmdDeleteFile`: "Delete File"
  - `CmdToggleFrequentlyRead` : "Toggle Frequently Read"
  - `CmdToggleLinks` : "Toggle Show Links"
  - `CmdInvokeInverseSearch`
  - `CmdMoveTabRight` (`Ctrl + Shift + PageUp`), `CmdMoveTabLeft` (`Ctrl + Shift + PageDown`) to move tabs left / right, like in Chrome
- add ability to provide arguments to some commands when creating bindings in `Shortcuts`:
  - `CmdCreateAnnot*` commands take a color argument, `openedit` to automatically open edit annotations window when creating an annotation, `copytoclipboard` to copy selection to clipboard and `setcontent` to set contents of annotation to selection
  - `CmdScrollDown`, `CmdScrollUp` : integer argument, how many lines to scroll
  - `CmdGoToNextPage`, `CmdGoToPrevPage` : integer argument, how many pages to advance
  - `CmdNextTabSmart`, `CmdPrevTabSmart` (`Smart Tab Switch`), shortcut: `Ctrl + Tab`, `Ctrl + Shift + Tab`
- added `UIFontSize` advanced setting
- removed `TreeFontWeightOffset` advanced setting
- increase number of thumbnails on home page from 10 => 30
- add `ShowLinks` advanced setting and "Toggle Show Links" (`CmdToggleLinks`) for command palette
- default `ReuseInstance` setting to true
- added `Key` arg to `ExternalViewers` advanced setting (keyboard shortcut)
- added `Key` arg to `SelectionHandlers` advanced setting (keyboard shortcut)
- improved scrolling with mouse wheel and touch gestures
- theming improvements
- go back to opening settings file with default .txt editor (notepad most likely)
- don't exit fullscreen on double-click. must double-click in upper-right corner
- when opening via double-click, if `Ctrl` is pressed will always open in new tab (vs. activating existing tab)
- register for handling `.webp` files
- bug fix: Del should not delete an annotation if editing content
- bug fix: re-enable tree view full row select
- change: `CmdCreateAnnotHighlight` etc. no longer copies selection to clipboard by default. To get that behavior back, you can use `copytoclipboard` argument [instead](Commands.md#cmdcreateannothighlight-and-other-cmdcreateannot).
- change: `Ctrl + Tab` is now `CmdNextTabSmart`, was `CmdNextTab`. `Ctrl + Shift + Tab` is now `CmdPrevTabSmart`, was `CmdPrevTab`. You can [re-bind it](Customizing-keyboard-shortcuts.md) if you prefer old behavior
- `CmdCommandPalette` takes optional `mode` argument: `@` for tab selection, `#` for selecting from file history and `>` for commands.
- command palette no longer shows combined tabs/file history/commands. `CmdCommandPalette` only shows commands. Because of that removed `CmdCommandPaletteNoFiles` because now `CmdCommandPalette` behaves like it
- removed `CmdCommandPaletteOnlyTabs`, replaced by `CmdCommandPaletteNoFiles @`
- `Ctrl + Shift + K` no longer active, use `Ctrl + K`. You can restore this shortcut by binding it to `CmdCommandPalette >` command.
- add `Name` field for shortcuts. If given, the command will show up in Command Palette (`Ctrl + K`)
- closing a current tab now behaves like in Chrome: selects next tab (to the right). We used to select previously active tab, but that's unpredictable and we prefer to align SumatraPDF behavior with other popular apps.
- swapped key bindings: `i` is now CmdTogglePageInfo, `I` is CmdInvertColors. Several people were confused by accidentally typing `i` to invert colors, is less likely to type it accidentally
- allow creating custom themes in advanced settings in `Themes` section. [See docs](https://www.sumatrapdfreader.org/docs/Customize-theme-colors).
- improve scrolling with middle click drag [#4529](https://github.com/sumatrapdfreader/sumatrapdf/issues/4529)
- make built-in keyboard shortcuts work on non-us keyboards (cyrillic , hebrew etc.)
- add `CmdDuplicateInNewTab` (`Open Current Document In New Tab`) command

## 3.5.2 (2023-10-25)

- fix not showing tab text
- make menus in dark themes look more like standard menus (bigger padding)
- fix Bookmarks for folder showing bad file names
- update translations

## 3.5.1 (2023-10-24)

- fix uninstaller crash
- disable lazy loading of files when restoring a session

## 3.5 (2023-10-23)

- Arm 64-bit builds
- dark mode (menu `Settings / Theme` or `Ctrl + K` command `Select next theme`)
  you can use `i` (invert colors) to match the background / text color of rendered
  PDF document. Due to technical limitations, it doesn't work well with images
- `i` (invert colors) is remembered in settings
- `CmdEditAnnotations` select annotation under cursor and open annotation edit window
- rename `CmdShowCursorPosition` => `CmdToggleCursorPosition`
- add `Annotations [ FreeTextColor, FreeTextSize, FreeTextBorderWidth ]` settings
- ability to move annotations. `Ctrl + click` to select annotation and then move via drag & drop
- add `CmdCommandPaletteOnlyTabs` command with `Alt + K` shortcut
- exit full screen / presentation modes via double click with left mouse button
- ability to drag out a tab to open it in new window
- support opening `.avif` images (including inside .cbz/,cbr files)
- respect image orientation `exif` metadata in .jpeg and .png images
- support Adobe Reader syntax for opening files `/A "page=<pageno>#nameddest=<dest>search=<string>`
- add `Next Tab` / `Prev Tab` commands with `Ctrl + PageUp` / `Ctrl + PageDown` shortcuts
- keep Home tab open; add `NoHomeTab` advanced option to disable that
- add context menu to tabs
- bugfix: handle files we can't open in `next file in folder` / `prev file in folder` commands
- command palette: when search starts with `>`, only show commands, not files (like in Visual Studio Code)
- add `reopen last closed` command (`Ctrl + Shift + T`, like in web browsers)
- add `clear history` command
- can send commands via [DDE](https://www.sumatrapdfreader.org/docs/DDE-Commands)
- added `CmdOpenWithExplorer`, `CmdOpenWithDirectoryOpus`, `CmdOpenWithTotalCommander`, `CmdOpenWithDoubleCommander` commands
- enable `CmdCloseOtherTabs`, `CmdCloseTabsToTheRight` commands from command palette
- recognize `PgUp` / `PgDown` and a few more in keyboard shortcuts
- add `-disable-auto-rotation` cmd-line print option
- add `-dde` cmd-line option

## 3.4.6 (2022-06-08)

- fix crashes
- fix hang in Fit Content mode and Bookmark links

## 3.4.5 (2022-06-05)

- fix crashes

## 3.4.4 (2022-06-02)

- restore `HOME` and `END` in find edit field
- fix crashes

## 3.4.3 (2022-05-29)

- re-enable `Backspace` in edit field
- fix installation for all users when using custom installation directory
- re-enable `Copy Image` context menu for comic book files
- fix display of some PDF images
- fix slow loading of some ePub files

## 3.4.2 (2022-05-27)

- make keyboard accelerators work when tree view has focus
- fix `-set-color-range` and `-bg-color` replacing `MainWindowBackground`
- fix crash with incorrectly defined selection handlers

## 3.4.1 (2022-05-25)

- fix downloading of symbols for better crash reports

## 3.4 (2022-05-24)

- [Command Palette](Command-Palette.md)
- [customizable keyboard shortcuts](Customizing-keyboard-shortcuts.md)
- better support for epub files using mupdf's epub engine. Adds text selection and search in ebook files. Better rendering fidelity. On the downside, might be slower.
- [search / translate selected text](Customize-search-translation-services.md) with web services
  - we have few built-in and you can [add your own](https://www.sumatrapdfreader.org/settings/settings3-4#SelectionHandlers)
- installer: `-all-users` cmd-line arg for system-wide install
- added `Annotations.TextIconColor` and `TextIconType` advanced settings
- added `Annotations.UnderlineColor` advanced setting
- added `Annotations.DefaultAuthor` advanced setting
- `i` keyboard shortcuts inverts document colors `Shift + i` does what `i` used to do i.e. show page number
- `u` and `Shift + u` keyboard shortcuts adds underline annotation for currently selected text
- `Delete` / `Backspace` keyboard shortcuts delete an annotation under mouse cursor
- support `.svg` files
- faster scrolling with mouse wheel when cursor over scrollbar
- add `-search` cmd-line option and `[Search("<file>", "<search-term>")]` DDE command
- a way to get list of used fonts in properties window
- support opening `.heic` image files (if Windows heic codec is installed)
- add experimental smooth scrolling (enabled with `SmoothScroll` advanced setting)

## 3.3.3 (2021-07-20)

- fix a crash in PdfFilter.dll

## 3.3.2 (2021-07-19)

- restore showing Table Of Contents for `.chm` files
- fix crashes

## 3.3.1 (2021-07-14)

- fix rotation in DjVu documents

## 3.3 (2021-07-06)

- added support for adding / removing / editing annotations in PDF files. Read [the tutorial](Editing-annotations.md)
- new toolbar
  - changed toolbar to scale with DPI by using new, vector icons
  - added rotate left / right to the toolbar
  - new toolbar:

  ![Toolbar](img/toolbar.png)

- added ability to hide scrollbar (more screen space for the document). Use right-click context menu.
- add `-paperkind=${num}` printing option ([checkin](https://github.com/sumatrapdfreader/sumatrapdf/pull/1815/commits/2104e6104ea759dc4f839c7e8be5973f5a4f0488))

Minor improvements and bug-fixes:

- advanced setting to change font size in bookmarks / favorites tree view e.g. `TreeFontSize = 12`
- support newer versions of ghostscript (≥ 9.54) for opening `.ps` files
- support jpeg-xr images in `.xps` files
- restore tooltips (regression in 3.2)
- update mupdf to latest version
- make silent installation always silent
- don't crash when attempting to zoom in on home page
- don't show "manga" view menu item for documents that are not comic books
- allow opening `fb2.zip` files ([#1657](https://github.com/sumatrapdfreader/sumatrapdf/issues/1657))
- restore ability to save embedded files (fixes [#1557](https://github.com/sumatrapdfreader/sumatrapdf/issues/1557))
- `Alt + Space` opens a sys menu

## 3.2 (2020-03-15)

This release upgrades the core PDF parsing and rendering library mupdf to the latest version. This fixes PDF rendering bugs and improves performance.

Added support for multiple windows with tabs:

- added `File / New Window` (`Ctrl-n`) which opens a new window
- to compare the same file side-by-side, `Ctrl-Shift-n` shortcut opens current file in a new window. The same file is now opened in 2 windows that you can re-arrange as needed
- `-new-window` cmd-line option will open the document in new window
- if you hold `SHIFT` when drag&dropping files from Explorer (and other apps), the file will be opened in a new window

Improved management of favorites:

- context menu (right mouse click) on the document area adds menu items for:
  - showing / hiding favorites view
  - adding current page to favorites (or removing if already is in favorites)
- context menu in bookmarks view adds menu item for adding selected page to favorites

This release no longer supports Windows XP. Latest version that support XP is 3.1.2 that you can download from

[https://www.sumatrapdfreader.org/download-prev.html](https://www.sumatrapdfreader.org/download-prev.html)

## 3.1.2 (2016-08-14)

- fixed issue with icons being purple in latest Windows 10 update
- tell Windows 10 that SumatraPDF can open supported file types

## 3.1.1 (2015-11-02)

- (re)add support for old processors that don’t have SSE2
- support newer versions of unrar.dll
- allow keeping the browser plugin if it’s already installed
- crash fixes

## 3.1 (2015-10-24)

- 64bit builds
- all documents are restored at startup if a window with multiple tabs is closed (or if closing happened through File -> Exit); this can be disabled through the `RestoreSession` advanced setting
- printing happens (again) always as image which leads to more reliable results at the cost of requiring more printer memory; the "Print as Image" advanced printing option has been removed
- scrolling with touchpad (e.g. on Surface Pro) now works
- many crash and other bug fixes

## 3.0 (2014-10-18)

- Tabs! Enabled by default. Use Settings/Options... menu to go back to the old UI
- support table of contents and links in ebook UI
- add support for PalmDoc ebooks
- add support for displaying CB7 and CBT comic books (in addition to CBZ and CBR)
- add support for LZMA and PPMd compression in CBZ comic books
- allow saving Comic Book files as PDF
- swapped keybindings:
  - `F11` : Fullscreen mode (still also `Ctrl + Shift + L`)
  - `F5` : Presentation mode (also `Shift + F11`, still also `Ctrl + L`)
- added a document measurement UI. Press `m` to start. Keep pressing `m` to change measurement units
- new advanced settings: `FullPathInTitle`, `UseSysColors` (no longer exposed through the Options dialog), `UseTabs`
- replaced non-free UnRAR with a free RAR extraction library. If some CBR files fail to open for you, download unrar.dll from https://www.rarlab.com/rar_add.htm and place it alongside SumatraPDF.exe
- deprecated browser plugin. We keep it if it was installed in earlier version

## 2.5.2 (2014-05-13)

- use less memory for comic book files
- PDF rendering fixes

## 2.5.1 (2014-05-07)

- hopefully fix frequent ebook crashes

## 2.5 (2014-05-05)

- 2 page view for ebooks
- new keybindings:
  - `Ctrl + PgDn`, `Ctrl + Right` : go to next page
  - `Ctrl + PgUp`, `Ctrl + Left` : go to previous page
- 10x faster ebook layout
- support JP2 images
- new **[advanced settings](https://www.sumatrapdfreader.org/settings.html)**: `ShowMenuBar`, `ReloadModifiedDocuments`, `CustomScreenDPI`
- left/right clicking no longer changes pages in fullscreen mode (use Presentation mode if you rely on this feature)
- fixed multiple crashes and made multiple minor improvements

## 2.4 (2013-10-01)

- full-screen mode for ebooks (`Ctrl-L`)
- new key bindings:
  - `F9` - show/hide menu (not remembered after quitting)
  - `F8` - show/hide toolbar
- support WebP images (standalone and in comic books)
- support for RAR5 compressed comic books
- fixed multiple crashes

## 2.3.2 (2013-05-25)

- fix changing a language via Settings/Change Language

## 2.3.1 (2013-05-23)

- don't require SSE2 (to support old computers without SSE2 support)

## 2.3 (2013-05-22)

- greater configurability via **[advanced settings](https://www.sumatrapdfreader.org/settings.html)**
- "Go To Page" in ebook ui
- add View/Manga Mode menu item for Comic Book (CBZ/CBR) files
- new key bindings:
  - `Ctrl-Up` : page up
  - `Ctrl-Down` : page down
- add support for OpenXPS documents
- support Deflate64 in Comic Book (CBZ/CBR) files
- fixed missing paragraph indentation in EPUB documents
- printing with "Use original page sizes" no longer centers pages on paper
- reduced size. Installer is ~1MB smaller
- downside: this release no longer supports very old processors without **[SSE2 instructions](https://en.wikipedia.org/wiki/SSE2)**. Using SSE2 makes Sumatra faster. If you have an old computer without SSE2, you need to use 2.2.1.

## 2.2.1 (2013-01-12)

- fixed ebooks sometimes not remembering the viewing position
- fixed Sumatra not exiting when opening files from a network drive
- fixes for most frequent crashes and PDF parsing robustness fixes

## 2.2 (2012-12-24)

- add support for FictionBook ebook format
- add support for PDF documents encrypted with Acrobat X
- “Print as image” compatibility option in print dialog for documents that fail to print properly
- new command-line option: `-manga-mode [1|true|0|false]` for proper display of manga comic books
- many robustness fixes and small improvements

## 2.1.1 (2012-05-07)

- fixes for a few crashes

## 2.1 (2012-05-03)

- support for EPUB ebook format
- added File/Rename menu item to rename currently viewed file (contributed by Vasily Fomin)
- support multi-page TIFF files
- support TGA images
- support for some comic book (CBZ) metadata
- support JPEG XR images (available on Windows Vista or later, for Windows XP the **[Windows Imaging Component](https://www.microsoft.com/en-us/download/details.aspx?id=32)** has to be installed)
- the installer is now signed

## 2.0.1 (2012-04-08)

- fix loading `.mobi` files from command line
- fix a crash loading multiple `.mobi` files at once
- fix a crash showing tooltips for table of contents tree entries

## 2.0 (2012-04-02)

- support for **[MOBI](https://blog.kowalczyk.info/articles/mobi-ebook-reader-viewer-for-windows.html)** eBook format
- support opening CHM documents from network drives
- a selection can be copied to a clipboard as an image by using right-click context menu
- using ucrt to reduce program size

## 1.9 (2011-11-23)

- support for **[CHM](https://blog.kowalczyk.info/articles/chm-reader-viewer-for-windows.html)** documents
- support touch gestures, available on Windows 7 or later. Contributed by Robert Prouse
- open linked audio and video files in an external media player
- improved support for PDF transparency groups

## 1.8 (2011-09-18)

- improved support for PDF form text fields
- various minor improvements and bug fixes
- speedup handling some types of djvu files

## 1.7 (2011-07-18)

- favorites
- improved support for right-to-left languages e.g. Arabic
- logical page numbers are displayed and used, if a document provides them (such as i, ii, iii, etc.)
- allow to restrict SumatraPDF's features with more granularity; see **[sumatrapdfrestrict.ini](https://github.com/sumatrapdfreader/sumatrapdf/blob/master/docs/sumatrapdfrestrict.ini)** for documentation
- `-named-dest` also matches strings in table of contents
- improved support for EPS files (requires Ghostscript)
- more robust installer
- many minor improvements and bugfixes

## 1.6 (2011-05-30)

- add support for displaying DjVu documents
- display Frequently Read list when no document is open
- add support for displaying Postscript documents (requires recent Ghostscript version to be already installed)
- add support for displaying a folder containing images: drag the folder to SumatraPDF window
- support clickable links and a Table of Content for XPS documents
- display printing progress and allow to cancel it
- add Print toolbar button
- experimental: previewing of PDF documents in Windows Vista and 7. Creates thumbnails and displays documents in Explorer's Preview pane. Needs to be explicitly selected during install process. We've had reports that it doesn't work on Windows 7 x64.

## 1.5.1 (2011-04-26)

- fixes for rare crashes

## 1.5 (2011-04-23)

- add support for viewing XPS documents
- add support for viewing CBZ and CBR comic books
- add File/Save Shortcut menu item to create shortcuts to a specific place in a document
- add context menu for copying text, link addresses and comments. In browser plugin it also adds saving and printing commands
- add folder browsing (`Ctrl + Shift + Right` opens next PDF document in the current folder, `Ctrl + Shift + Left` opens previous document)

## 1.4 (2011-03-12)

- browser plugin for Firefox/Chrome/Opera (Internet Explorer is not supported). It's not installed by default so you have to check the appropriate checkbox in the installer
- IFilter that enables full-text search of PDF files in Windows Desktop Search (i.e. search from Windows Vista/7's Start Menu). Also not installed by default
- scrolling with right mouse button
- you can choose a custom installation directory in the installer
- menu items for re-opening current document in Foxit and PDF-XChange (if they're installed)
- we no longer compress the installer executable with mpress. It caused some anti-virus programs to falsely report Sumatra as a virus. The downside is that the binaries on disk are now bigger. Note: we still compress the portable .zip version
- `-title` cmd-line option was removed
- support for AES-256 encrypted PDF documents
- fixed an integer overflow reported by Jeroen van der Gun and other small fixes and improvements to PDF handling

## 1.3 (2011-02-04)

- improved text selection and copying. We now mimic the way a browser or Adobe Reader works: just select text with mouse and use `Ctrl-C` to copy it to a clipboard
- `Shift + Left Mouse` now scrolls the document, `Ctrl + Left mouse` still creates a rectangular selection (for copying images)
- `c` shortcut toggles continuous mode
- `+` / `*` on the numeric keyboard now do zoom and rotation
- added toolbar icons for Fit Page and Fit Width and updated the look of toolbar icons
- add support for back/forward mouse buttons for back/forward navigation
- 1.2 introduces a new full screen mode and made it the default full screen mode. Old mode was still available but not easily discoverable. We've added View/Presentation menu item for new full screen mode and View/Fullscreen menu item for the old full screen mode, to make it more discoverable
- new, improved installer
- improved zoom performance (zooming to 6400% no longer crashes)
- text find uses less memory
- further printing improvements
- translation updates
- updated to latest mupdf for misc bugfixes and improvements
- use libjpeg-turbo library instead of libjpeg, for faster decoding of some PDFs
- updated openjpeg library to version 1.4 and freetype to version 2.4.4
- fixed 2 integer overflows reported by Stefan Cornelius from Secunia Research

## 1.2 (2010-11-26)

- improved printing: faster and uses less resources
- add `Ctrl-Y` as a shortcut for Custom Zoom
- add `Ctrl-A` as a shortcut for Select All Text
- improved full screen mode
- open embedded PDF documents
- allow saving PDF document attachments to disk
- latest fixes and improvements to PDF rendering from mupdf project

## 1.1 (2010-05-20)

- added book view (“View/Book View” menu item) option. It’s known as “Show Cover Page During Two-Up” in Adobe Reader
- added “File/Properties” menu item, showing basic information about PDF file
- added “File/Send by email” menu
- added export as text. When doing “File/Save As”, change “Save As types” from “ PDF documents” to “Text documents”. Don’t expect miracles, though. Conversion to text is not very good in most cases.
- auto-detect commonly used TeX editors for inverse-search command
- bug fixes to PDF handling (more PDFs are shown correctly)
- misc bug fixes and small improvements in UI
- add `Ctrl +` and `Ctrl –` as shortcuts for zooming (matches Adobe Reader)

## 1.0.1 (2009-11-27)

- many memory leaks fixed (Simon Bünzli)
- potential crash due to stack corruption (pointed out by Christophe Devine)
- making Sumatra default PDF reader no longer asks for admin privileges on Vista/Windows 7
- translation updates

## 1.0 (2009-11-17)

- lots of small bug fixes and improvements

## 0.9.4 (2009-07-19)

- improved PDF compatibility (more types of documents can be rendered)
- added settings dialog (contributed by Simon Bünzli)
- improvements in handling unicode
- changed default view from single page to continuous
- SyncTex improvements (contributed by William Blum)
- add option to not remember opened files
- a new icon for documents association (contributed by George Georgiou)
- lots of bugfixes and UI polish

## 0.9.3 (2008-10-07)

- fix an issue with opening non-ascii files
- updated Japanese and Brazilian translation

## 0.9.2 (2008-10-06)

- ability to disable auto-update check
- improved text rendering - should fix problems with overlapping text
- improved font substitution for fonts not present in PDF file
- can now open PDF files with non-ascii names
- improvements to DDE (contributed by Danilo Roascio)
- SyncTex improvements
- improve persistence of state (contributed by Robert Liu)
- fix crash when pressing `Cancel` when entering a password
- updated translations

## 0.9.1 (2008-08-22)

- improved rendering of some PDFs
- support for links inside PDF file
- added `-restrict` and `-title` cmd-line options (contributed by Matthew Wilcoxson)
- enabled SyncTex support which mistakenly disabled in 0.9
- misc fixes and translation updates

## 0.9 (2008-08-10)

- add `Ctrl-P` as print shortcut
- add `F11` as full-screen shortcut
- password dialog no longer shows the password
- support for AES-encrypted PDF files
- updates to SyncTeX/PdfSync integration (contributed by William Blum)
- add `-nameddest` command-line option and DDE commands for jumping to named destination (contributed by Alexander Klenin)
- add `-reuse-instance` command-line option (contributed by William Blum)
- add DDE command to open PDF file (contributed by William Blum)
- removed poppler rendering engine resulting in smaller program and updated to latest mupdf sources
- misc bugfixes and translation updates

## 0.8.1 (2008-05-27)

- automatic reloading of changed PDFs (contributed by William Blum)
- tex integration (contributed by William Blum)
- updated icon for case-sensitivity selection in find (contributed by Sonke Tesch)
- language change is now a separate dialog instead of a menu
- remember more settings (like default view)
- automatic checks for new versions
- add command-line option `-lang $lang`
- add command-line option `-print-dialog` (contributed by Peter Astrand)
- ESC or single mouse click hides selection
- fix showing boxes in table of contents tree
- translation updates

## 0.8 (2008-01-01)

- added search (contributed by MrChuoi)
- added table of contents (contributed by MrChuoi)
- added many translations
- new program icon
- fixed printing
- fixed some crashes
- rendering speedups
- fixed loading of some PDFs
- add command-line option `-esc-to-exit`
- add command-line option `-bgcolor $color`

## 0.7 (2007-07-28)

- added ability to select the text and copy to clipboard - contributed by Tomek Weksej
- made it multi-lingual (13 translations)
- added Save As option
- list of recently opened files is updated immediately
- fixed `.pdf` extension registration on Vista
- added ability to compile as DLL and C# sample application - contributed by Valery Possoz
- mingw compilation fixes and project files for CodeBlocks - contributed by MrChuoi
- fixed a few crashes
- moved the sources to Google Code project hosting

## 0.6 (2007-04-29)

- enable opening password-protected PDFs
- don't allow printing in PDFs that have printing forbidden
- don't automatically reopen files at startup
- fix opening PDFs from network shares
- new, better icon
- reload the document when changing rendering engine
- improve cursor shown when dragging
- fix toolbar appearance on XP and Vista with classic theme
- when MuPDF engine cannot load a file or render a page, we fallback to poppler engine to make rendering more robust
- fixed a few crashes

## 0.5 (2007-03-04)

- fixed rendering problems with some PDF files
- speedups - the application should feel snappy and there should be less waiting for rendering
- added `r` keybinding for reloading currently open PDF file
- added `Ctrl-Shift-+` and `Ctrl-Shift--` keybindings to rotate clockwise and counter-clockwise (just like Acrobat Reader)
- fixed a crash or two

## 0.4 (2007-02-18)

- printing
- ask before registering as a default handler for PDF files
- faster rendering thanks to alternative PDF rendering engine. Previous engine is available as well.
- scrolling with mouse wheel
- fix toolbar issues on win2k
- improve the way fonts directory is found
- improvements to portable mode
- uninstaller completely removes the program
- changed name of preferences files from `prefs.txt` to `sumatrapdfprefs.txt`

## 0.3 (2006-11-25)

- added toolbar for most frequently used operations
- should be more snappy because rendering is done in background and it caches one page ahead
- some things are faster

## 0.2 (2006-08-06)

- added facing, continuous and continuous facing viewing modes
- remember history of opened files
- session saving i.e. on exit remember which files are opened and restore the session when the program is started without any command-line parameters
- ability to open encrypted files
- "Go to page dialog"
- less invasive (less yellow) icon that doesn't jump at you on desktop
- fixed problem where sometimes text wouldn't show (better mapping for fonts; use a default font if can't find the font specified in PDF file)
- handle URI links inside PDF documents
- show "About" screen
- provide a download in a .zip file for those who can't run installation program
- switched to poppler code instead of xpdf

## 0.1 (2006-06-01)

- first version released
