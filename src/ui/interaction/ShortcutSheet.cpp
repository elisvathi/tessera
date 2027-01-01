#include "ShortcutSheet.hpp"

#include <algorithm>

namespace tessera::shortcutSheet {

namespace {

constexpr float kMaxScale = 1.5f, kScaleStep = 0.05f;

/// Actions that share a row, and the row's words. With one action, only shorter words than its tooltip's.
struct Shared {
    std::vector<Action> actions;
    const char* label;
};

/// The rows that stand for more than one action, or need shorter words here.
const std::vector<Shared>& sharedRows() {
    using A = Action;
    static const std::vector<Shared> rows = {
        {{A::Stop}, "Stop; again: back to the start"},
        {{A::Record}, "Record"},
        {{A::CaptureMidi}, "Capture what was just played"},
        {{A::Fill}, "Fill"},
        {{A::ToolZoom}, "Zoom"},
        {{A::WidenClips}, "Clips"},
        {{A::ShowTimeline}, "Timeline"},
        {{A::ShowNotes}, "Notes"},
        {{A::ToggleDevices}, "Devices"},
        {{A::ToggleMixer}, "Mixer"},
        {{A::ToggleNoteCurves}, "Note curves"},
        {{A::FullEditor}, "Full editor"},
        {{A::ClipLeft, A::ClipRight, A::ClipUp, A::ClipDown}, "Select the next clip"},
        {{A::DeleteTime}, "Delete time"},
        {{A::InsertSilence}, "Insert silence"},
        {{A::DeleteClosingGap}, "Delete and close the gap"},
        {{A::Bounce}, "Bounce to a new track"},
        {{A::ToggleTakes}, "Audio takes"},
        {{A::ScaleFold}, "Only the rows of the key"},
        {{A::Tie}, "Tie; again: untie"},
        {{A::TransposeUp, A::TransposeDown}, "Transpose"},
        {{A::OctaveUp, A::OctaveDown}, "Octave up / down"},
        {{A::NudgeLeft, A::NudgeRight}, "Nudge"},
        {{A::NudgeFineLeft, A::NudgeFineRight}, "Nudge, fine"},
        {{A::NudgeBarLeft, A::NudgeBarRight}, "Nudge one bar"},
        {{A::LengthShorter, A::LengthLonger}, "Shorter / longer"},
        {{A::VelocityUp, A::VelocityDown}, "Velocity ±5%"},
        {{A::VelocityUpFine, A::VelocityDownFine}, "Velocity ±1%"},
        {{A::CycleLeft, A::CycleRight, A::CycleUp, A::CycleDown}, "Select the next note"},
        {{A::CurveWobble, A::CurveRamp, A::CurveSwell}, "Wobble / ramp / swell"},
        {{A::CurveSteps, A::CurveJitter, A::CurveFade}, "Steps / jitter / fade"},
        {{A::CurveSmooth, A::CurveSimplify}, "Smooth / simplify"},
        {{A::CurveReverse, A::CurveInvert}, "Reverse / invert"},
        {{A::ZoomIn, A::ZoomOut}, "Zoom in / out"},
        {{A::ZoomBack, A::ZoomForward}, "Previous / next zoom"},
        {{A::GoToStart, A::GoToEnd}, "Go to start / end"},
        {{A::PageLeft, A::PageRight}, "Scroll one screen"},
        {{A::GridNarrower, A::GridWider}, "Narrower / wider grid"},
        {{A::PreviousTrack, A::NextTrack}, "Previous / next track"},
        {{A::MutePlayhead}, "Shown playhead on / off"},
        {{A::ResetTrackHeights}, "Reset track heights"},
        {{A::CollapseTracks}, "Collapse all tracks"},
        {{A::Close}, "Cancel; twice: close the editor"},
    };
    return rows;
}

/// The caps of the keys held down in a chord.
void addModifiers(std::vector<Token>& out, int mods) {
    for (int bit : {kModCtrl, kModAlt, kModShift})
        if (mods & bit)
            out.push_back({modifierName(bit), true});
}

/// The keys of a row: one action with all its chords, or the first chord of each of `actions`, with the keys they
/// hold down in common shown once.
std::vector<Token> keysOf(const std::vector<Action>& actions) {
    std::vector<Token> out;
    if (actions.size() == 1) {
        for (const KeyChord& chord : actionInfo(actions.front()).chords) {
            if (!out.empty())
                out.push_back({"or", false});
            addModifiers(out, chord.mods);
            out.push_back({keyLabel(chord), true});
            if (chord.hold)
                out.push_back({"hold", false});
        }
        return out;
    }
    addModifiers(out, actionInfo(actions.front()).chords.front().mods);
    for (Action action : actions)
        out.push_back({keyLabel(actionInfo(action).chords.front()), true});
    return out;
}

/// The name of the only pane a binding works in, or empty. The clips panel's keys have their own block, which says so.
const char* whereOf(Scope scope) {
    return scope == Scope::TopPane ? "song pane" : scope == Scope::DetailPane ? "notes pane" : "";
}

/// What a key does while the mouse drags or clicks.
Block mouseBlock() {
    std::string ctrl = modifierName(kModCtrl), alt = modifierName(kModAlt), shift = modifierName(kModShift);
    return {"Mouse",
            {{"No snapping", "", {{alt}, {"drag", false}}},
             {"One direction, or fine values", "", {{shift}, {"drag", false}}},
             {"Copy what you drag", "", {{ctrl}, {"drag", false}}},
             {"Velocity of a note", "", {{alt}, {"drag", false}}},
             {"Add to the selection", "", {{shift}, {"click", false}}},
             {"Add or remove one", "", {{ctrl}, {"click", false}}},
             {"Zoom in time", "", {{ctrl}, {"wheel", false}}},
             {"Taller or shorter rows", "", {{alt}, {"wheel", false}}},
             {"Open, or create", "", {{"double-click", false}}}}};
}

/// Puts the blocks in columns no taller than `limit`, in order. Returns how many columns that takes.
int flow(const std::vector<Block>& blocks, const Metrics& m, float limit, std::vector<int>* column) {
    int at = 0;
    float used = 0;
    for (const Block& block : blocks) {
        float h = m.height(block);
        if (used > 0 && used + h > limit) {
            at++;
            used = 0;
        }
        used += h;
        if (column)
            column->push_back(at);
    }
    return at + 1;
}

/// The lowest height with which the blocks go in `columns` columns.
float lowestHeight(const std::vector<Block>& blocks, const Metrics& m, int columns) {
    float low = 0, high = 0;
    for (const Block& block : blocks) {
        low = std::max(low, m.height(block));
        high += m.height(block);
    }
    while (high - low > 1) {
        float mid = (low + high) / 2;
        (flow(blocks, m, mid, nullptr) <= columns ? high : low) = mid;
    }
    return high;
}

} // namespace

std::vector<Block> blocks() {
    std::vector<Block> out;
    for (const ActionInfo& info : actionTable()) {
        if (info.chords.empty())
            continue;
        const Shared* shared = nullptr;
        for (const Shared& s : sharedRows())
            if (std::find(s.actions.begin(), s.actions.end(), info.action) != s.actions.end())
                shared = &s;
        if (shared && shared->actions.front() != info.action)
            continue; // on the first one's row
        std::string title = info.scope == Scope::Clips ? "Clips panel" : info.group;
        auto block = std::find_if(out.begin(), out.end(), [&](const Block& b) { return b.title == title; });
        if (block == out.end())
            block = out.insert(out.end(), Block{title, {}});
        block->rows.push_back({shared ? shared->label : info.label, whereOf(info.scope),
                               keysOf(shared ? shared->actions : std::vector<Action>{info.action})});
    }
    out.push_back(mouseBlock());
    return out;
}

Layout layout(const std::vector<Block>& blocks, float width, float height) {
    const Metrics m;
    auto columnsAt = [&](float scale) {
        return std::clamp(int((width / scale + m.gap) / (m.column + m.gap)), 1, int(blocks.size()));
    };
    Layout out;
    for (float scale = kMaxScale; scale > 1 - kScaleStep / 2; scale -= kScaleStep)
        for (int columns = 1; columns <= columnsAt(scale); columns++) {
            float lowest = lowestHeight(blocks, m, columns);
            if (lowest * scale > height)
                continue;
            out.scale = scale;
            out.height = lowest * scale;
            out.columns = flow(blocks, m, lowest, &out.column);
            return out;
        }
    float lowest = lowestHeight(blocks, m, columnsAt(1));
    out.height = lowest;
    out.columns = flow(blocks, m, lowest, &out.column);
    return out;
}

} // namespace tessera::shortcutSheet
