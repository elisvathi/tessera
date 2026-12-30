#include "AutoOutModule.hpp"

namespace tessera {

AutoOutModule::AutoOutModule() : OutputModuleBase(std::nullopt) {
    config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
    for (int i = 0; i < kLanes; i++)
        configOutput(LANE_OUTPUT + i, "AUTO " + std::to_string(i + 1))->description =
            "The automation lane on AUTO channel " + std::to_string(i + 1) +
            ", in its own voltage range. A note curve on it sends one channel per voice, 0 to 10 V";
}

void AutoOutModule::writeFrame(const TrackFrame& frame) {
    for (int i = 0; i < kLanes; i++) {
        rack::engine::Output& out = outputs[LANE_OUTPUT + i];
        float v = i < frame.autoChannels ? frame.automation[i] : 0.f;
        if (i < frame.autoChannels && (frame.perVoice >> i) & 1) {
            // A note curve: one channel per voice, in Track Out's order (per drum output on a drum track).
            int n = std::clamp<int>(frame.channels, 1, rack::engine::PORT_MAX_CHANNELS);
            out.setChannels(n);
            for (int c = 0; c < n; c++) {
                out.setVoltage(frame.noteCurve[i][c], c);
                voiceVolts[size_t(i)][size_t(c)].store(frame.noteCurve[i][c], std::memory_order_relaxed);
            }
            voiceCount[size_t(i)].store(n, std::memory_order_relaxed);
        } else {
            out.setChannels(1);
            out.setVoltage(v);
            voiceCount[size_t(i)].store(0, std::memory_order_relaxed);
        }
        volts[size_t(i)].store(v, std::memory_order_relaxed);
    }
}

} // namespace tessera
