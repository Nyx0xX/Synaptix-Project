#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "renderer/D3D11Types.h"
#include <windows.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace Synaptix::Renderer {

enum class RenderCmdOp : uint16_t {
    Noop = 0,
    SetRenderTargets,
    SetViewport,
    SetScissor,
    Clear,
    DrawPrimitive,
    DrawIndexedPrimitive,
    DrawPrimitiveUP,
    DrawIndexedPrimitiveUP,
    StretchRect,
    CopyTexture,
    Begin3DSceneScale,
    Resolve3DSceneScale,
    FlushPendingBatch,
    InvalidateContextCache,
    DrawInstancedCrowd,
    Present,
};

struct alignas(8) RenderCmdHeader {
    RenderCmdOp op = RenderCmdOp::Noop;
    uint16_t flags = 0;
    uint32_t totalBytes = 0;
};

class D3D11CommandRing {
public:
    static constexpr uint32_t kBufferCount = 2u;

    struct FrameBuffer {
        std::vector<uint8_t> stream;
        std::vector<std::shared_ptr<void>> keptRefs;
        uint32_t commandCount = 0;
        bool inFlight = false;

        void ResetPayload() {
            stream.clear();
            keptRefs.clear();
            commandCount = 0;
        }
    };

    using ExecuteBufferFn = void (*)(void* userCtx, const FrameBuffer& buf);

    D3D11CommandRing() = default;
    ~D3D11CommandRing() { Stop(); }

    D3D11CommandRing(const D3D11CommandRing&) = delete;
    D3D11CommandRing& operator=(const D3D11CommandRing&) = delete;

    bool Start(ExecuteBufferFn executor, void* userCtx) {
        Stop();
        if (!executor) return false;
        executor_ = executor;
        userCtx_ = userCtx;
        stopRequested_ = false;
        writeIndex_ = 0;
        pendingHead_ = 0;
        pendingTail_ = 0;
        pendingCount_ = 0;
        executing_ = false;
        frameCounter_ = 0;
        for (auto& b : buffers_) {
            b.ResetPayload();
            b.inFlight = false;
            if (b.stream.capacity() < 8u * 1024u * 1024u) {
                b.stream.reserve(8u * 1024u * 1024u);
            }
        }
        running_ = true;
        thread_ = std::thread(&D3D11CommandRing::WorkerLoop, this);
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return workerTid_.load(std::memory_order_acquire) != 0; });
        }
        return true;
    }

    void Stop() {
        if (!running_) return;
        Drain();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopRequested_ = true;
        }
        cv_.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
        running_ = false;
        workerTid_.store(0, std::memory_order_release);
        for (auto& b : buffers_) {
            b.ResetPayload();
            b.inFlight = false;
        }
        executor_ = nullptr;
        userCtx_ = nullptr;
    }

    bool IsRunning() const { return running_; }
    DWORD WorkerThreadId() const { return workerTid_.load(std::memory_order_acquire); }
    bool IsOnWorkerThread() const {
        const DWORD tid = workerTid_.load(std::memory_order_acquire);
        return tid != 0 && tid == GetCurrentThreadId();
    }

    // Ensures the active write buffer (frameIdx & 1) is free from prior GPU submission.
    FrameBuffer& BeginWriteBuffer() {
        FrameBuffer& buf = buffers_[writeIndex_ & 1u];
        if (buf.inFlight) {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [&]() { return !buf.inFlight; });
        }
        return buf;
    }

    void* AllocateCommand(uint32_t alignedTotalBytes, RenderCmdOp op, uint16_t flags = 0) {
        const uint32_t padded = (alignedTotalBytes + 7u) & ~7u;
        FrameBuffer& buf = BeginWriteBuffer();
        const size_t offset = buf.stream.size();
        buf.stream.resize(offset + padded);
        auto* hdr = reinterpret_cast<RenderCmdHeader*>(buf.stream.data() + offset);
        hdr->op = op;
        hdr->flags = flags;
        hdr->totalBytes = padded;
        ++buf.commandCount;
        return buf.stream.data() + offset;
    }

    template <typename T>
    void KeepRef(const std::shared_ptr<T>& ptr) {
        if (!ptr) return;
        buffers_[writeIndex_ & 1u].keptRefs.push_back(std::static_pointer_cast<void>(ptr));
    }

    uint64_t SubmitAndFlip() {
        if (!running_) return frameCounter_;
        const uint32_t idx = writeIndex_ & 1u;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (buffers_[idx].commandCount > 0) {
                buffers_[idx].inFlight = true;
                pending_[pendingTail_] = idx;
                pendingTail_ = (pendingTail_ + 1u) % kBufferCount;
                ++pendingCount_;
            }
            ++frameCounter_;
            writeIndex_ = static_cast<uint32_t>(frameCounter_ & 1ull);
        }
        cv_.notify_one();
        return frameCounter_;
    }

    void Drain() {
        if (!running_ || IsOnWorkerThread()) return;
        // First wait for any already-submitted buffers to finish.
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return pendingCount_ == 0 && !executing_; });
        }
        // If current write buffer has unsubmitted commands, flush them and wait.
        const uint32_t idx = writeIndex_ & 1u;
        if (buffers_[idx].commandCount > 0) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                buffers_[idx].inFlight = true;
                pending_[pendingTail_] = idx;
                pendingTail_ = (pendingTail_ + 1u) % kBufferCount;
                ++pendingCount_;
                writeIndex_ ^= 1u;
            }
            cv_.notify_one();
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return pendingCount_ == 0 && !executing_; });
        }
    }

    uint64_t CurrentFrameIndex() const { return frameCounter_; }
    uint32_t ActiveWriteIndex() const { return writeIndex_ & 1u; }
    uint64_t ExecutedBatches() const { return executedBatches_.load(std::memory_order_acquire); }

private:
    void WorkerLoop() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            workerTid_.store(GetCurrentThreadId(), std::memory_order_release);
        }
        cv_.notify_all();

        for (;;) {
            uint32_t idx = 0;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this]() { return stopRequested_ || pendingCount_ > 0; });
                if (stopRequested_ && pendingCount_ == 0) {
                    break;
                }
                idx = pending_[pendingHead_];
                pendingHead_ = (pendingHead_ + 1u) % kBufferCount;
                --pendingCount_;
                executing_ = true;
            }

            FrameBuffer& buf = buffers_[idx];
            if (executor_ && buf.commandCount > 0) {
                executor_(userCtx_, buf);
                executedBatches_.fetch_add(1, std::memory_order_release);
            }
            buf.ResetPayload();

            {
                std::lock_guard<std::mutex> lock(mutex_);
                buf.inFlight = false;
                executing_ = false;
            }
            cv_.notify_all();
        }
    }

    FrameBuffer buffers_[kBufferCount]{};
    uint32_t writeIndex_ = 0;
    uint64_t frameCounter_ = 0;

    std::mutex mutex_;
    std::condition_variable cv_;
    uint32_t pending_[kBufferCount]{};
    uint32_t pendingHead_ = 0;
    uint32_t pendingTail_ = 0;
    uint32_t pendingCount_ = 0;
    bool executing_ = false;
    bool stopRequested_ = false;
    bool running_ = false;
    std::atomic<DWORD> workerTid_{0};
    std::atomic<uint64_t> executedBatches_{0};
    std::thread thread_;

    ExecuteBufferFn executor_ = nullptr;
    void* userCtx_ = nullptr;
};

} // namespace Synaptix::Renderer
