#import "CRunExtension.h"
#include "FuncABI.h"
@class CObject, CFile, CCreateObjectInfo, CActExtension, CCndExtension, CValue;

@interface CRunFunc : CRunExtension {
@public
    uint64_t funcHandle;
    BOOL keepScope;
    void *savedScopes, *iteration;
}
-(int)getNumberOfConditions;
-(BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version;
-(void)destroyRunObject:(BOOL)fast;
-(int)handleRunObject;
-(BOOL)condition:(int)code withCndExtension:(CCndExtension*)cnd;
-(void)action:(int)code withActExtension:(CActExtension*)act;
-(CValue*)expression:(int)code;
@end

@interface CRunFunc (Platform)
-(int)funcAlpha:(CObject*)object;
-(void)setFuncEffect:(CObject*)object alpha:(BOOL)alpha value:(int)value;
@end
