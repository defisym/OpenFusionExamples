#pragma once
#import <Foundation/Foundation.h>
#import "CRunApp.h"
#if __has_include("../../_DeLib/FileSystem.h")
#include "../../_DeLib/FileSystem.h"
#else
#include "FileSystem.h"
#endif

// Objective-C++ event boundary. Never turn external URLs into sandbox paths.
namespace ofe::apple {

// A bundle can contain several Fusion applications. Only the immutable catalog
// and the application's private directory are shared, never a Runtime pointer.
inline const files::FileSystem* package(CRunApp* app) {
    static const auto index = [] {
        NSString* path = [[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:@"ofe/files.tsv"];
        if (![[NSFileManager defaultManager] fileExistsAtPath:path]) return std::string();
        NSData* data = [NSData dataWithContentsOfFile:path];
        if (!data.length) throw std::runtime_error("Cannot load OFE package");
        return std::string((const char*)data.bytes, data.length);
    }();
    if (index.empty()) return nullptr;
    static const files::FileSystem catalog(index, [app] {
        NSString* root = [[app getPathForWriting:@"ofe-root"] stringByDeletingLastPathComponent];
        if (!root.isAbsolutePath) throw std::runtime_error("Missing application storage");
        return std::filesystem::path(root.fileSystemRepresentation);
    }());
    return &catalog;
}

// nil preserves the existing Fusion resolver. An empty path denies access.
inline NSString* mappedPath(CRunApp* app, NSString* name, bool writing) {
    if (!name.length || name.isAbsolutePath || [name containsString:@"://"]) return nil;
    try {
        const auto* fs = package(app);
        if (!fs) return nil;
        const auto file = fs->resolve(name.UTF8String, writing);
        using Location = files::FileSystem::Location;
        if (file.location == Location::external) return nil;
        if (writing) return [NSString stringWithUTF8String:fs->writePath(name.UTF8String).c_str()];
        NSString* path = [NSString stringWithUTF8String:file.path.c_str()];
        if (file.location == Location::asset)
            return [[[NSBundle mainBundle] resourcePath] stringByAppendingPathComponent:path];
        return path;
    } catch (const std::exception&) {
        return @"";
    }
}

inline NSString* writePath(CRunApp* app, NSString* name) {
    NSString* mapped = mappedPath(app, name, true);
    if (mapped) return mapped.length ? mapped : nil;
    auto url = [NSURL URLWithString:name];
    if (url.isFileURL) return url.path;
    if (name.isAbsolutePath) return name;
    if (!name.length || [name containsString:@"://"]) return nil;

    return [app getPathForWriting:name];
}

inline NSString* localPath(CRunApp* app, NSString* name) {
    // External file URLs and provider paths need CRunApp's security scope.
    // A decoder must not reopen them after the SDK releases that scope.
    if ([name hasPrefix:@"file://"] || [name containsString:@"File Provider Storage"]) {
        return nil;
    }

    NSString* mapped = mappedPath(app, name, false);
    if (mapped) return mapped.length ? mapped : nil;
    auto path = writePath(app, name);
    return path && [[NSFileManager defaultManager] fileExistsAtPath:path] ? path : nil;
}

inline NSData* read(CRunApp* app, NSString* name, NSError** error) {
    NSString* mapped = mappedPath(app, name, false);
    if (mapped) {
        if (!mapped.length) return nil;
        return [NSData dataWithContentsOfFile:mapped options:NSDataReadingMappedIfSafe error:error];
    }
    auto path = localPath(app, name);
    if (path) {
        return [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:error];
    }

    auto url = [NSURL URLWithString:name];
    auto scheme = url.scheme.lowercaseString;
    if ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]) {
        return [NSData dataWithContentsOfURL:url options:0 error:error];
    }

    return [app loadResourceData:name];
}

}
