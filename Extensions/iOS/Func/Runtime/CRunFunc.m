#import <UIKit/UIKit.h>

#ifdef __cplusplus
extern "C"
#endif
void ofe_func_message(NSString* message) {
    for (UIScene* scene in [UIApplication sharedApplication].connectedScenes) {
        if (scene.activationState != UISceneActivationStateForegroundActive ||
            ![scene isKindOfClass:[UIWindowScene class]]) continue;
        UIViewController* host = ((UIWindowScene*)scene).keyWindow.rootViewController;
        if (!host) continue;
        while (host.presentedViewController) host = host.presentedViewController;
        UIAlertController* alert = [UIAlertController alertControllerWithTitle:@"Alert"
            message:message.length ? message : @"Message" preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]];
        [host presentViewController:alert animated:YES completion:nil];
        return;
    }
}
