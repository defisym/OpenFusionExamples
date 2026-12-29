#pragma once

#include "ccxhdr.h"
#include <algorithm>
#include <functional>

// ------------------------------------
// Object
// ------------------------------------

inline auto GetObjectName(LPRDATA rdPtr) {
	return rdPtr->rHo.hoOiList->oilName;
}

// ------------------------------------
// Animation
// ------------------------------------

// Iterator
template<typename Child>
inline void IterateValidItem(void* pParent, short* pArr,unsigned short sz, const std::function<void(Child*)>& cb) {
	for (decltype(sz) i = 0; i < sz; i++) {
		if (pArr[i] > 0) {
			const auto pChild = reinterpret_cast<Child*>(static_cast<byte*>(pParent) + pArr[i]);
			cb(pChild);
		}
	}
}

//Check if object has animation
inline bool ObjectHasAnimation(LPRO object) {
	if (object == nullptr) {
		return false;
	}

	return object->roHo.hoOEFlags & OEFLAG_ANIMATIONS;
}

inline bool ObjectHasAnimation(LPRDATA rdPtr, int Fixed) {
	return ObjectHasAnimation(LproFromFixed(rdPtr, Fixed));
}

//Check if object has animation ID
inline const AnimHeader* GetObjectAnimationHeader(LPRO object) {
	if (!ObjectHasAnimation(object)) {
		return nullptr;
	}

	const auto pOC = object->roHo.hoCommon;
	const auto offset = pOC->ocAnimations;
	const auto pAH = reinterpret_cast<AnimHeader*>(reinterpret_cast<byte*>(pOC) + offset);

	return pAH;
}

inline const AnimHeader* GetObjectAnimationHeader(LPRDATA rdPtr, int Fixed) {
	return GetObjectAnimationHeader(LproFromFixed(rdPtr, Fixed));
}

//IterateAnimation(const_cast<AnimHeader*>(pAH), [] (Anim* pA) {
//
//});
inline void IterateAnimation(AnimHeader* pAH, const std::function<void(Anim*)>& cb) {
	IterateValidItem(pAH, pAH->ahOffsetToAnim, pAH->ahAnimMax, cb);
}

inline bool ObjectHasAnimationID(const AnimHeader* pAH, size_t id) {
	if (pAH == nullptr) {
		return false;
	}

	if (id > pAH->ahAnimMax - 1u) {
		return false;
	}

	return pAH->ahOffsetToAnim[id] > 0;
}

inline bool ObjectHasAnimationID(LPRO object, size_t id) {
	const auto pAH = GetObjectAnimationHeader(object);

	return ObjectHasAnimationID(pAH, id);
}

inline bool ObjectHasAnimationID(LPRDATA rdPtr, int Fixed, size_t id) {
	return ObjectHasAnimationID(LproFromFixed(rdPtr, Fixed), id);
}

//Get object's display animation id
inline size_t DisplayAnimationID(LPRO object) {
	const auto pAH = GetObjectAnimationHeader(object);

	if (pAH == nullptr) {
		return -1;
	}

	const auto pA = &object->roa;
	const auto givenID = pA->raAnimOn;

	if (ObjectHasAnimationID(object, givenID)) {
		return givenID;
	}

	for (auto i = 0; i < pAH->ahAnimMax; i++) {
		if(ObjectHasAnimationID(object, i)) {
			return i;
		}
	}

	// shouldn't run to here as fusion guaranteed that object should have animation
	return -1;
}

inline size_t DisplayAnimationID(LPRDATA rdPtr, int Fixed) {
	return DisplayAnimationID(LproFromFixed(rdPtr, Fixed));
}

// ------------------------------------
// Direction
// ------------------------------------

