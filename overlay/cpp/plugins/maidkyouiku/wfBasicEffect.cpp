// src/plugins/wfBasicEffect.cpp — Pass-through stub for wfBasicEffect.dll
#include "ncbind.hpp"
#include "PassThroughWaveFilter.h"

#define NCB_MODULE_NAME TJS_W("wfBasicEffect.dll")

namespace {

static const tjs_char *const kWfBasicEffectClasses[] = {
    TJS_W("StkFreeVerb"),      TJS_W("GraphicEqualizer"),
    TJS_W("DelayEffect"),      TJS_W("GainLimit"),
    TJS_W("RingModulation"),   TJS_W("Vocoder"),
    TJS_W("OscConst"),         TJS_W("OscMix"),
    TJS_W("OscSineWave"),      TJS_W("OscNoise"),
    TJS_W("OscModulate"),      TJS_W("OscBlit"),
    TJS_W("OscBlitSaw"),       TJS_W("OscBlitSquare"),
    TJS_W("OscFilter"),        TJS_W("OscLoop"),
    TJS_W("MathAbs"),          TJS_W("MathConstAdd"),
    TJS_W("MathConstMul"),
};

static tjs_uint32 kWfBasicEffectIds[sizeof(kWfBasicEffectClasses) /
                                    sizeof(kWfBasicEffectClasses[0])] = {
    (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1,
    (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1,
    (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1,
    (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1,
    (tjs_uint32)-1, (tjs_uint32)-1, (tjs_uint32)-1,
};

static void InitWfBasicEffect() {
    constexpr size_t kCount =
        sizeof(kWfBasicEffectClasses) / sizeof(kWfBasicEffectClasses[0]);
    for(size_t i = 0; i < kCount; ++i) {
        krkr::maidkyouiku::RegisterWaveSoundBufferFilterClass(
            kWfBasicEffectClasses[i], kWfBasicEffectIds[i]);
    }
}

} // namespace

NCB_PRE_REGIST_CALLBACK(InitWfBasicEffect);
