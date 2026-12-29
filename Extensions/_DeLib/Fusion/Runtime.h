#pragma once

#include "ccxhdr.h"
#include <string>
#include <type_traits>

// ------------------------------------
// Return value
// ------------------------------------

inline auto GetCurrentParamPointer(LPRDATA rdPtr) {
	const auto rhPtr = rdPtr->rHo.hoAdRunHeader;
	const auto pResults = rhPtr->rh4.rh4Results;
	const auto pPos = rhPtr->rh4.rh4PosPile;

	return pResults[pPos + 1];
}

template<typename T>
concept FusionReturn = std::is_same_v<T, long>
|| std::is_same_v<T, LPCWSTR>
|| std::is_same_v<T, float>;

// ReSharper disable once CppNotAllPathsReturnValue
template<FusionReturn T>
inline T GetCurrentParam(LPRDATA rdPtr) {
	const auto pCValue = GetCurrentParamPointer(rdPtr);

	if constexpr (std::is_same_v<T, long>) {
		if (pCValue->m_type == TYPE_LONG) {
			return pCValue->m_long;
		}

		if (pCValue->m_type == TYPE_FLOAT) {
			return static_cast<long>(pCValue->m_double);
		}

		return 0;
	}

	if constexpr (std::is_same_v<T, float>) {
		if (pCValue->m_type == TYPE_LONG) {
			return static_cast<float>(pCValue->m_long);
		}

		if (pCValue->m_type == TYPE_FLOAT) {
			return static_cast<float>(pCValue->m_double);
		}

		return 0;
	}

	if constexpr (std::is_same_v<T, LPCWSTR>) {
		if(pCValue->m_type== TYPE_STRING) {
			return pCValue->m_pString;
		}

		return Default_Str;
	}
}

//Return float
inline long ReturnFloat(LPRDATA rdPtr, float Val) {
	if (Val == (int)Val) {
		return (int)Val;
	}
	else {
		//Setting the HOF_FLOAT flag lets MMF know that you are returning a float.
		rdPtr->rHo.hoFlags |= HOF_FLOAT;

		//Return the float without conversion
		return *((long*)&Val);
	}
}

inline long ReturnFloat(LPRDATA rdPtr, double Val) {
	return ReturnFloat(rdPtr, (float)Val);
}

#define ReturnFloat(Val) ReturnFloat(rdPtr, Val)

inline long ReturnString(LPRDATA rdPtr, const std::wstring& str) {
	auto sz = (str.size() + 1) * sizeof(wchar_t);
	//auto pStr = (wchar_t*)_mvCalloc(sz * sizeof(wchar_t));
	auto pStr = (wchar_t*)callRunTimeFunction(rdPtr, RFUNCTION_GETSTRINGSPACE_EX, 0, sz);

	memset(pStr, 0, sz);
	memcpy(pStr, str.c_str(), sz);

	//Setting the HOF_STRING flag lets MMF know that you are a string.
	rdPtr->rHo.hoFlags |= HOF_STRING;

	//This returns a pointer to the string for MMF.
	return (long)pStr;
}

#define ReturnString(Str) ReturnString(rdPtr, Str)
