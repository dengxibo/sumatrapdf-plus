#import <Cocoa/Cocoa.h>
#include <stdlib.h>
#include <string.h>

extern "C" char* MacPickFiles(const char* extensionsCsv, int allowMultiple) {
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        [panel setCanChooseFiles:YES];
        [panel setCanChooseDirectories:NO];
        [panel setAllowsMultipleSelection:allowMultiple ? YES : NO];
        [panel setTitle:@"打开文件"];
        [panel setMessage:@"选择要阅读的文档"];
        if (extensionsCsv && extensionsCsv[0]) {
            NSMutableArray* types = [NSMutableArray array];
            NSString* list = [NSString stringWithUTF8String:extensionsCsv];
            for (NSString* ext in [list componentsSeparatedByString:@","]) {
                NSString* trimmed =
                    [ext stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
                if (trimmed.length > 0) {
                    [types addObject:trimmed];
                }
            }
            if (types.count > 0) {
                [panel setAllowedFileTypes:types];
            }
        }
        if ([panel runModal] != NSModalResponseOK) {
            return nullptr;
        }
        NSMutableString* out = [NSMutableString string];
        for (NSURL* url in [panel URLs]) {
            const char* p = url.path.UTF8String;
            if (!p) {
                continue;
            }
            if (out.length > 0) {
                [out appendString:@"\n"];
            }
            [out appendString:[NSString stringWithUTF8String:p]];
        }
        const char* joined = out.UTF8String;
        if (!joined) {
            return nullptr;
        }
        return strdup(joined);
    }
}

extern "C" void MacFreeString(char* s) {
    free(s);
}
