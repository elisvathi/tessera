#include "EditorState.hpp"

#include "../model/Json.hpp"

#include <algorithm>

namespace tessera {

using namespace json;

namespace {

/// A snap setting as saved with the editor.
json_t* snapToJson(const SnapSetting& snap) {
    json_t* j = json_object();
    setBool(j, "enabled", snap.enabled);
    setBool(j, "adaptive", snap.adaptive);
    setInt(j, "division", int(snap.division));
    setInt(j, "feel", int(snap.feel));
    setInt(j, "tuplet", snap.tuplet);
    setBool(j, "events", snap.events);
    return j;
}

/// A saved snap setting, keeping `s` where something is missing or out of range.
SnapSetting snapFromJson(const json_t* j, SnapSetting s) {
    s.enabled = getBool(j, "enabled", s.enabled);
    s.adaptive = getBool(j, "adaptive", s.adaptive);
    s.division =
        GridDivision(std::clamp<int64_t>(getInt(j, "division", int(s.division)), 0, int(GridDivision::SixtyFourth)));
    s.feel = GridFeel(std::clamp<int64_t>(getInt(j, "feel", int(s.feel)), 0, int(GridFeel::Tuplet)));
    int tuplet = int(std::clamp<int64_t>(getInt(j, "tuplet", s.tuplet), kMinTuplet, kMaxTuplet));
    if (validTuplet(tuplet))
        s.tuplet = tuplet;
    s.events = getBool(j, "events", s.events);
    return s;
}

json_t* pair(double a, double b) { return json_pack("[ff]", a, b); }

const char* const kPaneNames[] = {"top", "detail", "mixer"};
const char* const kGhostNames[] = {"none", "track", "allTracks", "otherClips"};
const char* const kNoteLaneNames[] = {"velocity", "release", "chance",   "velocitySpread", "repeats", "micro",
                                      "pitch",    "timbre",  "pressure", "curve1",         "curve2",  "curve3",
                                      "curve4",   "curve5",  "curve6",   "curve7",         "curve8"};
const char* const kFollowNames[] = {"off", "page", "continuous"};
const char* const kToolNames[] = {"pointer", "draw", "paint", "erase", "slice", "mute", "velocity"};

template <typename E, size_t N>
E fromName(const json_t* j, const char* const (&names)[N], E fallback) {
    std::string s = asString(j, "");
    for (size_t i = 0; i < N; i++)
        if (s == names[i])
            return E(i);
    return fallback;
}

/// Writes where the views are and the sizes and folds of the rows into `j`.
void viewsToJson(const EditorState& s, json_t* j) {
    setNumber(j, "topFraction", s.topFraction);
    setBool(j, "inspector", s.inspectorOpen);
    json_t* sections = json_object();
    for (const auto& [name, isOpen] : s.inspector.sections)
        json_object_set_new(sections, name.c_str(), json_boolean(isOpen));
    set(j, "inspectorSections", sections);
    setString(j, "focus", kPaneNames[int(s.focus)]);
    if (s.maximized)
        setString(j, "maximized", kPaneNames[int(*s.maximized)]);
    setBool(j, "clipsWide", s.clipsWide);
    set(j, "arranger", pair(s.arranger.left, s.arranger.pxPerTick));
    set(j, "detail", pair(s.detail.left, s.detail.pxPerTick));
    set(j, "pitch", pair(s.pitch.top, s.pitch.rowHeight));
    setNumber(j, "pitchViewHeight", s.pitchViewHeight);
    setNumber(j, "trackScroll", s.trackScroll);
    json_t* views = json_array();
    for (const auto& [id, v] : s.clipViews)
        json_array_append_new(views, json_pack("[Ifffffsb]", static_cast<json_int_t>(id), v.time.left, v.time.pxPerTick,
                                               v.pitch.top, v.pitch.rowHeight, v.pitchHeight,
                                               kNoteLaneNames[int(v.lane)], int(v.automation)));
    set(j, "clipViews", views);
    json_t* heights = json_array();
    for (const auto& [id, h] : s.trackHeights)
        json_array_append_new(heights, json_pack("[If]", static_cast<json_int_t>(id), h));
    set(j, "trackHeights", heights);
    json_t* lanes = json_array();
    for (const auto& [id, h] : s.laneHeights)
        json_array_append_new(lanes, json_pack("[If]", static_cast<json_int_t>(id), h));
    set(j, "laneHeights", lanes);
    json_t* rows = json_array();
    for (const auto& [curve, r] : s.noteCurveRows)
        json_array_append_new(rows, json_pack("[Iif]", static_cast<json_int_t>(curve.first), curve.second, double(r)));
    set(j, "noteCurveRows", rows);
    json_t* folded = json_array();
    for (uint64_t id : s.foldedGroups)
        json_array_append_new(folded, json_integer(static_cast<json_int_t>(id)));
    set(j, "foldedGroups", folded);
    json_t* open = json_array();
    for (uint64_t id : s.openAutomation)
        json_array_append_new(open, json_integer(static_cast<json_int_t>(id)));
    set(j, "openAutomation", open);
    json_t* devices = json_array();
    for (uint64_t id : s.foldedDevices)
        json_array_append_new(devices, json_integer(static_cast<json_int_t>(id)));
    set(j, "foldedDevices", devices);
    json_t* mix = json_array();
    for (const auto& [track, part] : s.openMix)
        json_array_append_new(mix, json_pack("[II]", static_cast<json_int_t>(track), static_cast<json_int_t>(part)));
    set(j, "openMix", mix);
    json_t* mods = json_array();
    for (const auto& [id, isOpen] : s.deviceModsOpen)
        json_array_append_new(mods, json_pack("[Ib]", static_cast<json_int_t>(id), isOpen));
    set(j, "deviceModsOpen", mods);
}

/// Reads what viewsToJson wrote; keys that aren't in `j` keep what `s` has. Older patches held these per editor.
void viewsFromJson(const json_t* j, EditorState& s) {
    auto readPair = [&](const char* key, double& a, double& b) {
        const json_t* p = get(j, key);
        a = numberAt(p, 0, a);
        b = numberAt(p, 1, b);
    };
    s.topFraction = std::clamp(getFloat(j, "topFraction", s.topFraction), 0.f, 1.f);
    s.inspectorOpen = getBool(j, "inspector", s.inspectorOpen);
    const char* section;
    json_t* isOpen;
    json_object_foreach(const_cast<json_t*>(get(j, "inspectorSections")), section, isOpen) {
        s.inspector.setSection(section, json_is_true(isOpen));
    }
    s.focus = fromName(get(j, "focus"), kPaneNames, s.focus);
    if (json_is_string(get(j, "maximized")))
        s.maximized = fromName(get(j, "maximized"), kPaneNames, Pane::Detail);
    s.clipsWide = getBool(j, "clipsWide", s.clipsWide);
    // The mixer used to be a pane of its own, under the notes; it now shares the notes' pane.
    if (getBool(j, "mixerMax", false) || s.maximized == Pane::Mixer)
        s.maximized = Pane::Detail;
    if (s.focus == Pane::Mixer)
        s.focus = Pane::Detail;
    readPair("arranger", s.arranger.left, s.arranger.pxPerTick);
    readPair("detail", s.detail.left, s.detail.pxPerTick);
    readPair("pitch", s.pitch.top, s.pitch.rowHeight);
    s.pitchViewHeight = getNumber(j, "pitchViewHeight", s.pitchViewHeight);
    s.trackScroll = getNumber(j, "trackScroll", s.trackScroll);
    forEach(get(j, "clipViews"), [&](const json_t* p) {
        ClipView v;
        v.time = {numberAt(p, 1, 0), numberAt(p, 2, 0)};
        v.pitch = {numberAt(p, 3, 0), numberAt(p, 4, 0)};
        v.pitchHeight = numberAt(p, 5, 0);
        v.lane = fromName(json_array_get(p, 6), kNoteLaneNames, NoteLane::Velocity);
        v.automation = json_is_true(json_array_get(p, 7));
        int64_t id = intAt(p, 0, 0);
        if (id > 0 && v.time.pxPerTick > 0 && v.pitch.rowHeight > 0)
            s.rememberClipView(ClipId(uint64_t(id)), v);
    });
    forEach(get(j, "trackHeights"), [&](const json_t* p) {
        int64_t id = intAt(p, 0, 0);
        if (id > 0)
            s.trackHeights[uint64_t(id)] = numberAt(p, 1, EditorState::kDefaultTrackHeight);
    });
    forEach(get(j, "laneHeights"), [&](const json_t* p) {
        int64_t id = intAt(p, 0, 0);
        if (id > 0)
            s.laneHeights[uint64_t(id)] = numberAt(p, 1, EditorState::kDefaultLaneHeight);
    });
    forEach(get(j, "noteCurveRows"), [&](const json_t* p) {
        int64_t id = intAt(p, 0, 0), curve = intAt(p, 1, -1);
        if (id > 0 && curve >= 0 && curve <= int(expr::Curve::Note8))
            s.setCurveRows(TrackId(uint64_t(id)), expr::Curve(curve), float(numberAt(p, 2, EditorState::kCurveRows)));
    });
    forEach(get(j, "foldedGroups"), [&](const json_t* g) {
        if (asInt(g, 0) > 0)
            s.foldedGroups.insert(uint64_t(asInt(g, 0)));
    });
    forEach(get(j, "openAutomation"), [&](const json_t* t) {
        if (asInt(t, 0) > 0)
            s.openAutomation.insert(uint64_t(asInt(t, 0)));
    });
    forEach(get(j, "foldedDevices"), [&](const json_t* d) {
        if (asInt(d, 0) > 0)
            s.foldedDevices.insert(uint64_t(asInt(d, 0)));
    });
    forEach(get(j, "openMix"), [&](const json_t* p) {
        int64_t track = intAt(p, 0, 0), part = intAt(p, 1, -1);
        if (track > 0 && part >= 0)
            s.openMix.insert({uint64_t(track), uint64_t(part)});
    });
    forEach(get(j, "deviceModsOpen"), [&](const json_t* p) {
        int64_t id = intAt(p, 0, 0);
        if (id > 0)
            s.deviceModsOpen[uint64_t(id)] = json_is_true(json_array_get(p, 1));
    });
}

json_t* viewToJson(const ViewState& v) {
    json_t* j = json_object();
    setNumber(j, "headerWidth", v.headerWidth);
    set(j, "launcherScroll", pair(v.launcherScrollX, v.launcherScrollY));
    setNumber(j, "launcherPanelWidth", v.launcherPanelWidth);
    setNumber(j, "mixerHeight", v.mixerHeight);
    setNumber(j, "lowerLaneHeight", v.lowerLaneHeight);
    setNumber(j, "curveHeight", v.curveHeight);
    setNumber(j, "hitCurveHeight", v.hitCurveHeight);
    return j;
}

ViewState viewFromJson(const json_t* j, ViewState v = ViewState()) {
    if (!json_is_object(j))
        return v;
    v.headerWidth = std::clamp(getFloat(j, "headerWidth", v.headerWidth), 100.f, 400.f);
    // Patches from before the drum editor became the piano roll saved the same choice as "drumSteps".
    v.mixerHeight = std::clamp(getFloat(j, "mixerHeight", v.mixerHeight), 40.f, 4000.f);
    v.launcherPanelWidth = std::clamp(getFloat(j, "launcherPanelWidth", v.launcherPanelWidth), 40.f, 4000.f);
    v.launcherScrollX = std::max(0.0, numberAt(get(j, "launcherScroll"), 0, 0));
    v.launcherScrollY = std::max(0.0, numberAt(get(j, "launcherScroll"), 1, 0));
    v.lowerLaneHeight = std::clamp(getNumber(j, "lowerLaneHeight", 0), 0.0, 4000.0);
    v.curveHeight = std::clamp(getNumber(j, "curveHeight", 0), 0.0, 4000.0);
    v.hitCurveHeight = std::clamp(getNumber(j, "hitCurveHeight", 0), 0.0, 4000.0);
    return v;
}

} // namespace

json_t* EditorState::toJson() const {
    json_t* j = json_object();
    setInt(j, "selectedTrack", static_cast<json_int_t>(selectedTrack.value));
    setInt(j, "selectedClip", static_cast<json_int_t>(selectedClip.value));
    setString(j, "follow", kFollowNames[int(follow)]);
    setNumber(j, "uiScale", uiScale);
    setInt(j, "panelHp", panelHp);
    setString(j, "tool", kToolNames[int(tool)]);
    set(j, "snap", snapToJson(snap));
    set(j, "songSnap", snapToJson(songSnap));
    setInt(j, "lastLength", lastLength);
    setNumber(j, "lastVelocity", lastVelocity);
    setInt(j, "lastChannel", lastChannel);
    setBool(j, "audition", audition);
    setBool(j, "noteBadges", noteBadges);
    setBool(j, "showSwing", showSwing);
    setBool(j, "stackClips", stackClips);
    set(j, "export", exportOptions.toJson());
    setString(j, "ghosts", kGhostNames[int(ghosts)]);
    setInt(j, "ghostTrack", static_cast<json_int_t>(ghostTrack.value));
    setBool(j, "transformBox", transformBox);
    setBool(j, "scaleHighlight", scaleHighlight);
    setBool(j, "scaleSnap", scaleSnap);
    setBool(j, "scaleFold", scaleFold);
    setBool(j, "keyMovesNotes", keyMovesNotes);
    setBool(j, "ripple", ripple);
    setBool(j, "automationFollowsClips", automationFollowsClips);
    json_t* chordJ = json_object();
    setInt(chordJ, "shape", int(chord.shape));
    setInt(chordJ, "inversion", chord.inversion);
    setInt(chordJ, "voicing", int(chord.voicing));
    set(j, "chord", chordJ);
    setBool(j, "deviceStrip", deviceStrip);
    setBool(j, "drumLanes", drumLanes);
    setBool(j, "mixerOpen", mixerOpen);
    setInt(j, "lowerLane", static_cast<json_int_t>(lowerLane));
    setString(j, "noteLane", kNoteLaneNames[int(noteLane)]);
    viewsToJson(*this, j);
    set(j, "overlay", viewToJson(overlay));
    set(j, "panel", viewToJson(panel));
    return j;
}

EditorState EditorState::fromJson(const json_t* j) {
    EditorState s;
    if (!json_is_object(j))
        return s;
    s.selectedTrack = TrackId(uint64_t(std::max<int64_t>(0, getInt(j, "selectedTrack", 0))));
    s.selectedClip = ClipId(uint64_t(std::max<int64_t>(0, getInt(j, "selectedClip", 0))));
    // Older patches kept what is open per surface. The full editor's choice wins, and devices open in either stay open.
    const json_t* oldOverlay = get(j, "overlay");
    const json_t* oldPanel = get(j, "panel");
    s.deviceStrip = getBool(
        j, "deviceStrip", getBool(oldOverlay, "deviceStrip", s.deviceStrip) || getBool(oldPanel, "deviceStrip", false));
    s.drumLanes = getBool(j, "drumLanes", getBool(oldOverlay, "drumLanes", s.drumLanes));
    bool oldMixer = getBool(oldOverlay, "mixerOpen", s.mixerOpen) || getBool(oldOverlay, "mixerMax", false) ||
                    getString(oldOverlay, "maximized", "") == kPaneNames[int(Pane::Mixer)];
    s.mixerOpen = getBool(j, "mixerOpen", oldMixer);
    s.lowerLane = uint64_t(std::max<int64_t>(0, getInt(j, "lowerLane", getInt(oldOverlay, "lowerLane", 0))));
    s.noteLane =
        fromName(get(j, "noteLane") ? get(j, "noteLane") : get(oldOverlay, "noteLane"), kNoteLaneNames, s.noteLane);
    if (s.noteLane == NoteLane::VelocitySpread)
        s.noteLane = NoteLane::Velocity; // varying each play is no longer edited in the editor
    s.follow = fromName(get(j, "follow"), kFollowNames, s.follow);
    s.uiScale = std::clamp(getFloat(j, "uiScale", s.uiScale), 0.f, 2.f);
    s.panelHp = int(std::clamp<int64_t>(getInt(j, "panelHp", s.panelHp), kPanelMinHp, kPanelMaxHp));
    s.tool = fromName(get(j, "tool"), kToolNames, s.tool);
    if (const json_t* snapJ = get(j, "snap"))
        s.snap = snapFromJson(snapJ, s.snap);
    if (const json_t* snapJ = get(j, "songSnap"))
        s.songSnap = snapFromJson(snapJ, s.songSnap);
    s.lastLength = std::max<int64_t>(1, getInt(j, "lastLength", s.lastLength));
    s.lastVelocity = std::clamp(getFloat(j, "lastVelocity", s.lastVelocity), 0.f, 1.f);
    s.lastChannel = uint8_t(std::clamp<int64_t>(getInt(j, "lastChannel", s.lastChannel), 1, kMaxNoteChannel));
    s.audition = getBool(j, "audition", s.audition);
    s.noteBadges = getBool(j, "noteBadges", s.noteBadges);
    s.showSwing = getBool(j, "showSwing", s.showSwing);
    s.stackClips = getBool(j, "stackClips", s.stackClips);
    s.exportOptions = render::Options::fromJson(get(j, "export"));
    s.ghosts = fromName(get(j, "ghosts"), kGhostNames, s.ghosts);
    s.ghostTrack = TrackId(uint64_t(std::max<int64_t>(0, getInt(j, "ghostTrack", 0))));
    s.transformBox = getBool(j, "transformBox", s.transformBox);
    s.scaleHighlight = getBool(j, "scaleHighlight", s.scaleHighlight);
    s.scaleSnap = getBool(j, "scaleSnap", s.scaleSnap);
    s.scaleFold = getBool(j, "scaleFold", s.scaleFold);
    s.keyMovesNotes = getBool(j, "keyMovesNotes", s.keyMovesNotes);
    s.ripple = getBool(j, "ripple", s.ripple);
    s.automationFollowsClips = getBool(j, "automationFollowsClips", s.automationFollowsClips);
    if (const json_t* chordJ = get(j, "chord")) {
        s.chord.shape = ChordShape(std::clamp<int64_t>(getInt(chordJ, "shape", 0), 0, int(ChordShape::Octave)));
        s.chord.inversion = int(std::clamp<int64_t>(getInt(chordJ, "inversion", 0), 0, 4));
        s.chord.voicing = ChordVoicing(std::clamp<int64_t>(getInt(chordJ, "voicing", 0), 0, int(ChordVoicing::Drop2)));
    }
    // Milestone 3 saved one flat view; that was the overlay.
    viewsFromJson(get(j, "overlay"), s);
    viewsFromJson(j, s);
    s.overlay = viewFromJson(json_is_object(get(j, "overlay")) ? get(j, "overlay") : j);
    s.panel = viewFromJson(get(j, "panel"), ViewState::compact());
    // 150 was the default before the grid and key icons joined the corner: a patch that kept it gets the new one,
    // so the icons show. A width the user dragged to stays.
    if (s.panel.headerWidth == 150)
        s.panel.headerWidth = ViewState::compact().headerWidth;
    return s;
}

void ViewState::forgetSong() {
    launcherScrollX = 0;
    launcherScrollY = 0;
}

void EditorState::closeCurveIfTrackChanged() {
    if (lowerLane != kCurveLane || !curveOpenedOn.valid() || curveOpenedOn == selectedTrack)
        return;
    lowerLane = 0;
    curveModulator = 0;
    curveOpenedOn = TrackId();
}

void EditorState::restoreLayout(const ViewLayout& l) {
    focus = l.focus;
    maximized = l.maximized;
    clipsWide = l.clipsWide;
    mixerOpen = l.mixerOpen;
    deviceStrip = l.deviceStrip;
    stripOpenedFor = l.stripOpenedFor;
    songTarget = l.songTarget;
}

void EditorState::rememberClipView(ClipId clip, const ClipView& view) {
    clipViews[clip.value] = view;
    // Deleted clips leave theirs behind; the oldest IDs go first.
    if (clipViews.size() > kMaxClipViews)
        clipViews.erase(clipViews.begin()->first == clip.value ? std::next(clipViews.begin()) : clipViews.begin());
}

float EditorState::curveRowsOf(TrackId track, expr::Curve curve) const {
    auto it = noteCurveRows.find({track.value, int(curve)});
    return it == noteCurveRows.end() ? EditorState::kCurveRows : it->second;
}

void EditorState::setCurveRows(TrackId track, expr::Curve curve, float rows) {
    noteCurveRows[{track.value, int(curve)}] = std::clamp(rows, kMinCurveRows, kMaxCurveRows);
}

void EditorState::toggleRowHeights() {
    if (!hasRowHeights()) {
        trackHeights = std::move(rowsBefore.trackHeights);
        laneHeights = std::move(rowsBefore.laneHeights);
        rowsBefore.trackHeights.clear();
        rowsBefore.laneHeights.clear();
        return;
    }
    rowsBefore.trackHeights = std::move(trackHeights);
    rowsBefore.laneHeights = std::move(laneHeights);
    trackHeights.clear();
    laneHeights.clear();
}

void EditorState::toggleOpenTracks() {
    if (!hasOpenTracks()) {
        openMix = std::move(rowsBefore.openMix);
        openAutomation = std::move(rowsBefore.openAutomation);
        rowsBefore.openMix.clear();
        rowsBefore.openAutomation.clear();
        return;
    }
    rowsBefore.openMix = std::move(openMix);
    rowsBefore.openAutomation = std::move(openAutomation);
    openMix.clear();
    openAutomation.clear();
}

void EditorState::forgetSong() {
    rowsBefore = RowsBefore{};
    arranger = detail = curveTime = TimeAxis::State{0, 0};
    pitch = PitchAxis::State{0, 0};
    trackScroll = pitchViewHeight = 0;
    curveTimeFor = 0;
    trackHeights.clear();
    laneHeights.clear();
    noteCurveRows.clear();
    foldedGroups.clear();
    foldedInputs.clear();
    foldedMixerGroups.clear();
    openAutomation.clear();
    openMix.clear();
    lowerLane = 0;
    curveModulator = 0;
    curveOpenedOn = TrackId();
    openModulator = selectedDevice = stripOpenedFor = selectedPlayhead = 0;
    songModsOpen = trackModsOpen = false;
    songModsOpenNarrow = trackModsOpenNarrow = false;
    deviceModsOpen.clear();
    foldedDevices.clear();
    stripDevices.clear();
    stripModulators.clear();
    stripSections.clear();
    selectedTrack = TrackId();
    selectedClip = ClipId();
    selectedTracks.clear();
    layered.clear();
    if (ghosts == GhostSource::Track)
        ghosts = GhostSource::None;
    ghostTrack = TrackId();
    keyPreview = KeyPreview();
    selection = NoteSelection();
    clipSelection.clear();
    autoSelection = AutoSelection();
    armedShape.reset();
    liveShape.reset();
    songTarget = SongTarget::Tracks;
    slotCursor = SlotCursor();
    revealSpan.reset();
    clipViews.clear();
    viewBack = {};
    clipLaneFocus = false;
    noteCurve = NoteCurvePick{};
    canvasPart = curveEdits::Part();
    range = ArrangerRange();
    stepInput = false;
    stepCursor = 0;
    overlay.forgetSong();
    panel.forgetSong();
}

} // namespace tessera
