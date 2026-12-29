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

@class UIImage;
@interface OFENeoPic : NSObject
- (int)publishImage:(UIImage*)image;
- (int)publishList:(NSArray<NSString*>*)names;
- (void)releaseHandle:(int)handle;
- (UIImage*)imageForHandle:(int)handle;
- (int)eventStep:(int64_t)object begin:(BOOL)begin;
- (int)coordinate:(int64_t)object op:(int)op value:(int)value real:(BOOL)real origin:(int)origin extent:(int)extent;
- (int)imageHandle:(int64_t)object op:(int)op path:(NSString*)path key:(NSString*)key
         resources:(id<OFENeoPicResources>)resources;
- (NSData*)backdrop:(int64_t)object geometry:(int*)geometry premultiply:(BOOL)premultiply;
- (BOOL)save:(int64_t)object op:(int)op path:(NSString*)path key:(NSString*)key output:(NSString*)output
       width:(int)width height:(int)height resources:(id<OFENeoPicResources>)resources;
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
- (OFENeoPicFrame)frame:(int64_t)object x:(int)x y:(int)y windowX:(int)wx windowY:(int)wy rgba:(int)rgba flip:(int*)flip;
- (BOOL)upload:(int64_t)object token:(uint64_t)token rgba:(void*)buffer capacity:(size_t)capacity
   premultiply:(BOOL)premultiply;
- (BOOL)condition:(int64_t)object op:(int)op name:(NSString*)name;
- (double)number:(int64_t)object op:(int)op;
- (NSString*)text:(int64_t)object op:(int)op;
@end
