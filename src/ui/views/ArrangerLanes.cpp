#include "ArrangerLanes.hpp"

#include "DeviceTiles.hpp"

#include "../../model/Arrangement.hpp"
#include "../../model/DeviceLookup.hpp"
#include "../../model/LauncherCommands.hpp"
#include "../../model/Playheads.hpp"
#include "../../model/RangeEdits.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/ArrangeActions.hpp"
#include "../editing/AudioActions.hpp"
#include "../editing/ClipActions.hpp"
#include "../editing/ClipGestures.hpp"
#include "../editing/PasteActions.hpp"
#include "../editing/TrackActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/NoteBars.hpp"
#include "../interaction/Snap.hpp"
#include "../widgets/CachedLayer.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"
#include "Arranger.hpp"
#include "AudioClipDraw.hpp"
#include "SlotDraw.hpp"
#include "TimelineDraw.hpp"

#include <cmath>
#include <map>

namespace tessera {

using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kOffscreenArrowZone = 18;
constexpr float kMagnetPx = 8;
constexpr float kHeaderStrip = 14;
constexpr float kMinHeightForStrip = 36; // shorter rows get a thinner strip, so the notes still show
constexpr float kBodyAlpha = 0.28f;
constexpr float kMutedAlpha = 0.35f;
constexpr float kOverriddenAlpha = 0.45f;
// A ghost clip, from the track a track takes its notes from: its body, border and notes.
constexpr float kGhostBodyAlpha = 0.08f;
constexpr float kGhostBorderAlpha = 0.6f;
constexpr float kGhostNoteAlpha = 0.4f;
constexpr float kGhostDash = 4, kGhostGap = 3;

/// The track whose notes `t` plays besides its own clips (Input → another track), or null.
const Track* noteSource(const Song& song, const Track& t) {
    if (t.listen != ListenSource::TrackAfter && t.listen != ListenSource::TrackBefore)
        return nullptr;
    const Track* from = song.findTrack(t.listenTrack);
    return from && from->type != TrackType::Audio && from->id != t.id ? from : nullptr;
}

/// A dashed line from (x0, y0) to (x1, y1), added to the current path.
void dashedLine(NVGcontext* vg, float x0, float y0, float x1, float y1) {
    float len = std::hypot(x1 - x0, y1 - y0);
    if (len <= 0)
        return;
    float dx = (x1 - x0) / len, dy = (y1 - y0) / len;
    for (float d = 0; d < len; d += kGhostDash + kGhostGap) {
        float e = std::min(len, d + kGhostDash);
        nvgMoveTo(vg, x0 + dx * d, y0 + dy * d);
        nvgLineTo(vg, x0 + dx * e, y0 + dy * e);
    }
}
constexpr float kSeamNotch = 4;

float headerHeight(float rowHeight) {
    return rowHeight >= kMinHeightForStrip ? kHeaderStrip : std::max(10.f, std::round(rowHeight * 0.4f));
}

/// Two linked rings: this clip plays in more than one place.
/// Whether an audio clip's gain is off 0 dB: then its level line is always drawn.
bool levelChanged(float gainDb) { return std::fabs(gainDb) >= 0.05f; }

/// Where an audio clip's level line sits across its body, 0 (bottom) to 1 (top): 0 dB at three quarters (just under
/// the title) as on a fader, kMaxClipGainDb at the top.
float levelOf(float gainDb) {
    constexpr float k = kZeroDbFaderPos;
    if (gainDb > 0)
        return k + (1 - k) * std::min(gainDb, kMaxClipGainDb) / kMaxClipGainDb;
    return k * std::pow(dbToGain(gainDb), 0.25f);
}

/// The level line's y in a body from `top` to `bottom`, kept off its edges.
float levelY(float level, float top, float bottom) {
    return std::round(bottom - 2 - level * (bottom - top - 4)) + 0.5f;
}

constexpr float kGainTabInset = 12; // the gain tab keeps clear of the clip's resize edge
constexpr float kGainTabHit = 40;   // how far left of its right end a press still lands on the tab

/// The gain tab's centre y beside a level line at `y`: above it, or below when the line runs along the body's top.
float gainTabY(float y, float bodyTop) { return y - 7 - 6 >= bodyTop ? y - 7 : y + 7; }

void drawLinkBadge(NVGcontext* vg, float x, float cy, NVGcolor color) {
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.2f);
    nvgBeginPath(vg);
    nvgCircle(vg, x + 2.5f, cy, 2.5f);
    nvgCircle(vg, x + 6.5f, cy, 2.5f);
    nvgStroke(vg);
}

} // namespace

ArrangerLanes::ArrangerLanes(EditorContext& ctx, ArrangerView& owner)
    : TimelineView(ctx, owner.viewport), owner(owner) {
    grid = new CachedLayer([this](NVGcontext* vg, Vec size) { paintGrid(vg, size); });
    addChild(grid);
    clips = new CachedLayer([this](NVGcontext* vg, Vec size) { paintClips(vg, size); });
    addChild(clips);
}

// ---- Vertical axis ------------------------------------------------------------------------------------------

double ArrangerLanes::verticalScroll() { return owner.tracks.scroll(); }

void ArrangerLanes::setVerticalScroll(double px) {
    owner.tracks.scrollTo(px);
    ctx.state().trackScroll = owner.tracks.scroll();
}

void ArrangerLanes::zoomVertical(double y, double factor) { owner.zoomTracksAt(y, factor); }

void ArrangerLanes::showVerticalRange(double y0, double y1) {
    if (y1 - y0 < 1)
        return;
    owner.tracks.zoomAt(y0, box.size.y / (y1 - y0));
    owner.tracks.scrollByPx(y0);
    owner.writeHeights();
    ctx.state().trackScroll = owner.tracks.scroll();
}

void ArrangerLanes::zoomToFit() {
    TimeAxis fit = time();
    auto [start, end] = arrange::span(shown(), selection());
    if (end > start)
        fit.showRange(double(start), double(end));
    else
        fit.showRange(0, double(owner.source.fitEnd()));
    viewport.jump(fit.state());
    if (selection().empty()) {
        owner.tracks.fitAll();
        owner.writeHeights();
        ctx.state().trackScroll = owner.tracks.scroll();
    }
}

double ArrangerLanes::playhead() { return owner.source.playhead(); }

// ---- Rows ---------------------------------------------------------------------------------------------------

int ArrangerLanes::rowAt(float y) {
    int row = owner.tracks.trackAt(y);
    return row >= 0 && row < int(owner.rows.size()) ? row : -1;
}

TrackId ArrangerLanes::trackOfRow(int row) {
    if (row < 0 || row >= int(owner.rows.size()) || owner.rows[size_t(row)].kind != TrackRow::Kind::Track)
        return TrackId();
    return owner.rows[size_t(row)].track;
}

std::vector<TrackId> ArrangerLanes::trackOrder() {
    std::vector<TrackId> order;
    for (const TrackRow& r : owner.rows)
        if (r.kind == TrackRow::Kind::Track)
            order.push_back(r.track);
    return order;
}

int ArrangerLanes::orderIndexAt(float y) {
    int best = -1, index = -1;
    float bestDistance = INFINITY;
    for (size_t row = 0; row < owner.rows.size() && row < owner.tracks.heights().size(); row++) {
        if (owner.rows[row].kind != TrackRow::Kind::Track)
            continue;
        index++;
        float top = rowTop(int(row)), bottom = top + rowHeight(int(row));
        float d = y < top ? top - y : y > bottom ? y - bottom : 0;
        if (d < bestDistance) {
            bestDistance = d;
            best = index;
        }
    }
    return best;
}

float ArrangerLanes::rowTop(int row) { return float(owner.tracks.trackTop(row)); }
float ArrangerLanes::rowHeight(int row) { return float(owner.tracks.trackHeight(row)); }

int ArrangerLanes::rowOf(TrackId track) {
    for (size_t i = 0; i < owner.rows.size(); i++)
        if (owner.rows[i].kind == TrackRow::Kind::Track && owner.rows[i].track == track)
            return int(i);
    return -1;
}

const arrange::Stacking& ArrangerLanes::stackingOf(TrackId track) {
    TesseraModule* m = ctx.module();
    uint64_t key = previewGeneration * 0x9E3779B97F4A7C15ull + (m ? m->songRevision() : 0) + (preview ? 1 : 0);
    if (key != stacksKey) {
        stacks.clear();
        stacksKey = key;
    }
    auto it = stacks.find(track);
    if (it == stacks.end()) {
        const Track* t = m ? m->song().findTrack(track) : nullptr;
        bool flat = t && t->type == TrackType::Audio;
        it = stacks.emplace(track, arrange::stackOf(shown(), track, flat)).first;
    }
    return it->second;
}

double ArrangerLanes::shownEnd(const ArrangerClip& a) {
    TesseraModule* m = ctx.module();
    const Clip* clip = m ? m->song().findClip(a.clip) : nullptr;
    if (!clip || !clip->audio)
        return double(instanceEnd(a));
    double tempo = m->tempo() > 0 ? m->tempo() : 120;
    return double(a.position) + double(a.length) * songTicksPerClipTick(*clip->audio, tempo);
}

void ArrangerLanes::previewGain(std::vector<std::pair<ClipId, float>> gains) {
    gainPreview = std::move(gains);
    gainPreviewGeneration++;
}

std::pair<float, float> ArrangerLanes::instanceSpan(int row, const arrange::Placed& p) {
    float top = rowTop(row), h = rowHeight(row);
    const arrange::Stacking& s = stackingOf(p.track);
    if (s.rows <= 1)
        return {top, h};
    auto it = s.row.find(p.clip.id);
    int sub = it == s.row.end() ? 0 : it->second;
    float each = h / float(s.rows);
    return {top + each * float(sub), each};
}

std::vector<ArrangerLanes::Crossfade> ArrangerLanes::crossfadesOn(TrackId track) {
    std::vector<Crossfade> out;
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    if (!t || t->type != TrackType::Audio)
        return out;
    std::vector<const ArrangerClip*> mine;
    for (const arrange::Placed& p : shown())
        if (p.track == track && !p.clip.muted)
            mine.push_back(&p.clip);
    std::sort(mine.begin(), mine.end(), [](const ArrangerClip* x, const ArrangerClip* y) {
        return x->position != y->position ? x->position < y->position : x->id.value < y->id.value;
    });
    for (size_t i = 0; i + 1 < mine.size(); i++) {
        double end = std::min(shownEnd(*mine[i]), shownEnd(*mine[i + 1]));
        if (end > double(mine[i + 1]->position))
            out.push_back({mine[i]->id, mine[i + 1]->id, double(mine[i + 1]->position), end});
    }
    return out;
}

