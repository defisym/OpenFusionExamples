#include "FuncABI.h"
#include <cassert>
#include <cstring>
#include <string>

namespace {
constexpr int A = OFE_FUNC_ACTION, C = OFE_FUNC_CONDITION, E = OFE_FUNC_EXPRESSION;
struct Arg : OFEFuncArg {
    Arg(double v) : OFEFuncArg{nullptr,0,v} {}
    template<size_t N> Arg(const char16_t (&s)[N])
        : OFEFuncArg{reinterpret_cast<const uint16_t*>(s), N-1, 0} {}
};
struct Test {
    uint64_t id = ofe_func_create();
    std::u16string text;
    int events = 0;
    bool cancel = false;
    ~Test() { ofe_func_destroy(id); }
    static void receive(void* p,const uint16_t* value,uint32_t n) {
        static_cast<Test*>(p)->text.assign(value,value+n);
    }
    static int fire(void* p,int code) {
        auto& t = *static_cast<Test*>(p);
        assert(code == 0);
        ++t.events;
        if (t.cancel) { ofe_func_destroy(t.id); return 0; }
        assert(t.run(C,0,{u"fn"}) && !t.run(C,0,{u"FN"}));
        if (t.run(E,6,{u"fn"}) == 2) {
            assert(!t.run(C,4,{u"x"}));
            t.run(A,6,{u"1||abc|"});
            return 1;
        }
        assert(t.run(E,7)==2 && t.run(E,2,{0})==1.25);
        t.run(E,31); assert(t.text==u"|1.25||\U0001f33a|");
        t.run(A,5,{u"x",u"hello"});
        t.run(A,2,{u"fn",u"",1});
        t.run(E,15,{u"x"}); assert(t.text==u"hello");
        assert(t.run(E,8)==2 && t.run(C,6,{0}) && !t.run(C,6,{1}));
        t.run(A,14,{3.5});
        if (t.run(E,16,{u"fn"})==1) t.run(A,8,{u"fn"});
        return 1;
    }
    double run(int group,int ace,std::initializer_list<Arg> args={}) {
        OFEFuncArg input[5]{};
        int i=0;
        for(auto a:args) input[i++]=a;
        assert(std::strlen(ofe_func_signature(group,ace))==args.size()+1);
        double n;
        int ok=ofe_func_invoke(id,group,ace,input,this,fire,receive,&n);
        assert(ok == !cancel);
        return n;
    }
};
}
int main() {
    Test t;
    t.run(A,17,{u"global",-1.25});
    assert(t.run(C,14,{u"global"}) && !Test().run(C,14,{u"global"}));
    t.run(E,18,{u"global"}); assert(t.text==u"-1.25");
    t.run(A,16,{u"g",u"a\0b\U0001f33a"});
    t.run(E,18,{u"g"}); assert(t.text==std::u16string(u"a\0b\U0001f33a",5));
    t.run(A,2,{u"fn",u"|1.25||\U0001f33a|",12});
    assert(t.events==4 && t.run(E,4,{2})==3.5 && t.run(E,7)==-1);
    assert(t.run(E,9,{0,1,5.25})==5.25 && t.run(E,20,{1,1.0000005}));
    assert(t.run(E,25,{1,-1})==0 && t.run(E,23,{0,1})==0 && t.run(E,24,{0,1})==1);
    t.run(E,10,{1,u"yes",u"no"}); assert(t.text==u"yes");
    t.run(A,2,{u"fn",u"",0}); assert(t.events==4 && t.run(E,8)==0);
    t.run(A,3,{0,u"skip",u"",u"fn",u"|1.25||\U0001f33a|"}); assert(t.events==6);
    t.cancel=true;
    t.run(A,2,{u"fn",u"",500}); assert(t.events==7);
    t.run(E,8);
    assert(!ofe_func_signature(E,32) && !ofe_func_signature(A,-1));
}
