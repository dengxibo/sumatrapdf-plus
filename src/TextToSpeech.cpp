#include "utils/BaseUtil.h"
#include "utils/ScopedWin.h"
#include "utils/WinUtil.h"

#include <mmsystem.h>
#include <mmddk.h>
#include <roapi.h>
#include <winstring.h>
#include <activation.h>
#include <asyncinfo.h>
#include <windows.foundation.h>
#include <windows.media.core.h>
#include <windows.media.speechsynthesis.h>
#include <shcore.h>
// must come after the windows.media headers: both define SpeechRecognizerState
// and this order compiles in both msvc and clang
#include <sapi.h>

#include <TextToSpeech.h>
#include "SapiSpeechWorker.h"

#include "utils/Log.h"
#include "utils/FileUtil.h"
#include "TtsPronunciation.h"
#include "AppTools.h"
#include "EdgeSpeechResponse.h"
#include "EdgeSpeechTransport.h"
#include "LookupAudio.h"
#include "LookupSpeechTail.h"
#include "OfflineSpeech.h"

#pragma comment(lib, "sapi.lib")
#pragma comment(lib, "winmm.lib")

/*
Two implementations:
- Windows.Media.SpeechSynthesis (WinRT, Windows 10+), preferred because it
  sees the modern OneCore voices. It only synthesizes to a WAV stream so we
  play it ourselves with waveOut, which also gives us pause position from
  word boundary cues embedded in the stream.
- SAPI 5 as fallback for systems without WinRT.

WinRT functions are resolved dynamically from combase.dll / shcore.dll so
that we don't import them statically (the exe must still load on Windows 7).
*/

enum class TtsBackend {
    Unknown,
    WinRt,
    Sapi
};
// backend for the voice selected by TtsSetVoiceById (or the default if unset)
static TtsBackend gTtsConfiguredBackend = TtsBackend::Unknown;
// backend currently playing speech
static TtsBackend gTtsActiveBackend = TtsBackend::Unknown;

// shared state
static bool gTtsActive = false;
static bool gTtsChunkFinished = false;

// copy of the text passed to last speak request and the position (in WCHARs)
// of the last word boundary reached, for resuming stopped speech
static WCHAR* gTtsSpokenText = nullptr;
// When pronunciation rewrites change length, map spoken UTF-8 offsets back to the
// original chunk offsets used by read-aloud highlighting.
static Vec<int> gTtsSpeakSourceMap;
static bool gTtsPronunciationLoadAttempted = false;

static char* gTtsVoiceId = nullptr;
static float gTtsSpeakingRate = 1.0f;

static HWND gTtsNotifyHwnd = nullptr;
static UINT gTtsNotifyMsg = 0;
static WPARAM gTtsNotifyWParam = 0;
static LPARAM gTtsNotifyLParam = 0;

static void TtsPostNotifyMsg() {
    if (gTtsNotifyHwnd && gTtsNotifyMsg) {
        PostMessageW(gTtsNotifyHwnd, gTtsNotifyMsg, gTtsNotifyWParam, gTtsNotifyLParam);
    }
}

static const char* TtsVoiceLangForSort(const TtsVoiceInfo& voice) {
    return str::IsEmpty(voice.lang) ? "ffff" : voice.lang;
}

static bool TtsVoiceLess(const TtsVoiceInfo& a, const TtsVoiceInfo& b) {
    int langCmp = lstrcmpiA(TtsVoiceLangForSort(a), TtsVoiceLangForSort(b));
    if (langCmp != 0) {
        return langCmp < 0;
    }

    return lstrcmpiA(a.name ? a.name : "", b.name ? b.name : "") < 0;
}

static void TtsSortVoicesByLanguage(Vec<TtsVoiceInfo>& voices) {
    for (int i = 1; i < voices.Size(); i++) {
        TtsVoiceInfo value = voices[i];
        int j = i - 1;

        while (j >= 0 && TtsVoiceLess(value, voices[j])) {
            voices[j + 1] = voices[j];
            j--;
        }

        voices[j + 1] = value;
    }
}

//--- SAPI 5 implementation

static SapiSpeechWorker gSapiWorker;
static ULONGLONG gSapiGeneration = 1;
static ULONG gSapiNextChunk = 0;
static LONG gSapiQueuedRate = 0;
static char* gSapiQueuedVoice = nullptr;
static int gSapiWordEnd = -1;
static bool gSapiCoInitialized = false;
static ULONG gSapiStreamNum = 0;
static ULONG gSapiQueuedStreamNum = 0;
static WCHAR* gSapiQueuedText = nullptr;
static void SapiClearQueuedText() {
    gSapiQueuedStreamNum = 0;
    str::Free(gSapiQueuedVoice);
    gSapiQueuedVoice = nullptr;
    str::Free(gSapiQueuedText);
    gSapiQueuedText = nullptr;
}
static ULONG gSapiLastWordPos = 0;
static Vec<ULONG> gSapiWordStarts;

// Voice token lookup and metadata

static ISpObjectToken* SapiFindVoiceTokenById(const char* voiceId) {
    if (str::IsEmpty(voiceId)) {
        return nullptr;
    }

    TempWStr wantedId = ToWStrTemp(voiceId);
    if (!wantedId) {
        return nullptr;
    }

    ISpObjectTokenCategory* category = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory,
                                  (void**)&category);
    if (FAILED(hr) || !category) {
        return nullptr;
    }

    hr = category->SetId(SPCAT_VOICES, FALSE);
    if (FAILED(hr)) {
        category->Release();
        return nullptr;
    }

    IEnumSpObjectTokens* enumTokens = nullptr;
    hr = category->EnumTokens(nullptr, nullptr, &enumTokens);
    category->Release();

    if (FAILED(hr) || !enumTokens) {
        return nullptr;
    }

    ISpObjectToken* result = nullptr;
    ISpObjectToken* token = nullptr;
    ULONG fetched = 0;

    while (enumTokens->Next(1, &token, &fetched) == S_OK && fetched > 0) {
        WCHAR* idW = nullptr;
        hr = token->GetId(&idW);

        if (SUCCEEDED(hr) && idW && str::EqI(ToUtf8Temp(idW), voiceId)) {
            result = token;
            token = nullptr;
            CoTaskMemFree(idW);
            break;
        }

        if (idW) {
            CoTaskMemFree(idW);
        }

        token->Release();
        token = nullptr;
        fetched = 0;
    }

    enumTokens->Release();
    return result;
}

static char* SapiGetVoiceLanguage(ISpObjectToken* token) {
    if (!token) {
        return nullptr;
    }

    ISpDataKey* attributes = nullptr;
    HRESULT hr = token->OpenKey(L"Attributes", &attributes);
    if (FAILED(hr) || !attributes) {
        return nullptr;
    }

    WCHAR* langW = nullptr;
    hr = attributes->GetStringValue(L"Language", &langW);
    attributes->Release();

    if (FAILED(hr) || !langW) {
        return nullptr;
    }

    char* lang = str::Dup(ToUtf8Temp(langW));
    CoTaskMemFree(langW);
    return lang;
}

static void SapiSetNotify() {
    gSapiWorker.Notify(gTtsNotifyHwnd, gTtsNotifyMsg, gTtsNotifyWParam, gTtsNotifyLParam);
}

static LONG SapiRate() {
    float rate = gTtsSpeakingRate > 0 ? gTtsSpeakingRate : 1.0f;
    long result = (long)((rate - 1.0f) * 10.0f + (rate >= 1.0f ? 0.5f : -0.5f));
    return result < -10 ? -10 : result > 10 ? 10 : result;
}

// UI COM is used only to enumerate/validate tokens. Playback, purge and prepare
// belong exclusively to SapiSpeechWorker, including its COM lifetime.
static bool SapiInit() {
    if (gSapiCoInitialized) return true;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr)) gSapiCoInitialized = true;
    return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
}

static void SapiStop() {
    gSapiGeneration = gSapiWorker.Advance();
    // A second Stop may supersede a still queued first Stop. Always leave a
    // barrier for the newest generation, even after the UI has cleared its IDs.
    if (gSapiWorker.IsRunning()) {
        gSapiWorker.Submit(gSapiGeneration, 0, nullptr, nullptr, 0, false);
    }
    SapiClearQueuedText();
    gSapiStreamNum = 0;
    gSapiLastWordPos = 0;
    gSapiWordEnd = -1;
    gSapiWordStarts.Reset();
}

static void SapiRelease() {
    SapiStop();
    gSapiWorker.Shutdown();
    if (gSapiCoInitialized) {
        CoUninitialize();
        gSapiCoInitialized = false;
    }
}

static void SapiGetVoices(Vec<TtsVoiceInfo>& voices) {
    if (!SapiInit()) {
        return;
    }

    ISpObjectTokenCategory* category = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory,
                                  (void**)&category);
    if (FAILED(hr) || !category) {
        return;
    }

    hr = category->SetId(SPCAT_VOICES, FALSE);
    if (FAILED(hr)) {
        category->Release();
        return;
    }

    IEnumSpObjectTokens* enumTokens = nullptr;
    hr = category->EnumTokens(nullptr, nullptr, &enumTokens);
    category->Release();

    if (FAILED(hr) || !enumTokens) {
        return;
    }

    ISpObjectToken* token = nullptr;
    ULONG fetched = 0;

    while (enumTokens->Next(1, &token, &fetched) == S_OK && fetched > 0) {
        WCHAR* idW = nullptr;
        WCHAR* nameW = nullptr;

        HRESULT idHr = token->GetId(&idW);
        HRESULT nameHr = token->GetStringValue(nullptr, &nameW);

        if (SUCCEEDED(idHr) && idW && SUCCEEDED(nameHr) && nameW) {
            TtsVoiceInfo info{};
            info.id = str::Dup(ToUtf8Temp(idW));
            info.name = str::Dup(ToUtf8Temp(nameW));
            info.lang = SapiGetVoiceLanguage(token);
            info.isSapi = true;
            voices.Append(info);
        }

        if (idW) {
            CoTaskMemFree(idW);
        }
        if (nameW) {
            CoTaskMemFree(nameW);
        }

        token->Release();
        token = nullptr;
        fetched = 0;
    }

    enumTokens->Release();
}

static bool SapiSetVoiceById(const char* voiceId) {
    if (!SapiInit()) return false;
    if (str::IsEmpty(voiceId)) return true;
    ISpObjectToken* token = SapiFindVoiceTokenById(voiceId);
    if (!token) return false;
    token->Release();
    return true;
}

static bool gSapiOfflineFallback = false;
static bool gOfflineFallbackNotice = false;
static bool gOfflineFallbackNoticeShown = false;
static bool gSynthesisFailure = false;

bool TtsConsumeOfflineFallbackNotice() {
    if (!gOfflineFallbackNotice) return false;
    gOfflineFallbackNotice = false;
    gOfflineFallbackNoticeShown = true;
    return true;
}