ArrangerLanes::Hit ArrangerLanes::hitTest(Vec pos) {
    Hit hit;
    hit.row = rowAt(pos.y);
    TrackId track = trackOfRow(hit.row);
    if (!track.valid())
        return hit;
    // A crossfade's handle and curve dot come first, then both clips' edges, then the bodies (§6.1 hit map).
    if (ctx.state().tool == Tool::Pointer || ctx.state().tool == Tool::Draw) {
        float top = rowTop(hit.row), h = rowHeight(hit.row);
        float bodyTop = top + 1 + (h >= kMinHeightForStrip ? kHeaderStrip : headerHeight(h));
        float bodyH = top + h - 1 - bodyTop;
        float reach = theme::metrics::kAudioHandleHit / 2;
        if (bodyH >= theme::metrics::kAudioHandleMinBody)
            for (const Crossfade& x : crossfadesOn(track)) {
                float xa = float(time().tickToX(x.start)), xb = float(time().tickToX(x.end));
                float cx = (xa + xb) / 2;
                if (std::fabs(pos.x - cx) > std::max(reach, (xb - xa) / 2))
                    continue;
                if (std::fabs(pos.x - cx) <= reach && pos.y >= bodyTop - 2 &&
                    pos.y < bodyTop + theme::metrics::kAudioHandleTopZone) {
                    hit.part = Part::Crossfade;
                } else if (xb - xa >= 2 * reach && std::fabs(pos.x - cx) <= reach &&
                           std::fabs(pos.y - (bodyTop + bodyH / 2)) <= reach) {
                    hit.part = Part::CrossfadeCurve;
                } else {
                    continue;
                }
                hit.id = x.second;
                hit.other = x.first;
                return hit;
            }
    }
    float edge = theme::metrics::kEdgeHit;
    const arrange::IdSet& sel = selection();
    // Selected clips win where clips overlap (EDITOR_UX §9 hit priority). Clips the mouse is inside come before
    // edge zones reaching out of a neighbour, so where two clips touch each side grabs its own clip's edge.
    for (int pass = 0; pass < 4; pass++) {
        bool reachOut = pass >= 2;
        bool selectedPass = pass % 2 == 0;
        for (const arrange::Placed& p : shown()) {
            if (p.track != track || (sel.count(p.clip.id) > 0) != selectedPass)
                continue;
            auto [top, h] = instanceSpan(hit.row, p);
            if (pos.y < top || pos.y >= top + h)
                continue; // another sub-row of stacked clips
            float x0 = float(time().tickToX(double(p.clip.position)));
            float x1 = float(time().tickToX(shownEnd(p.clip)));
            // Edge zones reach a little outside, so even a very narrow clip can be resized.
            float inner = std::min(edge, (x1 - x0) / 3);
            float reach = reachOut ? edge / 2 : 0;
            if (pos.x < x0 - reach || pos.x > x1 + reach)
                continue;
            hit.id = p.clip.id;
            // An audio clip's fade handles sit at the top corners of its body and win over the edges there
            // (docs/design/AUDIO_MIXER.md §6.1 hit map).
            float bodyTop = top + 1 + (h >= kMinHeightForStrip ? kHeaderStrip : headerHeight(h));
            const Clip* clip = ctx.module()->song().findClip(p.clip.clip);
            if (clip && clip->audio && h - (bodyTop - top) >= theme::metrics::kAudioHandleMinBody &&
                x1 - x0 >= theme::metrics::kAudioHandleMinWidth) {
                // The curve dots in the middle of each fade, on its curve.
                double perClipTick =
                    songTicksPerClipTick(*clip->audio, ctx.module()->tempo() > 0 ? ctx.module()->tempo() : 120);
                float bodyBottom = top + h - 1;
                float reachDot = theme::metrics::kAudioHandleHit / 2;
                auto dot = [&](double fromTick, double toTick, float curve, Part part) {
                    float xa = float(time().tickToX(fromTick)), xb = float(time().tickToX(toTick));
                    if (xb - xa < 2 * reachDot)
                        return false;
                    float y = bodyBottom - fadeShape(0.5f, curve, false) * (bodyBottom - bodyTop);
                    if (std::fabs(pos.x - (xa + xb) / 2) <= reachDot && std::fabs(pos.y - y) <= reachDot) {
                        hit.part = part;
                        return true;
                    }
                    return false;
                };
                double start = double(p.clip.position), end = shownEnd(p.clip);
                if (p.clip.fadeIn.length > 0 && dot(start, start + double(p.clip.fadeIn.length) * perClipTick,
                                                    p.clip.fadeIn.curve, Part::FadeInCurve))
                    return hit;
                if (p.clip.fadeOut.length > 0 && dot(end - double(p.clip.fadeOut.length) * perClipTick, end,
                                                     p.clip.fadeOut.curve, Part::FadeOutCurve))
                    return hit;
            }
            if (clip && clip->audio && h - (bodyTop - top) >= theme::metrics::kAudioHandleMinBody &&
                x1 - x0 >= theme::metrics::kAudioHandleMinWidth && pos.y >= bodyTop &&
                pos.y < bodyTop + theme::metrics::kAudioHandleTopZone) {
                double perClipTick =
                    songTicksPerClipTick(*clip->audio, ctx.module()->tempo() > 0 ? ctx.module()->tempo() : 120);
                float xIn = float(time().tickToX(double(p.clip.position) + double(p.clip.fadeIn.length) * perClipTick));
                float xOut = float(time().tickToX(shownEnd(p.clip) - double(p.clip.fadeOut.length) * perClipTick));
                float reachHandle = theme::metrics::kAudioHandleHit / 2;
                xIn = std::max(xIn, x0 + 3);
                xOut = std::min(xOut, x1 - 3);
                if (std::fabs(pos.x - xIn) <= reachHandle && std::fabs(pos.x - xIn) <= std::fabs(pos.x - xOut)) {
                    hit.part = Part::FadeIn;
                    return hit;
                }
                if (std::fabs(pos.x - xOut) <= reachHandle) {
                    hit.part = Part::FadeOut;
                    return hit;
                }
            }
            float bodyBottom = top + h - 1;
            // The level line is there at the default too (shown on hover): a drag on it sets the level.
            std::optional<float> level;
            if (clip && clip->audio && bodyBottom - bodyTop >= theme::metrics::kLevelLineMinBody)
                level = levelOf(clip->audio->gainDb);
            // A selected clip's gain tab, at the right end of its level line, drags the level too.
            float tabRight = std::min(x1, box.size.x) - kGainTabInset;
            bool onTab = level && selection().count(p.clip.id) && pos.x <= tabRight &&
                         pos.x >= tabRight - kGainTabHit && tabRight - std::max(x0, 0.f) >= kGainTabHit + 24 &&
                         std::fabs(pos.y - gainTabY(levelY(*level, bodyTop, bodyBottom), bodyTop)) <= 6;
            if (onTab)
                hit.part = Part::Level;
            else if (pos.x >= x1 - inner)
                hit.part = Part::RightEdge;
            else if (pos.x <= x0 + inner)
                hit.part = Part::LeftEdge;
            else if (level && std::fabs(pos.y - levelY(*level, bodyTop, bodyBottom)) <= theme::metrics::kLevelLineHit)
                hit.part = Part::Level;
            else if (h >= kMinHeightForStrip && pos.y < top + 1 + kHeaderStrip)
                hit.part = Part::Header;
            else
                hit.part = Part::Body;
            return hit;
        }
    }
    return hit;
}

// ---- Editing ------------------------------------------------------------------------------------------------

arrange::Layout ArrangerLanes::settle(const arrange::Layout& layout, const arrange::IdSet& changed,
                                      const arrange::IdSource& newId) {
    TesseraModule* m = ctx.module();
    if (!m)
        return layout;
    if (ctx.state().stackClips)
        return arrange::settleAudio(layout, changed, m->song().clips, newId);
    return arrange::resolveOverlaps(layout, changed, m->song().clips, newId);
}

const arrange::Layout& ArrangerLanes::committed() {
    TesseraModule* m = ctx.module();
    if (m && m->songRevision() != committedRevision) {
        committedRevision = m->songRevision();
        committedCache = arrange::layoutOf(m->song());
    }
    return committedCache;
}

void ArrangerLanes::setPreview(arrange::Layout layout) {
    preview = std::move(layout);
    previewGeneration++;
}

void ArrangerLanes::clearPreview() {
    if (preview) {
        preview.reset();
        previewGeneration++;
    }
}

void ArrangerLanes::commit(const std::string& name, const arrange::Layout& before, const arrange::Layout& after,
                           const arrange::IdSet& selectAfter, std::vector<Clip> newClips) {
    clearPreview();
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    auto compound = std::make_unique<CompoundCommand>(name);
    CommandPtr edit = arrange::replaceArrangement(m->song(), name, before, after, m->ids());
    if (!edit)
        return;
    for (Clip& c : newClips)
        compound->add(std::make_unique<AddClip>(std::move(c)));
    compound->add(std::move(edit));
    if (ctx.state().automationFollowsClips)
        compound->add(rangeEdits::automationFollowing(m->song(), before, after));
    m->perform(std::move(compound));
    selection() = selectAfter;
    ctx.state().songTarget = SongTarget::Clips;
}

ArrangementId ArrangerLanes::newInstanceId() { return ctx.module()->newId<ArrangementId>(); }
ClipId ArrangerLanes::newClipId() { return ctx.module()->newId<ClipId>(); }

double ArrangerLanes::snapStep() {
    return tessera::snapStep(ctx.state().songSnap, time().pxPerTick(), owner.source.timeSig());
}

const TimeGrid& ArrangerLanes::timeGrid() {
    songGrid = TimeGrid(ctx.state().songSnap, time().pxPerTick(), owner.source.meter());
    return songGrid;
}

namespace {

/// Every place a dragged edge sticks to: other clips' edges, markers, the loop and the playhead.
std::vector<Tick> magnets(ArrangerLanes& lanes, const arrange::IdSet& exclude) {
    std::vector<Tick> out;
    for (const arrange::Placed& p : lanes.committed()) {
        if (exclude.count(p.clip.id))
            continue;
        out.push_back(p.clip.position);
        out.push_back(instanceEnd(p.clip));
    }
    for (const Marker& mk : lanes.owner.source.markers())
        out.push_back(mk.position);
    out.push_back(lanes.owner.source.loopStart());
    out.push_back(lanes.owner.source.loopEnd());
    double p = lanes.playhead();
    if (std::isfinite(p))
        out.push_back(Tick(std::llround(p)));
    return out;
}

/// The magnet nearest `tick` within `tolerance`, if any.
std::optional<Tick> nearestMagnet(double tick, const std::vector<Tick>& targets, double tolerance) {
    std::optional<Tick> best;
    double bestDistance = tolerance;
    for (Tick t : targets) {
        double d = std::fabs(double(t) - tick);
        if (d <= bestDistance) {
            bestDistance = d;
            best = t;
        }
    }
    return best;
}

} // namespace

Tick ArrangerLanes::snapTick(double tick, bool free, const arrange::IdSet& exclude) {
    if (free)
        return Tick(std::llround(tick));
    std::vector<Tick> targets = magnets(*this, exclude);
    if (std::optional<Tick> m = nearestMagnet(tick, targets, kMagnetPx / time().pxPerTick()))
        return *m;
    return timeGrid().snap(tick);
}

