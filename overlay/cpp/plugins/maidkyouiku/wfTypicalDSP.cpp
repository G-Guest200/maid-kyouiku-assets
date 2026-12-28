// src/plugins/wfTypicalDSP.cpp — Pass-through stub for wfTypicalDSP.dll
#include "ncbind.hpp"
#include "PassThroughWaveFilter.h"

#define NCB_MODULE_NAME TJS_W("wfTypicalDSP.dll")

namespace {

static tjs_uint32 kWaveDSPFilterClassId = static_cast<tjs_uint32>(-1);

static void InitWfTypicalDSP() {
    krkr::maidkyouiku::RegisterWaveSoundBufferFilterClass(
        TJS_W("WaveDSPFilter"), kWaveDSPFilterClassId);
}

} // namespace

NCB_PRE_REGIST_CALLBACK(InitWfTypicalDSP);
