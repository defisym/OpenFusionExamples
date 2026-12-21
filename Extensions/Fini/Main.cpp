// ============================================================================
//
// This file are where the Conditions/Actions/Expressions are defined.
// You can manually enter these, or use CICK (recommended)
// See the Extension FAQ in this SDK for more info and where to download it
//
// ============================================================================

// Common Include
#include	"common.h"

// Quick memo: content of the eventInformations arrays
// ---------------------------------------------------
// Menu ID
// String ID
// Code
// Flags
// Number_of_parameters
// Parameter_type [Number_of_parameters]
// Parameter_TitleString [Number_of_parameters]

// Definitions of parameters for each condition
short conditionsInfos[]=
		{
		IDMN_CONDITION_ITS, M_CONDITION_ITS, CND_CONDITION_ITS, 0, 1, PARAM_EXPSTRING,M_CND_ITN,
		IDMN_CONDITION_ITI, M_CONDITION_ITI, CND_CONDITION_ITI, 0, 1, PARAM_EXPSTRING,M_CND_ITN,

		IDMN_CONDITION_SHI, M_CONDITION_SHI, CND_CONDITION_SHI, EVFLAGS_ALWAYS | EVFLAGS_NOTABLE, 2, PARAM_EXPSTRING,PARAM_EXPSTRING,ACT_ACTION_SSI_S,ACT_ACTION_SSI_I,
        IDMN_CONDITION_HS, M_CONDITION_HS, CND_CONDITION_HS, EVFLAGS_ALWAYS | EVFLAGS_NOTABLE, 1, PARAM_EXPSTRING,ACT_ACTION_SSI_S
		};

// Definitions of parameters for each action
short actionsInfos[]=
		{
		IDMN_ACTION_NF, M_ACTION_NF,	ACT_ACTION_NF,	0, 0,
		IDMN_ACTION_DF, M_ACTION_DF,	ACT_ACTION_DF,	0, 0,
		IDMN_ACTION_LF, M_ACTION_LF,	ACT_ACTION_LF,	0, 2,PARAM_FILENAME2,PARAM_EXPSTRING,ACT_ACTION_F,ACT_ACTION_K,
		IDMN_ACTION_SF, M_ACTION_SF,	ACT_ACTION_SF,	0, 2,PARAM_FILENAME2,PARAM_EXPSTRING,ACT_ACTION_F,ACT_ACTION_K,
		IDMN_ACTION_SSIV, M_ACTION_SSIV,	ACT_ACTION_SSIV,	0, 3,PARAM_EXPSTRING,PARAM_EXPSTRING,PARAM_EXPRESSION,ACT_ACTION_SSI_S,ACT_ACTION_SSI_I,ACT_ACTION_SSI_VAL,
		IDMN_ACTION_SSIS, M_ACTION_SSIS,	ACT_ACTION_SSIS,	0, 3,PARAM_EXPSTRING,PARAM_EXPSTRING,PARAM_EXPSTRING,ACT_ACTION_SSI_S,ACT_ACTION_SSI_I,ACT_ACTION_SSI_STR,
		IDMN_ACTION_DSI, M_ACTION_DSI,	ACT_ACTION_DSI,	0, 2,PARAM_EXPSTRING,PARAM_EXPSTRING,ACT_ACTION_SSI_S,ACT_ACTION_SSI_I,
		IDMN_ACTION_ITS, M_ACTION_ITS,	ACT_ACTION_ITS,	0, 1,PARAM_EXPSTRING,ACT_ACTION_IT,
		IDMN_ACTION_ITI, M_ACTION_ITI,	ACT_ACTION_ITI,	0, 2,PARAM_EXPSTRING,PARAM_EXPSTRING,ACT_ACTION_ITSN,ACT_ACTION_IT,
		IDMN_ACTION_LS, M_ACTION_LS,	ACT_ACTION_LS,	0, 1,PARAM_EXPSTRING,ACT_ACTION_S,

		IDMN_ACTION_SAON, M_ACTION_SAON, ACT_ACTION_SAON,	0, 2,PARAM_EXPSTRING,PARAM_EXPSTRING,ACT_ACTION_F,ACT_ACTION_K,
		IDMN_ACTION_SAOFF, M_ACTION_SAOFF, ACT_ACTION_SAOFF,	0, 0,

		IDMN_ACTION_CS, M_ACTION_CS, ACT_ACTION_CS,	0, 3,PARAM_EXPSTRING,PARAM_EXPSTRING,PARAM_EXPRESSION,ACT_ACTION_CS_SRC,ACT_ACTION_CS_DES,ACT_ACTION_CS_DEL,

		IDMN_ACTION_LAV, M_ACTION_LAV,ACT_ACTION_LAV, 0, 2, PARAM_EXPRESSION, PARAM_EXPSTRING, M_FIXED, M_BASE64,
		IDMN_ACTION_LP, M_ACTION_LP,ACT_ACTION_LP, 0, 2, PARAM_EXPRESSION, PARAM_EXPSTRING, M_FIXED, M_BASE64,

		IDMN_ACTION_LCB64, M_ACTION_LCB64, ACT_ACTION_LCB64, 0, 1, PARAM_EXPSTRING, M_BASE64,

		IDMN_ACTION_LL, M_ACTION_LL, ACT_ACTION_LL,	0, 2, PARAM_FILENAME2, PARAM_EXPSTRING, ACT_ACTION_F,ACT_ACTION_K,
		IDMN_ACTION_SLC, M_ACTION_SLC, ACT_ACTION_SLC,	0, 1, PARAM_EXPSTRING, ACT_ACTION_LC,
		IDMN_ACTION_LLO, M_ACTION_LLO, ACT_ACTION_LLO,	0, 1, PARAM_EXPRESSION, ACT_ACTION_OBJ,

		IDMN_ACTION_LB64, M_ACTION_LB64, ACT_ACTION_LB64, 0, 1, PARAM_EXPSTRING, M_BASE64,

		};

