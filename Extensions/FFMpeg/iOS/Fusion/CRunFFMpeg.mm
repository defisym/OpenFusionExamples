#import "CRunFFMpeg.h"
#import <OFEVideo/OFEVideoPlayer.h>
#import <objc/runtime.h>
#import "CActExtension.h"
#import "CCndExtension.h"
#import "CExtension.h"
#import "CFile.h"
#import "CRun.h"
#import "CRunApp.h"
#import "CRCom.h"
#import "CRSpr.h"
#import "CRenderer.h"
#import "CImage.h"
#import "CBitmap.h"
#import "CValue.h"

@implementation CRunFFMpeg {
    OFEVideoPlayer *_player;
    OFEVideoOptions *_options;
    CImage *_image;
    CBitmap *_bitmap;
    NSData *_shown;
    NSString *_name;
    int _width, _height, _volume;
    float _tempo;
    BOOL _stretch, _autoplay, _loop, _cache, _playing, _finished, _hidden, _suspended;
}
- (int)getNumberOfConditions { return 8; }
- (BOOL)createRunObject:(CFile *)file withCOB:(CCreateObjectInfo *)cob andVersion:(int)version {
    _options = [OFEVideoOptions new]; _name = @""; _tempo = 1; _volume = 100;
    _width = (unsigned short)[file readAShort]; _height = (unsigned short)[file readAShort];
    [file readAByte];
    _stretch = [file readAByte]; _autoplay = [file readAByte]; _loop = [file readAByte];
    _options.threads = [file readAInt]; [file readAInt];
    _options.accurate = [file readAByte]; _cache = [file readAByte]; [file skipBytes:2];
    BOOL hw = [file readAInt] != 0; _options.mute = [file readAByte];
    BOOL copy = [file readAByte]; [file readAByte];
    _options.hardware = hw || copy;
    _options.waitForFirstFrame = version < 2 || [file readAByte] != 0;
    ho->hoImgWidth = _width; ho->hoImgHeight = _height;
    return YES;
}
- (NSMutableDictionary *)cache {
    static char key;
    NSMutableDictionary *cache = objc_getAssociatedObject(rh->rhApp, &key);
    if (!cache) {
        cache = [NSMutableDictionary dictionary];
        objc_setAssociatedObject(rh->rhApp, &key, cache, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    return cache;
}
- (void)closePlayer {
    [_player release]; _player = nil;
    [_shown release]; _shown = nil;
    [_image release]; _image = nil;
    [_bitmap release]; _bitmap = nil;
    _playing = NO; _finished = NO; _hidden = NO;
}
- (NSData *)resource:(NSString *)path password:(NSString *)password error:(NSError **)error {
    NSArray *key = @[path, password];
    NSData *data = _cache ? [self cache][key] : nil;
    if (data) return data;
    NSURL *url = [NSURL URLWithString:path];
    NSString *scheme = url.scheme.lowercaseString;
    if ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]) {
        data = [NSData dataWithContentsOfURL:url options:0 error:error];
    } else if ([NSFileManager.defaultManager fileExistsAtPath:path]) {
        data = [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:error];
    } else {
        data = [rh->rhApp loadResourceData:path];
    }
    if (data && password.length) data = [OFEVideoPlayer decryptData:data password:password error:error];
    if (data && _cache) [self cache][key] = data;
    return data;
}
- (void)sizeImage {
    ho->hoImgWidth = _stretch ? _width : _player.width;
    ho->hoImgHeight = _stretch ? _height : _player.height;
    ho->hoImgXSpot = ho->hoImgYSpot = 0;
}
- (void)open:(NSString *)name password:(NSString *)password position:(int)ms {
    [self closePlayer];
    NSString *newName = [name copy];
    [_name release]; _name = newName ?: @"";
    password = password ?: @"";
    NSString *path = _name;
    NSURL *url = [NSURL URLWithString:_name];
    if (url.isFileURL) path = url.path;
    BOOL stream = [_name containsString:@"://"] && !url.isFileURL;
    BOOL direct = !_cache && !password.length && (stream || [NSFileManager.defaultManager fileExistsAtPath:path]);
    NSError *error = nil;
    NSData *data = direct ? nil : [self resource:path password:password error:&error];
    if (data || direct) _player = [[OFEVideoPlayer alloc] initWithPath:path data:data options:_options
        position:MAX(0, ms) error:&error];
    _playing = _autoplay;
    [_player setVolume:_volume];
    if (!_player || ![_player setTempo:_tempo error:&error] || ![_player play:_playing && !_suspended error:&error]) {
        [self closePlayer];
        NSLog(@"FFMpeg open: %@", error.localizedDescription ?: @"Video resource could not be opened");
        [ho generateEvent:5 withParam:0]; return;
    }
    [self sizeImage];
}
- (int)handleRunObject {
    if (!_player) return 0;
    NSError *error = nil;
    BOOL opening = _player.opening;
    OFEVideoTick tick = [_player tick:&error];
    if (tick == OFEVideoFrame) { _hidden = NO; [self sizeImage]; }
    if (tick == OFEVideoError) {
        NSLog(@"FFMpeg: %@", error); [self closePlayer];
        if (opening) [ho generateEvent:5 withParam:0];
    } else if (tick == OFEVideoEnd && !_finished) {
        _finished = YES;
        if (_loop && [_player seek:0 flags:1 accurate:_options.accurate error:&error]) _finished = NO;
        else { _playing = NO; [_player play:NO error:nullptr]; }
        [ho generateEvent:4 withParam:0];
    }
    return REFLAG_DISPLAY;
}
- (void)displayRunObject:(CRenderer *)renderer {
    NSData *frame = _player.rgba;
    if (!frame || _hidden) return;
    int w = _player.width, h = _player.height;
    if (_shown != frame) {
        if (!_bitmap || _bitmap->width != w || _bitmap->height != h) {
            [_bitmap release]; [_image release];
            _bitmap = [[CBitmap alloc] initWithoutContext:w withHeight:h];
            _image = [[CImage alloc] initWithWidth:w andHeight:h];
        }
        for (int y = 0; y < h; ++y)
            memcpy(_bitmap->data + (size_t)y*w, (const char *)frame.bytes + (size_t)y*_player.rowBytes, (size_t)w*4);
        [_image loadBitmap:_bitmap];
        [_shown release]; _shown = [frame retain];
    }
    float sx = _stretch ? (float)_width/w : ho->roc->rcScaleX;
    float sy = _stretch ? (float)_height/h : ho->roc->rcScaleY;
    renderer->renderScaledRotatedImage(_image, ho->roc->rcAngle, sx, sy, 0, 0,
        ho->hoX-rh->rhWindowX, ho->hoY-rh->rhWindowY, w, h, ho->ros->rsEffect, ho->ros->rsEffectParam);
}
- (void)pauseRunObject { _suspended = YES; [_player play:NO error:nullptr]; }
- (void)continueRunObject { _suspended = NO; [_player play:_playing error:nullptr]; }
- (void)destroyRunObject:(BOOL)fast { [self closePlayer]; }
- (void)dealloc {
    [self closePlayer]; [_options release]; [_name release]; [super dealloc];
}
- (BOOL)condition:(int)n withCndExtension:(CCndExtension *)c {
    switch (n) {
        case 0: return _player != nil;
        case 1: return _playing && !_finished;
        case 2: return _loop;
        case 3: return _finished;
        case 4: case 5: return [_name isEqualToString:[c getParamExpString:rh withNum:0]];
        case 6: return _player.hardware;
        case 7: return _options.hardware;
    }
    return NO;
}
- (void)action:(int)n withActExtension:(CActExtension *)a {
    auto number = [&](int i) { return [a getParamExpression:rh withNum:i]; };
    auto string = [&](int i) { return [a getParamExpString:rh withNum:i] ?: @""; };
    NSError *error = nil;
    switch (n) {
        case 0: case 12: {
            NSString *name = string(0), *key = string(1);
            [self open:name password:key position:n == 12 ? number(2) : 0]; break;
        }
        case 1: [self closePlayer]; break;
        case 2: case 3:
            _playing = _player && n == 2; if (_playing) _hidden = NO;
            [_player play:_playing && !_suspended error:&error]; break;
        case 4: _volume = MAX(0, MIN(100, number(0))); [_player setVolume:_volume]; break;
        case 5: _loop = number(0) != 0; break;
        case 6: case 7: {
            int ms = number(0), flags = n == 7 ? number(1) : 1;
            if ([_player seek:ms flags:flags accurate:_options.accurate error:&error]) _finished = _hidden = NO;
            break;
        }
        case 8: _options.threads = MAX(0, MIN(16, number(0))); break;
        case 9: _options.accurate = number(0) != 0; break;
        case 10: {
            NSString *name = string(0), *key = string(1);
            if (_cache) [self resource:name password:key error:&error]; break;
        }
        case 11: {
            NSString *name = string(0); if (!_cache) break;
            NSMutableDictionary *cache = [self cache];
            for (NSArray *key in cache.allKeys)
                if (!name.length || [key.firstObject isEqual:name]) [cache removeObjectForKey:key];
            break;
        }
        case 13: _options.hardware = [string(0) caseInsensitiveCompare:@"videotoolbox"] == NSOrderedSame; break;
        case 14: _width = MAX(0, number(0)); _height = MAX(0, number(1)); _stretch = YES; [self sizeImage]; break;
        case 15: {
            float speed = [a getParamExpDouble:rh withNum:0];
            if (speed > 0 && speed <= 32 && (!_player || [_player setTempo:speed error:&error])) _tempo = speed;
            break;
        }
        case 16: _options.mute = number(0) != 0; break;
        case 17: _options.videoCodec = string(0); _options.audioCodec = string(1); break;
        case 18: if (!_playing) _hidden = YES; break;
        case 19: if (number(0)) _options.hardware = YES; break;
    }
    if (error) NSLog(@"FFMpeg: %@", error);
}
- (CValue *)expression:(int)n {
    switch (n) {
        case 0: return [rh getTempString:_name];
        case 1: return [rh getTempValue:_player ? (int)_player.position : -1];
        case 2: return [rh getTempValue:_player ? (int)_player.duration : -1];
        case 3: return [rh getTempValue:_volume];
        case 4: [ho getExpParam]; return [rh getTempValue:0];
        case 5: [ho getExpParam]; [ho getExpParam]; return [rh getTempValue:0];
        case 6: return [rh getTempValue:_player != nil];
        case 7: return [rh getTempValue:_playing && !_finished];
        case 8: return [rh getTempValue:_loop];
        case 9: return [rh getTempValue:_finished];
        case 10: return [rh getTempValue:_player.hardware];
        case 11: return [rh getTempString:@"videotoolbox"];
        case 12: return [rh getTempString:_options.hardware ? @"videotoolbox" : @"none"];
        case 13: return [rh getTempDouble:_tempo];
        case 14: return [rh getTempString:_options.videoCodec];
        case 15: return [rh getTempString:_options.audioCodec];
        case 16: return [rh getTempValue:_options.threads];
        default: return [rh getTempValue:0];
    }
}
@end
