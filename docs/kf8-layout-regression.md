# AZW3 和 MOBI 排版回归测试

从仓库根目录运行。测试使用 Windows 的楷体、宋体、黑体和仿宋。生成的样书、位图和日志保存在本地 `out/kf8-qa-*`，包含书页和本机字体，请勿提交或分发。

```powershell
bun ./cmd/build.ts
bun ./cmd/test-kf8-layout.ts
```

## 传统 MOBI 专项检查

脚本生成未压缩的 MOBI 6 样书，通过原生排版器渲染。测试期间请避免并行运行其他 `-render` 位图测试，它们共用 `render_bench.txt`。

- `nested-left` 和 `nested-right` 的内层单元格应有不同的对齐位置。检查跨行与跨列单元格，确认外层文字没有被挤出页面。
- `wrap-left` 和 `wrap-right` 中的红色方块应分别位于栏左和栏右。图片底部之后的正文恢复整栏宽度。`image-row` 中的两个方块应并排居中。
- `widow-capacity` 测量当前字号下的第一页字数，`widow-short-tail` 在该字数上多加五字。测试会逐字比较跨页提取结果，并检查第二页是否带上前一行。
- `notes` 验证脚注预览和回链目标页，`ordinary-link` 验证普通链接不会触发预览。手动检查时，点击脚注后分别试用复制、关闭和跳转。关闭应保留原阅读位置，跳转后应可通过返回按钮回到正文。
- 手动打开带有多个 `mbp:pagebreak` 的长书，分别在单页和双页模式下翻过章节边界。检查快速跳转时当前页优先显示，预取不会改变阅读位置。

内层表格仅处理独占单元格的文本表格，最多向内递归三层。遇到图片、链接或容纳不下的跨行组时走原有逐行排版。左右绕图仅应用于明确指定 `align="left"` 或 `align="right"` 且剩余栏宽足够的图片。

可在命令末尾追加多个本地 AZW3 和 EPUB 文件路径。AZW3 样书要求能重建 KF8 章节。测试检查目录项数量和页码范围、文件复制一致性、克隆以及首屏渲染。EPUB 样书进行首屏渲染检查。测试进程共用可执行文件旁的 `render_bench.txt`，需依次运行。

## 专项检查

- 合成样书检查中文字体与缺失字体回退、内嵌字体、独立图片、明确右对齐、标题图标、SVG、标点、标题分页、行内样式和主题对比度。
- 《让你少奋斗10年的工作经验》从目录定位准则 3，检查黑板图的深色区域，防止再次仅显示 image40。
- 《田园诗与狂想曲》检查实际脚注预览和回到引用页的链接。
- 《跑步革命》用临时副本排除已有字号偏好。分别以 12 和 20 磅打开，要求同一文本的页码发生变化，章节相同且定位页与全文搜索结果一致。

## 隐藏窗口测试

在 PowerShell 中将 `$book` 设为一本超过六页的 AZW3 路径。测试独立启动阅读窗口，禁用偏好保存，检查三种阅读模式下的阅读区尺寸变化及主题切换。

```powershell
$env:SUMATRA_TEST_KF8_VIEWPORT = "$PWD\out\kf8-viewport-test.txt"
try {
    & .\out\dbg64\SumatraPDF-Plus.exe -render 1 "$book" | Out-Null
    Get-Content $env:SUMATRA_TEST_KF8_VIEWPORT
    if ($LASTEXITCODE) { throw "Viewport test failed" }
} finally {
    Remove-Item Env:SUMATRA_TEST_KF8_VIEWPORT
}
```

## 2026-12-14 性能抽样

在同一台 Windows 电脑上交替运行优化前后的调试程序，各五次。用《跑步革命》执行 `-render 1`，统计从进程启动到退出的耗时和每 10 毫秒采集的进程峰值工作集。耗时中位数从 1140 毫秒降至 1096 毫秒，峰值工作集中位数从 139 MiB 降至 132 MiB。这项测量包含启动和多页渲染，无法单独反映首次显示延迟。
