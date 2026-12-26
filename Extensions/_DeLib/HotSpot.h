#pragma once
#include <cstddef>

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

inline void UpdateHotSpot(HotSpotPos Type, std::size_t width, std::size_t height, int& X, int& Y) {
	switch (Type) {
	case HotSpotPos::LT:
		X = 0;
		Y = 0;
		break;
	case HotSpotPos::LM:
		X = 0;
		Y = height / 2;
		break;
	case HotSpotPos::LB:
		X = 0;
		Y = height;
		break;
	case HotSpotPos::MT:
		X = width / 2;
		Y = 0;
		break;
	case HotSpotPos::MM:
		X = width / 2;
		Y = height / 2;
		break;
	case HotSpotPos::MB:
		X = width / 2;
		Y = height;
		break;
	case HotSpotPos::RT:
		X = width;
		Y = 0;
		break;
	case HotSpotPos::RM:
		X = width;
		Y = height / 2;
		break;
	case HotSpotPos::RB:
		X = width;
		Y = height;
		break;
	case HotSpotPos::CUSTOM:
		break;
	}
}