static void SapiProcessEvents() {
    SapiSpeechWorker::Event event;
    // Leave following-chunk events buffered until the UI advances its text and
    // pronunciation map. Wakeup messages themselves carry no stream identity.
    while (gSapiStreamNum && gSapiWorker.Pop(gSapiGeneration, gSapiStreamNum, event)) {
        if (event.kind == SPEI_START_INPUT_STREAM) {
            if (gSapiOfflineFallback && !gOfflineFallbackNoticeShown) gOfflineFallbackNotice = true;
            logf("TTS: SAPI generation=%llu chunk=%lu prepared=%d buffer=0x%08x\n", event.generation, event.chunk,
                 event.prepared, (unsigned)event.bufferStatus);
        } else if (event.kind == SPEI_WORD_BOUNDARY) {
            gSapiLastWordPos = event.position;
            gSapiWordEnd = (int)(event.position + event.length);
            if (gSapiWordStarts.Size() == 0 || gSapiWordStarts.Last() != event.position) {
                gSapiWordStarts.Append(event.position);
            }
        } else if (event.kind == SPEI_END_INPUT_STREAM) {
            if (FAILED(event.error)) logf("TTS: SAPI chunk failed: 0x%08x\n", (unsigned)event.error);
            gTtsActive = false;
            gSapiStreamNum = 0;
            if (gSapiOfflineFallback && FAILED(event.error)) {
                gSynthesisFailure = true;
            } else {
                gTtsChunkFinished = true;
            }
            gSapiOfflineFallback = false;
            break;
        }
    }
}

static bool SapiSpeak(const WCHAR* textW, bool isXml = false, bool offlineFallback = false) {
    if (!SapiInit()) return false;
    gSapiOfflineFallback = offlineFallback;
    const char* voiceId = !offlineFallback && gTtsVoiceId ? gTtsVoiceId : "";
    bool adopt = !offlineFallback && !isXml && !gSapiStreamNum && gSapiQueuedStreamNum &&
                 str::Eq(textW, gSapiQueuedText) && str::Eq(gSapiQueuedVoice, gTtsVoiceId ? gTtsVoiceId : "") &&
                 gSapiQueuedRate == SapiRate();
    if (adopt) {
        gSapiStreamNum = gSapiQueuedStreamNum;
        SapiClearQueuedText();
    } else {
        SapiStop();
        ULONG chunk = ++gSapiNextChunk;
        if (!gSapiWorker.Submit(gSapiGeneration, chunk, textW, ToWStrTemp(voiceId), SapiRate(), false, isXml))
            return false;
        gSapiStreamNum = chunk;
    }
    gSapiLastWordPos = 0;
    gSapiWordEnd = -1;
    gSapiWordStarts.Reset();
    gSapiWordStarts.Append(0);
    TtsPostNotifyMsg();
    return true;
}

//--- Windows.Media.SpeechSynthesis implementation

namespace WMSS = ABI::Windows::Media::SpeechSynthesis;
namespace WMC = ABI::Windows::Media::Core;

using SynthAsyncOp = __FIAsyncOperation_1_Windows__CMedia__CSpeechSynthesis__CSpeechSynthesisStream;
using SynthAsyncHandler =
    __FIAsyncOperationCompletedHandler_1_Windows__CMedia__CSpeechSynthesis__CSpeechSynthesisStream;

typedef HRESULT(WINAPI* Sig_RoInitialize)(RO_INIT_TYPE initType);
typedef HRESULT(WINAPI* Sig_RoGetActivationFactory)(HSTRING activatableClassId, REFIID iid, void** factory);
typedef HRESULT(WINAPI* Sig_WindowsCreateString)(PCNZWCH sourceString, UINT32 length, HSTRING* string);
typedef HRESULT(WINAPI* Sig_WindowsDeleteString)(HSTRING string);
typedef PCWSTR(WINAPI* Sig_WindowsGetStringRawBuffer)(HSTRING string, UINT32* length);
typedef HRESULT(WINAPI* Sig_CreateStreamOverRandomAccessStream)(IUnknown* randomAccessStream, REFIID riid, void** ppv);

static Sig_RoInitialize pRoInitialize = nullptr;
static Sig_RoGetActivationFactory pRoGetActivationFactory = nullptr;
static Sig_WindowsCreateString pWindowsCreateString = nullptr;
static Sig_WindowsDeleteString pWindowsDeleteString = nullptr;
static Sig_WindowsGetStringRawBuffer pWindowsGetStringRawBuffer = nullptr;
static Sig_CreateStreamOverRandomAccessStream pCreateStreamOverRandomAccessStream = nullptr;

static WMSS::ISpeechSynthesizer* gWinSynth = nullptr;
static WMSS::IInstalledVoicesStatic* gWinVoicesStatic = nullptr;
static bool gWinCoInitialized = false;
static bool gWinInitFailed = false;

// pending synthesis operation, completion signaled via notify message
static SynthAsyncOp* gWinSynthOp = nullptr;

// playback of the synthesized WAV stream
static HWAVEOUT gWinWaveOut = nullptr;
static float gTtsVolume = 1.f;
static WAVEHDR gWinWaveHdr{};
static char* gWinWavData = nullptr; // the whole WAV file
static DWORD gWinAvgBytesPerSec = 0;
static DWORD gWinSamplesPerSec = 0;
static LONG gWinWaveDone = 0; // set from the waveOut callback thread

// word boundary cues extracted from the synthesized stream: position in
// the spoken text (in WCHARs) and the time the word starts playing
struct WinTtsCue {
    int inputPos;
    int timeMs;
};
static Vec<WinTtsCue> gWinCues;

struct GeneratedAudioBlock {
    WAVEHDR header{};
    char* data = nullptr;
};

struct SpeechSynthesisJob {
    CRITICAL_SECTION lock;
    Vec<GeneratedAudioBlock*> blocks;
    WAVEFORMATEX format{};
    int submitted = 0;
    DWORD earlyPcmBytes = 0;
    // The first Edge packet is about 850 bytes. Probe there so playback can
    // start on that packet instead of waiting for a later, larger prefix.
    int nextMp3Probe = 800;
    int prefixDecodes = 0;
    SpeechSynthesisJob() { InitializeCriticalSection(&lock); }
    ~SpeechSynthesisJob() {
        for (auto* block : blocks) {
            free(block->data);
            delete block;
        }
        DeleteCriticalSection(&lock);
    }
    LONG refs = 1;
    LONG done = 0;
    LONG audioMessagePosted = 0;
    LONG streamFailed = 0;
    HRESULT offlineInitError = S_OK;
    HANDLE cancel = nullptr;
    HANDLE firstAudio = nullptr;
    HANDLE predecessorAudio = nullptr;
    bool lookahead = false;
    bool bufferUntilComplete = false;
    HWND hwnd = nullptr;
    UINT msg = 0;
    char* text = nullptr;
    float rate = 1.0f;
    const OfflineVoice* offline = nullptr;
    const EdgeReadAloudVoice* edge = nullptr;
    ULONGLONG started = 0;
    ULONGLONG playRequested = 0;
    char* wav = nullptr;
    DWORD wavSize = 0;
    Vec<WinTtsCue> cues;
};

static SpeechSynthesisJob* gSynthesisJob = nullptr;
static SpeechSynthesisJob* gNextSynthesisJob = nullptr;
static SpeechSynthesisJob* gGeneratedPlayback = nullptr;
static void WinTtsStopPlayback();
static bool GeneratedPcmFormat(const WAVEFORMATEX& format);
static void ReturnGeneratedOutput(HWAVEOUT output);
static void ReleasePreparedOutput();

static void ReleaseSynthesisJob(SpeechSynthesisJob* job) {
    if (InterlockedDecrement(&job->refs) == 0) {
        if (job->cancel) {
            CloseHandle(job->cancel);
        }
        if (job->firstAudio) {
            CloseHandle(job->firstAudio);
        }
        if (job->predecessorAudio) {
            CloseHandle(job->predecessorAudio);
        }
        free(job->wav);
        str::Free(job->text);
        delete job;
    }
}

static void CancelSynthesisJob(SpeechSynthesisJob*& job) {
    if (job) {
        SetEvent(job->cancel);
        ReleaseSynthesisJob(job);
        job = nullptr;
    }
}

static void CancelSynthesisJobs() {
    // Playback buffers are owned by the active job.
    if (gGeneratedPlayback) {
        WinTtsStopPlayback();
    }
    CancelSynthesisJob(gSynthesisJob);
    CancelSynthesisJob(gNextSynthesisJob);
}

static bool WinTtsParseWav(const char*, size_t, WAVEFORMATEX*, const char**, DWORD*);

static void NotifyGeneratedAudio(SpeechSynthesisJob* job) {
    if (job->hwnd && WaitForSingleObject(job->cancel, 0) != WAIT_OBJECT_0 &&
        InterlockedExchange(&job->audioMessagePosted, 1) == 0) {
        PostMessageW(job->hwnd, job->msg, 0, 0);
    }
}

static void AppendGeneratedPcm(void* context, const char* data, DWORD size) {
    auto* job = (SpeechSynthesisJob*)context;
    if (!size || WaitForSingleObject(job->cancel, 0) == WAIT_OBJECT_0) {
        return;
    }
    auto* block = new GeneratedAudioBlock();
    block->data = (char*)malloc(size);
    if (!block->data) {
        delete block;
        InterlockedExchange(&job->streamFailed, 1);
        NotifyGeneratedAudio(job);
        return;
    }
    memcpy(block->data, data, size);
    block->header.lpData = block->data;
    block->header.dwBufferLength = size;
    bool firstBlock;
    {
        ScopedCritSec guard(&job->lock);
        firstBlock = job->blocks.IsEmpty();
        job->blocks.Append(block);
    }
    if (firstBlock) {
        logf("%s speech: first PCM ready after %llu ms\n", job->edge ? "Edge" : "Offline",
             GetTickCount64() - job->started);
        if (job->firstAudio) SetEvent(job->firstAudio);
    }
    NotifyGeneratedAudio(job);
}

static void AppendGeneratedWord(void* context, int pos, int ms) {
    auto* job = (SpeechSynthesisJob*)context;
    ScopedCritSec guard(&job->lock);
    job->cues.Append({pos, ms});
}

static void PublishEdgeWords(SpeechSynthesisJob* job, const EdgeSpeechResponse& response) {
    ScopedCritSec guard(&job->lock);
    job->cues.Reset();
    for (const auto& word : response.words) {
        int pos =
            word.start ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, job->text, word.start, nullptr, 0) : 0;
        if (word.offset100ns / 10000 <= INT_MAX) {
            job->cues.Append({pos, (int)(word.offset100ns / 10000)});
        }
    }
}

