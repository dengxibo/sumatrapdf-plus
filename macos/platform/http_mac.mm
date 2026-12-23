#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>
#include <stdlib.h>
#include <string.h>

#include "http_mac.h"

@interface MacHttpTask : NSObject {
  @public
    dispatch_semaphore_t sem_;
    NSURLSession* session_;
    NSData* data_;
    NSInteger status_;
    NSString* error_;
    NSString* destPath_;
    BOOL shouldWrite_;
}
@end

@implementation MacHttpTask

- (instancetype)init {
    self = [super init];
    if (self) {
        sem_ = dispatch_semaphore_create(0);
        status_ = 0;
        shouldWrite_ = NO;
    }
    return self;
}

- (void)dealloc {
    dispatch_release(sem_);
    [session_ release];
    [data_ release];
    [error_ release];
    [destPath_ release];
    [super dealloc];
}

- (void)handleData:(NSData*)data response:(NSURLResponse*)response error:(NSError*)error {
    NSInteger code = 0;
    if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
        code = [(NSHTTPURLResponse*)response statusCode];
    }
    status_ = code;
    if (error) {
        error_ = [error.localizedDescription copy];
    } else if (shouldWrite_) {
        if (code >= 200 && code < 300 && destPath_.length > 0 && data) {
            if (![data writeToFile:destPath_ atomically:YES]) {
                error_ = [@"failed to write downloaded file" copy];
            }
        } else if (code < 200 || code >= 300) {
            error_ = [[NSString stringWithFormat:@"HTTP %ld", (long)code] retain];
        }
    } else {
        data_ = [data retain];
    }
    dispatch_semaphore_signal(sem_);
}

@end

static void SetError(MacHttpResult* out, const char* message) {
    out->error = strdup(message && message[0] ? message : "http request failed");
}

static int WaitTask(MacHttpTask* task, int timeoutMs, MacHttpResult* out) {
    long waitSeconds = (timeoutMs > 0 ? timeoutMs : 15000) / 1000 + 5;
    dispatch_time_t deadline = dispatch_time(DISPATCH_TIME_NOW, (int64_t)waitSeconds * NSEC_PER_SEC);
    if (dispatch_semaphore_wait(task->sem_, deadline) != 0) {
        [task->session_ invalidateAndCancel];
        SetError(out, "http request timed out");
        return 1;
    }
    if (task->error_) {
        SetError(out, task->error_.UTF8String);
        return 1;
    }
    out->status = (int)task->status_;
    if (task->data_) {
        out->bodyLen = task->data_.length;
        out->body = (char*)malloc(out->bodyLen + 1);
        if (!out->body) {
            SetError(out, "out of memory");
            return 1;
        }
        memcpy(out->body, task->data_.bytes, out->bodyLen);
        out->body[out->bodyLen] = 0;
    } else {
        out->body = strdup("");
        out->bodyLen = 0;
    }
    return 0;
}

int MacHttpRequest(const char* urlString, const char* method, const char* headersJson, const char* body, int timeoutMs,
                   MacHttpResult* out) {
    memset(out, 0, sizeof(*out));
    @autoreleasepool {
        if (!urlString || !urlString[0]) {
            SetError(out, "empty url");
            return 1;
        }
        NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:urlString]];
        if (!url) {
            SetError(out, "invalid url");
            return 1;
        }
        NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:url];
        int timeout = timeoutMs > 0 ? timeoutMs : 15000;
        request.timeoutInterval = (double)timeout / 1000.0;
        if (method && method[0]) {
            request.HTTPMethod = [NSString stringWithUTF8String:method];
        }
        if (headersJson && headersJson[0]) {
            NSData* hdata = [NSData dataWithBytes:headersJson length:strlen(headersJson)];
            id obj = [NSJSONSerialization JSONObjectWithData:hdata options:0 error:nil];
            if ([obj isKindOfClass:[NSDictionary class]]) {
                NSDictionary* headers = (NSDictionary*)obj;
                for (id key in headers) {
                    if (![key isKindOfClass:[NSString class]]) continue;
                    id value = headers[key];
                    if ([value isKindOfClass:[NSString class]]) {
                        [request setValue:(NSString*)value forHTTPHeaderField:(NSString*)key];
                    }
                }
            }
        }
        if (body) {
            request.HTTPBody = [NSData dataWithBytes:body length:strlen(body)];
        }
        NSURLSessionConfiguration* config = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        config.timeoutIntervalForRequest = (double)timeout / 1000.0;
        config.timeoutIntervalForResource = (double)timeout / 1000.0 + 10.0;
        MacHttpTask* task = [[MacHttpTask alloc] init];
        task->session_ = [[NSURLSession sessionWithConfiguration:config] retain];
        NSURLSessionDataTask* dataTask =
            [task->session_ dataTaskWithRequest:request
                              completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                                [task handleData:data response:response error:error];
                              }];
        [dataTask resume];
        int rc = WaitTask(task, timeout, out);
        [task->session_ finishTasksAndInvalidate];
        [task release];
        return rc;
    }
}

int MacHttpDownload(const char* urlString, const char* destPath, int timeoutMs, MacHttpResult* out) {
    memset(out, 0, sizeof(*out));
    @autoreleasepool {
        if (!urlString || !urlString[0] || !destPath || !destPath[0]) {
            SetError(out, "invalid download arguments");
            return 1;
        }
        NSURL* url = [NSURL URLWithString:[NSString stringWithUTF8String:urlString]];
        if (!url) {
            SetError(out, "invalid url");
            return 1;
        }
        NSURLRequest* request = [NSURLRequest requestWithURL:url];
        int timeout = timeoutMs > 0 ? timeoutMs : 30000;
        NSURLSessionConfiguration* config = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        config.timeoutIntervalForRequest = (double)timeout / 1000.0;
        config.timeoutIntervalForResource = (double)timeout / 1000.0 + 30.0;
        MacHttpTask* task = [[MacHttpTask alloc] init];
        task->session_ = [[NSURLSession sessionWithConfiguration:config] retain];
        task->destPath_ = [[NSString stringWithUTF8String:destPath] retain];
        task->shouldWrite_ = YES;
        NSURLSessionDataTask* dataTask =
            [task->session_ dataTaskWithRequest:request
                              completionHandler:^(NSData* data, NSURLResponse* response, NSError* error) {
                                [task handleData:data response:response error:error];
                              }];
        [dataTask resume];
        int rc = WaitTask(task, timeout, out);
        [task->session_ finishTasksAndInvalidate];
        [task release];
        return rc;
    }
}

void MacHttpResultFree(MacHttpResult* result) {
    if (!result) return;
    free(result->body);
    free(result->error);
    memset(result, 0, sizeof(*result));
}