// Definitions of parameters for each expression
short expressionsInfos[]=
		{
		IDMN_EXPRESSION_GSIV, M_EXPRESSION_GSIV, EXP_EXPRESSION_GSIV, 0, 2, EXPPARAM_STRING, EXPPARAM_STRING, ACT_ACTION_SSI_S, ACT_ACTION_SSI_I,
		IDMN_EXPRESSION_GSIS, M_EXPRESSION_GSIS, EXP_EXPRESSION_GSIS, EXPFLAG_STRING, 2, EXPPARAM_STRING, EXPPARAM_STRING, ACT_ACTION_SSI_S, ACT_ACTION_SSI_I,
		IDMN_EXPRESSION_GCS, M_EXPRESSION_GCS, EXP_EXPRESSION_GCS, EXPFLAG_STRING, 0,
		IDMN_EXPRESSION_GCI, M_EXPRESSION_GCI, EXP_EXPRESSION_GCI, EXPFLAG_STRING, 0,
		IDMN_EXPRESSION_SS, M_EXPRESSION_SS, EXP_EXPRESSION_SS, EXPFLAG_STRING, 0,
		IDMN_EXPRESSION_SAV, M_EXPRESSION_SAV, EXP_EXPRESSION_SAV, EXPFLAG_STRING, 1, EXPPARAM_LONG, M_FIXED,
		IDMN_EXPRESSION_SP, M_EXPRESSION_SP, EXP_EXPRESSION_SP, EXPFLAG_STRING, 1, EXPPARAM_LONG, M_FIXED,
		IDMN_EXPRESSION_SCB64, M_EXPRESSION_SCB64, EXP_EXPRESSION_SCB64, EXPFLAG_STRING, 0,
		IDMN_EXPRESSION_SB64, M_EXPRESSION_SB64, EXP_EXPRESSION_SB64, EXPFLAG_STRING, 0,
		
		IDMN_EXPRESSION_SSB64, M_EXPRESSION_SSB64, EXP_EXPRESSION_SSB64, EXPFLAG_STRING, 2, EXPPARAM_STRING, EXPPARAM_LONG, ACT_ACTION_SSI_STR, M_COMPRESSED,
		IDMN_EXPRESSION_LSB64, M_EXPRESSION_LSB64, EXP_EXPRESSION_LSB64, EXPFLAG_STRING, 2, EXPPARAM_STRING, EXPPARAM_LONG, M_BASE64, M_COMPRESSED,
		};

