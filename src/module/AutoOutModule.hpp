#pragma once

#include "OutputModuleBase.hpp"

namespace tessera {

/// "Auto Out": a track's automation lanes, one mono jack each, labelled with the lane's name on the panel.
/// Works for instrument and drum tracks. (Track Out and Drum Out also carry the lanes on their poly AUTO jack.)
class AutoOutModule : public OutputModuleBase {
  public:
    static constexpr int kLanes = 8;

    enum ParamId { PARAMS_LEN };
    enum InputId { INPUTS_LEN };
    enum OutputId { ENUMS(LANE_OUTPUT, kLanes), OUTPUTS_LEN };
    enum LightId { LIGHTS_LEN };

    AutoOutModule();

    /// Each lane's latest output in volts, for the panel's value bars (written on the audio thread).
    std::array<std::atomic<float>, kLanes> volts{};
    /// A note curve's jack is poly (docs/DECISIONS.md §212): how many channels it sends (0 for a mono lane) and each
    /// channel's volts, for the panel's thin bars.
    std::array<std::atomic<int>, kLanes> voiceCount{};
    std::array<std::array<std::atomic<float>, rack::engine::PORT_MAX_CHANNELS>, kLanes> voiceVolts{};

  protected:
    void writeFrame(const TrackFrame& frame) override;
    void silenceGates() override {}
};

} // namespace tessera
