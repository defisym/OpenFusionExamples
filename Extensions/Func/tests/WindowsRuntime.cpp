// Compile with the x86 MSVC tools and the local Fusion SDK, then pass a RunOnly MFX.
#define IN_EXT_VERSION2
#define COXSDK
#define HWABETA
#include "ccxhdr.h"
#include <bit>
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

namespace {
kpxRunInfos info{};
headerObject* object;
std::vector<long> args;
size_t index;
int events;
long str(const wchar_t* text) { return reinterpret_cast<long>(text); }
long real(float value) { return std::bit_cast<long>(value); }
long WINAPI param(headerObject*, WPARAM, LPARAM) {
    assert(index < args.size());
    return args[index++];
}
void start(std::initializer_list<long> values) {
    assert(index == args.size());
    args = values;
    index = 0;
    object->hoFlags = 0;
}
void action(int id, std::initializer_list<long> values) {
    start(values);
    reinterpret_cast<short (WINAPI**)(headerObject*,long,long)>(info.actions)[id](object,0,0);
}
bool condition(int id, std::initializer_list<long> values) {
    start(values);
    return reinterpret_cast<long (WINAPI**)(headerObject*,long,long)>(info.conditions)[id](object,0,0) != 0;
}
long evaluate(int id, std::initializer_list<long> values = {}) {
    start(values);
    return reinterpret_cast<long (WINAPI**)(headerObject*,long)>(info.expressions)[id](object,0);
}
std::wstring text(int id, std::initializer_list<long> values = {}) {
    auto raw = evaluate(id,values);
    assert(object->hoFlags & HOF_STRING);
    return reinterpret_cast<const wchar_t*>(raw);
}
long WINAPI onEvent(headerObject*, WPARAM code, LPARAM) {
    assert(code == 0);
    ++events;
    auto name = str(L"outer");
    assert(condition(0,{name}) && !condition(0,{str(L"Outer")}));
    if (evaluate(6,{name}) == 2) {
        assert(!condition(4,{str(L"x")}));
        assert(text(3,{0}) == L"child");
        action(6,{str(L"8||result|")});
        return 0;
    }
    assert(evaluate(7)==2 && text(13)==L"outer" && text(31)==L"|1.5||test|");
    assert(condition(1,{1}) && !condition(1,{2}) && condition(5,{0}) && !condition(5,{1}));
    assert(evaluate(2,{0})==real(1.5f) && (object->hoFlags & HOF_FLOAT));
    assert(text(3,{1})==L"test" && text(3,{-1}).empty());
    action(5,{str(L"x"),str(L"parent")});
    action(2,{name,str(L"child"),1});
    assert(text(15,{str(L"x")})==L"parent" && evaluate(8)==2);
    assert(text(5,{1})==L"result" && evaluate(4,{0})==8);
    action(14,{real(3.25f)});
    if (evaluate(16,{name})==1) action(8,{name});
    return 0;
}
}
int wmain(int argc, wchar_t** argv) {
    assert(argc==2);
    auto lib=LoadLibraryW(argv[1]);
    if (!lib) { std::printf("LoadLibrary failed %lu\n",GetLastError()); return 1; }
    auto get=[&](int ordinal){ auto p=GetProcAddress(lib,MAKEINTRESOURCEA(ordinal)); assert(p); return p; };
    reinterpret_cast<short(WINAPI*)(void*,kpxRunInfos*)>(get(59))(nullptr,&info);
    assert(info.numOfConditions==15 && info.numOfActions==29 && info.numOfExpressions==32);
    RunHeader run{};
    auto& functions=run.rh4.rh4KpxFunctions;
    for(int id : {RFUNCTION_GETPARAM,RFUNCTION_GETPARAM1,RFUNCTION_GETPARAM2}) functions[id].routine=param;
    functions[RFUNCTION_GENERATEEVENT].routine=onEvent;
    std::vector<char> edit(info.editDataSize);
    auto size=reinterpret_cast<unsigned short(WINAPI*)(void*,void*)>(get(80))(&run,edit.data());
    std::vector<char> memory(size);
    object=reinterpret_cast<headerObject*>(memory.data());
    object->hoAdRunHeader=&run;
    reinterpret_cast<short(WINAPI*)(headerObject*,void*,void*)>(get(50))(object,edit.data(),nullptr);
    assert(!condition(14,{str(L"g")}) && text(18,{str(L"g")}).empty());
    action(17,{str(L"g"),real(-2.25f)});
    assert(condition(14,{str(L"g")}) && text(18,{str(L"g")})==L"-2.25");
    assert(evaluate(17,{str(L"g")})==real(-2.25f));
    action(16,{str(L"g"),str(L"abc")});
    assert(text(18,{str(L"g")})==L"abc");
    action(2,{str(L"outer"),str(L"|1.5||test|"),10});
    assert(events==4 && evaluate(8)==3 && text(5,{2})==L"3.25");
    assert(evaluate(6,{str(L"outer")})==-1 && evaluate(16,{str(L"outer")})==-1);
    assert(evaluate(9,{0,real(1),real(-3.5f)})==real(-3.5f));
    assert(text(10,{1,str(L"a"),str(L"b")})==L"a");
    assert(evaluate(20,{real(1),real(1.0000005f)})==1);
    assert(evaluate(25,{1,-1})==0 && evaluate(24,{0,2})==1);
    reinterpret_cast<short(WINAPI*)(headerObject*,long)>(get(51))(object,0);
    FreeLibrary(lib);
    std::puts("Windows RunOnly MFX callbacks passed");
}
