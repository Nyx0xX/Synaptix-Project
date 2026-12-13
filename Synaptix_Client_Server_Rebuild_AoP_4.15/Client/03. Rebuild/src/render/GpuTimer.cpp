#include "render/GpuTimer.h"

#include "render/RenderDeviceNative.h"

#include <array>

namespace synaptix::render
{
namespace
{
constexpr std::size_t kRingSize = 4;
}

struct GpuTimer::Gpu
{
    struct Slot
    {
        Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
        Microsoft::WRL::ComPtr<ID3D11Query> begin;
        Microsoft::WRL::ComPtr<ID3D11Query> end;
        bool pending = false;
        bool ended = false;
        std::uint64_t sequence = 0;
    };
    std::array<Slot, kRingSize> slots;
    std::size_t next = 0;
    std::uint64_t sequence = 0;
    bool open = false;
};

GpuTimer::GpuTimer(RenderDevice& device) : device_(device), registry_(device.Registry())
{
    registry_->Register(this);
}

GpuTimer::~GpuTimer()
{
    registry_->Unregister(this);
    OnDeviceLost();
}

core::Result<void> GpuTimer::Initialize()
{
    gpu_ = std::make_unique<Gpu>();
    ID3D11Device* device = NativeDevice(device_);
    D3D11_QUERY_DESC disjointDesc{};
    disjointDesc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
    D3D11_QUERY_DESC timestampDesc{};
    timestampDesc.Query = D3D11_QUERY_TIMESTAMP;
    for (Gpu::Slot& slot : gpu_->slots)
    {
        if (FAILED(device->CreateQuery(&disjointDesc, &slot.disjoint)) ||
            FAILED(device->CreateQuery(&timestampDesc, &slot.begin)) ||
            FAILED(device->CreateQuery(&timestampDesc, &slot.end)))
        {
            gpu_.reset();
            return core::MakeError("GpuTimer: timestamp queries are not supported");
        }
    }
    return {};
}

void GpuTimer::Begin()
{
    if (gpu_ == nullptr || device_.IsDeviceLost() || gpu_->open)
    {
        return;
    }
    Gpu::Slot& slot = gpu_->slots[gpu_->next];
    ID3D11DeviceContext* context = NativeContext(device_);
    context->Begin(slot.disjoint.Get());
    context->End(slot.begin.Get());
    slot.pending = true;
    slot.ended = false;
    slot.sequence = ++gpu_->sequence;
    gpu_->open = true;
}

void GpuTimer::End()
{
    if (gpu_ == nullptr || !gpu_->open)
    {
        return;
    }
    Gpu::Slot& slot = gpu_->slots[gpu_->next];
    ID3D11DeviceContext* context = NativeContext(device_);
    context->End(slot.end.Get());
    context->End(slot.disjoint.Get());
    slot.ended = true;
    gpu_->open = false;
    gpu_->next = (gpu_->next + 1) % kRingSize;
}

std::optional<double> GpuTimer::ConsumeMilliseconds()
{
    if (gpu_ == nullptr || device_.IsDeviceLost())
    {
        return std::nullopt;
    }
    ID3D11DeviceContext* context = NativeContext(device_);
    std::optional<double> result;
    std::uint64_t resultSequence = 0;
    for (Gpu::Slot& slot : gpu_->slots)
    {
        if (!slot.pending || !slot.ended)
        {
            continue;
        }
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
        if (context->GetData(slot.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
        {
            continue;
        }
        std::uint64_t begin = 0;
        std::uint64_t end = 0;
        if (context->GetData(slot.begin.Get(), &begin, sizeof(begin), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            context->GetData(slot.end.Get(), &end, sizeof(end), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
        {
            continue;
        }
        slot.pending = false;
        if (disjoint.Disjoint != FALSE || disjoint.Frequency == 0 || end < begin)
        {
            continue;
        }
        if (slot.sequence > resultSequence)
        {
            resultSequence = slot.sequence;
            result = static_cast<double>(end - begin) * 1000.0 / static_cast<double>(disjoint.Frequency);
        }
    }
    return result;
}

void GpuTimer::OnDeviceLost() noexcept
{
    gpu_.reset();
}

bool GpuTimer::OnDeviceRestored(RenderDevice&)
{
    return Initialize().Ok();
}
} // namespace synaptix::render