static void PublishEdgePrefix(void* context, EdgeSpeechResponse& response) {
    auto* job = (SpeechSynthesisJob*)context;
    if (job->prefixDecodes >= 6 || response.mp3.Size() < job->nextMp3Probe) {
        return;
    }
    DWORD size = 0;
    char* wav = DecodeSpeechMp3ToWave((const u8*)response.mp3.Get(), response.mp3.size(), job->cancel, &size);
    defer {
        free(wav);
    };
    WAVEFORMATEX format{};
    const char* pcm = nullptr;
    DWORD pcmSize = 0;
    if (!wav || !WinTtsParseWav(wav, size, &format, &pcm, &pcmSize) || !format.nBlockAlign) {
        job->nextMp3Probe = (int)response.mp3.Size() + 400;
        return;
    }
    // Hold back the last frame so the final decode can replace decoder padding.
    // A prefix that cannot yet yield 40 ms past that frame is retried when more
    // MP3 arrives, without skipping several kilobytes ahead.
    DWORD guardBytes = 1152 * format.nBlockAlign;
    if (pcmSize <= guardBytes + format.nAvgBytesPerSec / 25) {
        job->nextMp3Probe = (int)response.mp3.Size() + 400;
        return;
    }
    job->prefixDecodes++;
    job->nextMp3Probe = (int)response.mp3.Size() + 4000;
    DWORD available = (pcmSize - guardBytes) / format.nBlockAlign * format.nBlockAlign;
    if (available <= job->earlyPcmBytes) return;
    DWORD published = job->earlyPcmBytes;
    job->earlyPcmBytes = available;
    {
        ScopedCritSec guard(&job->lock);
        job->format = format;
    }
    PublishEdgeWords(job, response);
    AppendGeneratedPcm(job, pcm + published, available - published);
}

static DWORD WINAPI RunSynthesisJob(void* arg) {
    auto* job = (SpeechSynthesisJob*)arg;
    HANDLE events[] = {job->cancel, job->predecessorAudio};
    bool mayStart =
        !job->predecessorAudio || WaitForMultipleObjects(dimof(events), events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1;
    if (mayStart && job->offline) {
        Vec<OfflineSpeechCue> cues;
        OfflineSpeechStream stream{job, AppendGeneratedPcm, AppendGeneratedWord};
        job->wav = OfflineSpeechSynthesize(*job->offline, job->text, job->rate, job->cancel, &job->wavSize, cues,
                                           job->firstAudio, job->offlineInitError, &stream);
        logf("Offline speech: %lu WAV bytes, %d word cues\n", job->wavSize, job->cues.Size());
    } else if (mayStart) {
        HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        EdgeSpeechResponse response(job->text);
        if (SUCCEEDED(com) && !job->bufferUntilComplete) {
            response.audioContext = job;
            response.audioReceived = PublishEdgePrefix;
        }
        auto result = EdgeSpeechSynthesizeOnline(job->text, job->edge->shortName, job->rate, job->cancel, response,
                                                 !job->lookahead);
        if (result.error == ERROR_SUCCESS && SUCCEEDED(com) && WaitForSingleObject(job->cancel, 0) != WAIT_OBJECT_0) {
            job->wav =
                DecodeSpeechMp3ToWave((const u8*)response.mp3.Get(), response.mp3.size(), job->cancel, &job->wavSize);
            logf("Edge speech: HTTP %lu, %d MP3 bytes, %d word boundaries, %lu WAV bytes\n", result.httpStatus,
                 response.mp3.Size(), response.words.Size(), job->wavSize);
            PublishEdgeWords(job, response);
            WAVEFORMATEX format{};
            const char* pcm = nullptr;
            DWORD pcmSize = 0;
            if (job->wav && WinTtsParseWav(job->wav, job->wavSize, &format, &pcm, &pcmSize) &&
                pcmSize >= job->earlyPcmBytes) {
                // Only dictionary clips opt into complete buffering. Keep this
                // voice-specific cutoff away from document reading and other voices.
                if (job->bufferUntilComplete && str::Eq(job->edge->shortName, "joyinside:40245") &&
                    format.wFormatTag == WAVE_FORMAT_PCM && format.wBitsPerSample == 16 && format.nChannels > 0 &&
                    format.nBlockAlign == format.nChannels * sizeof(short) && format.nSamplesPerSec <= 192000 &&
                    pcmSize <= INT_MAX) {
                    int frames = (int)(pcmSize / format.nBlockAlign);
                    int kept = TrimLookupFemaleSpeechTail((short*)const_cast<char*>(pcm), frames, format.nChannels,
                                                          (int)format.nSamplesPerSec);
                    logf("Lookup Joy female tail: trimmed %d frames at %lu Hz\n", frames - kept, format.nSamplesPerSec);
                    pcmSize = kept * format.nBlockAlign;
                }
                {
                    ScopedCritSec guard(&job->lock);
                    job->format = format;
                }
                AppendGeneratedPcm(job, pcm + job->earlyPcmBytes, pcmSize - job->earlyPcmBytes);
            }
        } else if (result.error == ERROR_NO_DATA && WaitForSingleObject(job->cancel, 0) != WAIT_OBJECT_0) {
            // The service finished the turn without audio: the chunk is only punctuation, or
            // in a script the voice cannot pronounce (English voices skip Chinese), as system voices do.
            // Play a short silence so that reading moves on to the next chunk.
            logf("Edge speech: %s produced no audio for %d text bytes\n", job->edge->shortName, str::Leni(job->text));
            WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 24000, 48000, 2, 16, 0};
            {
                ScopedCritSec guard(&job->lock);
                job->format = format;
            }
            static const char silence[24000 * 2 / 10]{};
            AppendGeneratedPcm(job, silence, sizeof(silence));
            StrBuilder pcm;
            pcm.Append(silence, sizeof(silence));
            job->wav = MakeOfflineWave(pcm, &job->wavSize);
        } else if (result.error != ERROR_CANCELLED) {
            logf("Edge speech: HTTP %lu, error %lu\n", result.httpStatus, result.error);
        }
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
    }
    DestroyTempAllocator();
    InterlockedExchange(&job->done, 1);
    if (job->hwnd && WaitForSingleObject(job->cancel, 0) != WAIT_OBJECT_0) {
        PostMessageW(job->hwnd, job->msg, 0, 0);
    }
    ReleaseSynthesisJob(job);
    return 0;
}

static SpeechSynthesisJob* NewSynthesisJob(const char* text, const OfflineVoice* offline,
                                           const EdgeReadAloudVoice* edge) {
    auto* job = new SpeechSynthesisJob();
    job->cancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    job->firstAudio = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    job->text = str::Dup(text);
    job->rate = gTtsSpeakingRate;
    job->offline = offline;
    if (offline) {
        job->format.wFormatTag = WAVE_FORMAT_PCM;
        job->format.nChannels = 1;
        job->format.nSamplesPerSec = 24000;
        job->format.wBitsPerSample = 16;
        job->format.nBlockAlign = 2;
        job->format.nAvgBytesPerSec = 48000;
    }
    job->edge = edge;
    job->hwnd = gTtsNotifyHwnd;
    job->msg = gTtsNotifyMsg;
    if (!job->cancel || !job->text || !job->firstAudio) {
        ReleaseSynthesisJob(job);
        return nullptr;
    }
    return job;
}

static bool StartSynthesisJob(SpeechSynthesisJob* job) {
    job->started = GetTickCount64();
    InterlockedIncrement(&job->refs);
    HANDLE thread = CreateThread(nullptr, 0, RunSynthesisJob, job, 0, nullptr);
    if (!thread) {
        ReleaseSynthesisJob(job);
        return false;
    }
    CloseHandle(thread);
    return true;
}

static char* HStringToUtf8Dup(HSTRING hs) {
    UINT32 len = 0;
    PCWSTR s = pWindowsGetStringRawBuffer(hs, &len);
    if (!s) {
        return nullptr;
    }
    return str::Dup(ToUtf8Temp(s, (size_t)len));
}

class WinTtsSynthCompletedHandler : public SynthAsyncHandler {
    LONG refCount = 1;

  public:
    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) {
            return E_POINTER;
        }
        if (riid == IID_IUnknown || riid == IID_IAgileObject || riid == __uuidof(SynthAsyncHandler)) {
            *ppv = static_cast<SynthAsyncHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&refCount); }

    STDMETHODIMP_(ULONG) Release() override {
        ULONG res = (ULONG)InterlockedDecrement(&refCount);
        if (0 == res) {
            delete this;
        }
        return res;
    }

    // can be called on a background thread; actual handling happens
    // on the UI thread in WinTtsProcessEvents()
    STDMETHODIMP Invoke(SynthAsyncOp*, AsyncStatus) override {
        TtsPostNotifyMsg();
        return S_OK;
    }
};

static void WinTtsCancelSynth() {
    if (!gWinSynthOp) {
        return;
    }

    IAsyncInfo* info = nullptr;
    if (SUCCEEDED(gWinSynthOp->QueryInterface(IID_PPV_ARGS(&info))) && info) {
        info->Cancel();
        info->Release();
    }
    gWinSynthOp->Release();
    gWinSynthOp = nullptr;
}

static void WinTtsStopPlayback() {
    if (gWinWaveOut) {
        waveOutReset(gWinWaveOut);
        if (gGeneratedPlayback) {
            ScopedCritSec guard(&gGeneratedPlayback->lock);
            for (auto* block : gGeneratedPlayback->blocks) {
                if (block->header.dwFlags & WHDR_PREPARED) {
                    waveOutUnprepareHeader(gWinWaveOut, &block->header, sizeof(block->header));
                }
            }
        }
        if (gWinWaveHdr.dwFlags & WHDR_PREPARED) {
            waveOutUnprepareHeader(gWinWaveOut, &gWinWaveHdr, sizeof(gWinWaveHdr));
        }
        if (gGeneratedPlayback && GeneratedPcmFormat(gGeneratedPlayback->format))
            ReturnGeneratedOutput(gWinWaveOut);
        else
            waveOutClose(gWinWaveOut);
        gWinWaveOut = nullptr;
    }
    gGeneratedPlayback = nullptr;

    gWinWaveHdr = {};
    free(gWinWavData);
    gWinWavData = nullptr;
    gWinAvgBytesPerSec = 0;
    gWinSamplesPerSec = 0;
    InterlockedExchange(&gWinWaveDone, 0);
}

static void WinTtsApplySpeakingRate();

