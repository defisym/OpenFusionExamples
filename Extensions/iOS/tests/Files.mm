#include <cstring>
#import "CRunApp.h"
@interface CRunApp (Files)
- (NSString*)getPathForWriting:(NSString*)path;
@end
#import "../Files/AppleFiles.h"

static NSString* userRoot;
static NSString* lastFallback;
@implementation CRunApp
- (NSString*)getPathForWriting:(NSString*)path {
    return [userRoot stringByAppendingPathComponent:path];
}
- (NSData*)loadResourceData:(NSString*)path {
    lastFallback = path;
    return [@"fallback" dataUsingEncoding:NSUTF8StringEncoding];
}
@end

int main(int argc, char** argv) {
    @autoreleasepool {
        if (argc < 2) return 1;
        userRoot = [NSString stringWithUTF8String:argv[1]];
        CRunApp* app = [[CRunApp alloc] init];
        auto save = [app](NSString* name, NSString* value) {
            return ofe::apple::write(app, name, [value](NSString* path) {
                return [value writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nullptr];
            });
        };
        auto test = [app](NSString* name, NSString* expected) {
            NSData* data = ofe::apple::read(app, name, nullptr);
            if (![data isEqualToData:[expected dataUsingEncoding:NSUTF8StringEncoding]]) abort();
        };
        if (argc == 3) {
            test(@"\\savings\\slot\\Main.sav", @"save");
            test(@"unregistered", std::strcmp(argv[2], "recover") == 0 ? @"outside" : @"fallback");
            [app release];
            return 0;
        }
        test(@"data\\chars\\..\\UI\\Title.PNG", @"image");
        test(@"/data/UI/Title.PNG", @"image");
        test(@"\\data\\UI\\Title.PNG", @"image");
        test(@"/data/not-present", @"fallback");
        if (![lastFallback isEqualToString:@"/data/not-present"]) return 12;
        if (ofe::apple::localPath(app, @"file:///external.dat")) return 13;
        if (!ofe::apple::localPath(app, @"data/UI/Title.PNG")) return 14;
        lastFallback = nil;
        test(@"savings/missing", @"fallback");
        if (![lastFallback isEqualToString:@"savings/missing"]) return 16;
        test(@"//data/UI/Title.PNG", @"fallback");
        NSString* absolute = [userRoot stringByAppendingPathComponent:@"outside.txt"];
        if (!ofe::apple::write(app, absolute, [absolute](NSString* path) {
            return [path isEqualToString:absolute];
        })) return 6;
        if (ofe::apple::write(app, @"data/UI/Title.PNG", [](NSString*) { return false; })) return 7;
        test(@"data/UI/Title.PNG", @"image");
        NSString* copy = [userRoot stringByAppendingPathComponent:@"data/UI/Title.PNG"];
        if (!save(@"/data/UI/Title.PNG", @"private") ||
            !save(@"data/UI/new/slot.png", @"extra")) return 17;
        NSArray* direct = @[@"data/UI/Title.PNG", @"data/UI/ambiguous.jpg", @"data/UI/ambiguous.png"];
        if (![ofe::apple::list(app, @"/data\\UI/", false) isEqualToArray:direct]) return 18;
        NSArray* images = ofe::apple::list(app, @"data/chars/../UI", true);
        if (![images isEqualToArray:[direct arrayByAddingObject:@"data/UI/new/slot.png"]]) return 19;
        test([images firstObject], @"private");
        test([images lastObject], @"extra");
        if (ofe::apple::list(app, @"data/missing", true).count ||
            ofe::apple::list(app, @"data/UI/Title.PNG", true).count ||
            ofe::apple::list(app, @"../outside", true).count) return 20;
        if (![[NSFileManager defaultManager] removeItemAtPath:copy error:nullptr]) return 21;
        test(@"settings/settings.ini", @"default");
        test(@"data/中文🎵.ogg", @"unicode");
        test(@"unmounted/test.ini", @"fallback");
        test(@"data/UI/Title.PNG", @"image");
        test(@"data/not-present", @"fallback");
        if (!save(@"/savings/slot/Main.sav", @"save")) return 10;
        test(@"\\savings\\slot\\Main.sav", @"save");
        if (save(@"savings/../../escape", @"bad")) return 11;
        NSString* target = [userRoot stringByAppendingPathComponent:@"settings/settings.ini"];
        if (!save(@"\\settings\\settings.ini", @"changed")) return 4;
        test(@"settings/settings.ini", @"changed");
        test(@"/settings/settings.ini", @"changed");
        if (![ofe::apple::localPath(app, @"/settings/settings.ini") isEqualToString:target]) return 15;
        if (![[NSFileManager defaultManager] removeItemAtPath:target error:nullptr]) return 5;
        test(@"settings/settings.ini", @"default");
        [app release];
    }
    return 0;
}
