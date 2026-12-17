#include <algorithm>
#include <cassert>
#include <cstddef>
#include <vector>

#include "machine/AudioPipeline.hpp"

namespace {

class GainProcessor final : public BMMQ::IAudioProcessor {
public:
    explicit GainProcessor(float gain, float offset = 0.0f)
        : gain_(gain), offset_(offset) {}

    [[nodiscard]] BMMQ::AudioProcessorCapabilities capabilities() const noexcept override
    {
        return {
            .realtimeSafe = true,
            .fixedCapacityOutput = true,
        };
    }

    bool process(BMMQ::AudioBufferView input,
                 std::span<int16_t> output,
                 std::size_t& producedSamples) noexcept override
    {
        if (output.size() < input.samples.size()) {
            producedSamples = 0;
            return false;
        }
        for (std::size_t i = 0; i < input.samples.size(); ++i) {
            const auto value = static_cast<float>(input.samples[i]) * gain_ + offset_;
            const auto clamped = std::max(-32768.0f, std::min(32767.0f, value));
            output[i] = static_cast<int16_t>(clamped);
        }
        producedSamples = input.samples.size();
        return true;
    }

private:
    float gain_ = 1.0f;
    float offset_ = 0.0f;
};

class DoubleLengthProcessor final : public BMMQ::IAudioProcessor {
public:
    [[nodiscard]] BMMQ::AudioProcessorCapabilities capabilities() const noexcept override
    {
        return {
            .realtimeSafe = true,
            .fixedCapacityOutput = true,
        };
    }

    bool process(BMMQ::AudioBufferView input,
                 std::span<int16_t> output,
                 std::size_t& producedSamples) noexcept override
    {
        if (output.size() < input.samples.size() * 2u) {
            producedSamples = 0;
            return false;
        }
        for (std::size_t i = 0; i < input.samples.size(); ++i) {
            output[i * 2] = input.samples[i];
            output[i * 2 + 1] = input.samples[i];
        }
        producedSamples = input.samples.size() * 2u;
        return true;
    }
};

class HalfLengthProcessor final : public BMMQ::IAudioProcessor {
public:
    [[nodiscard]] BMMQ::AudioProcessorCapabilities capabilities() const noexcept override
    {
        return {
            .realtimeSafe = true,
            .fixedCapacityOutput = true,
        };
    }

    bool process(BMMQ::AudioBufferView input,
                 std::span<int16_t> output,
                 std::size_t& producedSamples) noexcept override
    {
        const auto outCount = input.samples.size() / 2;
        if (output.size() < outCount) {
            producedSamples = 0;
            return false;
        }
        for (std::size_t i = 0; i < outCount; ++i) {
            output[i] = input.samples[i * 2];
        }
        producedSamples = outCount;
        return true;
    }
};

} // namespace

int main()
{
    BMMQ::AudioPipeline pipeline;
    pipeline.configureFixedCapacity(4u);

    std::vector<int16_t> baseSamples = {100, -100, 200, -200};
    BMMQ::AudioBufferView baseView{std::span<const int16_t>(baseSamples.data(), baseSamples.size()), 48000};
    std::vector<int16_t> processedSamples;

    const auto passthrough = pipeline.process(baseView, processedSamples);
    assert(passthrough.samples.size() == baseSamples.size());
    assert(passthrough.samples[0] == 100);

    pipeline.addProcessor(std::make_unique<GainProcessor>(0.5f));
    const auto gained = pipeline.process(baseView, processedSamples);
    assert(gained.samples.size() == baseSamples.size());
    assert(gained.samples[0] == 50);

    // Both the PCM and source-block paths must run processors in insertion order.
    const auto checkOrder = [&](const std::vector<int16_t>& expected) {
        const auto pcm = pipeline.process(baseView, processedSamples);
        assert(std::ranges::equal(pcm.samples, expected));

        BMMQ::AudioSourceBlockView source{};
        source.mixed = baseView;
        std::vector<int16_t> output(baseSamples.size());
        std::size_t produced = 0;
        assert(pipeline.processSource(source, output, produced));
        assert(produced == expected.size());
        assert(output == expected);
    };

    pipeline.clearProcessors();
    pipeline.addProcessor(std::make_unique<GainProcessor>(1.0f, 10.0f));
    pipeline.addProcessor(std::make_unique<GainProcessor>(2.0f));
    checkOrder({220, -180, 420, -380});

    pipeline.clearProcessors();
    pipeline.addProcessor(std::make_unique<GainProcessor>(2.0f));
    pipeline.addProcessor(std::make_unique<GainProcessor>(1.0f, 10.0f));
    checkOrder({210, -190, 410, -390});

    pipeline.clearProcessors();
    pipeline.addProcessor(std::make_unique<DoubleLengthProcessor>());
    const auto doubled = pipeline.process(baseView, processedSamples);
    assert(doubled.samples.empty());

    pipeline.clearProcessors();
    pipeline.addProcessor(std::make_unique<HalfLengthProcessor>());
    const auto halved = pipeline.process(baseView, processedSamples);
    assert(halved.samples.size() == baseSamples.size() / 2);
    assert(halved.samples[0] == 100);

    (void)passthrough;
    (void)gained;
    (void)doubled;
    (void)halved;

    return 0;
}