static bool WinTtsInit() {
    if (gWinSynth) {
        return true;
    }
    if (gWinInitFailed) {
        return false;
    }
    gWinInitFailed = true;

    HMODULE combase = LoadLibraryW(L"combase.dll");
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (!combase || !shcore) {
        return false;
    }

    pRoInitialize = (Sig_RoInitialize)GetProcAddress(combase, "RoInitialize");
    pRoGetActivationFactory = (Sig_RoGetActivationFactory)GetProcAddress(combase, "RoGetActivationFactory");
    pWindowsCreateString = (Sig_WindowsCreateString)GetProcAddress(combase, "WindowsCreateString");
    pWindowsDeleteString = (Sig_WindowsDeleteString)GetProcAddress(combase, "WindowsDeleteString");
    pWindowsGetStringRawBuffer = (Sig_WindowsGetStringRawBuffer)GetProcAddress(combase, "WindowsGetStringRawBuffer");
    pCreateStreamOverRandomAccessStream =
        (Sig_CreateStreamOverRandomAccessStream)GetProcAddress(shcore, "CreateStreamOverRandomAccessStream");

    if (!pRoInitialize || !pRoGetActivationFactory || !pWindowsCreateString || !pWindowsDeleteString ||
        !pWindowsGetStringRawBuffer || !pCreateStreamOverRandomAccessStream) {
        return false;
    }

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr)) {
        gWinCoInitialized = true;
    } else if (hr != RPC_E_CHANGED_MODE) {
        return false;
    }
    // ok if it fails because COM is already initialized
    pRoInitialize(RO_INIT_SINGLETHREADED);

    const WCHAR* clsName = RuntimeClass_Windows_Media_SpeechSynthesis_SpeechSynthesizer;
    HSTRING cls = nullptr;
    hr = pWindowsCreateString(clsName, (UINT32)str::Len(clsName), &cls);
    if (FAILED(hr)) {
        return false;
    }

    IActivationFactory* factory = nullptr;
    hr = pRoGetActivationFactory(cls, IID_PPV_ARGS(&factory));
    pWindowsDeleteString(cls);
    if (FAILED(hr) || !factory) {
        return false;
    }

    factory->QueryInterface(IID_PPV_ARGS(&gWinVoicesStatic)); // optional

    IInspectable* inspectable = nullptr;
    hr = factory->ActivateInstance(&inspectable);
    factory->Release();
    if (FAILED(hr) || !inspectable) {
        return false;
    }

    hr = inspectable->QueryInterface(IID_PPV_ARGS(&gWinSynth));
    inspectable->Release();
    if (FAILED(hr) || !gWinSynth) {
        gWinSynth = nullptr;
        if (gWinVoicesStatic) {
            gWinVoicesStatic->Release();
            gWinVoicesStatic = nullptr;
        }
        return false;
    }

    // restricted environments (e.g. Windows Sandbox) have the synthesizer
    // but no voices installed; report failure so that we fall back to
    // SAPI, which might have voices of its own
    UINT32 nVoices = 0;
    if (gWinVoicesStatic) {
        __FIVectorView_1_Windows__CMedia__CSpeechSynthesis__CVoiceInformation* allVoices = nullptr;
        if (SUCCEEDED(gWinVoicesStatic->get_AllVoices(&allVoices)) && allVoices) {
            allVoices->get_Size(&nVoices);
            allVoices->Release();
        }
    }
    if (nVoices == 0) {
        log("WinTtsInit: no voices installed\n");
        gWinSynth->Release();
        gWinSynth = nullptr;
        if (gWinVoicesStatic) {
            gWinVoicesStatic->Release();
            gWinVoicesStatic = nullptr;
        }
        return false;
    }

    // ask for word boundary metadata in the synthesized stream so that we
    // know where we are when stopping (best effort, needs Windows 10 1703+)
    WMSS::ISpeechSynthesizer2* synth2 = nullptr;
    if (SUCCEEDED(gWinSynth->QueryInterface(IID_PPV_ARGS(&synth2))) && synth2) {
        WMSS::ISpeechSynthesizerOptions* options = nullptr;
        if (SUCCEEDED(synth2->get_Options(&options)) && options) {
            options->put_IncludeWordBoundaryMetadata(true);
            options->put_IncludeSentenceBoundaryMetadata(false);
            options->Release();
        }
        synth2->Release();
    }

    WinTtsApplySpeakingRate();
    gWinInitFailed = false;
    return true;
}

static void WinTtsApplySpeakingRate() {
    if (!gWinSynth) {
        return;
    }

    float rate = gTtsSpeakingRate;
    if (rate <= 0) {
        rate = 1.0f;
    }

    WMSS::ISpeechSynthesizer2* synth2 = nullptr;
    if (SUCCEEDED(gWinSynth->QueryInterface(IID_PPV_ARGS(&synth2))) && synth2) {
        WMSS::ISpeechSynthesizerOptions* options = nullptr;
        if (SUCCEEDED(synth2->get_Options(&options)) && options) {
            WMSS::ISpeechSynthesizerOptions2* options2 = nullptr;
            if (SUCCEEDED(options->QueryInterface(IID_PPV_ARGS(&options2))) && options2) {
                options2->put_SpeakingRate(rate);
                options2->Release();
            }
            options->Release();
        }
        synth2->Release();
    }
}

static void WinTtsRelease() {
    WinTtsCancelSynth();
    WinTtsStopPlayback();
    gWinCues.Reset();

    if (gWinVoicesStatic) {
        gWinVoicesStatic->Release();
        gWinVoicesStatic = nullptr;
    }
    if (gWinSynth) {
        gWinSynth->Release();
        gWinSynth = nullptr;
    }
    if (gWinCoInitialized) {
        CoUninitialize();
        gWinCoInitialized = false;
    }
}

static void WinTtsGetVoices(Vec<TtsVoiceInfo>& voices) {
    if (!WinTtsInit() || !gWinVoicesStatic) {
        return;
    }

    __FIVectorView_1_Windows__CMedia__CSpeechSynthesis__CVoiceInformation* allVoices = nullptr;
    HRESULT hr = gWinVoicesStatic->get_AllVoices(&allVoices);
    if (FAILED(hr) || !allVoices) {
        return;
    }

    UINT32 n = 0;
    allVoices->get_Size(&n);

    for (UINT32 i = 0; i < n; i++) {
        WMSS::IVoiceInformation* vi = nullptr;
        if (FAILED(allVoices->GetAt(i, &vi)) || !vi) {
            continue;
        }

        HSTRING id = nullptr;
        HSTRING name = nullptr;
        HSTRING lang = nullptr;
        vi->get_Id(&id);
        vi->get_DisplayName(&name);
        vi->get_Language(&lang);

        if (id && name) {
            TtsVoiceInfo info{};
            info.id = HStringToUtf8Dup(id);
            info.name = HStringToUtf8Dup(name);
            info.lang = lang ? HStringToUtf8Dup(lang) : nullptr;
            voices.Append(info);
        }

        if (id) {
            pWindowsDeleteString(id);
        }
        if (name) {
            pWindowsDeleteString(name);
        }
        if (lang) {
            pWindowsDeleteString(lang);
        }

        vi->Release();
    }

    allVoices->Release();
}

static bool WinTtsSetVoiceById(const char* voiceId) {
    if (!WinTtsInit() || !gWinVoicesStatic) {
        return false;
    }

    if (str::IsEmpty(voiceId)) {
        WMSS::IVoiceInformation* def = nullptr;
        if (FAILED(gWinVoicesStatic->get_DefaultVoice(&def)) || !def) {
            return false;
        }
        HRESULT hr = gWinSynth->put_Voice(def);
        def->Release();
        return SUCCEEDED(hr);
    }

    __FIVectorView_1_Windows__CMedia__CSpeechSynthesis__CVoiceInformation* allVoices = nullptr;
    if (FAILED(gWinVoicesStatic->get_AllVoices(&allVoices)) || !allVoices) {
        return false;
    }

    bool didSet = false;
    UINT32 n = 0;
    allVoices->get_Size(&n);

    for (UINT32 i = 0; i < n && !didSet; i++) {
        WMSS::IVoiceInformation* vi = nullptr;
        if (FAILED(allVoices->GetAt(i, &vi)) || !vi) {
            continue;
        }

        HSTRING id = nullptr;
        vi->get_Id(&id);
        if (id) {
            UINT32 len = 0;
            PCWSTR s = pWindowsGetStringRawBuffer(id, &len);
            if (s && str::EqI(ToUtf8Temp(s, (size_t)len), voiceId)) {
                didSet = SUCCEEDED(gWinSynth->put_Voice(vi));
            }
            pWindowsDeleteString(id);
        }
        vi->Release();
    }

    allVoices->Release();
    return didSet;
}

static bool WinTtsSpeakInternal(const WCHAR* textW, bool ssml) {
    if (!WinTtsInit()) {
        return false;
    }

    WinTtsCancelSynth();
    WinTtsStopPlayback();
    gWinCues.Reset();

    HSTRING text = nullptr;
    HRESULT hr = pWindowsCreateString(textW, (UINT32)str::Len(textW), &text);
    if (FAILED(hr)) {
        return false;
    }

    SynthAsyncOp* op = nullptr;
    if (ssml) {
        hr = gWinSynth->SynthesizeSsmlToStreamAsync(text, &op);
    } else {
        hr = gWinSynth->SynthesizeTextToStreamAsync(text, &op);
    }
    pWindowsDeleteString(text);
    if (FAILED(hr) || !op) {
        return false;
    }

    auto handler = new WinTtsSynthCompletedHandler();
    op->put_Completed(handler);
    handler->Release();

    gWinSynthOp = op;
    return true;
}

static bool WinTtsSpeak(const WCHAR* textW) {
    return WinTtsSpeakInternal(textW, false);
}

static bool WinTtsSpeakSsml(const WCHAR* ssmlW) {
    return WinTtsSpeakInternal(ssmlW, true);
}

// extract word boundary cues: where each word starts in the spoken text
// and when it starts playing
static void WinTtsExtractCues(WMSS::ISpeechSynthesisStream* stream) {
    gWinCues.Reset();

    WMC::ITimedMetadataTrackProvider* provider = nullptr;
    if (FAILED(stream->QueryInterface(IID_PPV_ARGS(&provider))) || !provider) {
        return;
    }

    __FIVectorView_1_Windows__CMedia__CCore__CTimedMetadataTrack* tracks = nullptr;
    HRESULT hr = provider->get_TimedMetadataTracks(&tracks);
    provider->Release();
    if (FAILED(hr) || !tracks) {
        return;
    }

    UINT32 nTracks = 0;
    tracks->get_Size(&nTracks);

    for (UINT32 i = 0; i < nTracks; i++) {
        WMC::ITimedMetadataTrack* track = nullptr;
        if (FAILED(tracks->GetAt(i, &track)) || !track) {
            continue;
        }

        __FIVectorView_1_Windows__CMedia__CCore__CIMediaCue* cues = nullptr;
        if (SUCCEEDED(track->get_Cues(&cues)) && cues) {
            UINT32 nCues = 0;
            cues->get_Size(&nCues);

            for (UINT32 j = 0; j < nCues; j++) {
                WMC::IMediaCue* cue = nullptr;
                if (FAILED(cues->GetAt(j, &cue)) || !cue) {
                    continue;
                }

                WMC::ISpeechCue* speechCue = nullptr;
                if (SUCCEEDED(cue->QueryInterface(IID_PPV_ARGS(&speechCue))) && speechCue) {
                    __FIReference_1_int* posRef = nullptr;
                    speechCue->get_StartPositionInInput(&posRef);
                    if (posRef) {
                        INT32 pos = 0;
                        posRef->get_Value(&pos);
                        posRef->Release();

                        ABI::Windows::Foundation::TimeSpan ts{};
                        cue->get_StartTime(&ts);

                        WinTtsCue wc;
                        wc.inputPos = (int)pos;
                        wc.timeMs = (int)(ts.Duration / 10000);
                        gWinCues.Append(wc);
                    }
                    speechCue->Release();
                }
                cue->Release();
            }
            cues->Release();
        }
        track->Release();
    }

    tracks->Release();

    // sort by time (insertion sort, the cues are mostly sorted already)
    for (int i = 1; i < gWinCues.Size(); i++) {
        WinTtsCue value = gWinCues[i];
        int j = i - 1;
        while (j >= 0 && gWinCues[j].timeMs > value.timeMs) {
            gWinCues[j + 1] = gWinCues[j];
            j--;
        }
        gWinCues[j + 1] = value;
    }
}

