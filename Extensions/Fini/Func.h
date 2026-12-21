#pragma once
#include "../_DeLib/EventFiles.h"
#include "IniCore.h"

inline bool LoadFile(LPINI pIni, LPCTSTR pFilePath, LPCTSTR pKey) {
	pFilePath = ofe::files::localPath(pFilePath);
	if (StrEmpty(pKey)) return pIni->LoadFile(pFilePath) == SI_OK;

	auto decrypt = Encryption{};
	decrypt.GenerateKey(pKey);

	if (!decrypt.OpenFile(pFilePath) || !decrypt.Decrypt()) return false;

	// A successfully decrypted INI may contain zero bytes.
	const auto data = reinterpret_cast<const char*>(decrypt.GetOutputData());
	return pIni->LoadData(data, decrypt.GetOutputDataLength()) == SI_OK;
}

inline bool SaveFile(LPINI pIni, const wchar_t* pFilePath, const wchar_t* pKey) {
	pFilePath = ofe::files::writePath(pFilePath);
	auto ret = true;

	//Key has value, try to Encry
	if (!StrEmpty(pKey)) {
		std::string Output;
		if (pIni->Save(Output) < 0) return false;

		Encryption Encrypt;
		Encrypt.GenerateKey(pKey);

		Encrypt.SetEncryptStr(Output);
		if (!Encrypt.Encrypt()) return false;

		ret = Encrypt.SaveFile(pFilePath);
	}
	else {
		ret = pIni->SaveFile(pFilePath, false) == SI_OK;
	}

	return ret;
}

inline void WriteDocument(INI& ini, const std::wstring& path, const std::wstring& key) {
    fini::requireValid(SaveFile(&ini, path.c_str(), key.c_str()), "Save INI file");
}

inline size_t GetRVOffset(LPRDATA rdPtr, LPRO object) {
	if (!LPROValid(object)) {
		return -1;
	}

	size_t offset = sizeof(headerObject);

	// Internal objects
	auto identifier = object->roHo.hoIdentifier;

	if (identifier == IDENTIFIER_LIVES || identifier == IDENTIFIER_SCORE) {		
		return -1;
	}

	if (identifier == IDENTIFIER_COUNTER || identifier == IDENTIFIER_STRING) {
		if (rdPtr->cf25p && rdPtr->allowRVforCS) {
			offset += sizeof(rCom) + sizeof(rMvt) + sizeof(rSpr);
			return offset;
		}
		else {
			return -1;
		}
	}

	if (identifier == IDENTIFIER_ACTIVE) {
		offset += sizeof(rCom) + sizeof(rMvt) + sizeof(rSpr)+ sizeof(rAni);
 		return offset;
	}

	// General extensions
	auto flags = object->roHo.hoOEFlags;

	if (!(flags & OEFLAG_VALUES)) {
		return -1;
	}

	offset += (flags & OEFLAG_MOVEMENTS) || (flags & OEFLAG_ANIMATIONS) || (flags & OEFLAG_SPRITES)
		? sizeof(rCom) : 0;
	offset += (flags & OEFLAG_MOVEMENTS) ? sizeof(rMvt) : 0;
	offset += (flags & OEFLAG_ANIMATIONS) ? sizeof(rAni) : 0;
	offset += (flags & OEFLAG_SPRITES) ? sizeof(rSpr) : 0;

	return offset;
}

inline void GlobalData::StashData(LPRDATA rdPtr) {
	if (!rdPtr->state->ini) {
		return;
	}

	const std::wstring objName = GetObjectName(rdPtr);

	if(!pInis.contains(objName)) {
		pInis[objName] = std::move(rdPtr->state->ini);
	}
}

inline void GlobalData::RetrieveData(LPRDATA rdPtr) {
	const std::wstring objName = GetObjectName(rdPtr);
	const auto it = pInis.find(objName);

	if (it != pInis.end()) {
		rdPtr->state->ini = std::move(it->second);
		pInis.erase(it);
	}
}