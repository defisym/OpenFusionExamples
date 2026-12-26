#pragma once
#import <Foundation/Foundation.h>

// No C++ types or exceptions cross the framework boundary.
@interface OFEMixer : NSObject
- (void)update;
- (void)suspend:(BOOL)value;
- (BOOL)condition:(int)op channel:(int)c exclusive:(BOOL)ex name:(NSString*)name;
- (void)action:(int)op channel:(int)c exclusive:(BOOL)ex first:(double)x second:(double)y text:(NSString*)text path:(NSString*)path;
- (double)number:(int)op channel:(int)c exclusive:(BOOL)ex name:(NSString*)name;
- (NSString*)name:(int)c;
- (NSString*)view:(NSString*)access binary:(NSString*)binary offset:(int)offset size:(int)size;
@end