// ============================================================================
//
// CONDITION ROUTINES
// 
// ============================================================================

long WINAPI DLLExport Condition_OnIterate_Section(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR LoopName = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	return StrEqu(LoopName, rdPtr->SecLoopName->c_str());
}

long WINAPI DLLExport Condition_OnIterate_Item(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR LoopName = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	return StrEqu(LoopName, rdPtr->ItemLoopName->c_str());
}

long WINAPI DLLExport Condition_SecHasItem(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR Section = (LPCTSTR)CNC_GetStringParameter(rdPtr);
	LPCTSTR Item = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	return rdPtr->state->hasItem(Section, Item);
}

long WINAPI DLLExport Condition_HasSec(LPRDATA rdPtr, long param1, long param2) {
    LPCTSTR Section = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	return rdPtr->state->hasSection(Section);
}

// ============================================================================
//
// ACTIONS ROUTINES
// 
// ============================================================================

short WINAPI DLLExport Action_SetAutoSaveOn(LPRDATA rdPtr, long param1, long param2) {	
	LPCTSTR FilePath = (LPCTSTR)param1;
	LPCTSTR Key = (LPCTSTR)param2;

	rdPtr->state->enableAutoSave(FilePath, Key);
	return 0;
}
short WINAPI DLLExport Action_SetAutoSaveOff(LPRDATA rdPtr, long param1, long param2) {

	rdPtr->state->autoSave = false;
	return 0;
}

short WINAPI DLLExport Action_New(LPRDATA rdPtr, long param1, long param2) {

	rdPtr->state->reset();
	return 0;
}

short WINAPI DLLExport Action_Release(LPRDATA rdPtr, long param1, long param2) {

	rdPtr->state->release();
	return 0;
}

short WINAPI DLLExport Action_LoadFromString(LPRDATA rdPtr, long param1, long param2) {	
	LPCTSTR String = (LPCTSTR)param1;

	try { rdPtr->state->load(to_byte_string(String)); }
	catch (const std::exception&) { return 0; }
	return 0;
}

short WINAPI DLLExport Action_LoadFromBase64(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR base64 = (LPCTSTR)param1;

	try { rdPtr->state->loadEncoded(to_byte_string(base64), false); }
	catch (const std::exception&) { return 0; }
	return 0;
}

short WINAPI DLLExport Action_LoadFromCompressedBase64(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR base64 = (LPCTSTR)param1;

	try { rdPtr->state->loadEncoded(to_byte_string(base64), true); }
	catch (const std::exception&) { return 0; }
	return 0;
}

short WINAPI DLLExport Action_LoadFromFile(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR FilePath = (LPCTSTR)param1;
	LPCTSTR Key = (LPCTSTR)param2;

	try { rdPtr->state->beginFile(FilePath, Key); }
	catch (const std::exception&) { return 0; }
	LoadFile(rdPtr->state->ini.get(), FilePath, Key);
	return 0;
}

short WINAPI DLLExport Action_LinkLocalization(LPRDATA rdPtr, long param1, long param2) {

	rdPtr->state->localization.Reset();
	rdPtr->localizationFixed = param1;
	rdPtr->linked = true;
	return 0;
}

