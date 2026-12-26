#pragma once

inline bool CheckCompatibility(LPRDATA rdPtr) {
	const auto ver = rdPtr->rHo.hoAdRunHeader->rhApp->m_miniHdr.gaPrdBuild;

	return ver < 295;
}

inline void Assert(long value, const std::wstring& msg) {
#ifndef RUN_ONLY
	if (!value) {
		const auto ret = MessageBox(nullptr, StrEqu(msg.c_str(), Empty_Str)
											  ? L"Assert Failed"
											  : msg.c_str()
			, L"Assert Failed"
			, MB_ABORTRETRYIGNORE);

		if (ret == IDABORT) {
			exit(0);
		}
	}
#endif // !RUN_ONLY
}

template<typename Type>
inline long NotInFuncError() {
#ifndef RUN_ONLY
	Assert(false, L"Not In Func");
#endif

	if constexpr (std::is_same_v<Type, std::wstring()>) {
		return reinterpret_cast<long>(Default_Str);
	}
	else {
		return -1;
	}
}

inline void CallFuncCore(LPRDATA rdPtr, const std::wstring& funcName, const std::wstring& param, size_t loopIndex = 1) {
	// RAII
	const FuncInfoObject funcObj(rdPtr->func, funcName, param);

	rdPtr->pSelect->KeepScopeCall(rdPtr->bKeepScope, [&] () {
		funcObj.CallFunc([&] () {
			if (rdPtr->CompatibleMode) {
				//Note: if your MMF version is below R293.9, you need to enable compatible mode to avoid crash
				const LPRH pRh = rdPtr->rHo.hoAdRunHeader;
				expression* saveExpToken = pRh->rh4.rh4ExpToken;

				CallEvent(ONFUNC);

				pRh->rh4.rh4ExpToken = saveExpToken;
			}
			else {
				CallEvent(ONFUNC);
			}
		}, loopIndex);

	});
}

inline void IterateObjectCore(LPRDATA rdPtr, short oil,
	const std::function<void(const ObjectSelection::SelObj&)>& callback) {
	ObjectSelection::SelObj toIterate;
	const auto flag = rdPtr->pSelect->ObjectIsSelected(oil)
		? ForEachFlag_SelectedOnly
		: ForEachFlag_Default;

	rdPtr->pSelect->ForEach(rdPtr, oil, [&] (LPRO object) {
		toIterate.emplace_back(object);
		}, flag);

	if (toIterate.empty()) {
		return;
	}

	callback(toIterate);
}

inline Data& GetReturn(LPRDATA rdPtr, size_t Pos) {
#ifndef RUN_ONLY
	try {
		return rdPtr->func->FuncReturn.at(Pos);
	} catch ([[maybe_unused]] std::out_of_range& e) {
		std::wstring msg = std::format(L"{}", rdPtr->func->previousFuncName);

		if (rdPtr->func->FuncReturn.empty()) {
			msg += L" Func Has No Return";
		}
		else {
			msg += L" Func Has No Return At " + _itos(Pos);
		}

		Assert(false, msg);

		return rdPtr->func->defaultData;
	}
#else
	if (Pos >= rdPtr->func->FuncReturn.size()) {
		return rdPtr->func->defaultData;
	}
	else {
		return rdPtr->func->FuncReturn.at(Pos);
	}
#endif // !RUN_ONLY
}