Tick ArrangerLanes::snapMove(Tick anchor, double delta, Tick length, bool free, const arrange::IdSet& exclude) {
    if (free)
        return anchor + Tick(std::llround(delta));
    double start = double(anchor) + delta;
    double tolerance = kMagnetPx / time().pxPerTick();
    std::vector<Tick> targets = magnets(*this, exclude);
    std::optional<Tick> atStart = nearestMagnet(start, targets, tolerance);
    std::optional<Tick> atEnd = nearestMagnet(start + double(length), targets, tolerance);
    if (atStart && (!atEnd || std::fabs(double(*atStart) - start) <= std::fabs(double(*atEnd) - start - length)))
        return *atStart;
    if (atEnd)
        return *atEnd - length;
    return anchor + timeGrid().moveDelta(anchor, delta);
}

arrange::IdSet& ArrangerLanes::selection() { return ctx.state().clipSelection; }

void ArrangerLanes::clickInstance(ArrangementId id, Modifiers mods) {
    arrange::IdSet& sel = selection();
    if (mods.ctrl) {
        if (!sel.erase(id))
            sel.insert(id);
    } else if (mods.shift) {
        sel.insert(id);
    } else {
        sel = {id};
    }
    ctx.state().songTarget = SongTarget::Clips;
    if (const arrange::Placed* p = arrange::find(committed(), id); p && sel.count(id))
        clipActions::select(ctx, p->track, p->clip.clip);
}

double ArrangerLanes::mouseTick() {
    Vec p = localMouse();
    if (!owner.visible || p.x < 0 || p.y < 0 || p.x > box.size.x || p.y > box.size.y)
        return NAN;
    return time().xToTick(p.x);
}

bool ArrangerLanes::clipAction(Action action) {
    TesseraModule* m = ctx.module();
    if (!m)
        return false;
    // Forget instances that undo or other edits removed.
    arrange::IdSet& sel = selection();
    for (auto it = sel.begin(); it != sel.end();)
        it = arrange::find(committed(), *it) ? std::next(it) : sel.erase(it);
    bool any = !sel.empty();
    Tick step = std::max<Tick>(Tick(std::llround(snapStep())), 1);
    Tick bar = ticksPerBar(owner.source.timeSig());
    switch (action) {
    case Action::LoopToSelection: {
        // The song's loop covers the selected clips, and loop turns on.
        if (!any)
            return false;
        Tick from = std::numeric_limits<Tick>::max(), to = 0;
        for (const arrange::Placed& p : arrange::pick(committed(), sel)) {
            from = std::min(from, p.clip.position);
            to = std::max(to, instanceEnd(p.clip));
        }
        if (to <= from)
            return false;
        owner.source.setLoop(from, to);
        if (!owner.source.loopOn())
            owner.source.toggleLoop();
        return true;
    }
    case Action::Paste:
        arrangeActions::paste(*this, false);
        return true;
    case Action::PasteAtMouse:
        arrangeActions::paste(*this, true);
        return true;
    case Action::PasteAtOriginalTime:
        pasteActions::onSelectedTrack(ctx);
        return true;
    case Action::SelectAll:
        arrangeActions::selectAll(*this);
        return true;
    case Action::Split: {
        double at = mouseTick();
        arrangeActions::split(*this, snapTick(std::isfinite(at) ? at : m->playheadTicks(), false, {}));
        return true;
    }
    default:
        break;
    }
    if (!any)
        return false;
    switch (action) {
    case Action::Delete:
        if (ctx.state().ripple)
            rippleDeleteSelected();
        else
            arrangeActions::deleteSelected(*this);
        return true;
    case Action::Duplicate:
        arrangeActions::duplicateSelected(*this);
        return true;
    case Action::Glue:
        arrangeActions::glueSelected(*this);
        return true;
    case Action::Quantize: {
        // Selected audio clips: their hits to the grid, each clip once however many copies are selected.
        std::set<uint64_t> clips;
        for (const arrange::Placed& p : committed())
            if (selection().count(p.clip.id))
                if (const Clip* c = m->song().findClip(p.clip.clip); c && c->audio)
                    clips.insert(c->id.value);
        for (uint64_t id : clips)
            audioActions::quantizeClip(ctx, ClipId(id));
        return !clips.empty();
    }
    case Action::MakeUnique:
        arrangeActions::makeUniqueSelected(*this);
        return true;
    case Action::Copy:
        arrangeActions::copy(*this);
        return true;
    case Action::Cut:
        arrangeActions::cut(*this);
        return true;
    case Action::SelectNone:
        arrangeActions::selectNone(*this);
        return true;
    case Action::SelectInvert:
        arrangeActions::selectInvert(*this);
        return true;
    case Action::NudgeLeft:
        arrangeActions::nudge(*this, -step);
        return true;
    case Action::NudgeRight:
        arrangeActions::nudge(*this, step);
        return true;
    case Action::NudgeFineLeft:
        arrangeActions::nudge(*this, -std::max<Tick>(1, step / 4));
        return true;
    case Action::NudgeFineRight:
        arrangeActions::nudge(*this, std::max<Tick>(1, step / 4));
        return true;
    case Action::NudgeBarLeft:
        arrangeActions::nudge(*this, -bar);
        return true;
    case Action::NudgeBarRight:
        arrangeActions::nudge(*this, bar);
        return true;
    case Action::LengthShorter:
        arrangeActions::changeLength(*this, -step);
        return true;
    case Action::LengthLonger:
        arrangeActions::changeLength(*this, step);
        return true;
    case Action::TransposeUp:
        arrangeActions::transpose(*this, 1);
        return true;
    case Action::TransposeDown:
        arrangeActions::transpose(*this, -1);
        return true;
    case Action::OctaveUp:
        arrangeActions::transpose(*this, 12);
        return true;
    case Action::OctaveDown:
        arrangeActions::transpose(*this, -12);
        return true;
    default:
        return false;
    }
}

// ---- Mouse --------------------------------------------------------------------------------------------------

std::unique_ptr<DragGesture> ArrangerLanes::startGesture(Vec pos, int button, Modifiers mods) {
    if (auto nav = navigationGesture(pos, button, mods))
        return nav;
    if (button != GLFW_MOUSE_BUTTON_LEFT || !ctx.module())
        return nullptr;
    int row = rowAt(pos.y);
    std::optional<LaneFrame> frame = laneFrame(row);
    if (frame && !ctx.state().rangeTool) {
        if (AutomationEditor::moverInstead(ctx, frame->owner, frame->lane).valid())
            return nullptr; // click() opens the modulator that plays it
        ctx.state().songTarget = SongTarget::Automation;
        AutomationEditor::editLane(ctx, frame->owner, frame->lane);
        return automation.startGesture(*frame, pos, button, mods);
    }
    Hit hit = hitTest(pos);
    // Time ranges: with the Range tool anywhere, or Alt+drag where there is no clip (EDITOR_UX §6.4).
    if (ctx.state().rangeTool || (mods.alt && !mods.ctrl && hit.part == Part::None && row >= 0)) {
        ctx.state().songTarget = SongTarget::Range;
        return rangeGesture(pos, mods);
    }
    if (row >= 0 && owner.rows[size_t(row)].isLane())
        return nullptr;
    Tool tool = ctx.state().tool;
    // Ctrl/Cmd+drag (with or without Alt) from empty space selects with any tool. From a clip, Ctrl/Cmd+drag makes
    // an independent copy and Ctrl/Cmd+Alt+drag a linked one (DECISIONS §136).
    if (mods.ctrl && hit.part == Part::None)
        return clipGestures::rubberBand(*this, pos, mods);
    if (tool == Tool::Erase)
        return clipGestures::erase(*this, pos);
    if (tool == Tool::Mute)
        return clipGestures::mute(*this, pos);
    if (tool == Tool::Slice)
        return nullptr; // a click splits
    if (hit.part == Part::None) {
        if (tool == Tool::Draw && trackOfRow(hit.row).valid())
            return clipGestures::draw(*this, pos);
        return clipGestures::rubberBand(*this, pos, mods);
    }

    // A crossfade belongs to two clips: its drags leave the selection alone.
    if (hit.part == Part::Crossfade || hit.part == Part::CrossfadeCurve) {
        ctx.state().songTarget = SongTarget::Clips;
        return hit.part == Part::Crossfade ? clipGestures::crossfade(*this, pos, hit.other, hit.id)
                                           : clipGestures::crossfadeCurve(*this, pos, hit.other, hit.id);
    }

    // A press selects at once, so a drag moves what was grabbed; a click in place adjusts the selection.
    ArrangementId id = hit.id;
    bool wasSelected = selection().count(id) > 0;
    arrange::IdSet previous = selection();
    // Ctrl/Cmd+drag on an unselected clip copies just that clip; Ctrl/Cmd+click still toggles it.
    bool ctrlOnNew = !wasSelected && mods.ctrl;
    if (ctrlOnNew)
        clickInstance(id, Modifiers());
    else if (!wasSelected)
        clickInstance(id, mods);
    ctx.state().songTarget = SongTarget::Clips;
    auto onClick = [this, id, wasSelected, ctrlOnNew, previous, mods] {
        if (ctrlOnNew) {
            selection() = previous;
            clickInstance(id, mods);
        } else if (wasSelected) {
            clickInstance(id, mods);
        }
    };
    std::unique_ptr<DragGesture> inner;
    switch (hit.part) {
    case Part::RightEdge:
        inner = clipGestures::resizeEnd(*this, pos, id, mods.alt);
        break;
    case Part::FadeIn:
    case Part::FadeOut:
        inner = clipGestures::fade(*this, pos, id, hit.part == Part::FadeIn);
        break;
    case Part::FadeInCurve:
    case Part::FadeOutCurve:
        inner = clipGestures::fadeCurve(*this, pos, id, hit.part == Part::FadeInCurve);
        break;
    case Part::LeftEdge:
        inner = clipGestures::trimStart(*this, pos, id);
        break;
    case Part::Level:
        inner = clipGestures::gain(*this, pos, id);
        break;
    default:
        inner = mods.alt && !mods.ctrl ? clipGestures::slip(*this, pos, id)
                                       : clipGestures::move(*this, pos, id, mods.ctrl && mods.alt);
        break;
    }
    return std::make_unique<ClickOrDrag>(std::move(inner), pos, onClick);
}

