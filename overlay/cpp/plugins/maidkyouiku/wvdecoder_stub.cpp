// src/plugins/wvdecoder_stub.cpp — Safe stub for wvdecoder.dll (WaveSoundData.F32)
#include "ncbind.hpp"

#define NCB_MODULE_NAME TJS_W("wvdecoder.dll")

namespace {

class WaveSoundDataF32Stub {
public:
    WaveSoundDataF32Stub() = default;
    static tjs_error factory(WaveSoundDataF32Stub **result, tjs_int numparams,
                             tTJSVariant **param, iTJSDispatch2 *objthis) {
        *result = new WaveSoundDataF32Stub();
        return TJS_S_OK;
    }
};

class WaveSoundDataStub {
public:
    WaveSoundDataStub() = default;
};

} // namespace

NCB_REGISTER_SUBCLASS_DELAY(WaveSoundDataF32Stub) {
    Factory(&ClassT::factory);
}

NCB_REGISTER_CLASS_DIFFER(WaveSoundData, WaveSoundDataStub) {
    NCB_CONSTRUCTOR(());
    NCB_SUBCLASS(F32, WaveSoundDataF32Stub);
}
