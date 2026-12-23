#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#include <atomic>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../bridge/core_api.h"
#include "edge_tts.h"
#include "tts_mac.h"

static MacTtsEventFn gEventFn = nullptr;
static std::atomic<int> gState{CORE_TTS_IDLE};
static int gGeneration = 0;
static BOOL gUsingEdge = NO;
static AVSpeechSynthesizer* gSynth = nullptr;
static AVSpeechUtterance* gUtterance = nullptr;
static AVAudioPlayer* gEdgePlayer = nullptr;
static NSTimer* gEdgeTimer = nullptr;
static NSString* gCurrentText = nil;
static NSString* gCurrentVoice = nil;
static float gCurrentRate = 1.f;

static void EmitTtsState(int state, int edge) {
    gState.store(state);
    if (gEventFn) {
        gEventFn(1, state, edge);
    }
}

static void EmitTtsRange(int byteStart, int byteLength) {
    if (gEventFn) {
        gEventFn(2, byteStart, byteLength);
    }
}

static void ClearEdgePlayback(void);

@interface TtsDelegate : NSObject <AVSpeechSynthesizerDelegate>
- (void)edgeTick:(NSTimer*)timer;
- (void)fallbackToSystem:(int)generation;
@end

static TtsDelegate* gDelegate = nil;

static void EnsureSynth(void) {
    if (!gSynth) {
        gSynth = [[AVSpeechSynthesizer alloc] init];
        gDelegate = [[TtsDelegate alloc] init];
        gSynth.delegate = gDelegate;
    }
}

static void ClearEdgePlayback(void) {
    if (gEdgeTimer) {
        [gEdgeTimer invalidate];
        [gEdgeTimer release];
        gEdgeTimer = nullptr;
    }
    if (gEdgePlayer) {
        [gEdgePlayer stop];
        [gEdgePlayer release];
        gEdgePlayer = nullptr;
    }
}

@implementation TtsDelegate

