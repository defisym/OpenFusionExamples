#pragma once
// The platform acquires the shared audio device before constructing GlobalData.
static inline void SDL_GeneralInit() {}
static inline void SDL_GeneralQuit() {}
template<class T> T Range(T value, T low, T high) { return std::clamp(value, low, high); }
constexpr int CP_UTF8 = 65001;
inline std::string ConvertWStrToStr(const wchar_t* name, int) {
    return std::wstring_convert<std::codecvt_utf8<wchar_t>>{}.to_bytes(name);
}