void ArrangerLanes::click(Vec pos, int button, Modifiers mods) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    int row = rowAt(pos.y);
    if (std::optional<LaneFrame> frame = laneFrame(row)) {
        ctx.state().songTarget = SongTarget::Automation;
        ModulatorId mover = AutomationEditor::moverInstead(ctx, frame->owner, frame->lane);
        if (button == GLFW_MOUSE_BUTTON_LEFT && mover.valid())
            AutomationEditor::openMover(ctx, mover);
        else
            automation.click(*frame, pos, button, mods);
        return;
    }
    if (row >= 0 && owner.rows[size_t(row)].kind == TrackRow::Kind::AddLane)
        return; // the button is in the header
    Hit hit = hitTest(pos);
    Tick at = snapTick(time().xToTick(pos.x), mods.alt, {});
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        rack::ui::Menu* menu = menus::open();
        if (hit.id.valid()) {
            if (!selection().count(hit.id))
                clickInstance(hit.id, Modifiers());
            arrangeActions::appendClipMenu(menu, *this, hit.id, at);
        } else if (TrackId track = trackOfRow(hit.row); track.valid()) {
            arrangeActions::appendLaneMenu(menu, *this, track, at);
        } else {
            // Below the last track: offer to add one, as in the headers.
            EditorContext* c = &ctx;
            bool full = !trackActions::canAdd(ctx.module()->song(), 1);
            menu->addChild(menus::label(full ? trackActions::kTracksFull : "Add"));
            menu->addChild(menus::item(
                icons::kNotes, "Instrument track", shortcutLabel(Action::AddInstrumentTrack),
                [c] { trackActions::add(*c, TrackType::Instrument); }, full));
            menu->addChild(menus::item(
                icons::kDrum, "Drum track", shortcutLabel(Action::AddDrumTrack),
                [c] { trackActions::add(*c, TrackType::Drum); }, full));
            menu->addChild(menus::item(
                icons::kAudio, "Audio track", "or drop audio files", [c] { trackActions::add(*c, TrackType::Audio); },
                full));
        }
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return;
    if (ctx.state().tool == Tool::Slice && hit.id.valid()) {
        selection() = {hit.id};
        arrangeActions::split(*this, at);
        return;
    }
    // The off-screen playhead arrow jumps back to the playhead.
    double p = playhead();
    if (std::isfinite(p)) {
        float x = float(time().tickToX(p));
        bool left = x < 0 && pos.x < kOffscreenArrowZone;
        bool right = x > box.size.x && pos.x > box.size.x - kOffscreenArrowZone;
        if ((left || right) && std::fabs(pos.y - box.size.y / 2) < kOffscreenArrowZone) {
            time().scrollTo(p - time().visibleTicks() / 3);
            return;
        }
    }
    if (TrackId track = trackOfRow(hit.row); track.valid())
        trackActions::click(ctx, track, mods.shift, mods.ctrl);
}

void ArrangerLanes::doubleClick(Vec pos, Modifiers mods) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    int row = rowAt(pos.y);
    if (std::optional<LaneFrame> frame = laneFrame(row)) {
        if (!AutomationEditor::moverInstead(ctx, frame->owner, frame->lane).valid())
            automation.doubleClick(*frame, pos, mods);
        return;
    }
    if (row >= 0 && owner.rows[size_t(row)].isLane())
        return;
    Hit hit = hitTest(pos);
    // On a changed level line a double-click resets it; at the default it opens the clip as anywhere else.
    if (hit.id.valid() && hit.part == Part::Level)
        if (const arrange::Placed* p = arrange::find(shown(), hit.id))
            if (const Clip* clip = m->song().findClip(p->clip.clip);
                clip && clip->audio && levelChanged(clip->audio->gainDb)) {
                if (!selection().count(hit.id))
                    selection() = {hit.id};
                arrangeActions::resetLevel(*this);
                return;
            }
    if (hit.id.valid()) {
        arrangeActions::openInEditor(*this, hit.id);
        return;
    }
    // A ghost opens the clip it shows, on the track the notes come from.
    if (std::optional<ArrangementId> ghost = ghostAt(pos)) {
        arrangeActions::openInEditor(*this, *ghost);
        return;
    }
    TrackId track = trackOfRow(hit.row);
    if (!track.valid())
        return;
    if (const Track* onto = m->song().findTrack(track); !onto || onto->type == TrackType::Audio)
        return;
    // A one-bar clip in the bar that was double-clicked.
    Tick bar = ticksPerBar(owner.source.timeSig());
    Tick start = Tick(std::floor(std::max(0.0, time().xToTick(pos.x)) / double(bar))) * bar;
    ClipId clip = newClipId();
    ArrangementId id = newInstanceId();
    m->perform(arrange::drawClip(
        m->song(), track, start, bar, clip, id, [this] { return newInstanceId(); }, ctx.state().stackClips));
    selection() = {id};
    ctx.state().songTarget = SongTarget::Clips;
    clipActions::select(ctx, track, clip);
}

CursorShape ArrangerLanes::hoverCursor(Vec pos, Modifiers mods) {
    CursorShape nav = TimelineView::hoverCursor(pos, mods);
    hover = hitTest(pos);
    std::optional<ArrangementId> ghost = ghostAt(pos);
    if (ghost != ghostHover) {
        ghostHover = ghost;
        ghostTip.leave();
        if (ghost) {
            ghostTip.setText("Notes this track takes from another track's clip. Double-click to open that clip");
            ghostTip.enter();
        }
    }
    if (nav != CursorShape::Arrow)
        return nav;
    int row = rowAt(pos.y);
    if (std::optional<LaneFrame> frame = laneFrame(row)) {
        if (!AutomationEditor::moverInstead(ctx, frame->owner, frame->lane).valid())
            return automation.hover(*frame, pos, mods);
        automation.leave();
        return CursorShape::Hand;
    }
    automation.leave();
    if (row >= 0 && owner.rows[size_t(row)].isLane())
        return CursorShape::Arrow;
    switch (ctx.state().tool) {
    case Tool::Erase:
        return CursorShape::NotAllowed;
    case Tool::Slice:
        return hover.id.valid() ? CursorShape::IBeam : CursorShape::Arrow;
    case Tool::Draw:
        if (!hover.id.valid())
            return trackOfRow(hover.row).valid() ? CursorShape::Crosshair : CursorShape::Arrow;
        break;
    default:
        break;
    }
    switch (hover.part) {
    case Part::LeftEdge:
    case Part::RightEdge:
    case Part::FadeIn:
    case Part::FadeOut:
    case Part::Crossfade:
        return CursorShape::ResizeH;
    case Part::FadeInCurve:
    case Part::FadeOutCurve:
    case Part::CrossfadeCurve:
    case Part::Level:
        return CursorShape::ResizeV;
    case Part::Header:
    case Part::Body:
        return CursorShape::Move;
    default:
        return CursorShape::Arrow;
    }
}

std::optional<LaneFrame> ArrangerLanes::laneFrame(int row) {
    TesseraModule* m = ctx.module();
    if (!m || row < 0 || row >= int(owner.rows.size()) || owner.rows[size_t(row)].kind != TrackRow::Kind::Lane)
        return std::nullopt;
    const TrackRow& r = owner.rows[size_t(row)];
    const Track* track = m->song().findTrack(r.track);
    const AutomationEnvelope* lane = findLane(m->song(), LaneOwner::ofTrack(r.track), r.lane);
    if (!lane || (!track && r.track != m->song().master.id))
        return std::nullopt;
    LaneFrame f;
    f.owner = LaneOwner::ofTrack(r.track);
    f.lane = r.lane;
    f.rect = Rect(0, rowTop(row) + 1, box.size.x, rowHeight(row) - 2);
    f.time = &time();
    f.snap = snapStep();
    f.grid = &timeGrid();
    f.playhead = m->playing() ? playhead() : NAN;
    f.color = theme::track(lane->color ? lane->color : track ? track->color : theme::kMasterColor);
    return f;
}

namespace {

/// Drags out a time range over the tracks between the press and the pointer.
class RangeGesture : public DragGesture {
  public:
    RangeGesture(EditorContext& ctx, Vec press, std::function<ArrangerRange(Vec, Vec)> make)
        : ctx(ctx), press(press), make(std::move(make)), before(ctx.state().range) {}
    void update(Vec pos, Modifiers mods) override { ctx.state().range = make(press, pos); }
    void cancel() override { ctx.state().range = before; }
    CursorShape cursor() const override { return CursorShape::IBeam; }
    bool autoScrollX() const override { return true; }
    std::string readout() const override {
        const ArrangerRange& r = ctx.state().range;
        Meter meter = ctx.module() ? ctx.module()->song().meter() : Meter();
        return timeline::positionText(double(r.from), meter) + " – " + timeline::positionText(double(r.to), meter);
    }

  private:
    EditorContext& ctx;
    Vec press;
    std::function<ArrangerRange(Vec, Vec)> make;
    ArrangerRange before;
};

} // namespace

std::unique_ptr<DragGesture> ArrangerLanes::rangeGesture(Vec pos, Modifiers mods) {
    auto make = [this](Vec a, Vec b) {
        ArrangerRange r;
        Tick t0 = snapTick(time().xToTick(a.x), false, {});
        Tick t1 = snapTick(time().xToTick(b.x), false, {});
        r.from = std::max<Tick>(0, std::min(t0, t1));
        r.to = std::max(t0, t1);
        int r0 = rowAt(std::min(a.y, b.y)), r1 = rowAt(std::max(a.y, b.y));
        if (r0 < 0)
            r0 = 0;
        if (r1 < 0)
            r1 = int(owner.rows.size()) - 1;
        for (int i = r0; i <= r1 && i < int(owner.rows.size()); i++) {
            const TrackRow& row = owner.rows[size_t(i)];
            if (row.kind == TrackRow::Kind::Group) {
                if (const TrackGroup* g = ctx.module()->song().findGroup(row.group))
                    for (TrackId t : g->tracks)
                        if (!r.covers(t))
                            r.tracks.push_back(t);
            } else if (row.track.valid() && !r.covers(row.track)) {
                r.tracks.push_back(row.track);
            }
        }
        return r;
    };
    auto inner = std::make_unique<RangeGesture>(ctx, pos, make);
    EditorContext* c = &ctx;
    // A click without a drag drops the range.
    return std::make_unique<ClickOrDrag>(std::move(inner), pos, [c] { c->state().range = ArrangerRange(); });
}

bool ArrangerLanes::rangeAction(Action action) {
    TesseraModule* m = ctx.module();
    ArrangerRange& r = ctx.state().range;
    if (!m || r.empty())
        return false;
    NextId ids = m->ids();
    switch (action) {
    case Action::Delete:
        m->perform(ctx.state().ripple ? rangeEdits::deleteTime(m->song(), r.tracks, r.from, r.to, ids)
                                      : rangeEdits::clearRange(m->song(), r.tracks, r.from, r.to, ids));
        return true;
    case Action::DeleteTime:
        m->perform(rangeEdits::deleteTime(m->song(), r.tracks, r.from, r.to, ids));
        r.to = r.from;
        return true;
    case Action::InsertSilence:
        m->perform(rangeEdits::insertSilence(m->song(), r.tracks, r.from, r.to - r.from, ids));
        return true;
    case Action::Duplicate: {
        m->perform(rangeEdits::duplicateRange(m->song(), r.tracks, r.from, r.to, ids));
        // The range moves onto the copy, so repeating keeps stamping.
        Tick length = r.to - r.from;
        r.from += length;
        r.to += length;
        return true;
    }
    case Action::LoopToSelection:
        owner.source.setLoop(r.from, r.to);
        if (!owner.source.loopOn())
            owner.source.toggleLoop();
        return true;
    case Action::SelectNone:
        r = ArrangerRange();
        return true;
    default:
        return false;
    }
}

void ArrangerLanes::rippleDeleteSelected() {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    // Right to left, each on the song as the previous one left it, so the gaps close one after another.
    std::vector<arrange::Placed> doomed = arrange::pick(committed(), selection());
    std::sort(doomed.begin(), doomed.end(),
              [](const arrange::Placed& a, const arrange::Placed& b) { return a.clip.position > b.clip.position; });
    Song scratch = m->song();
    auto out = std::make_unique<CompoundCommand>("Ripple delete " + arrange::countClips(doomed.size()));
    for (const arrange::Placed& p : doomed) {
        CommandPtr c = rangeEdits::deleteTime(scratch, {p.track}, p.clip.position, instanceEnd(p.clip), m->ids());
        if (!c)
            continue;
        c->apply(scratch);
        out->add(std::move(c));
    }
    if (!out->empty())
        m->perform(std::move(out));
    selection().clear();
}

