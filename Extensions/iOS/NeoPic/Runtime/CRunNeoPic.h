#import "CRunExtension.h"
@class OFENeoPic, CImage;

@interface CRunNeoPic : CRunExtension {
    OFENeoPic* engine;
    int64_t object;
    BOOL library, displayed, callback;
    CImage* image;
    uint64_t imageToken;
    NSMutableDictionary* samplers;
}
- (OFENeoPic*)sharedRuntime;
@end