- (void)edgeTick:(NSTimer*)timer {
    if (!gEdgePlayer) {
        ClearEdgePlayback();
        return;
    }
    double duration = gEdgePlayer.duration;
    if (duration <= 0.0) {
        return;
    }
    double ratio = gEdgePlayer.currentTime / duration;
    if (ratio < 0.0) ratio = 0.0;
    if (ratio > 1.0) ratio = 1.0;
    NSUInteger total = gCurrentText ? [gCurrentText lengthOfBytesUsingEncoding:NSUTF8StringEncoding] : 0;
    EmitTtsRange((int)(ratio * (double)total), 0);
    if (gEdgePlayer.currentTime >= duration - 0.04) {
        ClearEdgePlayback();
        EmitTtsState(CORE_TTS_COMPLETED, 1);
    }
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synth didStartSpeechUtterance:(AVSpeechUtterance*)utterance {
    if (gUsingEdge) return;
    EmitTtsState(CORE_TTS_SPEAKING, 0);
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synth
    willSpeakRangeOfSpeechString:(NSRange)characterRange
                       utterance:(AVSpeechUtterance*)utterance {
    if (gUsingEdge) return;
    NSString* s = utterance.speechString;
    if (!s || characterRange.location > s.length) return;
    NSRange prefixRange = NSMakeRange(0, characterRange.location);
    NSRange safeRange =
        NSMakeRange(characterRange.location, MIN(characterRange.length, s.length - characterRange.location));
    NSUInteger byteStart = [[s substringWithRange:prefixRange] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    NSUInteger byteLen = [[s substringWithRange:safeRange] lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    EmitTtsRange((int)byteStart, (int)byteLen);
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synth didFinishSpeechUtterance:(AVSpeechUtterance*)utterance {
    if (gUsingEdge) return;
    EmitTtsState(CORE_TTS_COMPLETED, 0);
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synth didCancelSpeechUtterance:(AVSpeechUtterance*)utterance {
    if (gUsingEdge) return;
    if (gState.load() != CORE_TTS_IDLE) {
        EmitTtsState(CORE_TTS_IDLE, 0);
    }
}

- (void)fallbackToSystem:(int)generation {
    if (generation != gGeneration || gState.load() == CORE_TTS_IDLE) {
        return;
    }
    fprintf(stderr, "tts: system fallback voice=%s\n", gCurrentVoice ? gCurrentVoice.UTF8String : "");
    gUsingEdge = NO;
    ClearEdgePlayback();
    EnsureSynth();
    if (gUtterance) {
        [gUtterance release];
        gUtterance = nullptr;
    }
    gUtterance = [[AVSpeechUtterance speechUtteranceWithString:gCurrentText ? gCurrentText : @""] retain];
    AVSpeechSynthesisVoice* voice = nil;
    if (gCurrentVoice && gCurrentVoice.length > 0) {
        voice = [AVSpeechSynthesisVoice voiceWithIdentifier:gCurrentVoice];
    }
    if (!voice) {
        voice = [AVSpeechSynthesisVoice voiceWithLanguage:@"zh-CN"];
    }
    gUtterance.voice = voice;
    float rate = AVSpeechUtteranceDefaultSpeechRate * gCurrentRate;
    if (rate < AVSpeechUtteranceMinimumSpeechRate) rate = AVSpeechUtteranceMinimumSpeechRate;
    if (rate > AVSpeechUtteranceMaximumSpeechRate) rate = AVSpeechUtteranceMaximumSpeechRate;
    gUtterance.rate = rate;
    [gSynth speakUtterance:gUtterance];
}

@end

static void EdgeCallback(void* ctx, int event, const void* data, size_t len) {
    int generation = (int)(intptr_t)ctx;
    dispatch_async(dispatch_get_main_queue(), ^{
      if (generation != gGeneration) {
          return;
      }
      if (event == 1 && data && len > 0) {
          ClearEdgePlayback();
          NSData* audio = [NSData dataWithBytes:data length:len];
          NSError* err = nil;
          gEdgePlayer = [[AVAudioPlayer alloc] initWithData:audio error:&err];
          if (!gEdgePlayer) {
              [gDelegate fallbackToSystem:generation];
              return;
          }
          gEdgePlayer.enableRate = YES;
          float rate = gCurrentRate;
          if (rate < 0.5f) rate = 0.5f;
          if (rate > 2.0f) rate = 2.0f;
          gEdgePlayer.rate = rate;
          [gEdgePlayer prepareToPlay];
          [gEdgePlayer play];
          gUsingEdge = YES;
          EmitTtsState(CORE_TTS_SPEAKING, 1);
          gEdgeTimer = [[NSTimer scheduledTimerWithTimeInterval:0.1
                                                         target:gDelegate
                                                       selector:@selector(edgeTick:)
                                                       userInfo:nil
                                                        repeats:YES] retain];
          return;
      }
      if (event == 2) {
          [gDelegate fallbackToSystem:generation];
      }
    });
}

static void StartEdgePlayback(int generation) {
    NSString* voice = gCurrentVoice ? gCurrentVoice : @"";
    if (voice.length == 0 || [[voice lowercaseString] rangeOfString:@"neural"].location == NSNotFound) {
        voice = @"zh-CN-XiaoxiaoNeural";
    }
    gUsingEdge = YES;
    fprintf(stderr, "tts: edge start voice=%s\n", voice.UTF8String);
    if (!MacEdgeTtsStart(gCurrentText ? gCurrentText.UTF8String : "", voice.UTF8String, gCurrentRate, EdgeCallback,
                         (void*)(intptr_t)generation)) {
        fprintf(stderr, "tts: edge start rejected, falling back to system\n");
        [gDelegate fallbackToSystem:generation];
    }
}

void MacTtsSetEventHandler(MacTtsEventFn fn) {
    gEventFn = fn;
}

int MacTtsStart(const char* text, const char* voice, float rate, int preferEdge) {
    if (!text || !text[0]) {
        return 0;
    }
    NSString* nsText = [NSString stringWithUTF8String:text];
    NSString* nsVoice = voice && voice[0] ? [NSString stringWithUTF8String:voice] : @"";
    dispatch_async(dispatch_get_main_queue(), ^{
      gGeneration++;
      int generation = gGeneration;
      MacEdgeTtsCancel();
      ClearEdgePlayback();
      EnsureSynth();
      [gSynth stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
      if (gUtterance) {
          [gUtterance release];
          gUtterance = nullptr;
      }
      if (gCurrentText) {
          [gCurrentText release];
          gCurrentText = nil;
      }
      if (gCurrentVoice) {
          [gCurrentVoice release];
          gCurrentVoice = nil;
      }
      gCurrentText = [nsText retain];
      gCurrentVoice = [nsVoice retain];
      gCurrentRate = rate > 0.f ? rate : 1.f;
      const char* noEdge = getenv("SUMATRA_TTS_NO_EDGE");
      if (preferEdge && (!noEdge || noEdge[0] == '0')) {
          StartEdgePlayback(generation);
      } else {
          [gDelegate fallbackToSystem:generation];
      }
    });
    return 0;
}

int MacTtsPause(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (gUsingEdge && gEdgePlayer && gEdgePlayer.playing) {
          [gEdgePlayer pause];
          if (gEdgeTimer) {
              [gEdgeTimer setFireDate:[NSDate distantFuture]];
          }
          EmitTtsState(CORE_TTS_PAUSED, 1);
          return;
      }
      if (gSynth && gSynth.isSpeaking) {
          [gSynth pauseSpeakingAtBoundary:AVSpeechBoundaryImmediate];
          EmitTtsState(CORE_TTS_PAUSED, 0);
      }
    });
    return 0;
}

int MacTtsResume(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (gUsingEdge && gEdgePlayer && !gEdgePlayer.playing) {
          [gEdgePlayer play];
          if (gEdgeTimer) {
              [gEdgeTimer setFireDate:[NSDate date]];
          }
          EmitTtsState(CORE_TTS_SPEAKING, 1);
          return;
      }
      if (gSynth && gSynth.isPaused) {
          [gSynth continueSpeaking];
          EmitTtsState(CORE_TTS_SPEAKING, 0);
      }
    });
    return 0;
}

int MacTtsStop(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
      gGeneration++;
      gUsingEdge = NO;
      MacEdgeTtsCancel();
      ClearEdgePlayback();
      if (gSynth) {
          [gSynth stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
      }
      EmitTtsState(CORE_TTS_IDLE, 0);
    });
    return 0;
}

int MacTtsState(void) {
    return gState.load();
}

char* MacTtsVoicesJson(void) {
    @autoreleasepool {
        NSArray<AVSpeechSynthesisVoice*>* voices = [AVSpeechSynthesisVoice speechVoices];
        NSMutableArray* arr = [NSMutableArray array];
        for (AVSpeechSynthesisVoice* v in voices) {
            NSDictionary* item = @{
                @"id" : v.identifier,
                @"name" : v.name,
                @"language" : v.language,
            };
            [arr addObject:item];
        }
        NSError* err = nil;
        NSData* data = [NSJSONSerialization dataWithJSONObject:arr options:0 error:&err];
        if (!data) {
            return strdup("[]");
        }
        char* out = (char*)malloc(data.length + 1);
        if (!out) {
            return nullptr;
        }
        memcpy(out, data.bytes, data.length);
        out[data.length] = 0;
        return out;
    }
}