void ArrangerLanes::drawRange(NVGcontext* vg) {
    const ArrangerRange& r = ctx.state().range;
    if (r.empty())
        return;
    const theme::Palette& c = theme::colors();
    float x0 = float(time().tickToX(double(r.from))), x1 = float(time().tickToX(double(r.to)));
    for (size_t i = 0; i < owner.rows.size() && i < owner.tracks.heights().size(); i++) {
        const TrackRow& row = owner.rows[i];
        if (!row.track.valid() || !r.covers(row.track))
            continue;
        Rect band(x0, rowTop(int(i)), x1 - x0, rowHeight(int(i)));
        nvgBeginPath(vg);
        nvgRect(vg, band.pos.x, band.pos.y, band.size.x, band.size.y);
        nvgFillColor(vg, nvgTransRGBAf(c.select, 0.15f));
        nvgFill(vg);
    }
    nvgBeginPath(vg);
    nvgRect(vg, x0, 0, 1, box.size.y);
    nvgRect(vg, x1 - 1, 0, 1, box.size.y);
    nvgFillColor(vg, nvgTransRGBAf(c.select, 0.8f));
    nvgFill(vg);
}

bool ArrangerLanes::automationAction(Action action) {
    double pasteAt = playhead();
    if (!std::isfinite(pasteAt))
        pasteAt = time().left();
    return automation.handleAction(action, snapStep(), pasteAt);
}

void ArrangerLanes::drawLanes(NVGcontext* vg) {
    for (size_t i = 0; i < owner.rows.size() && i < owner.tracks.heights().size(); i++) {
        float top = rowTop(int(i)), h = rowHeight(int(i));
        if (top > box.size.y || top + h < 0)
            continue;
        if (std::optional<LaneFrame> frame = laneFrame(int(i)))
            automation.draw(vg, *frame);
    }
}

void ArrangerLanes::onPathDrop(const PathDropEvent& e) {
    // Files dropped on the timeline (§6.5): onto an audio track at the drop point, snapped to the beat; onto a note
    // track as a new audio track just below it; onto empty space as new tracks at the drop bar.
    TesseraModule* m = ctx.module();
    if (!m) {
        TimelineView::onPathDrop(e);
        return;
    }
    const Song& song = m->song();
    // Ctrl/Cmd+drop on an audio clip replaces its file.
    if ((APP->window->getMods() & RACK_MOD_MASK) == RACK_MOD_CTRL && !e.paths.empty()) {
        Hit hit = hitTest(e.pos);
        const arrange::Placed* p = hit.id.valid() ? arrange::find(committed(), hit.id) : nullptr;
        const Clip* clip = p ? song.findClip(p->clip.clip) : nullptr;
        if (clip && clip->audio) {
            audioActions::replaceFile(ctx, clip->id, e.paths.front());
            e.consume(this);
            return;
        }
    }
    Tick beat = ticksPerBeat(song.timeSig);
    double tick = std::max(0.0, time().xToTick(e.pos.x));
    AudioDropTarget target;
    target.at = Tick(std::llround(tick / double(beat))) * beat;
    int row = rowAt(e.pos.y);
    TrackId track = trackOfRow(row);
    const Track* t = song.findTrack(track);
    if (t && t->type == TrackType::Audio) {
        target.kind = AudioDropTarget::Kind::Track;
        target.track = track;
    } else {
        target.kind = AudioDropTarget::Kind::NewTracks;
        target.index = t ? song.trackIndex(track) + 1 : int(song.tracks.size());
        target.at = Tick(std::floor(tick / double(ticksPerBar(song.timeSig)))) * ticksPerBar(song.timeSig);
        target.timeline = true;
    }
    std::string note = t && t->type != TrackType::Audio ? "Added an audio track: " + t->name + " plays notes" : "";
    audioActions::dropAudio(ctx, e.paths, target, note);
    e.consume(this);
}

void ArrangerLanes::onLeave(const LeaveEvent& e) {
    automation.leave();
    hover = Hit();
    ghostHover.reset();
    ghostTip.leave();
    TimelineView::onLeave(e);
}

// ---- Drawing ------------------------------------------------------------------------------------------------

uint64_t ArrangerLanes::clipsKey() {
    TesseraModule* m = ctx.module();
    uint64_t key = 0;
    key = hashMix(key, double(m->songRevision()));
    key = hashMix(key, time().left());
    key = hashMix(key, time().pxPerTick());
    key = hashMix(key, owner.tracks.scroll());
    key = hashMix(key, double(previewGeneration));
    key = hashMix(key, double(gainPreviewGeneration));
    // Waveforms fill in, states and renders change, and Off clips follow the tempo.
    if (AudioStore* store = m->audioStore()) {
        key = hashMix(key, double(store->changes()));
        key = hashMix(key, double(store->renderProgressSteps()));
        key = hashMix(key, m->tempo());
    }
    for (double h : owner.tracks.heights())
        key = hashMix(key, h);
    uint64_t selected = 0;
    for (ArrangementId id : selection())
        selected += id.value * 0x9E3779B97F4A7C15ull; // order-independent
    key = hashMix(key, double(selected));
    key = hashMix(key, double(ctx.state().freshAudio.size()));
    uint64_t overridden = 0;
    const Song& song = m->song();
    for (size_t i = 0; i < song.tracks.size(); i++) {
        LauncherStatus st = m->launcherStatus(song.tracks[i].id);
        if (st.overridden || st.queued == kNoSlot)
            overridden |= uint64_t(1) << (i % 64);
    }
    key = hashMix(key, double(overridden));
    return key;
}

void ArrangerLanes::step() {
    ghostTip.step();
    // A just-dropped clip keeps its big title form only until the selection moves on (§5.5).
    EditorState& state = ctx.state();
    if (!state.freshAudio.empty() && state.freshAudio != state.clipSelection)
        state.freshAudio.clear();
    grid->setSize(box.size);
    clips->setSize(box.size);
    if (TesseraModule* m = ctx.module()) {
        const Song& song = m->song();
        uint64_t key = 0;
        key = hashMix(key, time().left());
        key = hashMix(key, time().pxPerTick());
        key = hashMix(key, owner.tracks.scroll());
        key = hashMix(key, double(song.timeSig.num * 64 + song.timeSig.den));
        for (const MeterChange& mc : song.meterChanges)
            key = hashMix(key, double(mc.at) * 4096 + double(mc.sig.num * 64 + mc.sig.den));
        key = hashMix(key, double(snapStep()));
        key = hashMix(key, double(ctx.state().selectedTrack.value));
        for (double h : owner.tracks.heights())
            key = hashMix(key, h);
        grid->setKey(key);
        clips->setKey(clipsKey());
    }
    TimelineView::step();
}

void ArrangerLanes::paintGrid(NVGcontext* vg, Vec size) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    const theme::Palette& c = theme::colors();
    for (size_t i = 0; i < owner.rows.size() && i < owner.tracks.heights().size(); i++) {
        float top = rowTop(int(i));
        float h = rowHeight(int(i));
        if (top > size.y || top + h < 0)
            continue;
        const TrackRow& row = owner.rows[i];
        bool selected = row.kind == TrackRow::Kind::Track && ctx.state().selectedTrack == row.track;
        NVGcolor fill = row.kind == TrackRow::Kind::Group ? nvgLerpRGBA(c.bg0, c.bg1, 0.25f)
                        : row.isLane()                    ? theme::recessed(c, c.bg0, 0.2f)
                        : selected                        ? nvgLerpRGBA(c.bg0, c.bg1, 0.7f)
                                                          : (i % 2 ? c.bg0 : nvgLerpRGBA(c.bg0, c.bg1, 0.35f));
        nvgBeginPath(vg);
        nvgRect(vg, 0, top, size.x, h);
        nvgFillColor(vg, fill);
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRect(vg, 0, top + h - 1, size.x, 1);
        nvgFillColor(vg, c.line0);
        nvgFill(vg);
    }
    timeline::drawGrid(vg, time(), timeGrid(), size.y);
}

void ArrangerLanes::paintClips(NVGcontext* vg, Vec size) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    const Song& song = m->song();
    const arrange::Layout& layout = shown();
    bool arranger = m->playMode() == PlayMode::Arranger;
    for (size_t i = 0; i < owner.rows.size() && i < owner.tracks.heights().size(); i++) {
        float top = rowTop(int(i));
        float h = rowHeight(int(i));
        if (top > size.y || top + h < 0)
            continue;
        const TrackRow& row = owner.rows[i];
        if (row.kind == TrackRow::Kind::Group) {
            // A folded group shows its members' clips flattened into its row.
            if (!ctx.state().foldedGroups.count(row.group.value))
                continue;
            const TrackGroup* g = song.findGroup(row.group);
            for (const arrange::Placed& p : layout)
                if (g && std::find(g->tracks.begin(), g->tracks.end(), p.track) != g->tracks.end())
                    if (const Track* t = song.findTrack(p.track))
                        drawInstance(vg, song, *t, p.clip, top, h, true);
            continue;
        }
        if (!row.isTrack())
            continue;
        const Track* track = song.findTrack(row.track);
        if (!track)
            continue;
        // Taken over by the launcher, or about to be: a stop waiting for the launch quantize dims it already.
        LauncherStatus st = m->launcherStatus(track->id);
        bool dim = arranger && (st.overridden || st.queued == kNoSlot);
        std::vector<Crossfade> crossfades = crossfadesOn(track->id);
        overlaps.clear();
        for (const Crossfade& x : crossfades) {
            overlaps[x.first].second = x.end - x.start;
            overlaps[x.second].first = x.end - x.start;
        }
        // The clips of the track it takes notes from, as ghosts under its own: where those notes come in.
        if (const Track* from = noteSource(song, *track)) {
            ghostCovered.clear();
            for (const arrange::Placed& p : layout)
                if (p.track == row.track)
                    ghostCovered.push_back(
                        {float(time().tickToX(double(p.clip.position))), float(time().tickToX(shownEnd(p.clip)))});
            std::sort(ghostCovered.begin(), ghostCovered.end());
            for (const arrange::Placed& p : layout)
                if (p.track == from->id)
                    drawGhost(vg, song, *from, p.clip, top, h, ghostCovered);
        }
        for (const arrange::Placed& p : layout)
            if (p.track == row.track) {
                auto [subTop, subHeight] = instanceSpan(int(i), p);
                drawInstance(vg, song, *track, p.clip, subTop, subHeight, dim);
            }
        for (const Crossfade& x : crossfades)
            drawCrossfade(vg, x, top, h, dim ? kOverriddenAlpha : 1.f);
        overlaps.clear();
    }
}