// reads the whole synthesized WAV file into gWinWavData
static bool WinTtsReadStreamBytes(WMSS::ISpeechSynthesisStream* stream) {
    IStream* istm = nullptr;
    HRESULT hr = pCreateStreamOverRandomAccessStream((IUnknown*)stream, IID_PPV_ARGS(&istm));
    if (FAILED(hr) || !istm) {
        return false;
    }

    bool ok = false;
    STATSTG st{};
    if (SUCCEEDED(istm->Stat(&st, STATFLAG_NONAME))) {
        constexpr ULONGLONG kMaxWavSize = 512 * 1024 * 1024;
        ULONGLONG size = st.cbSize.QuadPart;
        if (size > 0 && size < kMaxWavSize) {
            char* buf = (char*)malloc((size_t)size);
            if (buf) {
                LARGE_INTEGER zero{};
                istm->Seek(zero, STREAM_SEEK_SET, nullptr);

                size_t total = 0;
                while (total < (size_t)size) {
                    ULONG read = 0;
                    hr = istm->Read(buf + total, (ULONG)((size_t)size - total), &read);
                    if (FAILED(hr) || read == 0) {
                        break;
                    }
                    total += read;
                }

                if (total == (size_t)size) {
                    gWinWavData = buf;
                    gWinWaveHdr.dwBufferLength = (DWORD)size; // temporarily holds the file size
                    ok = true;
                } else {
                    free(buf);
                }
            }
        }
    }

    istm->Release();
    return ok;
}

static DWORD WavGetU32(const char* d) {
    DWORD res;
    memcpy(&res, d, 4);
    return res;
}

// finds "fmt " and "data" chunks in a RIFF WAVE file
static bool WinTtsParseWav(const char* d, size_t n, WAVEFORMATEX* wfx, const char** dataOut, DWORD* dataSizeOut) {
    if (n < 12 + 8 || !str::EqN(d, "RIFF", 4) || !str::EqN(d + 8, "WAVE", 4)) {
        return false;
    }

    bool haveFmt = false;
    const char* data = nullptr;
    DWORD dataSize = 0;

    size_t off = 12;
    while (off + 8 <= n) {
        const char* chunkId = d + off;
        DWORD chunkSize = WavGetU32(d + off + 4);
        off += 8;
        if (chunkSize > n - off) {
            break;
        }

        if (str::EqN(chunkId, "fmt ", 4) && chunkSize >= 16) {
            size_t toCopy = (size_t)chunkSize;
            if (toCopy > sizeof(WAVEFORMATEX)) {
                toCopy = sizeof(WAVEFORMATEX);
            }
            *wfx = {};
            memcpy(wfx, d + off, toCopy);
            wfx->cbSize = 0;
            haveFmt = true;
        } else if (str::EqN(chunkId, "data", 4)) {
            data = d + off;
            dataSize = chunkSize;
        }

        off += chunkSize + (chunkSize & 1); // chunks are word-aligned
    }

    if (!haveFmt || !data || dataSize == 0) {
        return false;
    }

    *dataOut = data;
    *dataSizeOut = dataSize;
    return true;
}

static void CALLBACK WinTtsWaveOutCb(HWAVEOUT, UINT msg, DWORD_PTR, DWORD_PTR, DWORD_PTR) {
    if (msg != WOM_DONE) {
        return;
    }
    InterlockedExchange(&gWinWaveDone, 1);
    TtsPostNotifyMsg();
}

static SRWLOCK gPreparedOutputLock = SRWLOCK_INIT;
static HWAVEOUT gPreparedOutput = nullptr;
static UINT gPreparedOutputDevice = WAVE_MAPPER;
static UINT gActiveOutputDevice = WAVE_MAPPER;
static MMRESULT gPreparedOutputError = MMSYSERR_NOERROR;
static bool gPreparingOutput = false, gOutputPreparationUnsupported = false, gOutputClosing = false;
static ULONG gOutputEpoch = 0;
static HANDLE gOutputIdleTimer = nullptr;
static ULONGLONG gOutputIdleSince = 0;

static void CALLBACK CloseIdleGeneratedOutput(void*, BOOLEAN) {
    HWAVEOUT output = nullptr;
    AcquireSRWLockExclusive(&gPreparedOutputLock);
    if (gPreparedOutput && GetTickCount64() - gOutputIdleSince >= 30000) {
        output = gPreparedOutput;
        gPreparedOutput = nullptr;
    }
    ReleaseSRWLockExclusive(&gPreparedOutputLock);
    if (output) waveOutClose(output);
}

static bool GeneratedPcmFormat(const WAVEFORMATEX& format) {
    return format.wFormatTag == WAVE_FORMAT_PCM && format.nChannels == 1 && format.nSamplesPerSec == 24000 &&
           format.wBitsPerSample == 16 && format.nBlockAlign == 2;
}

static MMRESULT PreferredWaveDevice(UINT& device) {
    DWORD flags = 0;
    return waveOutMessage((HWAVEOUT)(UINT_PTR)WAVE_MAPPER, DRVM_MAPPER_PREFERRED_GET, (DWORD_PTR)&device,
                          (DWORD_PTR)&flags);
}

static DWORD WINAPI PrepareGeneratedOutput(void* context) {
    ULONG epoch = (ULONG)(UINT_PTR)context;
    HWAVEOUT output = nullptr;
    UINT preferred = WAVE_MAPPER, actual = WAVE_MAPPER;
    MMRESULT result = PreferredWaveDevice(preferred);
    // Device identity is optional. Drivers that cannot report it use the
    // existing open-on-demand path rather than failing otherwise valid audio.
    bool unsupported = result != MMSYSERR_NOERROR;
    ULONGLONG started = GetTickCount64();
    if (result == MMSYSERR_NOERROR) {
        WAVEFORMATEX format{WAVE_FORMAT_PCM, 1, 24000, 48000, 2, 16, 0};
        result = waveOutOpen(&output, WAVE_MAPPER, &format, (DWORD_PTR)WinTtsWaveOutCb, 0, CALLBACK_FUNCTION);
        if (result == MMSYSERR_NOERROR) result = waveOutGetID(output, &actual);
    }
    logf("TTS: audio device prepared after %llu ms, result %u, preferred %u, handle device %u\n",
         GetTickCount64() - started, result, preferred, actual);
    AcquireSRWLockExclusive(&gPreparedOutputLock);
    if (epoch == gOutputEpoch && !gOutputClosing) {
        gOutputPreparationUnsupported = unsupported;
        gPreparedOutputError = result;
        if (result == MMSYSERR_NOERROR && !gPreparedOutput) {
            gPreparedOutput = output;
            gPreparedOutputDevice = preferred;
            gOutputIdleSince = GetTickCount64();
            output = nullptr;
        }
    }
    gPreparingOutput = false;
    ReleaseSRWLockExclusive(&gPreparedOutputLock);
    if (output) waveOutClose(output);
    TtsPostNotifyMsg();
    return 0;
}

void TtsPrepareGeneratedPlayback() {
    if (gWinWaveOut) return;
    AcquireSRWLockExclusive(&gPreparedOutputLock);
    if (gPreparingOutput || gPreparedOutput || gOutputPreparationUnsupported) {
        ReleaseSRWLockExclusive(&gPreparedOutputLock);
        return;
    }
    gOutputClosing = false;
    if (!gOutputIdleTimer)
        CreateTimerQueueTimer(&gOutputIdleTimer, nullptr, CloseIdleGeneratedOutput, nullptr, 30000, 10000,
                              WT_EXECUTEDEFAULT);
    gPreparingOutput = true;
    gPreparedOutputError = MMSYSERR_NOERROR;
    ULONG epoch = gOutputEpoch;
    ReleaseSRWLockExclusive(&gPreparedOutputLock);
    HANDLE worker = CreateThread(nullptr, 0, PrepareGeneratedOutput, (void*)(UINT_PTR)epoch, 0, nullptr);
    if (worker)
        CloseHandle(worker);
    else {
        MMRESULT error = GetLastError();
        AcquireSRWLockExclusive(&gPreparedOutputLock);
        gPreparingOutput = false;
        gPreparedOutputError = error ? error : MMSYSERR_ERROR;
        ReleaseSRWLockExclusive(&gPreparedOutputLock);
        TtsPostNotifyMsg();
    }
}

static MMRESULT TakePreparedOutput(HWAVEOUT& output, bool& waiting, bool& fallback) {
    AcquireSRWLockExclusive(&gPreparedOutputLock);
    output = gPreparedOutput;
    UINT device = gPreparedOutputDevice;
    gPreparedOutput = nullptr;
    waiting = gPreparingOutput;
    fallback = gOutputPreparationUnsupported;
    MMRESULT error = gPreparedOutputError;
    ReleaseSRWLockExclusive(&gPreparedOutputLock);
    if (output) {
        UINT preferred = WAVE_MAPPER, actual = WAVE_MAPPER;
        if (PreferredWaveDevice(preferred) == MMSYSERR_NOERROR && waveOutGetID(output, &actual) == MMSYSERR_NOERROR &&
            preferred == device) {
            gActiveOutputDevice = device;
            waiting = false;
            return MMSYSERR_NOERROR;
        }
        waveOutClose(output);
        output = nullptr;
        error = MMSYSERR_NOERROR;
    }
    if (!waiting && !fallback && error == MMSYSERR_NOERROR) {
        TtsPrepareGeneratedPlayback();
        waiting = true;
    }
    return error;
}

static void ReturnGeneratedOutput(HWAVEOUT output) {
    UINT device = WAVE_MAPPER;
    if (waveOutGetID(output, &device) != MMSYSERR_NOERROR) {
        waveOutClose(output);
        return;
    }
    AcquireSRWLockExclusive(&gPreparedOutputLock);
    if (!gOutputClosing && !gPreparedOutput && !gOutputPreparationUnsupported) {
        gPreparedOutput = output;
        gPreparedOutputDevice = gActiveOutputDevice;
        gOutputIdleSince = GetTickCount64();
        gPreparedOutputError = MMSYSERR_NOERROR;
        output = nullptr;
    }
    ReleaseSRWLockExclusive(&gPreparedOutputLock);
    if (output) waveOutClose(output);
}

static void ReleasePreparedOutput() {
    AcquireSRWLockExclusive(&gPreparedOutputLock);
    ++gOutputEpoch;
    gOutputClosing = true;
    HWAVEOUT output = gPreparedOutput;
    gPreparedOutput = nullptr;
    HANDLE timer = gOutputIdleTimer;
    gOutputIdleTimer = nullptr;
    ReleaseSRWLockExclusive(&gPreparedOutputLock);
    if (timer) DeleteTimerQueueTimer(nullptr, timer, nullptr);
    if (output) waveOutClose(output);
}

