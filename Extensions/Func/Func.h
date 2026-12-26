#pragma once

#include "Definition.h"
#include "FuncIds.h"
#include "StrNum.h"
#include "StringSplit.h"

//convert data
inline void Data_StoV(Data& Data) {
	if (!Data.Converted && Data.Type == DataType::STRING) {
		Data.Val = _stof(Data.Str);
		Data.Converted = true;
	}
}

inline void Data_VtoS(Data& Data) {
	if (!Data.Converted && Data.Type == DataType::VALUE) {
		Data.Str = _ftos(Data.Val);
		Data.Converted = true;
	}
}

//check if data can be convert to number
inline bool DataIsNum(Data& Data) {
	if (!Data.IsNumberChecked) {
		Data.IsNumberChecked = true;
		Data.IsNumber = StrIsNum(Data.Str);
	}

	return Data.IsNumber;
}

inline void UpdateCore(const std::wstring& Param, PARAMVEC* Tar) {
	if (Param.empty()) {
		return;
	}

	SplitStringCore<wchar_t>(Param, Delimiter, [&] (const std::wstring_view& item) {
		Tar->emplace_back(item);
	});
}

inline void UpdateParam(FuncState* rdPtr, const std::wstring& Param) {
	rdPtr->FuncParamStack.back().reserve(DefaultVecSize);
	UpdateCore(Param, &rdPtr->FuncParamStack.back());
}

inline void UpdateReturn(FuncState* rdPtr, const std::wstring& Param) {
	rdPtr->FuncReturn.reserve(DefaultVecSize);
	UpdateCore(Param, &rdPtr->FuncReturn);
}

inline std::wstring GetRecursiveSuffix(size_t ID) {
	switch (ID) {
	case 0:
		return L"_0";
	case 1:
		return L"_1";
	case 2:
		return L"_2";
	case 3:
		return L"_3";
	case 4:
		return L"_4";
	case 5:
		return L"_5";
	case 6:
		return L"_6";
	case 7:
		return L"_7";
	case 8:
		return L"_8";
	case 9:
		return L"_9";
	default:
		return std::wstring(L"_") + _itos(ID);
	}
}

inline const std::wstring& GetFuncNameWithRecursiveID(FuncState* rdPtr, const std::wstring& funcName) {
	const auto it = rdPtr->FuncManglingName.find(funcName);

	if (it == rdPtr->FuncManglingName.end()) {
		rdPtr->FuncManglingName[funcName] = funcName + GetRecursiveSuffix(0);
	}

	return rdPtr->FuncManglingName[funcName];
}

class FuncInfoObject {
	FuncState* rdPtr = nullptr;
	std::wstring funcName;
	std::wstring manglingName;

	inline std::wstring GetFuncNameWithRecursiveID() const {
		const auto it = rdPtr->RecursiveIndex.find(funcName);
		const std::wstring suffix = GetRecursiveSuffix(it != rdPtr->RecursiveIndex.end()
			? it->second
			: 0);

		return funcName + suffix;
	}

public:
	FuncInfoObject(FuncState* rdPtr, const std::wstring& funcName, const std::wstring& param) {
		this->rdPtr = rdPtr;
		this->funcName = funcName;

		rdPtr->FuncNameStack.emplace_back(funcName);
		rdPtr->FuncRawParamStack.emplace_back(param);

		rdPtr->FuncParamStack.emplace_back();
		UpdateParam(rdPtr, param);

		rdPtr->FuncReturn.clear();

		rdPtr->RecursiveIndex[funcName] += 1;

		this->manglingName = GetFuncNameWithRecursiveID();
		rdPtr->FuncManglingName[funcName] = this->manglingName;

		rdPtr->previousFuncName = rdPtr->FuncNameStack.back();
	}
	~FuncInfoObject() {
		// A Runtime callback can abort a loop by destroying the object or throwing.
		rdPtr->FuncLoopIndex.erase(manglingName);
		rdPtr->FuncCurLoopIndex.erase(manglingName);
		rdPtr->FuncNameStack.pop_back();
		rdPtr->FuncRawParamStack.pop_back();

		rdPtr->FuncParamStack.pop_back();

		rdPtr->FuncTempParam.erase(manglingName);

		rdPtr->RecursiveIndex[funcName] -= 1;

		if (rdPtr->RecursiveIndex[funcName] == 0) {
			rdPtr->RecursiveIndex.erase(funcName);
		}

		rdPtr->FuncManglingName[funcName] = GetFuncNameWithRecursiveID();
	}

	inline const auto& GetManglingName() { return manglingName; }

