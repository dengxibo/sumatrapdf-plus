#include "utils/BaseUtil.h"

struct DisplayModel;

extern "C" bool CoreHostDisplayModelAlive(const DisplayModel* dm) {
    return dm != nullptr;
}

extern "C" bool CoreHostDisplayModelCurrent(const DisplayModel* dm) {
    return dm != nullptr;
}
