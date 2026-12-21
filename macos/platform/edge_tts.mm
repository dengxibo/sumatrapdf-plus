#import <Foundation/Foundation.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "coretext_shim.h"
#include "edge_tts.h"

static const char* kTrustedToken = "6A5AA1D4EAFF4E9FB37E23D68491D6F4";

static NSString* EdgeUuid(void) {
    return [[NSUUID UUID].UUIDString lowercaseString];
}

static NSString* EdgeTimestamp(void) {
    NSDateFormatter* fmt = [[[NSDateFormatter alloc] init] autorelease];
    fmt.locale = [[[NSLocale alloc] initWithLocaleIdentifier:@"en_US_POSIX"] autorelease];
    fmt.dateFormat = @"EEE MMM dd yyyy HH:mm:ss 'GMT+0000 (Coordinated Universal Time)'";
    fmt.timeZone = [NSTimeZone timeZoneWithAbbreviation:@"GMT"];
    return [fmt stringFromDate:[NSDate date]];
}

static NSString* EdgeGecToken(void) {
    long long unixSeconds = (long long)time(nullptr);
    long long ticks = (unixSeconds + 11644473600LL) * 10000000LL;
    const long long fiveMinutes = 300LL * 10000000LL;
    ticks -= ticks % fiveMinutes;
    char input[160];
    snprintf(input, sizeof(input), "%lld%s", ticks, kTrustedToken);
    unsigned char digest[32];
    MacShimSHA256((const uint8_t*)input, strlen(input), digest);
    char hex[65];
    for (int i = 0; i < 32; i++) {
        snprintf(hex + i * 2, 3, "%02X", digest[i]);
    }
    return [NSString stringWithUTF8String:hex];
}

static NSString* EdgeEscapeXml(NSString* text) {
    NSMutableString* out = [NSMutableString stringWithCapacity:text.length + 16];
    for (NSUInteger i = 0; i < text.length; i++) {
        unichar c = [text characterAtIndex:i];
        switch (c) {
            case '&':
                [out appendString:@"&amp;"];
                break;
            case '<':
                [out appendString:@"&lt;"];
                break;
            case '>':
                [out appendString:@"&gt;"];
                break;
            case '"':
                [out appendString:@"&quot;"];
                break;
            default:
                [out appendFormat:@"%C", c];
                break;
        }
    }
    return out;
}

static NSString* EdgeBuildSsml(NSString* text, NSString* voice, float rate) {
    int percent = (int)lroundf((rate - 1.f) * 100.f);
    if (percent < -50) percent = -50;
    if (percent > 200) percent = 200;
    if (voice.length == 0) voice = @"zh-CN-XiaoxiaoNeural";
    return [NSString
        stringWithFormat:@"<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='zh-CN'><voice "
                         @"name='%@'><prosody pitch='+0Hz' rate='%+d%%' volume='+0%%'>%@</prosody></voice></speak>",
                         voice, percent, EdgeEscapeXml(text)];
}

@interface EdgeTtsClient : NSObject <NSURLSessionWebSocketDelegate> {
    NSURLSession* session_;
    NSURLSessionWebSocketTask* task_;
    NSMutableData* audio_;
    MacEdgeTtsCallback cb_;
    void* ctx_;
    BOOL done_;
}
- (instancetype)initWithCallback:(MacEdgeTtsCallback)cb ctx:(void*)ctx;
- (void)startText:(NSString*)text voice:(NSString*)voice rate:(float)rate;
- (void)timeoutIfPending;
- (void)cancel;
@end

static EdgeTtsClient* gClient = nil;

@implementation EdgeTtsClient

- (instancetype)initWithCallback:(MacEdgeTtsCallback)cb ctx:(void*)ctx {
    self = [super init];
    if (self) {
        cb_ = cb;
        ctx_ = ctx;
        audio_ = [[NSMutableData alloc] init];
        done_ = NO;
    }
    return self;
}

- (void)cleanup {
    if (task_) {
        [task_ cancel];
        [task_ release];
        task_ = nil;
    }
    if (session_) {
        [session_ invalidateAndCancel];
        [session_ release];
        session_ = nil;
    }
}

- (void)failWith:(NSString*)message {
    if (done_) return;
    done_ = YES;
    [self cleanup];
    if (cb_) {
        const char* utf = message.length > 0 ? message.UTF8String : "edge tts failed";
        cb_(ctx_, 2, utf, strlen(utf));
    }
}

- (void)complete {
    if (done_) return;
    done_ = YES;
    [self cleanup];
    if (cb_) {
        cb_(ctx_, 1, audio_.bytes, audio_.length);
    }
}

- (void)timeoutIfPending {
    if (!done_) {
        [self failWith:@"edge tts timeout"];
    }
}

- (void)cancel {
    if (done_) return;
    done_ = YES;
    [self cleanup];
}