static void ApplyTtsWaveVolume() {
    if (!gWinWaveOut) {
        return;
    }
    float v = gTtsVolume;
    if (v < 0.f) {
        v = 0.f;
    }
    if (v > 1.f) {
        v = 1.f;
    }
    DWORD sample = (DWORD)(v * 65535.f + 0.5f);
    if (sample > 0xFFFF) {
        sample = 0xFFFF;
    }
    waveOutSetVolume(gWinWaveOut, sample | (sample << 16));
}

static bool WinTtsStartPlayback() {
    DWORD wavSize = gWinWaveHdr.dwBufferLength;
    gWinWaveHdr = {};

    WAVEFORMATEX wfx{};
    const char* data = nullptr;
    DWORD dataSize = 0;
    if (!WinTtsParseWav(gWinWavData, wavSize, &wfx, &data, &dataSize)) {
        logf("WinTtsStartPlayback: failed to parse WAV, size: %d\n", (int)wavSize);
        return false;
    }

    MMRESULT res = waveOutOpen(&gWinWaveOut, WAVE_MAPPER, &wfx, (DWORD_PTR)WinTtsWaveOutCb, 0, CALLBACK_FUNCTION);
    if (res != MMSYSERR_NOERROR) {
        logf("WinTtsStartPlayback: waveOutOpen() failed: %d, format tag: %d\n", (int)res, (int)wfx.wFormatTag);
        gWinWaveOut = nullptr;
        return false;
    }
    ApplyTtsWaveVolume();

    gWinAvgBytesPerSec = wfx.nAvgBytesPerSec;
    gWinSamplesPerSec = wfx.nSamplesPerSec;

    gWinWaveHdr.lpData = (LPSTR)data;
    gWinWaveHdr.dwBufferLength = dataSize;
    if (waveOutPrepareHeader(gWinWaveOut, &gWinWaveHdr, sizeof(gWinWaveHdr)) != MMSYSERR_NOERROR ||
        waveOutWrite(gWinWaveOut, &gWinWaveHdr, sizeof(gWinWaveHdr)) != MMSYSERR_NOERROR) {
        log("WinTtsStartPlayback: waveOutPrepareHeader() or waveOutWrite() failed\n");
        WinTtsStopPlayback();
        return false;
    }

    logf("WinTtsStartPlayback: playing %d bytes, %d Hz, %d word cues\n", (int)dataSize, (int)wfx.nSamplesPerSec,
         gWinCues.Size());
    return true;
}

static void WinTtsProcessEvents() {
    if (gSynthesisJob) {
        auto* job = gSynthesisJob;
        InterlockedExchange(&job->audioMessagePosted, 0);
        bool failed = InterlockedCompareExchange(&job->streamFailed, 0, 0) != 0;
        bool finished = false;
        bool useSapi = false;
        {
            ScopedCritSec guard(&job->lock);
            bool done = InterlockedCompareExchange(&job->done, 0, 0) != 0;
            if (!gWinWaveOut && !job->blocks.IsEmpty()) {
                ULONGLONG opening = GetTickCount64();
                bool waiting = false, fallback = !GeneratedPcmFormat(job->format);
                MMRESULT result = fallback ? MMSYSERR_NOERROR : TakePreparedOutput(gWinWaveOut, waiting, fallback);
                if (waiting) return;
                if (fallback)
                    result = waveOutOpen(&gWinWaveOut, WAVE_MAPPER, &job->format, (DWORD_PTR)WinTtsWaveOutCb, 0,
                                         CALLBACK_FUNCTION);
                logf("TTS: audio device opened after %llu ms\n", GetTickCount64() - opening);
                failed = result != MMSYSERR_NOERROR;
                if (!failed) {
                    ApplyTtsWaveVolume();
                    gGeneratedPlayback = job;
                    gWinAvgBytesPerSec = job->format.nAvgBytesPerSec;
                    gWinSamplesPerSec = job->format.nSamplesPerSec;
                    logf("%s speech: first audio submitted after %llu ms, %d text bytes\n",
                         job->edge ? "Edge" : "Offline", GetTickCount64() - job->playRequested, str::Leni(job->text));
                }
            }
            gWinCues.Reset();
            for (const auto& cue : job->cues) {
                gWinCues.Append(cue);
            }
            if (gWinWaveOut && !failed) {
                for (; job->submitted < job->blocks.Size(); job->submitted++) {
                    auto* block = job->blocks[job->submitted];
                    if (waveOutPrepareHeader(gWinWaveOut, &block->header, sizeof(block->header)) != MMSYSERR_NOERROR ||
                        waveOutWrite(gWinWaveOut, &block->header, sizeof(block->header)) != MMSYSERR_NOERROR) {
                        failed = true;
                        break;
                    }
                }
            }
            useSapi = done && FAILED(job->offlineInitError);
            finished = done;
            if (finished) {
                for (auto* block : job->blocks) {
                    if (!(block->header.dwFlags & WHDR_DONE)) {
                        finished = false;
                        break;
                    }
                }
                failed = failed || job->blocks.IsEmpty() || !job->wav;
            }
        }
        if (useSapi) {
            CancelSynthesisJob(gNextSynthesisJob);
            gSynthesisJob = nullptr;
            gTtsActive = gTtsSpokenText && SapiSpeak(gTtsSpokenText, false, true);
            gTtsActiveBackend = gTtsActive ? TtsBackend::Sapi : TtsBackend::Unknown;
            gSynthesisFailure = !gTtsActive;
            ReleaseSynthesisJob(job);
            return;
        }
        if (failed || finished) {
            WinTtsStopPlayback();
            gSynthesisJob = nullptr;
            if (failed) {
                SetEvent(job->cancel);
                CancelSynthesisJob(gNextSynthesisJob);
                gSynthesisFailure = true;
            } else {
                gTtsChunkFinished = true;
            }
            gTtsActive = false;
            ReleaseSynthesisJob(job);
        }
        return;
    }
    // a pending synthesis finished: start playing the result
    if (gWinSynthOp) {
        IAsyncInfo* info = nullptr;
        if (FAILED(gWinSynthOp->QueryInterface(IID_PPV_ARGS(&info))) || !info) {
            return;
        }

        AsyncStatus status = AsyncStatus::Started;
        info->get_Status(&status);
        info->Release();

        if (status == AsyncStatus::Started) {
            return; // still synthesizing
        }

        SynthAsyncOp* op = gWinSynthOp;
        gWinSynthOp = nullptr;

        bool ok = false;
        if (status == AsyncStatus::Completed) {
            WMSS::ISpeechSynthesisStream* stream = nullptr;
            HRESULT hr = op->GetResults(&stream);
            if (SUCCEEDED(hr) && stream) {
                WinTtsExtractCues(stream);
                bool didRead = WinTtsReadStreamBytes(stream);
                if (!didRead) {
                    log("WinTtsProcessEvents: failed to read synthesized stream\n");
                }
                ok = didRead && WinTtsStartPlayback();
                stream->Release();
            } else {
                logf("WinTtsProcessEvents: GetResults() failed: 0x%x\n", (int)hr);
            }
        } else {
            logf("WinTtsProcessEvents: synthesis failed, status: %d\n", (int)status);
        }
        op->Release();

        if (!ok) {
            WinTtsStopPlayback();
            gTtsActive = false;
            gTtsChunkFinished = true;
        }
        return;
    }

    // playback finished
    if (InterlockedCompareExchange(&gWinWaveDone, 0, 1) == 1) {
        if (gWinWaveOut) {
            WinTtsStopPlayback();
            gTtsActive = false;
            gTtsChunkFinished = true;
        }
    }
}

// position (in WCHARs) in the spoken text of the word being played;
// -1 if playback has not started yet (still synthesizing)
static int WinTtsLastWordPosWide() {
    if (!gWinWaveOut) {
        return -1;
    }
    if (gWinCues.Size() == 0) {
        return 0;
    }

    MMTIME mmt{};
    mmt.wType = TIME_MS;
    if (waveOutGetPosition(gWinWaveOut, &mmt, sizeof(mmt)) != MMSYSERR_NOERROR) {
        return 0;
    }

    DWORD ms;
    if (mmt.wType == TIME_MS) {
        ms = mmt.u.ms;
    } else if (mmt.wType == TIME_BYTES && gWinAvgBytesPerSec) {
        ms = (DWORD)((u64)mmt.u.cb * 1000 / gWinAvgBytesPerSec);
    } else if (mmt.wType == TIME_SAMPLES && gWinSamplesPerSec) {
        ms = (DWORD)((u64)mmt.u.sample * 1000 / gWinSamplesPerSec);
    } else {
        return 0;
    }

    int pos = 0;
    for (WinTtsCue& cue : gWinCues) {
        if (cue.timeMs > (int)ms) {
            break;
        }
        pos = cue.inputPos;
    }
    return pos;
}

static void WinTtsStop() {
    CancelSynthesisJobs();
    WinTtsCancelSynth();
    WinTtsStopPlayback();
}

//--- public interface, dispatches to one of the implementations

static bool TtsForceSapiDefault() {
    return !str::IsEmpty(GetEnvVariableTemp("SUMATRA_TTS_FORCE_SAPI"));
}

static TtsBackend TtsPreferredDefaultBackend() {
    if (TtsForceSapiDefault()) {
        return TtsBackend::Sapi;
    }
    if (WinTtsInit()) {
        return TtsBackend::WinRt;
    }
    return TtsBackend::Sapi;
}

static TtsBackend TtsBackendForSpeak() {
    if (gTtsConfiguredBackend != TtsBackend::Unknown) {
        return gTtsConfiguredBackend;
    }
    return TtsPreferredDefaultBackend();
}

// SAPI token ids are registry paths under ...\Speech\Voices\...; WinRT OneCore voices use Speech_OneCore.
static bool TtsVoiceIdIsSapi(const char* voiceId) {
    if (str::IsEmpty(voiceId) || str::FindI(voiceId, "Speech_OneCore")) {
        return false;
    }
    return str::StartsWithI(voiceId, "HKEY_") && str::FindI(voiceId, "\\Speech\\") != nullptr;
}

static char* TtsNormalizeLangKeyTemp(const char* lang) {
    if (str::IsEmpty(lang)) {
        return str::DupTemp("");
    }
    if (str::FindChar(lang, '-')) {
        return str::DupTemp(lang);
    }

    char* end = nullptr;
    unsigned long langId = strtoul(lang, &end, 16);
    if (end == lang || langId == 0) {
        return str::DupTemp(lang);
    }

    WCHAR localeName[LOCALE_NAME_MAX_LENGTH] = {};
    int len = LCIDToLocaleName((LCID)langId, localeName, dimof(localeName), 0);
    if (len <= 0) {
        return str::DupTemp(lang);
    }

    return str::DupTemp(ToUtf8Temp(localeName));
}

// "Microsoft Huihui Desktop" and "Microsoft Huihui" both map to "huihui".
static char* TtsNormalizeVoiceNameKeyTemp(const char* name) {
    if (str::IsEmpty(name)) {
        return str::DupTemp("");
    }

    AutoFreeStr lower(str::Dup(name));
    str::ToLowerInPlace(lower.Get());
    const char* p = lower.Get();
    if (str::StartsWith(p, "microsoft ")) {
        p += 10;
    }

    StrBuilder key;
    while (*p && *p != ' ' && *p != '(') {
        key.AppendChar(*p++);
    }
    return key.StealData();
}