	// handle loop
	inline void CallFunc(const std::function<void()>& callback,
		size_t loopIndex = 1) const {
		if (loopIndex == 1) {
			callback();

			return;
		}

		rdPtr->FuncLoopIndex[manglingName] = loopIndex;

		for (rdPtr->FuncCurLoopIndex[manglingName] = 0;
			rdPtr->FuncCurLoopIndex[manglingName] < loopIndex;
			rdPtr->FuncCurLoopIndex[manglingName]++) {
			callback();
		}
	}
};

inline bool HasParam(FuncState* rdPtr, size_t Pos) {
	return !rdPtr->FuncParamStack.empty()
		&& !rdPtr->FuncParamStack.back().empty()
		&& Pos < rdPtr->FuncParamStack.back().size();
}

inline Data& GetParam(FuncState* rdPtr, size_t Pos) {
	return rdPtr->FuncParamStack.back().at(Pos);
}

inline bool HasReturn(FuncState* rdPtr, size_t Pos) {
	return !rdPtr->FuncReturn.empty()
		&& Pos < rdPtr->FuncReturn.size();
}

inline Data& TempParam(FuncState* rdPtr, const std::wstring& FuncName, const std::wstring& ParamName) {
	return rdPtr->FuncTempParam[GetFuncNameWithRecursiveID(rdPtr, FuncName)][ParamName];
}

inline bool HasTempParam(FuncState* rdPtr, const std::wstring& FuncName, const std::wstring& ParamName) {
	const auto& name = GetFuncNameWithRecursiveID(rdPtr, FuncName);

	return  rdPtr->FuncTempParam.contains(name) && rdPtr->FuncTempParam[name].contains(ParamName);
}

// The SDK adapters read arguments in event order before calling these routines.
// Strings are owned by the caller or the instance, never by a temporary SDK value.
namespace Func {
struct Argument {
	std::wstring text;
	double number = 0;

