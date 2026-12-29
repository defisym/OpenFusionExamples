#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "UnicodeConversion.h"

#include "nlohmann/single_include/nlohmann/json.hpp"

inline auto MakeJsonParseErrorString(const char* pBase, const char* pContent) {
    return std::string(pBase) + std::string(": ") + std::string(pContent);
}

using JsonData = nlohmann::basic_json<>;
using JsonIt = nlohmann::json::iterator;

class JsonObject {  // NOLINT(cppcoreguidelines-special-member-functions)
public:
    JsonObject() = default;
    explicit JsonObject(const JsonData&) {}
    virtual ~JsonObject() = default;
    virtual inline void Update(const JsonData& data) = 0;
};

class JsonInterface {
private:
    using Json = nlohmann::json;

    JsonData data;
    bool bComment = false;

    std::string error;

    bool Fail(std::string message) {
        error = std::move(message);
        data = nullptr;
        return false;
    }

    template<typename Input>
    bool LoadCore(Input&& input) {
        try {
            data = Json::parse(std::forward<Input>(input), nullptr, true, bComment);
            error.clear();
            return true;
        } catch (const Json::exception& e) {
            return Fail(e.what());
        }
    }

public:
    // Mobile asset readers and decryption adapters supply bounded UTF-8 data.
    bool Load(std::string_view bytes) { return LoadCore(bytes); }
    bool Load(const char* bytes) {
        return bytes ? Load(std::string_view(bytes)) : Fail("Null JSON buffer");
    }
    bool Load(std::FILE* fp) {
        return fp ? LoadCore(fp) : Fail("Null JSON stream");
    }

    // Retain the existing file overload for hosts with ordinary filesystem paths.
    bool Load(const wchar_t* fileName) {
        if (!fileName) return Fail("Null JSON file name");
        std::filesystem::path path;
        if constexpr (std::is_same_v<std::filesystem::path::value_type, wchar_t>) {
            path = fileName;
        } else {
            // Narrow native paths use UTF-8 regardless of the C locale.
            path = to_utf8_string(to_utf32_string(std::wstring_view(fileName)));
        }
        std::ifstream stream(path, std::ios::binary);
        if (!stream) return Fail("Cannot open JSON file");
        return LoadCore(stream);
    }

    const std::string& LastError() const { return error; }

    inline void SetComment(const bool bEnableComment = true){
        this->bComment = bEnableComment;
    }

    inline const JsonData& Get() const {
        return data;
    }

    static inline bool Contains(const JsonData& data, const std::string& key) {
        return data.contains(key);
    }
	static inline bool Contains(const JsonData& data, const std::wstring& key) {
        return Contains(data, to_utf8_string(to_utf32_string(key)));
    }

    static inline auto GetData(const JsonData& data, const std::string& key) {
        return data[key];
    }

    // Owned model nodes inherit missing fields from the previous frame.
    template<typename T>
    static bool GetData(const JsonData& data, const std::string& key, std::unique_ptr<T>& output) {
        const auto it = data.find(key);
        if (it != data.end()) {
            if (output) output->Update(*it);
            else output = std::make_unique<T>(*it);
            return true;
        }
        if constexpr (std::is_default_constructible_v<T>) {
            if (!output) output = std::make_unique<T>();
        }
        return false;
    }

    template<typename T>
    static inline bool GetData(const JsonData& data, const std::string& key, T& output) {
        const auto bContain = Contains(data, key);

        if constexpr (std::is_pointer_v<T>) {
            using TClass = std::remove_pointer_t<T>;

            if (bContain) {
                if (output == nullptr) {
                    if constexpr (std::is_constructible_v<TClass, decltype(data[key])>) {
                        output = new TClass(data[key]);

                        return true;
                    }
                }else {                    
	                if constexpr (std::is_base_of_v<JsonObject, TClass>) {
                        output->Update(data[key]);

                        return true;
                    }
                    else {
                        if constexpr (std::is_copy_constructible_v<TClass>) {
                            *output = TClass(data[key]);

                            return true;
                        }

                        return false;
                    }
                }
            }

            if constexpr (std::is_default_constructible_v<TClass>) {
                if (output == nullptr) {
                    output = new TClass();
                }
            }

            return false;
        }
        else {
            if (bContain) {
                if constexpr (std::is_same_v<std::wstring, T>)
                    output = utf32_to_wide(to_utf32_string(data[key].get_ref<const std::string&>()));
                else
                    output = data[key].get<T>();

                return true;
            }

            return false;
        }
    }

    template<typename T>
    static inline bool GetData(const JsonData& data, const std::wstring& key, T& output) {
        return GetData(data, to_utf8_string(to_utf32_string(key)), output);
    }
};