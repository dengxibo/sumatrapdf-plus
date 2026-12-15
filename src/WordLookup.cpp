/* Copyright 2022 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "utils/Dpi.h"
#include "utils/FileUtil.h"
#include "utils/ScopedWin.h"
#include "utils/ThreadUtil.h"
#include "utils/UITask.h"
#include "utils/WinUtil.h"

#include "wingui/UIModels.h"
#include "wingui/Layout.h"
#include "wingui/WinGui.h"

#include "Settings.h"
#include "AppSettings.h"
#include "GlobalPrefs.h"
#include "SumatraPDF.h"
#include "MainWindow.h"
#include "DocController.h"
#include "EngineBase.h"
#include "EngineAll.h"
#include "DisplayModel.h"
#include "TextSelection.h"
#include "Theme.h"
#include "Translations.h"
#include "LookupAudio.h"
#include "LookupTtsVoice.h"
#include "FloatingPopupStyle.h"
#include "Selection.h"
#include "SelectionToolbar.h"
#include "TextToSpeech.h"
#include "OfflineSpeech.h"
#include "EdgeSpeechTransport.h"
#include "MediaOverlayPlayer.h"
#include "PdfPageAudio.h"
#include "Toolbar.h"
#include "WindowTab.h"
#include "WordLookup.h"
#include "InlineTranslate.h"
#include "CharConv.h"

// Experimental: pause read-aloud when opening word lookup, resume on close.
// Set to false (or revert WordLookup.cpp + SumatraPDF.h/cpp exports) to disable.
static const bool kWordLookupResumeReadAloud = true;

static bool IsChineseLookupWord(const char* word);
static bool IsEnglishLookupWord(const char* word);
static const char* LookupHeadwordTitleTemp(const char* title);

#include "DarkModeSubclass.h"

#include "utils/Log.h"

#include <algorithm>

struct OfflineDictionary;

constexpr int kPopupDx = 340;
constexpr int kCardPad = 20;
constexpr int kCardPadTop = 12;
constexpr int kCardPadBottom = 14;
constexpr int kCloseBtnSz = 16;
constexpr int kLookupSpeakerGap = 4;
constexpr UINT_PTR kSpeakerHoverTimerId = 9101;
constexpr int kSpeakerHoverTimerMs = 16;
constexpr float kSpeakerHoverAnimStep = 0.18f;
constexpr int kSpeakerPlayMinFrames = 48;
constexpr int kSpeakerWaveCycleFrames = 44;
constexpr int kLoadingDotCycleFrames = 10;
constexpr int kPopupGap = 10;
constexpr int kPaintMaxContentDy = 560;
constexpr int kMaxLookupTabs = 8;
constexpr int kMaxLookupDefs = 24;
constexpr int kMaxChineseLookupWindowChars = 8;
constexpr int kMaxChineseLookupLookbackChars = 3;

struct DictDefinition {
    char* en = nullptr;
    char* zh = nullptr;
};

struct DictSense {
    char* label = nullptr;
    char* headword = nullptr;
    char* fl = nullptr;
    char* ipa = nullptr;
    char* exampleEn = nullptr;
    char* exampleZh = nullptr;
    bool hasAudio = false;
    Vec<DictDefinition> definitions;
};

static void FreeDictSense(DictSense* s) {
    if (!s) {
        return;
    }
    str::Free(s->label);
    str::Free(s->headword);
    str::Free(s->fl);
    str::Free(s->ipa);
    str::Free(s->exampleEn);
    str::Free(s->exampleZh);
    for (size_t i = 0; i < s->definitions.size(); i++) {
        str::Free(s->definitions.at(i).en);
        str::Free(s->definitions.at(i).zh);
    }
    s->definitions.Reset();
}

struct LookupFlowHit {
    Rect rc;
    char* word = nullptr;
};

struct WordLookupWnd : Wnd {
    WordLookupWnd() = default;
    ~WordLookupWnd() override;

    bool Create(MainWindow* win, const char* word, Point screenPos);
    void SetLoading(const char* word);
    void SetResults(const char* word, DictSense* senses, int nSenses, OfflineDictionary* audioDict, u64 audioOffset,
                    u32 audioSize, const char* audioExt);
    void PlayAudio();
    void SelectTab(int tab);
    void UpdateChrome();
    void LayoutCloseButton();

    void OnPaint(HDC hdc, PAINTSTRUCT* ps) override;
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) override;

    MainWindow* win = nullptr;
    char* queryWord = nullptr;
    DictSense* senses = nullptr;
    int nSenses = 0;
    int currTab = 0;
    bool isLoading = false;
    Point anchorPos{};
    bool userPositioned = false;

    HFONT font = nullptr;
    HFONT headwordFont = nullptr;
    HFONT chineseHeadwordFont = nullptr;
    HFONT chineseIndexFont = nullptr;
    HFONT englishFont = nullptr;
    HFONT senseNumberFont = nullptr;
    int dpi = 0;
    bool fontOwned = false;
    bool headwordFontOwned = false;
    Rect closeBtnPos;
    Rect speakerBtnPos;
    Rect tabRects[kMaxLookupTabs];
    bool closeBtnHover = false;
    bool speakerBtnHover = false;
    bool resumeReadAloudOnClose = false;
    bool resumePdfAudioOnClose = false;
    bool resumeMediaOverlayOnClose = false;
    WindowTab* readAloudTab = nullptr;
    float speakerHoverAnim = 0.f;
    bool speakerPlaying = false;
    int speakerWaveTick = 0;
    int speakerPlayFrames = 0;
    int loadingDotTick = 0;
    int tabHover = -1;

    OfflineDictionary* audioDict = nullptr;
    u64 audioOffset = 0;
    u32 audioSize = 0;
    char* audioExt = nullptr;
    Vec<LookupFlowHit> flowHits;
    int lookupGen = 0;
    bool closeRequested = false;
    bool clearSelectionOnClose = false;
    Vec<SelectionOnPage>* sourceSelection = nullptr;
};

static WordLookupWnd* gWordLookupWnd = nullptr;
static void StopCurrentLookupAudio(bool clearSpeakerAnim = true);
static void PositionWordLookup(WordLookupWnd* wnd, Point screenPos);

static void ApplyLookupFonts(WordLookupWnd* wnd, int dpi);
static void RelookupInPopup(WordLookupWnd* wnd, const char* word);

static void ClearLookupFlowHits(Vec<LookupFlowHit>& hits) {
    for (int i = 0; i < hits.Size(); i++) {
        str::Free(hits[i].word);
        hits[i].word = nullptr;
    }
    hits.Reset();
}

static bool LookupShouldResumeReadAloud(const WordLookupWnd* wnd) {
    return kWordLookupResumeReadAloud && wnd && wnd->resumeReadAloudOnClose;
}

static void WordLookupResumeReadAloudIfNeeded(WordLookupWnd* wnd) {
    if (!wnd) {
        return;
    }
    WindowTab* tab = wnd->readAloudTab;
    bool tts = LookupShouldResumeReadAloud(wnd);
    bool pdf = wnd->resumePdfAudioOnClose;
    bool narration = wnd->resumeMediaOverlayOnClose;
    wnd->resumeReadAloudOnClose = false;
    wnd->resumePdfAudioOnClose = false;
    wnd->resumeMediaOverlayOnClose = false;
    wnd->readAloudTab = nullptr;
    if (!tab) {
        return;
    }
    if (tts && CanContinueReadAloud(tab)) {
        ReadAloudContinueInTab(tab);
    } else if (pdf) {
        PdfPageAudioResumeAfterLookup(tab);
    } else if (narration) {
        MediaOverlayResumePaused();
    }
    if ((tts || pdf || narration) && tab->win) {
        ToolbarUpdateStateForWindow(tab->win, true);
    }
}

static COLORREF LookupPopupBg() {
    COLORREF bg = FloatingPopupBg();
    return ThemeUsesDarkChrome() ? BlendFloatingPopupColors(bg, ThemeReadingTextColor(), 0.065f) : bg;
}

static COLORREF LookupPopupText() {
    return ThemeUsesDarkChrome() ? ThemeReadingTextColor() : FloatingPopupTextColor();
}

static COLORREF LookupPopupSecondaryText() {
    if (ThemeUsesDarkChrome()) {
        return BlendFloatingPopupColors(LookupPopupText(), LookupPopupBg(), 0.12f);
    }
    return FloatingPopupMutedTextColor();
}

static int LookupPx(HWND hwnd, int x) {
    int dpi = 96;
    if (gWordLookupWnd && gWordLookupWnd->dpi >= 72 && (!hwnd || hwnd == gWordLookupWnd->hwnd)) {
        dpi = gWordLookupWnd->dpi;
    } else if (hwnd) {
        dpi = DpiGet(hwnd);
    }
    return MulDiv(x, dpi, 96);
}

static HFONT CreateScaledFontFrom(HFONT base, int pct, int weight = 0, const WCHAR* face = nullptr) {
    if (!base) {
        return nullptr;
    }
    LOGFONTW lf{};
    GetObjectW(base, sizeof(lf), &lf);
    lf.lfHeight = MulDiv(lf.lfHeight, pct, 100);
    if (weight > 0) {
        lf.lfWeight = weight;
    }
    if (face) {
        lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
        lf.lfCharSet = DEFAULT_CHARSET;
    }
    return CreateFontIndirectW(&lf);
}

// Segoe UI has no CJK bold master. Raising lfWeight faux-bolds the fallback face.
// Prefer a family that actually ships the heavier cut.
static bool LookupSelectedFaceIs(HFONT font, const WCHAR* face, const WCHAR* alt) {
    if (!font) {
        return false;
    }
    HDC dc = GetDC(nullptr);
    if (!dc) {
        return false;
    }
    HFONT old = (HFONT)SelectObject(dc, font);
    WCHAR got[LF_FACESIZE]{};
    int n = GetTextFaceW(dc, dimof(got), got);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    if (n <= 0) {
        return false;
    }
    return str::EqI(got, face) || (alt && str::EqI(got, alt));
}

static HFONT CreateChineseHeadwordFont(HFONT sizeSource) {
    // Bold (700) clogs a two-character headword. The variable Noto face only
    // honors SemiBold when the named instance is requested; a weight of 600
    // on "Noto Serif SC" still comes back as 700.
    constexpr int pct = 140;
    struct Face {
        const WCHAR* request;
        const WCHAR* alt;
        int weight;
    };
    const Face faces[] = {
        {L"Noto Serif SC SemiBold", nullptr, FW_NORMAL},
        {L"Source Han Serif SC", L"思源宋体", FW_SEMIBOLD},
        {L"思源宋体", nullptr, FW_SEMIBOLD},
        {L"Microsoft YaHei UI", nullptr, FW_SEMIBOLD},
        {L"Microsoft YaHei", L"微软雅黑", FW_SEMIBOLD},
    };
    for (const Face& face : faces) {
        HFONT font = CreateScaledFontFrom(sizeSource, pct, face.weight, face.request);
        if (font && LookupSelectedFaceIs(font, face.request, face.alt)) {
            return font;
        }
        if (font) {
            DeleteObject(font);
        }
    }
    return CreateScaledFontFrom(sizeSource, pct);
}

static void ApplyLookupFonts(WordLookupWnd* wnd, int dpi) {
    if (!wnd || dpi < 72 || (wnd->dpi == dpi && wnd->font)) {
        return;
    }
    if (wnd->fontOwned && wnd->font) {
        DeleteObject(wnd->font);
    }
    if (wnd->headwordFontOwned && wnd->headwordFont) {
        DeleteObject(wnd->headwordFont);
    }
    if (wnd->chineseHeadwordFont) {
        DeleteObject(wnd->chineseHeadwordFont);
    }
    if (wnd->chineseIndexFont) {
        DeleteObject(wnd->chineseIndexFont);
    }
    if (wnd->englishFont) {
        DeleteObject(wnd->englishFont);
    }
    if (wnd->senseNumberFont) {
        DeleteObject(wnd->senseNumberFont);
    }
    wnd->font = nullptr;
    wnd->headwordFont = nullptr;
    wnd->fontOwned = false;
    wnd->headwordFontOwned = false;
    wnd->dpi = dpi;
    HFONT base = GetAppFontForDpi(dpi);
    wnd->font = CreateScaledFontFrom(base, 132);
    wnd->fontOwned = wnd->font && wnd->font != base;
    if (!wnd->font) {
        wnd->font = base;
    }
    HFONT bigger = GetAppBiggerFontForDpi(dpi);
    wnd->chineseHeadwordFont = CreateChineseHeadwordFont(bigger);
    // Homograph indexes (参1) stay in the UI face. The serif title has no matching digit.
    wnd->chineseIndexFont = CreateScaledFontFrom(wnd->font, 62, FW_SEMIBOLD);
    wnd->headwordFont = CreateScaledFontFrom(bigger, 109, FW_SEMIBOLD);
    wnd->headwordFontOwned = wnd->headwordFont && wnd->headwordFont != bigger;
    if (!wnd->headwordFont) {
        wnd->headwordFont = bigger;
    }
    wnd->englishFont = CreateScaledFontFrom(wnd->font, 100, FW_NORMAL, L"Georgia");
    // Standalone circled digits can fill their em square in the fallback font.
    wnd->senseNumberFont = CreateScaledFontFrom(wnd->font, 74);
}

static const char* AbbreviateFl(const char* fl) {
    if (str::IsEmpty(fl)) {
        return nullptr;
    }
    if (str::EqI(fl, "noun") || str::EqI(fl, "plural noun")) {
        return "n.";
    }
    if (str::EqI(fl, "verb") || str::EqI(fl, "transitive verb") || str::EqI(fl, "intransitive verb")) {
        return "v.";
    }
    if (str::EqI(fl, "adjective")) {
        return "adj.";
    }
    if (str::EqI(fl, "adverb")) {
        return "adv.";
    }
    if (str::EqI(fl, "preposition")) {
        return "prep.";
    }
    if (str::EqI(fl, "conjunction")) {
        return "conj.";
    }
    if (str::EqI(fl, "interjection")) {
        return "interj.";
    }
    if (str::EqI(fl, "pronoun")) {
        return "pron.";
    }
    if (str::Eq(fl, "名") || str::StartsWith(fl, "名")) {
        return "n.";
    }
    if (str::Eq(fl, "动")) {
        return "v.";
    }
    if (str::Eq(fl, "形")) {
        return "adj.";
    }
    if (str::Eq(fl, "副")) {
        return "adv.";
    }
    if (str::Eq(fl, "代")) {
        return "pron.";
    }
    if (str::Eq(fl, "介")) {
        return "prep.";
    }
    if (str::Eq(fl, "连")) {
        return "conj.";
    }
    if (str::Eq(fl, "叹")) {
        return "interj.";
    }
    return fl;
}

static COLORREF LookupSpeakerHoverBgColor() {
    if (ThemeUsesDarkChrome()) {
        return AccentColor(ThemeWindowControlBackgroundColor(), 22);
    }
    return AccentColor(LookupPopupBg(), 22);
}

static bool HasAudioMeta(const DictSense* sense) {
    return sense && sense->hasAudio;
}

static TempStr LookingUpTextTemp(int dotPhase) {
    int dots = (dotPhase % 3) + 1;
    return str::FormatTemp("%s%.*s", _TRA("Looking up"), dots, "...");
}

static Rect LookupCardRect(HWND hwnd) {
    Rect card = ClientRect(hwnd);
    if (card.dx < 1) {
        card.dx = 1;
    }
    if (card.dy < 1) {
        card.dy = 1;
    }
    return card;
}

static void UpdateLookupWindowRgn(WordLookupWnd* wnd) {
    if (!wnd || !wnd->hwnd) {
        return;
    }
    UpdateFloatingPopupWindowRgn(wnd->hwnd, kFloatingPopupCornerRadius);
}

WordLookupWnd::~WordLookupWnd() {
    ClearLookupFlowHits(flowHits);
    StopCurrentLookupAudio();
    if (hwnd) {
        KillTimer(hwnd, kSpeakerHoverTimerId);
    }
    str::Free(queryWord);
    str::Free(audioExt);
    if (fontOwned && font) {
        DeleteObject(font);
    }
    if (headwordFontOwned && headwordFont) {
        DeleteObject(headwordFont);
    }
    if (chineseHeadwordFont) {
        DeleteObject(chineseHeadwordFont);
    }
    if (chineseIndexFont) {
        DeleteObject(chineseIndexFont);
    }
    if (englishFont) {
        DeleteObject(englishFont);
    }
    if (senseNumberFont) {
        DeleteObject(senseNumberFont);
    }
    if (senses) {
        for (int i = 0; i < nSenses; i++) {
            FreeDictSense(&senses[i]);
        }
        free(senses);
    }
}

static void SafeDeleteWordLookupWnd(WordLookupWnd* wnd) {
    if (!wnd) {
        return;
    }
    if (gWordLookupWnd == wnd) {
        gWordLookupWnd = nullptr;
    }
    MainWindow* win = wnd->win;
    Vec<SelectionOnPage>* sel = wnd->sourceSelection;
    bool clearSelection = wnd->clearSelectionOnClose;
    // Stop lookup TTS (Chinese or English fallback) before resuming document read-aloud.
    if (wnd->speakerPlaying) {
        TtsStop();
        wnd->speakerPlaying = false;
    }
    WordLookupResumeReadAloudIfNeeded(wnd);
    delete wnd;
    // Keep the highlight while a translation or Ask AI popup still shows this passage.
    if (clearSelection && !IsInlineTranslatePopupVisible()) {
        ClearSelectionIfCurrent(win, sel);
    }
}

static void RequestCloseWordLookup(WordLookupWnd* wnd, bool clearSelection) {
    if (!wnd) {
        return;
    }
    if (wnd->closeRequested) {
        // A document close must not wipe a selection the user did not dismiss.
        if (!clearSelection) {
            wnd->clearSelectionOnClose = false;
        }
        return;
    }
    // Only the popup still on screen owns the highlight. A replaced one must not clear it.
    wnd->clearSelectionOnClose = clearSelection && wnd == gWordLookupWnd;
    wnd->closeRequested = true;
    auto fn = MkFunc0(SafeDeleteWordLookupWnd, wnd);
    uitask::Post(fn, "SafeDeleteWordLookupWnd");
}

void CloseWordLookup(bool clearSelection) {
    RequestCloseWordLookup(gWordLookupWnd, clearSelection);
}

bool IsWordLookupVisible() {
    WordLookupWnd* wnd = gWordLookupWnd;
    return wnd && wnd->hwnd && IsWindowVisible(wnd->hwnd);
}

void RefreshWordLookupTheme() {
    WordLookupWnd* wnd = gWordLookupWnd;
    if (!wnd || !wnd->hwnd) {
        return;
    }
    HWND popupHwnd = wnd->hwnd;
    COLORREF colTxt = LookupPopupText();
    COLORREF colBg = LookupPopupBg();
    wnd->SetColors(colTxt, colBg);
    if (UseDarkModeLib() && ThemeUsesDarkChrome()) {
        DarkMode::removeWindowCtlColorSubclass(popupHwnd);
    } else if (UseDarkModeLib()) {
        DarkMode::removeWindowCtlColorSubclass(popupHwnd);
    }
    UpdateWindowCaptionTheme(popupHwnd);
    wnd->UpdateChrome();
    uint flags = RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN;
    RedrawWindow(popupHwnd, nullptr, nullptr, flags);
}

static bool IsAudioReady(const DictSense* sense) {
    return HasAudioMeta(sense);
}

static bool IsLookupAudioPlaying() {
    return LookupAudioIsPlaying();
}

static bool IsLookupSpeakerPlaybackActive(WordLookupWnd* wnd) {
    if (!wnd) {
        return false;
    }
    if (IsLookupAudioPlaying()) {
        return true;
    }
    // Chinese lookup and English entries without a clip use TTS.
    return TtsIsSpeaking() && (IsChineseLookupWord(wnd->queryWord) || IsEnglishLookupWord(wnd->queryWord));
}

static void EnsureSpeakerAnimTimer(WordLookupWnd* wnd);

static void StopCurrentLookupAudio(bool clearSpeakerAnim) {
    LookupAudioStop();
    if (clearSpeakerAnim && gWordLookupWnd) {
        gWordLookupWnd->speakerPlaying = false;
        gWordLookupWnd->speakerWaveTick = 0;
        gWordLookupWnd->speakerPlayFrames = 0;
        EnsureSpeakerAnimTimer(gWordLookupWnd);
    }
}

static char* UnescapeDictField(const char* s) {
    if (!s) {
        return nullptr;
    }
    StrBuilder res;
    for (const char* p = s; *p; p++) {
        if (*p == '\\') {
            p++;
            if (*p == 'n') {
                res.AppendChar('\n');
            } else if (*p == 't') {
                res.AppendChar('\t');
            } else if (*p == 'r') {
                res.AppendChar('\r');
            } else if (*p) {
                res.AppendChar(*p);
            }
            continue;
        }
        res.AppendChar(*p);
    }
    return res.StealData();
}

struct DictIndexEntry {
    char* word = nullptr;
    u64 dataOffset = 0;
    u32 dataSize = 0;
    u64 audioOffset = 0;
    u32 audioSize = 0;
    char* audioExt = nullptr;
};

struct OfflineDictionary {
    char* dir = nullptr;
    char* dataPath = nullptr;
    char* audioPath = nullptr;
    Vec<DictIndexEntry*> entries;
    bool loaded = false;
    bool failed = false;
};

static OfflineDictionary gOfflineDict;
static OfflineDictionary gOfflineDictZh;

static CRITICAL_SECTION gOfflineDictCs;
static volatile LONG gOfflineDictCsReady = 0;

static CRITICAL_SECTION* OfflineDictCs() {
    if (InterlockedCompareExchange(&gOfflineDictCsReady, 1, 0) == 0) {
        InitializeCriticalSection(&gOfflineDictCs);
        InterlockedExchange(&gOfflineDictCsReady, 2);
        return &gOfflineDictCs;
    }
    while (InterlockedCompareExchange(&gOfflineDictCsReady, 2, 2) != 2) {
        YieldProcessor();
    }
    return &gOfflineDictCs;
}

static bool IsDictPackagePresent(const char* dir) {
    if (str::IsEmpty(dir)) {
        return false;
    }
    // English lookup needs idx + dat only; SumatraDictAudio.dat is optional (pronunciation).
    return file::Exists(path::JoinTemp(dir, "SumatraDict.idx")) && file::Exists(path::JoinTemp(dir, "SumatraDict.dat"));
}

static bool IsDictPackagePresentZh(const char* dir) {
    if (str::IsEmpty(dir)) {
        return false;
    }
    return file::Exists(path::JoinTemp(dir, "SumatraDictZh.idx")) &&
           file::Exists(path::JoinTemp(dir, "SumatraDictZh.dat"));
}

static TempStr OfflineDictionaryDirTemp() {
    if (!str::IsEmpty(gGlobalPrefs->offlineDictionaryPath)) {
        const char* custom = gGlobalPrefs->offlineDictionaryPath;
        if (IsDictPackagePresent(custom) || IsDictPackagePresentZh(custom)) {
            return str::DupTemp(custom);
        }
    }
    TempStr dictSubDir = GetPathInExeDirTemp("dict");
    if (IsDictPackagePresent(dictSubDir) || IsDictPackagePresentZh(dictSubDir)) {
        return dictSubDir;
    }
    // Legacy layout: dictionaries next to the executable.
    TempStr exeDir = GetSelfExeDirTemp();
    if (IsDictPackagePresent(exeDir) || IsDictPackagePresentZh(exeDir)) {
        return exeDir;
    }
    return dictSubDir;
}

static DictIndexEntry* ParseDictIndexLine(char* line) {
    char* cols[6]{};
    int nCols = 0;
    char* start = line;
    for (char* p = line; *p && nCols < dimof(cols); p++) {
        if (*p == '\t') {
            *p = 0;
            cols[nCols++] = start;
            start = p + 1;
        }
    }
    if (nCols < dimof(cols)) {
        cols[nCols++] = start;
    }
    if (nCols < 5 || str::IsEmpty(cols[0])) {
        return nullptr;
    }
    auto* e = new DictIndexEntry();
    e->word = str::Dup(cols[0]);
    e->dataOffset = (u64)_strtoui64(cols[1], nullptr, 10);
    e->dataSize = (u32)strtoul(cols[2], nullptr, 10);
    e->audioOffset = (u64)_strtoui64(cols[3], nullptr, 10);
    e->audioSize = (u32)strtoul(cols[4], nullptr, 10);
    if (nCols >= 6 && !str::IsEmpty(cols[5])) {
        e->audioExt = str::Dup(cols[5]);
    } else {
        e->audioExt = str::Dup("");
    }
    return e;
}

static bool LoadOfflineDictionaryIndex(OfflineDictionary* dict, const char* dictDir, const char* idxName,
                                       const char* dataName, const char* audioName) {
    ScopedCritSec lock(OfflineDictCs());
    if (dict->loaded) {
        return true;
    }
    if (dict->failed) {
        return false;
    }

    TempStr idxPath = path::JoinTemp(dictDir, idxName);
    ByteSlice idxData = file::ReadFile(idxPath);
    if (!idxData.data() || idxData.size() == 0) {
        dict->failed = true;
        return false;
    }
    char* data = (char*)idxData.data();
    char* end = data + idxData.size();
    char* line = data;
    for (char* p = data; p <= end; p++) {
        if (p == end || *p == '\n') {
            char saved = *p;
            *p = 0;
            char* s = line;
            if (str::StartsWith(s, UTF8_BOM)) {
                s += 3;
            }
            // Index lines may end with a field-separator tab; don't use TrimWSInPlace here
            // because it treats '\t' as whitespace and drops the last empty column.
            size_t sLen = str::Len(s);
            while (sLen > 0 && (s[sLen - 1] == '\n' || s[sLen - 1] == '\r')) {
                s[--sLen] = 0;
            }
            if (!str::IsEmpty(s) && !str::StartsWith(s, "#")) {
                DictIndexEntry* e = ParseDictIndexLine(s);
                if (e) {
                    dict->entries.Append(e);
                }
            }
            *p = saved;
            line = p + 1;
        }
    }
    free(idxData.data());

    if (dict->entries.size() == 0) {
        dict->failed = true;
        return false;
    }
    dict->dir = str::Dup(dictDir);
    dict->dataPath = path::Join(nullptr, dictDir, dataName);
    if (audioName) {
        TempStr audioPath = path::JoinTemp(dictDir, audioName);
        if (file::Exists(audioPath)) {
            dict->audioPath = path::Join(nullptr, dictDir, audioName);
        }
    }
    dict->loaded = true;
    return true;
}

static bool LoadOfflineDictionary() {
    if (gOfflineDict.loaded) {
        return true;
    }
    if (gOfflineDict.failed) {
        return false;
    }

    TempStr dictDir = OfflineDictionaryDirTemp();
    if (!IsDictPackagePresent(dictDir)) {
        gOfflineDict.failed = true;
        return false;
    }
    return LoadOfflineDictionaryIndex(&gOfflineDict, dictDir, "SumatraDict.idx", "SumatraDict.dat",
                                      "SumatraDictAudio.dat");
}

static bool LoadOfflineDictionaryZh() {
    if (gOfflineDictZh.loaded) {
        return true;
    }
    if (gOfflineDictZh.failed) {
        return false;
    }

    TempStr dictDir = OfflineDictionaryDirTemp();
    if (!IsDictPackagePresentZh(dictDir)) {
        gOfflineDictZh.failed = true;
        return false;
    }
    return LoadOfflineDictionaryIndex(&gOfflineDictZh, dictDir, "SumatraDictZh.idx", "SumatraDictZh.dat", nullptr);
}

static bool AnyOfflineDictionaryLoaded() {
    bool en = LoadOfflineDictionary();
    bool zh = LoadOfflineDictionaryZh();
    return en || zh;
}

bool IsOfflineDictionaryAvailable() {
    return AnyOfflineDictionaryLoaded();
}

static int CompareDictWord(const char* a, const char* b) {
    return strcmp(a, b);
}

static DictIndexEntry* FindDictIndexEntryIn(OfflineDictionary* dict, const char* word) {
    if (!dict || !dict->loaded) {
        return nullptr;
    }
    int lo = 0;
    int hi = (int)dict->entries.size() - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        DictIndexEntry* e = dict->entries.at(mid);
        int cmp = CompareDictWord(word, e->word);
        if (cmp == 0) {
            return e;
        }
        if (cmp < 0) {
            hi = mid - 1;
        } else {
            lo = mid + 1;
        }
    }
    return nullptr;
}

static DictIndexEntry* FindDictIndexEntryInZh(const char* word) {
    DictIndexEntry* e = FindDictIndexEntryIn(&gOfflineDictZh, word);
    if (e) {
        return e;
    }
    char* simplified = TraditionalToSimplified(word);
    defer {
        str::Free(simplified);
    };
    if (!simplified || str::Eq(simplified, word)) {
        return nullptr;
    }
    return FindDictIndexEntryIn(&gOfflineDictZh, simplified);
}

struct DictLookupHit {
    DictIndexEntry* entry = nullptr;
    OfflineDictionary* dict = nullptr;
};

static DictLookupHit FindDictLookupHit(const char* word) {
    DictLookupHit hit;
    if (gOfflineDict.loaded) {
        hit.entry = FindDictIndexEntryIn(&gOfflineDict, word);
        if (hit.entry) {
            hit.dict = &gOfflineDict;
            return hit;
        }
    }
    if (gOfflineDictZh.loaded) {
        hit.entry = FindDictIndexEntryInZh(word);
        if (hit.entry) {
            hit.dict = &gOfflineDictZh;
        }
    }
    return hit;
}

static void AppendLookupCandidate(StrVec& candidates, const char* s) {
    if (!str::IsEmpty(s)) {
        candidates.Append(str::Dup(s));
    }
}

static void AddIrregularPluralFallbacks(StrVec& candidates, const char* word) {
    size_t n = str::Len(word);
    if (n >= 3 && str::EndsWith(word, "men")) {
        TempStr base = str::FormatTemp("%.*sman", (int)n - 3, word);
        AppendLookupCandidate(candidates, base);
    }
    static const char* kIrregularPlurals[][2] = {
        {"children", "child"},     {"feet", "foot"},        {"teeth", "tooth"},        {"geese", "goose"},
        {"mice", "mouse"},         {"oxen", "ox"},          {"people", "person"},      {"leaves", "leaf"},
        {"lives", "life"},         {"loaves", "loaf"},      {"knives", "knife"},       {"wives", "wife"},
        {"wolves", "wolf"},        {"halves", "half"},      {"calves", "calf"},        {"shelves", "shelf"},
        {"thieves", "thief"},      {"selves", "self"},      {"criteria", "criterion"}, {"phenomena", "phenomenon"},
        {"bacteria", "bacterium"}, {"fungi", "fungus"},     {"cacti", "cactus"},       {"foci", "focus"},
        {"alumni", "alumnus"},     {"syllabi", "syllabus"}, {"nuclei", "nucleus"},     {"stimuli", "stimulus"},
    };
    for (size_t i = 0; i < dimof(kIrregularPlurals); i++) {
        if (str::Eq(word, kIrregularPlurals[i][0])) {
            AppendLookupCandidate(candidates, kIrregularPlurals[i][1]);
        }
    }
}

static void AddIrregularVerbFallbacks(StrVec& candidates, const char* word) {
    static const char* kIrregularVerbs[][2] = {
        {"arisen", "arise"},  {"arose", "arise"},      {"awoken", "awake"},     {"awoke", "awake"},
        {"beaten", "beat"},   {"became", "become"},    {"been", "be"},          {"begun", "begin"},
        {"began", "begin"},   {"bent", "bend"},        {"bidden", "bid"},       {"bitten", "bite"},
        {"blown", "blow"},    {"blew", "blow"},        {"broken", "break"},     {"brought", "bring"},
        {"built", "build"},   {"bought", "buy"},       {"caught", "catch"},     {"chosen", "choose"},
        {"chose", "choose"},  {"came", "come"},        {"dealt", "deal"},       {"dug", "dig"},
        {"done", "do"},       {"did", "do"},           {"drawn", "draw"},       {"drew", "draw"},
        {"dreamt", "dream"},  {"driven", "drive"},     {"drove", "drive"},      {"drunk", "drink"},
        {"drank", "drink"},   {"eaten", "eat"},        {"ate", "eat"},          {"fallen", "fall"},
        {"fell", "fall"},     {"fed", "feed"},         {"felt", "feel"},        {"fought", "fight"},
        {"flown", "fly"},     {"flew", "fly"},         {"forbidden", "forbid"}, {"forgotten", "forget"},
        {"forgot", "forget"}, {"forgiven", "forgive"}, {"froze", "freeze"},     {"frozen", "freeze"},
        {"given", "give"},    {"gave", "give"},        {"gone", "go"},          {"went", "go"},
        {"grown", "grow"},    {"grew", "grow"},        {"had", "have"},         {"heard", "hear"},
        {"held", "hold"},     {"hidden", "hide"},      {"hid", "hide"},         {"kept", "keep"},
        {"knelt", "kneel"},   {"known", "know"},       {"knew", "know"},        {"laid", "lay"},
        {"led", "lead"},      {"leant", "lean"},       {"leapt", "leap"},       {"learnt", "learn"},
        {"lent", "lend"},     {"lost", "lose"},        {"made", "make"},        {"meant", "mean"},
        {"met", "meet"},      {"mistaken", "mistake"}, {"mistook", "mistake"},  {"paid", "pay"},
        {"proven", "prove"},  {"ridden", "ride"},      {"rode", "ride"},        {"risen", "rise"},
        {"rang", "ring"},     {"rung", "ring"},        {"ran", "run"},          {"said", "say"},
        {"seen", "see"},      {"saw", "see"},          {"sold", "sell"},        {"sent", "send"},
        {"sewn", "sew"},      {"shaken", "shake"},     {"shook", "shake"},      {"shaven", "shave"},
        {"shone", "shine"},   {"shown", "show"},       {"shrank", "shrink"},    {"shrunk", "shrink"},
        {"slept", "sleep"},   {"slid", "slide"},       {"slung", "sling"},      {"smelt", "smell"},
        {"sought", "seek"},   {"spoken", "speak"},     {"spent", "spend"},      {"spilt", "spill"},
        {"spoilt", "spoil"},  {"sprung", "spring"},    {"stood", "stand"},      {"stolen", "steal"},
        {"stole", "steal"},   {"stuck", "stick"},      {"stung", "sting"},      {"struck", "strike"},
        {"strung", "string"}, {"striven", "strive"},   {"strove", "strive"},    {"sworn", "swear"},
        {"swore", "swear"},   {"swept", "sweep"},      {"swollen", "swell"},    {"swam", "swim"},
        {"swum", "swim"},     {"swung", "swing"},      {"taken", "take"},       {"took", "take"},
        {"taught", "teach"},  {"told", "tell"},        {"thought", "think"},    {"threw", "throw"},
        {"thrown", "throw"},  {"torn", "tear"},        {"trod", "tread"},       {"understood", "understand"},
        {"woken", "wake"},    {"woke", "wake"},        {"worn", "wear"},        {"wove", "weave"},
        {"woven", "weave"},   {"won", "win"},          {"written", "write"},    {"wrote", "write"},
    };
    for (size_t i = 0; i < dimof(kIrregularVerbs); i++) {
        if (str::Eq(word, kIrregularVerbs[i][0])) {
            AppendLookupCandidate(candidates, kIrregularVerbs[i][1]);
        }
    }
}

static void AddInflectionFallbacks(StrVec& candidates, const char* word) {
    size_t n = str::Len(word);
    if (n < 4) {
        return;
    }
    if (str::EndsWith(word, "ies") && n > 4) {
        TempStr base = str::FormatTemp("%.*sy", (int)n - 3, word);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "ied") && n > 4) {
        TempStr base = str::FormatTemp("%.*sy", (int)n - 3, word);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "ing") && n > 5) {
        TempStr base = str::DupTemp(word, n - 3);
        AppendLookupCandidate(candidates, base);
        if (n > 6 && word[n - 4] == word[n - 5]) {
            base = str::DupTemp(word, n - 4);
            AppendLookupCandidate(candidates, base);
        }
        base = str::FormatTemp("%.*se", (int)n - 3, word);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "ed") && n > 4) {
        TempStr base = str::DupTemp(word, n - 2);
        AppendLookupCandidate(candidates, base);
        if (n > 5 && word[n - 3] == word[n - 4]) {
            base = str::DupTemp(word, n - 3);
            AppendLookupCandidate(candidates, base);
        }
        base = str::FormatTemp("%.*se", (int)n - 2, word);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "es") && n > 4) {
        TempStr base = str::DupTemp(word, n - 2);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "s") && n > 3) {
        TempStr base = str::DupTemp(word, n - 1);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "ier") && n > 4) {
        TempStr base = str::FormatTemp("%.*sy", (int)n - 3, word);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "iest") && n > 5) {
        TempStr base = str::FormatTemp("%.*sy", (int)n - 4, word);
        AppendLookupCandidate(candidates, base);
    }
    if (str::EndsWith(word, "er") && n > 4) {
        AppendLookupCandidate(candidates, str::DupTemp(word, n - 2));
        if (word[n - 2] == 'e') {
            AppendLookupCandidate(candidates, str::DupTemp(word, n - 1));
        }
        if (n > 5 && word[n - 3] == word[n - 4]) {
            AppendLookupCandidate(candidates, str::DupTemp(word, n - 3));
        }
    }
    if (str::EndsWith(word, "est") && n > 5) {
        AppendLookupCandidate(candidates, str::DupTemp(word, n - 3));
        if (word[n - 3] == 'e') {
            AppendLookupCandidate(candidates, str::DupTemp(word, n - 2));
        }
        if (n > 6 && word[n - 4] == word[n - 5]) {
            AppendLookupCandidate(candidates, str::DupTemp(word, n - 4));
        }
    }
}

static char* NormalizeLookupWord(const char* word) {
    char* normalized = str::Dup(word);
    str::TrimWSInPlace(normalized, str::TrimOpt::Both);
    str::ToLowerInPlace(normalized);
    return normalized;
}

static bool IsChineseLookupWord(const char* word) {
    if (str::IsEmpty(word)) {
        return false;
    }
    bool hasCjk = false;
    const char* p = word;
    while (*p) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x80) {
            // Headwords often include ASCII notes, e.g. "群 (＊羣)". Allow those, but any
            // Latin letter means this is not a Chinese lookup key.
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
                return false;
            }
            p++;
            continue;
        }
        int len = 1;
        if ((c & 0xE0) == 0xC0) {
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
        }
        for (int i = 1; i < len; i++) {
            if (!p[i] || ((unsigned char)p[i] & 0xC0) != 0x80) {
                return false;
            }
        }
        if (len >= 3) {
            hasCjk = true;
        }
        p += len;
    }
    return hasCjk;
}

// Text to speak for Chinese lookup: prefer the user's selection, not headword notes.
// Strip dictionary sense indexes like "的 1" / "的1" so TTS does not say the number.
static TempStr StripChineseDictSpeakTextTemp(const char* s) {
    if (str::IsEmpty(s)) {
        return nullptr;
    }
    size_t n = str::Len(s);
    // Trim trailing ASCII spaces/tabs and sense digits ("的 1", "的1").
    while (n > 0) {
        char c = s[n - 1];
        if (c == ' ' || c == '\t' || (c >= '0' && c <= '9')) {
            n--;
            continue;
        }
        break;
    }
    if (n == 0) {
        return nullptr;
    }
    return str::DupTemp(s, n);
}

static TempStr LookupChineseSpeakTextTemp(WordLookupWnd* wnd, DictSense* sense) {
    const char* raw = nullptr;
    if (wnd && !str::IsEmpty(wnd->queryWord) && IsChineseLookupWord(wnd->queryWord)) {
        // queryWord may have been replaced by a long headword after fetch; if it still
        // looks like a short selection (no ASCII paren note), use it.
        if (!str::FindChar(wnd->queryWord, '(') && !str::FindChar(wnd->queryWord, ')')) {
            raw = wnd->queryWord;
        }
    }
    if (!raw && sense && !str::IsEmpty(sense->headword)) {
        // Strip " (＊…)" / " (...)" variant note for cleaner TTS.
        const char* h = sense->headword;
        const char* paren = str::FindChar(h, '(');
        if (paren && paren > h) {
            while (paren > h && (paren[-1] == ' ' || paren[-1] == '\t')) {
                paren--;
            }
            if (paren > h) {
                raw = str::DupTemp(h, (size_t)(paren - h));
            } else {
                raw = h;
            }
        } else {
            raw = h;
        }
    }
    if (!raw) {
        raw = wnd ? wnd->queryWord : nullptr;
    }
    return StripChineseDictSpeakTextTemp(raw);
}

static DictLookupHit FindBestChineseDictLookupHit(const char* word, char** matchedWordOut) {
    DictLookupHit hit;
    if (!gOfflineDictZh.loaded) {
        return hit;
    }
    size_t n = str::Len(word);
    size_t maxBytes = (size_t)kMaxChineseLookupWindowChars * 3;
    if (n > maxBytes) {
        n = maxBytes;
    }
    for (size_t len = n; len >= 3; len -= 3) {
        TempStr candidate = str::DupTemp(word, len);
        hit.entry = FindDictIndexEntryInZh(candidate);
        if (hit.entry) {
            hit.dict = &gOfflineDictZh;
            *matchedWordOut = str::Dup(candidate);
            return hit;
        }
    }
    return hit;
}

static DictLookupHit FindBestDictLookupHit(const char* word, char** matchedWordOut) {
    if (IsChineseLookupWord(word)) {
        char* trimmed = str::Dup(word);
        str::TrimWSInPlace(trimmed, str::TrimOpt::Both);
        defer {
            str::Free(trimmed);
        };
        return FindBestChineseDictLookupHit(trimmed, matchedWordOut);
    }

    char* normalized = NormalizeLookupWord(word);
    defer {
        str::Free(normalized);
    };
    StrVec candidates;
    AppendLookupCandidate(candidates, normalized);
    AddIrregularPluralFallbacks(candidates, normalized);
    AddIrregularVerbFallbacks(candidates, normalized);
    AddInflectionFallbacks(candidates, normalized);
    DictLookupHit hit;
    for (int i = 0; i < candidates.Size(); i++) {
        char* candidate = candidates.At(i);
        hit = FindDictLookupHit(candidate);
        if (hit.entry) {
            *matchedWordOut = str::Dup(candidate);
            break;
        }
    }
    candidates.Reset();
    return hit;
}

static char* ReadFileSliceTemp(const char* path, u64 offset, u32 size) {
    FILE* f = file::OpenFILE(path);
    if (!f) {
        return nullptr;
    }
    defer {
        fclose(f);
    };
    if (_fseeki64(f, (i64)offset, SEEK_SET) != 0) {
        return nullptr;
    }
    char* data = AllocArrayTemp<char>((size_t)size + 1);
    size_t nRead = fread(data, 1, size, f);
    if (nRead != size) {
        return nullptr;
    }
    data[size] = 0;
    return data;
}

static u8* ReadAudioSlice(const OfflineDictionary* dict, u64 offset, u32 size) {
    if (!dict || !dict->audioPath || size == 0) {
        return nullptr;
    }
    FILE* f = file::OpenFILE(dict->audioPath);
    if (!f) {
        return nullptr;
    }
    defer {
        fclose(f);
    };
    if (_fseeki64(f, (i64)offset, SEEK_SET) != 0) {
        return nullptr;
    }
    u8* data = AllocArray<u8>(size);
    size_t nRead = fread(data, 1, size, f);
    if (nRead != size) {
        free(data);
        return nullptr;
    }
    return data;
}

static int ReadLineField(char*& p, char* end, char** out) {
    if (p >= end) {
        *out = nullptr;
        return 0;
    }
    char* start = p;
    while (p < end && *p != '\n') {
        p++;
    }
    char saved = *p;
    *p = 0;
    str::TrimWSInPlace(start, str::TrimOpt::Right);
    *out = UnescapeDictField(start);
    *p = saved;
    if (p < end) {
        p++;
    }
    return 1;
}

static int ReadLineInt(char*& p, char* end) {
    char* s = nullptr;
    ReadLineField(p, end, &s);
    int n = atoi(s ? s : "0");
    str::Free(s);
    return n;
}

static bool ParseDefinitionLine(char* line, DictDefinition* def) {
    char* tab = strchr(line, '\t');
    if (tab) {
        *tab = 0;
        def->en = UnescapeDictField(line);
        def->zh = UnescapeDictField(tab + 1);
    } else {
        def->en = UnescapeDictField(line);
    }
    return def->en || def->zh;
}

static bool LineLooksLikeDefCount(const char* line) {
    if (str::IsEmpty(line)) {
        return false;
    }
    for (const char* p = line; *p; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
    }
    return true;
}

static bool IsPosAbbrevLabel(const char* label) {
    if (str::IsEmpty(label)) {
        return false;
    }
    if (str::EqI(label, "n.") || str::EqI(label, "v.") || str::EqI(label, "adj.") || str::EqI(label, "adv.") ||
        str::EqI(label, "pron.") || str::EqI(label, "prep.") || str::EqI(label, "conj.") ||
        str::EqI(label, "interj.") || str::EqI(label, "m.") || str::EqI(label, "part.") || str::EqI(label, "def.")) {
        return true;
    }
    // single-character Chinese part-of-speech markers from the dictionary
    if (str::Len(label) <= 4) {
        const char* p = label;
        if ((unsigned char)*p >= 0x80) {
            return str::Eq(label, "名") || str::Eq(label, "动") || str::Eq(label, "形") || str::Eq(label, "副") ||
                   str::Eq(label, "代") || str::Eq(label, "介") || str::Eq(label, "连") || str::Eq(label, "叹") ||
                   str::Eq(label, "量") || str::Eq(label, "助");
        }
    }
    return false;
}

static const char* LookupChinesePinyin(DictSense* sense) {
    if (!sense) {
        return nullptr;
    }
    // Polyphone senses put the reading on the tab label (qiào / shāo). Prefer that over
    // the shared entry-level ipa, which is often only the first reading for every sense.
    if (sense->label && sense->label[0] && !IsPosAbbrevLabel(sense->label)) {
        return sense->label;
    }
    if (sense->ipa && sense->ipa[0]) {
        return sense->ipa;
    }
    return nullptr;
}

// Offline entries store British and American as "BrE/ /AmE", without outer
// slashes. The popup adds one pair. When the two readings are the same, that
// draws /kɔːz/ /kɔːz/. Keep a single reading in that case.
static TempStr FormatEnglishPhoneticTemp(const char* ipa) {
    if (str::IsEmpty(ipa)) {
        return nullptr;
    }
    const char* sep = str::Find(ipa, "/ /");
    if (sep && sep > ipa) {
        size_t leftLen = (size_t)(sep - ipa);
        const char* right = sep + 3;
        if (str::Len(right) == leftLen && str::EqN(ipa, right, leftLen)) {
            TempStr one = str::DupTemp(ipa, leftLen);
            return str::FormatTemp("/%s/", one);
        }
    }
    return str::FormatTemp("/%s/", ipa);
}

static TempStr LookupPhoneticLineTemp(WordLookupWnd* wnd, DictSense* sense, const char* title) {
    if (!sense || str::IsEmpty(title)) {
        return nullptr;
    }
    // Polyphone tabs (qiào / shāo) already show the reading. Part-of-speech tabs
    // (n. / v. / 名 / 动) do not, so the phonetic line stays.
    if (wnd && !wnd->isLoading && wnd->nSenses > 1 && wnd->senses) {
        bool tabsAreReadings = true;
        int nTabs = std::min(wnd->nSenses, kMaxLookupTabs);
        for (int i = 0; i < nTabs; i++) {
            const char* label = wnd->senses[i].label;
            if (str::IsEmpty(label) || IsPosAbbrevLabel(label)) {
                tabsAreReadings = false;
                break;
            }
        }
        if (tabsAreReadings) {
            return nullptr;
        }
    }
    if (IsChineseLookupWord(title)) {
        const char* py = LookupChinesePinyin(sense);
        return py ? str::DupTemp(py) : nullptr;
    }
    if (sense->ipa && sense->ipa[0]) {
        return FormatEnglishPhoneticTemp(sense->ipa);
    }
    return nullptr;
}

static DictSense* ParseDictEntry(const char* data, int* nSensesOut) {
    *nSensesOut = 0;
    if (str::IsEmpty(data) || !str::StartsWith(data, "SDICT1\n")) {
        return nullptr;
    }
    char* copy = str::Dup(data);
    defer {
        str::Free(copy);
    };
    char* p = copy + str::Len("SDICT1\n");
    char* end = copy + str::Len(copy);
    char* headword = nullptr;
    char* ipa = nullptr;
    ReadLineField(p, end, &headword);
    ReadLineField(p, end, &ipa);
    int nSenses = ReadLineInt(p, end);
    if (nSenses <= 0 || nSenses > kMaxLookupTabs) {
        str::Free(headword);
        str::Free(ipa);
        return nullptr;
    }
    auto* senses = AllocArray<DictSense>(nSenses);
    for (int i = 0; i < nSenses; i++) {
        DictSense* s = &senses[i];
        s->headword = str::Dup(headword);
        s->ipa = str::Dup(ipa);
        ReadLineField(p, end, &s->label);
        ReadLineField(p, end, &s->fl);
        char* pinyinOrCount = nullptr;
        ReadLineField(p, end, &pinyinOrCount);
        int nDefsTotal = 0;
        if (LineLooksLikeDefCount(pinyinOrCount)) {
            nDefsTotal = str::IsEmpty(pinyinOrCount) ? 0 : atoi(pinyinOrCount);
        } else {
            str::Free(s->ipa);
            s->ipa = str::Dup(pinyinOrCount);
            nDefsTotal = ReadLineInt(p, end);
        }
        str::Free(pinyinOrCount);
        for (int j = 0; j < nDefsTotal; j++) {
            char* line = nullptr;
            ReadLineField(p, end, &line);
            if (line && j < kMaxLookupDefs) {
                DictDefinition def;
                ParseDefinitionLine(line, &def);
                s->definitions.Append(def);
            }
            str::Free(line);
        }
        ReadLineField(p, end, &s->exampleEn);
        ReadLineField(p, end, &s->exampleZh);
    }
    str::Free(headword);
    str::Free(ipa);
    *nSensesOut = nSenses;
    return senses;
}

struct LookupResult {
    char* word = nullptr;
    DictSense* senses = nullptr;
    int nSenses = 0;
    bool ok = false;
    OfflineDictionary* audioDict = nullptr;
    u64 audioOffset = 0;
    u32 audioSize = 0;
    char* audioExt = nullptr;
};

static LookupResult* FetchWordLookup(const char* word) {
    auto* res = new LookupResult();
    res->word = str::Dup(word);

    char* matchedWord = nullptr;
    DictLookupHit hit = FindBestDictLookupHit(word, &matchedWord);
    defer {
        str::Free(matchedWord);
    };
    if (!hit.entry || !hit.dict) {
        return res;
    }
    char* entryData = ReadFileSliceTemp(hit.dict->dataPath, hit.entry->dataOffset, hit.entry->dataSize);
    if (!entryData) {
        return res;
    }
    res->senses = ParseDictEntry(entryData, &res->nSenses);
    if (res->senses && res->nSenses > 0) {
        bool hasAudio = hit.dict != &gOfflineDictZh && hit.dict->audioPath && hit.entry->audioSize > 0 &&
                        !str::IsEmpty(hit.entry->audioExt);
        if (hasAudio) {
            res->audioDict = hit.dict;
            res->audioOffset = hit.entry->audioOffset;
            res->audioSize = hit.entry->audioSize;
            res->audioExt = str::Dup(hit.entry->audioExt);
            for (int i = 0; i < res->nSenses; i++) {
                res->senses[i].hasAudio = true;
            }
        }
        str::ReplaceWithCopy(&res->word, res->senses[0].headword ? res->senses[0].headword : word);
        res->ok = true;
    }
    return res;
}

static int CalcTextDy(HDC hdc, HFONT font, const char* txt, int dx, UINT fmt) {
    if (str::IsEmpty(txt)) {
        return 0;
    }
    HFONT oldFont = (HFONT)SelectObject(hdc, font ? font : GetAppFont());
    TempWStr txtW = ToWStrTemp(txt);
    RECT r{0, 0, dx, 0};
    DrawTextW(hdc, txtW, -1, &r, fmt | DT_CALCRECT | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
    return RectDy(r);
}

static int CalcFontLineDy(HDC hdc, HFONT font) {
    HFONT oldFont = (HFONT)SelectObject(hdc, font ? font : GetAppFont());
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, oldFont);
    return tm.tmHeight + tm.tmExternalLeading;
}

// Invisible hit boxes for English words in text that DrawText already painted.
// Double-click looks the word up. Nothing here is drawn.
static void CollectLookupFlowHits(HDC hdc, HFONT font, const char* txt, int x, int y, int right, int limitY,
                                  Vec<LookupFlowHit>* hits) {
    if (!hits || str::IsEmpty(txt) || right <= x) {
        return;
    }
    TempWStr ws = ToWStrTemp(txt);
    int n = str::Leni(ws);
    if (n <= 0) {
        return;
    }
    HFONT useFont = font ? font : GetAppFont();
    HFONT oldFont = (HFONT)SelectObject(hdc, useFont);
    RECT lineRc{0, 0, 10000, 0};
    DrawTextW(hdc, L"Mg", 2, &lineRc, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE);
    int lineH = RectDy(lineRc);
    if (lineH < 1) {
        lineH = 1;
    }
    int left = x;
    int cx = x;
    int cy = y;
    auto newLine = [&]() {
        cx = left;
        cy += lineH;
    };
    int i = 0;
    while (i < n) {
        WCHAR c = ws[i];
        if (c == '\r') {
            i++;
            continue;
        }
        if (c == '\n') {
            newLine();
            i++;
            continue;
        }
        int start = i;
        bool lookup = false;
        if (c == ' ' || c == '\t') {
            i++;
        } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
            lookup = true;
            i++;
            while (i < n) {
                WCHAR d = ws[i];
                bool wordCh =
                    (d >= 'A' && d <= 'Z') || (d >= 'a' && d <= 'z') || (d >= '0' && d <= '9') || d == '\'' || d == '-';
                if (!wordCh) {
                    break;
                }
                i++;
            }
        } else {
            i++;
        }
        int len = i - start;
        SIZE sz{};
        GetTextExtentPoint32W(hdc, ws + start, len, &sz);
        int pieceDx = (int)sz.cx;
        bool isSpace = ws[start] == ' ' || ws[start] == '\t';
        if (isSpace) {
            if (cx == left) {
                continue;
            }
            if (cx + pieceDx > right) {
                newLine();
                continue;
            }
        } else if (cx > left && cx + pieceDx > right) {
            newLine();
        }
        if (lookup && len > 0 && cy < limitY) {
            char* word = ToUtf8(ws + start, (size_t)len);
            if (word) {
                LookupFlowHit hit;
                hit.rc = Rect(cx, cy, pieceDx > 0 ? pieceDx : 1, lineH);
                hit.word = word;
                hits->Append(hit);
            }
        }
        cx += pieceDx;
    }
    SelectObject(hdc, oldFont);
}

static int HitTestLookupFlow(WordLookupWnd* wnd, Point pt) {
    if (!wnd) {
        return -1;
    }
    for (int i = 0; i < wnd->flowHits.Size(); i++) {
        if (wnd->flowHits[i].rc.Contains(pt)) {
            return i;
        }
    }
    return -1;
}

static int DrawLookupText(HDC hdc, HFONT font, const char* txt, RECT* r, COLORREF col, UINT fmt) {
    if (str::IsEmpty(txt)) {
        return 0;
    }
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, col);
    HFONT oldFont = (HFONT)SelectObject(hdc, font ? font : GetAppFont());
    TempWStr txtW = ToWStrTemp(txt);
    RECT calc = *r;
    DrawTextW(hdc, txtW, -1, &calc, fmt | DT_CALCRECT | DT_NOPREFIX);
    DrawTextW(hdc, txtW, -1, r, fmt | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
    return RectDy(calc);
}

static u32 LookupUtf16Cp(const WCHAR* s, int i, int n, int* nChars) {
    u32 c = s[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n) {
        u32 c2 = s[i + 1];
        if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
            *nChars = 2;
            return 0x10000 + ((c - 0xD800) << 10) + (c2 - 0xDC00);
        }
    }
    *nChars = 1;
    return c;
}

// Windows draws a missing plane-2/3 character with SimSun-ExtB at an unscaled size,
// so a variant such as 𡚁 looks much larger than the headword. Selecting that face
// at the title font's height matches the headword ink.
static const WCHAR* LookupPlaneFallbackFace(u32 cp) {
    if (cp >= 0x20000 && cp <= 0x2FFFF) {
        return L"SimSun-ExtB";
    }
    if (cp >= 0x30000 && cp <= 0x3FFFF) {
        return L"SimSun-ExtG";
    }
    return nullptr;
}

static HFONT CreateLookupPlaneFont(HFONT titleFont, const WCHAR* face) {
    if (!titleFont || !face) {
        return nullptr;
    }
    LOGFONTW lf{};
    if (!GetObjectW(titleFont, sizeof(lf), &lf)) {
        return nullptr;
    }
    lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfWeight = FW_NORMAL;
    lf.lfItalic = FALSE;
    lf.lfUnderline = FALSE;
    lf.lfStrikeOut = FALSE;
    HFONT font = CreateFontIndirectW(&lf);
    if (!font) {
        return nullptr;
    }
    if (!LookupSelectedFaceIs(font, face, nullptr)) {
        DeleteObject(font);
        return nullptr;
    }
    return font;
}

static bool LookupIsCjk(u32 cp) {
    return (cp >= 0x3400 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) || cp >= 0x20000;
}

static bool LookupIsIndexDigit(u32 cp) {
    return (cp >= '0' && cp <= '9') || (cp >= 0xFF10 && cp <= 0xFF19);
}

// advanceDx is the width the speaker icon should sit after.
// indexFont draws a homograph digit (参1) as a small UI superscript, not in the serif title.
static int DrawLookupTitleText(HDC hdc, HFONT titleFont, const char* txt, RECT* r, COLORREF col, int* advanceDx,
                               HFONT indexFont = nullptr) {
    if (advanceDx) {
        *advanceDx = 0;
    }
    if (str::IsEmpty(txt) || !r) {
        return 0;
    }
    TempWStr w = ToWStrTemp(txt);
    int n = (int)str::Len(w);
    bool plane = false;
    bool indexed = false;
    u32 lastSolid = 0;
    bool inIndex = false;
    for (int i = 0; i < n;) {
        int step = 1;
        u32 cp = LookupUtf16Cp(w, i, n, &step);
        if (LookupPlaneFallbackFace(cp)) {
            plane = true;
        }
        bool asIndex = indexFont && LookupIsIndexDigit(cp) && (LookupIsCjk(lastSolid) || inIndex);
        if (asIndex) {
            indexed = true;
            inIndex = true;
        } else if (cp != ' ' && cp != '\t') {
            inIndex = false;
            lastSolid = cp;
        }
        i += step;
    }
    if (!plane && !indexed) {
        int dy = DrawLookupText(hdc, titleFont, txt, r, col, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        HFONT old = (HFONT)SelectObject(hdc, titleFont ? titleFont : GetAppFont());
        SIZE sz{};
        GetTextExtentPoint32W(hdc, w, n, &sz);
        SelectObject(hdc, old);
        if (advanceDx) {
            *advanceDx = (int)sz.cx;
        }
        return dy;
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, col);
    HFONT extB = nullptr;
    HFONT extG = nullptr;
    bool triedB = false;
    bool triedG = false;
    auto faceFont = [&](u32 cp) -> HFONT {
        const WCHAR* face = LookupPlaneFallbackFace(cp);
        if (!face) {
            return titleFont;
        }
        HFONT* slot = cp >= 0x30000 ? &extG : &extB;
        bool* tried = cp >= 0x30000 ? &triedG : &triedB;
        if (!*tried) {
            *tried = true;
            *slot = CreateLookupPlaneFont(titleFont, face);
        }
        return *slot ? *slot : titleFont;
    };

    HFONT old = (HFONT)SelectObject(hdc, titleFont ? titleFont : GetAppFont());
    TEXTMETRICW titleTm{};
    GetTextMetricsW(hdc, &titleTm);
    int rectDy = r->bottom - r->top;
    int boxTop = r->top;
    if (rectDy > titleTm.tmHeight) {
        boxTop += (rectDy - titleTm.tmHeight) / 2;
    }
    int baseline = boxTop + titleTm.tmAscent;
    SIZE ell{};
    GetTextExtentPoint32W(hdc, L"\x2026", 1, &ell);

    int x = r->left;
    int right = r->right;
    int i = 0;
    lastSolid = 0;
    inIndex = false;
    while (i < n && x < right) {
        int step = 1;
        u32 cp = LookupUtf16Cp(w, i, n, &step);
        bool asIndex = indexFont && LookupIsIndexDigit(cp) && (LookupIsCjk(lastSolid) || inIndex);
        HFONT runFont = asIndex ? indexFont : faceFont(cp);
        int runStart = i;
        int runLen = step;
        if (asIndex) {
            inIndex = true;
        } else if (cp != ' ' && cp != '\t') {
            inIndex = false;
            lastSolid = cp;
        }
        i += step;
        while (i < n) {
            int step2 = 1;
            u32 cp2 = LookupUtf16Cp(w, i, n, &step2);
            bool asIndex2 = indexFont && LookupIsIndexDigit(cp2) && (LookupIsCjk(lastSolid) || inIndex);
            HFONT font2 = asIndex2 ? indexFont : faceFont(cp2);
            if (font2 != runFont) {
                break;
            }
            if (asIndex2) {
                inIndex = true;
            } else if (cp2 != ' ' && cp2 != '\t') {
                inIndex = false;
                lastSolid = cp2;
            }
            runLen += step2;
            i += step2;
        }
        SelectObject(hdc, runFont);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, w + runStart, runLen, &sz);
        if (x + (int)sz.cx > right) {
            SelectObject(hdc, titleFont ? titleFont : GetAppFont());
            if (x + (int)ell.cx <= right) {
                TEXTMETRICW tm{};
                GetTextMetricsW(hdc, &tm);
                ExtTextOutW(hdc, x, baseline - tm.tmAscent, ETO_CLIPPED, r, L"\x2026", 1, nullptr);
                x += (int)ell.cx;
            }
            break;
        }
        TEXTMETRICW tm{};
        GetTextMetricsW(hdc, &tm);
        int drawY = baseline - tm.tmAscent;
        if (asIndex) {
            int titleTop = baseline - titleTm.tmAscent;
            drawY = titleTop + (int)titleTm.tmAscent / 8;
        }
        ExtTextOutW(hdc, x, drawY, ETO_CLIPPED, r, w + runStart, runLen, nullptr);
        x += (int)sz.cx;
    }
    SelectObject(hdc, old);
    if (extB) {
        DeleteObject(extB);
    }
    if (extG) {
        DeleteObject(extG);
    }
    if (advanceDx) {
        *advanceDx = x - r->left;
    }
    return titleTm.tmHeight + titleTm.tmExternalLeading;
}

static bool HasCircledSenseNumber(const char* value) {
    if ((u8)*value < 0x80) return false;
    WCHAR ch = ToWStrTemp(value)[0];
    return (ch >= 0x2460 && ch <= 0x2473) || (ch >= 0x2776 && ch <= 0x2793) || (ch >= 0x24eb && ch <= 0x24f4);
}

static const char* CircledSenseNumberAtLineStart(const char* value) {
    while (*value == ' ' || *value == '\t') value++;
    return HasCircledSenseNumber(value) ? value : nullptr;
}

static bool ContainsCircledSenseNumberLine(const char* value) {
    while (value) {
        if (CircledSenseNumberAtLineStart(value)) return true;
        const char* end = strchr(value, '\n');
        value = end ? end + 1 : nullptr;
    }
    return false;
}

// ⑪-⑳ and the negative circled 11-20. A Chinese headword keeps the first ten senses.
static bool CircledSensePastTen(const char* mark) {
    WCHAR ch = ToWStrTemp(mark)[0];
    return (ch >= 0x246A && ch <= 0x2473) || (ch >= 0x24EB && ch <= 0x24F4);
}

static int LayoutLookupSense(WordLookupWnd* wnd, HDC dc, const DictSense* sense, Rect area,
                             Vec<LookupFlowHit>* hits = nullptr) {
    int y = area.y;
    int right = area.x + area.dx;
    int bottom = area.y + area.dy;
    COLORREF text = LookupPopupText();
    COLORREF muted = LookupPopupSecondaryText();
    HFONT bodyFont = wnd->font;
    // Monolingual Chinese dictionaries can store their definitions in the first (en) field.
    HFONT englishFont = wnd->englishFont && !IsChineseLookupWord(wnd->queryWord) ? wnd->englishFont : bodyFont;
    COLORREF usage = BlendFloatingPopupColors(text, FloatingPopupAccentColor(), 0.30f);
    constexpr UINT format = DT_WORDBREAK | DT_EDITCONTROL;
    auto line = [&](const char* value, HFONT font, COLORREF color, bool lookup = true) {
        if (str::IsEmpty(value) || y >= bottom) return;
        if (hits) {
            RECT r{area.x, y, right, bottom};
            if (lookup) CollectLookupFlowHits(dc, font, value, area.x, y, right, bottom, hits);
            y += DrawLookupText(dc, font, value, &r, color, format);
        } else {
            y += CalcTextDy(dc, font, value, right - area.x, format);
        }
    };

    auto definition = [&](const char* value, HFONT font, bool numbered) {
        if (!numbered) {
            line(value, font, text);
            return;
        }
        bool hidePastTen = IsChineseLookupWord(wnd->queryWord);
        bool skipping = false;
        while (*value && y < bottom) {
            const char* end = strchr(value, '\n');
            const char* part = end ? str::FormatTemp("%.*s", (int)(end - value), value) : value;
            if (const char* number = CircledSenseNumberAtLineStart(part)) {
                skipping = hidePastTen && CircledSensePastTen(number);
                if (!skipping) {
                    int bytes = utf8RuneLen((const u8*)number);
                    TempStr mark = str::FormatTemp("%.*s", bytes, number);
                    HFONT numberFont = wnd->senseNumberFont ? wnd->senseNumberFont : bodyFont;
                    HFONT oldFont = (HFONT)SelectObject(dc, numberFont);
                    SIZE size{};
                    GetTextExtentPoint32W(dc, ToWStrTemp(mark), 1, &size);
                    SelectObject(dc, oldFont);
                    if (hits) {
                        int markY = y + (CalcFontLineDy(dc, bodyFont) - CalcFontLineDy(dc, numberFont)) / 2;
                        RECT r{area.x, markY, right, bottom};
                        DrawLookupText(dc, numberFont, mark, &r, text, DT_SINGLELINE);
                    }
                    int inset = size.cx + LookupPx(wnd->hwnd, 4);
                    area.x += inset;
                    part = number + bytes;
                    while (*part == ' ' || *part == '\t') part++;
                    line(part, bodyFont, text);
                    area.x -= inset;
                }
            } else if (!skipping) {
                line(part, font, text);
            }
            if (!end) break;
            value = end + 1;
        }
    };

    int count = (int)sense->definitions.size();
    for (int i = 0; i < count && y < bottom; i++) {
        const auto& def = sense->definitions.at(i);
        bool hasChinese = !str::IsEmpty(def.zh);
        const char* primary = hasChinese ? def.zh : def.en;
        if (str::IsEmpty(primary)) continue;
        if (y > area.y) y += LookupPx(wnd->hwnd, 6);
        bool numbered = ContainsCircledSenseNumberLine(primary);
        if (count > 1 && !numbered) primary = str::FormatTemp("%d. %s", i + 1, primary);
        definition(primary, hasChinese ? bodyFont : englishFont, numbered);
        if (hasChinese && !str::IsEmpty(def.en)) {
            y += LookupPx(wnd->hwnd, ThemeUsesDarkChrome() ? 4 : 2);
            line(def.en, englishFont, muted);
        }
    }

    if (!str::IsEmpty(sense->exampleEn) || !str::IsEmpty(sense->exampleZh)) {
        int gap = LookupPx(wnd->hwnd, 8);
        int lead = LookupPx(wnd->hwnd, 14);
        HFONT firstExampleFont = str::IsEmpty(sense->exampleEn) ? bodyFont : englishFont;
        if (y + lead + gap + CalcFontLineDy(dc, firstExampleFont) <= bottom) {
            y += lead;
            if (hits) {
                COLORREF separator =
                    IsCurrentThemeDefault() ? AccentColor(LookupPopupBg(), 10) : FloatingPopupSeparatorColor();
                HPEN pen = CreatePen(PS_SOLID, 1, separator);
                HGDIOBJ oldPen = SelectObject(dc, pen);
                MoveToEx(dc, area.x, y, nullptr);
                LineTo(dc, right, y);
                SelectObject(dc, oldPen);
                DeleteObject(pen);
            }
            y += gap;
            int usageTop = y;
            int railX = area.x;
            area.x += LookupPx(wnd->hwnd, 10);
            line(sense->exampleEn, englishFont, ThemeUsesDarkChrome() ? text : usage);
            line(sense->exampleZh, bodyFont, muted);
            if (hits) {
                // A rule in the paper's own tone. Mixing the example ink in
                // here turned the bar a muddy second color.
                int railW = std::max(1, LookupPx(wnd->hwnd, 2));
                COLORREF rail = AccentColor(LookupPopupBg(), ThemeUsesDarkChrome() ? 34 : 20);
                float x = (float)railX + railW * 0.5f;
                float y0 = (float)usageTop + railW * 0.5f;
                float y1 = (float)std::min(y, bottom) - railW * 0.5f;
                if (y1 > y0) {
                    Gdiplus::Graphics g(dc);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                    Gdiplus::Pen pen(Gdiplus::Color(255, GetRValue(rail), GetGValue(rail), GetBValue(rail)),
                                     (float)railW);
                    pen.SetStartCap(Gdiplus::LineCapRound);
                    pen.SetEndCap(Gdiplus::LineCapRound);
                    g.DrawLine(&pen, x, y0, x, y1);
                }
            }
        }
    }
    return y - area.y;
}

static bool TestLookupSpeakerAnimation(HDC dc);

bool TestWordLookupSenseLayout(FILE* report) {
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return false;
    defer {
        DeleteDC(dc);
    };
    WordLookupWnd wnd;
    ApplyLookupFonts(&wnd, 96);
    DictSense sense;
    defer {
        FreeDictSense(&sense);
    };
    sense.definitions.Append({str::Dup("To follow a path."), str::Dup("动\n❶ 沿着路径走。\n ❷ 跟随。")});
    sense.definitions.Append({str::Dup("A line of travel."), nullptr});
    sense.exampleEn = str::Dup("Follow the trail down to the river.");
    sense.exampleZh = str::Dup("沿着小径走到河边。");

    bool ok = true;
    Rect area(10, 10, 250, 460);
    auto luminance = [](COLORREF color) {
        auto linear = [](BYTE channel) {
            float c = channel / 255.f;
            return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * linear(GetRValue(color)) + 0.7152f * linear(GetGValue(color)) +
               0.0722f * linear(GetBValue(color));
    };
    for (const char* theme : {"Light-Warm", "Light-White", "Light-Custom", "Dark-Dracula", "Dark-Black", "System"}) {
        SetTheme(theme);
        int measured = LayoutLookupSense(&wnd, dc, &sense, area);
        int painted = LayoutLookupSense(&wnd, dc, &sense, Rect(area.x, area.y, area.dx, measured), &wnd.flowHits);
        bool hitExample = false;
        for (const auto& hit : wnd.flowHits) {
            if (str::EqI(hit.word, "river")) hitExample = true;
        }
        bool pass =
            measured == painted && measured > 0 && measured <= area.dy && hitExample && TestLookupSpeakerAnimation(dc);
        if (ThemeUsesDarkChrome()) {
            float contrast = (luminance(LookupPopupSecondaryText()) + 0.05f) / (luminance(LookupPopupBg()) + 0.05f);
            pass = pass && contrast >= 7.f;
            fprintf(report, "%s: %s (secondary text %.1f:1)\n", theme, pass ? "PASS" : "FAIL", contrast);
        } else {
            fprintf(report, "%s: %s\n", theme, pass ? "PASS" : "FAIL");
        }
        ClearLookupFlowHits(wnd.flowHits);
        ok &= pass;
    }
    return ok;
}

static int LookupTabCount(WordLookupWnd* wnd) {
    if (!wnd || wnd->isLoading || wnd->nSenses <= 1) {
        return 0;
    }
    return std::min(wnd->nSenses, kMaxLookupTabs);
}

static const char* SingleLookupPosLabel(WordLookupWnd* wnd, const DictSense* sense) {
    if (wnd->isLoading || !sense || str::IsEmpty(sense->fl) || LookupTabCount(wnd) ||
        IsChineseLookupWord(wnd->queryWord)) {
        return nullptr;
    }
    return AbbreviateFl(sense->fl);
}

static int CalcLookupTabsDy(HWND hwnd, HDC hdc, WordLookupWnd* wnd, const DictSense* sense) {
    if (LookupTabCount(wnd) == 0 && !SingleLookupPosLabel(wnd, sense)) {
        return 0;
    }
    int lineDy = CalcFontLineDy(hdc, wnd->font);
    return lineDy + LookupPx(hwnd, 7);
}

static void ClearLookupTabRects(WordLookupWnd* wnd) {
    for (int i = 0; i < kMaxLookupTabs; i++) {
        wnd->tabRects[i] = Rect();
    }
}

static COLORREF LookupTabBgColor(bool selected, bool hover) {
    COLORREF bg = LookupPopupBg();
    // Same paper, one step at a time. A link-colored edge read as a dirty shadow.
    if (selected) {
        return AccentColor(bg, ThemeUsesDarkChrome() ? 16 : 10);
    }
    if (hover) {
        return AccentColor(bg, ThemeUsesDarkChrome() ? 10 : 6);
    }
    return AccentColor(bg, ThemeUsesDarkChrome() ? 6 : 3);
}

static COLORREF LookupTabTextColor(bool selected) {
    if (selected) {
        return LookupPopupText();
    }
    return LookupPopupSecondaryText();
}

static int DrawLookupTabs(HWND hwnd, HDC dc, WordLookupWnd* wnd, const DictSense* sense, int x, int y, int right) {
    ClearLookupTabRects(wnd);
    int nTabs = LookupTabCount(wnd);
    const char* singleLabel = SingleLookupPosLabel(wnd, sense);
    if (nTabs == 0 && !singleLabel) {
        return 0;
    }

    int tabDy = CalcLookupTabsDy(hwnd, dc, wnd, sense);
    int gap = LookupPx(hwnd, 6);
    int padX = LookupPx(hwnd, 9);
    int minDx = LookupPx(hwnd, 34);
    int radius = LookupPx(hwnd, 8);
    int currX = x;

    HFONT oldFont = (HFONT)SelectObject(dc, wnd->font ? wnd->font : GetAppFont());
    int labelCount = singleLabel ? 1 : nTabs;
    for (int i = 0; i < labelCount; i++) {
        const char* label = singleLabel ? singleLabel : wnd->senses[i].label;
        if (!label) label = "def.";
        TempWStr labelW = ToWStrTemp(label);
        SIZE labelSz{};
        GetTextExtentPoint32W(dc, labelW, str::Len(labelW), &labelSz);
        int tabDx = (int)labelSz.cx + 2 * padX;
        if (tabDx < minDx) {
            tabDx = minDx;
        }
        if (currX + tabDx > right) {
            break;
        }

        Rect tabRc(currX, y, tabDx, tabDy);
        bool selected = singleLabel || i == wnd->currTab;
        bool hover = !singleLabel && i == wnd->tabHover;
        FillFloatingPopupRoundedRect(dc, tabRc, radius, LookupTabBgColor(selected, hover));

        RECT textR{tabRc.x + padX, tabRc.y, tabRc.x + tabRc.dx - padX, tabRc.y + tabRc.dy};
        DrawLookupText(dc, wnd->font, label, &textR, LookupTabTextColor(selected),
                       DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);

        if (!singleLabel) {
            wnd->tabRects[i] = tabRc;
        }
        currX += tabDx + gap;
        if (currX >= right) {
            break;
        }
    }
    SelectObject(dc, oldFont);
    return tabDy;
}

static int HitTestLookupTab(WordLookupWnd* wnd, Point pt) {
    int nTabs = LookupTabCount(wnd);
    for (int i = 0; i < nTabs; i++) {
        if (wnd->tabRects[i].Contains(pt)) {
            return i;
        }
    }
    return -1;
}

static void EnsureSpeakerAnimTimer(WordLookupWnd* wnd) {
    if (!wnd || !wnd->hwnd) {
        return;
    }
    float hoverTarget = wnd->speakerBtnHover ? 1.f : 0.f;
    bool hoverAnimating = wnd->speakerHoverAnim != hoverTarget;
    if (!hoverAnimating && !wnd->speakerPlaying && !wnd->isLoading) {
        KillTimer(wnd->hwnd, kSpeakerHoverTimerId);
        return;
    }
    SetTimer(wnd->hwnd, kSpeakerHoverTimerId, kSpeakerHoverTimerMs, nullptr);
}

static Gdiplus::Color LookupGdipColor(COLORREF col, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(col), GetGValue(col), GetBValue(col));
}

static void DrawLookupSpeakerIcon(HWND hwnd, HDC dc, const Rect& rc, bool audioReady, float hoverT, bool playing,
                                  int waveTick) {
    COLORREF col = audioReady ? LookupPopupText() : LookupPopupSecondaryText();
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetPageUnit(Gdiplus::UnitPixel);
    if (hoverT > 0.f) {
        COLORREF bgCol = BlendFloatingPopupColors(LookupPopupBg(), LookupSpeakerHoverBgColor(), hoverT * 0.65f);
        Gdiplus::SolidBrush br(LookupGdipColor(bgCol));
        float diameter = (std::min(rc.dx, rc.dy) - 1.f) * 0.72f;
        g.FillEllipse(&br, rc.x + (rc.dx - diameter) / 2.f, rc.y + (rc.dy - diameter) / 2.f, diameter, diameter);
    }

    float size = (std::min(rc.dx, rc.dy) - 2.f * LookupPx(hwnd, 4)) * 0.80f;
    float scale = size / 20.f;
    float originX = rc.x + (rc.dx - size) / 2.f;
    float originY = rc.y + (rc.dy - size) / 2.f;
    auto point = [&](float x, float y) { return Gdiplus::PointF(originX + x * scale, originY + y * scale); };

    Gdiplus::Pen pen(LookupGdipColor(col), 1.25f * scale);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    // Center the straight edges on the device-pixel grid at each DPI.
    int stroke = LookupPx(hwnd, 1);
    float center = (stroke & 1) ? 0.5f : 0.f;
    auto aligned = [&](float x, float y) {
        auto pt = point(x, y);
        return Gdiplus::PointF(floorf(pt.X - center + 0.5f) + center, floorf(pt.Y - center + 0.5f) + center);
    };
    const auto top = aligned(3.25f, 6.7f);
    const auto bottom = aligned(3.25f, 13.3f);
    const auto upperNeck = aligned(6.4f, 6.7f);
    const auto lowerNeck = aligned(6.4f, 13.3f);
    const auto upperRim = aligned(11.6f, 3.4f);
    const auto lowerRim = aligned(11.6f, 16.6f);
    float r = 0.65f * scale;
    Gdiplus::GraphicsPath body;
    body.AddLine(top.X + r, top.Y, upperNeck.X, upperNeck.Y);
    body.AddLine(upperNeck.X, upperNeck.Y, upperRim.X - r, upperRim.Y + r);
    body.AddBezier(upperRim.X - r, upperRim.Y + r, upperRim.X, upperRim.Y, upperRim.X, upperRim.Y + r, upperRim.X,
                   upperRim.Y + 2.f * r);
    body.AddLine(upperRim.X, upperRim.Y + 2.f * r, lowerRim.X, lowerRim.Y - 2.f * r);
    body.AddBezier(lowerRim.X, lowerRim.Y - 2.f * r, lowerRim.X, lowerRim.Y - r, lowerRim.X, lowerRim.Y, lowerRim.X - r,
                   lowerRim.Y - r);
    body.AddLine(lowerRim.X - r, lowerRim.Y - r, lowerNeck.X, lowerNeck.Y);
    body.AddLine(lowerNeck.X, lowerNeck.Y, bottom.X + r, bottom.Y);
    body.AddBezier(bottom.X + r, bottom.Y, bottom.X, bottom.Y, bottom.X, bottom.Y, bottom.X, bottom.Y - r);
    body.AddLine(bottom.X, bottom.Y - r, top.X, top.Y + r);
    body.AddBezier(top.X, top.Y + r, top.X, top.Y, top.X, top.Y, top.X + r, top.Y);
    body.CloseFigure();
    Gdiplus::Pen bodyPen(LookupGdipColor(col), (float)stroke);
    bodyPen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPath(&bodyPen, &body);

    if (!audioReady) {
        return;
    }
    float phase = 6.2831853f * (waveTick % kSpeakerWaveCycleFrames) / kSpeakerWaveCycleFrames;
    for (int i = 0; i < 2; ++i) {
        float pulse = playing ? 0.5f + 0.5f * cosf(phase - i * 1.35f) : 1.f;
        float offset = playing ? (pulse - 0.5f) * 0.85f : 0.f;
        float opacity = playing ? 0.35f + 0.65f * pulse : (i == 0 ? 0.95f : 0.73f);
        pen.SetColor(LookupGdipColor(col, (BYTE)(opacity * 255)));
        float x = 14.1f + i * 2.8f + offset;
        float height = 2.7f + i * 2.25f;
        float curve = 1.5f + i * 0.7f;
        g.DrawBezier(&pen, point(x, 10.f - height), point(x + curve, 10.f - height * 0.45f),
                     point(x + curve, 10.f + height * 0.45f), point(x, 10.f + height));
    }
}

static bool TestLookupSpeakerAnimation(HDC dc) {
    constexpr int size = 26;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap) {
        return false;
    }
    HGDIOBJ previous = SelectObject(dc, bitmap);
    defer {
        SelectObject(dc, previous);
        DeleteObject(bitmap);
    };
    auto render = [&](float hover, bool playing, int frame) {
        RECT bounds{0, 0, size, size};
        HBRUSH bg = CreateSolidBrush(LookupPopupBg());
        FillRect(dc, &bounds, bg);
        DeleteObject(bg);
        DrawLookupSpeakerIcon(nullptr, dc, Rect(0, 0, size, size), true, hover, playing, frame);
        GdiFlush();
    };
    u32 first[size * size];
    render(0.f, false, 0);
    bool cleanEdge = GetPixel(dc, 8, 13) == LookupPopupText() && GetPixel(dc, 7, 13) == LookupPopupBg() &&
                     GetPixel(dc, 9, 13) == LookupPopupBg();
    memcpy(first, pixels, sizeof(first));
    render(0.f, false, kSpeakerWaveCycleFrames / 2);
    bool idleStable = memeq(first, pixels, sizeof(first));
    render(1.f, false, 0);
    bool hoverVisible = !memeq(first, pixels, sizeof(first));
    render(0.f, true, 0);
    memcpy(first, pixels, sizeof(first));
    render(0.f, true, kSpeakerWaveCycleFrames / 2);
    return cleanEdge && idleStable && hoverVisible && !memeq(first, pixels, sizeof(first));
}

static DictSense* CurrentSense(WordLookupWnd* wnd) {
    if (!wnd || wnd->currTab < 0 || wnd->currTab >= wnd->nSenses || !wnd->senses) {
        return nullptr;
    }
    return &wnd->senses[wnd->currTab];
}

static HFONT LookupTitleFont(WordLookupWnd* wnd) {
    if (wnd->chineseHeadwordFont && IsChineseLookupWord(wnd->queryWord)) {
        return wnd->chineseHeadwordFont;
    }
    return wnd->headwordFont ? wnd->headwordFont : (wnd->font ? wnd->font : GetAppFont());
}

static bool LookupShowsSpeaker(WordLookupWnd* wnd, DictSense* sense) {
    if (!wnd) {
        return false;
    }
    // Chinese dict has no recorded clips; show speaker and use TTS for the headword.
    if (IsChineseLookupWord(wnd->queryWord)) {
        return !wnd->isLoading && sense && !str::IsEmpty(sense->headword ? sense->headword : wnd->queryWord);
    }
    if (IsEnglishLookupWord(wnd->queryWord)) {
        if (wnd->isLoading) {
            return true;
        }
        const char* title = sense && sense->headword ? sense->headword : wnd->queryWord;
        return HasAudioMeta(sense) || !str::IsEmpty(title);
    }
    return wnd->isLoading || HasAudioMeta(sense);
}

// Speak with the voice Read Aloud is actually using. Do not scan for "any Chinese"
// or "any English" voice: that replaces the synthesizer voice, and the next read-aloud
// chunk keeps it.
static bool SpeakLookupWithReadAloudVoice(const char* text, bool chinese, const char* pinyin = nullptr) {
    if (!gGlobalPrefs) {
        return false;
    }
    LookupTtsVoicePrefs prefs;
    prefs.mode = gGlobalPrefs->readAloudVoiceId;
    prefs.multilingual = gGlobalPrefs->readAloudMultilingualVoice;
    prefs.localZh = gGlobalPrefs->readAloudSmartVoiceZh;
    prefs.localEn = gGlobalPrefs->readAloudSmartVoiceEn;
    prefs.onlineZh = gGlobalPrefs->readAloudSmartOnlineVoiceZh;
    prefs.onlineEn = gGlobalPrefs->readAloudSmartOnlineVoiceEn;
    const char* id = LookupPickVoiceId(prefs, chinese);
    if (!id) {
        logf("Lookup TTS: mode has no %s voice\n", chinese ? "Chinese" : "English");
        return false;
    }
    TtsSetSpeakingRate(chinese ? gGlobalPrefs->readAloudSpeakingRateZh : gGlobalPrefs->readAloudSpeakingRateEn);
    // Generated online/offline voices are not WinRT or SAPI voice IDs. Use the
    // same synthesis path as Read Aloud instead of silently keeping a stale voice.
    if (const auto* offline = FindOfflineVoice(id)) {
        return OfflineSpeechAvailable(*offline) && TtsSpeakGeneratedUtf8(text, offline);
    }
    if (const auto* online = FindEdgeReadAloudVoice(id)) {
        // JoyInside may send the two characters of a short word in separate
        // audio bursts. Play its complete clip so network gaps cannot split it.
        bool bufferUntilComplete = str::StartsWith(online->shortName, "joyinside:");
        return HasPermission(Perm::InternetAccess) && TtsSpeakGeneratedUtf8(text, nullptr, online, bufferUntilComplete);
    }
    bool ok = TtsSetVoiceById(id);
    logf("Lookup TTS %s voice id='%s' ok=%d\n", chinese ? "Chinese" : "English", id, (int)ok);
    if (!ok) {
        return false;
    }
    return chinese && !str::IsEmpty(pinyin) ? TtsSpeakUtf8WithChinesePinyin(text, pinyin) : TtsSpeakUtf8(text);
}

static bool SpeakLookupChineseWithTts(WordLookupWnd* wnd) {
    if (!wnd) {
        return false;
    }
    DictSense* sense = CurrentSense(wnd);
    TempStr text = LookupChineseSpeakTextTemp(wnd, sense);
    if (str::IsEmpty(text)) {
        return false;
    }
    // Prefer the selected sense pinyin so polyphone tabs (qiào / shāo) speak differently.
    LookupAudioStop();
    const char* py = LookupChinesePinyin(sense);
    if (!SpeakLookupWithReadAloudVoice(text, true, py)) {
        return false;
    }
    wnd->speakerPlaying = true;
    wnd->speakerWaveTick = 0;
    wnd->speakerPlayFrames = kSpeakerPlayMinFrames;
    EnsureSpeakerAnimTimer(wnd);
    HwndScheduleRepaint(wnd->hwnd);
    return true;
}

static bool SpeakLookupEnglishWithTts(WordLookupWnd* wnd) {
    if (!wnd) {
        return false;
    }
    DictSense* sense = CurrentSense(wnd);
    const char* text = sense && sense->headword ? sense->headword : wnd->queryWord;
    if (str::IsEmpty(text)) {
        return false;
    }
    LookupAudioStop();
    if (!SpeakLookupWithReadAloudVoice(text, false)) {
        return false;
    }
    wnd->speakerPlaying = true;
    wnd->speakerWaveTick = 0;
    wnd->speakerPlayFrames = kSpeakerPlayMinFrames;
    EnsureSpeakerAnimTimer(wnd);
    HwndScheduleRepaint(wnd->hwnd);
    return true;
}

static int CalcLookupTitleRowDy(HWND hwnd, HDC hdc, WordLookupWnd* wnd, HFONT titleFont, DictSense* sense) {
    int pad = LookupPx(hwnd, kCardPad);
    int contentDx = LookupPx(hwnd, kPopupDx) - 2 * pad;
    int iconSz = LookupPx(hwnd, 22);
    bool showSpeaker = LookupShowsSpeaker(wnd, sense);
    const char* title = LookupHeadwordTitleTemp((sense && sense->headword) ? sense->headword : wnd->queryWord);
    int titleMaxDx = contentDx - LookupPx(hwnd, kCloseBtnSz + 14);
    if (showSpeaker) {
        titleMaxDx -= iconSz + LookupPx(hwnd, kLookupSpeakerGap + 2);
    }
    int titleLineDy = CalcFontLineDy(hdc, titleFont);
    int titleDy = CalcTextDy(hdc, titleFont, title, titleMaxDx, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    int rowDy = showSpeaker ? std::max(titleLineDy, iconSz) : titleLineDy;
    rowDy = std::max(rowDy, titleDy);
    return rowDy + LookupPx(hwnd, 2);
}

static int CalcLookupWindowDy(WordLookupWnd* wnd) {
    HWND hwnd = wnd->hwnd;
    HDC hdc = GetDC(hwnd);
    int pad = LookupPx(hwnd, kCardPad);
    int padTop = LookupPx(hwnd, kCardPadTop);
    int padBottom = LookupPx(hwnd, kCardPadBottom);
    int contentDx = LookupPx(hwnd, kPopupDx) - 2 * pad;
    int dy = padTop;
    int lineDy = CalcFontLineDy(hdc, wnd->font);
    DictSense* sense = CurrentSense(wnd);
    HFONT titleFont = LookupTitleFont(wnd);

    dy += CalcLookupTitleRowDy(hwnd, hdc, wnd, titleFont, sense);
    TempStr phoneticLine = LookupPhoneticLineTemp(wnd, sense, wnd->queryWord);
    if (phoneticLine) {
        dy += CalcTextDy(hdc, wnd->font, phoneticLine, contentDx, DT_SINGLELINE) + LookupPx(hwnd, 4);
    }
    int tabsDy = CalcLookupTabsDy(hwnd, hdc, wnd, sense);
    if (tabsDy > 0) {
        dy += tabsDy + LookupPx(hwnd, 6);
    }

    if (wnd->isLoading) {
        TempStr lookingUpText = LookingUpTextTemp(2);
        dy += CalcTextDy(hdc, wnd->font, lookingUpText, contentDx, DT_WORDBREAK | DT_EDITCONTROL) + LookupPx(hwnd, 4);
    } else if (!sense) {
        TempStr noDefText = str::FormatTemp(_TRA("No definition for \"%s\"."), wnd->queryWord);
        dy += CalcTextDy(hdc, wnd->font, noDefText, contentDx, DT_WORDBREAK | DT_EDITCONTROL) + lineDy;
    } else {
        dy += LayoutLookupSense(wnd, hdc, sense,
                                Rect(0, dy, contentDx, LookupPx(hwnd, kPaintMaxContentDy) - dy - padBottom));
    }
    dy += padBottom;
    ReleaseDC(hwnd, hdc);
    dy = std::max(dy, LookupPx(hwnd, sense ? 112 : 88));
    dy = std::min(dy, LookupPx(hwnd, kPaintMaxContentDy));
    return dy;
}

static void ResizeLookupForPaint(WordLookupWnd* wnd) {
    int dx = LookupPx(wnd->hwnd, kPopupDx);
    int dy = CalcLookupWindowDy(wnd);
    SetWindowPos(wnd->hwnd, nullptr, 0, 0, dx, dy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

// Switching part of speech only changes the height. The top edge stays where it is.
static void ResizeLookupPinnedToWord(WordLookupWnd* wnd) {
    if (!wnd || !wnd->hwnd) {
        return;
    }
    ResizeLookupForPaint(wnd);
    wnd->UpdateChrome();
}

static bool PlayLookupAudio(WordLookupWnd* wnd) {
    if (!wnd || !wnd->audioDict || wnd->audioSize == 0) {
        return false;
    }
    u8* data = ReadAudioSlice(wnd->audioDict, wnd->audioOffset, wnd->audioSize);
    if (!data) {
        return false;
    }
    return LookupAudioPlayOwned(data, wnd->audioSize, wnd->audioExt);
}

void WordLookupWnd::LayoutCloseButton() {
    Rect card = LookupCardRect(hwnd);
    int pad = LookupPx(hwnd, kCardPad);
    int padTop = LookupPx(hwnd, kCardPadTop);
    int sz = LookupPx(hwnd, kCloseBtnSz);
    closeBtnPos = Rect(card.x + card.dx - pad - sz, card.y + padTop, sz, sz);
}

void WordLookupWnd::UpdateChrome() {
    LayoutCloseButton();
    UpdateLookupWindowRgn(this);
    HwndScheduleRepaint(hwnd);
}

void WordLookupWnd::PlayAudio() {
    if (isLoading) {
        return;
    }
    if (IsChineseLookupWord(queryWord)) {
        SpeakLookupChineseWithTts(this);
        return;
    }
    DictSense* sense = CurrentSense(this);
    if (sense && IsAudioReady(sense)) {
        if (PlayLookupAudio(this)) {
            speakerPlaying = true;
            speakerWaveTick = 0;
            speakerPlayFrames = kSpeakerPlayMinFrames;
            EnsureSpeakerAnimTimer(this);
            HwndScheduleRepaint(hwnd);
        }
        return;
    }
    if (IsEnglishLookupWord(queryWord)) {
        SpeakLookupEnglishWithTts(this);
    }
}

void WordLookupWnd::SelectTab(int tab) {
    if (tab < 0 || tab >= nSenses || tab == currTab) {
        return;
    }
    if (speakerPlaying) {
        TtsStop();
    }
    StopCurrentLookupAudio();
    speakerPlaying = false;
    speakerWaveTick = 0;
    speakerPlayFrames = 0;
    currTab = tab;
    tabHover = -1;
    ResizeLookupPinnedToWord(this);
    HwndScheduleRepaint(hwnd);
    // Switching polyphone pinyin should immediately play the new reading.
    if (IsChineseLookupWord(queryWord)) {
        PlayAudio();
    }
}

void WordLookupWnd::SetLoading(const char* word) {
    isLoading = true;
    ClearLookupFlowHits(flowHits);
    speakerPlaying = false;
    speakerWaveTick = 0;
    speakerPlayFrames = 0;
    loadingDotTick = 0;
    audioDict = nullptr;
    audioOffset = 0;
    audioSize = 0;
    str::Free(audioExt);
    audioExt = nullptr;
    str::ReplaceWithCopy(&queryWord, word);
    currTab = 0;
    tabHover = -1;
    ClearLookupTabRects(this);
    ResizeLookupForPaint(this);
    PositionWordLookup(this, anchorPos);
    EnsureSpeakerAnimTimer(this);
    HwndScheduleRepaint(hwnd);
}

void WordLookupWnd::SetResults(const char* word, DictSense* newSenses, int newNSenses, OfflineDictionary* newAudioDict,
                               u64 newAudioOffset, u32 newAudioSize, const char* newAudioExt) {
    isLoading = false;
    ClearLookupFlowHits(flowHits);
    str::ReplaceWithCopy(&queryWord, word);
    if (senses) {
        for (int i = 0; i < nSenses; i++) {
            FreeDictSense(&senses[i]);
        }
        free(senses);
    }
    senses = newSenses;
    nSenses = newNSenses;
    audioDict = newAudioDict;
    audioOffset = newAudioOffset;
    audioSize = newAudioSize;
    str::ReplaceWithCopy(&audioExt, newAudioExt);
    currTab = 0;
    tabHover = -1;
    ClearLookupTabRects(this);

    ResizeLookupForPaint(this);
    PositionWordLookup(this, anchorPos);
    HwndScheduleRepaint(hwnd);
}

static void PositionWordLookup(WordLookupWnd* wnd, Point screenPos) {
    HWND hwnd = wnd->hwnd;
    if (!hwnd) {
        return;
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromPoint({screenPos.x, screenPos.y}, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfoW(mon, &mi);
    Rect work = ToRect(mi.rcWork);
    if (wnd->win && wnd->win->hwndCanvas) {
        Rect canvas = WindowRect(wnd->win->hwndCanvas);
        int x1 = std::max(work.x, canvas.x);
        int y1 = std::max(work.y, canvas.y);
        int x2 = std::min(work.x + work.dx, canvas.x + canvas.dx);
        int y2 = std::min(work.y + work.dy, canvas.y + canvas.dy);
        if (x2 > x1 && y2 > y1) {
            work = Rect(x1, y1, x2 - x1, y2 - y1);
        }
    }

    Rect rc = WindowRect(hwnd);
    int dx = rc.dx;
    int dy = rc.dy;
    int gap = LookupPx(hwnd, kPopupGap);

    int x = rc.x;
    int y = rc.y;
    if (!wnd->userPositioned) {
        bool showBelow = screenPos.y + gap + dy <= work.y + work.dy;
        if (!showBelow && screenPos.y - gap - dy < work.y) {
            int belowSpace = work.y + work.dy - screenPos.y;
            int aboveSpace = screenPos.y - work.y;
            showBelow = belowSpace >= aboveSpace;
        }
        x = screenPos.x - LookupPx(hwnd, 42);
        y = showBelow ? screenPos.y + gap : screenPos.y - dy - gap;
    }
    if (x + dx > work.x + work.dx) {
        x = work.x + work.dx - dx;
    }
    if (x < work.x) {
        x = work.x;
    }
    if (y + dy > work.y + work.dy) {
        y = work.y + work.dy - dy;
    }
    if (y < work.y) {
        y = work.y;
    }

    wnd->anchorPos = screenPos;
    uint flags = SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    SetWindowPos(hwnd, HWND_TOP, x, y, 0, 0, flags);
    wnd->UpdateChrome();
}

bool WordLookupWnd::Create(MainWindow* winIn, const char* word, Point screenPos) {
    win = winIn;
    int dpi = 96;
    HMONITOR mon = MonitorFromPoint({screenPos.x, screenPos.y}, MONITOR_DEFAULTTONEAREST);
    int monDpi = DpiGetForMonitor(mon);
    if (monDpi >= 72) {
        dpi = RoundUp(monDpi, 4);
    } else if (winIn && winIn->hwndFrame) {
        dpi = DpiGet(winIn->hwndFrame);
    }
    ApplyLookupFonts(this, dpi);

    COLORREF colTxt = LookupPopupText();
    COLORREF colBg = LookupPopupBg();
    CreateCustomArgs args;
    args.visible = false;
    args.style = WS_POPUP;
    args.exStyle = WS_EX_TOOLWINDOW;
    args.font = font;
    args.bgColor = colBg;
    CreateCustom(args);
    if (!hwnd) {
        return false;
    }
    SetColors(colTxt, colBg);

    anchorPos = screenPos;
    SetLoading(word);
    if (UseDarkModeLib() && ThemeUsesDarkChrome()) {
        DarkMode::removeWindowCtlColorSubclass(hwnd);
        DarkMode::removeWindowEraseBgSubclass(hwnd);
    }
    visibility = Visibility::Visible;
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    return true;
}

// 现汉 writes 参¹ / 参² for split characters. This dictionary keeps one card per
// glyph and only the first number, so "参 1" is not a pinyin index. Drop it.
// "参 1 （參…）" stays "参（參…）".
static const char* StripChineseHomographIndexTemp(const char* title) {
    if (str::IsEmpty(title)) {
        return title;
    }
    const char* p = title;
    while (*p) {
        if (*p != ' ' && *p != '\t') {
            p++;
            continue;
        }
        const char* q = p;
        while (*q == ' ' || *q == '\t') {
            q++;
        }
        if (*q < '1' || *q > '9') {
            p++;
            continue;
        }
        while (*q >= '0' && *q <= '9') {
            q++;
        }
        while (*q == ' ' || *q == '\t') {
            q++;
        }
        bool atEnd = (*q == 0);
        bool paren = (*q == '(') || str::StartsWith(q, "\xEF\xBC\x88");
        if (!atEnd && !paren) {
            p++;
            continue;
        }
        size_t headLen = (size_t)(p - title);
        if (headLen == 0) {
            return title;
        }
        if (atEnd) {
            return str::DupTemp(title, headLen);
        }
        TempStr head = str::DupTemp(title, headLen);
        return str::FormatTemp("%s%s", head, q);
    }
    return title;
}

// Dictionary English headwords are stored in lowercase. The popup shows the first letter in uppercase.
static const char* LookupHeadwordTitleTemp(const char* title) {
    if (str::IsEmpty(title)) {
        return title;
    }
    if (IsChineseLookupWord(title)) {
        return StripChineseHomographIndexTemp(title);
    }
    unsigned char c = (unsigned char)title[0];
    if (c < 'a' || c > 'z') {
        return title;
    }
    char* shown = str::DupTemp(title);
    shown[0] = (char)(c - 'a' + 'A');
    return shown;
}

void WordLookupWnd::OnPaint(HDC hdc, PAINTSTRUCT* ps) {
    ClearLookupFlowHits(flowHits);
    DoubleBuffer buffer(hwnd, ToRect(ps->rcPaint));
    HDC dc = buffer.GetDC();
    COLORREF colBg = LookupPopupBg();
    COLORREF borderCol = FloatingPopupBorderColor();
    Rect card = LookupCardRect(hwnd);
    int radius = LookupPx(hwnd, kFloatingPopupCornerRadius);

    COLORREF outerBg = ThemeWindowBackgroundColor();
    HBRUSH outerBr = CreateSolidBrush(outerBg);
    FillRect(dc, &ps->rcPaint, outerBr);
    DeleteObject(outerBr);

    FillFloatingPopupRoundedRect(dc, card, radius, colBg);
    {
        Gdiplus::Graphics borderG(dc);
        borderG.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen borderPen(LookupGdipColor(borderCol), 1);
        Gdiplus::GraphicsPath borderPath;
        borderPath.AddArc(card.x, card.y, radius, radius, 180, 90);
        borderPath.AddArc(card.x + card.dx - radius - 1, card.y, radius, radius, 270, 90);
        borderPath.AddArc(card.x + card.dx - radius - 1, card.y + card.dy - radius - 1, radius, radius, 0, 90);
        borderPath.AddArc(card.x, card.y + card.dy - radius - 1, radius, radius, 90, 90);
        borderPath.CloseFigure();
        borderG.DrawPath(&borderPen, &borderPath);
    }

    int pad = LookupPx(hwnd, kCardPad);
    int padTop = LookupPx(hwnd, kCardPadTop);
    int padBottom = LookupPx(hwnd, kCardPadBottom);
    int x = card.x + pad;
    int y = card.y + padTop;
    int right = card.x + card.dx - pad;
    int topRight = right - LookupPx(hwnd, kCloseBtnSz + 14);
    int bottom = card.y + card.dy - padBottom;
    DictSense* sense = CurrentSense(this);
    const char* title = LookupHeadwordTitleTemp(sense && sense->headword ? sense->headword : queryWord);
    HFONT titleFont = LookupTitleFont(this);
    bool audioReady = !isLoading && (IsChineseLookupWord(queryWord) || IsEnglishLookupWord(queryWord) ||
                                     (sense && IsAudioReady(sense)));
    bool showSpeaker = LookupShowsSpeaker(this, sense);

    int iconSz = LookupPx(hwnd, 22);
    int titleLineDy = CalcFontLineDy(dc, titleFont);
    int titleRowDy = showSpeaker ? std::max(titleLineDy, iconSz) : titleLineDy;
    int titleRight = showSpeaker ? topRight - iconSz - LookupPx(hwnd, kLookupSpeakerGap + 2) : topRight;
    RECT titleR{x, y, titleRight, y + titleRowDy};
    int titleAdvance = 0;
    HFONT indexFont = IsChineseLookupWord(queryWord) ? chineseIndexFont : nullptr;
    int titleDy = DrawLookupTitleText(dc, titleFont, title, &titleR, LookupPopupText(), &titleAdvance, indexFont);
    int maxTitleDx = (int)(titleR.right - titleR.left);
    int titleDx = (int)titleR.left + std::min(titleAdvance, maxTitleDx);
    if (showSpeaker) {
        int speakerX = titleDx + LookupPx(hwnd, kLookupSpeakerGap);
        int maxSpeakerX = topRight - iconSz - LookupPx(hwnd, 2);
        if (speakerX > maxSpeakerX) {
            speakerX = maxSpeakerX;
        }
        int speakerY = y + (titleRowDy - iconSz) / 2 + LookupPx(hwnd, 1);
        speakerBtnPos = Rect(speakerX, speakerY, iconSz, iconSz);
        speakerBtnPos.Inflate(LookupPx(hwnd, 3), LookupPx(hwnd, 3));
        DrawLookupSpeakerIcon(hwnd, dc, speakerBtnPos, audioReady, speakerHoverAnim, speakerPlaying, speakerWaveTick);
    }
    y += std::max(std::max(titleDy, titleRowDy), titleLineDy) + LookupPx(hwnd, 2);

    TempStr phoneticLine = LookupPhoneticLineTemp(this, sense, title ? title : "");
    if (phoneticLine && y < bottom) {
        RECT r{x, y, right, bottom};
        y += DrawLookupText(dc, font, phoneticLine, &r, LookupPopupSecondaryText(), DT_SINGLELINE | DT_END_ELLIPSIS) +
             LookupPx(hwnd, 4);
    }

    int tabsDy = DrawLookupTabs(hwnd, dc, this, sense, x, y, right);
    if (tabsDy > 0) {
        y += tabsDy + LookupPx(hwnd, 6);
    }

    const char* statusText = nullptr;
    TempStr lookingUpText;
    if (isLoading) {
        int dotPhase = (loadingDotTick / kLoadingDotCycleFrames) % 3;
        lookingUpText = LookingUpTextTemp(dotPhase);
        statusText = lookingUpText;
    } else if (!sense) {
        statusText = str::FormatTemp(_TRA("No definition for \"%s\"."), queryWord);
    }
    if (statusText && y < bottom) {
        RECT r{x, y, right, bottom};
        DrawLookupText(dc, font, statusText, &r, LookupPopupSecondaryText(), DT_WORDBREAK | DT_EDITCONTROL);
    } else if (sense && y < bottom) {
        LayoutLookupSense(this, dc, sense, Rect(x, y, right - x, bottom - y), &flowHits);
    }

    DrawCloseButtonArgs cbArgs;
    cbArgs.hdc = dc;
    cbArgs.r = closeBtnPos;
    cbArgs.isHover = closeBtnHover;
    cbArgs.colX = LookupPopupSecondaryText();
    cbArgs.colXHover = LookupPopupText();
    cbArgs.colHoverBg = FloatingPopupCloseHoverBg(colBg);
    DrawCloseButton(cbArgs);

    buffer.Flush(hdc);
}

LRESULT WordLookupWnd::WndProc(HWND hwndIn, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            UpdateChrome();
            break;
        case WM_MOUSEMOVE: {
            Point pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            bool wasHover = closeBtnHover;
            bool wasSpeakerHover = speakerBtnHover;
            int oldTabHover = tabHover;
            closeBtnHover = closeBtnPos.Contains(pt);
            {
                DictSense* sense = CurrentSense(this);
                speakerBtnHover = speakerBtnPos.Contains(pt) && LookupShowsSpeaker(this, sense);
            }
            tabHover = HitTestLookupTab(this, pt);
            if (closeBtnHover != wasHover || speakerBtnHover != wasSpeakerHover || tabHover != oldTabHover) {
                if (closeBtnHover || speakerBtnHover || tabHover >= 0) {
                    TRACKMOUSEEVENT tme{};
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwndIn;
                    TrackMouseEvent(&tme);
                }
                if (speakerBtnHover != wasSpeakerHover) {
                    EnsureSpeakerAnimTimer(this);
                }
                HwndScheduleRepaint(hwndIn);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            closeBtnHover = false;
            if (speakerBtnHover) {
                speakerBtnHover = false;
                EnsureSpeakerAnimTimer(this);
            } else {
                speakerBtnHover = false;
            }
            tabHover = -1;
            HwndScheduleRepaint(hwndIn);
            return 0;
        case WM_TIMER:
            if (wp == kSpeakerHoverTimerId) {
                float target = speakerBtnHover ? 1.f : 0.f;
                if (speakerHoverAnim < target) {
                    speakerHoverAnim = std::min(1.f, speakerHoverAnim + kSpeakerHoverAnimStep);
                } else if (speakerHoverAnim > target) {
                    speakerHoverAnim = std::max(0.f, speakerHoverAnim - kSpeakerHoverAnimStep);
                }
                if (isLoading) {
                    loadingDotTick++;
                }
                if (speakerPlaying) {
                    speakerWaveTick = (speakerWaveTick + 1) % kSpeakerWaveCycleFrames;
                    if (speakerPlayFrames > 0) {
                        speakerPlayFrames--;
                    }
                    if (speakerPlayFrames == 0 && !IsLookupSpeakerPlaybackActive(this)) {
                        speakerPlaying = false;
                        speakerWaveTick = 0;
                    }
                }
                HwndScheduleRepaint(hwndIn);
                EnsureSpeakerAnimTimer(this);
                return 0;
            }
            break;
        case WM_LBUTTONDBLCLK: {
            Point pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            int hit = HitTestLookupFlow(this, pt);
            if (hit >= 0 && flowHits[hit].word) {
                RelookupInPopup(this, flowHits[hit].word);
                return 0;
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            Point pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (closeBtnPos.Contains(pt) || speakerBtnPos.Contains(pt) || HitTestLookupTab(this, pt) >= 0) {
                break;
            }
            if (HitTestLookupFlow(this, pt) >= 0) {
                return 0;
            }
            userPositioned = true;
            ReleaseCapture();
            POINT screenPt = {pt.x, pt.y};
            ClientToScreen(hwndIn, &screenPt);
            SendMessageW(hwndIn, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(screenPt.x, screenPt.y));
            return 0;
        }
        case WM_LBUTTONUP: {
            Point pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (closeBtnPos.Contains(pt)) {
                RequestCloseWordLookup(this, true);
                return 0;
            }
            if (speakerBtnPos.Contains(pt)) {
                PlayAudio();
                return 0;
            }
            int tab = HitTestLookupTab(this, pt);
            if (tab >= 0) {
                SelectTab(tab);
                return 0;
            }
            break;
        }
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) {
                RequestCloseWordLookup(this, true);
                return 0;
            }
            break;
        case WM_ACTIVATE:
            if (wp == WA_INACTIVE && !isLoading) {
                RequestCloseWordLookup(this, true);
                return 0;
            }
            break;
        case WM_DPICHANGED: {
            int dpi = RoundUp((int)LOWORD(wp), 4);
            if (dpi < 72) {
                dpi = 96;
            }
            ApplyLookupFonts(this, dpi);
            ResizeLookupForPaint(this);
            RECT* prc = (RECT*)lp;
            if (prc) {
                SetWindowPos(hwndIn, nullptr, prc->left, prc->top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            InvalidateRect(hwndIn, nullptr, FALSE);
            return 0;
        }
    }
    return WndProcDefault(hwndIn, msg, wp, lp);
}

static bool IsEnglishLookupWord(const char* word) {
    if (str::IsEmpty(word)) {
        return false;
    }
    int nLetters = 0;
    for (const char* p = word; *p; p++) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            nLetters++;
            continue;
        }
        if (c == '\'' || c == '-') {
            continue;
        }
        return false;
    }
    return nLetters > 0;
}

static bool IsLookupWord(const char* word) {
    return IsEnglishLookupWord(word) || IsChineseLookupWord(word);
}

constexpr int kMaxSelectionLookupBytes = 64;
constexpr int kMaxSelectionLookupChineseChars = 24;

static bool IsLookupSelectionText(const char* word) {
    if (IsChineseLookupWord(word)) {
        return true;
    }
    if (str::IsEmpty(word)) {
        return false;
    }
    bool hasLetter = false;
    for (const char* p = word; *p; p++) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            hasLetter = true;
            continue;
        }
        if (c == '\'' || c == '-' || c == ' ') {
            continue;
        }
        return false;
    }
    return hasLetter;
}

// Vertical EPUB text often inserts a newline between every glyph in the page
// text stream. After normalization that becomes "禅 师", which fails
// IsChineseLookupWord. Collapse interior spaces when the selection is CJK-only.
static void CollapseWhitespaceInCjkLookupText(char* copy) {
    if (str::IsEmpty(copy)) {
        return;
    }
    bool onlyCjkAndSpace = true;
    for (const char* p = copy; *p;) {
        unsigned char c = (unsigned char)*p;
        if (c == ' ') {
            p++;
            continue;
        }
        if (c < 0x80) {
            onlyCjkAndSpace = false;
            break;
        }
        int len = 1;
        if ((c & 0xE0) == 0xC0) {
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
        } else {
            onlyCjkAndSpace = false;
            break;
        }
        for (int i = 1; i < len; i++) {
            if (!p[i] || ((unsigned char)p[i] & 0xC0) != 0x80) {
                onlyCjkAndSpace = false;
                break;
            }
        }
        if (!onlyCjkAndSpace) {
            break;
        }
        if (len < 3) {
            onlyCjkAndSpace = false;
            break;
        }
        p += len;
    }
    if (!onlyCjkAndSpace) {
        return;
    }
    char* w = copy;
    char* r = copy;
    while (*w) {
        if (*w == ' ') {
            w++;
            continue;
        }
        unsigned char c = (unsigned char)*w;
        int len = 1;
        if ((c & 0xE0) == 0xC0) {
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            len = 4;
        }
        for (int i = 0; i < len; i++) {
            *r++ = *w++;
        }
    }
    *r = 0;
}

static int LookupUtf8SeqLen(const char* p) {
    unsigned char c = (unsigned char)*p;
    int n = 1;
    if ((c & 0xE0) == 0xC0) {
        n = 2;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3;
    } else if ((c & 0xF8) == 0xF0) {
        n = 4;
    }
    for (int i = 1; i < n; i++) {
        if (!p[i] || ((unsigned char)p[i] & 0xC0) != 0x80) {
            return 1;
        }
    }
    return n;
}

static uint32_t LookupUtf8Decode(const char* p, int n) {
    auto b = [](char c) { return (uint32_t)(unsigned char)c; };
    if (n == 2) {
        return ((b(p[0]) & 0x1F) << 6) | (b(p[1]) & 0x3F);
    }
    if (n == 3) {
        return ((b(p[0]) & 0x0F) << 12) | ((b(p[1]) & 0x3F) << 6) | (b(p[2]) & 0x3F);
    }
    if (n == 4) {
        return ((b(p[0]) & 0x07) << 18) | ((b(p[1]) & 0x3F) << 12) | ((b(p[2]) & 0x3F) << 6) | (b(p[3]) & 0x3F);
    }
    return b(p[0]);
}

// Periods, commas, quotes, and the same marks in fullwidth form are not part of the word.
static bool IsLookupPunctCodepoint(uint32_t cp) {
    if (cp == ' ' || cp == '\'' || cp == '-') {
        return false;
    }
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9')) {
        return false;
    }
    if (cp < 0x80) {
        return true;
    }
    if ((cp >= 0x00C0 && cp <= 0x024F) || (cp >= 0x1E00 && cp <= 0x1EFF)) {
        return false;
    }
    if ((cp >= 0x3400 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF)) {
        return false;
    }
    if ((cp >= 0x2000 && cp <= 0x206F) || (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFF01 && cp <= 0xFF20) ||
        (cp >= 0xFF3B && cp <= 0xFF40) || (cp >= 0xFF5B && cp <= 0xFF65) || cp == 0x00B7 || cp == 0x2026 ||
        cp == 0x00A0) {
        return true;
    }
    return false;
}

static void StripEnglishLookupPunctuation(char* s) {
    if (str::IsEmpty(s)) {
        return;
    }
    char* w = s;
    const char* r = s;
    while (*r) {
        int n = LookupUtf8SeqLen(r);
        uint32_t cp = LookupUtf8Decode(r, n);
        if (IsLookupPunctCodepoint(cp)) {
            r += n;
            continue;
        }
        for (int i = 0; i < n; i++) {
            *w++ = *r++;
        }
    }
    *w = 0;
    w = s;
    r = s;
    bool lastSpace = false;
    while (*r) {
        if (*r == ' ') {
            if (lastSpace || w == s) {
                r++;
                continue;
            }
            lastSpace = true;
            *w++ = *r++;
            continue;
        }
        lastSpace = false;
        *w++ = *r++;
    }
    if (w > s && w[-1] == ' ') {
        w--;
    }
    *w = 0;
}

static TempStr NormalizeSelectionForLookupTemp(const char* text) {
    if (str::IsEmpty(text)) {
        return nullptr;
    }
    char* copy = str::Dup(text);
    str::TrimWSInPlace(copy, str::TrimOpt::Both);
    char* w = copy;
    char* r = copy;
    bool lastWasSpace = false;
    while (*w) {
        char c = *w++;
        if (c == '\r' || c == '\n' || c == '\t') {
            c = ' ';
        }
        if (c == ' ') {
            if (lastWasSpace || r == copy) {
                continue;
            }
            lastWasSpace = true;
        } else {
            lastWasSpace = false;
        }
        *r++ = c;
    }
    *r = 0;
    if (r > copy && r[-1] == ' ') {
        r[-1] = 0;
    }

    CollapseWhitespaceInCjkLookupText(copy);
    if (!IsChineseLookupWord(copy)) {
        StripEnglishLookupPunctuation(copy);
    }

    if (IsChineseLookupWord(copy)) {
        int nChars = 0;
        char* p = copy;
        while (*p) {
            unsigned char c = (unsigned char)*p;
            int len = 1;
            if ((c & 0xE0) == 0xC0) {
                len = 2;
            } else if ((c & 0xF0) == 0xE0) {
                len = 3;
            } else if ((c & 0xF8) == 0xF0) {
                len = 4;
            }
            if (nChars >= kMaxSelectionLookupChineseChars) {
                *p = 0;
                break;
            }
            p += len;
            nChars++;
        }
    } else if (str::Len(copy) > (size_t)kMaxSelectionLookupBytes) {
        copy[kMaxSelectionLookupBytes] = 0;
    }
    if (str::IsEmpty(copy)) {
        str::Free(copy);
        return nullptr;
    }
    return copy;
}

static bool GetSelectionLookupAnchor(MainWindow* win, Point& out) {
    DisplayModel* dm = win ? win->AsFixed() : nullptr;
    if (!dm) {
        return false;
    }
    WindowTab* tab = win->CurrentTab();
    if (!tab || !tab->selectionOnPage) {
        return false;
    }
    Rect canvas = win->canvasRc;
    Rect bounds;
    bool first = true;
    for (SelectionOnPage& sel : *tab->selectionOnPage) {
        Rect r = sel.GetRect(dm).Intersect(canvas);
        if (r.IsEmpty()) {
            continue;
        }
        if (first) {
            bounds = r;
            first = false;
        } else {
            bounds = bounds.Union(r);
        }
    }
    if (first) {
        return false;
    }
    out = Point(bounds.x + bounds.dx / 2, bounds.y + bounds.dy / 2);
    return true;
}

static TempStr GetLookupSelectionTextTemp(WindowTab* tab) {
    if (!tab) {
        return nullptr;
    }
    DisplayModel* dm = tab->AsFixed();
    if (!dm || !tab->selectionOnPage || tab->selectionOnPage->size() == 0) {
        return nullptr;
    }
    if (dm->textSelection->result.len == 0) {
        return nullptr;
    }
    WCHAR* ws = dm->textSelection->ExtractText("\n");
    if (!ws) {
        return nullptr;
    }
    TempStr selText = ToUtf8Temp(ws);
    str::Free(ws);
    TempStr out = NormalizeSelectionForLookupTemp(selText);
    return out;
}

bool CanLookupSelectionInTab(WindowTab* tab) {
    if (!IsOfflineDictionaryAvailable()) {
        return false;
    }
    TempStr text = GetLookupSelectionTextTemp(tab);
    if (!text) {
        return false;
    }
    defer {
        str::Free(text);
    };
    return IsLookupSelectionText(text);
}

bool LookupSelectionInTab(MainWindow* win, WindowTab* tab) {
    if (!win || !tab) {
        return false;
    }
    TempStr text = GetLookupSelectionTextTemp(tab);
    if (!text || !IsLookupSelectionText(text)) {
        str::Free(text);
        return false;
    }
    Point anchor{};
    if (!GetSelectionLookupAnchor(win, anchor)) {
        POINT pt{};
        GetCursorPos(&pt);
        if (win->hwndCanvas) {
            MapWindowPoints(HWND_DESKTOP, win->hwndCanvas, &pt, 1);
        }
        anchor = Point(pt.x, pt.y);
    }
    ShowWordLookup(win, text, anchor);
    str::Free(text);
    return true;
}

struct LookupFinishData {
    LookupResult* result = nullptr;
    WordLookupWnd* wnd = nullptr;
    int gen = 0;
};

static void OnLookupFinish(LookupFinishData* d) {
    LookupResult* res = d->result;
    WordLookupWnd* lw = d->wnd;
    int gen = d->gen;
    delete d;

    defer {
        if (res->senses) {
            for (int i = 0; i < res->nSenses; i++) {
                FreeDictSense(&res->senses[i]);
            }
            free(res->senses);
        }
        str::Free(res->word);
        str::Free(res->audioExt);
        delete res;
    };

    if (!gWordLookupWnd || gWordLookupWnd != lw || lw->lookupGen != gen) {
        return;
    }

    if (res->ok) {
        lw->SetResults(res->word, res->senses, res->nSenses, res->audioDict, res->audioOffset, res->audioSize,
                       res->audioExt);
        res->senses = nullptr;
        res->audioExt = nullptr;
    } else {
        lw->SetResults(res->word, nullptr, 0, nullptr, 0, 0, nullptr);
    }
}

struct FetchLookupData {
    char* word = nullptr;
    WordLookupWnd* wnd = nullptr;
    int gen = 0;
};

static void FetchWordLookupAsync(FetchLookupData* d) {
    LookupResult* res = FetchWordLookup(d->word);
    WordLookupWnd* lookupWnd = d->wnd;
    int gen = d->gen;
    str::Free(d->word);
    delete d;

    auto* finish = new LookupFinishData();
    finish->result = res;
    finish->wnd = lookupWnd;
    finish->gen = gen;
    auto uiFn = MkFunc0<LookupFinishData>(OnLookupFinish, finish);
    uitask::Post(uiFn, "WordLookupResult");
}

static void RelookupInPopup(WordLookupWnd* wnd, const char* word) {
    if (!wnd || str::IsEmpty(word) || !IsLookupWord(word)) {
        return;
    }
    char* owned = str::Dup(word);
    if (wnd->speakerPlaying) {
        TtsStop();
    }
    StopCurrentLookupAudio();
    wnd->speakerPlaying = false;
    wnd->userPositioned = true;
    wnd->lookupGen++;
    wnd->SetLoading(owned);
    auto* fetchData = new FetchLookupData();
    fetchData->word = owned;
    fetchData->wnd = wnd;
    fetchData->gen = wnd->lookupGen;
    auto fn = MkFunc0<FetchLookupData>(FetchWordLookupAsync, fetchData);
    RunAsync(fn, "WordLookupFetch");
}

// stext / DrawInstr bboxes use line or em-box height; shrink selection chrome only.
// For a vertical word, preserve its full top-to-bottom span and tighten across
// the column instead. Applying the horizontal rule to a vertical two-character
// word derives its height from half the column width and collapses the
// highlight to a small strip between the glyphs.
static void TightenWordLookupHighlightBox(RectF* r, int charCount) {
    if (!r || r->dx <= 1.f || r->dy <= 1.f || charCount <= 0) {
        return;
    }
    bool vertical = charCount > 1 && r->dy > r->dx * 1.25f;
    if (vertical) {
        float targetDx = r->dx;
        float avgH = r->dy / (float)charCount;
        float capDx = avgH * 1.1f;
        if (capDx >= 2.f && capDx < targetDx) {
            targetDx = capDx;
        }
        float insetDx = r->dx * 0.18f;
        if (insetDx >= 1.f) {
            float fromInset = r->dx - 2.f * insetDx;
            if (fromInset < targetDx) {
                targetDx = fromInset;
            }
        }
        if (targetDx < r->dx - 0.5f) {
            float pad = (r->dx - targetDx) * 0.5f;
            r->x += pad;
            r->dx = targetDx;
        }
        return;
    }
    float targetDy = r->dy;
    if (r->dx > 0.f) {
        float avgW = r->dx / (float)charCount;
        float capDy = avgW * 1.1f;
        if (capDy >= 2.f && capDy < targetDy) {
            targetDy = capDy;
        }
    }
    float insetDy = r->dy * 0.18f;
    if (insetDy >= 1.f) {
        float fromInset = r->dy - 2.f * insetDy;
        if (fromInset < targetDy) {
            targetDy = fromInset;
        }
    }
    if (targetDy >= r->dy - 0.5f) {
        return;
    }
    float pad = (r->dy - targetDy) * 0.5f;
    r->y += pad;
    r->dy = targetDy;
}

static RectF WordLookupHighlightFromCoords(const Rect* coords, int start, int end) {
    Rect bbox;
    bool any = false;
    for (int i = start; i < end; i++) {
        const Rect& c = coords[i];
        if (!c.x && !c.dx) {
            continue;
        }
        bbox = any ? bbox.Union(c) : c;
        any = true;
    }
    if (!any) {
        return RectF();
    }
    return ToRectF(bbox);
}

static void ReanchorCachedOcrLookupHighlight(const Rect* coords, int coordsLen, int clickGlyph, PointF pagePt,
                                             RectF* hlBox) {
    if (!coords || !hlBox || clickGlyph < 0 || clickGlyph >= coordsLen || hlBox->IsEmpty()) {
        return;
    }
    if (pagePt.x >= hlBox->x && pagePt.x <= hlBox->x + hlBox->dx && pagePt.y >= hlBox->y &&
        pagePt.y <= hlBox->y + hlBox->dy) {
        return;
    }

    const Rect& clicked = coords[clickGlyph];
    if (clicked.dx <= 0 || clicked.dy <= 0) {
        return;
    }
    float clickedCx = (float)clicked.x + (float)clicked.dx * 0.5f;
    float clickedCy = (float)clicked.y + (float)clicked.dy * 0.5f;
    hlBox->x += pagePt.x - clickedCx;
    hlBox->y += pagePt.y - clickedCy;
}

static void TightenCachedOcrLookupHighlight(const WCHAR* text, int textLen, const Rect* coords, int matchStart,
                                            int matchEnd, RectF* hlBox) {
    if (!text || !coords || !hlBox || matchStart < 0 || matchEnd <= matchStart || matchEnd > textLen) {
        return;
    }
    int matchLen = matchEnd - matchStart;
    if (matchLen > 1 && hlBox->dy > hlBox->dx * 1.25f) {
        TightenWordLookupHighlightBox(hlBox, matchLen);
        return;
    }

    int lineStart = matchStart;
    while (lineStart > 0 && text[lineStart - 1] != '\n' && text[lineStart - 1] != '\r') {
        lineStart--;
    }
    int lineEnd = matchEnd;
    while (lineEnd < textLen && text[lineEnd] != '\n' && text[lineEnd] != '\r') {
        lineEnd++;
    }

    float sumDx = 0;
    float sumCy = 0;
    int count = 0;
    float matchCenterY = hlBox->y + hlBox->dy * 0.5f;
    float sameLineTolerance = hlBox->dy * 0.55f;
    if (sameLineTolerance < 2.f) {
        sameLineTolerance = 2.f;
    }
    for (int i = lineStart; i < lineEnd; i++) {
        const Rect& r = coords[i];
        if (r.dx <= 0 || r.dy <= 0 || iswspace(text[i])) {
            continue;
        }
        float cy = (float)r.y + (float)r.dy * 0.5f;
        // OCR joins wrapped lines into one logical paragraph for searching and
        // reading. Height normalization must stay on the matched visual line;
        // averaging the whole paragraph moves a correct lookup rectangle to a
        // different row.
        if (std::abs(cy - matchCenterY) > sameLineTolerance) {
            continue;
        }
        sumDx += (float)r.dx;
        sumCy += cy;
        count++;
    }
    if (count <= 0) {
        TightenWordLookupHighlightBox(hlBox, matchLen);
        return;
    }

    float targetDy = sumDx / (float)count * 1.1f;
    if (targetDy < 2.f || targetDy >= hlBox->dy) {
        return;
    }
    float centerY = sumCy / (float)count;
    hlBox->y = centerY - targetDy * 0.5f;
    hlBox->dy = targetDy;
}

bool ShowEbookWordLookupAt(MainWindow* win, DisplayModel* dm, int pageNo, PointF pagePt, Point screenPos) {
    if (!win || !dm) {
        return false;
    }
    TextSelection* ts = dm->textSelection;
    EngineBase* engine = dm->GetEngine();
    if (!ts || !engine || !EngineIsFixedLayoutEbook(engine)) {
        return false;
    }
    if (!AnyOfflineDictionaryLoaded()) {
        return false;
    }

    EbookTextHit hit;
    if (!EngineEbookHitTestText(engine, pageNo, pagePt, &hit)) {
        return false;
    }

    TempWStr run = EngineEbookGetRunTextTemp(engine, pageNo, hit.instrIndex);
    int runLen = run ? str::Leni(run) : 0;
    if (!run || runLen <= 0 || hit.charIndex < 0 || hit.charIndex >= runLen) {
        return false;
    }

    WCHAR clickChar = run[hit.charIndex];
    char* matchedWord = nullptr;
    int matchStart = hit.charIndex;
    int matchEnd = hit.charIndex + 1;

    if (isCjkWordChar(clickChar) && LoadOfflineDictionaryZh()) {
        int winStart = hit.charIndex;
        int winEnd = hit.charIndex + 1;
        int lookback = 0;
        while (winStart > 0 && (winEnd - winStart) < kMaxChineseLookupWindowChars &&
               lookback < kMaxChineseLookupLookbackChars) {
            winStart--;
            lookback++;
        }
        while (winEnd < runLen && (winEnd - winStart) < kMaxChineseLookupWindowChars) {
            winEnd++;
        }
        int winLen = winEnd - winStart;
        int clickOff = hit.charIndex - winStart;
        for (int len = winLen; len >= 1; len--) {
            for (int start = 0; start <= winLen - len; start++) {
                if (start > clickOff || clickOff >= start + len) {
                    continue;
                }
                TempStr candidate = ToUtf8(run + winStart + start, len);
                if (FindDictIndexEntryInZh(candidate)) {
                    matchedWord = str::Dup(candidate);
                    matchStart = winStart + start;
                    matchEnd = winStart + start + len;
                    len = 0;
                    break;
                }
            }
        }
        if (!matchedWord) {
            matchedWord = ToUtf8(run + hit.charIndex, 1);
            matchStart = hit.charIndex;
            matchEnd = hit.charIndex + 1;
        }
    } else if (isNonCjkWordChar(clickChar)) {
        int ws = hit.charIndex;
        int we = hit.charIndex + 1;
        while (ws > 0 && isNonCjkWordChar(run[ws - 1])) {
            ws--;
        }
        while (we < runLen && isNonCjkWordChar(run[we])) {
            we++;
        }
        matchedWord = ToUtf8(run + ws, we - ws);
        matchStart = ws;
        matchEnd = we;
    } else {
        matchedWord = ToUtf8(run + hit.charIndex, 1);
    }

    if (!matchedWord || !IsLookupWord(matchedWord)) {
        str::Free(matchedWord);
        return false;
    }

    RectF hlBox = hit.bbox;
    if (!EngineEbookGetCharRangeBbox(engine, pageNo, hit.instrIndex, matchStart, matchEnd, &hlBox)) {
        hlBox = hit.bbox;
    }
    TightenWordLookupHighlightBox(&hlBox, matchEnd - matchStart);
    ts->SelectPageBbox(pageNo, hlBox);

    Point anchor = dm->CvtToScreen(pageNo, PointF(hlBox.x + hlBox.dx * 0.5f, hlBox.y + hlBox.dy));
    ShowWordLookup(win, matchedWord, anchor);
    str::Free(matchedWord);
    return true;
}

bool ShowChineseWordLookupAt(MainWindow* win, TextSelection* ts, EngineBase* engine, int pageNo, PointF pagePt,
                             Point screenPos) {
    if (!win || !ts || !engine) {
        return false;
    }
    if (!LoadOfflineDictionaryZh()) {
        return false;
    }

    int clickGlyph = ts->GlyphIndexAt(pageNo, pagePt.x, pagePt.y);
    int textLen = 0;
    const WCHAR* text = engine->GetTextForPage(pageNo, &textLen);
    if (!text || clickGlyph < 0 || clickGlyph >= textLen) {
        return false;
    }
    if (!isCjkWordChar(text[clickGlyph])) {
        return false;
    }

    int runStart = clickGlyph;
    while (runStart > 0 && isCjkWordChar(text[runStart - 1])) {
        runStart--;
    }
    int runEnd = clickGlyph + 1;
    while (runEnd < textLen && isCjkWordChar(text[runEnd])) {
        runEnd++;
    }

    int winStart = clickGlyph;
    int winEnd = clickGlyph + 1;
    int lookback = 0;
    while (winStart > runStart && (winEnd - winStart) < kMaxChineseLookupWindowChars &&
           lookback < kMaxChineseLookupLookbackChars) {
        winStart--;
        lookback++;
    }
    while (winEnd < runEnd && (winEnd - winStart) < kMaxChineseLookupWindowChars) {
        winEnd++;
    }

    int clickOff = clickGlyph - winStart;
    int winLen = winEnd - winStart;

    char* matchedWord = nullptr;
    int matchStart = clickGlyph;
    int matchEnd = clickGlyph + 1;
    for (int len = winLen; len >= 1; len--) {
        for (int start = 0; start <= winLen - len; start++) {
            if (start > clickOff || clickOff >= start + len) {
                continue;
            }
            TempStr candidate = ToUtf8(text + winStart + start, len);
            if (FindDictIndexEntryInZh(candidate)) {
                matchedWord = str::Dup(candidate);
                matchStart = winStart + start;
                matchEnd = winStart + start + len;
                len = 0;
                break;
            }
        }
    }

    if (!matchedWord) {
        matchedWord = ToUtf8(text + clickGlyph, 1);
        matchStart = clickGlyph;
        matchEnd = clickGlyph + 1;
    }

    int matchLen = matchEnd - matchStart;
    bool cachedOcr = engine->HasCachedOcrText(pageNo);
    if (!cachedOcr) {
        // MuPDF extraction uses FZ_STEXT_ACCURATE_BBOXES, so its per-glyph
        // rectangles already follow the visible outlines. The old lookup-only
        // proportional shrink could move an otherwise correct highlight away
        // from small glyphs, unusual fonts, and superscript/subscript text.
        ts->SelectGlyphRange(pageNo, matchStart, matchEnd);
    } else {
        Rect* coords = nullptr;
        int coordsLen = 0;
        engine->GetTextForPage(pageNo, &coordsLen, &coords);
        if (coords && matchStart >= 0 && matchEnd <= coordsLen && matchLen > 0) {
            RectF hlBox = WordLookupHighlightFromCoords(coords, matchStart, matchEnd);
            if (hlBox.dx > 0.f && hlBox.dy > 0.f) {
                // A corrupt/stale OCR coordinate map can still return the
                // correct word index while its rectangle points at another
                // word or even another line. The clicked glyph is authoritative
                // for lookup, so reject that impossible geometry and translate
                // the matched word back to the click before sizing its band.
                ReanchorCachedOcrLookupHighlight(coords, coordsLen, clickGlyph, pagePt, &hlBox);
                // Use the whole OCR line as the height reference. Per-word cell
                // widths can be distorted by CTC cuts, which otherwise makes
                // adjacent words alternate between short and tall highlights.
                TightenCachedOcrLookupHighlight(text, textLen, coords, matchStart, matchEnd, &hlBox);
                ts->SelectPageBbox(pageNo, hlBox);
            } else {
                ts->SelectGlyphRange(pageNo, matchStart, matchEnd);
            }
        } else {
            ts->SelectGlyphRange(pageNo, matchStart, matchEnd);
        }
    }
    ShowWordLookup(win, matchedWord, screenPos);
    str::Free(matchedWord);
    return true;
}

void ShowWordLookup(MainWindow* win, const char* word, Point screenPos) {
    if (!win || str::IsEmpty(word)) {
        return;
    }
    if (!AnyOfflineDictionaryLoaded()) {
        return;
    }

    char* trimmed = str::DupTemp(word);
    str::TrimWSInPlace(trimmed, str::TrimOpt::Both);
    if (!IsLookupWord(trimmed)) {
        return;
    }

    WindowTab* tab = win->CurrentTab();
    bool shouldResumeOnClose = false;
    bool shouldResumePdf = false;
    bool shouldResumeNarration = false;
    if (kWordLookupResumeReadAloud && tab) {
        if (TtsIsSpeaking() && GetReadAloudSourceTab() == tab) {
            ReadAloudPauseRememberPos();
            shouldResumeOnClose = CanContinueReadAloud(tab);
        } else if (PdfPageAudioPauseForLookup(tab)) {
            shouldResumePdf = true;
        } else if (MediaOverlayIsPlayingInTab(tab) && MediaOverlayPause()) {
            shouldResumeNarration = true;
        }
        if (shouldResumeOnClose || shouldResumePdf || shouldResumeNarration) {
            ToolbarUpdateStateForWindow(win, true);
        }
    }

    CloseWordLookup();

    Point screenPt = screenPos;
    if (win->hwndCanvas) {
        MapWindowPoints(win->hwndCanvas, HWND_DESKTOP, (POINT*)&screenPt, 1);
    }

    auto wnd = new WordLookupWnd();
    gWordLookupWnd = wnd;
    wnd->sourceSelection = tab ? tab->selectionOnPage : nullptr;
    if (shouldResumeOnClose || shouldResumePdf || shouldResumeNarration) {
        wnd->resumeReadAloudOnClose = shouldResumeOnClose;
        wnd->resumePdfAudioOnClose = shouldResumePdf;
        wnd->resumeMediaOverlayOnClose = shouldResumeNarration;
        wnd->readAloudTab = tab;
    }
    if (!wnd->Create(win, trimmed, screenPt)) {
        WordLookupResumeReadAloudIfNeeded(wnd);
        gWordLookupWnd = nullptr;
        delete wnd;
        return;
    }

    wnd->lookupGen = 1;
    auto* fetchData = new FetchLookupData();
    fetchData->word = str::Dup(trimmed);
    fetchData->wnd = wnd;
    fetchData->gen = wnd->lookupGen;
    auto fn = MkFunc0<FetchLookupData>(FetchWordLookupAsync, fetchData);
    RunAsync(fn, "WordLookupFetch");
    HideSelectionToolbar(win);
}