	Argument() = default;
	Argument(const std::wstring& value) : text(value) {}
	Argument(const wchar_t* value) : text(value) {}
	Argument(double value) : number(value) {}
	int integer() const { return static_cast<int>(number); }
	float real() const { return static_cast<float>(number); }
};

template<class T>
inline const T& Choose(bool test, const T& a, const T& b) {
	return test ? a : b;
}

inline bool Condition(FuncState* s, int id, const Argument& a, const Argument& b = {}) {
	const bool active = !s->FuncNameStack.empty();
	const auto pos = static_cast<size_t>(a.integer());
	switch (id) {
	case CND_CONDITION_OF: return active && a.text == s->FuncNameStack.back();
	case CND_CONDITION_FHPA: return HasParam(s, pos);
	case CND_CONDITION_FHRA: return HasReturn(s, pos);
	case CND_CONDITION_FHTP: return HasTempParam(s, a.text, b.text);
	case CND_CONDITION_CFHTP: return active && HasTempParam(s, s->FuncNameStack.back(), a.text);
	case CND_CONDITION_FPAIN: return HasParam(s, pos) && DataIsNum(GetParam(s, pos));
	case CND_CONDITION_FRAIN: return HasReturn(s, pos) && DataIsNum(s->FuncReturn[pos]);
	case CND_CONDITION_FTPIN: return DataIsNum(TempParam(s, a.text, b.text));
	case CND_CONDITION_CFTPIN: return active && DataIsNum(TempParam(s, s->FuncNameStack.back(), a.text));
	case CND_CONDITION_GHTP: return s->GlobalTempParam.contains(a.text);
	default: return false;
	}
}

inline void Action(FuncState* s, int id, const Argument& a, const Argument& b = {}, const Argument& c = {}) {
	switch (id) {
	case ACT_ACTION_SR:
	case ACT_ACTION_SRV:
		s->FuncReturn.clear();
		s->FuncReturn.reserve(DefaultVecSize);
		[[fallthrough]];
	case ACT_ACTION_PR:
	case ACT_ACTION_PRV:
		s->FuncReturn.emplace_back(id == ACT_ACTION_SR || id == ACT_ACTION_PR ? Data(a.text) : Data(a.real()));
		break;
	case ACT_ACTION_SAR:
		s->FuncReturn.clear();
		UpdateReturn(s, a.text);
		break;
	case ACT_ACTION_STV:
	case ACT_ACTION_STVV:
		TempParam(s, a.text, b.text) = id == ACT_ACTION_STV ? Data(c.text) : Data(c.real());
		break;
	case ACT_ACTION_SCTV:
	case ACT_ACTION_SCTVV:
		if (!s->FuncNameStack.empty())
			TempParam(s, s->FuncNameStack.back(), a.text) = id == ACT_ACTION_SCTV ? Data(b.text) : Data(b.real());
		break;
	case ACT_ACTION_SSGP:
	case ACT_ACTION_SVGP:
		s->GlobalTempParam[a.text] = id == ACT_ACTION_SSGP ? Data(b.text) : Data(b.real());
		break;
	case ACT_ACTION_SLI:
	case ACT_ACTION_SL: {
		const auto& name = GetFuncNameWithRecursiveID(s, a.text);
		const auto loop = s->FuncLoopIndex.find(name);
		if (loop != s->FuncLoopIndex.end())
			s->FuncCurLoopIndex[name] = id == ACT_ACTION_SL ? loop->second : static_cast<size_t>(b.integer());
		break;
	}
	// Pass Return only evaluates its argument. A nested call already set FuncReturn.
	}
}

inline Data* Lookup(FuncState* s, int id, const Argument& a, const Argument& b = {}) {
	switch (id) {
	case EXP_EXPRESSION_GVP:
	case EXP_EXPRESSION_GSP:
		return HasParam(s, a.integer()) ? &GetParam(s, a.integer()) : nullptr;
	case EXP_EXPRESSION_GVR:
	case EXP_EXPRESSION_GSR:
		return HasReturn(s, a.integer()) ? &s->FuncReturn[a.integer()] : nullptr;
	case EXP_EXPRESSION_GVGP:
	case EXP_EXPRESSION_GSGP: {
		const auto it = s->GlobalTempParam.find(a.text);
		return it == s->GlobalTempParam.end() ? nullptr : &it->second;
	}
	case EXP_EXPRESSION_GVTP: return &TempParam(s, a.text, b.text);
	// Windows expression 12 historically uses the current frame even for a named lookup.
	case EXP_EXPRESSION_GSTP:
	case EXP_EXPRESSION_GVCTP:
	case EXP_EXPRESSION_GSCTP:
		if (s->FuncNameStack.empty()) return nullptr;
		return &TempParam(s, s->FuncNameStack.back(), id == EXP_EXPRESSION_GSTP ? b.text : a.text);
	default: return nullptr;
	}
}

inline double Number(FuncState* s, int id, const Argument& a = {}, const Argument& b = {}, const Argument& c = {}) {
	switch (id) {
	case EXP_EXPRESSION_GRI: {
		const auto it = s->RecursiveIndex.find(a.text);
		return it == s->RecursiveIndex.end() ? -1 : static_cast<int>(it->second);
	}
	case EXP_EXPRESSION_GPS:
		return s->FuncParamStack.empty() ? -1 : static_cast<int>(s->FuncParamStack.back().size());
	case EXP_EXPRESSION_GRS: return static_cast<int>(s->FuncReturn.size());
	case EXP_EXPRESSION_TRV: return Choose(a.integer() != 0, b.real(), c.real());
	case EXP_EXPRESSION_GLI: {
		const auto& name = GetFuncNameWithRecursiveID(s, a.text);
		return s->FuncLoopIndex.contains(name) ? static_cast<int>(s->FuncCurLoopIndex[name]) : -1;
	}
	case EXP_EXPRESSION_ES: return a.text == b.text;
	case EXP_EXPRESSION_EV: return std::abs(a.real() - b.real()) <= 1e-6;
	case EXP_EXPRESSION_CTB: return a.integer() != 0;
	case EXP_EXPRESSION_NEG: return !a.integer();
	case EXP_EXPRESSION_AND: return a.integer() && b.integer();
	case EXP_EXPRESSION_OR: return a.integer() || b.integer();
	case EXP_EXPRESSION_XOR: return bool(a.integer()) ^ bool(b.integer());
	case EXP_EXPRESSION_GV: return a.real() > b.real();
	case EXP_EXPRESSION_GOEV: return a.real() >= b.real();
	case EXP_EXPRESSION_LV: return a.real() < b.real();
	case EXP_EXPRESSION_LOEV: return a.real() <= b.real();
	default:
		auto* data = Lookup(s, id, a, b);
		if (!data || data->bDefault) return 0;
		Data_StoV(*data);
		return data->Val;
	}
}

inline const std::wstring& Text(FuncState* s, int id, const Argument& a = {}, const Argument& b = {}) {
	static const std::wstring empty;
	if (id == EXP_EXPRESSION_GCFN) return s->FuncNameStack.empty() ? empty : s->FuncNameStack.back();
	if (id == EXP_EXPRESSION_GRP) return s->FuncRawParamStack.empty() ? empty : s->FuncRawParamStack.back();
	auto* data = Lookup(s, id, a, b);
	if (!data || data->bDefault) return empty;
	Data_VtoS(*data);
	return data->Str;
}
}
