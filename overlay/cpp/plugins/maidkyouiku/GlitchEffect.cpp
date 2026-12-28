// src/plugins/GlitchEffect.cpp — Safe stub for GlitchEffect.dll Layer methods
#include "ncbind.hpp"

#define NCB_MODULE_NAME TJS_W("GlitchEffect.dll")

namespace {

struct LayerGlitchEffectStub {
    static tjs_error doGlitch(tTJSVariant *result, tjs_int numparams,
                              tTJSVariant **param, iTJSDispatch2 *objthis) {
        return TJS_S_OK;
    }
    static tjs_error fadeglitch(tTJSVariant *result, tjs_int numparams,
                                tTJSVariant **param, iTJSDispatch2 *objthis) {
        return TJS_S_OK;
    }
    static tjs_error glitchCopy(tTJSVariant *result, tjs_int numparams,
                                tTJSVariant **param, iTJSDispatch2 *objthis) {
        return TJS_S_OK;
    }
    static tjs_error loopglitch(tTJSVariant *result, tjs_int numparams,
                                tTJSVariant **param, iTJSDispatch2 *objthis) {
        return TJS_S_OK;
    }
};

} // namespace

NCB_ATTACH_CLASS(LayerGlitchEffectStub, Layer) {
    RawCallback(TJS_W("doGlitch"), &LayerGlitchEffectStub::doGlitch, 0);
    RawCallback(TJS_W("fadeglitch"), &LayerGlitchEffectStub::fadeglitch, 0);
    RawCallback(TJS_W("glitchCopy"), &LayerGlitchEffectStub::glitchCopy, 0);
    RawCallback(TJS_W("loopglitch"), &LayerGlitchEffectStub::loopglitch, 0);
}
