#ifndef BMMQ_AUDIO_SERVICE_HPP
#define BMMQ_AUDIO_SERVICE_HPP

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "AudioPipeline.hpp"
#include "plugins/AudioEngine.hpp"

namespace BMMQ {

struct AudioOutputTransportConfig {
    int deviceSampleRate = 48000;
    uint8_t channelCount = 1;
    std::size_t callbackChunkSamples = 256;
    std::size_t readyQueueChunks = 3;
    std::size_t prefillTargetChunks = 3;
};

struct AudioOutputTransportStats {
    std::size_t sourceQueueDepth = 0;
    std::size_t sourceQueueCapacity = 0;
    std::size_t sourceQueueOverruns = 0;
    std::size_t sourceBlocksProcessed = 0;
    std::size_t configuredReadyQueueChunks = 0;
    std::size_t prefillTargetChunks = 0;
    std::size_t readyQueueCapacityChunks = 0;
    std::size_t readyQueueUsableChunks = 0;
    std::size_t readyQueueDepth = 0;
    std::size_t readyQueueHighWaterChunks = 0;
    std::size_t readyQueueLowWaterChunks = 0;
    std::size_t readyQueueEmptyCount = 0;
    /// FIFO occupancy sampled at drain (audio callback) ticks — T2.2 Phase 2
    std::size_t readyQueueDrainOccupancyDepthLast = 0;
    std::size_t readyQueueDrainOccupancyHighWaterChunks = 0;
    std::size_t readyQueueDrainOccupancyLowWaterChunks = 0;
    std::size_t readyQueueDrainOccupancySampleCount = 0;
    std::size_t readyQueueDrainOccupancyUnder1ChunkCount = 0;
    std::size_t readyQueueDrainOccupancy1ChunkCount = 0;
    std::size_t readyQueueDrainOccupancy2ChunksCount = 0;
    std::size_t readyQueueDrainOccupancy3ChunksCount = 0;
    std::size_t readyQueueDrainOccupancy4ChunksCount = 0;
    std::size_t readyQueueDrainOccupancy5PlusChunksCount = 0;
    std::size_t drainCallbackCount = 0;
    std::size_t drainRequestedSamples = 0;
    std::size_t drainReadySamples = 0;
    std::size_t underrunCount = 0;
    std::size_t silenceSamplesFilled = 0;
    std::size_t workerProductionAttempts = 0;
    std::size_t workerProductionSourceEmptyFailures = 0;
    std::size_t workerProductionReadyQueueFullFailures = 0;
    std::size_t workerProducedBlocks = 0;
    std::size_t workerLoopIterations = 0;
    std::size_t workerWakeProducedBlocks0Count = 0;
    std::size_t workerWakeProducedBlocks1Count = 0;
    std::size_t workerWakeProducedBlocks2Count = 0;
    std::size_t workerWakeProducedBlocks3PlusCount = 0;
    std::size_t workerProductionSourceBufferedSamplesSuccessLast = 0;
    std::size_t workerProductionSourceBufferedSamplesFailureLast = 0;
    std::size_t droppedReadyBlocks = 0;
    std::size_t workerWakeCount = 0;
    std::size_t workerCallbackWakeCount = 0;
    std::size_t workerEmulationWakeCount = 0;
    std::size_t workerTimeoutWakeCount = 0;
    std::size_t workerWakeSourceBufferedSamplesLast = 0;
    std::size_t workerWakeSourceBufferedSamplesHighWater = 0;
    std::size_t workerWakeSourceBufferedSamplesLowWater = 0;
    std::size_t appendRecentPcmCallCount = 0;
    std::size_t appendRecentPcmSamplesAppended = 0;
    std::size_t staleEpochDropCount = 0;
    std::size_t epochBumpCount = 0;
    std::size_t primedTransitionCount = 0;
    std::size_t primingSilenceCallbackCount = 0;
    std::size_t primingSilenceSamples = 0;
    std::uint64_t lifecycleEpoch = 1;
    bool primedForDrain = false;
    std::size_t drainCallbackDurationSampleCount = 0;
    std::int64_t drainCallbackDurationLastNanos = 0;
    std::int64_t drainCallbackDurationHighWaterNanos = 0;
    std::int64_t drainCallbackDurationP50Nanos = 0;
    std::int64_t drainCallbackDurationP95Nanos = 0;
    std::int64_t drainCallbackDurationP99Nanos = 0;
    std::int64_t drainCallbackDurationP999Nanos = 0;
    std::size_t drainCallbackDurationUnder50usCount = 0;
    std::size_t drainCallbackDuration50To100usCount = 0;
    std::size_t drainCallbackDuration100To250usCount = 0;
    std::size_t drainCallbackDuration250To500usCount = 0;
    std::size_t drainCallbackDuration500usTo1msCount = 0;
    std::size_t drainCallbackDuration1To2msCount = 0;
    std::size_t drainCallbackDuration2To5msCount = 0;
    std::size_t drainCallbackDuration5To10msCount = 0;
    std::size_t drainCallbackDurationOver10msCount = 0;
    std::size_t workerEmulationWakeLatencySampleCount = 0;
    std::int64_t workerEmulationWakeLatencyLastNs = 0;
    std::int64_t workerEmulationWakeLatencyHighWaterNs = 0;
    std::size_t workerEmulationWakeLatencyUnder100usCount = 0;
    std::size_t workerEmulationWakeLatency100To500usCount = 0;
    std::size_t workerEmulationWakeLatency500usTo1msCount = 0;
    std::size_t workerEmulationWakeLatency1To2msCount = 0;
    std::size_t workerEmulationWakeLatency2To5msCount = 0;
    std::size_t workerEmulationWakeLatency5To10msCount = 0;
    std::size_t workerEmulationWakeLatency10To20msCount = 0;
    std::size_t workerEmulationWakeLatencyOver20msCount = 0;
    std::size_t workerWakePeriodMilliseconds = 0;
};

class AudioService {
public:
    AudioService() = default;

    explicit AudioService(AudioEngineConfig config)
        : engine_(std::move(config)) {}

    ~AudioService()
    {
        stopOutputTransport();
    }

    [[nodiscard]] AudioEngine& engine() noexcept
    {
        return engine_;
    }

    [[nodiscard]] const AudioEngine& engine() const noexcept
    {
        return engine_;
    }

    [[nodiscard]] AudioPipeline& pipeline() noexcept
    {
        return pipeline_;
    }

    [[nodiscard]] const AudioPipeline& pipeline() const noexcept
    {
        return pipeline_;
    }

    [[nodiscard]] bool addProcessor(std::unique_ptr<IAudioProcessor> processor)
    {
        if (!guardResetSafety(false)) {
            return false;
        }
        if (processor == nullptr || !isLiveCallbackCompatible(*processor)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(false)) {
            return false;
        }
        pipeline_.addProcessor(std::move(processor));
        return true;
    }

    [[nodiscard]] bool clearProcessors()
    {
        if (!guardResetSafety(false)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(false)) {
            return false;
        }
        pipeline_.clearProcessors();
        return true;
    }

    [[nodiscard]] bool configureFixedCallbackCapacity(std::size_t callbackSamples)
    {
        if (!guardResetSafety(false)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(false)) {
            return false;
        }

        callbackCapacitySamples_ = std::max<std::size_t>(callbackSamples, 1u);
        pipeline_.configureFixedCapacity(callbackCapacitySamples_);
        pipelineOutputScratch_.assign(callbackCapacitySamples_, 0);
        return true;
    }

    [[nodiscard]] bool configureOutputTransport(AudioOutputTransportConfig config)
    {
        if (!allowLifecycleMutation()) {
            return false;
        }
        if (!guardResetSafety(false)) {
            return false;
        }

        // Stop the transport worker before modifying readyBlocks_ to prevent
        // data races between the worker writing block.samples and the reconfigure
        // resizing the ring buffer (TSAN race fix).
        const bool wasRunning = outputTransportRunning_.load(std::memory_order_acquire);
        if (wasRunning) {
            outputTransportStopRequested_.store(true, std::memory_order_release);
            outputTransportCv_.notify_all();
            if (outputTransportWorker_.joinable()) {
                outputTransportWorker_.join();
            }
            outputTransportRunning_.store(false, std::memory_order_release);
        }

        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(false)) {
            return false;
        }

