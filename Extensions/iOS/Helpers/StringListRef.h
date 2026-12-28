#pragma once
#import "CExtension.h"
#import "CObject.h"

// The Fusion fixed value locates the owner, never a native vector address.
@protocol OFEStringListRef
- (NSArray<NSString*>*)ofeStrings;
@end

static inline NSArray<NSString*>* OFEResolveStringList(CExtension* caller, int ref) {
    CObject* object = [caller getObjectFromFixed:ref];
    if (![object isKindOfClass:[CExtension class]] || [object fixedValue] != ref ||
        (object->hoFlags & HOF_DESTROYED)) return nil;
    id owner = ((CExtension*)object)->ext;
    return [owner conformsToProtocol:@protocol(OFEStringListRef)] ? [owner ofeStrings] : nil;
}
