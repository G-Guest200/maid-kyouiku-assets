// src/plugins/PassThroughWaveFilter.h — Reusable zero-overhead pass-through iTVPBasicWaveFilter TJS class
#pragma once

#include "tjsCommHead.h"
#include "tjsNative.h"
#include "ScriptMgnIntf.h"
#include "WaveIntf.h"

namespace krkr::maidkyouiku {

inline tjs_int32 GetPassThroughWaveFilterClassId() {
    static tjs_int32 cid = TJSRegisterNativeClass(TJS_W("PassThroughWaveFilter"));
    return cid;
}

class tTJSNI_PassThroughWaveFilter : public tTJSNativeInstance,
                                     public iTVPBasicWaveFilter {
public:
    tTJSNI_PassThroughWaveFilter() = default;
    ~tTJSNI_PassThroughWaveFilter() override = default;

    tjs_error Construct(tjs_int numparams, tTJSVariant **param,
                        iTJSDispatch2 *tjs_obj) override {
        return TJS_S_OK;
    }
    void Invalidate() override {}

    // iTVPBasicWaveFilter — pass audio samples through unmodified
    tTVPSampleAndLabelSource *
    Recreate(tTVPSampleAndLabelSource *source) override {
        return source;
    }
    void Clear() override {}
    void Reset() override {}
    void Update() override {}
};

class tTJSNC_PassThroughWaveFilter : public tTJSNativeClass {
    static tjs_error NoOpFunc(tTJSVariant *result, tjs_int numparams,
                              tTJSVariant **param, iTJSDispatch2 *objthis) {
        (void)result;
        (void)numparams;
        (void)param;
        (void)objthis;
        return TJS_S_OK;
    }

    static tjs_error GetInterfaceProp(tTJSVariant *result,
                                      iTJSDispatch2 *objthis) {
        tTJSNI_PassThroughWaveFilter *inst = nullptr;
        if(!objthis ||
           TJS_FAILED(objthis->NativeInstanceSupport(
               TJS_NIS_GETINSTANCE, GetPassThroughWaveFilterClassId(),
               reinterpret_cast<iTJSNativeInstance **>(&inst))) ||
           !inst) {
            return TJS_E_NATIVECLASSCRASH;
        }
        if(result) {
            *result = reinterpret_cast<tjs_int64>(
                static_cast<iTVPBasicWaveFilter *>(inst));
        }
        return TJS_S_OK;
    }

public:
    explicit tTJSNC_PassThroughWaveFilter(const tjs_char *class_name) :
        tTJSNativeClass(class_name) {
        SetClassID(GetPassThroughWaveFilterClassId());

        RegisterNCM(class_name, TJSCreateNativeClassConstructor(&NoOpFunc),
                    class_name, nitMethod);
        RegisterNCM(TJS_W("finalize"), TJSCreateNativeClassMethod(&NoOpFunc),
                    class_name, nitMethod);

        static const tjs_char *const kMethods[] = {
            TJS_W("setParams"), TJS_W("reset"), TJS_W("clear"),
            TJS_W("update"),    TJS_W("set"),   TJS_W("get"),
        };
        for(const tjs_char *m : kMethods) {
            RegisterNCM(m, TJSCreateNativeClassMethod(&NoOpFunc), class_name,
                        nitMethod);
        }

        RegisterNCM(TJS_W("interface"),
                    TJSCreateNativeClassProperty(&GetInterfaceProp, nullptr),
                    class_name, nitProperty);
    }

protected:
    iTJSNativeInstance *CreateNativeInstance() override {
        return new tTJSNI_PassThroughWaveFilter();
    }
};

inline void RegisterWaveSoundBufferFilterClass(const tjs_char *class_name,
                                               tjs_uint32 & /*unused*/) {
    iTJSDispatch2 *global = TVPGetScriptDispatch();
    if(!global)
        return;
    tTJSVariant wsb_v;
    if(TJS_SUCCEEDED(global->PropGet(0, TJS_W("WaveSoundBuffer"), nullptr,
                                     &wsb_v, global)) &&
       wsb_v.Type() == tvtObject) {
        iTJSDispatch2 *wsb = wsb_v.AsObjectNoAddRef();
        if(wsb) {
            iTJSDispatch2 *cls = new tTJSNC_PassThroughWaveFilter(class_name);
            tTJSVariant val(cls, cls);
            cls->Release();
            wsb->PropSet(TJS_MEMBERENSURE | TJS_IGNOREPROP, class_name, nullptr,
                         &val, wsb);
        }
    }
    global->Release();
}

} // namespace krkr::maidkyouiku