// Natural, Neural, Online and Multilingual are distinct products; only plain mechanical
// voices (Desktop / legacy SAPI) collapse together when the base name matches.
static char* TtsVoiceVariantKeyTemp(const char* name) {
    if (str::IsEmpty(name)) {
        return str::DupTemp("mechanical");
    }
    if (str::ContainsI(name, "Multilingual")) {
        return str::DupTemp("multilingual");
    }
    if (str::ContainsI(name, "Online")) {
        return str::DupTemp("online");
    }
    if (str::ContainsI(name, "Natural") || str::ContainsI(name, "Neural")) {
        return str::DupTemp("natural");
    }
    return str::DupTemp("mechanical");
}

static TempStr TtsVoiceDedupKeyTemp(const TtsVoiceInfo& voice) {
    TempStr langKey = TtsNormalizeLangKeyTemp(voice.lang);
    TempStr nameKey = TtsNormalizeVoiceNameKeyTemp(voice.name);
    TempStr variantKey = TtsVoiceVariantKeyTemp(voice.name);
    // HD and ordinary versions of the same speaker have different delivery.
    // Keep both selectable, even when both are labelled Natural/Multilingual.
    bool isHd = str::ContainsI(voice.id ? voice.id : "", "TtsApplicationHD-") ||
                str::ContainsI(voice.name ? voice.name : "", " HD");
    return str::FormatTemp("%s|%s|%s|%s", langKey, nameKey, variantKey, isHd ? "hd" : "regular");
}

static int TtsVoiceDedupPriority(const TtsVoiceInfo& voice) {
    int score = 0;
    const char* name = voice.name ? voice.name : "";
    if (str::ContainsI(name, "Natural") || str::ContainsI(name, "Neural")) {
        score += 100;
    }
    if (str::ContainsI(name, "Multilingual")) {
        score += 80;
    }
    if (str::ContainsI(name, "Online")) {
        score += 60;
    }
    if (!str::ContainsI(name, "Desktop")) {
        score += 20;
    }
    // Prefer WinRT for mechanical duplicates like Huihui Desktop vs Huihui.
    if (str::EqI(TtsVoiceVariantKeyTemp(name), "mechanical") && !voice.isSapi) {
        score += 25;
    } else if (!voice.isSapi) {
        score += 10;
    }
    return score;
}

static void TtsFreeVoiceInfo(TtsVoiceInfo& voice) {
    free(voice.id);
    free(voice.name);
    free(voice.lang);
    voice = {};
}

static int TtsFindDuplicateVoice(const Vec<TtsVoiceInfo>& dest, const TtsVoiceInfo& voice) {
    TempStr key = TtsVoiceDedupKeyTemp(voice);
    for (int i = 0; i < dest.Size(); i++) {
        if (str::EqI(dest[i].id, voice.id)) {
            return i;
        }
        if (str::EqI(TtsVoiceDedupKeyTemp(dest[i]), key)) {
            return i;
        }
    }
    return -1;
}

static void TtsMergeVoices(Vec<TtsVoiceInfo>& dest, Vec<TtsVoiceInfo>& src) {
    for (int i = 0; i < src.Size(); i++) {
        TtsVoiceInfo voice = src[i];
        int idx = TtsFindDuplicateVoice(dest, voice);
        if (idx < 0) {
            dest.Append(voice);
            continue;
        }

        TtsVoiceInfo& existing = dest[idx];
        if (TtsVoiceDedupPriority(voice) > TtsVoiceDedupPriority(existing)) {
            TtsFreeVoiceInfo(existing);
            existing = voice;
        } else {
            TtsFreeVoiceInfo(voice);
        }
    }
}

void TtsSetNotifyWindow(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    gTtsNotifyHwnd = hwnd;
    gTtsNotifyMsg = msg;
    gTtsNotifyWParam = wp;
    gTtsNotifyLParam = lp;

    SapiSetNotify();
}

void TtsProcessEvents() {
    WinTtsProcessEvents();
    SapiProcessEvents();
}

static int TtsMapSpokenUtf8ToSource(int spokenUtf8) {
    if (spokenUtf8 < 0 || gTtsSpeakSourceMap.Size() == 0) {
        return spokenUtf8;
    }
    if (spokenUtf8 >= gTtsSpeakSourceMap.Size()) {
        spokenUtf8 = gTtsSpeakSourceMap.Size() - 1;
    }
    return gTtsSpeakSourceMap.At(spokenUtf8);
}

static void TtsPronunciationEnsureLoaded() {
    if (gTtsPronunciationLoadAttempted) {
        return;
    }
    gTtsPronunciationLoadAttempted = true;
    const char* kName = "tts-pronunciation.json";
    TempStr path = GetPathInExeDirTemp(kName);
    if (!file::Exists(path)) {
        path = GetPathInAppDataDirTemp(kName);
    }
    if (!file::Exists(path)) {
        return;
    }
    ByteSlice data = file::ReadFile(path);
    if (data.empty()) {
        return;
    }
    defer {
        data.Free();
    };
    // ReadFile zero-pads; safe as a C string for json::Parse.
    if (!TtsPronunciationLoadFromJson((const char*)data.data())) {
        logf("TtsPronunciation: failed to parse '%s'\n", path);
    } else {
        logf("TtsPronunciation: loaded %d entries from '%s'\n", TtsPronunciationEntryCount(), path);
    }
}

void TtsPronunciationReloadFromDisk() {
    gTtsPronunciationLoadAttempted = false;
    TtsPronunciationClear();
    TtsPronunciationEnsureLoaded();
}

static TempStr EscapeXmlTextTemp(const char* s) {
    if (str::IsEmpty(s)) {
        return str::DupTemp("");
    }
    if (!str::FindChar(s, '&') && !str::FindChar(s, '<') && !str::FindChar(s, '>') && !str::FindChar(s, '"')) {
        return str::DupTemp(s);
    }
    StrBuilder out;
    for (const char* p = s; *p; p++) {
        switch (*p) {
            case '&':
                out.Append("&amp;");
                break;
            case '<':
                out.Append("&lt;");
                break;
            case '>':
                out.Append("&gt;");
                break;
            case '"':
                out.Append("&quot;");
                break;
            default:
                out.AppendChar(*p);
                break;
        }
    }
    return str::DupTemp(out.CStr());
}

static TempStr BuildChinesePhonemeSsmlTemp(const char* text, const char* sapiPh) {
    TempStr esc = EscapeXmlTextTemp(text);
    // SSML 1.0 + sapi phoneme (WinRT SpeechSynthesis / SAPI Chinese voices).
    return str::FormatTemp(
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<speak version=\"1.0\" xmlns=\"http://www.w3.org/2001/10/synthesis\" xml:lang=\"zh-CN\">"
        "<phoneme alphabet=\"sapi\" ph=\"%s\">%s</phoneme>"
        "</speak>",
        sapiPh, esc);
}

static bool TtsSpeakSsmlUtf8(const char* ssml, const char* displayTextForPos) {
    if (str::IsEmpty(ssml)) {
        return false;
    }
    TempWStr ssmlW = ToWStrTemp(ssml);
    if (!ssmlW) {
        return false;
    }

    bool ok;
    TtsBackend backend = TtsBackendForSpeak();
    if (backend == TtsBackend::WinRt) {
        SapiStop();
        ok = WinTtsSpeakSsml(ssmlW);
    } else {
        WinTtsStop();
        ok = SapiSpeak(ssmlW, true);
    }
    if (!ok) {
        gTtsActiveBackend = TtsBackend::Unknown;
        gTtsSpeakSourceMap.Reset();
        return false;
    }

    gTtsActiveBackend = backend;
    gTtsSpeakSourceMap.Reset();
    // Position map unused for dictionary popup; keep display text for any callers.
    const char* posText = displayTextForPos ? displayTextForPos : ssml;
    str::Free(gTtsSpokenText);
    gTtsSpokenText = str::Dup(ToWStrTemp(posText));
    gTtsChunkFinished = false;
    gTtsActive = true;
    return true;
}

bool TtsSpeakUtf8WithChinesePinyin(const char* text, const char* pinyin) {
    if (str::IsEmpty(text)) {
        return false;
    }
    // Windows.Media.SpeechSynthesis accepts plain Chinese text for its
    // built-in voices, but several zh-CN voices reject the SAPI-specific
    // <phoneme alphabet="sapi"> extension asynchronously. The old code saw
    // the async request start successfully and never reached its fallback,
    // leaving dictionary pronunciation silent. Keep the selected WinRT voice
    // and speak the characters directly; SAPI keeps the pinyin control below.
    if (TtsBackendForSpeak() == TtsBackend::WinRt) {
        logf("TTS Chinese pinyin: WinRT voice uses plain-text fallback\n");
        return TtsSpeakUtf8(text);
    }
    char* ph = TtsPinyinToSapiPh(pinyin);
    if (!ph) {
        return TtsSpeakUtf8(text);
    }
    defer {
        str::Free(ph);
    };
    TempStr ssml = BuildChinesePhonemeSsmlTemp(text, ph);
    if (TtsSpeakSsmlUtf8(ssml, text)) {
        return true;
    }
    // Some voices reject phoneme SSML; fall back to plain characters.
    return TtsSpeakUtf8(text);
}

bool TtsSpeakUtf8(const char* text) {
    if (str::IsEmpty(text)) {
        return false;
    }
    CancelSynthesisJobs();

    TtsPronunciationEnsureLoaded();
    gTtsSpeakSourceMap.Reset();
    char* spokenOwned = TtsPronunciationApply(text, &gTtsSpeakSourceMap);
    defer {
        str::Free(spokenOwned);
    };
    const char* speakText = spokenOwned ? spokenOwned : text;

    TempWStr textW = ToWStrTemp(speakText);
    if (!textW) {
        return false;
    }

    bool ok;
    TtsBackend backend = TtsBackendForSpeak();
    // Ensure the other backend is idle before starting a new utterance.
    if (backend == TtsBackend::WinRt) {
        SapiStop();
        ok = WinTtsSpeak(textW);
    } else {
        WinTtsStop();
        ok = SapiSpeak(textW);
    }
    if (!ok) {
        gTtsActiveBackend = TtsBackend::Unknown;
        gTtsSpeakSourceMap.Reset();
        return false;
    }

    gTtsActiveBackend = backend;

    str::Free(gTtsSpokenText);
    gTtsSpokenText = str::Dup(textW);
    gTtsChunkFinished = false;
    gTtsActive = true;
    return true;
}

