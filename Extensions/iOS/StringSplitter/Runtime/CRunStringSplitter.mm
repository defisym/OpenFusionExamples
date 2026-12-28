#import "CRunStringSplitter.h"
#import "CRun.h"
#import "CFile.h"
#import "CCreateObjectInfo.h"
#import "CRunApp.h"
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CValue.h"
#import <objc/runtime.h>
#import "../../Helpers/StringListRef.h"
#include "../../Files/FusionFiles.h"
#include "../../../StringSplitter/Events.h"

namespace {
using State = std::shared_ptr<splitter::Events>;

std::wstring wide(NSString* str) {
    if (!str.length) return {};
    std::vector<unichar> units(str.length);
    [str getCharacters:units.data() range:NSMakeRange(0, units.size())];
    return std::wstring(units.begin(), units.end());
}

NSString* stringValue(std::wstring_view str) {
    if (str.empty()) return @"";
    std::vector<unichar> units(str.begin(), str.end());
    return [NSString stringWithCharacters:units.data() length:units.size()];
}
struct Stopped {};
}

@interface OFESplitCache : NSObject {
@public
    std::shared_ptr<GlobalData> data;
}
@end
@implementation OFESplitCache
@end

@interface CRunStringSplitter () <OFEStringListRef>
@end
@implementation CRunStringSplitter

- (int)getNumberOfConditions { return 6; }
- (int)handleRunObject { return 0; }
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    static char cacheKey, generationKey;
    try {
        auto app = rh->rhApp;
        auto cache = (OFESplitCache*)objc_getAssociatedObject(app, &cacheKey);
        if (!cache || objc_getAssociatedObject(app, &generationKey) != app->tempGValue) {
            cache = [[[OFESplitCache alloc] init] autorelease];
            cache->data = std::make_shared<GlobalData>();
            objc_setAssociatedObject(app, &generationKey, app->tempGValue, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
            objc_setAssociatedObject(app, &cacheKey, cache, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        splitterState = new State(std::make_shared<splitter::Events>(cache->data));
        return YES;
    } catch (...) { return NO; }
}
- (void)destroyRunObject:(BOOL)fast {
    delete static_cast<State*>(splitterState);
    splitterState = nullptr;
}

- (NSArray<NSString*>*)ofeStrings {
    if (!splitterState) return nil;
    try {
        auto list = [NSMutableArray array];
        for (const auto& match : (*static_cast<State*>(splitterState))->matches())
            [list addObject:stringValue(match)];
        return list;
    } catch (...) { return nil; }
}

- (BOOL)condition:(int)n withCndExtension:(CCndExtension*)c {
    try {
        auto value = wide([c getParamExpString:rh withNum:0]);
        auto pattern = n == 3 || n == 4 ? wide([c getParamExpString:rh withNum:1]) : L"";
        return splitterState && (*static_cast<State*>(splitterState))->condition(n, value, pattern);
    } catch (...) { return NO; }
}
- (void)action:(int)n withActExtension:(CActExtension*)a {
    if (!splitterState) return;
    const auto state = *static_cast<State*>(splitterState);
    try {
        int count = 0, number = 0;
        switch (n) {
        case 1: {
            NSString* path = [[[a getParamFilename2:rh withNum:0] copy] autorelease];
            auto key = wide([a getParamExpString:rh withNum:1]);
            bool unicode = [a getParamExpression:rh withNum:2] != 0;
            NSData* bytes = ofe::apple::read(rh->rhApp, path, nullptr);
            if (bytes.length)
                state->file(std::string_view(static_cast<const char*>(bytes.bytes), bytes.length), key, unicode);
            return;
        }
        case 0: case 3: case 12: break;
        case 4: case 5: case 17: case 21: number = [a getParamExpression:rh withNum:0]; break;
        case 6: count = 5; break;
        case 15: count = 2; break;
        case 18: case 20: count = 3; break;
        case 2: case 7: case 8: case 9: case 10: case 11:
        case 13: case 14: case 16: case 19: count = 1; break;
        default: return;
        }
        splitter::Args args;
        for (int i = 0; i < count; ++i) args[i] = wide([a getParamExpString:rh withNum:i]);
        state->action(n, args, number, [&](int event) {
            [ho generateEvent:event withParam:0];
            if (!splitterState || (ho->hoFlags & HOF_DESTROYED)) throw Stopped{};
        });
    } catch (...) { /* Never unwind C++ errors into the Fusion event loop. */ }
}
- (CValue*)expression:(int)n {
    const bool numeric = n == 1 || n == 4 || n == 7 || n == 11 || n == 12 || n == 14 || n == 16 || n == 20;
    try {
        std::wstring a, b, c;
        int index = 0;
        switch (n) {
        case 0: case 1: case 3:
            a = wide([[ho getExpParam] getString]);
            b = wide([[ho getExpParam] getString]);
            if (n == 0) c = wide([[ho getExpParam] getString]);
            else index = [[ho getExpParam] getInt];
            break;
        case 5: case 8: case 13: case 14: index = [[ho getExpParam] getInt]; break;
        case 10: case 11:
            index = [[ho getExpParam] getInt];
            a = wide([[ho getExpParam] getString]);
            break;
        case 20: return [rh getTempValue:splitterState ? [ho fixedValue] : 0];
        }
        if (splitterState) {
            const auto& state = *static_cast<State*>(splitterState);
            if (numeric) return [rh getTempValue:state->number(n, index, a, b)];
            return [rh getTempString:stringValue(state->text(n, index, a, b, c))];
        }
    } catch (...) {}
    return numeric ? [rh getTempValue:(n == 1 || n == 11 || n == 14 ? -1 : 0)] : [rh getTempString:@""];
}
@end
