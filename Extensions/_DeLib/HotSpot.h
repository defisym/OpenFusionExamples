#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "StringUtilities.h"

//X : L M R
//Y : T M B
enum class HotSpotPos {
	LT,
	LM,
	LB,
	MT,
	MM,
	MB,
	RT,
	RM,
	RB,
	CUSTOM
};

inline HotSpotPos StrToHotSpotPos(const wchar_t* pStr) {
	do {
		if(StrIEqu(pStr,L"LT")) {
			return  HotSpotPos::LT;
		}

		if (StrIEqu(pStr, L"LM")) {
			return  HotSpotPos::LM;
		}

		if (StrIEqu(pStr, L"LB")) {
			return  HotSpotPos::LB;
		}

		if (StrIEqu(pStr, L"MT")) {
			return  HotSpotPos::MT;
		}

		if (StrIEqu(pStr, L"MM")) {
			return  HotSpotPos::MM;
		}

		if (StrIEqu(pStr, L"MB")) {
			return  HotSpotPos::MB;
		}

		if (StrIEqu(pStr, L"RT")) {
			return  HotSpotPos::RT;
		}

		if (StrIEqu(pStr, L"RM")) {
			return  HotSpotPos::RM;
		}

		if (StrIEqu(pStr, L"RB")) {
			return  HotSpotPos::RB;
		}

		return HotSpotPos::CUSTOM;
	} while (false);
}

// Update X/Y according to width/height
inline void UpdateHotSpot(HotSpotPos Type, std::size_t width, std::size_t height, int& X, int& Y) {
	switch (Type) {
	case HotSpotPos::LT:
		X = 0;
		Y = 0;
		break;
	case HotSpotPos::LM:
		X = 0;
		Y = static_cast<int>(height / 2);
		break;
	case HotSpotPos::LB:
		X = 0;
		Y = static_cast<int>(height);
		break;
	case HotSpotPos::MT:
		X = static_cast<int>(width / 2);
		Y = 0;
		break;
	case HotSpotPos::MM:
		X = static_cast<int>(width / 2);
		Y = static_cast<int>(height / 2);
		break;
	case HotSpotPos::MB:
		X = static_cast<int>(width / 2);
		Y = static_cast<int>(height);
		break;
	case HotSpotPos::RT:
		X = static_cast<int>(width);
		Y = 0;
		break;
	case HotSpotPos::RM:
		X = static_cast<int>(width);
		Y = static_cast<int>(height / 2);
		break;
	case HotSpotPos::RB:
		X = static_cast<int>(width);
		Y = static_cast<int>(height);
		break;
	case HotSpotPos::CUSTOM:
		break;
	}
}

namespace RotateFunction {
	// angle -> rad, shouldn't be called directly
	inline void RotatePoint(double angle, int* hotX, int* hotY, int sw, int sh) {
		//Rotate hotspot
		if (angle == 0) {
			return;
		}

		float hx = (float)*hotX;
		float hy = (float)*hotY;

		float si = (float)std::sin(angle);
		float co = (float)std::cos(angle);

		int trX = (int)(sw * co);
		int trY = (int)(-sw * si);
		int blX = (int)(sh * si);
		int blY = (int)(sh * co);
		int brX = (int)(sw * co + sh * si);
		int brY = (int)(sh * co - sw * si);

		//Update topleft coordinate
		int dx = (std::min)(0, (std::min)(trX, (std::min)(blX, brX)));
		int dy = (std::min)(0, (std::min)(trY, (std::min)(blY, brY)));

		//Update hotspot
		*hotX = (int)(std::round(hx * co + hy * si) - dx);
		*hotY = (int)(std::round(hy * co - hx * si) - dy);
	}
}
