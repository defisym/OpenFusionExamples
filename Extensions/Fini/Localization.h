#pragma once

// Resolve the Fusion fixed value at lookup time. A destroyed object may have
// released its document, and its slot may already belong to another object.
inline const INI* LinkedDocument(LPRDATA owner) {
	if (!owner->linked) return nullptr;
	const long fixed = owner->localizationFixed;
	if ((fixed & 0xffff) < owner->rHo.hoAdRunHeader->rhMaxObjects) {
		auto object = LproFromFixed(owner, fixed);
		if (object && FixedVal(object) == fixed && !IsDestroyed(object)
			&& object->roHo.hoIdentifier == IDENTIFIER) {
			auto target = reinterpret_cast<LPRDATA>(object);
			if (target->state) return target->state->ini.get();
		}
	}
	owner->linked = false;
	return nullptr;
}