short WINAPI DLLExport Action_LoadLocalization(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR FilePath = (LPCTSTR)param1;
	LPCTSTR Key = (LPCTSTR)param2;

	rdPtr->linked = false;
	rdPtr->state->localizeFrom({});
	if (!LoadFile(&rdPtr->state->localization, FilePath, Key))
	    rdPtr->state->localization.Reset();
	return 0;
}

short WINAPI DLLExport Action_SetLanguageCode(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR pLanguageCode = (LPCTSTR)param1;

	rdPtr->state->language = pLanguageCode;
	return 0;
}

short WINAPI DLLExport Action_SaveToFile(LPRDATA rdPtr, long param1, long param2) {	
	LPCTSTR FilePath = (LPCTSTR)param1;
	LPCTSTR Key = (LPCTSTR)param2;

	try { rdPtr->state->saveFile(FilePath, Key); }
	catch (const std::exception&) { return 0; }
	return 0;
}

short WINAPI DLLExport Action_SetSecItem_Value(LPRDATA rdPtr, long param1, long param2) {	
	LPCTSTR Section = (LPCTSTR)CNC_GetStringParameter(rdPtr);
	LPCTSTR Item = (LPCTSTR)CNC_GetStringParameter(rdPtr);

    long p = CNC_GetFloatParameter(rdPtr);
    float Value = std::bit_cast<float>(p);

	rdPtr->state->assignNumber(Section, Item, Value);
	return 0;
}

short WINAPI DLLExport Action_SetSecItem_String(LPRDATA rdPtr, long param1, long param2) {	
	LPCTSTR Section = (LPCTSTR)CNC_GetStringParameter(rdPtr);
	LPCTSTR Item = (LPCTSTR)CNC_GetStringParameter(rdPtr);
    LPCTSTR String = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	rdPtr->state->assign(Section, Item, String);
	return 0;
}

short WINAPI DLLExport Action_CopySection(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR Src = (LPCTSTR)CNC_GetStringParameter(rdPtr);
	LPCTSTR Des = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	bool DeleteSrc = (bool)CNC_GetIntParameter(rdPtr);

	rdPtr->state->copySection(Src, Des, DeleteSrc);
	return 0;
}

short WINAPI DLLExport Action_DeleteSecItem(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR Section = (LPCTSTR)CNC_GetStringParameter(rdPtr);
	LPCTSTR Item = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	rdPtr->state->erase(Section, Item);
	return 0;
}

short WINAPI DLLExport Action_Iterate_Section(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR LoopName = (LPCTSTR)CNC_GetStringParameter(rdPtr);

    if (!rdPtr->state->ini) { return 0; }

	*rdPtr->SecLoopName = LoopName;

	for (const auto& name : rdPtr->state->names()) {
		*rdPtr->CurrentSec = name;
		CallEvent(ONIT_SEC);
	}

	return 0;
}

short WINAPI DLLExport Action_Iterate_Item(LPRDATA rdPtr, long param1, long param2) {
	LPCTSTR SectionName = (LPCTSTR)CNC_GetStringParameter(rdPtr);
	LPCTSTR LoopName = (LPCTSTR)CNC_GetStringParameter(rdPtr);

    if (!rdPtr->state->ini) { return 0; }
	
	*rdPtr->ItemLoopName = LoopName;

	if (!StrEqu(SectionName, Empty_Str)) {
		*rdPtr->CurrentSec = SectionName;
	}

	for (const auto& name : rdPtr->state->names(rdPtr->CurrentSec)) {
		*rdPtr->CurrentItem = name;
		CallEvent(ONIT_ITEM);
	}

	return 0;
}