inline void IterateDirection(Anim* pA, const std::function<void(AnimDirection*)>& cb) {
	//for (int j = 0; j < DIRID_MAX; j++) {
	//	if (pA->anOffsetToDir[j] > 0) {
	//		const auto pD = reinterpret_cast<AnimDirection*>(reinterpret_cast<byte*>(pA) + pA->anOffsetToDir[j]);
	//	}
	//}

	IterateValidItem(pA, pA->anOffsetToDir, DIRID_MAX, cb);
}

//Check if a dir has frame
inline bool DirHasFrame(LPRO object, size_t Dir) {
	if (!ObjectHasAnimation(object)) {
		return false;
	}

	Dir = (std::max)(0u, (std::min)(DIRID_MAX - 1u, Dir));

	return object->roa.raAnimOffset->anOffsetToDir[Dir] > 0;
}

inline bool DirHasFrame(LPRDATA rdPtr, int Fixed, size_t Dir) {
	return DirHasFrame(LproFromFixed(rdPtr, Fixed), Dir);
}

//Get object's display animation direction
inline size_t DisplayAnimationDirection(LPRO object) {
	if (!ObjectHasAnimation(object)) {
		return -1;
	}

	//Mechanism
	//fusion decides to display a replaced animation when current direction doesn't have one by following rules below:
	//	- Display the closest direction(0 is treated as 32)
	//	- If both former and later have the same distance, display the one backward to the direction of direction change(if only 0 and 8 have animation, switch from 3->4, display 0, switch from 5->4, display 8)

	size_t former = 0;
	size_t later = 0;

	const size_t curDir = object->roa.raAnimDir;
	const size_t prevDir = object->roa.raAnimPreviousDir;

	bool clockwise;

	if (prevDir == 0) {
		if (curDir <= 16) {
			clockwise = false;
		}
		else {
			clockwise = true;
		}
	}
	else {
		clockwise = prevDir >= curDir;
	}

	//former
	for (size_t pos = curDir; pos != (size_t)(-1); pos--) {
		if (DirHasFrame(object, pos)) {
			former = pos;
			break;
		}
	}

	//later
	for (size_t pos = curDir; pos <= DIRID_MAX; pos++) {
		if (DirHasFrame(object, pos % 32)) {
			later = pos;
			break;
		}
	}

	if ((curDir - former) == (later - curDir)) {
		return !clockwise ? former : later % 32;
	}
	else {
		return (curDir - former) <= (later - curDir) ? former : later % 32;
	}
}

inline size_t DisplayAnimationDirection(LPRDATA rdPtr, int Fixed) {
	return DisplayAnimationDirection(LproFromFixed(rdPtr, Fixed));
}

// ------------------------------------
// Frame
// ------------------------------------

inline int GetCurrentFrameCount(LPRO object) {
	if(!ObjectHasAnimation(object)) {
		return -1;
	}

	return object->roa.raAnimDirOffset->adNumberOfFrame;
}

inline int GetCurrentFrameCount(LPRDATA rdPtr, int Fixed) {
	return GetCurrentFrameCount(LproFromFixed(rdPtr, Fixed));
}

inline int GetAnimDirFrameCount(LPRO object, size_t id, size_t Dir) {
	const auto pAH = GetObjectAnimationHeader(object);

	if (!ObjectHasAnimationID(pAH, id)) {
		return -1;
	}

	const auto pA = reinterpret_cast<const Anim*>(reinterpret_cast<const byte*>(pAH) + pAH->ahOffsetToAnim[id]);

	if (Dir >= DIRID_MAX) {
		return -1;
	}

	if (pA->anOffsetToDir[Dir] < 0) {
		return -1;
	}

	const auto pD = reinterpret_cast<const AnimDirection*>(reinterpret_cast<const byte*>(pA) + pA->anOffsetToDir[Dir]);

	return pD->adNumberOfFrame;
}

inline int GetAnimDirFrameCount(LPRDATA rdPtr, int Fixed, size_t id, size_t Dir) {
	return GetAnimDirFrameCount(LproFromFixed(rdPtr, Fixed), id, Dir);
}
