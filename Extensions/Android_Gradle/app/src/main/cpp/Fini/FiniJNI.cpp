#include <codecvt>
#include <locale>
#include "IniStorage.h"
#include "../../../../../../_3rdLib/nlohmann/single_include/nlohmann/json.hpp"
#include <jni.h>
#include <mutex>
#include <unordered_map>
#include <atomic>

namespace {
using Json = nlohmann::json;
std::shared_ptr<fini::State> retain(jlong handle);
Json request(fini::State& state, const std::string& op, const Json& a) {
    auto s = [&](size_t i) { return a.at(i).get<std::string>(); };
    if (op == "initialized")
        return bool(state.ini);
    if (op == "new")
        state.reset();
    else if (op == "release")
        state.release();
    else if (op == "save")
        return state.save();
    else if (op == "load")
        state.load(s(0));
    else if (op == "beginFile")
        state.beginFile(s(0), s(1));
    else if (op == "fileData") {
        fini::requireValid(bool(state.ini), "Missing file target");
        fini::loadBytes(*state.ini, fini::unbase64(s(0)), s(1));
    } else if (op == "localBytes")
        fini::loadBytes(state.localization, fini::unbase64(s(0)), s(1));
    else if (op == "fileSave")
        state.saveFile(s(0), s(1));
    else if (op == "flush")
        state.flush();
    else if (op == "autoOn")
        state.enableAutoSave(s(0), s(1));
    else if (op == "autoOff")
        state.autoSave = false;
    else if (op == "setNumber")
        state.assignNumber(s(0), s(1), a.at(2).get<float>());
    else if (op == "set")
        state.assign(s(0), s(1), s(2));
    else if (op == "delete")
        state.erase(s(0), s(1));
    else if (op == "copy")
        state.copySection(s(0), s(1), a.at(2).get<bool>());
    else if (op == "get") {
        const auto handle = a.at(2).get<jlong>();
        auto linked = handle ? retain(handle) : nullptr;
        return state.get(s(0), s(1), linked ? linked->ini.get() : nullptr);
    } else if (op == "number")
        return state.number(s(0), s(1));
    else if (op == "hasSection")
        return state.hasSection(s(0));
    else if (op == "hasItem")
        return state.hasItem(s(0), s(1));
    else if (op == "sections")
        return state.names();
    else if (op == "items") {
        auto sec = s(0);
        return state.names(&sec);
    } else if (op == "clearLocalization")
        state.localizeFrom("");
    else if (op == "language")
        state.language = s(0);
    else if (op == "loadEncoded")
        state.loadEncoded(s(0), a.at(1));
    else if (op == "encode")
        return fini::encode(s(0), a.at(1));
    else if (op == "decode")
        return fini::decode(s(0), a.at(1));
    else if (op == "packPosition")
        return fini::packPosition(a.at(0), a.at(1));
    else if (op == "unpackPosition")
        return fini::unpackPosition(s(0));
    else if (op == "packValues") {
        auto& input = a.at(0);
        fini::Values data;
        data.flags = input.at("flags").get<uint32_t>();
        for (auto& v : input.at("values")) {
            if (v.at("type") == 0)
                data.numbers.emplace_back(v.at("value").get<int32_t>());
            else if (v.at("type") == 2)
                data.numbers.emplace_back(std::bit_cast<double>(v.at("bits").get<int64_t>()));
            else
                throw std::invalid_argument("Invalid value type");
        }
        for (auto& str : input.at("strings"))
            data.strings.push_back(to_utf16_string(str.get<std::string>()));
        return fini::packValues(data);
    } else if (op == "unpackValues") {
        auto data = fini::unpackValues(s(0), a.at(1), a.at(2));
        Json out = {{"flags", data.flags}, {"values", Json::array()}, {"strings", Json::array()}};
        for (auto& v : data.numbers) {
            if (auto i = std::get_if<int32_t>(&v))
                out["values"].push_back({{"type", 0}, {"value", *i}});
            else
                out["values"].push_back({{"type", 2}, {"bits", std::bit_cast<int64_t>(std::get<double>(v))}});
        }
        for (auto& str : data.strings)
            out["strings"].push_back(
                std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.to_bytes(str));
        return out;
    } else
        throw std::invalid_argument("Unknown Fini operation");
    return nullptr;
}

std::mutex handlesMutex;
std::unordered_map<jlong, std::shared_ptr<fini::State>> handles;
std::atomic<jlong> nextHandle{1};
std::shared_ptr<fini::State> retain(jlong handle) {
    std::lock_guard<std::mutex> lock(handlesMutex);
    auto it = handles.find(handle);
    fini::requireValid(it != handles.end(), "Closed or invalid Fini handle");
    return it->second;
}
std::string text(JNIEnv* env, jstring value) {
    fini::requireValid(value != nullptr, "Null JNI string");
    const auto* units = env->GetStringChars(value, nullptr);
    fini::requireValid(units != nullptr, "Read JNI string");
    std::u16string copy;
    try {
        copy.assign(reinterpret_cast<const char16_t*>(units), env->GetStringLength(value));
    } catch (...) {
        env->ReleaseStringChars(value, units);
        throw;
    }
    env->ReleaseStringChars(value, units);
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.to_bytes(copy);
}
void fail(JNIEnv* env, const std::exception& error) {
    if (env->ExceptionCheck())
        return;
    auto cls = env->FindClass("java/lang/IllegalArgumentException");
    if (cls) {
        env->ThrowNew(cls, error.what());
        env->DeleteLocalRef(cls);
    }
}
} // namespace
extern "C" JNIEXPORT jlong JNICALL Java__1DeLib_FiniNative_create(JNIEnv* env, jclass) {
    try {
        JavaVM* vm = nullptr;
        fini::requireValid(env->GetJavaVM(&vm) == JNI_OK, "Get Java VM");
        auto state = std::make_shared<fini::State>(
            [vm](fini::Document& ini, const fini::Text& name, const fini::Text& key) {
                // Only invoked synchronously from a Java request. Do not retain a JNIEnv or activity.
                JNIEnv* current = nullptr;
                fini::requireValid(vm->GetEnv(reinterpret_cast<void**>(&current), JNI_VERSION_1_6) == JNI_OK,
                                   "Fini writer requires an attached thread");
                const auto data = fini::documentBytes(ini, key);
                const auto units = to_utf16_string(name);
                fini::requireValid(data.size() <= INT32_MAX && units.size() <= INT32_MAX, "INI too large");
                auto cls = current->FindClass("_DeLib/FiniNative");
                fini::requireValid(cls != nullptr, "Find Fini adapter");
                auto write = current->GetStaticMethodID(cls, "write", "(Ljava/lang/String;[B)Z");
                fini::requireValid(write != nullptr, "Find Fini writer");
                auto path = current->NewString(reinterpret_cast<const jchar*>(units.data()), units.size());
                fini::requireValid(path != nullptr, "Allocate INI path");
                auto bytes = current->NewByteArray(data.size());
                fini::requireValid(bytes != nullptr, "Allocate INI data");
                current->SetByteArrayRegion(bytes, 0, data.size(), reinterpret_cast<const jbyte*>(data.data()));
                fini::requireValid(!current->ExceptionCheck(), "Copy INI data");
                auto ok = current->CallStaticBooleanMethod(cls, write, path, bytes);
                fini::requireValid(!current->ExceptionCheck() && ok, "Save INI");
            });
        auto handle = nextHandle.fetch_add(1);
        std::lock_guard<std::mutex> lock(handlesMutex);
        handles.emplace(handle, std::move(state));
        return handle;
    } catch (const std::exception& e) {
        fail(env, e);
        return 0;
    }
}
extern "C" JNIEXPORT void JNICALL Java__1DeLib_FiniNative_destroy(JNIEnv*, jclass, jlong handle) {
    std::lock_guard<std::mutex> lock(handlesMutex);
    handles.erase(handle);
}
extern "C" JNIEXPORT jstring JNICALL Java__1DeLib_FiniNative_request(JNIEnv* env, jclass, jlong handle,
                                                                     jstring op, jstring args) {
    try {
        auto state = retain(handle);
        // All requests run on Fusion's runtime thread; the writer only receives immutable output.
        auto result = request(*state, text(env, op), Json::parse(text(env, args)));
        auto units = to_utf16_string(result.dump());
        return env->NewString(reinterpret_cast<const jchar*>(units.data()), units.size());
    } catch (const std::exception& e) {
        fail(env, e);
        return nullptr;
    }
}

extern "C" JNIEXPORT void JNICALL Java__1DeLib_FiniNative_transfer(JNIEnv* env, jclass, jlong from, jlong to) {
    try {
        auto source = retain(from);
        auto target = retain(to);
        fini::requireValid(!target->ini && from != to, "Document destination in use");
        target->ini = std::move(source->ini);
    } catch (const std::exception& e) { fail(env, e); }
}