        config.deviceSampleRate = std::max(config.deviceSampleRate, 1);
        config.channelCount = std::max<uint8_t>(config.channelCount, 1u);
        config.callbackChunkSamples = std::max<std::size_t>(config.callbackChunkSamples, 1u);
        config.readyQueueChunks = std::max<std::size_t>(config.readyQueueChunks, 1u);
        config.prefillTargetChunks = std::clamp<std::size_t>(config.prefillTargetChunks, 1u, config.readyQueueChunks);

        outputTransportConfig_ = config;
        readyBlocks_.assign(config.readyQueueChunks + 1u, ReadyBlock{});
        for (auto& block : readyBlocks_) {
            block.samples.assign(config.callbackChunkSamples, 0);
            block.epoch = transportEpoch_.load(std::memory_order_acquire);
        }
        producerScratch_.assign(config.callbackChunkSamples, 0);
        transportPipelineScratch_.assign(config.callbackChunkSamples, 0);
        clearReadyQueue();
        bumpTransportEpochLocked();
        resetTransportStats();
        outputTransportConfigured_ = true;

        if (wasRunning) {
            bumpTransportEpochLocked();
            outputTransportStopRequested_.store(false, std::memory_order_release);
            outputTransportRunning_.store(true, std::memory_order_release);
            outputTransportWorker_ = std::thread([this]() { outputTransportWorkerLoop(); });
            outputTransportCv_.notify_one();
        }

        return true;
    }

    [[nodiscard]] bool startOutputTransport()
    {
        if (!allowLifecycleMutation()) {
            return false;
        }
        if (!guardResetSafety(false)) {
            return false;
        }

        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(false) || !outputTransportConfigured_) {
            return false;
        }
        if (outputTransportRunning_.load(std::memory_order_acquire)) {
            return true;
        }

