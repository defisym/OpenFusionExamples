#import "Runtime/OFENeoPic.h"
#import <UIKit/UIKit.h>
#import <mach/mach.h>
#import <os/proc.h>
#include "NeoPicRuntime.h"

namespace {
std::wstring Wide(NSString* s) {
    if (!s.length) return {};
    std::u16string units(s.length,0);
    [s getCharacters:reinterpret_cast<unichar*>(units.data()) range:NSMakeRange(0,s.length)];
    return utf32_to_wide(to_utf32_string(units));
}
NSString* Text(const std::wstring& s) {
    auto units = to_utf16_string(std::wstring_view(s));
    return [NSString stringWithCharacters:reinterpret_cast<const unichar*>(units.data()) length:units.size()];
}

NSArray<NSURL*>* Locations(NSString* path) {
    if ([path hasPrefix:@"file://"]) {
        NSURL* url = [NSURL URLWithString:path];
        return url.isFileURL ? @[url] : @[];
    }
    if (path.isAbsolutePath) return @[[NSURL fileURLWithPath:path]];
    NSURL* bundle = NSBundle.mainBundle.resourceURL;
    if ([path hasPrefix:@"asset://"])
        return @[[bundle URLByAppendingPathComponent:[path substringFromIndex:8]]];
    NSMutableArray* urls = [NSMutableArray array];
    for (NSSearchPathDirectory dir : {NSDocumentDirectory, NSCachesDirectory, NSApplicationSupportDirectory}) {
        NSURL* root = [[NSFileManager.defaultManager URLsForDirectory:dir
                                                           inDomains:NSUserDomainMask] firstObject];
        if (root) [urls addObject:[root URLByAppendingPathComponent:path]];
    }
    [urls addObject:[bundle URLByAppendingPathComponent:path]];
    return urls;
}

struct Scope {
    NSURL* url;
    BOOL access;
    explicit Scope(NSURL* value) : url(value), access([url startAccessingSecurityScopedResource]) {}
    ~Scope() { if (access) [url stopAccessingSecurityScopedResource]; }
};

struct AppleAssets final : neopic::Assets {
    // Only synchronous requests can consult the exporter's embedded file table.
    id<OFENeoPicResources> app;
    explicit AppleAssets(id<OFENeoPicResources> source) : app(source) {}
    std::unique_ptr<Assets> Worker() override { return std::make_unique<AppleAssets>(nil); }
    int MemoryMB() override {
        return os_proc_available_memory() < (64u << 20) ? -1 : Footprint();
    }
    static int Footprint() {
        task_vm_info_data_t usage{};
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        if (task_info(mach_task_self(),TASK_VM_INFO,reinterpret_cast<task_info_t>(&usage),&count) != KERN_SUCCESS)
            return 0;
        return int(usage.phys_footprint >> 20);
    }
    std::vector<std::wstring> List(const std::wstring& base) override {
        std::set<std::wstring> names;
        @autoreleasepool {
            auto prefix = base;
            if (!prefix.empty() && prefix.back() != L'/') prefix += L'/';
            for (NSURL* root in Locations(Text(base))) {
                Scope access(root);
                auto paths = [NSFileManager.defaultManager enumeratorAtURL:root
                    includingPropertiesForKeys:@[NSURLIsRegularFileKey]
                    options:NSDirectoryEnumerationSkipsHiddenFiles errorHandler:nil];
                NSString* start = [root.path stringByAppendingString:@"/"];
                for (NSURL* file in paths) {
                    NSNumber* regular = nil;
                    if (![file.path hasPrefix:start] ||
                        ![file getResourceValue:&regular forKey:NSURLIsRegularFileKey error:nil] || !regular.boolValue)
                        continue;
                    names.insert(prefix + Wide([file.path substringFromIndex:start.length]));
                }
            }
        }
        return {names.begin(),names.end()};
    }
    NSData* Data(const std::wstring& name) {
        NSString* path = Text(name);
        for (NSURL* url in Locations(path)) {
            Scope access(url);
            NSData* data = [NSData dataWithContentsOfURL:url];
            if (data) return data;
        }
        NSData* data = [app loadResourceData:path];
        if (!data) throw std::runtime_error("NeoPic resource missing");
        return data;
    }
    std::string Bytes(const std::wstring& path) override {
        @autoreleasepool {
            NSData* data = Data(path);
            return {static_cast<const char*>(data.bytes),data.length};
        }
    }
    static std::shared_ptr<NeoPicPixels> Pixels(UIImage* image) {
        CGImageRef cg = image.CGImage;
        if (!cg) throw std::runtime_error("Invalid NeoPic image");
        const auto w = CGImageGetWidth(cg), h = CGImageGetHeight(cg);
        if (w > 32768 || h > 32768 || !NeoPicPixels::Valid({int(w),int(h)}))
            throw std::runtime_error("Oversized NeoPic image");
        auto pixels = std::make_shared<NeoPicPixels>(NeoPicTexture::Size{int(w),int(h)});
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(pixels->Data(),w,h,8,w*4,space,
            kCGBitmapByteOrder32Little | static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedFirst));
        CGColorSpaceRelease(space);
        if (!ctx) throw std::runtime_error("NeoPic bitmap allocation failed");
        CGContextDrawImage(ctx,CGRectMake(0,0,w,h),cg);
        CGContextRelease(ctx);
        // Convert Core Graphics premultiplied BGRA to the common straight ARGB words.
        for (size_t i = 0; i < w*h; ++i) {
            auto& p = pixels->Data()[i];
            auto a = p >> 24;
            if (!a || a == 255) continue;
            auto channel = [=](int shift) { return std::min(255u,(((p >> shift)&255)*255+a/2)/a); };
            p = a<<24 | channel(16)<<16 | channel(8)<<8 | channel(0);
        }
        return pixels;
    }
    NeoPicTextureHandle Image(const std::wstring& path,const std::string* bytes) override {
        @autoreleasepool {
            NSData* data = bytes ? [NSData dataWithBytes:bytes->data() length:bytes->size()] : Data(path);
            UIImage* image = [UIImage imageWithData:data];
            return Pixels(image);
        }
    }
};
UIImage* PlatformImage(const NeoPicPixels& pixels) {
    const auto [w,h] = pixels.GetSize();
    CGColorSpaceRef color = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(nullptr,w,h,8,w*4,color,
        kCGBitmapByteOrder32Big | static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast));
    CGColorSpaceRelease(color);
    if (!ctx) return nil;
    pixels.Upload(static_cast<uint8_t*>(CGBitmapContextGetData(ctx)),size_t(w)*h*4,true);
    CGImageRef result = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    if (!result) return nil;
    UIImage* output = [UIImage imageWithCGImage:result];
    CGImageRelease(result);
    return output;
}
template<class T, class F> T Guard(T fallback,F fn) noexcept {
    try { return fn(); }
    catch (const std::exception& e) { NSLog(@"NeoPic: %s",e.what()); }
    catch (...) { NSLog(@"NeoPic native operation failed"); }
    return fallback;
}
}