- (void)receiveNext {
    if (done_ || !task_) return;
    EdgeTtsClient* blockSelf = self;
    [task_ receiveMessageWithCompletionHandler:^(NSURLSessionWebSocketMessage* message, NSError* error) {
      if (error) {
          [blockSelf failWith:error.localizedDescription];
          return;
      }
      if (message.type == NSURLSessionWebSocketMessageTypeString) {
          if (message.string && [message.string containsString:@"Path:turn.end"]) {
              [blockSelf complete];
              return;
          }
      } else if (message.data) {
          NSData* data = message.data;
          if (data.length >= 2) {
              const uint8_t* bytes = (const uint8_t*)data.bytes;
              NSUInteger headerLen = ((NSUInteger)bytes[0] << 8) | bytes[1];
              if (data.length >= 2 + headerLen) {
                  NSData* header = [data subdataWithRange:NSMakeRange(2, headerLen)];
                  NSString* headerText = [[[NSString alloc] initWithData:header
                                                                encoding:NSUTF8StringEncoding] autorelease];
                  if (headerText && [headerText containsString:@"Path:audio"]) {
                      [blockSelf->audio_
                          appendData:[data subdataWithRange:NSMakeRange(2 + headerLen, data.length - 2 - headerLen)]];
                  }
              }
          }
      }
      if (!blockSelf->done_) {
          [blockSelf receiveNext];
      }
    }];
}

- (void)startText:(NSString*)text voice:(NSString*)voice rate:(float)rate {
    NSString* connectionId = EdgeUuid();
    NSString* urlString = [NSString
        stringWithFormat:@"wss://speech.platform.bing.com/consumer/speech/synthesize/readaloud/edge/"
                         @"v1?TrustedClientToken=%@&ConnectionId=%@&Sec-MS-GEC=%@&Sec-MS-GEC-Version=1-130.0.2849.68",
                         [NSString stringWithUTF8String:kTrustedToken], connectionId, EdgeGecToken()];
    NSURL* url = [NSURL URLWithString:urlString];
    if (!url) {
        [self failWith:@"invalid edge tts url"];
        return;
    }
    NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
    request.timeoutInterval = 12;
    [request setValue:@"chrome-extension://jdiccldimpdaibmpdkjnbmckianbfold" forHTTPHeaderField:@"Origin"];
    [request setValue:@"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) "
                      @"Chrome/130.0.0.0 Safari/537.36 Edg/130.0.0.0"
        forHTTPHeaderField:@"User-Agent"];
    [request setValue:@"no-cache" forHTTPHeaderField:@"Pragma"];
    [request setValue:@"no-cache" forHTTPHeaderField:@"Cache-Control"];
    NSURLSessionConfiguration* config = [NSURLSessionConfiguration ephemeralSessionConfiguration];
    config.timeoutIntervalForRequest = 12;
    config.timeoutIntervalForResource = 30;
    session_ = [[NSURLSession sessionWithConfiguration:config delegate:self delegateQueue:nil] retain];
    task_ = [[session_ webSocketTaskWithURL:url] retain];
    [task_ resume];

    NSString* timestamp = EdgeTimestamp();
    NSString* configJson =
        @"{\"context\":{\"synthesis\":{\"audio\":{\"metadataoptions\":{\"sentenceBoundaryEnabled\":\"false\","
        @"\"wordBoundaryEnabled\":\"false\"},\"outputFormat\":\"audio-24khz-48kbitrate-mono-mp3\"}}}}";
    NSString* configMessage =
        [NSString stringWithFormat:
                      @"X-Timestamp:%@\r\nContent-Type:application/json; charset=utf-8\r\nPath:speech.config\r\n\r\n%@",
                      timestamp, configJson];
    EdgeTtsClient* blockSelf = self;
    [task_ sendMessage:[[[NSURLSessionWebSocketMessage alloc] initWithString:configMessage] autorelease]
        completionHandler:^(NSError* error) {
          if (error) {
              [blockSelf failWith:error.localizedDescription];
              return;
          }
          NSString* requestId = EdgeUuid();
          NSString* ssml = EdgeBuildSsml(text, voice, rate);
          NSString* header = [NSString
              stringWithFormat:
                  @"X-RequestId:%@\r\nContent-Type:application/ssml+xml\r\nX-Timestamp:%@Z\r\nPath:ssml\r\n\r\n",
                  requestId, timestamp];
          NSMutableData* payload = [NSMutableData data];
          [payload appendData:[header dataUsingEncoding:NSUTF8StringEncoding]];
          [payload appendData:[ssml dataUsingEncoding:NSUTF8StringEncoding]];
          NSURLSessionWebSocketMessage* message = [[NSURLSessionWebSocketMessage alloc] initWithData:payload];
          [blockSelf->task_ sendMessage:message
                      completionHandler:^(NSError* sendError) {
                        [message release];
                        if (sendError) {
                            [blockSelf failWith:sendError.localizedDescription];
                            return;
                        }
                        [blockSelf receiveNext];
                      }];
        }];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(12 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
      [self timeoutIfPending];
    });
}

@end

bool MacEdgeTtsStart(const char* text, const char* voice, float rate, MacEdgeTtsCallback cb, void* ctx) {
    @autoreleasepool {
        if (!text || !text[0]) {
            return false;
        }
        if (gClient) {
            [gClient cancel];
            [gClient release];
            gClient = nil;
        }
        NSString* nsText = [NSString stringWithUTF8String:text];
        NSString* nsVoice = voice && voice[0] ? [NSString stringWithUTF8String:voice] : @"zh-CN-XiaoxiaoNeural";
        gClient = [[EdgeTtsClient alloc] initWithCallback:cb ctx:ctx];
        [gClient startText:nsText voice:nsVoice rate:rate];
        return true;
    }
}

void MacEdgeTtsCancel(void) {
    @autoreleasepool {
        if (gClient) {
            [gClient cancel];
            [gClient release];
            gClient = nil;
        }
    }
}
