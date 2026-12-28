#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

typedef NS_OPTIONS(NSInteger, OFEVideoTick) {
    OFEVideoIdle = 0, OFEVideoFrame = 1, OFEVideoEnd = 2, OFEVideoLooped = 4, OFEVideoError = 8
};

@interface OFEVideoOptions : NSObject
@property(nonatomic) BOOL hardware, mute, accurate, loop;
@property(nonatomic) int threads;
@property(nonatomic, copy) NSString *videoCodec, *audioCodec;
// Call only on the per-open options snapshot, never on shared preferences.
- (void)cancelOpening;
@end

// Control and presentation belong to the calling thread. The core owns decode workers.
@interface OFEVideoPlayer : NSObject
- (instancetype)initWithPath:(NSString *)path data:(NSData *)data options:(OFEVideoOptions *)options
                   position:(int64_t)ms error:(NSError **)error;
- (instancetype)initWithPath:(NSString *)path data:(NSData *)data password:(NSString *)password
                    options:(OFEVideoOptions *)options position:(int64_t)ms error:(NSError **)error;
+ (NSData *)decryptData:(NSData *)data password:(NSString *)password error:(NSError **)error;
@property(nonatomic, readonly) NSData *rgba;
@property(nonatomic, readonly) int width, height, rowBytes;
@property(nonatomic, readonly) BOOL hardware;
@property(nonatomic, readonly) int64_t position, duration;
- (CGImageRef)copyImage CF_RETURNS_RETAINED;
- (BOOL)play:(BOOL)play error:(NSError **)error;
- (void)setVolume:(int)volume;
- (BOOL)setTempo:(float)tempo error:(NSError **)error;
- (BOOL)seek:(int64_t)ms flags:(int)flags accurate:(BOOL)accurate error:(NSError **)error;
- (OFEVideoTick)tick:(NSError **)error;
@end