        bumpTransportEpochLocked();
        if (engine_.bufferedSamples() != 0u) {
            (void)produceReadyOutputBlock();
        }
        outputTransportStopRequested_.store(false, std::memory_order_release);
        outputTransportRunning_.store(true, std::memory_order_release);
        outputTransportWorker_ = std::thread([this]() { outputTransportWorkerLoop(); });
        outputTransportCv_.notify_one();
        return true;
    }

    void stopOutputTransport() noexcept
    {
        if (!allowLifecycleMutation()) {
            return;
        }
        const bool wasRunning = outputTransportRunning_.load(std::memory_order_acquire);
        outputTransportStopRequested_.store(true, std::memory_order_release);
        outputTransportCv_.notify_all();
        if (outputTransportWorker_.joinable()) {
            outputTransportWorker_.join();
        }
        if (wasRunning) {
            outputTransportRunning_.store(false, std::memory_order_release);
            clearReadyQueue();
        }
        if (backendPausedOrClosed_.load(std::memory_order_acquire)) {
            backendPausedOrClosed_.store(true, std::memory_order_release);
        }
    }

    // Reports whether reset/configure calls are currently safe relative to the audio callback.
    // Callers should check this before invoking reset/configure methods.
    [[nodiscard]] bool canPerformReset() const noexcept
    {
        return backendPausedOrClosed_.load(std::memory_order_acquire) &&
               !outputTransportRunning_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::uint64_t lifecycleEpoch() const noexcept
    {
        return transportEpoch_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool primedForDrain() const noexcept
    {
        return transportPrimedForDrain_.load(std::memory_order_acquire);
    }

    void setLifecycleContractEnforced(bool enforced) noexcept
    {
        enforceLifecycleContract_.store(enforced, std::memory_order_release);
    }

    void beginLifecycleMutationScope() noexcept
    {
        lifecycleMutationScopeDepth_.fetch_add(1u, std::memory_order_acq_rel);
    }

    void endLifecycleMutationScope() noexcept
    {
        const auto depth = lifecycleMutationScopeDepth_.load(std::memory_order_acquire);
        if (depth != 0u) {
            lifecycleMutationScopeDepth_.fetch_sub(1u, std::memory_order_acq_rel);
        }
    }

    [[nodiscard]] std::size_t lifecycleContractDeniedCalls() const noexcept
    {
        return lifecycleContractDeniedCalls_.load(std::memory_order_relaxed);
    }

    void bumpLifecycleEpochBarrier() noexcept
    {
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        bumpTransportEpochLocked();
    }

    // Marks whether the backend callback/output thread is paused/closed.
    // Reset/configure is only safe when this is true and the output transport worker is stopped.
    void setBackendPausedOrClosed(bool pausedOrClosed) noexcept
    {
        if (!allowLifecycleMutation()) {
            return;
        }
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        backendPausedOrClosed_.store(pausedOrClosed, std::memory_order_release);
        if (pausedOrClosed) {
            bumpTransportEpochLocked();
        }
    }

    // Backend-only drain gate used by asynchronous priming. This does not
    // mutate transport epochs or queue contents.
    void setBackendDrainActive(bool active) noexcept
    {
        backendPausedOrClosed_.store(!active, std::memory_order_release);
    }

    // Not real-time safe. Requires canPerformReset() == true.
    // In debug builds, unsafe calls trigger an assertion and return early.
    [[nodiscard]] bool resetStream() noexcept
    {
        if (!allowLifecycleMutation()) {
            return false;
        }
        if (!guardResetSafety(true)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(true)) {
            return false;
        }
        engine_.resetStream();
        bumpTransportEpochLocked();
        return true;
    }

    // Not real-time safe. Requires canPerformReset() == true.
    // In debug builds, unsafe calls trigger an assertion and return early.
    [[nodiscard]] bool resetStats() noexcept
    {
        if (!allowLifecycleMutation()) {
            return false;
        }
        if (!guardResetSafety(true)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(true)) {
            return false;
        }
        engine_.resetStats();
        bumpTransportEpochLocked();
        return true;
    }

    // Not real-time safe. Requires canPerformReset() == true.
    // In debug builds, unsafe calls trigger an assertion and return early.
    [[nodiscard]] bool configureEngine(const AudioEngineConfig& config)
    {
        if (!allowLifecycleMutation()) {
            return false;
        }
        if (!guardResetSafety(true)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(nonRealTimeMutex_);
        if (!guardResetSafety(true)) {
            return false;
        }
        engine_.configure(config);
        callbackCapacitySamples_ = std::max<std::size_t>(engine_.config().frameChunkSamples, 1u);
        pipeline_.configureFixedCapacity(callbackCapacitySamples_);
        pipelineOutputScratch_.assign(callbackCapacitySamples_, 0);
        bumpTransportEpochLocked();
        return true;
    }

    void appendRecentPcm(std::span<const int16_t> pcm, uint64_t frameCounter)
    {
        AudioSourceBlock block;
        block.sampleRate = static_cast<std::uint32_t>(std::max(engine_.config().sourceSampleRate, 1));
        block.channelCount = engine_.config().channelCount;
        block.frameCounter = frameCounter;
        block.lifecycleEpoch = transportEpoch_.load(std::memory_order_acquire);
        block.mixedSamples.assign(pcm.begin(), pcm.end());
        (void)submitSourceBlock(std::move(block));
    }

    [[nodiscard]] bool submitSourceBlock(AudioSourceBlock block) noexcept
    {
        if (block.mixedSamples.empty()) return true;
        block.lifecycleEpoch = transportEpoch_.load(std::memory_order_acquire);
        const auto write = sourceWriteIndex_.load(std::memory_order_relaxed);
        const auto next = (write + 1u) % sourceBlocks_.size();
        if (next == sourceReadIndex_.load(std::memory_order_acquire)) {
            sourceQueueOverrunCount_.fetch_add(1u, std::memory_order_relaxed);
            return false;
        }
        const auto sampleCount = block.mixedSamples.size();
        sourceBlocks_[write] = std::move(block);
        sourceWriteIndex_.store(next, std::memory_order_release);
        transportAppendRecentPcmCallCount_.fetch_add(1u, std::memory_order_relaxed);
        transportAppendRecentPcmSamplesAppended_.fetch_add(sampleCount, std::memory_order_relaxed);
        appendNotifyTimeNs_.store(
            std::chrono::steady_clock::now().time_since_epoch().count(),
            std::memory_order_relaxed);
        outputTransportCv_.notify_one();
        return true;
    }

    [[nodiscard]] bool produceReadyOutputBlock() noexcept
    {
        // Epoch transitions must cover publication as well as source draining.
        std::lock_guard<std::mutex> productionLock(outputProductionMutex_);
        drainSourceBlocks();
        transportWorkerProductionAttemptCount_.fetch_add(1u, std::memory_order_relaxed);
        if (!outputTransportConfigured_ || producerScratch_.empty()) {
            transportWorkerProductionSourceBufferedSamplesFailureLast_.store(0u, std::memory_order_relaxed);
            return false;
        }
        const auto sourceBufferedSamples = engine_.bufferedSamples();
        const auto queueDepth = readyQueueDepth();
        // Recover a drained FIFO by consuming source slightly more slowly for
        // one block. Once one block remains queued, return to the nominal rate
        // so steady-state audio pitch is not biased.
        engine_.setTransportRateCorrection(queueDepth == 0u ? 0.995 : 1.0);
        const auto requiredSourceSamples = engine_.sourceSamplesRequired(producerScratch_.size());
        if (sourceBufferedSamples < requiredSourceSamples) {
            transportWorkerProductionSourceBufferedSamplesFailureLast_.store(0u, std::memory_order_relaxed);
            transportWorkerProductionSourceEmptyFailureCount_.fetch_add(1u, std::memory_order_relaxed);
            return false;
        }

        const auto writeIndex = readyWriteIndex_.load(std::memory_order_relaxed);
        const auto nextWriteIndex = nextReadyIndex(writeIndex);
        if (nextWriteIndex == readyReadIndex_.load(std::memory_order_acquire)) {
            transportWorkerProductionSourceBufferedSamplesFailureLast_.store(
                sourceBufferedSamples, std::memory_order_relaxed);
            transportDroppedReadyBlocks_.fetch_add(1u, std::memory_order_relaxed);
            transportWorkerProductionReadyQueueFullFailureCount_.fetch_add(1u, std::memory_order_relaxed);
            return false;
        }

        renderForOutputWithScratch(
            std::span<int16_t>(producerScratch_.data(), producerScratch_.size()),
            transportPipelineScratch_);
        auto& block = readyBlocks_[writeIndex];
        block.samples = producerScratch_;
        block.epoch = transportEpoch_.load(std::memory_order_acquire);
        readyWriteIndex_.store(nextWriteIndex, std::memory_order_release);
        transportWorkerProductionSourceBufferedSamplesSuccessLast_.store(
            sourceBufferedSamples, std::memory_order_relaxed);
        transportWorkerProducedBlocks_.fetch_add(1u, std::memory_order_relaxed);
        const auto depth = readyQueueDepth();
        noteReadyQueueHighWater(depth);
        maybeMarkTransportPrimed(depth);
        return true;
    }

    void drainReadyOutput(std::span<int16_t> output) noexcept
    {
        transportDrainCallbackCount_.fetch_add(1u, std::memory_order_relaxed);
        transportDrainRequestedSamples_.fetch_add(output.size(), std::memory_order_relaxed);
        // A control-plane reset closes admission and waits for an existing
        // drain. The callback never waits, takes a mutex, or touches the ring
        // while its indices are being reset.
        ReadyDrainScope drainScope(readyDrainState_);
        if (!drainScope.entered()) {
            std::fill(output.begin(), output.end(), 0);
            transportPrimingSilenceCallbackCount_.fetch_add(1u, std::memory_order_relaxed);
            transportPrimingSilenceSamples_.fetch_add(output.size(), std::memory_order_relaxed);
            return;
        }
        // T2.2 Phase 2: sample FIFO occupancy at each drain callback tick
        const auto fifoDepth = readyQueueDepth();
        recordReadyQueueDrainOccupancy(fifoDepth);
        if (output.empty()) {
            return;
        }

        if (!transportPrimedForDrain_.load(std::memory_order_acquire)) {
            std::fill(output.begin(), output.end(), 0);
            transportPrimingSilenceCallbackCount_.fetch_add(1u, std::memory_order_relaxed);
            transportPrimingSilenceSamples_.fetch_add(output.size(), std::memory_order_relaxed);
            return;
        }

        const auto readIndex = readyReadIndex_.load(std::memory_order_relaxed);
        if (readIndex == readyWriteIndex_.load(std::memory_order_acquire)) {
            // Queue empty: zero-fill and return.
            // Worker will proactively produce when FIFO depth drops below 2.
            std::fill(output.begin(), output.end(), 0);
            transportReadyQueueEmptyCount_.fetch_add(1u, std::memory_order_relaxed);
            transportUnderrunCount_.fetch_add(1u, std::memory_order_relaxed);
            transportSilenceSamplesFilled_.fetch_add(output.size(), std::memory_order_relaxed);
            // Re-establish the configured prefill margin instead of resuming
            // from a single just-in-time block after an underrun.
            transportPrimedForDrain_.store(false, std::memory_order_release);
            return;
        }

        const auto& block = readyBlocks_[readIndex];
        const auto copyCount = std::min(output.size(), block.samples.size());
        if (copyCount > 0u) {
            std::memmove(output.data(), block.samples.data(), copyCount * sizeof(int16_t));
            transportDrainReadySamples_.fetch_add(copyCount, std::memory_order_relaxed);
        }
        if (copyCount < output.size()) {
            std::fill(output.begin() + static_cast<std::ptrdiff_t>(copyCount), output.end(), 0);
            transportSilenceSamplesFilled_.fetch_add(output.size() - copyCount, std::memory_order_relaxed);
        }

        readyReadIndex_.store(nextReadyIndex(readIndex), std::memory_order_release);
    }

    [[nodiscard]] AudioOutputTransportStats transportStats() const noexcept
    {
        AudioOutputTransportStats stats;
        const auto sourceRead = sourceReadIndex_.load(std::memory_order_acquire);
        const auto sourceWrite = sourceWriteIndex_.load(std::memory_order_acquire);
        stats.sourceQueueDepth = sourceWrite >= sourceRead ? sourceWrite - sourceRead
            : sourceBlocks_.size() - sourceRead + sourceWrite;
        stats.sourceQueueCapacity = sourceBlocks_.size() - 1u;
        stats.sourceQueueOverruns = sourceQueueOverrunCount_.load(std::memory_order_relaxed);
        stats.sourceBlocksProcessed = sourceBlocksProcessed_.load(std::memory_order_relaxed);
        stats.configuredReadyQueueChunks = outputTransportConfig_.readyQueueChunks;
        stats.prefillTargetChunks = prefillTargetChunks();
        const auto queueCapacity = readyBlocks_.empty() ? 0u : (readyBlocks_.size() - 1u);
        stats.readyQueueCapacityChunks = queueCapacity;
        stats.readyQueueUsableChunks = queueCapacity;
        stats.readyQueueDepth = readyQueueDepth();
        stats.readyQueueHighWaterChunks = transportReadyQueueHighWaterChunks_.load(std::memory_order_relaxed);
        stats.readyQueueLowWaterChunks = transportReadyQueueLowWaterChunks_.load(std::memory_order_relaxed);
        stats.readyQueueEmptyCount = transportReadyQueueEmptyCount_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancyDepthLast = transportReadyQueueDrainOccupancyDepthLast_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancyHighWaterChunks = transportReadyQueueDrainOccupancyHighWaterChunks_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancySampleCount = transportReadyQueueDrainOccupancySampleCount_.load(std::memory_order_relaxed);
        if (stats.readyQueueDrainOccupancySampleCount != 0u) {
            stats.readyQueueDrainOccupancyLowWaterChunks = transportReadyQueueDrainOccupancyLowWaterChunks_.load(std::memory_order_relaxed);
        }
        stats.readyQueueDrainOccupancyUnder1ChunkCount = transportReadyQueueDrainOccupancyUnder1ChunkCount_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancy1ChunkCount = transportReadyQueueDrainOccupancy1ChunkCount_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancy2ChunksCount = transportReadyQueueDrainOccupancy2ChunksCount_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancy3ChunksCount = transportReadyQueueDrainOccupancy3ChunksCount_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancy4ChunksCount = transportReadyQueueDrainOccupancy4ChunksCount_.load(std::memory_order_relaxed);
        stats.readyQueueDrainOccupancy5PlusChunksCount = transportReadyQueueDrainOccupancy5PlusChunksCount_.load(std::memory_order_relaxed);
        stats.drainCallbackCount = transportDrainCallbackCount_.load(std::memory_order_relaxed);
        stats.drainRequestedSamples = transportDrainRequestedSamples_.load(std::memory_order_relaxed);
        stats.drainReadySamples = transportDrainReadySamples_.load(std::memory_order_relaxed);
        stats.underrunCount = transportUnderrunCount_.load(std::memory_order_relaxed);
        stats.silenceSamplesFilled = transportSilenceSamplesFilled_.load(std::memory_order_relaxed);
        stats.workerProductionAttempts = transportWorkerProductionAttemptCount_.load(std::memory_order_relaxed);
        stats.workerProductionSourceEmptyFailures =
            transportWorkerProductionSourceEmptyFailureCount_.load(std::memory_order_relaxed);
        stats.workerProductionReadyQueueFullFailures =
            transportWorkerProductionReadyQueueFullFailureCount_.load(std::memory_order_relaxed);
        stats.workerProducedBlocks = transportWorkerProducedBlocks_.load(std::memory_order_relaxed);
        stats.workerLoopIterations = transportWorkerLoopIterations_.load(std::memory_order_relaxed);
        stats.workerWakeProducedBlocks0Count =
            transportWorkerWakeProducedBlocks0Count_.load(std::memory_order_relaxed);
        stats.workerWakeProducedBlocks1Count =
            transportWorkerWakeProducedBlocks1Count_.load(std::memory_order_relaxed);
        stats.workerWakeProducedBlocks2Count =
            transportWorkerWakeProducedBlocks2Count_.load(std::memory_order_relaxed);
        stats.workerWakeProducedBlocks3PlusCount =
            transportWorkerWakeProducedBlocks3PlusCount_.load(std::memory_order_relaxed);
        stats.workerProductionSourceBufferedSamplesSuccessLast =
            transportWorkerProductionSourceBufferedSamplesSuccessLast_.load(std::memory_order_relaxed);
        stats.workerProductionSourceBufferedSamplesFailureLast =
            transportWorkerProductionSourceBufferedSamplesFailureLast_.load(std::memory_order_relaxed);
        stats.droppedReadyBlocks = transportDroppedReadyBlocks_.load(std::memory_order_relaxed);
        stats.workerWakeCount = transportWorkerWakeCount_.load(std::memory_order_relaxed);
        stats.workerCallbackWakeCount = 0;
        stats.workerEmulationWakeCount = transportWorkerEmulationWakeCount_.load(std::memory_order_relaxed);
        stats.workerTimeoutWakeCount = transportWorkerTimeoutWakeCount_.load(std::memory_order_relaxed);
        stats.workerWakeSourceBufferedSamplesLast =
            transportWorkerWakeSourceBufferedSamplesLast_.load(std::memory_order_relaxed);
        stats.workerWakeSourceBufferedSamplesHighWater =
            transportWorkerWakeSourceBufferedSamplesHighWater_.load(std::memory_order_relaxed);
        stats.workerWakeSourceBufferedSamplesLowWater =
            transportWorkerWakeSourceBufferedSamplesLowWater_.load(std::memory_order_relaxed);
        stats.appendRecentPcmCallCount =
            transportAppendRecentPcmCallCount_.load(std::memory_order_relaxed);
        stats.appendRecentPcmSamplesAppended =
            transportAppendRecentPcmSamplesAppended_.load(std::memory_order_relaxed);
        stats.staleEpochDropCount =
            transportStaleEpochDropCount_.load(std::memory_order_relaxed);
        stats.epochBumpCount = transportEpochBumpCount_.load(std::memory_order_relaxed);
        stats.lifecycleEpoch = transportEpoch_.load(std::memory_order_acquire);
        stats.primedTransitionCount =
            transportPrimedTransitionCount_.load(std::memory_order_relaxed);
        stats.primingSilenceCallbackCount =
            transportPrimingSilenceCallbackCount_.load(std::memory_order_relaxed);
        stats.primingSilenceSamples =
            transportPrimingSilenceSamples_.load(std::memory_order_relaxed);
        stats.primedForDrain = transportPrimedForDrain_.load(std::memory_order_acquire);
        stats.drainCallbackDurationSampleCount =
            transportDrainDurationSampleCount_.load(std::memory_order_relaxed);
        stats.drainCallbackDurationLastNanos =
            transportDrainDurationLastNanos_.load(std::memory_order_relaxed);
        stats.drainCallbackDurationHighWaterNanos =
            transportDrainDurationHighWaterNanos_.load(std::memory_order_relaxed);
        stats.drainCallbackDurationUnder50usCount =
            transportDrainDurationBuckets_[0].load(std::memory_order_relaxed);
        stats.drainCallbackDuration50To100usCount =
            transportDrainDurationBuckets_[1].load(std::memory_order_relaxed);
        stats.drainCallbackDuration100To250usCount =
            transportDrainDurationBuckets_[2].load(std::memory_order_relaxed);
        stats.drainCallbackDuration250To500usCount =
            transportDrainDurationBuckets_[3].load(std::memory_order_relaxed);
        stats.drainCallbackDuration500usTo1msCount =
            transportDrainDurationBuckets_[4].load(std::memory_order_relaxed);
        stats.drainCallbackDuration1To2msCount =
            transportDrainDurationBuckets_[5].load(std::memory_order_relaxed);
        stats.drainCallbackDuration2To5msCount =
            transportDrainDurationBuckets_[6].load(std::memory_order_relaxed);
        stats.drainCallbackDuration5To10msCount =
            transportDrainDurationBuckets_[7].load(std::memory_order_relaxed);
        stats.drainCallbackDurationOver10msCount =
            transportDrainDurationBuckets_[8].load(std::memory_order_relaxed);
        stats.drainCallbackDurationP50Nanos =
            static_cast<std::int64_t>(estimateDrainDurationPercentileBound(0.50));
        stats.drainCallbackDurationP95Nanos =
            static_cast<std::int64_t>(estimateDrainDurationPercentileBound(0.95));
        stats.drainCallbackDurationP99Nanos =
            static_cast<std::int64_t>(estimateDrainDurationPercentileBound(0.99));
        stats.drainCallbackDurationP999Nanos =
            static_cast<std::int64_t>(estimateDrainDurationPercentileBound(0.999));
        stats.workerEmulationWakeLatencySampleCount =
            transportWorkerEmulationWakeLatencySampleCount_.load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatencyLastNs =
            transportWorkerEmulationWakeLatencyLastNs_.load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatencyHighWaterNs =
            transportWorkerEmulationWakeLatencyHighWaterNs_.load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatencyUnder100usCount =
            transportWorkerEmulationWakeLatencyBuckets_[0].load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatency100To500usCount =
            transportWorkerEmulationWakeLatencyBuckets_[1].load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatency500usTo1msCount =
            transportWorkerEmulationWakeLatencyBuckets_[2].load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatency1To2msCount =
            transportWorkerEmulationWakeLatencyBuckets_[3].load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatency2To5msCount =
            transportWorkerEmulationWakeLatencyBuckets_[4].load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatency5To10msCount =
            transportWorkerEmulationWakeLatencyBuckets_[5].load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatency10To20msCount =
            transportWorkerEmulationWakeLatencyBuckets_[6].load(std::memory_order_relaxed);
        stats.workerEmulationWakeLatencyOver20msCount =
            transportWorkerEmulationWakeLatencyBuckets_[7].load(std::memory_order_relaxed);
        stats.workerWakePeriodMilliseconds = static_cast<std::size_t>(outputTransportWakePeriod().count());
        return stats;
    }

    void noteDrainCallbackDuration(std::chrono::nanoseconds duration) noexcept
    {
        const auto nanos = std::max<std::int64_t>(duration.count(), 0);
        transportDrainDurationLastNanos_.store(nanos, std::memory_order_relaxed);
        auto previous = transportDrainDurationHighWaterNanos_.load(std::memory_order_relaxed);
        while (nanos > previous &&
               !transportDrainDurationHighWaterNanos_.compare_exchange_weak(
                   previous,
                   nanos,
                   std::memory_order_relaxed,
                   std::memory_order_relaxed)) {
        }
        transportDrainDurationSampleCount_.fetch_add(1u, std::memory_order_relaxed);
        transportDrainDurationBuckets_[drainDurationBucketIndex(static_cast<std::uint64_t>(nanos))]
            .fetch_add(1u, std::memory_order_relaxed);
    }

    // Synchronous compatibility helper. Do not call this from audio callback/output threads;
    // production backends should use drainReadyOutput() and let the service-owned worker
    // perform render/resample/pipeline work.
    void renderForOutput(std::span<int16_t> output) noexcept
    {
        drainSourceBlocks(output.size() <= pipelineOutputScratch_.size());
        renderForOutputWithScratch(output, pipelineOutputScratch_);
    }

private:
    static constexpr unsigned kDrainActive = 1u;
    static constexpr unsigned kDrainSuspended = 2u;

    class ReadyDrainScope {
    public:
        explicit ReadyDrainScope(std::atomic<unsigned>& state) noexcept
            : state_(state)
        {
            unsigned expected = 0u;
            entered_ = state_.compare_exchange_strong(
                expected, kDrainActive, std::memory_order_acquire, std::memory_order_relaxed);
        }

        ~ReadyDrainScope()
        {
            if (entered_) state_.fetch_and(~kDrainActive, std::memory_order_release);
        }

        [[nodiscard]] bool entered() const noexcept { return entered_; }

    private:
        std::atomic<unsigned>& state_;
        bool entered_ = false;
    };

    [[nodiscard]] bool allowLifecycleMutation() const noexcept
    {
        if (!enforceLifecycleContract_.load(std::memory_order_acquire)) {
            return true;
        }
        if (lifecycleMutationScopeDepth_.load(std::memory_order_acquire) != 0u) {
            return true;
        }
        lifecycleContractDeniedCalls_.fetch_add(1u, std::memory_order_relaxed);
        return false;
    }

    struct ReadyBlock {
        std::vector<int16_t> samples{};
        std::uint64_t epoch = 1;
    };

    void renderForOutputWithScratch(std::span<int16_t> output, std::vector<int16_t>& scratch) noexcept
    {
        engine_.render(output);
        (void)scratch;
    }

    void drainSourceBlocks(bool chunkOversize = true) noexcept
    {
        std::lock_guard<std::mutex> sourceDrainLock(sourceDrainMutex_);
        auto read = sourceReadIndex_.load(std::memory_order_relaxed);
        const auto write = sourceWriteIndex_.load(std::memory_order_acquire);
        while (read != write) {
            AudioSourceBlock block = std::move(sourceBlocks_[read]);
            read = (read + 1u) % sourceBlocks_.size();
            sourceReadIndex_.store(read, std::memory_order_release);
            if (block.lifecycleEpoch != transportEpoch_.load(std::memory_order_acquire)) {
                transportStaleEpochDropCount_.fetch_add(1u, std::memory_order_relaxed);
                continue;
            }
            std::span<const std::int16_t> samples = block.mixedSamples;
            if (!pipeline_.empty()) {
                if (pipelineOutputScratch_.size() < samples.size()) {
                    if (chunkOversize && block.voices.empty() && block.events.empty() && !pipelineOutputScratch_.empty()) {
                        auto originalSamples = block.mixedSamples;
                        bool processingFailed = false;
                        for (std::size_t offset = 0u; offset < block.mixedSamples.size();
                             offset += pipelineOutputScratch_.size()) {
                            const auto count = std::min(pipelineOutputScratch_.size(),
                                                        block.mixedSamples.size() - offset);
                            AudioSourceBlockView view{
                                .mixed = {std::span<const std::int16_t>(block.mixedSamples.data() + offset, count),
                                          static_cast<int>(block.sampleRate), block.channelCount},
                                .voices = {},
                                .voiceStems = {},
                                .events = {},
                                .frameCounter = block.frameCounter,
                                .firstSampleFrame = block.firstSampleFrame + offset / std::max<std::uint8_t>(block.channelCount, 1u),
                                .lifecycleEpoch = block.lifecycleEpoch,
                            };
                            std::size_t produced = 0u;
                            if (!pipeline_.processSource(view, pipelineOutputScratch_, produced) || produced != count) {
                                engine_.notePipelineCapacitySkip();
                                processingFailed = true;
                                break;
                            }
                            std::copy_n(pipelineOutputScratch_.begin(), static_cast<std::ptrdiff_t>(count),
                                        block.mixedSamples.begin() + static_cast<std::ptrdiff_t>(offset));
                        }
                        if (processingFailed) {
                            block.mixedSamples = std::move(originalSamples);
                        }
                        samples = block.mixedSamples;
                    } else {
                        engine_.notePipelineCapacitySkip();
                    }
                } else {
                    AudioSourceBlockView view{
                        .mixed = {samples, static_cast<int>(block.sampleRate), block.channelCount},
                        .voices = block.voices,
                        .voiceStems = block.voiceStems,
                        .events = block.events,
                        .frameCounter = block.frameCounter,
                        .firstSampleFrame = block.firstSampleFrame,
                        .lifecycleEpoch = block.lifecycleEpoch,
                    };
                    std::size_t produced = 0u;
                    if (pipeline_.processSource(view, pipelineOutputScratch_, produced) &&
                        produced == samples.size()) {
                        samples = std::span<const std::int16_t>(pipelineOutputScratch_.data(), produced);
                    } else {
                        engine_.notePipelineCapacitySkip();
                    }
                }
            }
            engine_.appendRecentPcm(samples, block.frameCounter);
            sourceBlocksProcessed_.fetch_add(1u, std::memory_order_relaxed);
        }
    }

    [[nodiscard]] static bool isLiveCallbackCompatible(const IAudioProcessor& processor) noexcept
    {
        const auto caps = processor.capabilities();
        return caps.realtimeSafe && caps.fixedCapacityOutput;
    }

    [[nodiscard]] bool guardResetSafety(bool assertOnUnsafe) const noexcept
    {
        const bool safe = canPerformReset();
        if (assertOnUnsafe) {
            assert((safe) && "AudioService reset/configure called while audio callback may be active");
        }
        return safe;
    }

    [[nodiscard]] std::size_t nextReadyIndex(std::size_t index) const noexcept
    {
        const auto size = readyBlocks_.size();
        return size == 0u ? 0u : (index + 1u) % size;
    }

    [[nodiscard]] std::size_t readyQueueDepth() const noexcept
    {
        const auto size = readyBlocks_.size();
        if (size == 0u) {
            return 0u;
        }
        const auto readIndex = readyReadIndex_.load(std::memory_order_acquire);
        const auto writeIndex = readyWriteIndex_.load(std::memory_order_acquire);
        if (writeIndex >= readIndex) {
            return writeIndex - readIndex;
        }
        return size - (readIndex - writeIndex);
    }

    void noteReadyQueueHighWater(std::size_t depth) noexcept
    {
        auto previous = transportReadyQueueHighWaterChunks_.load(std::memory_order_relaxed);
        while (depth > previous &&
               !transportReadyQueueHighWaterChunks_.compare_exchange_weak(
                   previous, depth, std::memory_order_relaxed, std::memory_order_relaxed)) {
        }
        previous = transportReadyQueueLowWaterChunks_.load(std::memory_order_relaxed);
        while (depth < previous &&
               !transportReadyQueueLowWaterChunks_.compare_exchange_weak(
                   previous, depth, std::memory_order_relaxed, std::memory_order_relaxed)) {
        }
    }

    // T2.2 Phase 2: record FIFO occupancy sampled at drain callback tick
    void recordReadyQueueDrainOccupancy(std::size_t depth) noexcept
    {
        transportReadyQueueDrainOccupancyDepthLast_.store(depth, std::memory_order_relaxed);
        auto previous = transportReadyQueueDrainOccupancyHighWaterChunks_.load(std::memory_order_relaxed);
        while (depth > previous &&
               !transportReadyQueueDrainOccupancyHighWaterChunks_.compare_exchange_weak(
                   previous, depth, std::memory_order_relaxed, std::memory_order_relaxed)) {
        }
        previous = transportReadyQueueDrainOccupancyLowWaterChunks_.load(std::memory_order_relaxed);
        while (depth < previous &&
               !transportReadyQueueDrainOccupancyLowWaterChunks_.compare_exchange_weak(
                   previous, depth, std::memory_order_relaxed, std::memory_order_relaxed)) {
        }
        transportReadyQueueDrainOccupancySampleCount_.fetch_add(1u, std::memory_order_relaxed);
        // Bucket into histogram-like categories
        if (depth == 0) {
            transportReadyQueueDrainOccupancyUnder1ChunkCount_.fetch_add(1u, std::memory_order_relaxed);
        } else if (depth == 1) {
            transportReadyQueueDrainOccupancy1ChunkCount_.fetch_add(1u, std::memory_order_relaxed);
        } else if (depth == 2) {
            transportReadyQueueDrainOccupancy2ChunksCount_.fetch_add(1u, std::memory_order_relaxed);
        } else if (depth == 3) {
            transportReadyQueueDrainOccupancy3ChunksCount_.fetch_add(1u, std::memory_order_relaxed);
        } else if (depth == 4) {
            transportReadyQueueDrainOccupancy4ChunksCount_.fetch_add(1u, std::memory_order_relaxed);
        } else {
            transportReadyQueueDrainOccupancy5PlusChunksCount_.fetch_add(1u, std::memory_order_relaxed);
        }
    }

    [[nodiscard]] bool readyQueueHasSpace() const noexcept
    {
        if (readyBlocks_.empty()) {
            return false;
        }
        const auto writeIndex = readyWriteIndex_.load(std::memory_order_acquire);
        return nextReadyIndex(writeIndex) != readyReadIndex_.load(std::memory_order_acquire);
    }

    [[nodiscard]] std::size_t prefillTargetChunks() const noexcept
    {
        return readyBlocks_.empty() ? 0u : outputTransportConfig_.prefillTargetChunks;
    }

    void maybeMarkTransportPrimed(std::size_t depth) noexcept
    {
        const auto target = prefillTargetChunks();
        if (target == 0u || depth < target) {
            return;
        }
        bool expected = false;
        if (transportPrimedForDrain_.compare_exchange_strong(
                expected, true, std::memory_order_release, std::memory_order_relaxed)) {
            transportPrimedTransitionCount_.fetch_add(1u, std::memory_order_relaxed);
        }
    }

    void clearReadyQueue() noexcept
    {
        // Called by the serialized control lane with production stopped or
        // outputProductionMutex_ held. Only this lane may wait for a callback.
        readyDrainState_.fetch_or(kDrainSuspended, std::memory_order_acq_rel);
        while ((readyDrainState_.load(std::memory_order_acquire) & kDrainActive) != 0u) {
            std::this_thread::yield();
        }
        transportPrimedForDrain_.store(false, std::memory_order_release);
        readyReadIndex_.store(0u, std::memory_order_release);
        readyWriteIndex_.store(0u, std::memory_order_release);
        readyDrainState_.store(0u, std::memory_order_release);
    }

    void bumpTransportEpochLocked() noexcept
    {
        std::lock_guard<std::mutex> productionLock(outputProductionMutex_);
        std::lock_guard<std::mutex> sourceDrainLock(sourceDrainMutex_);
        const auto epoch = transportEpoch_.fetch_add(1u, std::memory_order_release) + 1u;
        transportEpochBumpCount_.fetch_add(1u, std::memory_order_relaxed);
        clearReadyQueue();
        sourceReadIndex_.store(sourceWriteIndex_.load(std::memory_order_acquire), std::memory_order_release);
        pipeline_.flush(epoch);
    }

    [[nodiscard]] std::chrono::milliseconds outputTransportWakePeriod() const noexcept
    {
        const auto channels = std::max<int>(outputTransportConfig_.channelCount, 1);
        const auto sampleRate = std::max(outputTransportConfig_.deviceSampleRate, 1);
        const auto frames = static_cast<double>(outputTransportConfig_.callbackChunkSamples) /
                            static_cast<double>(channels);
        const auto durationMs = static_cast<long long>((frames / static_cast<double>(sampleRate)) * 1000.0);
        return std::chrono::milliseconds(std::max(1LL, durationMs));
    }

    void outputTransportWorkerLoop() noexcept
    {
        while (!outputTransportStopRequested_.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lock(outputTransportWaitMutex_);
            const bool notified = outputTransportCv_.wait_for(lock, outputTransportWakePeriod()) !=
                                  std::cv_status::timeout;
            lock.unlock();

            if (outputTransportStopRequested_.load(std::memory_order_acquire)) {
                break;
            }

            transportWorkerLoopIterations_.fetch_add(1u, std::memory_order_relaxed);
            transportWorkerWakeCount_.fetch_add(1u, std::memory_order_relaxed);
            const auto sourceBufferedSamples = engine_.bufferedSamples();
            transportWorkerWakeSourceBufferedSamplesLast_.store(
                sourceBufferedSamples, std::memory_order_relaxed);
            auto sourceHighWater =
                transportWorkerWakeSourceBufferedSamplesHighWater_.load(std::memory_order_relaxed);
            while (sourceBufferedSamples > sourceHighWater &&
                   !transportWorkerWakeSourceBufferedSamplesHighWater_.compare_exchange_weak(
                       sourceHighWater,
                       sourceBufferedSamples,
                       std::memory_order_relaxed,
                       std::memory_order_relaxed)) {
            }
            auto sourceLowWater =
                transportWorkerWakeSourceBufferedSamplesLowWater_.load(std::memory_order_relaxed);
            while (sourceBufferedSamples < sourceLowWater &&
                   !transportWorkerWakeSourceBufferedSamplesLowWater_.compare_exchange_weak(
                       sourceLowWater,
                       sourceBufferedSamples,
                       std::memory_order_relaxed,
                       std::memory_order_relaxed)) {
            }
            if (!notified) {
                transportWorkerTimeoutWakeCount_.fetch_add(1u, std::memory_order_relaxed);
            } else {
                transportWorkerEmulationWakeCount_.fetch_add(1u, std::memory_order_relaxed);
                noteWorkerEmulationWakeLatency();
            }
            // Prepare the initial device burst before starting/restarting drain.
            // Preserve the two-block steady-state low-water policy.
            const auto capacity = readyBlocks_.empty() ? 0u : readyBlocks_.size() - 1u;
            const auto targetDepth = primedForDrain()
                ? std::min<std::size_t>(2u, capacity) : prefillTargetChunks();
            if (targetDepth != 0u && readyQueueDepth() >= targetDepth) {
                transportWorkerWakeProducedBlocks0Count_.fetch_add(1u, std::memory_order_relaxed);
                continue;
            }
            std::size_t producedThisWake = 0u;
            while (!outputTransportStopRequested_.load(std::memory_order_acquire) &&
                   produceReadyOutputBlock()) {
                ++producedThisWake;
            }
            if (producedThisWake == 0u) {
                transportWorkerWakeProducedBlocks0Count_.fetch_add(1u, std::memory_order_relaxed);
            } else if (producedThisWake == 1u) {
                transportWorkerWakeProducedBlocks1Count_.fetch_add(1u, std::memory_order_relaxed);
            } else if (producedThisWake == 2u) {
                transportWorkerWakeProducedBlocks2Count_.fetch_add(1u, std::memory_order_relaxed);
            } else {
                transportWorkerWakeProducedBlocks3PlusCount_.fetch_add(1u, std::memory_order_relaxed);
            }
        }
    }

    void resetTransportStats() noexcept
    {
        transportReadyQueueHighWaterChunks_.store(0u, std::memory_order_relaxed);
        transportReadyQueueLowWaterChunks_.store(0u, std::memory_order_relaxed);
        transportReadyQueueEmptyCount_.store(0u, std::memory_order_relaxed);
        // T2.2 Phase 2: FIFO occupancy at drain callback tick
        transportReadyQueueDrainOccupancyDepthLast_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancyHighWaterChunks_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancySampleCount_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancyUnder1ChunkCount_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancy1ChunkCount_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancy2ChunksCount_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancy3ChunksCount_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancy4ChunksCount_.store(0u, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancy5PlusChunksCount_.store(0u, std::memory_order_relaxed);
        transportDrainCallbackCount_.store(0u, std::memory_order_relaxed);
        transportDrainRequestedSamples_.store(0u, std::memory_order_relaxed);
        transportDrainReadySamples_.store(0u, std::memory_order_relaxed);
        transportUnderrunCount_.store(0u, std::memory_order_relaxed);
        transportSilenceSamplesFilled_.store(0u, std::memory_order_relaxed);
        transportWorkerProductionAttemptCount_.store(0u, std::memory_order_relaxed);
        transportWorkerProductionSourceEmptyFailureCount_.store(0u, std::memory_order_relaxed);
        transportWorkerProductionReadyQueueFullFailureCount_.store(0u, std::memory_order_relaxed);
        transportWorkerProducedBlocks_.store(0u, std::memory_order_relaxed);
        transportWorkerLoopIterations_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeProducedBlocks0Count_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeProducedBlocks1Count_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeProducedBlocks2Count_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeProducedBlocks3PlusCount_.store(0u, std::memory_order_relaxed);
        transportWorkerProductionSourceBufferedSamplesSuccessLast_.store(0u, std::memory_order_relaxed);
        transportWorkerProductionSourceBufferedSamplesFailureLast_.store(0u, std::memory_order_relaxed);
        transportDroppedReadyBlocks_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeCount_.store(0u, std::memory_order_relaxed);
        transportWorkerCallbackWakeCount_.store(0u, std::memory_order_relaxed);
        transportWorkerEmulationWakeCount_.store(0u, std::memory_order_relaxed);
        transportWorkerTimeoutWakeCount_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeSourceBufferedSamplesLast_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeSourceBufferedSamplesHighWater_.store(0u, std::memory_order_relaxed);
        transportWorkerWakeSourceBufferedSamplesLowWater_.store(0u, std::memory_order_relaxed);
        transportAppendRecentPcmCallCount_.store(0u, std::memory_order_relaxed);
        transportAppendRecentPcmSamplesAppended_.store(0u, std::memory_order_relaxed);
        transportStaleEpochDropCount_.store(0u, std::memory_order_relaxed);
        transportPrimedTransitionCount_.store(0u, std::memory_order_relaxed);
        transportPrimingSilenceCallbackCount_.store(0u, std::memory_order_relaxed);
        transportPrimingSilenceSamples_.store(0u, std::memory_order_relaxed);
        transportDrainDurationSampleCount_.store(0u, std::memory_order_relaxed);
        transportDrainDurationLastNanos_.store(0, std::memory_order_relaxed);
        transportDrainDurationHighWaterNanos_.store(0, std::memory_order_relaxed);
        for (auto& bucket : transportDrainDurationBuckets_) {
            bucket.store(0u, std::memory_order_relaxed);
        }
        transportWorkerEmulationWakeLatencySampleCount_.store(0u, std::memory_order_relaxed);
        transportWorkerEmulationWakeLatencyLastNs_.store(0, std::memory_order_relaxed);
        transportWorkerEmulationWakeLatencyHighWaterNs_.store(0, std::memory_order_relaxed);
        for (auto& bucket : transportWorkerEmulationWakeLatencyBuckets_) {
            bucket.store(0u, std::memory_order_relaxed);
        }
        const auto readyQueueCapacity = readyBlocks_.empty() ? 0u : (readyBlocks_.size() - 1u);
        transportReadyQueueLowWaterChunks_.store(readyQueueCapacity, std::memory_order_relaxed);
        transportReadyQueueDrainOccupancyLowWaterChunks_.store(readyQueueCapacity, std::memory_order_relaxed);
        transportWorkerWakeSourceBufferedSamplesLowWater_.store(
            engine_.bufferCapacitySamples(), std::memory_order_relaxed);
    }

    void noteWorkerEmulationWakeLatency() noexcept
    {
        const auto stored = appendNotifyTimeNs_.load(std::memory_order_relaxed);
        if (stored == 0) {
            return;
        }
        const auto now =
            std::chrono::steady_clock::now().time_since_epoch().count();
        const auto latency = std::max<std::int64_t>(now - stored, 0);
        transportWorkerEmulationWakeLatencyLastNs_.store(latency, std::memory_order_relaxed);
        auto previous = transportWorkerEmulationWakeLatencyHighWaterNs_.load(std::memory_order_relaxed);
        while (latency > previous &&
               !transportWorkerEmulationWakeLatencyHighWaterNs_.compare_exchange_weak(
                   previous, latency, std::memory_order_relaxed, std::memory_order_relaxed)) {
        }
        transportWorkerEmulationWakeLatencySampleCount_.fetch_add(1u, std::memory_order_relaxed);
        transportWorkerEmulationWakeLatencyBuckets_
            [workerEmulationWakeLatencyBucketIndex(static_cast<std::uint64_t>(latency))]
            .fetch_add(1u, std::memory_order_relaxed);
    }

    [[nodiscard]] static std::size_t workerEmulationWakeLatencyBucketIndex(
        std::uint64_t nanos) noexcept
    {
        if (nanos < 100'000ull) return 0u;
        if (nanos < 500'000ull) return 1u;
        if (nanos < 1'000'000ull) return 2u;
        if (nanos < 2'000'000ull) return 3u;
        if (nanos < 5'000'000ull) return 4u;
        if (nanos < 10'000'000ull) return 5u;
        if (nanos < 20'000'000ull) return 6u;
        return 7u;
    }

    [[nodiscard]] static std::size_t drainDurationBucketIndex(std::uint64_t nanos) noexcept
    {
        if (nanos < 50'000ull) {
            return 0u;
        }
        if (nanos < 100'000ull) {
            return 1u;
        }
        if (nanos < 250'000ull) {
            return 2u;
        }
        if (nanos < 500'000ull) {
            return 3u;
        }
        if (nanos < 1'000'000ull) {
            return 4u;
        }
        if (nanos < 2'000'000ull) {
            return 5u;
        }
        if (nanos < 5'000'000ull) {
            return 6u;
        }
        if (nanos < 10'000'000ull) {
            return 7u;
        }
        return 8u;
    }

    [[nodiscard]] std::uint64_t estimateDrainDurationPercentileBound(double percentile) const noexcept
    {
        const auto sampleCount = transportDrainDurationSampleCount_.load(std::memory_order_relaxed);
        if (sampleCount == 0u) {
            return 0u;
        }
        const auto target = static_cast<std::size_t>(
            std::max<double>(1.0, std::ceil(percentile * static_cast<double>(sampleCount))));
        static constexpr std::array<std::uint64_t, 9> kBucketUpperBoundNanos = {
            50'000ull,
            100'000ull,
            250'000ull,
            500'000ull,
            1'000'000ull,
            2'000'000ull,
            5'000'000ull,
            10'000'000ull,
            20'000'000ull,
        };
        std::size_t seen = 0u;
        for (std::size_t i = 0; i < transportDrainDurationBuckets_.size(); ++i) {
            seen += transportDrainDurationBuckets_[i].load(std::memory_order_relaxed);
            if (seen >= target) {
                return kBucketUpperBoundNanos[i];
            }
        }
        return kBucketUpperBoundNanos.back();
    }

    AudioEngine engine_{};
    AudioPipeline pipeline_{};
    // Caller-owned pipeline output storage for renderForOutput(). This buffer belongs
    // to this AudioService instance, should be sized/reserved during non-real-time
    // configuration/init to the maximum expected frame count, and then retained for
    // the configured pipeline lifetime. Real-time code paths (render/callback) must
    // only read/write within preallocated capacity and must not trigger resize/allocation.
    std::vector<int16_t> pipelineOutputScratch_{};
    std::size_t callbackCapacitySamples_ = 0;
    std::atomic<bool> backendPausedOrClosed_{true};
    mutable std::mutex nonRealTimeMutex_;
    std::mutex outputProductionMutex_;
    std::atomic<unsigned> readyDrainState_{0u};

    AudioOutputTransportConfig outputTransportConfig_{};
    bool outputTransportConfigured_ = false;
    std::vector<ReadyBlock> readyBlocks_{};
    std::vector<int16_t> producerScratch_{};
    std::vector<int16_t> transportPipelineScratch_{};
    static constexpr std::size_t kSourceQueueSlots = 9u;
    std::array<AudioSourceBlock, kSourceQueueSlots> sourceBlocks_{};
    // Source slots and read-index reclamation have one logical consumer at a
    // time: the transport worker or an explicit synchronous compatibility call.
    mutable std::mutex sourceDrainMutex_;
    alignas(64) std::atomic<std::size_t> sourceReadIndex_{0u};
    alignas(64) std::atomic<std::size_t> sourceWriteIndex_{0u};
    std::atomic<std::size_t> sourceQueueOverrunCount_{0u};
    std::atomic<std::size_t> sourceBlocksProcessed_{0u};
    alignas(64) std::atomic<std::size_t> readyReadIndex_{0};   // written by device callback, read by worker
    alignas(64) std::atomic<std::size_t> readyWriteIndex_{0};  // written by worker, read by device callback
    std::atomic<bool> outputTransportRunning_{false};
    std::atomic<bool> outputTransportStopRequested_{false};
    std::thread outputTransportWorker_{};
    std::condition_variable outputTransportCv_{};
    std::mutex outputTransportWaitMutex_{};
    std::atomic<std::size_t> transportReadyQueueHighWaterChunks_{0};
    std::atomic<std::size_t> transportReadyQueueLowWaterChunks_{0};
    std::atomic<std::size_t> transportReadyQueueEmptyCount_{0};
    // T2.2 Phase 2: FIFO occupancy sampling at drain callback tick
    std::atomic<std::size_t> transportReadyQueueDrainOccupancyDepthLast_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancyHighWaterChunks_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancyLowWaterChunks_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancySampleCount_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancyUnder1ChunkCount_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancy1ChunkCount_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancy2ChunksCount_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancy3ChunksCount_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancy4ChunksCount_{0};
    std::atomic<std::size_t> transportReadyQueueDrainOccupancy5PlusChunksCount_{0};
    std::atomic<std::size_t> transportDrainCallbackCount_{0};
    std::atomic<std::size_t> transportDrainRequestedSamples_{0};
    std::atomic<std::size_t> transportDrainReadySamples_{0};
    std::atomic<std::size_t> transportUnderrunCount_{0};
    std::atomic<std::size_t> transportSilenceSamplesFilled_{0};
    std::atomic<std::size_t> transportWorkerProductionAttemptCount_{0};
    std::atomic<std::size_t> transportWorkerProductionSourceEmptyFailureCount_{0};
    std::atomic<std::size_t> transportWorkerProductionReadyQueueFullFailureCount_{0};
    std::atomic<std::size_t> transportWorkerProducedBlocks_{0};
    std::atomic<std::size_t> transportWorkerLoopIterations_{0};
    std::atomic<std::size_t> transportWorkerWakeProducedBlocks0Count_{0};
    std::atomic<std::size_t> transportWorkerWakeProducedBlocks1Count_{0};
    std::atomic<std::size_t> transportWorkerWakeProducedBlocks2Count_{0};
    std::atomic<std::size_t> transportWorkerWakeProducedBlocks3PlusCount_{0};
    std::atomic<std::size_t> transportWorkerProductionSourceBufferedSamplesSuccessLast_{0};
    std::atomic<std::size_t> transportWorkerProductionSourceBufferedSamplesFailureLast_{0};
    std::atomic<std::size_t> transportDroppedReadyBlocks_{0};
    std::atomic<std::size_t> transportWorkerWakeCount_{0};
    std::atomic<std::size_t> transportWorkerCallbackWakeCount_{0};
    std::atomic<std::size_t> transportWorkerEmulationWakeCount_{0};
    std::atomic<std::size_t> transportWorkerTimeoutWakeCount_{0};
    std::atomic<std::size_t> transportWorkerWakeSourceBufferedSamplesLast_{0};
    std::atomic<std::size_t> transportWorkerWakeSourceBufferedSamplesHighWater_{0};
    std::atomic<std::size_t> transportWorkerWakeSourceBufferedSamplesLowWater_{0};
    std::atomic<std::size_t> transportAppendRecentPcmCallCount_{0};
    std::atomic<std::size_t> transportAppendRecentPcmSamplesAppended_{0};
    std::atomic<std::size_t> transportStaleEpochDropCount_{0};
    std::atomic<std::size_t> transportEpochBumpCount_{0};
    std::atomic<std::size_t> transportPrimedTransitionCount_{0};
    std::atomic<std::size_t> transportPrimingSilenceCallbackCount_{0};
    std::atomic<std::size_t> transportPrimingSilenceSamples_{0};
    std::atomic<bool> transportPrimedForDrain_{false};
    std::atomic<std::uint64_t> transportEpoch_{1};
    std::atomic<std::size_t> transportDrainDurationSampleCount_{0};
    std::atomic<std::int64_t> transportDrainDurationLastNanos_{0};
    std::atomic<std::int64_t> transportDrainDurationHighWaterNanos_{0};
    std::array<std::atomic<std::size_t>, 9> transportDrainDurationBuckets_{};
    std::atomic<std::int64_t> appendNotifyTimeNs_{0};
    std::atomic<std::size_t> transportWorkerEmulationWakeLatencySampleCount_{0};
    std::atomic<std::int64_t> transportWorkerEmulationWakeLatencyLastNs_{0};
    std::atomic<std::int64_t> transportWorkerEmulationWakeLatencyHighWaterNs_{0};
    std::array<std::atomic<std::size_t>, 8> transportWorkerEmulationWakeLatencyBuckets_{};
    std::atomic<bool> enforceLifecycleContract_{false};
    std::atomic<std::size_t> lifecycleMutationScopeDepth_{0};
    mutable std::atomic<std::size_t> lifecycleContractDeniedCalls_{0};
};

} // namespace BMMQ

#endif // BMMQ_AUDIO_SERVICE_HPP
