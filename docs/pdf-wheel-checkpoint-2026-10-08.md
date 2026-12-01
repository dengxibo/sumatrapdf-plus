# PDF wheel scrolling, 2026-10-08

Report: intermittent wheel stalls in a four-page PDF in continuous, fit-width mode; scrollbar track clicks still move the document.

Changes:

- Correct the inverted `isCont` flag in `CanvasOnMouseWheel`. Non-continuous page navigation must not run for continuous views.
- With smooth scrolling disabled, route full wheel notches through the same direct pixel scrolling path as precision deltas. This avoids repeated synchronous scrollbar line messages and their intermediate position/edge state. Preserve smooth scrolling, zoom modifiers, horizontal scrolling and explicit page navigation paths.
- Forward wheel messages received by the focused TOC tree when their screen position is inside the document canvas. Wheel input over the sidebar stays with the sidebar.

Validation:

- Used the PDF shown in the recording, in an isolated instance/settings directory, with continuous fit-width mode and the sidebar visible.
- Scrolled across page boundaries in both directions, including the first-page bottom shown in the recording. Verified single-notch movement and document movement after sidebar wheel input. The latter changed vertical position from 23% to 18%; sidebar wheel input itself left the document at 23%.
- The original intermittent stall was not reproduced reliably in the baseline instance. These are confirmed code defects and successful regression scenarios, rather than proof of a unique triggering cause for the recording.
- C++ compilation and linking succeeded with zero warnings/errors. The build script subsequently failed copying an OCR DLL because another running instance held that DLL open. The linked candidate executable was copied to `out/toc-fix/SumatraPDF-Plus-wheel-fix.exe` and used for the GUI checks.
- `test_util.exe`: 102850 tests passed. `git diff --check` passed for the changed source files.

No user settings or user-running instances were changed or closed.

## Follow-up: hesitation at the page seam

The user's follow-up isolates a short hesitation where two pages are visible. `RenderVisibleParts` requests each visible page with `prioritize=true`, but `RenderCache::RequestRendering` previously aborted active work and removed queued work for every other page. Thus requesting one visible page could cancel the other visible page, including on every subsequent wheel event. This is separate from wheel event routing.

Priority cancellation now retains all pages for which `DisplayModel::PageVisible` is true. Off-screen work is still cancelled for jumps, and existing tile/zoom invalidation remains unchanged. This also applies to facing-page views.

The incremental build completed successfully with zero warnings/errors. The current utility binary passed all 102821 tests; these do not measure frame timing. GUI smoke checks with the same PDF traversed the first/second-page seam in both directions (18% → 23% → 33% → 18%) and the third/fourth-page seam. Both pages displayed and scrolling continued. Screenshot-based checks do not establish a quantitative reduction in frame latency. Candidate: `out/toc-fix/SumatraPDF-Plus-wheel-boundary-fix.exe`.

## Follow-up: short-page jump and upward hesitation

`WheelPageFitsView` triggered `WheelFlipPage` even in continuous mode. A short landscape attachment therefore changed the wheel semantics to whole-page navigation. Restrict that shortcut to non-continuous modes; explicit fit-content navigation stays unchanged.

Automatic OCR scheduling also called `OcrPageShouldRecognize` on the UI thread at page changes, which can extract structured text while contending with rendering. The automatic single-page scheduling path now checks only OCR cache/tried metadata; the existing worker performs the scanned-page check before recognition. Explicit recognition and document-wide scheduling retain their existing behavior. This removes a potential source of seam latency when Auto OCR is enabled; the user's remaining slight hesitation was not quantitatively attributed to OCR.

GUI validation: from the same PDF's fourth page, one upward notch moved the content 48 pixels (100% → 98%), without jumping to the third page. Further upward input crossed the third/fourth seam (88%); the second/first seam also scrolled upward (27% → 22%). Utility binary: all 102951 tests passed. C++ compile/link: zero warnings/errors. Post-build OCR DLL copy failed because a running instance held the DLL; the linked candidate remains usable with the existing sidecar. Candidate: `out/toc-fix/SumatraPDF-Plus-continuous-distance-fix.exe`.

## Measured follow-up: synchronous page-change UI work

Temporary instrumentation split `ScrollYBy`, `PageNoChanged`, and `OnPaintDocument` timings. Isolated native instances used the same PDF, continuous fit-width, visible TOC, and Light-Warm matching-theme document colors. Logs are in `out/wheel-freeze/wheel-*-trace.log`. Diagnostic instrumentation was removed from the delivery source.

Before this change, cached-page scroll calculation/render submission took under 0.1 ms, but page-change work raised scroll handling to 9.338 ms for 4→3 and 18.497 ms for 3→4. Painting took about 3–5 ms separately. The full toolbar update consumed roughly 6–8 ms and unnecessarily visited every tab's annotation/tooltip state. Page-number updates also remeasured and moved the controls despite unchanged total count. Native TOC selection could synchronously repaint, adding 7.8 ms in one measured transition.

Changes:

- Add an optional page-change-only toolbar refresh, limited to navigation and reading controls; retain full refreshes for existing callers.
- Keep the page slot geometry when the total count text is unchanged; count changes still use the existing layout path.
- Avoid redundant TOC selection, and suppress synchronous tree painting during programmatic selection, followed by the existing invalidation.

After these changes, measured scroll handling was 4.210 ms for 4→3 and 4.337 ms for 3→4. In the latter, cumulative toolbar/page-text/TOC/OCR timings were 2.219/2.526/2.791/3.250 ms. These are sampled UI-thread handler measurements, not an end-to-end frame benchmark or proof that every possible driver-dependent hitch is eliminated. Both pages remained visible and the TOC selection updated. Delivery: `out/toc-fix/SumatraPDF-Plus-seam-ui-fix.exe`.

