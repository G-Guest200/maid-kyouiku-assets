// src/plugins/menu_stub.cpp — Safe menu.dll module hook preserving core MenuItem class
#include "ncbind.hpp"
#include "tjsDictionary.h"

#define NCB_MODULE_NAME TJS_W("menu.dll")

namespace {

static void InitMenuPlugin() {
    iTJSDispatch2 *global = TVPGetScriptDispatch();
    if(!global)
        return;
    tTJSVariant mi_v;
    if(TJS_SUCCEEDED(
           global->PropGet(0, TJS_W("MenuItem"), nullptr, &mi_v, global)) &&
       mi_v.Type() == tvtObject) {
        iTJSDispatch2 *mi = mi_v.AsObjectNoAddRef();
        if(mi) {
            tTJSVariant existing;
            if(TJS_FAILED(mi->PropGet(0, TJS_W("textToKeycode"), nullptr,
                                      &existing, mi)) ||
               existing.Type() != tvtObject) {
                iTJSDispatch2 *dict = TJSCreateDictionaryObject();
                tTJSVariant dv(dict, dict);
                dict->Release();
                mi->PropSet(TJS_MEMBERENSURE | TJS_IGNOREPROP,
                            TJS_W("textToKeycode"), nullptr, &dv, mi);
            }
        }
    }
    global->Release();
}

} // namespace

NCB_PRE_REGIST_CALLBACK(InitMenuPlugin);
