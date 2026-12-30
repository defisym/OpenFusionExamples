#import "CRunFini.h"
#import "CRun.h"
#import "CRunApp.h"
#import <objc/runtime.h>
#import "CExtension.h"
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CFile.h"
#import "CValue.h"
#import "CObject.h"
#import "CObjInfo.h"
#import "CRVal.h"
#import "CRMvt.h"
#import "CRCom.h"
#include "../../../Fini/IniStorage.h"
#import "../../../_DeLib/EventFiles.h"

static std::string utf8(NSString* s) {
    if (!s.length)
        return {};
    NSData* d = [s dataUsingEncoding:NSUTF8StringEncoding];
    fini::requireValid(d != nil, "Invalid Unicode string");
    return std::string((const char*)[d bytes], [d length]);
}
static NSString* ns(const std::string& s) {
    return [[[NSString alloc] initWithBytes:s.data() length:s.size()
                                   encoding:NSUTF8StringEncoding] autorelease];
}

// The exporter ends its read scope before a later manual or automatic save.
static void writeDocument(CRunApp* app, fini::Document& ini, const fini::Text& target, const fini::Text& key) {
    NSString* name = ns(target);
    NSURL* url = nil;
    if ([name hasPrefix:@"file://"])
        url = [NSURL URLWithString:name];
    else if ([name containsString:@"File Provider Storage"])
        url = [NSURL fileURLWithPath:name];
    else {
        bool saved = ofe::files::write(app, name, [&](NSString* path) {
            fini::writeDocument(ini, utf8(path), key);
            return true;
        });
        fini::requireValid(saved, "Save INI");
        return;
    }

    fini::requireValid(url.isFileURL && url.path.length, "Invalid file URL");
    const BOOL scoped = [url startAccessingSecurityScopedResource];
    @try {
        fini::writeDocument(ini, utf8(url.path), key);
    } @finally {
        if (scoped)
            [url stopAccessingSecurityScopedResource];
    }
}

static void replace(NSString*& dst, NSString* src) {
    [src retain];
    [dst release];
    dst = src;
}
@interface OFEFiniDocument : NSObject {
@public
    std::unique_ptr<fini::Document> ini;
}
@end
@implementation OFEFiniDocument
@end

