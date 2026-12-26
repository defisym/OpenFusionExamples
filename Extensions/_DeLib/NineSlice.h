#pragma once

#include <memory>
#include <stdexcept>
#include <string>

#include "JsonInterface.h"

constexpr auto NineSlice_JsonParseError = "Json Parse Error";
inline auto MakeNineSliceJsonParseErrorString(const char* pStr) {
    return MakeJsonParseErrorString(NineSlice_JsonParseError, pStr);
}

constexpr auto NineSlice_MixFrame = 9;
constexpr auto NineSlice_MaxFrame = 9;

struct NineSliceSettings : public JsonObject {
    bool stretch = false;

    NineSliceSettings() = default;
    explicit NineSliceSettings(const JsonData& data) {
        NineSliceSettings::Update(data);
    }

    inline void Update(const JsonData& data) override {
        if (!data.is_object()) {
            throw std::runtime_error(MakeNineSliceJsonParseErrorString("Invalid NineSlice Settings"));
        }

        // general
        JsonInterface::GetData(data, "stretch", stretch);

        // required
    }
};

struct NineSliceFrameData : public JsonObject {
    std::wstring files[9];

    explicit NineSliceFrameData(const JsonData& data) {
        NineSliceFrameData::Update(data);
    }

    inline void Update(const JsonData& data) override {
        if (!data.is_array()) {
            throw std::runtime_error(MakeNineSliceJsonParseErrorString("Invalid NineSlice Frame Data"));
        }

        size_t index = 0;

        for (auto& it : data) {
            if (index > NineSlice_MaxFrame - 1) {
                break;
            }

            // general

            // required
            if (!JsonInterface::GetData(it, "file", files[index])) {
                throw std::runtime_error(MakeNineSliceJsonParseErrorString("Invalid file Name"));
            }

            ++index;
        }

        if (index < NineSlice_MaxFrame - 1) {
            throw std::runtime_error(MakeNineSliceJsonParseErrorString("Frame not enough"));
        }
    }
};

class NineSlice {
private:
    std::unique_ptr<NineSliceSettings> pNineSliceSettings;
    std::unique_ptr<NineSliceFrameData> pNineSliceFrameData;

public:
    explicit NineSlice(const JsonData& data) {
        // load info
        JsonInterface::GetData(data, "settings", pNineSliceSettings);

        // load frames
        if (!JsonInterface::Contains(data, "frames")) {
            throw std::runtime_error(MakeNineSliceJsonParseErrorString("NineSlice Doesn't Contain Frame Data"));
        }

        JsonInterface::GetData(data, "frames", pNineSliceFrameData);
    }

    inline const NineSliceSettings* GetNineSliceSettings() const {
        return pNineSliceSettings.get();
    }
    inline const NineSliceFrameData* GetNineSliceFrameData() const {
        return pNineSliceFrameData.get();
    }
};