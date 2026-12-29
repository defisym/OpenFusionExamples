#import "CRunApp.h"
@interface CRunApp (Files)
- (NSString*)getPathForWriting:(NSString*)path;
@end
#import "../Files/FusionFiles.h"

static NSString* userRoot;
@implementation CRunApp
- (NSString*)getPathForWriting:(NSString*)path {
    return [userRoot stringByAppendingPathComponent:path];
}
- (NSData*)loadResourceData:(NSString*)path {
    return [@"fallback" dataUsingEncoding:NSUTF8StringEncoding];
}
@end

int main(int argc, char** argv) {
    @autoreleasepool {
        if (argc != 2) return 1;
        userRoot = [NSString stringWithUTF8String:argv[1]];
        CRunApp* app = [[CRunApp alloc] init];
        auto test = [app](NSString* name, NSString* expected) {
            NSData* data = ofe::apple::read(app, name, nullptr);
            if (![data isEqualToData:[expected dataUsingEncoding:NSUTF8StringEncoding]]) abort();
        };
        test(@"Data\\chars\\..\\UI\\Title", @"image");
        test(@"settings/settings.ini", @"default");
        test(@"data/中文🎵.ogg", @"unicode");
        test(@"unmounted/test.ini", @"fallback");
        if (ofe::apple::writePath(app, @"data/UI/Title.PNG")) return 2;
        if (ofe::apple::read(app, @"data/not-present", nullptr)) return 3;
        NSString* target = ofe::apple::writePath(app, @"Settings\\Settings.ini");
        if (![@"changed" writeToFile:target atomically:YES encoding:NSUTF8StringEncoding error:nullptr]) return 4;
        test(@"settings/settings.ini", @"changed");
        if (![[NSFileManager defaultManager] removeItemAtPath:target error:nullptr]) return 5;
        test(@"settings/settings.ini", @"default");
        [app release];
    }
    return 0;
}
