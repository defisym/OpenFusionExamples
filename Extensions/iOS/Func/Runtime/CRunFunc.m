#import <UIKit/UIKit.h>

#ifdef __cplusplus
extern "C"
#endif
void ofe_func_message(NSString* message) {
    UIApplication* app = [UIApplication sharedApplication];
    UIViewController* host = nil;
    for (UIScene* scene in app.connectedScenes) {
        if (scene.activationState != UISceneActivationStateForegroundActive ||
            ![scene isKindOfClass:[UIWindowScene class]]) continue;
        host = ((UIWindowScene*)scene).keyWindow.rootViewController;
        if (host) break;
    }
    // Older Fusion exports still use a single app-delegate window.
    if (!host && [app.delegate respondsToSelector:@selector(window)])
        host = app.delegate.window.rootViewController;
    if (!host) return;
    while (host.presentedViewController) host = host.presentedViewController;
    UIAlertController* alert = [UIAlertController alertControllerWithTitle:@"Alert"
        message:message.length ? message : @"Message" preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]];
    [host presentViewController:alert animated:YES completion:nil];
}
