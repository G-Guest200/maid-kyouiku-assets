// src/plugins/dmmcloud_stub.cpp — Safe stub for dmmcloud.dll
#include "ncbind.hpp"

#define NCB_MODULE_NAME TJS_W("dmmcloud.dll")

namespace {

class DMMCloudStub {
public:
    DMMCloudStub() = default;
};

} // namespace

NCB_REGISTER_CLASS_DIFFER(DMMCloud, DMMCloudStub) {
    NCB_CONSTRUCTOR(());
}
