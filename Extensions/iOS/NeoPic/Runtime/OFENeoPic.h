#pragma once
#import <Foundation/Foundation.h>

// No Fusion SDK types cross the native archive boundary.
@protocol OFENeoPicResources
- (NSData*)loadResourceData:(NSString*)path;
@end

typedef struct {
    uint64_t token;
    int info[13];
    float transform[3];
} OFENeoPicFrame;

typedef struct {
    uint64_t token;
    int width, height;
} OFENeoPicTexture;

@interface OFENeoPic : NSObject
- (int64_t)create:(NSString*)name library:(BOOL)library keep:(BOOL)keep filter:(BOOL)filter
           anchor:(int)anchor clean:(BOOL)clean limit:(int)limit;
- (void)close:(int64_t)object;
- (int)tick:(int64_t)object resources:(id<OFENeoPicResources>)resources;
- (void)change:(int64_t)object action:(int)op peer:(int64_t)peer path:(NSString*)path
           key:(NSString*)key list:(NSString*)list x:(double)x y:(double)y z:(double)z
     resources:(id<OFENeoPicResources>)resources;
- (OFENeoPicTexture)effectImage:(int64_t)object peer:(int64_t)peer parameter:(int)index
                           path:(NSString*)path key:(NSString*)key resources:(id<OFENeoPicResources>)resources;
- (void)clearEffectImage:(int64_t)object parameter:(int)index;
- (OFENeoPicFrame)frame:(int64_t)object x:(int)x y:(int)y windowX:(int)wx windowY:(int)wy rgba:(int)rgba;
- (BOOL)upload:(int64_t)object token:(uint64_t)token rgba:(void*)buffer capacity:(size_t)capacity
   premultiply:(BOOL)premultiply;
- (BOOL)condition:(int64_t)object op:(int)op name:(NSString*)name;
- (double)number:(int64_t)object op:(int)op;
- (NSString*)text:(int64_t)object op:(int)op;
@end
