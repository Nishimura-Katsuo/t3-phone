// Link against the matching Pixel camera HAL. The VNDK uses libc++'s platform
// ABI. The NDK headers default to a different inline namespace.
#include <__config_site>
#undef _LIBCPP_ABI_NAMESPACE
#define _LIBCPP_ABI_NAMESPACE __1
// Android 14's platform libc++ predates the NDK's diagnostic helper.
#define _LIBCPP_VERBOSE_ABORT(...) __builtin_abort()
#include <functional>
#include <atomic>
#include <algorithm>
#include <chrono>
#include <fcntl.h>
#include <poll.h>
#include <cstdio>
#include <memory>
#include <cstdint>
#include <google/hal_types.h>
#include <google/thermal_types.h>
#include <google/camera_provider_callback.h>
#include <unistd.h>
#include <hardware/gralloc.h>
#include "bridge.h"

// The factory HAL owns all objects. Declare just the public entry points we
// consume, so no HIDL framework or graphics service headers are needed.
namespace android::google_camera_hal {
struct CameraDeviceSessionCallback {
    ProcessCaptureResultFunc process_capture_result;
    NotifyFunc notify;
    RequestStreamBuffersFunc request_stream_buffers;
    ReturnStreamBuffersFunc return_stream_buffers;
};
struct ThermalCallback {
    RegisterThermalChangedCallbackFunc register_thermal_changed_callback;
    UnregisterThermalChangedCallbackFunc unregister_thermal_changed_callback;
};
class CameraDeviceSession {
 public:
    virtual ~CameraDeviceSession();
    void SetSessionCallback(const CameraDeviceSessionCallback &, const ThermalCallback &);
    status_t ConstructDefaultRequestSettings(RequestTemplate, std::unique_ptr<HalCameraMetadata> *);
    status_t ConfigureStreams(const StreamConfiguration &, std::vector<HalStream> *);
    status_t ProcessCaptureRequest(const std::vector<CaptureRequest> &, uint32_t *);
    status_t Flush();
};
class CameraDevice {
 public:
    virtual ~CameraDevice();
    status_t GetCameraCharacteristics(std::unique_ptr<HalCameraMetadata> *);
    status_t CreateCameraDeviceSession(std::unique_ptr<CameraDeviceSession> *);
};
class CameraProviderHwl {
 public:
    virtual ~CameraProviderHwl() = default;
};
class CameraProvider {
 public:
    virtual ~CameraProvider();
    static std::unique_ptr<CameraProvider> Create(std::unique_ptr<CameraProviderHwl>);
    status_t SetCallback(const CameraProviderCallback *);
    status_t GetCameraIdList(std::vector<uint32_t> *) const;
    status_t CreateCameraDevice(uint32_t, std::unique_ptr<CameraDevice> *);
};
} // namespace android::google_camera_hal

using namespace android::google_camera_hal;

