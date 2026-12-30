#pragma once
#import <Foundation/Foundation.h>
#import "CRunApp.h"
#import <objc/runtime.h>
namespace ofe::apple {

inline bool regularFile(NSString* path) {
    BOOL directory = NO;
    return path && [[NSFileManager defaultManager] fileExistsAtPath:path isDirectory:&directory] && !directory;
}

// An empty Apppath$ may leave one leading slash. Probe the bundle first.
// nil preserves the original SDK path on a miss. @"" denies the operation.
inline NSString* gamePath(NSString* name) {
    if (!name.length || [name containsString:@":"]) return nil;
    NSString* path = [name stringByReplacingOccurrencesOfString:@"\\" withString:@"/"];
    if ([path hasPrefix:@"/var/"] || [path hasPrefix:@"/private/"] ||
        [path hasPrefix:@"/Users/"] || [path hasPrefix:@"/tmp/"] ||
        [path hasPrefix:@"/Volumes/"] || [path hasPrefix:@"/System/"]) return nil;
    if ([path hasPrefix:@"//"]) return nil;
    NSMutableArray* parts = [NSMutableArray array];
    for (NSString* part in [path componentsSeparatedByString:@"/"]) {
        if (!part.length || [part isEqualToString:@"."]) continue;
        if ([part isEqualToString:@".."]) {
            if (!parts.count) return @"";
            [parts removeLastObject];
        } else [parts addObject:part];
    }
    if ([[parts firstObject] hasPrefix:@".ofe-private-v1"]) return @"";
    return parts.count ? [parts componentsJoinedByString:@"/"] : nil;
}

inline void listDirectory(NSString* folder, NSString* path, bool recursive, NSMutableSet* names) {
    if (!folder.length) return;
    NSDirectoryEnumerator* entries = [[NSFileManager defaultManager] enumeratorAtPath:folder];
    for (NSString* relative in entries) {
        NSString* type = [[entries fileAttributes] fileType];
        if ([type isEqualToString:NSFileTypeRegular])
            [names addObject:[path stringByAppendingPathComponent:relative]];
        else if (!recursive && [type isEqualToString:NSFileTypeDirectory])
            [entries skipDescendants];
    }
}

// Share one cache across extension translation units, including non-ARC exports.
// All mutations are serialized on the application bundle.
inline bool persistIndex(NSString* file, NSSet* paths) {
    if ([[paths allObjects] writeToFile:file atomically:YES]) return true;
    [[NSFileManager defaultManager] removeItemAtPath:file error:nullptr];
    return false;
}

inline NSMutableSet* privateIndex(NSString* file) {
    if (!file.length) return nil;
    NSBundle* bundle = [NSBundle mainBundle];
    const void* key = (const void*)NSSelectorFromString(@"ofePrivateFileIndexesV1");
    NSMutableDictionary* indexes = (NSMutableDictionary*)objc_getAssociatedObject(bundle, key);
    if (!indexes) {
        indexes = [NSMutableDictionary dictionary];
        objc_setAssociatedObject(bundle, key, indexes, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    NSMutableSet* paths = [indexes objectForKey:file];
    if (paths) return paths;
    NSArray* saved = [NSArray arrayWithContentsOfFile:file];
    for (id value in saved) {
        if (![value isKindOfClass:[NSString class]] || ![value isEqual:gamePath(value)]) {
            saved = nil;
            break;
        }
    }
    paths = [NSMutableSet set];
    if (saved) {
        [paths addObjectsFromArray:saved];
    } else {
        NSString* root = file.stringByDeletingLastPathComponent;
        [[NSFileManager defaultManager] createDirectoryAtPath:root withIntermediateDirectories:YES
                                                  attributes:nil error:nullptr];
        listDirectory(root, @"", true, paths);
        for (NSString* name in [paths allObjects])
            if (![name isEqualToString:gamePath(name)]) [paths removeObject:name];
        persistIndex(file, paths);
    }
    [indexes setObject:paths forKey:file];
    return paths;
}

inline NSString* gameFile(CRunApp* app, NSString* path) {
    NSString* index = [app getPathForWriting:@".ofe-private-v1"];
    @synchronized ([NSBundle mainBundle]) {
        NSMutableSet* paths = privateIndex(index);
        if ([paths containsObject:path]) {
            NSString* target = [app getPathForWriting:path];
            if (regularFile(target)) return target;
            [paths removeObject:path];
            persistIndex(index, paths);
        }
    }
    NSString* root = [[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:@"ofe/content"];
    NSString* content = [root stringByAppendingPathComponent:path];
    return regularFile(content) ? content : nil;
}

// Return logical game paths so read() still selects the private copy first.
inline NSArray<NSString*>* list(CRunApp* app, NSString* directory, bool recursive) {
    NSString* path = gamePath(directory);
    if (!path.length) return @[];
    NSMutableSet* names = [NSMutableSet set];
    listDirectory([app getPathForWriting:path], path, recursive, names);
    NSString* root = [[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:@"ofe/content"];
    listDirectory([root stringByAppendingPathComponent:path], path, recursive, names);
    return [[names allObjects] sortedArrayUsingSelector:@selector(compare:)];
}

inline NSString* fallbackPath(CRunApp* app, NSString* name) {
    auto url = [NSURL URLWithString:name];
    if (url.isFileURL) return url.path;
    if (name.isAbsolutePath) return name;
    if (!name.length || [name containsString:@"://"]) return nil;

    return [app getPathForWriting:name];
}

template<class Writer>
inline bool write(CRunApp* app, NSString* name, Writer writer) {
    NSString* path = gamePath(name);
    if (!path) {
        NSString* external = fallbackPath(app, name);
        return external.length && writer(external);
    }
    if (!path.length) return false;
    NSString* index = [app getPathForWriting:@".ofe-private-v1"];
    @synchronized ([NSBundle mainBundle]) {
        if (!privateIndex(index)) return false;
    }
    NSString* target = [app getPathForWriting:path];
    if (!target.length || ![[NSFileManager defaultManager] createDirectoryAtPath:target.stringByDeletingLastPathComponent
            withIntermediateDirectories:YES attributes:nil error:nullptr]) return false;
    if (!writer(target) || !regularFile(target)) return false;
    @synchronized ([NSBundle mainBundle]) {
        NSMutableSet* paths = privateIndex(index);
        if ([paths containsObject:path]) return true;
        [paths addObject:path];
        return persistIndex(index, paths);
    }
}

// Keep nil (let Fusion read it) distinct from an empty path (denied).
inline NSString* readPath(CRunApp* app, NSString* name) {
    // External file URLs and provider paths need CRunApp's security scope.
    // A decoder must not reopen them after the SDK releases that scope.
    if ([name hasPrefix:@"file://"] || [name containsString:@"File Provider Storage"]) {
        return nil;
    }

    NSString* key = gamePath(name);
    if (key) return key.length ? gameFile(app, key) : @"";
    auto path = fallbackPath(app, name);
    return regularFile(path) ? path : nil;
}

inline NSString* localPath(CRunApp* app, NSString* name) {
    auto path = readPath(app, name);
    return path.length ? path : nil;
}

inline NSData* openFusion(CRunApp* app, NSString* name) {
    return [app loadResourceData:name];
}

inline NSData* read(CRunApp* app, NSString* name, NSError** error) {
    auto path = readPath(app, name);
    if (path) {
        if (!path.length) return nil;
        return [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:error];
    }

    auto url = [NSURL URLWithString:name];
    auto scheme = url.scheme.lowercaseString;
    if ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]) {
        return [NSData dataWithContentsOfURL:url options:0 error:error];
    }

    return openFusion(app, name);
}

}