short WINAPI DLLExport Action_LoadAlterValue(LPRDATA rdPtr, long param1, long param2) {	
	size_t fixed = (size_t)CNC_GetIntParameter(rdPtr);
	LPCTSTR base64 = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	LPRO object = LproFromFixed(rdPtr, fixed);

	size_t offset = GetRVOffset(rdPtr, object);

	if (offset == static_cast<size_t>(-1)) {
		return 0;
	}

	auto restore = [&](auto& flags, CValue* values, wchar_t** strings, int count, int length) {
        const auto data = fini::unpackValues(to_byte_string(base64), count, length);
        flags = data.flags;
        for (int i = 0; i < count; ++i) {
            values[i] = {};
            if (auto number = std::get_if<int32_t>(&data.numbers[i])) {
                values[i].m_type = TYPE_INT;
                values[i].m_long = *number;
            } else {
                values[i].m_type = TYPE_DOUBLE;
                values[i].m_double = std::get<double>(data.numbers[i]);
            }
        }

        for (auto i = size_t{0}; i < data.strings.size(); ++i) {
            const auto& str = data.strings[i];
            if (strings[i]) mvFree(rdPtr->rHo.hoAdRunHeader->rh4.rh4Mv, strings[i]);
            strings[i] = nullptr;
            if (str.empty()) continue;
            strings[i] = (wchar_t*)mvCalloc(rdPtr->rHo.hoAdRunHeader->rh4.rh4Mv, sizeof(wchar_t) * (str.size() + 1));
            if (strings[i]) std::copy(str.begin(), str.end(), strings[i]);
        }
    };
    auto address = reinterpret_cast<BYTE*>(object) + offset;
    try {
        if (rdPtr->cf25p) {
            auto rv = reinterpret_cast<rVal*>(address);
            restore(rv->rvValueFlags, rv->rvpValues, rv->rvpStrings, rv->rvNumberOfValues, rv->rvNumberOfStrings);
        } else {
            auto rv = reinterpret_cast<tagRV20U*>(address);
            restore(rv->rvValueFlags, rv->rvpValues, rv->rvStrings, VALUES_NUMBEROF_ALTERABLE, STRINGS_NUMBEROF_ALTERABLE);
        }
    } catch (const std::exception&) { return 0; }

	return 0;
}

short WINAPI DLLExport Action_LoadPosition(LPRDATA rdPtr, long param1, long param2) {
	size_t fixed = (size_t)CNC_GetIntParameter(rdPtr);
	LPCTSTR base64 = (LPCTSTR)CNC_GetStringParameter(rdPtr);

	LPRO object = LproFromFixed(rdPtr, fixed);

	if (!LPROValid(object)) {
		return 0;
	}

	try {
	    const auto xy = fini::unpackPosition(to_byte_string(base64));
	    object->roHo.hoX = xy[0];
	    object->roHo.hoY = xy[1];
	} catch (const std::exception&) { return 0; }
	return 0;
}

// ============================================================================
//
// EXPRESSIONS ROUTINES
// 
// ============================================================================

long WINAPI DLLExport Expression_GetSecItem_Value(LPRDATA rdPtr, long param1) {
	LPCTSTR Section = (LPCTSTR)CNC_GetFirstExpressionParameter(rdPtr, param1, TYPE_STRING);
	LPCTSTR Item = (LPCTSTR)CNC_GetNextExpressionParameter(rdPtr, param1, TYPE_STRING);

	if (!rdPtr->state->ini || StrEmpty(Section) || StrEmpty(Item)) return 0;
	return ReturnFloat(rdPtr->state->number(Section, Item));
}

long WINAPI DLLExport Expression_GetSecItem_String(LPRDATA rdPtr, long param1) {
	LPCTSTR Section = (LPCTSTR)CNC_GetFirstExpressionParameter(rdPtr, param1, TYPE_STRING);
	LPCTSTR Item = (LPCTSTR)CNC_GetNextExpressionParameter(rdPtr, param1, TYPE_STRING);

	//Setting the HOF_STRING flag lets MMF know that you are a string.
	rdPtr->rHo.hoFlags |= HOF_STRING;

	*rdPtr->Str = rdPtr->state->get(Section, Item, LinkedDocument(rdPtr));
	return (long)rdPtr->Str->c_str();
}

