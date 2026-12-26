#import "CRunFunc.h"
#import "RuntimeAPI.h"
#include <cassert>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#if !TARGET_OS_IPHONE
extern "C" void ofe_func_message(NSString*) {}
#endif
static int events;

static void act(CRunFunc* f, int code, NSArray* values) {
    CActExtension* a = [[CActExtension alloc] init];
    a->parameters = values;
    [a prepare];
    [f action:code withActExtension:a];
    [a release];
}

static CValue* expr(CRunFunc* f, int code, NSArray* values) {
    f->ho->parameters = values;
    f->ho->nextParameter = 0;
    CValue* result = [f expression:code];
    assert(f->ho->nextParameter == values.count);
    return result;
}

static void event(void* p, int code) {
    auto* f = (CRunFunc*)p;
    ++events;
    assert(code == 0);
    auto* c = [[CCndExtension alloc] init];
    c->parameters = @[@"fn"];
    assert([f condition:0 withCndExtension:c]);
    [c release];
    if ([expr(f,6,@[@"fn"]) getInt] == 2) {
        act(f,6,@[@"1|2"]);
        return;
    }
    assert([expr(f,7,@[]) getInt] == 2);
    assert([[expr(f,3,@[@0]) getString] isEqualToString:@"🌺"]);
    act(f,12,@[@"x",@2.25]);
    act(f,2,@[@"fn",@"",@1]);
    assert([expr(f,14,@[@"x"]) getDouble] == 2.25);
    assert([expr(f,8,@[]) getInt] == 2);
    act(f,14,@[@1.5]);
    if ([expr(f,16,@[@"fn"]) getInt] == 1) act(f,8,@[@"fn"]);
}

int main() {
    @autoreleasepool {
        CRunFunc* f = [[CRunFunc alloc] init];
        f->rh = [[CRun alloc] init];
        f->ho = [[CExtension alloc] init];
        f->ho->event = event;
        f->ho->context = f;
        CFile* file = [[CFile alloc] init];
        file->byte = 1;
        assert([f createRunObject:file withCOB:nil andVersion:1]);
        act(f,17,@[@"g",@(-1.25)]);
        act(f,2,@[@"fn",@"|🌺||ok|",@10]);
        assert(events == 4 && [expr(f,8,@[]) getInt] == 3);
        assert([[expr(f,5,@[@2]) getString] isEqualToString:@"1.5"]);
        assert([expr(f,17,@[@"g"]) getDouble] == -1.25);
        assert([expr(f,9,(@[@0,@1,@2.75])) getDouble] == 2.75);
        assert([[expr(f,10,(@[@1,@"a",@"b"])) getString] isEqualToString:@"a"]);
        [f destroyRunObject:NO];
        [f destroyRunObject:NO];
        [file release]; [f->ho release]; [f->rh release]; [f release];
    }
}
