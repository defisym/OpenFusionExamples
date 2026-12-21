#pragma once
#import <Foundation/Foundation.h>
#import "CRunApp.h"

// Objective-C++ event boundary. Never turn external URLs into sandbox paths.
namespace ofe::apple {

inline NSString* writePath(CRunApp* app, NSString* name) {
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

    auto path = writePath(app, name);
    return path && [[NSFileManager defaultManager] fileExistsAtPath:path] ? path : nil;
}

inline NSData* read(CRunApp* app, NSString* name, NSError** error) {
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