long WINAPI DLLExport Expression_GetCurrentSection(LPRDATA rdPtr, long param1) {
	//Setting the HOF_STRING flag lets MMF know that you are a string.
	rdPtr->rHo.hoFlags |= HOF_STRING;

	//This returns a pointer to the string for MMF.
	return (long)rdPtr->CurrentSec->c_str();
}

long WINAPI DLLExport Expression_GetCurrentItem(LPRDATA rdPtr, long param1) {
	//Setting the HOF_STRING flag lets MMF know that you are a string.
	rdPtr->rHo.hoFlags |= HOF_STRING;

	//This returns a pointer to the string for MMF.
	return (long)rdPtr->CurrentItem->c_str();
}

long WINAPI DLLExport Expression_SaveToString(LPRDATA rdPtr, long param1) {

	try {
		*rdPtr->Str = to_wide_string(rdPtr->state->save());
	} catch (const std::exception&) {
		rdPtr->Str->clear();
	}

	rdPtr->rHo.hoFlags |= HOF_STRING;
	return (long)rdPtr->Str->c_str();
}

long WINAPI DLLExport Expression_SaveToBase64(LPRDATA rdPtr, long param1) {

	try { *rdPtr->b64Str = to_wide_string(fini::encode(rdPtr->state->save(), false)); }
	catch (const std::exception&) { rdPtr->b64Str->clear(); }
	rdPtr->rHo.hoFlags |= HOF_STRING;
	return (long)rdPtr->b64Str->c_str();
}

long WINAPI DLLExport Expression_SaveToCompressedBase64(LPRDATA rdPtr, long param1) {

	try { *rdPtr->b64Str = to_wide_string(fini::encode(rdPtr->state->save(), true)); }
	catch (const std::exception&) { rdPtr->b64Str->clear(); }
	rdPtr->rHo.hoFlags |= HOF_STRING;
	return (long)rdPtr->b64Str->c_str();
}

long WINAPI DLLExport Expression_SaveStringToBase64(LPRDATA rdPtr, long param1) {
	std::string str = to_byte_string((LPCWSTR)CNC_GetFirstExpressionParameter(rdPtr, param1, TYPE_STRING));
	const auto bCompress = (bool)CNC_GetNextExpressionParameter(rdPtr, param1, TYPE_INT);

	try { *rdPtr->b64Str = to_wide_string(fini::encode(str, bCompress)); }
	catch (const std::exception&) { rdPtr->b64Str->clear(); }
	rdPtr->rHo.hoFlags |= HOF_STRING;
	return (long)rdPtr->b64Str->c_str();
}

long WINAPI DLLExport Expression_LoadStringFromBase64(LPRDATA rdPtr, long param1) {
	const std::wstring base64 = (LPCWSTR)CNC_GetFirstExpressionParameter(rdPtr, param1, TYPE_STRING);
	const auto bCompress = (bool)CNC_GetNextExpressionParameter(rdPtr, param1, TYPE_INT);

	try { *rdPtr->b64Str = to_wide_string(fini::decode(to_byte_string(base64), bCompress)); }
	catch (const std::exception&) { rdPtr->b64Str->clear(); }
	rdPtr->rHo.hoFlags |= HOF_STRING;
	return (long)rdPtr->b64Str->c_str();
}