#define TRY(expr) do { const int err = (expr); if (err) { \
    fprintf(stderr, "%s failed: %d\n", #expr, err); return 1; } } while (0)

static const preview_io *io;
static std::atomic<bool> claimed[BUFFER_COUNT]{};
static std::atomic<bool> failed{false};
static std::atomic<bool> flushing{false};
static int events[2];
static bool managed;
struct Frame { unsigned number; int slot, fence; bool valid; };

static int fence(const StreamBuffer &b) {
    if (!b.release_fence || !b.release_fence->numFds) return -1;
    return dup(b.release_fence->data[0]);
}
static void result(std::unique_ptr<CaptureResult> r) {
    if (!r) return;
    for (const auto &b : r->output_buffers) {
        Frame f{r->frame_number, int(b.buffer_id)-1, fence(b), b.status == BufferStatus::kOk};
        if (write(events[1], &f, sizeof f) != sizeof f) {
            if (f.fence >= 0) close(f.fence);
            failed = true;
        }
    }
}
static void notify(const NotifyMessage &m) {
    if (m.type != MessageType::kError || flushing) return;
    const auto &e = m.message.error;
    fprintf(stderr, "HAL error %d at frame %u\n", int(e.error_code), e.frame_number);
    if (e.error_code == ErrorCode::kErrorDevice) failed = true;
}
static StreamBuffer acquire(int i) {
    StreamBuffer b;
    b.stream_id = 1;
    b.buffer_id = i+1;
    b.buffer = io->buffers[i];
    return b;
}
static BufferRequestStatus provide(const std::vector<BufferRequest> &requests,
                                   std::vector<BufferReturn> *out) {
    if (!out || requests.size() != 1 || requests[0].stream_id != 1)
        return BufferRequestStatus::kFailedIllegalArgs;
    BufferReturn r;
    r.stream_id = 1;
    for (int i=0; i<BUFFER_COUNT && r.val.buffers.size()<requests[0].num_buffers_requested; ++i) {
        if (!claimed[i].exchange(true)) r.val.buffers.push_back(acquire(i));
    }
    bool full = r.val.buffers.size() == requests[0].num_buffers_requested;
    if (!full) {
        for (const auto &b : r.val.buffers) claimed[b.buffer_id-1] = false;
        r.val.buffers.clear();
    }
    r.val.error = full ? StreamBufferRequestError::kOk : StreamBufferRequestError::kNoBufferAvailable;
    out->push_back(std::move(r));
    return full ? BufferRequestStatus::kOk : BufferRequestStatus::kFailedPartial;
}
static void give_back(const std::vector<StreamBuffer> &buffers) {
    for (const auto &b : buffers) {
        if (io->wait_fence(fence(b))) failed = true;
        if (b.buffer_id && b.buffer_id <= BUFFER_COUNT) claimed[b.buffer_id-1] = false;
    }
}

static int capture(CameraDeviceSession &session, int lens, float wide, int preview, unsigned depth) {
    std::unique_ptr<HalCameraMetadata> settings;
    TRY(session.ConstructDefaultRequestSettings(RequestTemplate::kPreview, &settings));
    if (!settings) return 1;
    float zoom = lens == 2 ? wide : 1.0f;
    if (lens == 2 && zoom >= 1.0f) return 1;
    if (lens == 2) TRY(settings->Set(ANDROID_CONTROL_ZOOM_RATIO, &zoom, 1));
    unsigned number = 1;
    auto submit = [&](int slot) -> int {
        std::vector<CaptureRequest> requests(1);
        auto &req = requests[0];
        req.frame_number = number++;
        if (settings) req.settings = std::move(settings);
        StreamBuffer b;
        b.stream_id = 1;
        if (!managed) b = acquire(slot);
        req.output_buffers.push_back(b);
        uint32_t accepted = 0;
        TRY(session.ProcessCaptureRequest(requests, &accepted));
        return accepted != 1;
    };
    for (unsigned i=0; i<depth; ++i) TRY(submit(i));
    using Clock = std::chrono::steady_clock;
    auto last = Clock::now(), first = last;
    int good = 0, errors = 0;
    while (!io->quitting() && !failed && (preview || good < 45)) {
        pollfd p{events[0], POLLIN, 0};
        int rc = poll(&p, 1, 150);
        if (Clock::now()-last > std::chrono::seconds(5)) break;
        if (rc <= 0) continue;
        Frame f{};
        if (read(p.fd, &f, sizeof f) != sizeof f) return 1;
        TRY(io->wait_fence(f.fence));
        if (f.slot < 0 || f.slot >= BUFFER_COUNT) return 1;
        if (f.valid) {
            TRY(io->consume(io->buffers[f.slot], preview));
            last = Clock::now();
            if (!good++) { first = last; fprintf(stderr, "First preview frame %u\n", f.number); }
        } else if (++errors > 5) break;
        claimed[f.slot] = false;
        if (preview || good < 45) TRY(submit(f.slot));
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(last-first).count();
    fprintf(stderr, "Preview complete: %d frames in %lld ms, %d errors\n",
            good, (long long)elapsed, errors);
    return preview ? !good : (good != 45 || errors);
}

extern "C" int pixel_provider(int lens, int preview, const preview_io *backend) {
    io = backend;
    auto provider = CameraProvider::Create(nullptr);
    if (!provider) { fprintf(stderr, "No Google camera provider\n"); return 1; }
    static const CameraProviderCallback changes {
        [](std::string, CameraDeviceStatus) {},
        [](std::string, std::string, CameraDeviceStatus) {},
        [](std::string, TorchModeStatus) {},
    };
    TRY(provider->SetCallback(&changes));
    std::vector<uint32_t> ids;
    int rc = provider->GetCameraIdList(&ids);
    fprintf(stderr, "Pixel list status=%d count=%zu\n", rc, ids.size());
    if (rc || ids.empty() || ids.size() > 16) return 1;
    for (uint32_t id : ids) fprintf(stderr, "Visible Pixel camera %u\n", id);
    if (lens < 0 || io->quitting()) return 0;
    uint32_t camera = lens == 1 ? 1 : 0;
    fprintf(stderr, "Opening camera %u\n", camera);
    std::unique_ptr<CameraDevice> device;
    TRY(provider->CreateCameraDevice(camera, &device));
    std::unique_ptr<HalCameraMetadata> meta;
    TRY(device->GetCameraCharacteristics(&meta));
    camera_metadata_ro_entry e{};
    managed = meta->Get(ANDROID_INFO_SUPPORTED_BUFFER_MANAGEMENT_VERSION, &e) == 0 && e.count;
    float wide = 1.0f;
    if (!meta->Get(ANDROID_CONTROL_ZOOM_RATIO_RANGE, &e) && e.count == 2) wide = e.data.f[0];
    fprintf(stderr, "Preview metadata: buffer management=%d min zoom=%.2f\n", managed, wide);
    if (pipe2(events, O_CLOEXEC | O_NONBLOCK)) return 1;
    std::unique_ptr<CameraDeviceSession> session;
    TRY(device->CreateCameraDeviceSession(&session));
    const CameraDeviceSessionCallback callbacks{result, notify, provide, give_back};
    const ThermalCallback thermal{[](NotifyThrottlingFunc, bool, TemperatureType) { return -ENOSYS; }, []{}};
    session->SetSessionCallback(callbacks, thermal);
    StreamConfiguration config{};
    Stream stream;
    stream.id = 1;
    stream.width = PREVIEW_W;
    stream.height = PREVIEW_H;
    stream.format = HAL_PIXEL_FORMAT_YCBCR_420_888;
    stream.usage = GRALLOC_USAGE_SW_READ_OFTEN;
    config.streams.push_back(stream);
    config.stream_config_counter = 1;
    std::vector<HalStream> output;
    TRY(session->ConfigureStreams(config, &output));
    if (output.size() != 1 || !output[0].max_buffers) return 1;
    fprintf(stderr, "Stream %ux%u format=%d usage=%#llx buffers=%u\n", stream.width, stream.height,
            output[0].override_format, (unsigned long long)output[0].producer_usage, output[0].max_buffers);
    TRY(io->allocate(output[0].producer_usage));
    int status = capture(*session, lens, wide, preview, std::min<unsigned>(BUFFER_COUNT, output[0].max_buffers));
    // Flush cancels still-outstanding buffers after the last requested frame.
    flushing = true;
    session->Flush();
    session.reset();
    io->release();
    return status;
}
