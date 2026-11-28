//Vmax
// PGC writes only reach the DSPP on the next commit; ask the composer for one frame.
#include <binder/IServiceManager.h>
#include <binder/Parcel.h>
#include <IQService.h>

using android::sp;

static sp<qService::IQService> g_qservice;

static sp<qService::IQService> qservice() {
    if (g_qservice == nullptr) {
        // checkService doesn't block if the composer isn't up yet.
        sp<android::IBinder> binder = android::defaultServiceManager()->checkService(
                android::String16("display.qservice"));
        if (binder != nullptr) g_qservice = android::interface_cast<qService::IQService>(binder);
    }
    return g_qservice;
}

extern "C" int vmaxdisplay_request_refresh(void) {
    for (int attempt = 0; attempt < 2; attempt++) {
        sp<qService::IQService> service = qservice();
        if (service == nullptr) return -1;
        android::Parcel in, out;
        in.writeInt32(1);
        android::status_t err = service->dispatch(qService::IQService::SCREEN_REFRESH, &in, &out);
        if (err != android::DEAD_OBJECT) return err == android::NO_ERROR ? 0 : -1;
        g_qservice = nullptr; // composer restarted; look it up again once
    }
    return -1;
}
