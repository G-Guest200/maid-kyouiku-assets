// src/plugins/mojibake_stub.cpp — Safe stub for mojibake.dll
#include "ncbind.hpp"

#define NCB_MODULE_NAME TJS_W("mojibake.dll")

namespace {

struct ScriptsMojibakeStub {
    static tjs_error makeMojibake(tTJSVariant *result, tjs_int numparams,
                                  tTJSVariant **param, iTJSDispatch2 *objthis) {
        if(result) {
            if(numparams >= 1 && param[0])
                *result = *param[0];
            else
                *result = TJS_W("");
        }
        return TJS_S_OK;
    }
};

} // namespace

NCB_ATTACH_CLASS(ScriptsMojibakeStub, Scripts) {
    RawCallback(TJS_W("makeMojibake"), &ScriptsMojibakeStub::makeMojibake, 0);
}