@implementation OFENeoPic {
    neopic::Application state;
    int64_t sequence;
}
- (int64_t)create:(NSString*)name library:(BOOL)library keep:(BOOL)keep filter:(BOOL)filter
           anchor:(int)anchor clean:(BOOL)clean limit:(int)limit {
    return Guard<int64_t>(0,[&] {
        auto* lib = library ? &state.libraries.GetOrCreate(Wide(name),bool(clean),limit) : nullptr;
        const auto token = ++sequence;
        auto& o = state.objects.try_emplace(token).first->second;
        if (lib) o.Bind(*lib);
        o.keepAngle = keep;
        o.transform.resample = filter;
        o.anchor = static_cast<HotSpotPos>(anchor);
        return token;
    });
}
- (void)close:(int64_t)object { state.objects.erase(object); }
- (int)tick:(int64_t)object resources:(id<OFENeoPicResources>)resources {
    return Guard(0,[&] { AppleAssets files(resources); return state.objects.at(object).Tick(files); });
}
- (void)change:(int64_t)object action:(int)op peer:(int64_t)peer path:(NSString*)path
           key:(NSString*)key list:(NSString*)list x:(double)x y:(double)y z:(double)z
     resources:(id<OFENeoPicResources>)resources {
    Guard(false,[&] {
        AppleAssets files(resources);
        state.Action(files,object,op,peer,Wide(path),x,y,z,Wide(key),Wide(list));
        return true;
    });
}
- (int)publishImage:(UIImage*)image {
    return Guard(0,[&] { return state.Publish(AppleAssets::Pixels(image),true); });
}
- (int)publishList:(NSArray<NSString*>*)names {
    for (NSString* name in names) if ([name containsString:@"|"]) return 0;
    return Guard(0,[&] { return state.PublishList(Wide([names componentsJoinedByString:@"|"])); });
}
- (void)releaseHandle:(int)handle { state.Release(handle); }
- (UIImage*)imageForHandle:(int)handle {
    auto image = state.Resolve(handle);
    return image ? PlatformImage(*image) : nil;
}
- (int)eventStep:(int64_t)object begin:(BOOL)begin {
    return Guard(-1,[&] { return state.objects.at(object).EventStep(begin); });
}
- (int)coordinate:(int64_t)object op:(int)op value:(int)value real:(BOOL)real origin:(int)origin extent:(int)extent {
    return Guard(0,[&] { return state.objects.at(object).Coordinate(op,value,real,origin,extent); });
}
- (int)imageHandle:(int64_t)object op:(int)op path:(NSString*)path key:(NSString*)key
         resources:(id<OFENeoPicResources>)resources {
    return Guard(0,[&] {
        AppleAssets files(resources);
        return state.Handle(files,object,op,Wide(path),Wide(key));
    });
}
- (NSData*)backdrop:(int64_t)object geometry:(int*)geometry premultiply:(BOOL)premultiply {
    return Guard<NSData*>(nil,[&]() -> NSData* {
        AppleAssets files(nil);
        auto bitmap = state.Output(files,object,11,{}, {},0,0);
        if (!bitmap.image) return nil;
        auto [w,h] = bitmap.image->GetSize();
        geometry[0] = w; geometry[1] = h;
        geometry[2] = bitmap.hotX; geometry[3] = bitmap.hotY;
        NSMutableData* data = [NSMutableData dataWithLength:size_t(w)*h*4];
        bitmap.image->Upload(static_cast<uint8_t*>(data.mutableBytes),data.length,premultiply);
        return data;
    });
}
- (BOOL)save:(int64_t)object op:(int)op path:(NSString*)path key:(NSString*)key output:(NSString*)output
       width:(int)width height:(int)height resources:(id<OFENeoPicResources>)resources {
    return Guard(false,[&]() -> bool {
        NSString* ext = output.pathExtension.lowercaseString;
        bool png = [ext isEqualToString:@"png"];
        if (!png && ![ext isEqualToString:@"jpeg"] && ![ext isEqualToString:@"jpg"]) return false;
        if ([output containsString:@"://"] && ![output hasPrefix:@"file://"]) return false;
        NSURL* url = Locations(output).firstObject;
        if (!url.isFileURL) return false;
        if (!output.isAbsolutePath && ![output hasPrefix:@"file://"] &&
            [output.pathComponents containsObject:@".."]) return false;
        AppleAssets files(resources);
        auto data = state.Output(files,object,op,Wide(path),Wide(key),width,height);
        if (!data.image) return false;
        UIImage* image = PlatformImage(*data.image);
        if (!image) return false;
        NSData* encoded = png ? UIImagePNGRepresentation(image) : UIImageJPEGRepresentation(image,1.0);
        Scope access(url);
        if (!encoded || ![NSFileManager.defaultManager createDirectoryAtURL:url.URLByDeletingLastPathComponent
                                                withIntermediateDirectories:YES attributes:nil error:nullptr]) return false;
        return [encoded writeToURL:url options:NSDataWritingAtomic error:nullptr];
    });
}
- (OFENeoPicTexture)effectImage:(int64_t)object peer:(int64_t)peer parameter:(int)index
                           path:(NSString*)path key:(NSString*)key resources:(id<OFENeoPicResources>)resources {
    return Guard(OFENeoPicTexture{},[&] {
        AppleAssets files(resources);
        auto* pixels = state.objects.at(object).SetEffectImage(files,peer ? &state.objects.at(peer) : nullptr,
                                                               index,Wide(path),Wide(key));
        if (!pixels) return OFENeoPicTexture{};
        auto [w,h] = pixels->GetSize();
        return OFENeoPicTexture{pixels->id,w,h};
    });
}
- (void)clearEffectImage:(int64_t)object parameter:(int)index {
    auto it = state.objects.find(object);
    if (it != state.objects.end()) it->second.ClearEffectImage(index);
}
- (OFENeoPicFrame)frame:(int64_t)object x:(int)x y:(int)y windowX:(int)wx windowY:(int)wy rgba:(int)rgba flip:(int*)flip {
    return Guard(OFENeoPicFrame{},[&] {
        OFENeoPicFrame result{};
        result.token = state.objects.at(object).Frame(x,y,wx,wy,rgba,result.info,result.transform,flip);
        return result;
    });
}
- (BOOL)upload:(int64_t)object token:(uint64_t)token rgba:(void*)buffer capacity:(size_t)capacity
   premultiply:(BOOL)premultiply {
    return Guard(false,[&] {
        auto* p = state.objects.at(object).Pixels(token);
        if (!p) return false;
        p->Upload(static_cast<uint8_t*>(buffer),capacity,premultiply);
        return true;
    });
}
- (BOOL)condition:(int64_t)object op:(int)op name:(NSString*)name {
    return Guard(false,[&] { return state.objects.at(object).Condition(op,Wide(name)); });
}
- (double)number:(int64_t)object op:(int)op {
    if (op == 21) return AppleAssets::Footprint();
    return Guard(0.,[&] { return state.Number(object,op); });
}
- (NSString*)text:(int64_t)object op:(int)op {
    return Guard<NSString*>(@"",[&] { return Text(state.objects.at(object).Text(op)); });
}
@end