bool TtsQueueNextUtf8(const char* text) {
    if (str::IsEmpty(text) || gTtsActiveBackend != TtsBackend::Sapi || !gSapiStreamNum || gSapiQueuedStreamNum) {
        return false;
    }
    TtsPronunciationEnsureLoaded();
    Vec<int> sourceMap;
    char* rewritten = TtsPronunciationApply(text, &sourceMap);
    TempWStr textW = ToWStrTemp(rewritten ? rewritten : text);
    ULONG chunk = ++gSapiNextChunk;
    const char* voiceId = gTtsVoiceId ? gTtsVoiceId : "";
    bool ok = textW && gSapiWorker.Submit(gSapiGeneration, chunk, textW, ToWStrTemp(voiceId), SapiRate(), true);
    if (ok) {
        gSapiQueuedText = str::Dup(textW);
        gSapiQueuedStreamNum = chunk;
        gSapiQueuedVoice = str::Dup(voiceId);
        gSapiQueuedRate = SapiRate();
    }
    str::Free(rewritten);
    return ok;
}

bool TtsConsumeChunkFinished() {
    if (!gTtsChunkFinished) {
        return false;
    }
    gTtsChunkFinished = false;
    return true;
}

bool TtsIsSpeaking() {
    if (!gTtsActive) {
        return false;
    }

    if (gTtsActiveBackend == TtsBackend::WinRt) {
        if (gWinSynthOp || gWinWaveOut || gSynthesisJob) {
            return true;
        }
        gTtsActive = false;
        return false;
    }

    if (gTtsActiveBackend == TtsBackend::Sapi) {
        // SAPI: keep speaking until SPEI_END_INPUT_STREAM clears gTtsActive. Some voices (e.g. NaturalVoice
        // adapters) do not report SPRS_IS_SPEAKING reliably between word-boundary events.
        return gSapiStreamNum != 0;
    }

    gTtsActive = false;
    return false;
}

bool TtsSpeakGeneratedUtf8(const char* text, const OfflineVoice* offline, const EdgeReadAloudVoice* edge,
                           bool bufferUntilComplete) {
    if (str::IsEmpty(text) || (!offline && !edge)) {
        return false;
    }
    SpeechSynthesisJob* job = nullptr;
    // The queued block can finish while its predecessor is synthesizing or playing.
    if (gNextSynthesisJob && !gSynthesisJob && !gWinWaveOut &&
        gNextSynthesisJob->bufferUntilComplete == bufferUntilComplete && gNextSynthesisJob->rate == gTtsSpeakingRate &&
        gNextSynthesisJob->offline == offline && gNextSynthesisJob->edge == edge &&
        str::Eq(text, gNextSynthesisJob->text)) {
        bool ready = InterlockedCompareExchange(&gNextSynthesisJob->done, 0, 0) != 0;
        if (!ready || gNextSynthesisJob->wav || FAILED(gNextSynthesisJob->offlineInitError)) {
            job = gNextSynthesisJob;
            gNextSynthesisJob = nullptr;
            logf("%s speech: adopted next block, ready=%d\n", offline ? "Offline" : "Edge", (int)ready);
        }
    }
    TtsStop();
    TtsPrepareGeneratedPlayback();
    if (!job) {
        job = NewSynthesisJob(text, offline, edge);
        if (!job) {
            return false;
        }
        job->bufferUntilComplete = bufferUntilComplete;
        job->playRequested = GetTickCount64();
        if (!StartSynthesisJob(job)) {
            ReleaseSynthesisJob(job);
            return false;
        }
    }
    job->playRequested = GetTickCount64();
    gSynthesisJob = job;
    gWinCues.Reset();
    str::Free(gTtsSpokenText);
    gTtsSpokenText = ToWStr(text);
    gTtsActiveBackend = TtsBackend::WinRt;
    gTtsActive = true;
    // A prefetched block may already have posted its completion while the previous block played.
    TtsPostNotifyMsg();
    return true;
}

void TtsQueueNextGeneratedUtf8(const char* text) {
    if (gSynthesisJob && !gNextSynthesisJob && !str::IsEmpty(text)) {
        gNextSynthesisJob = NewSynthesisJob(text, gSynthesisJob->offline, gSynthesisJob->edge);
        if (gNextSynthesisJob) {
            gNextSynthesisJob->lookahead = true;
        }
        // Online lookahead needs its own round trip. Start it while the first
        // request connects and synthesizes, especially for short openings.
        if (gNextSynthesisJob && gSynthesisJob->offline && gSynthesisJob->firstAudio) {
            HANDLE process = GetCurrentProcess();
            DuplicateHandle(process, gSynthesisJob->firstAudio, process, &gNextSynthesisJob->predecessorAudio, 0, FALSE,
                            DUPLICATE_SAME_ACCESS);
        }
        if (gNextSynthesisJob && !StartSynthesisJob(gNextSynthesisJob)) {
            CancelSynthesisJob(gNextSynthesisJob);
        }
    }
}

bool TtsConsumeSynthesisFailure() {
    bool failed = gSynthesisFailure;
    gSynthesisFailure = false;
    return failed;
}

static int TtsWidePosToUtf8Offset(int wpos) {
    if (!gTtsSpokenText || wpos < 0) {
        return -1;
    }
    if (wpos == 0) {
        return 0;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, gTtsSpokenText, wpos, nullptr, 0, nullptr, nullptr);
    return n > 0 ? n : -1;
}

static int TtsGetSpokenPosWide() {
    if (gTtsActiveBackend == TtsBackend::WinRt) {
        return WinTtsLastWordPosWide();
    }
    if (gTtsActiveBackend == TtsBackend::Sapi) {
        return (int)gSapiLastWordPos;
    }
    return -1;
}

static int TtsGetNextWordStartWide(int wordStartWide) {
    if (wordStartWide < 0) {
        return -1;
    }

    if (gTtsActiveBackend == TtsBackend::WinRt) {
        for (WinTtsCue& cue : gWinCues) {
            if (cue.inputPos > wordStartWide) {
                return cue.inputPos;
            }
        }
        if (!gTtsSpokenText) {
            return -1;
        }
        int len = (int)wcslen(gTtsSpokenText);
        return len > wordStartWide ? len : wordStartWide;
    }

    if (gSapiWordEnd > wordStartWide) return gSapiWordEnd;
    for (ULONG pos : gSapiWordStarts) {
        if ((int)pos > wordStartWide) {
            return (int)pos;
        }
    }
    return -1;
}

int TtsGetSpokenPosUtf8() {
    int wpos = TtsGetSpokenPosWide();
    if (!gTtsSpokenText || wpos < 0) {
        return -1;
    }
    if (wpos == 0 && !gTtsActive) {
        return -1;
    }
    return TtsMapSpokenUtf8ToSource(TtsWidePosToUtf8Offset(wpos));
}

int TtsGetSpokenWordEndUtf8() {
    int wstart = TtsGetSpokenPosWide();
    if (!gTtsSpokenText || wstart < 0) {
        return -1;
    }
    if (wstart == 0 && !gTtsActive) {
        return -1;
    }

    int wend = TtsGetNextWordStartWide(wstart);
    if (wend <= wstart) {
        return -1;
    }
    return TtsMapSpokenUtf8ToSource(TtsWidePosToUtf8Offset(wend));
}

void TtsStop() {
    WinTtsStop();
    SapiStop();
    gTtsActive = false;
    gTtsChunkFinished = false;
    gSynthesisFailure = false;
    gSapiOfflineFallback = false;
    gOfflineFallbackNotice = false;
    gTtsActiveBackend = TtsBackend::Unknown;
    gTtsSpeakSourceMap.Reset();
}

Vec<TtsVoiceInfo> TtsGetVoices() {
    Vec<TtsVoiceInfo> voices;
    Vec<TtsVoiceInfo> sapiVoices;

    WinTtsGetVoices(voices);
    int nWinRt = voices.Size();
    SapiGetVoices(sapiVoices);
    int nSapi = sapiVoices.Size();
    TtsMergeVoices(voices, sapiVoices);
    logf("TtsGetVoices: %d WinRT, %d SAPI, %d total\n", nWinRt, nSapi, voices.Size());
    TtsSortVoicesByLanguage(voices);
    return voices;
}

bool TtsSetVoiceById(const char* voiceId) {
    TtsBackend backend = TtsBackend::Unknown;
    bool ok = false;

    if (str::IsEmpty(voiceId)) {
        backend = TtsPreferredDefaultBackend();
        if (backend == TtsBackend::WinRt) {
            ok = WinTtsSetVoiceById("");
        } else {
            ok = SapiInit() && SapiSetVoiceById("");
        }
        if (!ok) {
            backend = backend == TtsBackend::WinRt ? TtsBackend::Sapi : TtsBackend::WinRt;
            ok = backend == TtsBackend::WinRt ? WinTtsSetVoiceById("") : (SapiInit() && SapiSetVoiceById(""));
        }
    } else if (TtsVoiceIdIsSapi(voiceId)) {
        ok = SapiInit() && SapiSetVoiceById(voiceId);
        backend = TtsBackend::Sapi;
    } else {
        ok = WinTtsSetVoiceById(voiceId);
        backend = TtsBackend::WinRt;
        if (!ok) {
            ok = SapiInit() && SapiSetVoiceById(voiceId);
            backend = TtsBackend::Sapi;
        }
    }

    if (!ok) {
        return false;
    }

    if (!str::EqI(gTtsVoiceId ? gTtsVoiceId : "", voiceId ? voiceId : "") && (gSapiStreamNum || gSapiQueuedStreamNum))
        SapiStop();
    gTtsConfiguredBackend = backend;
    str::ReplaceWithCopy(&gTtsVoiceId, voiceId ? voiceId : "");
    return true;
}

const char* TtsGetVoiceId() {
    return gTtsVoiceId ? gTtsVoiceId : "";
}

bool TtsSetSpeakingRate(float rate) {
    if (rate <= 0) {
        rate = 1.0f;
    }
    bool changed = rate != gTtsSpeakingRate;
    gTtsSpeakingRate = rate;

    if (WinTtsInit()) {
        WinTtsApplySpeakingRate();
    }
    // Cached audio has its rate baked in. The caller restarts at its saved
    // position; immediately discard all old playback/preparation events.
    if (changed && (gSapiStreamNum || gSapiQueuedStreamNum)) SapiStop();
    return true;
}

float TtsGetSpeakingRate() {
    return gTtsSpeakingRate > 0 ? gTtsSpeakingRate : 1.0f;
}

void TtsSetVolume(float volume) {
    if (volume < 0.f) {
        volume = 0.f;
    }
    if (volume > 1.f) {
        volume = 1.f;
    }
    gTtsVolume = volume;
    ApplyTtsWaveVolume();
}

float TtsGetVolume() {
    return gTtsVolume;
}

void TtsFreeVoices(Vec<TtsVoiceInfo>& voices) {
    for (TtsVoiceInfo& voice : voices) {
        free(voice.id);
        free(voice.name);
        free(voice.lang);
    }
    voices.Reset();
}

void TtsRelease() {
    ReleasePreparedOutput();
    WinTtsRelease();
    SapiRelease();

    gTtsActive = false;
    gTtsConfiguredBackend = TtsBackend::Unknown;
    gTtsActiveBackend = TtsBackend::Unknown;
    str::FreePtr(&gTtsSpokenText);

    free(gTtsVoiceId);
    gTtsVoiceId = nullptr;
}