// initGlobal replaces tempGValue on application restart, even for subapps
// sharing their global values. Normal frame transitions preserve its identity.
static NSMutableDictionary* frameDocuments(CRunApp* app) {
    static char documentsKey;
    static char generationKey;

    auto documents = (NSMutableDictionary*)objc_getAssociatedObject(app, &documentsKey);
    if (documents && objc_getAssociatedObject(app, &generationKey) == app->tempGValue) {
        return documents;
    }

    documents = [NSMutableDictionary dictionary];
    objc_setAssociatedObject(app, &documentsKey, documents, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    objc_setAssociatedObject(app, &generationKey, app->tempGValue, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    return documents;
}

@implementation CRunFini
- (fini::State&)state {
    return *static_cast<fini::State*>(finiState);
}
- (int)getNumberOfConditions {
    return 4;
}
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    cf25p = version >= 2 && [file readAByte] != 0;
    allowRVforCS = version >= 2 && [file readAByte] != 0;
    keep = version >= 3 && [file readAByte] != 0;
    currentSection = [@"" retain];
    currentItem = [@"" retain];
    sectionLoop = [@"" retain];
    itemLoop = [@"" retain];
    try {
        CRunApp* app = rh->rhApp;
        finiState = new fini::State([app](fini::Document& ini, const fini::Text& name, const fini::Text& key) {
            ::writeDocument(app, ini, name, key);
        });
        if (keep) {
            auto data = frameDocuments(rh->rhApp);
            auto value = (OFEFiniDocument*)[data objectForKey:ho->hoOiList->oilName];
            if (value) {
                [self state].ini = std::move(value->ini);
                [data removeObjectForKey:ho->hoOiList->oilName];
            }
        }
        return YES;
    } catch (const std::exception& e) {
        NSLog(@"Fini create: %s", e.what());
        return NO;
    }
}
- (void)destroyRunObject:(BOOL)fast {
    if (!finiState)
        return;
    try {
        [self state].flush();
    } catch (const std::exception& e) {
        NSLog(@"Fini auto save: %s", e.what());
    }
    if (keep && [self state].ini) {
        auto data = frameDocuments(rh->rhApp);
        auto name = ho->hoOiList->oilName;

        if (![data objectForKey:name]) {
            auto value = [[[OFEFiniDocument alloc] init] autorelease];
            value->ini = std::move([self state].ini);
            [data setObject:value forKey:name];
        }
    }
    delete static_cast<fini::State*>(finiState);
    finiState = nullptr;
    [currentSection release];
    [currentItem release];
    [sectionLoop release];
    [itemLoop release];
}
- (CObject*)object:(int)fixed {
    CObject* o = [ho getObjectFromFixed:fixed];
    return o && [o fixedValue] == fixed && !(o->hoFlags & HOF_DESTROYED) ? o : nil;
}
- (const fini::Document*)linkedDocument {
    if (!linked)
        return nullptr;
    CObject* o = [self object:localizationFixed];
    if ([o isKindOfClass:[CExtension class]] && [((CExtension*)o)->ext isKindOfClass:[CRunFini class]]) {
        CRunFini* other = (CRunFini*)((CExtension*)o)->ext;
        if (other->finiState)
            return [other state].ini.get();
    }
    linked = NO;
    return nullptr;
}
- (int)handleRunObject {
    return 0;
}
- (std::string)readBytes:(NSString*)path {
    // Exporter resolver handles bundled resources as well as sandbox files.
    NSData* bytes = ofe::files::read(rh->rhApp, path, nullptr);
    fini::requireValid(bytes != nil, "Open INI input");
    if (!bytes.length)
        return {};

    return std::string((const char*)[bytes bytes], [bytes length]);
}
- (BOOL)condition:(int)n withCndExtension:(CCndExtension*)c {
    if (!finiState)
        return NO;
    try {
        switch (n) {
        case 0:
            return [sectionLoop isEqualToString:[c getParamExpString:rh withNum:0]];
        case 1:
            return [itemLoop isEqualToString:[c getParamExpString:rh withNum:0]];
        case 2:
            return [self state].hasItem(utf8([c getParamExpString:rh withNum:0]),
                                        utf8([c getParamExpString:rh withNum:1]));
        case 3:
            return [self state].hasSection(utf8([c getParamExpString:rh withNum:0]));
        }
    } catch (const std::exception& e) {
        NSLog(@"Fini condition: %s", e.what());
    }
    return NO;
}
- (BOOL)valuesAllowed:(CObject*)o {
    return o && o->rov &&
           (o->hoType >= 32 || o->hoType == 2 ||
            ((o->hoType == 3 || o->hoType == 7) && cf25p && allowRVforCS));
}
- (int)valueCount:(CObject*)o {
    return cf25p ? o->rov->rvNumberOfValues : std::min(26, o->rov->rvNumberOfValues);
}
- (int)stringCount:(CObject*)o {
    return cf25p ? o->rov->rvNumberOfStrings : std::min(10, o->rov->rvNumberOfStrings);
}
- (std::string)packValues:(CObject*)o {
    if (![self valuesAllowed:o])
        return "";
    fini::Values data;
    data.flags = o->rov->rvValueFlags;
    for (int i = 0; i < [self valueCount:o]; ++i) {
        CValue* v = [o->rov getValue:i];
        if ([v getType] == TYPE_INT)
            data.numbers.emplace_back(static_cast<int32_t>([v getInt]));
        else
            data.numbers.emplace_back([v getDouble]);
    }
    for (int i = 0; i < [self stringCount:o]; ++i)
        data.strings.push_back(to_utf16_string(utf8([o->rov getString:i])));
    return fini::packValues(data);
}
- (void)unpackValues:(CObject*)o text:(const std::string&)text {
    if (![self valuesAllowed:o])
        return;
    auto data = fini::unpackValues(text, [self valueCount:o], [self stringCount:o]);
    o->rov->rvValueFlags = data.flags;
    for (int i = 0; i < [self valueCount:o]; ++i) {
        CValue* dst = [o->rov getValue:i];
        if (auto number = std::get_if<int32_t>(&data.numbers[i]))
            [dst forceInt:*number];
        else
            [dst forceDouble:std::get<double>(data.numbers[i])];
    }

    for (auto i = size_t{0}; i < data.strings.size(); ++i) {
        const auto& str = data.strings[i];
        [o->rov setString:static_cast<int>(i)
               withString:[NSString stringWithCharacters:reinterpret_cast<const unichar*>(str.data())
                                                  length:str.size()]];
    }
}
- (void)action:(int)n withActExtension:(CActExtension*)a {
    if (!finiState)
        return;
    auto s = [&](int i) { return utf8([a getParamExpString:rh withNum:i]); };
    // Reading another expression may reuse Fusion's temporary string.
    auto f = [&](int i) { return [[[a getParamFilename2:rh withNum:i] copy] autorelease]; };
    auto integer = [&](int i) { return [a getParamExpression:rh withNum:i]; };
    try {
        auto& state = [self state];
        switch (n) {
        case 0:
            state.reset();
            break;
        case 1:
            state.release();
            break;
        case 2: {
            NSString* file = f(0);
            auto key = s(1);
            bool readOnly = [file containsString:@"://"] && ![file hasPrefix:@"file://"];
            state.beginFile(readOnly ? std::string{} : utf8(file), key);
            fini::loadBytes(*state.ini, [self readBytes:file], key);
            break;
        }
        case 3: {
            NSString* file = f(0);
            auto key = s(1);
            state.saveFile(utf8(file), key);
            break;
        }
        case 4: {
            auto sec = s(0), item = s(1);
            float value = [a getParamExpDouble:rh withNum:2];
            state.assignNumber(sec, item, value);
            break;
        }
        case 5: {
            auto sec = s(0), item = s(1), value = s(2);
            state.assign(sec, item, value);
        } break;
        case 6: {
            auto sec = s(0), item = s(1);
            state.erase(sec, item);
        } break;
        case 7: {
            auto loop = s(0);
            auto names = state.names();
            for (const auto& name : names) {
                if (!finiState)
                    break;
                replace(sectionLoop, ns(loop));
                replace(currentSection, ns(name));
                [ho generateEvent:0 withParam:0];
            }
            break;
        }
        case 8: {
            auto sec = s(0), loop = s(1);
            if (!sec.empty())
                replace(currentSection, ns(sec));
            sec = utf8(currentSection);
            auto names = state.names(&sec);
            for (const auto& name : names) {
                if (!finiState)
                    break;
                replace(currentSection, ns(sec));
                replace(itemLoop, ns(loop));
                replace(currentItem, ns(name));
                [ho generateEvent:1 withParam:0];
            }
            break;
        }
        case 9:
            state.load(s(0));
            break;
        case 10: {
            NSString* file = f(0);
            state.enableAutoSave(utf8(file), s(1));
            break;
        }
        case 11:
            state.autoSave = false;
            break;
        case 12: {
            auto src = s(0), dst = s(1);
            state.copySection(src, dst, integer(2) != 0);
        } break;
        case 13: {
            int fixed = integer(0);
            auto text = s(1);
            [self unpackValues:[self object:fixed] text:text];
            break;
        }
        case 14: {
            int fixed = integer(0);
            auto text = s(1);
            CObject* o = [self object:fixed];
            if (o) {
                auto xy = fini::unpackPosition(text);
                o->hoX = xy[0];
                o->hoY = xy[1];
                if (o->roc)
                    o->roc->rcChanged = YES;
            }
            break;
        }
        case 15:
        case 19: {
            state.loadEncoded(s(0), n == 15);
            break;
        }
        case 16: {
            linked = NO;
            NSString* file = f(0);
            auto key = s(1);
            state.localizeFrom("");
            if ([file length])
                fini::loadBytes(state.localization, [self readBytes:file], key);
            break;
        }
        case 17:
            state.language = s(0);
            break;
        case 18:
            localizationFixed = integer(0);
            linked = YES;
            state.localizeFrom("");
            break;
        }
    } catch (const std::exception& e) {
        NSLog(@"Fini action %d: %s", n, e.what());
    }
}
- (CValue*)expression:(int)n {
    if (!finiState)
        return n == 0 ? [rh getTempValue:0] : [rh getTempString:@""];
    try {
        auto& state = [self state];
        switch (n) {
        case 0: {
            auto sec = utf8([[ho getExpParam] getString]), key = utf8([[ho getExpParam] getString]);
            return [rh getTempDouble:state.number(sec, key)];
        }
        case 1: {
            auto sec = utf8([[ho getExpParam] getString]), key = utf8([[ho getExpParam] getString]);
            return [rh getTempString:ns(state.get(sec, key, [self linkedDocument]))];
        }
        case 2:
            return [rh getTempString:currentSection];
        case 3:
            return [rh getTempString:currentItem];
        case 4:
            return [rh getTempString:ns(state.save())];
        case 5:
            return [rh getTempString:ns([self packValues:[self object:[[ho getExpParam] getInt]]])];
        case 6: {
            CObject* o = [self object:[[ho getExpParam] getInt]];
            return [rh getTempString:o ? ns(fini::packPosition(o->hoX, o->hoY)) : @""];
        }
        case 7:
        case 8:
            return [rh getTempString:ns(fini::encode(state.save(), n == 7))];
        case 9:
        case 10: {
            auto text = utf8([[ho getExpParam] getString]);
            BOOL compressed = [[ho getExpParam] getInt] != 0;
            return [rh
                getTempString:ns(n == 9 ? fini::encode(text, compressed) : fini::decode(text, compressed))];
        }
        }
    } catch (const std::exception& e) {
        NSLog(@"Fini expression %d: %s", n, e.what());
    }
    return n == 0 ? [rh getTempValue:0] : [rh getTempString:@""];
}
@end
