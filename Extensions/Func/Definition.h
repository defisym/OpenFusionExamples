#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

enum class DataType { VALUE, STRING };

struct Data {
	float Val = 0.0;
	std::wstring Str = L"0";

	DataType Type = DataType::VALUE;
	bool Converted = true;
	bool IsNumber = true;
	bool IsNumberChecked = true;

	bool bDefault = false;

	Data() {
		this->bDefault = true;
	}

	Data(float Val) {
		this->Val = Val;
		this->Str = std::wstring();
		this->Converted = false;
	}
	Data(const std::wstring& Str) {
		this->Str = Str;
		this->Type = DataType::STRING;
		this->Converted = false;
		this->IsNumber = false;
		this->IsNumberChecked = false;
	}
	Data(const std::wstring_view& Str) :Data(std::wstring(Str)) {}
};

typedef std::vector<std::wstring> VEC;

typedef std::unordered_map<std::wstring, size_t> LIDX;	//loop index

typedef std::vector<Data> PARAMVEC;

typedef std::vector<PARAMVEC> PARAMSTACK;

typedef std::unordered_map<std::wstring, std::wstring> MANGLINGNAME;

typedef std::unordered_map<std::wstring, Data> PARAMMAP;

typedef std::unordered_map<std::wstring, PARAMMAP> TPARAM;

constexpr auto DefaultVecSize = 20;

constexpr auto Delimiter = L'|';

constexpr auto ONFUNC = 0;
constexpr auto ONITOBJ = 9;

// One owner per Fusion object. All nested calls share the return vector.
struct FuncState {
	VEC FuncNameStack, FuncRawParamStack;
	LIDX RecursiveIndex, FuncLoopIndex, FuncCurLoopIndex;
	PARAMSTACK FuncParamStack;
	PARAMVEC FuncReturn;
	MANGLINGNAME FuncManglingName;
	TPARAM FuncTempParam;
	PARAMMAP GlobalTempParam;
	std::wstring previousFuncName;
	Data defaultData;

	FuncState() {
		FuncNameStack.reserve(DefaultVecSize);
		FuncRawParamStack.reserve(DefaultVecSize);
		FuncParamStack.reserve(DefaultVecSize);
		FuncManglingName.reserve(DefaultVecSize);
		FuncTempParam.reserve(DefaultVecSize);
		GlobalTempParam.reserve(DefaultVecSize);
		FuncLoopIndex.reserve(DefaultVecSize);
		FuncCurLoopIndex.reserve(DefaultVecSize);
		RecursiveIndex.reserve(DefaultVecSize);
	}
};