long WINAPI DLLExport Expression_SaveAlterValue(LPRDATA rdPtr, long param1) {
	size_t fixed = (size_t)CNC_GetFirstExpressionParameter(rdPtr, param1, TYPE_INT);

	LPRO object = LproFromFixed(rdPtr, fixed);

	size_t offset = GetRVOffset(rdPtr, object);

	if (offset == static_cast<size_t>(-1)) {
		rdPtr->rHo.hoFlags |= HOF_STRING;
		return (long)Empty_Str;
	}

	auto snapshot = [](uint32_t flags, const CValue* values, wchar_t* const* strings, int count, int length) {
        fini::Values data;
        data.flags = flags;
        for (int i = 0; i < count; ++i) {
            if (values[i].m_type == TYPE_DOUBLE) data.numbers.emplace_back(values[i].m_double);
            else data.numbers.emplace_back(static_cast<int32_t>(values[i].m_long));
        }
        for (int i = 0; i < length; ++i) {
            std::wstring_view str(strings[i] ? strings[i] : L"");
            data.strings.emplace_back(str.begin(), str.end());
        }
        return to_wide_string(fini::packValues(data));
    };
    auto address = reinterpret_cast<BYTE*>(object) + offset;
    if (rdPtr->cf25p) {
        auto rv = reinterpret_cast<rVal*>(address);
        *rdPtr->b64Str = snapshot(rv->rvValueFlags, rv->rvpValues, rv->rvpStrings, rv->rvNumberOfValues, rv->rvNumberOfStrings);
    } else {
        auto rv = reinterpret_cast<tagRV20U*>(address);
        *rdPtr->b64Str = snapshot(rv->rvValueFlags, rv->rvpValues, rv->rvStrings, VALUES_NUMBEROF_ALTERABLE, STRINGS_NUMBEROF_ALTERABLE);
    }

    rdPtr->rHo.hoFlags |= HOF_STRING;

	//This returns a pointer to the string for MMF.
	return (long)rdPtr->b64Str->c_str();
}

long WINAPI DLLExport Expression_SavePosition(LPRDATA rdPtr, long param1) {
	size_t fixed = (size_t)CNC_GetFirstExpressionParameter(rdPtr, param1, TYPE_INT);

	LPRO object = LproFromFixed(rdPtr, fixed);

	if (!LPROValid(object)) {
		rdPtr->rHo.hoFlags |= HOF_STRING;
		return (long)nullptr;
	}

	try { *rdPtr->b64Str = to_wide_string(fini::packPosition(object->roHo.hoX, object->roHo.hoY)); }
	catch (const std::exception&) { rdPtr->b64Str->clear(); }
	rdPtr->rHo.hoFlags |= HOF_STRING;
	return (long)rdPtr->b64Str->c_str();
}

// ----------------------------------------------------------
// Condition / Action / Expression jump table
// ----------------------------------------------------------
// Contains the address inside the extension of the different
// routines that handle the action, conditions and expressions.
// Located at the end of the source for convinience
// Must finish with a 0
//
long (WINAPI * ConditionJumps[])(LPRDATA rdPtr, long param1, long param2) = 
			{ 
			Condition_OnIterate_Section,
			Condition_OnIterate_Item,

			Condition_SecHasItem,
            Condition_HasSec,
			};
	
short (WINAPI * ActionJumps[])(LPRDATA rdPtr, long param1, long param2) =
			{
			Action_New,
			Action_Release,
			Action_LoadFromFile,
			Action_SaveToFile,
			Action_SetSecItem_Value,
			Action_SetSecItem_String,
			Action_DeleteSecItem,
			Action_Iterate_Section,
			Action_Iterate_Item,
			Action_LoadFromString,
			Action_SetAutoSaveOn,
			Action_SetAutoSaveOff,
			Action_CopySection,
			Action_LoadAlterValue,
			Action_LoadPosition,
			Action_LoadFromCompressedBase64,
			Action_LoadLocalization,
			Action_SetLanguageCode,
			Action_LinkLocalization,
			Action_LoadFromBase64,

			0
			};

long (WINAPI * ExpressionJumps[])(LPRDATA rdPtr, long param) = 
			{     
			Expression_GetSecItem_Value,
			Expression_GetSecItem_String,
			Expression_GetCurrentSection,
			Expression_GetCurrentItem,
			Expression_SaveToString,
			Expression_SaveAlterValue,
			Expression_SavePosition,
			Expression_SaveToCompressedBase64,
			Expression_SaveToBase64,

			Expression_SaveStringToBase64,
			Expression_LoadStringFromBase64,

			0
			};