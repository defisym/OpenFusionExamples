#pragma once

#include "Split.h"

inline void SplitData(LPRDATA rdPtr) {
    rdPtr->pData->split(*rdPtr->pSplitter, rdPtr->bCache);
}