void ArrangerLanes::drawInstance(NVGcontext* vg, const Song& song, const Track& track, const ArrangerClip& a, float top,
                                 float h, bool dim) {
    const theme::Palette& c = theme::colors();
    float x0 = float(time().tickToX(double(a.position)));
    float x1 = float(time().tickToX(shownEnd(a)));
    if (x1 < 0 || x0 > box.size.x)
        return;
    Rect r(x0, top + 1, std::max(2.f, x1 - x0), h - 2);
    const Clip* clip = song.findClip(a.clip);
    audioDraw::ClipState audioState;
    float gainDb = 0;
    if (clip && clip->audio) {
        audioState = audioDraw::stateOf(*ctx.module(), *clip);
        gainDb = clip->audio->gainDb;
        for (const auto& [id, db] : gainPreview)
            if (id == clip->id)
                gainDb = db;
    }
    uint32_t color = clip ? clip->shownColor(track.color) : track.color;
    float alpha = (a.muted ? kMutedAlpha : 1.f) * (dim ? kOverriddenAlpha : 1.f);
    float radius = theme::metrics::kRadiusItem;
    float strip = std::min(headerHeight(h), r.size.y);

    draw::roundedRect(vg, r, radius, theme::track(color, kBodyAlpha * alpha));
    nvgBeginPath(vg);
    if (strip < r.size.y)
        nvgRoundedRectVarying(vg, r.pos.x, r.pos.y, r.size.x, strip, radius, radius, 0, 0);
    else
        nvgRoundedRect(vg, r.pos.x, r.pos.y, r.size.x, r.size.y, radius);
    nvgFillColor(vg, theme::track(color, 0.9f * alpha));
    nvgFill(vg);

    nvgSave(vg);
    nvgIntersectScissor(vg, r.pos.x, r.pos.y, r.size.x, r.size.y);
    Rect body(r.pos.x, r.pos.y + strip, r.size.x, r.size.y - strip);
    if (clip) {
        // Loop seams: a notch and a faint line where the content starts over.
        for (Tick seam : loopSeams(*clip, a, track.type == TrackType::Drum ? &track.drumLanes : nullptr)) {
            float x = float(time().tickToX(double(seam)));
            nvgBeginPath(vg);
            nvgMoveTo(vg, x - kSeamNotch, body.pos.y);
            nvgLineTo(vg, x + kSeamNotch, body.pos.y);
            nvgLineTo(vg, x, body.pos.y + kSeamNotch);
            nvgClosePath(vg);
            nvgFillColor(vg, theme::track(color, 0.9f * alpha));
            nvgFill(vg);
            nvgBeginPath(vg);
            nvgRect(vg, x, body.pos.y, 1, body.size.y);
            nvgFillColor(vg, theme::track(color, 0.25f * alpha));
            nvgFill(vg);
        }
        if (clip->audio) {
            drawAudioBody(vg, *clip, a, body, audioState, gainDb, color, alpha);
            if (audioDraw::rendering(audioState))
                audioDraw::drawRenderBar(
                    vg, Rect(r.pos.x, r.getBottom() - theme::metrics::kStatusBar, r.size.x, theme::metrics::kStatusBar),
                    audioState, c.text0);
        }
        // Read by playheads: where they go, not the notes as written. Each timeline clip starts its playheads from
        // where it begins the clip, slower when stretched (as the engine reads it).
        const Device* readers = clip->audio ? nullptr : activePlayheads(track, clip);
        if (readers && body.size.y >= 2) {
            double t0 = std::max(double(a.position), time().xToTick(std::max(0.f, body.pos.x)));
            double t1 = std::min(double(instanceEnd(a)), time().xToTick(std::min(box.size.x, body.getRight())));
            double stretch = a.stretch > 0 ? double(a.stretch) : 1.0;
            double begin = double(normalizeOffset(*clip, a.offset)) - double(clipSpan(*clip).start);
            if (t1 > t0)
                slotDraw::drawPlayheadPaths(vg, song, track, *readers, *clip, body, float(time().tickToX(t0)),
                                            float(time().tickToX(t1)), begin + (t0 - double(a.position)) / stretch,
                                            begin + (t1 - double(a.position)) / stretch,
                                            theme::track(color, 0.22f * alpha), alpha);
        }
        // The notes it plays, in miniature.
        if (!readers)
            drawNotePreview(vg, track, *clip, a, body, color, alpha);

        // Its level when changed from the default: a line across the body, which a double-click puts back.
        if (body.size.y >= theme::metrics::kLevelLineMinBody)
            if (clip->audio && levelChanged(gainDb)) {
                float y = levelY(levelOf(gainDb), body.pos.y, body.getBottom());
                // Shaded above the line, so it reads as a level and not as one more note.
                nvgBeginPath(vg);
                nvgRect(vg, body.pos.x, body.pos.y, body.size.x, y - body.pos.y);
                nvgFillColor(vg, nvgRGBAf(0, 0, 0, 0.3f * alpha));
                nvgFill(vg);
                nvgBeginPath(vg);
                nvgMoveTo(vg, body.pos.x, y);
                nvgLineTo(vg, body.getRight(), y);
                nvgStrokeColor(vg, nvgTransRGBAf(c.text0, alpha));
                nvgStrokeWidth(vg, 1.5f);
                nvgStroke(vg);
            }

        if (body.size.y >= 8)
            slotDraw::drawPlayheadMark(vg, activePlayheads(track, clip), Vec(r.getRight() - 4, body.pos.y + 3),
                                       body.size.y - 6);

        // Name, then what makes this instance different from its clip, then the link badge.
        std::string extras;
        if (clip->audio) {
            extras = audioDraw::titleMarks(*clip, audioState, gainDb);
            if (std::string mark = regions::playingText(*clip); !mark.empty())
                extras = extras.empty() ? mark : mark + " · " + extras;
            if (ctx.state().freshAudio.count(a.id)) {
                // The big form only where it still leaves room for the name.
                std::string big = audioDraw::bigTitleMarks(*clip, audioState, gainDb, song.timeSig);
                draw::TextStyle mono{theme::fonts::mono(), theme::metrics::kTextRuler, c.onTile, NVG_ALIGN_LEFT};
                if (draw::textWidth(vg, mono, big) < r.size.x - 70)
                    extras = big;
            }
            std::string state = audioDraw::stateText(audioState);
            if (!state.empty())
                extras = state + "  " + extras;
        }
        if (a.transpose != 0)
            extras += (a.transpose > 0 ? " +" : " ") + std::to_string(a.transpose);
        if (std::fabs(a.stretch - 1.f) > 0.001f) {
            char text[16];
            snprintf(text, sizeof(text), " ×%.2g", double(a.stretch));
            extras += text;
        }
        bool linked = song.clipUses(a.clip) > 1;
        draw::TextStyle label{theme::fonts::uiStrong(), theme::metrics::kTextRuler, c.onTile,
                              NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        float cy = r.pos.y + std::min(strip, 16.f) / 2;
        float right = r.getRight() - 4;
        if (linked && r.size.x > 40) {
            right -= 10;
            drawLinkBadge(vg, right, cy, c.onTile);
            right -= 3;
        }
        // Its own devices: filled while it plays through them, hollow while it keeps them off.
        if (clip->hasOwnChain && r.size.x > 50) {
            right -= theme::metrics::kOwnMarkWidth;
            tiles::drawOwnMark(vg, right, cy, clip->usesOwnChain());
            right -= 4;
        }
        if (!extras.empty() && r.size.x > 60) {
            draw::TextStyle small = label;
            small.font = theme::fonts::mono();
            small.align = NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE;
            draw::text(vg, small, right, cy, extras);
            right -= draw::textWidth(vg, small, extras) + 4;
        }
        if (right - r.pos.x > 16)
            draw::text(vg, label, r.pos.x + 4, cy, draw::ellipsize(vg, label, clip->name, right - r.pos.x - 4));
    }
    nvgRestore(vg);

    if (selection().count(a.id))
        draw::roundedRectStroke(vg, r, radius, c.select, 1.5f);
}

void ArrangerLanes::drawGhost(NVGcontext* vg, const Song& song, const Track& source, const ArrangerClip& a, float top,
                              float h, const std::vector<std::pair<float, float>>& covered) {
    const theme::Palette& c = theme::colors();
    float x0 = float(time().tickToX(double(a.position)));
    float x1 = float(time().tickToX(shownEnd(a)));
    if (x1 < 0 || x0 > box.size.x)
        return;
    const Clip* clip = song.findClip(a.clip);
    if (!clip || clip->audio)
        return;
    Rect r(x0, top + 1.5f, std::max(2.f, x1 - x0), h - 3);
    uint32_t color = clip->shownColor(source.color);
    float muted = a.muted ? kMutedAlpha : 1.f;
    float label = std::min(headerHeight(h), r.size.y);
    std::string name = "From " + source.name + (clip->name.empty() ? "" : ": " + clip->name);
    draw::TextStyle text{theme::fonts::ui(), theme::metrics::kTextRuler, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    // Only where the row has no clip of its own (`covered`, sorted): the ghost reads as going on under them, and
    // the track's own notes stay clear.
    float from = r.pos.x;
    bool named = false;
    auto piece = [&](float p0, float p1) {
        p0 = std::max(p0, std::max(r.pos.x, -1.f));
        p1 = std::min(p1, std::min(r.getRight(), box.size.x + 1));
        if (p1 - p0 < 1)
            return;
        nvgSave(vg);
        nvgIntersectScissor(vg, p0, r.pos.y - 1, p1 - p0, r.size.y + 2);
        draw::roundedRect(vg, r, theme::metrics::kRadiusItem, theme::track(color, kGhostBodyAlpha * muted));
        nvgBeginPath(vg);
        dashedLine(vg, r.pos.x, r.pos.y, r.getRight(), r.pos.y);
        dashedLine(vg, r.getRight(), r.pos.y, r.getRight(), r.getBottom());
        dashedLine(vg, r.getRight(), r.getBottom(), r.pos.x, r.getBottom());
        dashedLine(vg, r.pos.x, r.getBottom(), r.pos.x, r.pos.y);
        nvgStrokeColor(vg, theme::track(color, kGhostBorderAlpha * muted));
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
        nvgIntersectScissor(vg, r.pos.x, r.pos.y, r.size.x, r.size.y);
        drawNotePreview(vg, source, *clip, a, Rect(r.pos.x, r.pos.y + label, r.size.x, r.size.y - label), color,
                        kGhostNoteAlpha * muted);
        // The name once, at the start of the first stretch wide enough to read it.
        if (!named && label >= 9 && p1 - p0 > 40) {
            draw::text(vg, text, p0 + 4, r.pos.y + label / 2, draw::ellipsize(vg, text, name, p1 - p0 - 8));
            named = true;
        }
        nvgRestore(vg);
    };
    for (const auto& [c0, c1] : covered) {
        if (c1 <= from)
            continue;
        if (c0 >= r.getRight())
            break;
        piece(from, c0);
        from = std::max(from, c1);
    }
    piece(from, r.getRight());
}

std::optional<ArrangementId> ArrangerLanes::ghostAt(Vec pos) {
    TesseraModule* m = ctx.module();
    int row = rowAt(pos.y);
    if (!m || row < 0 || !owner.rows[size_t(row)].isTrack() || hitTest(pos).id.valid())
        return std::nullopt;
    const Song& song = m->song();
    const Track* track = song.findTrack(owner.rows[size_t(row)].track);
    const Track* from = track ? noteSource(song, *track) : nullptr;
    if (!from)
        return std::nullopt;
    double tick = time().xToTick(pos.x);
    for (const arrange::Placed& p : shown())
        if (p.track == from->id && tick >= double(p.clip.position) && tick < shownEnd(p.clip))
            if (const Clip* clip = song.findClip(p.clip.clip); clip && !clip->audio)
                return p.clip.id;
    return std::nullopt;
}

void ArrangerLanes::drawNotePreview(NVGcontext* vg, const Track& track, const Clip& clip, const ArrangerClip& a,
                                    Rect body, uint32_t color, float alpha) {
    if (body.size.y < 6 || clip.notes.empty())
        return;
    const theme::Palette& c = theme::colors();
    int lo = 127, hi = 0;
    for (const Note& n : clip.notes) {
        lo = std::min<int>(lo, n.pitch);
        hi = std::max<int>(hi, n.pitch);
    }
    // Drum lanes keep their notes (no track transpose) and may loop on their own length.
    bool drum = track.type == TrackType::Drum;
    int trackTranspose = drum ? 0 : track.transpose;
    lo = std::max(0, lo + a.transpose + trackTranspose);
    hi = std::min(127, hi + a.transpose + trackTranspose);
    scratch.clear();
    renderInstance(clip, a, scratch, trackTranspose, 1, drum ? &track.drumLanes : nullptr);
    float pad = 2;
    float rowH = std::min(4.f, (body.size.y - 2 * pad) / float(hi - lo + 1));
    float span = rowH * float(hi - lo + 1);
    float base = body.pos.y + pad + (body.size.y - 2 * pad - span) / 2;
    NVGcolor noteColor = nvgLerpRGBA(theme::track(color), c.text0, 0.35f);
    noteColor.a = alpha;
    // Notes on one pitch less than a pixel apart are drawn as one bar: thousands of tiny rectangles would
    // make every zoom frame slow to repaint.
    noteSpans.clear();
    for (const TimedNote& n : scratch) {
        float nx0 = float(time().tickToX(double(n.start)));
        float nx1 = float(time().tickToX(double(n.end)));
        if (nx1 >= 0 && nx0 <= box.size.x)
            noteSpans.push_back({n.pitch, nx0, nx1});
    }
    mergeNoteBars(noteSpans, 1.5f, noteBars);
    nvgBeginPath(vg);
    for (const NoteBar& bar : noteBars) {
        nvgRect(vg, bar.x0, base + float(hi - bar.pitch) * rowH, bar.x1 - bar.x0 - 0.5f, std::max(1.f, rowH - 0.5f));
    }
    nvgFillColor(vg, noteColor);
    nvgFill(vg);
}

void ArrangerLanes::drawAudioBody(NVGcontext* vg, const Clip& clip, const ArrangerClip& a, Rect body,
                                  const audioDraw::ClipState& state, float gainDb, uint32_t color, float alpha) {
    const theme::Palette& c = theme::colors();
    const AudioContent& audio = *clip.audio;
    double tempo = ctx.module()->tempo() > 0 ? ctx.module()->tempo() : 120;
    double perClipTick = songTicksPerClipTick(audio, tempo);
    // The clip tick playing at song tick t: like clipTimeAt(), with Off clips at their own speed.
    auto clipTick = [&](double t, double& u) {
        u = double(a.offset) + (t - double(a.position)) / perClipTick;
        if (u < 0 || t >= double(a.position) + double(a.length) * perClipTick)
            return false;
        if (clip.loopMode == LoopMode::Loop && clip.loopEnd > clip.loopStart) {
            if (u >= double(clip.loopEnd))
                u = double(clip.loopStart) +
                    std::fmod(u - double(clip.loopStart), double(clip.loopEnd - clip.loopStart));
        } else if (u >= double(clip.length)) {
            return false;
        }
        return true;
    };
    NVGcolor wave = nvgLerpRGBA(theme::track(color), c.text0, 0.35f);
    wave.a = theme::metrics::kWaveformAlpha * alpha;
    const AudioSource* src = state.source;
    audioDraw::drawWaveform(vg, body, 0, box.size.x, state, gainDb, wave, [&](float x, audioDraw::Column& column) {
        double u0, u1;
        if (!src || !clipTick(time().xToTick(x), u0))
            return false;
        if (!clipTick(time().xToTick(x + 1), u1) || u1 < u0)
            u1 = clip.loopMode == LoopMode::Loop ? double(clip.loopEnd) : double(clip.length);
        return audioDraw::framesOfTicks(clip, state, u0, u1, column);
    });

    // Fades shade what they hide: the area over the curve.
    auto shade = [&](float xa, float xb, bool in, float curve) {
        if (xb - xa < 1)
            return;
        nvgBeginPath(vg);
        nvgMoveTo(vg, xa, body.pos.y);
        for (int i = 0; i <= 16; i++) {
            float f = float(i) / 16;
            float g = fadeShape(in ? f : 1 - f, curve, false);
            nvgLineTo(vg, xa + (xb - xa) * f, body.getBottom() - g * body.size.y);
        }
        nvgLineTo(vg, xb, body.pos.y);
        nvgClosePath(vg);
        nvgFillColor(vg, nvgTransRGBAf(c.bg0, 0.45f * alpha));
        nvgFill(vg);
    };
    float xStart = float(time().tickToX(double(a.position)));
    float xEnd = float(time().tickToX(shownEnd(a)));
    float xIn = float(time().tickToX(double(a.position) + double(a.fadeIn.length) * perClipTick));
    float xOut = float(time().tickToX(shownEnd(a) - double(a.fadeOut.length) * perClipTick));
    // Where the clip overlaps a neighbour, the crossfade takes the place of that side's fade (drawCrossfade).
    auto shared = overlaps.find(a.id);
    bool crossIn = shared != overlaps.end() && shared->second.first > 0;
    bool crossOut = shared != overlaps.end() && shared->second.second > 0;
    if (!crossIn)
        shade(xStart, xIn, true, a.fadeIn.curve);
    if (!crossOut)
        shade(xOut, xEnd, false, a.fadeOut.curve);
    // The fade handles, small and dim, at the top corners of the body, and a curve dot in the middle of each fade.
    if (body.size.y >= theme::metrics::kAudioHandleMinBody && body.size.x >= theme::metrics::kAudioHandleMinWidth) {
        float s = theme::metrics::kAudioHandle;
        NVGcolor handle = nvgTransRGBAf(c.onTile, 0.55f * alpha);
        for (int side = 0; side < 2; side++) {
            if (side == 0 ? crossIn : crossOut)
                continue;
            float x = side == 0 ? std::max(xIn, xStart + 3) : std::min(xOut, xEnd - 3);
            nvgBeginPath(vg);
            nvgRect(vg, x - s / 2, body.pos.y, s, s / 2 + 1);
            nvgFillColor(vg, handle);
            nvgFill(vg);
            float xa = side == 0 ? xStart : xOut, xb = side == 0 ? xIn : xEnd;
            const Fade& f = side == 0 ? a.fadeIn : a.fadeOut;
            if (f.length > 0 && xb - xa >= theme::metrics::kAudioHandleHit) {
                float y = body.getBottom() - fadeShape(0.5f, f.curve, false) * body.size.y;
                nvgBeginPath(vg);
                nvgCircle(vg, (xa + xb) / 2, y, s / 2);
                nvgFillColor(vg, handle);
                nvgFill(vg);
            }
        }
    }
}

void ArrangerLanes::drawCrossfade(NVGcontext* vg, const Crossfade& x, float top, float h, float alpha) {
    const arrange::Placed* first = arrange::find(shown(), x.first);
    const arrange::Placed* second = arrange::find(shown(), x.second);
    if (!first || !second)
        return;
    float xa = float(time().tickToX(x.start)), xb = float(time().tickToX(x.end));
    if (xb < 0 || xa > box.size.x || xb - xa < 1)
        return;
    const theme::Palette& c = theme::colors();
    float bodyTop = top + 1 + (h >= kMinHeightForStrip ? kHeaderStrip : headerHeight(h));
    Rect body(xa, bodyTop, xb - xa, top + h - 1 - bodyTop);
    if (body.size.y < 4)
        return;
    nvgBeginPath(vg);
    nvgRect(vg, body.pos.x, body.pos.y, body.size.x, body.size.y);
    nvgFillColor(vg, nvgTransRGBAf(c.bg0, 0.25f * alpha));
    nvgFill(vg);
    // The X: the earlier clip's gain falling, the later one's rising, each on its own curve.
    for (int side = 0; side < 2; side++) {
        float curve = side == 0 ? first->clip.fadeOut.curve : second->clip.fadeIn.curve;
        nvgBeginPath(vg);
        for (int i = 0; i <= 24; i++) {
            float f = float(i) / 24;
            float g = fadeShape(side == 0 ? 1 - f : f, curve, true);
            float px = body.pos.x + body.size.x * f, py = body.getBottom() - g * body.size.y;
            if (i == 0)
                nvgMoveTo(vg, px, py);
            else
                nvgLineTo(vg, px, py);
        }
        nvgStrokeColor(vg, nvgTransRGBAf(c.onTile, 0.8f * alpha));
        nvgStrokeWidth(vg, 1.2f);
        nvgStroke(vg);
    }
    if (body.size.y < theme::metrics::kAudioHandleMinBody)
        return;
    float s = theme::metrics::kAudioHandle;
    float cx = body.getCenter().x;
    // The handle on top: a small diamond, so it reads as different from the square fade handles.
    nvgBeginPath(vg);
    nvgMoveTo(vg, cx, body.pos.y);
    nvgLineTo(vg, cx + s / 2, body.pos.y + s / 2);
    nvgLineTo(vg, cx, body.pos.y + s);
    nvgLineTo(vg, cx - s / 2, body.pos.y + s / 2);
    nvgClosePath(vg);
    nvgFillColor(vg, nvgTransRGBAf(c.onTile, 0.85f * alpha));
    nvgFill(vg);
    if (xb - xa >= theme::metrics::kAudioHandleHit) {
        nvgBeginPath(vg);
        nvgCircle(vg, cx, body.getCenter().y, s / 2);
        nvgFillColor(vg, nvgTransRGBAf(c.onTile, 0.85f * alpha));
        nvgFill(vg);
    }
}

void ArrangerLanes::drawView(const DrawArgs& args) {
    nvgBeginPath(args.vg);
    nvgRect(args.vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(args.vg, theme::colors().bg0);
    nvgFill(args.vg);
}

void ArrangerLanes::drawRecording(NVGcontext* vg) {
    TesseraModule* m = ctx.module();
    const theme::Palette& c = theme::colors();
    double now = m->playheadTicks();
    drawTakes(vg, now);
    // Audio being recorded: a red box growing from where the take started, with its waveform.
    for (const TesseraModule::LiveTake& take : m->liveTakes()) {
        int row = rowOf(take.track);
        if (row < 0 || take.lengthTicks <= 0)
            continue;
        float x0 = float(time().tickToX(take.startTick));
        float x1 = float(time().tickToX(take.startTick + take.lengthTicks));
        Rect r(x0, rowTop(row) + 1, std::max(1.f, x1 - x0), rowHeight(row) - 2);
        draw::roundedRect(vg, r, theme::metrics::kRadiusItem, nvgTransRGBAf(c.record, 0.25f));
        if (!take.peaks.empty()) {
            float mid = r.getCenter().y, half = r.size.y / 2 - 2;
            float step = r.size.x / float(take.peaks.size());
            nvgBeginPath(vg);
            for (size_t i = 0; i < take.peaks.size(); i++) {
                float h = std::min(1.f, take.peaks[i]) * half;
                nvgRect(vg, r.pos.x + float(i) * step, mid - h, std::max(1.f, step), 2 * h);
            }
            nvgFillColor(vg, nvgTransRGBAf(c.record, 0.8f));
            nvgFill(vg);
        }
        draw::roundedRectStroke(vg, r, theme::metrics::kRadiusItem, c.record, 1);
    }
    if (!m->recordingArrangement())
        return;
    for (const auto& [track, segment] : m->capture().active()) {
        int row = rowOf(TrackId(track));
        if (row < 0 || now <= segment.start)
            continue;
        float x0 = float(time().tickToX(segment.start));
        float x1 = float(time().tickToX(now));
        Rect r(x0, rowTop(row) + 1, x1 - x0, rowHeight(row) - 2);
        draw::roundedRect(vg, r, theme::metrics::kRadiusItem, nvgTransRGBAf(c.record, 0.25f));
        draw::roundedRectStroke(vg, r, theme::metrics::kRadiusItem, c.record, 1);
    }
}

void ArrangerLanes::drawTakes(NVGcontext* vg, double now) {
    TesseraModule* m = ctx.module();
    const theme::Palette& c = theme::colors();
    double playTick = m->playTicks();
    for (const Recorder::Session& take : m->takes().sessions()) {
        if (take.target != Recorder::Target::Arranger)
            continue;
        int row = rowOf(take.track);
        double start = take.passFrom; // where this pass began; the clip it makes starts there too
        if (row < 0 || now <= start)
            continue;
        float top = rowTop(row) + 1, h = rowHeight(row) - 2;
        float x0 = float(time().tickToX(start));
        float x1 = float(time().tickToX(now));
        Rect r(x0, top, x1 - x0, h);
        draw::roundedRect(vg, r, theme::metrics::kRadiusItem, nvgTransRGBAf(c.record, 0.25f));
        draw::roundedRectStroke(vg, r, theme::metrics::kRadiusItem, c.record, 1);

        // The notes so far, spread over the lane by pitch.
        int low = 127, high = 0;
        auto widen = [&](int p) {
            low = std::min(low, p);
            high = std::max(high, p);
        };
        for (const TakeNote& n : take.done)
            widen(n.pitch);
        for (const auto& [pitch, open] : take.open)
            widen(pitch);
        if (low > high)
            continue;
        float span = float(std::max(12, high - low + 1));
        auto mark = [&](Tick from, Tick length, int pitch) {
            float y = top + 3 + (h - 6) * (1.f - float(pitch - low + 1) / span);
            float a = float(time().tickToX(double(from)));
            float b = float(time().tickToX(double(from + length)));
            nvgBeginPath(vg);
            nvgRect(vg, a, y, std::max(1.f, b - a), 2);
            nvgFillColor(vg, c.text0);
            nvgFill(vg);
        };
        for (const TakeNote& n : take.done)
            mark(n.start, n.length, n.pitch);
        for (const auto& [pitch, open] : take.open)
            mark(open.start, Recorder::openLength(open, playTick), pitch);
    }
}

void ArrangerLanes::drawLevelHover(NVGcontext* vg, const arrange::Placed& p, float x0, float x1, float top, float h,
                                   bool onLine) {
    const Clip* clip = ctx.module()->song().findClip(p.clip.clip);
    float bodyTop = top + 1 + headerHeight(h), bodyBottom = top + h - 1;
    if (!clip || !clip->audio || bodyBottom - bodyTop < theme::metrics::kLevelLineMinBody ||
        (ctx.state().tool != Tool::Pointer && ctx.state().tool != Tool::Draw))
        return;
    float gainDb = clip->audio->gainDb;
    const theme::Palette& c = theme::colors();
    float y = levelY(levelOf(gainDb), bodyTop, bodyBottom);
    nvgBeginPath(vg);
    nvgMoveTo(vg, x0, y);
    nvgLineTo(vg, x1, y);
    // Faint on the hovered tile, so the line can be found at its default too; bold under the mouse.
    nvgStrokeColor(vg, onLine ? c.text0 : nvgTransRGBAf(c.text0, 0.45f));
    nvgStrokeWidth(vg, onLine ? 2.5f : 1);
    nvgStroke(vg);
    if (!onLine)
        return;
    std::string text = "Gain " + audioDraw::dbText(gainDb) +
                       (levelChanged(gainDb) ? " \u00b7 double-click for 0 dB" : " \u00b7 drag to change");
    draw::TextStyle style{theme::fonts::ui(), theme::metrics::kTextRuler, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float w = draw::textWidth(vg, style, text) + 10;
    float lx = std::clamp(localMouse().x - w / 2, std::max(0.f, x0), std::max(0.f, box.size.x - w));
    // Above the line, or below it when it runs along the top of the body.
    float ly = y - 9 - 7 >= bodyTop ? y - 9 : y + 9;
    Rect pill(lx, ly - 7, w, 14);
    draw::roundedRect(vg, pill, 3, c.bg2);
    draw::roundedRectStroke(vg, pill, 3, c.line1, 1);
    draw::text(vg, style, lx + 5, ly, text);
}

void ArrangerLanes::drawSelectedLevels(NVGcontext* vg) {
    if (ctx.state().tool != Tool::Pointer && ctx.state().tool != Tool::Draw)
        return;
    const Song& song = ctx.module()->song();
    const theme::Palette& c = theme::colors();
    draw::TextStyle style{theme::fonts::ui(), theme::metrics::kTextRuler, c.text0, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    for (auto id : selection()) {
        const arrange::Placed* p = arrange::find(shown(), id);
        const Clip* clip = p ? song.findClip(p->clip.clip) : nullptr;
        int row = p ? rowOf(p->track) : -1;
        if (!clip || !clip->audio || row < 0)
            continue;
        float x0 = float(time().tickToX(double(p->clip.position)));
        float x1 = float(time().tickToX(double(instanceEnd(p->clip))));
        if (x1 < 0 || x0 > box.size.x)
            continue;
        auto [top, h] = instanceSpan(row, *p);
        float bodyTop = top + 1 + headerHeight(h), bodyBottom = top + h - 1;
        if (bodyBottom - bodyTop < theme::metrics::kLevelLineMinBody)
            continue;
        float gainDb = clip->audio->gainDb;
        float y = levelY(levelOf(gainDb), bodyTop, bodyBottom);
        // A changed level already draws its line with the clip.
        if (!levelChanged(gainDb)) {
            nvgBeginPath(vg);
            nvgMoveTo(vg, x0, y);
            nvgLineTo(vg, x1, y);
            nvgStrokeColor(vg, nvgTransRGBAf(c.text0, 0.45f));
            nvgStrokeWidth(vg, 1);
            nvgStroke(vg);
        }
        // A small tab at the visible right end reads the gain, when the clip is wide enough to hold it.
        std::string text = levelChanged(gainDb) ? audioDraw::dbText(gainDb) : "0 dB";
        float w = draw::textWidth(vg, style, text) + 8;
        float right = std::min(x1, box.size.x) - kGainTabInset;
        if (right - std::max(x0, 0.f) < w + 24)
            continue;
        float ty = gainTabY(y, bodyTop);
        Rect tab(right - w, ty - 6, w, 12);
        draw::roundedRect(vg, tab, 3, c.bg2);
        draw::roundedRectStroke(vg, tab, 3, c.line1, 1);
        draw::text(vg, style, tab.getCenter().x, ty, text);
    }
}

void ArrangerLanes::drawForeground(const DrawArgs& args) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgSave(vg);
    nvgScissor(vg, 0, 0, box.size.x, box.size.y);

    // The loop region, faintly, so it reads across all lanes.
    if (owner.source.loopOn()) {
        float x0 = float(time().tickToX(double(owner.source.loopStart())));
        float x1 = float(time().tickToX(double(owner.source.loopEnd())));
        nvgBeginPath(vg);
        nvgRect(vg, x0, 0, x1 - x0, box.size.y);
        nvgFillColor(vg, nvgTransRGBAf(c.accent, 0.04f));
        nvgFill(vg);
    }

    drawSelectedLevels(vg);

    // Hover: a light outline on the clip a click would grab.
    if (hover.id.valid() && !ctx.dragging) {
        if (const arrange::Placed* p = arrange::find(shown(), hover.id)) {
            int row = rowOf(p->track);
            if (row >= 0) {
                float x0 = float(time().tickToX(double(p->clip.position)));
                float x1 = float(time().tickToX(double(instanceEnd(p->clip))));
                auto [top, h] = instanceSpan(row, *p);
                draw::roundedRectStroke(vg, Rect(x0, top + 1, x1 - x0, h - 2), theme::metrics::kRadiusItem,
                                        nvgTransRGBAf(c.text0, 0.35f), 1);
                drawLevelHover(vg, *p, x0, x1, top, h, hover.part == Part::Level);
                // The Slice tool shows where a click would cut, snapped as the click is (Trello, 13 Oct).
                if (ctx.state().tool == Tool::Slice) {
                    bool free = Modifiers::fromGlfw(APP->window->getMods()).alt;
                    Tick at = snapTick(time().xToTick(localMouse().x), free, {});
                    if (at > p->clip.position && at < instanceEnd(p->clip)) {
                        float x = std::round(float(time().tickToX(double(at)))) + 0.5f;
                        nvgBeginPath(vg);
                        nvgMoveTo(vg, x, top + 1);
                        nvgLineTo(vg, x, top + h - 1);
                        nvgStrokeColor(vg, c.text0);
                        nvgStrokeWidth(vg, 1.5f);
                        nvgStroke(vg);
                    }
                }
            }
        }
    }

    drawLanes(vg);
    drawRange(vg);
    drawRecording(vg);

    if (shown().empty()) {
        draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextUi, c.text2, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        // Only in the empty space below the tracks, never over them.
        float contentBottom = float(owner.tracks.contentHeight() - owner.tracks.scroll());
        if (contentBottom + 30 < box.size.y)
            draw::text(vg, hint, box.size.x / 2, contentBottom + 20,
                       "Drag a clip here from the launcher, or draw one with D.");
    }

    double p = playhead();
    if (std::isfinite(p)) {
        float x = float(time().tickToX(p));
        if (x < 0)
            timeline::drawOffscreenArrow(vg, false, box.size.x, box.size.y / 2);
        else if (x > box.size.x)
            timeline::drawOffscreenArrow(vg, true, box.size.x, box.size.y / 2);
        else
            timeline::drawPlayhead(vg, x, box.size.y);
    }
    nvgRestore(vg);
}

} // namespace tessera
