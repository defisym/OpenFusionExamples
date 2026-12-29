#include "FuncABI.h"
#include "Func.h"
#include "UnicodeConversion.h"
#include <memory>
#include <mutex>

namespace {
// Runtime instances stay on their Fusion thread. Registry locking only protects
// lookup/release. Never hold a lock through a generated event.
struct Instance {
    FuncState state;
    bool alive = true;
};
std::mutex registryLock;
std::unordered_map<uint64_t, std::shared_ptr<Instance>> instances;
uint64_t nextId = 0;
struct Cancelled {};

constexpr const char* conditions[] = {
    "bs","bi","bi","bss","bs","bi","bi","bss","bs","bos","bo","b","b","bs","bs"
};
constexpr const char* actions[] = {
    "vs","vs","vssi","vissss","vsss","vss","vs","vsi","vs","vs","vf","vssf","vsf","vf","vf",
    "vos","vss","vsf","vis","vis","viss","vi","voi","vii","voi","vii","vs","vs","voss"
};
constexpr const char* expressions[] = {
    "nss","sss","ni","si","ni","si","ns","n","n","niff","siss","nss","sss","s","ns","ss",
    "ns","ns","ss","nss","nff","ni","ni","nii","nii","nii","nff","nff","nff","nff","ni","s"
};
static_assert(std::size(conditions) == CND_LAST && std::size(actions) == ACT_LAST &&
              std::size(expressions) == EXP_LAST);
}

const char* ofe_func_signature(int group, int id) {
    if (id < 0) return nullptr;
    switch (group) {
    case OFE_FUNC_CONDITION: return id < CND_LAST ? conditions[id] : nullptr;
    case OFE_FUNC_ACTION: return id < ACT_LAST ? actions[id] : nullptr;
    case OFE_FUNC_EXPRESSION: return id < EXP_LAST ? expressions[id] : nullptr;
    default: return nullptr;
    }
}

uint64_t ofe_func_create() try {
    std::lock_guard lock(registryLock);
    auto id = ++nextId;
    instances.emplace(id, std::make_shared<Instance>());
    return id;
} catch (...) { return 0; }

void ofe_func_destroy(uint64_t handle) try {
    std::lock_guard lock(registryLock);
    auto it = instances.find(handle);
    if (it == instances.end()) return;
    it->second->alive = false;
    instances.erase(it);
} catch (...) {}

int ofe_func_invoke(uint64_t handle, int group, int id, const OFEFuncArg* args,
                    void* context, OFEFuncEvent event, OFEFuncText text, double* number) try {
    const char* signature = ofe_func_signature(group, id);
    if (!signature || !number || !args) return 0;
    *number = 0;
    std::shared_ptr<Instance> owner;
    {
        std::lock_guard lock(registryLock);
        auto it = instances.find(handle);
        if (it == instances.end()) return 0;
        owner = it->second;
    }
    FuncState* s = &owner->state;
    Func::Argument p[OFE_FUNC_MAX_ARGS];
    for (int i = 0; signature[i+1]; ++i) {
        if (signature[i+1] == 's') {
            if (!args[i].length) continue;
            if (!args[i].text) return 0;
            // Retain Windows UTF-16 code-unit semantics even on 32-bit wchar_t.
            p[i].text.assign(args[i].text, args[i].text + args[i].length);
        } else p[i].number = args[i].number;
    }
    auto fire = [&](int code) {
        if (!event || !event(context, code) || !owner->alive) throw Cancelled{};
    };
    if (group == OFE_FUNC_CONDITION) {
        *number = Func::Condition(s, id, p[0], p[1]);
    } else if (group == OFE_FUNC_ACTION) {
        switch (id) {
        case ACT_ACTION_CF: {
            const FuncInfoObject call(s, p[0].text, p[1].text);
            // Negative exported counts must not wrap into a multi-billion iteration loop.
            const int count = p[2].integer();
            call.CallFunc([&] { fire(ONFUNC); }, count > 0 ? count : 0);
            break;
        }
        case ACT_ACTION_T: {
            bool test = p[0].integer() != 0;
            const FuncInfoObject call(s, Func::Choose(test, p[1].text, p[3].text),
                                      Func::Choose(test, p[2].text, p[4].text));
            call.CallFunc([&] { fire(ONFUNC); });
            break;
        }
        case ACT_ACTION_ITOF: {
            const FuncInfoObject call(s, p[1].text, p[2].text);
            fire(ONITOBJ); // The adapter visits the entire Runtime selection in this frame.
            break;
        }
        case ACT_ACTION_ITO: fire(ONITOBJ); break;
        default: Func::Action(s, id, p[0], p[1], p[2]); break;
        }
    } else if (*signature == 's') {
        if (!text) return 0;
        const auto& value = id == EXP_EXPRESSION_TRS
            ? Func::Choose(p[0].integer() != 0, p[1].text, p[2].text)
            : Func::Text(s, id, p[0], p[1]);
        const auto units = to_utf16_string(value);
        text(context, reinterpret_cast<const uint16_t*>(units.data()), static_cast<uint32_t>(units.size()));
    } else {
        // As on Windows R295+, expressions 0/1 consume both strings and do not
        // interrupt expression evaluation. Actions 2/3 generate synchronous events.
        *number = Func::Number(s, id, p[0], p[1], p[2]);
    }
    return 1;
} catch (...) { return 0; }