## 2026-10-09: reproduced smooth-scroll lock stalls

The earlier isolated settings had SmoothScroll=false, unlike the user's current SmoothScroll=true. Consequently direct ScrollYBy measurements missed the animation timer path. Retested the same four-page ministry notification PDF with SmoothScroll=true, continuous fit-width, visible TOC, Light-Warm and DocumentColorMode=theme. No user settings or user-running instances were modified.

Temporary tracing of canvas messages, ScrollYTo and PageNoChanged reproduced 196.361 ms (3->2) and 303.307 ms (2->1) ScrollYTo stalls. RecalcVisibleParts took 0.005-0.009 ms and render submission 0.070-0.192 ms. Toolbar work alone consumed 194.737 and 301.461 ms. Logs: out/wheel-freeze/smooth-lock.log.

The reduced toolbar refresh still called IsCmdAvailable/IsCmdEnabled, which build a menu context. The context performs annotation/link/image hit testing, potentially lazy page extraction and waits on PDF engine/render locks. These queries are unrelated to navigation button state. The toolbar's cached PDF audio presence query also called GetFzPageInfoFast, whose pagesLock acquisition blocks despite its name.

Fix: page-change toolbar refresh now computes navigation/session state directly, without constructing menu contexts. Cached audio presence uses GetFzPageInfoCanFail and only reads fully loaded pages; explicit playback retains its loading path. Full toolbar refresh callers are unchanged. Custom pause-reading buttons retain their speaking-state condition.

Instrumented candidate results (out/wheel-freeze/smooth-nolock.log): 12 toolbar samples, maximum 0.810 ms; 188 smooth-scroll timer messages, maximum 2.658 ms; 197 paint messages, maximum 6.742 ms. Both directions through the portrait-page seams and the landscape fourth-page seam were exercised. A normal wheel notch took 2.785 ms. Large synthetic wheel deltas (e.g. 6600) generate many scrollbar line updates in one handler and took up to 80.182 ms; this is separate from the reproduced animation page-change lock stalls. Startup cursor hit-testing still showed a 425.836 ms event and is not claimed fixed here. These are sampled UI handler timings, not display latency measurements.

Temporary tracing was removed before delivery. C++ compile/link succeeded with zero warnings/errors; the post-build OCR DLL copy was blocked by an existing running instance (EBUSY). Existing sidecars remain available. Utility binary passed all 102385 tests; scoped git diff --check passed. Delivery: out/toc-fix/SumatraPDF-Plus-seam-lock-fix.exe.

## 2026-10-09: remaining mouse-input stalls (follow-up)

The toolbar-only fix was incomplete. Expanded tracing included WM_SETCURSOR and WM_MOUSEMOVE, rather than treating short animation handlers as proof of smooth interaction. The non-smooth comparison log (out/wheel-freeze/seam-off-unique.log) recorded repeated cursor stalls of 204-232 ms while scrolling and startup stalls up to 850.410 ms. Fine tracing (seam-cursor.log) measured page-element hit testing at 347.610 and 552.163 ms, while annotation checks in those samples were below 0.1 ms.

OnSetCursorMouseNone eagerly loaded page links AND images. Image preparation calls GetFzPageInfo(loadQuick=false), extracting structured text with preserved images on the UI thread. Full-page scanned PDFs make that expensive. PDF hover now reads cached elements; PDF render workers prepare native links using quick loading, so ordinary native links can show the hand cursor without hover loading. EPUB retains lazy link preparation. Click and context-menu paths retain full extraction; cached PDF hover no longer proactively prepares image elements.

After removing eager elements, a separate WM_MOUSEMOVE stall of 434.534 ms remained (seam-on-verify.log). OnMouseMove called ReadAloudCanReadFromCursor, whose helper IsOverText(..., true) explicitly loads text despite its comment claiming it runs only for explicit reading commands. Replaced that hover call with cache-only IsOverText. Actual reading commands retain on-demand loading. Both hover annotation checks also use a new cached-only path with TryEnterCriticalSection(docLock); click/edit/media operations retain the existing loading path. The intermediate 531.827 ms mouse-move event was not quantitatively attributed solely to annotations.

Validation: same ministry PDF, visible sidebar, continuous fit width, Auto OCR, matching Light-Warm colors. Separate settings directories were used for smooth on/off; a previously shared test settings directory changed to SmoothScroll=false during the session, so it was not used as proof of the on case. The final on-verify settings explicitly read SmoothScroll=true. Final trace (seam-input-final.log), first 355 cursor/mouse-move samples each: maxima 2.919 ms and 1.239 ms; 63 animation timer samples max 2.181 ms; 77 paint samples max 5.808 ms. The initial upward transition crossed 3->2->1. No continuous animation timer interval over 32 ms occurred in the initial upward pass. Cold pages can still briefly lack a rendered bitmap while background rendering completes; these measurements do not guarantee zero perceived hitch under every input pattern. Large synthetic wheel inputs still run many scrollbar line updates in one message and are not ordinary-notch latency measurements.

Temporary tracing removed. Final C++ compile/link: zero warnings/errors. The post-build OCR DLL copy again failed with EBUSY because existing instances held the sidecar; linked executable is usable with existing dependencies. All 102577 utility tests passed; scoped diff whitespace checks passed. Delivery: out/toc-fix/SumatraPDF-Plus-seam-input-fix.exe.
