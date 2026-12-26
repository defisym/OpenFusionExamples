// Run as a host test with the shared Encryption runtime, OpenType and GLES 3.
// No GL calls are required for layout, events or formatted expressions.
#include "NeoStrRuntime.h"
#include <cassert>
#include <cstring>
#include <string>
#include <cstdio>

static NeoStrString16 str(std::u16string_view value) {
    return {reinterpret_cast<const uint16_t*>(value.data()), uint32_t(value.size())};
}
struct Test {
    NeoStrInstance* object = nullptr;
    std::u16string output;
    int events[3]{};
    NeoStrHost host{this, event, nullptr, nullptr, nullptr, string};
    static void string(void* data, NeoStrString16 text) {
        auto& out = static_cast<Test*>(data)->output;
        out.resize(text.size);
        if (text.size) std::memcpy(out.data(), text.data, text.size * 2);
    }
    static void event(void* data, int32_t code) {
        auto& test = *static_cast<Test*>(data);
        ++test.events[code];
        if (!code) {
            assert(test.call(NS_EXPRESSION,28)==1);
            test.call(NS_ACTION,19,7,32,1);
        } else {
            assert(test.call(NS_EXPRESSION,38)==1);
            test.call(NS_EXPRESSION,39);
            assert(test.output==u"ok");
            assert(test.call(NS_CONDITION,code,0,0,0,u"name"));
        }
    }
    double call(int op, int id, double a=0, double b=0, double c=0, std::u16string_view text={}) {
        NeoStrArgs args{{a,b,c},{str(text),{}}};
        return NeoStr_Call(object,&host,op,id,&args);
    }
};
int main(int argc,char** argv) {
    assert(argc==2);
    uint8_t data[228]{};
    data[1]=3; data[2]=220; data[4]=12; data[5]=34; data[6]=56;
    data[12]=42; data[40]='A'; data[132]=4; data[134]=6; data[140]=4;
    data[162]=128; data[163]=63; data[168]=7; data[174]=4;
    auto app=NeoStr_CreateApp();
    assert(app && !NeoStr_Create(app,data,227,{}));
    Test t;
    t.object=NeoStr_Create(app,data,228,str(u"first"));
    assert(t.object && NeoStr_Font(t.object,&t.host,argv[1],nullptr,0,{},-1));
    assert(NeoStr_Font(t.object,&t.host,argv[1],nullptr,0,{},0) && !t.output.empty());
    NeoStrView v{};
    assert(NeoStr_View(t.object,&v) && v.hotX==384 && v.hotY==110 && v.rgb==0x0c2238);
    t.call(NS_ACTION,34,0,0,0,u"Title=[B]");
    t.call(NS_EXPRESSION,24,-1,0,0,u"[Title]test[/Title]");
    assert(t.output==u"test");
    t.call(NS_EXPRESSION,31,1,-1,0,u"[B]\U00020000x");
    assert(t.output==u"[B]\U00020000");
    t.call(NS_ACTION,18,42,0,0,u"icon");
    t.call(NS_ACTION,1,0,0,0,u"[Tag=name,ok][B]A\U00020000[/B][ICon=1]月光");
    t.call(NS_ACTION,23);
    assert(t.events[0]==1 && t.events[1]==1 && t.events[2]==1);
    assert(t.call(NS_EXPRESSION,28)==-1 && t.call(NS_EXPRESSION,38)==-1);
    assert(t.call(NS_EXPRESSION,5)>30);
    assert(t.call(NS_EXPRESSION,17,1)==t.call(NS_EXPRESSION,17,2));
    const double x=t.call(NS_EXPRESSION,17,3);
    t.call(NS_ACTION,33,0.125,0);
    assert(t.call(NS_EXPRESSION,17,3)==x-97 && t.events[1]==1);
    t.call(NS_ACTION,27,0,0,0,u"{} {}");
    t.call(NS_ACTION,28,0,0,0,u"値");
    t.call(NS_ACTION,29,1.25,0,0,u"{:.2f}");
    t.call(NS_EXPRESSION,37);
    assert(t.output==u"値 1.25");
    NeoStr_Destroy(t.object);
    t.object=NeoStr_Create(app,data,228,str(u"reuse"));
    NeoStr_DestroyApp(app);
    assert(t.call(NS_EXPRESSION,5)>0);
    NeoStr_Destroy(t.object);
    std::puts("NeoStr runtime ABI passed");
}
