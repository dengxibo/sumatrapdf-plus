#import <AVFoundation/AVFoundation.h>
#import <Foundation/Foundation.h>
#include <atomic>
#include <stdlib.h>

#include "media_overlay_mac.h"

static MacMediaEventFn gMediaEventFn = nullptr;
static std::atomic<int> gMediaState{0};
static AVAudioPlayer* gMediaPlayer = nullptr;
static NSTimer* gMediaTimer = nullptr;
static int gClipEndMs = 0;

@interface MediaTimerTarget : NSObject
- (void)tick:(NSTimer*)timer;
@end

static MediaTimerTarget* gTimerTarget = nil;

static void EmitMediaState(int state) {
    gMediaState.store(state);
    if (gMediaEventFn) {
        gMediaEventFn(1, state);
    }
}

static void StopTimer(void) {
    if (gMediaTimer) {
        [gMediaTimer invalidate];
        [gMediaTimer release];
        gMediaTimer = nullptr;
    }
}

@implementation MediaTimerTarget

- (void)tick:(NSTimer*)timer {
    if (!gMediaPlayer) {
        StopTimer();
        return;
    }
    int posMs = (int)(gMediaPlayer.currentTime * 1000.0);
    if (gMediaEventFn) {
        gMediaEventFn(2, posMs);
    }
    if (gClipEndMs > 0 && posMs >= gClipEndMs - 30) {
        [gMediaPlayer pause];
        StopTimer();
        EmitMediaState(3);
        return;
    }
    if (!gMediaPlayer.playing) {
        StopTimer();
        EmitMediaState(3);
    }
}

@end

void MacMediaSetEventHandler(MacMediaEventFn fn) {
    gMediaEventFn = fn;
}

int MacMediaPlay(const char* audioFilePath, int clipBeginMs, int clipEndMs, float rate) {
    if (!audioFilePath || !audioFilePath[0]) {
        return 1;
    }
    NSString* path = [NSString stringWithUTF8String:audioFilePath];
    dispatch_async(dispatch_get_main_queue(), ^{
      StopTimer();
      if (gMediaPlayer) {
          [gMediaPlayer stop];
          [gMediaPlayer release];
          gMediaPlayer = nullptr;
      }
      NSURL* url = [NSURL fileURLWithPath:path];
      NSError* err = nil;
      gMediaPlayer = [[AVAudioPlayer alloc] initWithContentsOfURL:url error:&err];
      if (!gMediaPlayer) {
          EmitMediaState(4);
          return;
      }
      gClipEndMs = clipEndMs;
      gMediaPlayer.enableRate = YES;
      float playRate = rate > 0.f ? rate : 1.f;
      if (playRate < 0.5f) playRate = 0.5f;
      if (playRate > 2.0f) playRate = 2.0f;
      gMediaPlayer.rate = playRate;
      if (clipBeginMs > 0) {
          gMediaPlayer.currentTime = (double)clipBeginMs / 1000.0;
      }
      [gMediaPlayer prepareToPlay];
      [gMediaPlayer play];
      if (!gTimerTarget) {
          gTimerTarget = [[MediaTimerTarget alloc] init];
      }
      gMediaTimer = [[NSTimer scheduledTimerWithTimeInterval:0.1
                                                      target:gTimerTarget
                                                    selector:@selector(tick:)
                                                    userInfo:nil
                                                     repeats:YES] retain];
      EmitMediaState(1);
    });
    return 0;
}

int MacMediaPause(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (gMediaPlayer && gMediaPlayer.playing) {
          [gMediaPlayer pause];
          if (gMediaTimer) {
              [gMediaTimer setFireDate:[NSDate distantFuture]];
          }
          EmitMediaState(2);
      }
    });
    return 0;
}

int MacMediaResume(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
      if (gMediaPlayer && !gMediaPlayer.playing) {
          [gMediaPlayer play];
          if (gMediaTimer) {
              [gMediaTimer setFireDate:[NSDate date]];
          }
          EmitMediaState(1);
      }
    });
    return 0;
}

int MacMediaStop(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
      StopTimer();
      if (gMediaPlayer) {
          [gMediaPlayer stop];
          [gMediaPlayer release];
          gMediaPlayer = nullptr;
      }
      EmitMediaState(0);
    });
    return 0;
}

int MacMediaState(void) {
    return gMediaState.load();
}
