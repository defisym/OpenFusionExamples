#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <OFEVideo/OFEVideoPlayer.h>

@interface Viewer : UIViewController <UIDocumentPickerDelegate>
@end

@implementation Viewer {
    UIImageView *_picture;
    UILabel *_status;
    UISwitch *_hardware, *_wait;
    UIButton *_pause;
    CADisplayLink *_display;
    OFEVideoPlayer *_player;
    NSURL *_url, *_grant;
    BOOL _wantsPlay, _finished, _background, _testing;
    NSInteger _stage;
    CFTimeInterval _heldSince;
    NSData *_heldFrame;
    NSString *_firstBackend;
}
- (UIButton *)button:(NSString *)title action:(SEL)action {
    UIButton *button = [UIButton buttonWithType:UIButtonTypeSystem];
    [button setTitle:title forState:UIControlStateNormal];
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    return button;
}
- (UIStackView *)row:(NSArray *)items {
    UIStackView *row = [[UIStackView alloc] initWithArrangedSubviews:items];
    row.spacing = 12; row.alignment = UIStackViewAlignmentCenter;
    return row;
}
- (UILabel *)label:(NSString *)text {
    UILabel *label = [UILabel new]; label.text = text; return label;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.systemBackgroundColor;
    _picture = [UIImageView new]; _picture.backgroundColor = UIColor.blackColor;
    _picture.contentMode = UIViewContentModeScaleAspectFit;
    _status = [self label:@""]; _status.numberOfLines = 0;
    _hardware = [UISwitch new]; _wait = [UISwitch new];
    _hardware.on = _wait.on = YES;
    for (UISwitch *toggle in @[_hardware, _wait])
        [toggle addTarget:self action:@selector(reopen) forControlEvents:UIControlEventValueChanged];
    _pause = [self button:@"暂停" action:@selector(pauseOrPlay)];
    UIStackView *layout = [[UIStackView alloc] initWithArrangedSubviews:@[_picture, _status,
        [self row:@[[self label:@"优先 VideoToolbox"], _hardware]],
        [self row:@[[self label:@"等待首帧"], _wait]],
        [self row:@[[self button:@"播放示例" action:@selector(sample)],
                    [self button:@"选择视频" action:@selector(pick)], _pause]]]];
    layout.axis = UILayoutConstraintAxisVertical; layout.spacing = 10;
    layout.translatesAutoresizingMaskIntoConstraints = NO;
    [self.view addSubview:layout];
    UILayoutGuide *guide = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[[layout.leadingAnchor constraintEqualToAnchor:guide.leadingAnchor constant:12],
        [layout.trailingAnchor constraintEqualToAnchor:guide.trailingAnchor constant:-12],
        [layout.topAnchor constraintEqualToAnchor:guide.topAnchor constant:10],
        [layout.bottomAnchor constraintEqualToAnchor:guide.bottomAnchor constant:-10]]];
    _testing = [NSProcessInfo.processInfo.arguments containsObject:@"--verify"];
    _wantsPlay = YES;
    _display = [CADisplayLink displayLinkWithTarget:self selector:@selector(step)];
    [_display addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    NSNotificationCenter *nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:self selector:@selector(background) name:UIApplicationDidEnterBackgroundNotification object:nil];
    [nc addObserver:self selector:@selector(foreground) name:UIApplicationWillEnterForegroundNotification object:nil];
    [self sample];
}
- (void)publishTest:(BOOL)success message:(NSString *)message {
    if (!_testing) return;
    NSDictionary *result = @{@"passed": @(success), @"message": message, @"firstBackend": _firstBackend ?: @"",
                              @"stage": @(_stage)};
    NSURL *documents = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject;
    [result writeToURL:[documents URLByAppendingPathComponent:@"probe.plist"] atomically:YES];
    _testing = NO;
}
- (void)failure:(NSError *)error {
    _player = nil;
    _status.text = error.localizedDescription ?: @"视频播放失败";
    [self publishTest:NO message:_status.text];
}
- (void)paint {
    CGImageRef frame = [_player copyImage];
    if (frame) { _picture.image = [UIImage imageWithCGImage:frame]; CGImageRelease(frame); }
}
- (void)status {
    NSString *backend = _player.hardware ? @"VideoToolbox" : @"FFmpeg 软件解码";
    NSString *state = _finished ? @"播放完毕" : (_wantsPlay ? @"播放中" : @"已暂停");
    _status.text = [NSString stringWithFormat:@"%@ · %d × %d · %@", backend, _player.width, _player.height, state];
    [_pause setTitle:(_wantsPlay && !_finished ? @"暂停" : @"播放") forState:UIControlStateNormal];
}
- (BOOL)applyState {
    NSError *error = nil;
    if (![_player play:_wantsPlay && !_background && !_finished error:&error]) { [self failure:error]; return NO; }
    [self status]; return YES;
}
- (BOOL)sampleHasColor {
    NSData *rgba = _player.rgba;
    const unsigned char *pixels = rgba.bytes;
    for (NSUInteger i = 0; i + 3 < rgba.length; i += 64) {
        if (MAX(pixels[i], MAX(pixels[i+1], pixels[i+2])) -
            MIN(pixels[i], MIN(pixels[i+1], pixels[i+2])) > 80) return YES;
    }
    return NO;
}
- (void)openData:(NSData *)data {
    _player = nil; _picture.image = nil; _finished = NO;
    OFEVideoOptions *opt = [OFEVideoOptions new];
    opt.hardware = _hardware.on; opt.waitForFirstFrame = _wait.on;
    NSError *error = nil;
    _player = [[OFEVideoPlayer alloc] initWithPath:_url.path data:data options:opt position:0 error:&error];
    if (!_player) { [self failure:error]; return; }
    [self paint];
    if (_testing && opt.waitForFirstFrame && (!_picture.image || ![self sampleHasColor] || _player.opening || _player.position != 0)) {
        [self publishTest:NO message:@"Synchronous opening did not present frame zero"]; return;
    }
    [self applyState];
}
- (void)reopen { [self openData:nil]; }
- (void)sample {
    _player = nil;
    [_grant stopAccessingSecurityScopedResource]; _grant = nil;
    _url = [NSBundle.mainBundle URLForResource:@"video" withExtension:@"mp4"];
    [self reopen];
}
- (void)pick {
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc]
        initForOpeningContentTypes:@[UTTypeMovie, UTTypeVideo] asCopy:NO];
    picker.delegate = self; [self presentViewController:picker animated:YES completion:nil];
}
- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    if (!urls.count) return;
    _player = nil;
    [_grant stopAccessingSecurityScopedResource]; _grant = nil;
    _url = urls.firstObject;
    if ([_url startAccessingSecurityScopedResource]) _grant = _url;
    [self reopen];
}
- (void)pauseOrPlay {
    if (_finished) { _wantsPlay = YES; [self reopen]; return; }
    _wantsPlay = !_wantsPlay; if (_player) [self applyState];
}
- (void)background { _background = YES; if (_player) [self applyState]; }
- (void)foreground { _background = NO; if (_player) [self applyState]; }
- (void)step {
    if (!_player || _background || _finished) return;
    NSError *error = nil;
    OFEVideoTick tick = [_player tick:&error];
    if (tick == OFEVideoError) { [self failure:error]; return; }
    if (tick == OFEVideoFrame) [self paint];
    if (tick == OFEVideoEnd) { _finished = YES; [self applyState]; }
    if (!_testing) return;
    if (_stage == 0 && tick == OFEVideoEnd) {
        if (!_picture.image) { [self publishTest:NO message:@"Missing opening image"]; return; }
        _firstBackend = _player.hardware ? @"VideoToolbox" : @"FFmpeg";
        _hardware.on = _wait.on = NO; _wantsPlay = NO; _stage = 1;
        NSData *encrypted = [NSData dataWithContentsOfURL:[NSBundle.mainBundle URLForResource:@"video" withExtension:@"enc"]];
        NSData *plain = [OFEVideoPlayer decryptData:encrypted password:@"1234567890abcdef" error:&error];
        if (!plain || ![plain isEqualToData:[NSData dataWithContentsOfURL:_url]]) { [self failure:error]; return; }
        [self openData:plain];
    } else if (_stage == 1 && !_player.opening) {
        if (!_picture.image || ![self sampleHasColor] || _player.hardware || _player.position != 0) {
            [self publishTest:NO message:@"Deferred paused opening failed"]; return;
        }
        _heldFrame = _player.rgba; _heldSince = CACurrentMediaTime(); _stage = 2;
    } else if (_stage == 2 && CACurrentMediaTime() - _heldSince > 0.4) {
        if (_player.position != 0 || _player.rgba != _heldFrame) {
            [self publishTest:NO message:@"Paused preview advanced"]; return;
        }
        _wantsPlay = YES; _stage = 3; [self applyState];
    } else if (_stage == 3 && tick == OFEVideoFrame) {
        if (_player.position != 0) { [self publishTest:NO message:@"First playback frame skipped"]; return; }
        if (![_player seek:1000 flags:1 accurate:YES error:&error]) { [self failure:error]; return; }
        if (_player.position < 950 || _player.position > 1050) { [self publishTest:NO message:@"Seek timestamp"]; return; }
        [self paint]; _stage = 4;
    } else if (_stage == 4 && tick == OFEVideoEnd) {
        [self publishTest:YES message:@"Rendered, paused at zero, resumed, sought and drained both inputs"];
    }
}
@end

@interface App : UIResponder <UIApplicationDelegate>
@property(nonatomic, strong) UIWindow *window;
@end
@implementation App
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [Viewer new]; [self.window makeKeyAndVisible]; return YES;
}
@end

int main(int argc, char *argv[]) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(App.class)); }
}
