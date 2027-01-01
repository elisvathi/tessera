#include "doctest.h"

#include "../src/model/DeviceTypes.hpp"
#include "../src/ui/interaction/Search.hpp"

#include "../src/model/Json.hpp"
#include "../src/ui/EditorState.hpp"
#include "../src/ui/interaction/Detent.hpp"
#include "../src/ui/interaction/NoteBars.hpp"
#include "../src/ui/interaction/PointReach.hpp"
#include "../src/ui/interaction/ShortcutSheet.hpp"
#include "../src/ui/interaction/Shortcuts.hpp"

#include <GLFW/glfw3.h>

#include <cmath>
#include <set>

using namespace tessera;

TEST_CASE("what is open is one state for both editors and survives a save") {
    EditorState s;
    s.deviceStrip = false;
    s.lowerLane = 42;
    s.mixerOpen = true;
    json::Ref saved(s.toJson());
    EditorState back = EditorState::fromJson(saved.get());
    CHECK_FALSE(back.deviceStrip);
    CHECK(back.lowerLane == 42);
    CHECK(back.mixerOpen);
}

TEST_CASE("an older patch's open state comes from its surfaces") {
    json::Ref old(json_loads(R"({"overlay": {"deviceStrip": false, "lowerLane": 7}, "panel": {"deviceStrip": true}})",
                             0, nullptr));
    EditorState s = EditorState::fromJson(old.get());
    CHECK(s.deviceStrip);
    CHECK(s.lowerLane == 7);
}

TEST_CASE("zoom, scroll, heights, open lanes and folded cards are one state and survive a save") {
    EditorState s;
    s.detail = {480, 0.4};
    s.pitch = {30, 18};
    s.trackScroll = 72;
    s.trackHeights[3] = 90;
    s.openAutomation.insert(3);
    s.foldedDevices.insert(11);
    s.deviceModsOpen[12] = false;
    s.deviceModsOpen[13] = true;
    json::Ref saved(s.toJson());
    EditorState back = EditorState::fromJson(saved.get());
    CHECK(back.detail == s.detail);
    CHECK(back.pitch == s.pitch);
    CHECK(back.trackScroll == 72);
    CHECK(back.trackHeight(TrackId(3)) == 90);
    CHECK(back.trackHeight(TrackId(4)) == EditorState::kDefaultTrackHeight);
    CHECK(back.openAutomation.count(3) == 1);
    CHECK(back.foldedDevices == std::set<uint64_t>{11});
    CHECK(back.deviceModsOpen == std::map<uint64_t, bool>{{12, false}, {13, true}});
}

TEST_CASE("an older patch's views come from the full editor's") {
    json::Ref old(
        json_loads(R"({"overlay": {"detail": [960, 0.3], "trackHeights": [[5, 80]]}, "panel": {"detail": [0, 0.9]}})",
                   0, nullptr));
    EditorState s = EditorState::fromJson(old.get());
    CHECK(s.detail.pxPerTick == doctest::Approx(0.3));
    CHECK(s.trackHeight(TrackId(5)) == 80);
}

TEST_CASE("the curve pane closes when another track is selected") {
    EditorState s;
    s.selectedTrack = TrackId(1);
    s.curveOpenedOn = TrackId(1);
    s.curveModulator = 9;
    s.lowerLane = kCurveLane;
    s.closeCurveIfTrackChanged();
    CHECK(s.lowerLane == kCurveLane);
    s.selectedTrack = TrackId(2);
    s.closeCurveIfTrackChanged();
    CHECK(s.lowerLane == 0);
    CHECK(s.curveModulator == 0);
}

TEST_CASE("TimeAxis: zoom keeps the tick under the cursor in place") {
    TimeAxis axis;
    axis.setViewWidth(1000);
    axis.setZoomLimits(1e-3, 2);
    axis.setContentEnd(1e6);
    axis.restore({50000, 0.1}); // far enough from the start that zooming out never hits it

    double anchorX = 300;
    double before = axis.xToTick(anchorX);
    axis.zoomAt(anchorX, 2.5);
    CHECK(axis.pxPerTick() == doctest::Approx(0.25));
    CHECK(axis.xToTick(anchorX) == doctest::Approx(before));

    axis.zoomAt(anchorX, 0.1);
    CHECK(axis.xToTick(anchorX) == doctest::Approx(before));
    CHECK(axis.tickToX(axis.xToTick(123)) == doctest::Approx(123));
}

TEST_CASE("TimeAxis: zoom and scroll stay within limits") {
    TimeAxis axis;
    axis.setViewWidth(1000);
    axis.setZoomLimits(0.01, 1);
    axis.setContentEnd(50000);

    axis.zoomAt(0, 1000);
    CHECK(axis.pxPerTick() == 1);
    axis.zoomAt(0, 1e-6);
    CHECK(axis.pxPerTick() == 0.01);

    axis.scrollTo(-500);
    CHECK(axis.left() == 0);
    axis.restore({0, 0.1});
    axis.scrollTo(1e9);
    CHECK(axis.right() == doctest::Approx(50000)); // content end stops at the right edge
}

TEST_CASE("TimeAxis: a view size that isn't a real number never reaches the axis") {
    // A pane hidden while another is maximized was laid out at Rack's default infinite size; the arranger's ruler
    // then drew toward an infinite right edge and froze Rack (DECISIONS §181).
    TimeAxis axis;
    for (double bad : {INFINITY, -INFINITY, NAN}) {
        axis.setViewWidth(bad);
        CHECK(axis.viewWidth() == 1);
        axis.setZoomLimits(8.0 / 3840, axis.viewWidth() / 3840);
        CHECK(std::isfinite(axis.right()));
    }
    PitchAxis pitch;
    pitch.setViewHeight(INFINITY);
    CHECK(pitch.viewHeight() == 1);
}

TEST_CASE("TimeAxis: animated zoom ends exactly where an instant zoom would") {
    TimeAxis instant, smooth;
    for (TimeAxis* a : {&instant, &smooth}) {
        a->setViewWidth(800);
        a->setZoomLimits(1e-3, 2);
        a->setContentEnd(1e6);
        a->restore({2000, 0.05});
    }
    instant.zoomAt(200, 2);
    instant.zoomAt(200, 2);
    smooth.animateZoomAt(200, 2, 0.08);
    smooth.step(0.03);
    smooth.animateZoomAt(200, 2, 0.08); // a second wheel step mid-animation compounds
    int frames = 0;
    while (smooth.step(1.0 / 60) && frames < 100)
        frames++;
    CHECK_FALSE(smooth.animating());
    CHECK(smooth.pxPerTick() == doctest::Approx(instant.pxPerTick()));
    CHECK(smooth.left() == doctest::Approx(instant.left()));
}

TEST_CASE("TimeAxis: showRange fits a range with a small margin") {
    TimeAxis axis;
    axis.setViewWidth(1000);
    axis.setZoomLimits(1e-4, 10);
    axis.setContentEnd(1e6);
    axis.showRange(3840, 7680);
    CHECK(axis.left() < 3840);
    CHECK(axis.right() > 7680);
    CHECK(axis.visibleTicks() < 3840 * 1.1);
}

TEST_CASE("grid lines never get closer than the minimum spacing") {
    TimeSig ts{4, 4};
    for (double ppt : {0.001, 0.01, 0.05, 0.2, 1.0, 3.0}) {
        GridSpacing g = gridSpacing(ppt, ts, 6, 40);
        CHECK(g.line * ppt >= 6 - 1e-9);
        CHECK(g.label * ppt >= 40 - 1e-9);
        CHECK(g.label % g.line == 0); // labels sit on grid lines
    }
    CHECK(gridSpacing(10, ts).line == kPpq / 16); // never finer than 1/64
    CHECK(lineStrength(0, ts) == LineStrength::Bar);
    CHECK(lineStrength(kPpq, ts) == LineStrength::Beat);
    CHECK(lineStrength(kPpq / 4, ts) == LineStrength::Sub);
    CHECK(snapTick(130, 240) == 240);
    CHECK(snapTick(110, 240) == 0);
}

TEST_CASE("PitchAxis: rows map to pitches and zoom anchors at the cursor") {
    PitchAxis axis;
    axis.setViewHeight(480);
    axis.restore({127 - 72, 12}); // C5 at the top
    CHECK(axis.yToPitch(0) == 72);
    CHECK(axis.yToPitch(11.9) == 72);
    CHECK(axis.yToPitch(12) == 71);
    CHECK(axis.pitchToY(71) == doctest::Approx(12));

    double y = 200;
    double rowBefore = axis.top() + y / axis.rowHeight();
    axis.zoomAt(y, 1.5);
    CHECK(axis.top() + y / axis.rowHeight() == doctest::Approx(rowBefore));

    axis.zoomAt(y, 100);
    CHECK(axis.rowHeight() == PitchAxis::kMaxRow);

    axis.showPitches(48, 67);
    CHECK(axis.pitchToY(67) >= 0);
    CHECK(axis.pitchToY(48) + axis.rowHeight() <= 480);

    // A short pane keeps readable rows and centres on the range instead of squeezing it in.
    axis.setViewHeight(95);
    axis.showPitches(54, 66, 12);
    CHECK(axis.rowHeight() == 12);
    double middle = (axis.pitchToY(60) + axis.rowHeight() / 2);
    CHECK(middle == doctest::Approx(95.0 / 2).epsilon(0.01));
}

TEST_CASE("PitchAxis: zoom to fit shows every note in the pane it is in") {
    // The song that showed the bug: chords from F2 to C5 in the in-panel editor's notes, 201 px tall.
    const std::vector<int> chords = {41, 45, 48, 52, 53, 55, 59, 60, 64, 65, 67, 69, 72};
    auto allShown = [](const PitchAxis& axis, const std::vector<int>& pitches) {
        for (int p : pitches)
            if (axis.pitchToY(p) < 0 || axis.pitchToY(p) + axis.rowHeight() > axis.viewHeight() + 1e-6)
                return false;
        return true;
    };
    PitchAxis axis;
    axis.setViewHeight(201);
    axis.fitPitches(chords, 12);
    CHECK(allShown(axis, chords));

    // Folded to a scale there are fewer rows, so each is taller.
    double unfolded = axis.rowHeight();
    std::vector<int> minor;
    for (int p = 0; p < 128; p++)
        for (int degree : {0, 2, 4, 5, 7, 9, 11})
            if (p % 12 == degree)
                minor.push_back(p);
    axis.setShownPitches(minor);
    axis.fitPitches(chords, 12);
    CHECK(allShown(axis, chords));
    CHECK(axis.rowHeight() == doctest::Approx(201.0 / 21));
    CHECK(axis.rowHeight() > unfolded);

    // A few close notes: an octave's room in a tall pane, readable rows in a short one.
    axis.setShownPitches({});
    axis.setViewHeight(480);
    axis.fitPitches({60, 62}, 12);
    CHECK(axis.rowHeight() == doctest::Approx(480.0 / 15));
    axis.setViewHeight(95);
    axis.fitPitches({60, 62}, 12);
    CHECK(axis.rowHeight() == doctest::Approx(12));
    CHECK(allShown(axis, {60, 62}));

    // Too wide even at the lowest zoom: centred where most of the notes are.
    axis.fitPitches({24, 60, 60, 62, 108}, 12);
    CHECK(axis.rowHeight() == PitchAxis::kMinRow);
    CHECK(allShown(axis, {60, 62}));
}

TEST_CASE("PitchAxis: a bent pitch sits between rows, and folded rows are crossed smoothly") {
    PitchAxis axis;
    axis.setViewHeight(480);
    axis.restore({127 - 72, 12});                          // C5 at the top
    CHECK(axis.bentPitchToY(72) == doctest::Approx(6));    // the middle of the top row
    CHECK(axis.bentPitchToY(71.5) == doctest::Approx(12)); // half way down to B4
    CHECK(axis.yToBentPitch(12) == doctest::Approx(71.5));
    CHECK(axis.yToBentPitch(axis.bentPitchToY(64.25)) == doctest::Approx(64.25));

    // Folded to C major: E4 (64) and F4 (65) are neighbours, D4 (62) and E4 two semitones on adjacent rows.
    axis.setShownPitches({60, 62, 64, 65, 67, 69, 71, 72});
    double e = axis.bentPitchToY(64), d = axis.bentPitchToY(62);
    CHECK(d - e == doctest::Approx(axis.rowHeight()));
    CHECK(axis.bentPitchToY(63) == doctest::Approx((d + e) / 2)); // a hidden pitch half way between
    CHECK(axis.yToBentPitch((d + e) / 2) == doctest::Approx(63));
    CHECK(axis.yToBentPitch(-100) == 72); // past the top: the top row's pitch
}

TEST_CASE("PitchAxis: folded rows show only some pitches and keep the view centre") {
    PitchAxis axis;
    axis.setViewHeight(120);
    axis.restore({127 - 65, 12}); // rows 62..71 from the top: pitches 65 down to 56
    int centre = axis.yToPitch(60);
    std::vector<int> cMajor;
    for (int p = 0; p < 128; p++)
        if ((0b101010110101 >> (p % 12)) & 1)
            cMajor.push_back(p);
    axis.setShownPitches(cMajor);
    CHECK(axis.folded());
    CHECK(axis.rowCount() == int(cMajor.size()));
    CHECK(axis.pitchAtRow(0) == 127);
    CHECK(axis.pitchAtRow(-5) == 127);
    CHECK(axis.pitchAtRow(1000) == 0);
    CHECK(axis.yToPitch(60) == centre);
    // Every row is a C major pitch, and consecutive rows are consecutive scale notes.
    for (double y = 0; y < 120; y += 7) {
        int p = axis.yToPitch(y);
        CHECK(axis.shown(p));
        CHECK(axis.pitchToY(p) <= y + 1e-9);
        CHECK(y < axis.pitchToY(p) + 12);
    }
    CHECK_FALSE(axis.shown(61));
    CHECK(axis.rowOf(61) == axis.rowOf(60)); // a hidden pitch shares the row below it
    CHECK(axis.stepRows(60, -1) == 62);
    CHECK(axis.stepRows(64, -1) == 65);
    CHECK(axis.stepRows(60, 1) == 59);
    CHECK(axis.stepRows(61, -1) == 62); // from a hidden pitch, the first step lands on its neighbours
    CHECK(axis.stepRows(61, 1) == 60);
    CHECK(axis.stepRows(127, -3) == 127);

    axis.showPitches(60, 72);
    CHECK(axis.pitchToY(72) >= 0);
    CHECK(axis.pitchToY(60) + axis.rowHeight() <= 120 + 1e-9);

    axis.setShownPitches({});
    CHECK_FALSE(axis.folded());
    CHECK(axis.stepRows(60, -1) == 61);
}

TEST_CASE("PitchAxis: rows in a given order keep it, as drum lanes do") {
    PitchAxis axis;
    axis.setViewHeight(100);
    axis.setRows({36, 38, 42, 46, 38}); // kick, snare, closed hat, open hat; the repeat is dropped
    CHECK(axis.rowCount() == 4);
    CHECK(axis.pitchAtRow(0) == 36);
    CHECK(axis.pitchAtRow(3) == 46);
    CHECK(axis.rowOf(42) == 2);
    CHECK(axis.stepRows(36, 1) == 38); // one row down is the next lane, not the next lower pitch
    CHECK(axis.stepRows(46, -1) == 42);
    CHECK(axis.rowOf(40) == axis.rowOf(38)); // a hidden pitch shares the row of the shown pitch below it
    CHECK(axis.rowOf(10) == axis.rowOf(36)); // below every lane: the lowest lane's row

    // Fitted from the top, with a footer row: four rows and the footer share the height.
    axis.setFooterRows(1);
    axis.showRowsFromTop(0, 3, 12);
    CHECK(axis.top() == 0);
    CHECK(axis.rowHeight() == doctest::Approx(20));
    // A short view keeps the minimum row height and scrolls as far as the footer.
    axis.setViewHeight(40);
    axis.showRowsFromTop(0, 3, 16);
    CHECK(axis.rowHeight() == 16);
    axis.restore({100, 16});
    CHECK(axis.top() == doctest::Approx(5 - 40.0 / 16));
}

TEST_CASE("TrackAxis: variable heights, hit testing, anchored zoom") {
    TrackAxis axis;
    axis.setViewHeight(100);
    axis.setHeights({40, 100, 60, 10}); // the last clamps up to the minimum
    CHECK(axis.heights()[3] == TrackAxis::kMinHeight);
    CHECK(axis.contentHeight() == 224);
    CHECK(axis.trackAt(39) == 0);
    CHECK(axis.trackAt(40) == 1);
    CHECK(axis.trackAt(500) == -1);

    axis.scrollTo(45);
    CHECK(axis.trackAt(5) == 1);
    double y = 50;
    int track = axis.trackAt(y);
    double fraction = (y - axis.trackTop(track)) / axis.trackHeight(track);
    axis.zoomAt(y, 1.5);
    CHECK(axis.trackAt(y) == track);
    CHECK((y - axis.trackTop(track)) / axis.trackHeight(track) == doctest::Approx(fraction));

    axis.fitAll();
    CHECK(axis.trackHeight(0) == doctest::Approx(25));
}

TEST_CASE("zoom history goes back and forward like a browser") {
    ZoomHistory h;
    TimeAxis::State a{0, 1}, b{10, 2}, c{20, 3};
    CHECK_FALSE(h.back(a).has_value());
    h.push(a); // jumped from a to b
    h.push(b); // jumped from b to c
    CHECK(h.back(c) == b);
    CHECK(h.back(b) == a);
    CHECK_FALSE(h.back(a).has_value());
    CHECK(h.forward() == b);
    CHECK(h.forward() == c);
    CHECK_FALSE(h.forward().has_value());
}

TEST_CASE("follow playhead: page jumps only when the playhead leaves the view") {
    TimeAxis axis;
    axis.setViewWidth(1000);
    axis.setZoomLimits(1e-4, 10);
    axis.setContentEnd(1e6);
    axis.restore({1000, 1}); // shows ticks 1000..2000
    CHECK_FALSE(followScroll(FollowMode::Page, 1500, axis).has_value());
    CHECK(followScroll(FollowMode::Page, 2000, axis) == 2000.0);
    CHECK(followScroll(FollowMode::Continuous, 1500, axis) == doctest::Approx(1500 - 1000.0 / 3));
    CHECK_FALSE(followScroll(FollowMode::Off, 99999, axis).has_value());
}

TEST_CASE("follow playhead: a clip that isn't playing never moves the view") {
    TimeAxis axis;
    axis.setViewWidth(1000);
    axis.setZoomLimits(1e-4, 10);
    axis.setContentEnd(1e6);
    axis.restore({1000, 1});
    CHECK_FALSE(followScroll(FollowMode::Page, NAN, axis).has_value());
    CHECK_FALSE(followScroll(FollowMode::Continuous, NAN, axis).has_value());

    // Even if a NaN slips through, the view stays usable.
    axis.scrollTo(NAN);
    CHECK(axis.left() == 0);
    axis.setZoom(NAN, 0);
    CHECK(std::isfinite(axis.pxPerTick()));
}

TEST_CASE("edge auto-scroll speeds up toward the edge") {
    CHECK(autoScrollSpeed(500, 1000) == 0);
    CHECK(autoScrollSpeed(12, 1000) < 0);
    CHECK(autoScrollSpeed(0, 1000) < autoScrollSpeed(12, 1000));
    CHECK(autoScrollSpeed(-50, 1000) == autoScrollSpeed(0, 1000));
    CHECK(autoScrollSpeed(995, 1000) > 0);

    // A 75 px tall view (the panel editor) keeps most of its height free of auto-scroll.
    CHECK(autoScrollSpeed(15, 75) == 0);
    CHECK(autoScrollSpeed(60, 75) == 0);
    CHECK(autoScrollSpeed(-5, 75) < 0);
    CHECK(autoScrollSpeed(80, 75) > 0);
}

TEST_CASE("Shift locks a drag to the axis of its first movement") {
    AxisLock lock;
    double dx = 2, dy = 1;
    lock.apply(dx, dy, true);
    CHECK(dx == 0); // undecided below 4 px: hold still
    CHECK(dy == 0);
    dx = 10;
    dy = 3;
    lock.apply(dx, dy, true);
    CHECK(lock.current() == AxisLock::Axis::Horizontal);
    CHECK(dy == 0);
    dx = 1;
    dy = 50; // stays horizontal even when the pointer later moves vertically
    lock.apply(dx, dy, true);
    CHECK(dx == 1);
    CHECK(dy == 0);
    lock.apply(dx, dy, false);
    CHECK(lock.current() == AxisLock::Axis::Undecided);
}

TEST_CASE("keymap: every action is in the table and no chord does two things in one pane") {
    std::set<Action> seen;
    for (const ActionInfo& info : actionTable())
        seen.insert(info.action);
    CHECK(seen.size() == size_t(Action::Count));

    for (Scope pane : {Scope::TopPane, Scope::DetailPane}) {
        for (const ActionInfo& a : actionTable()) {
            for (const ActionInfo& b : actionTable()) {
                if (a.action >= b.action)
                    continue;
                auto inPane = [&](const ActionInfo& i) { return i.scope == Scope::Everywhere || i.scope == pane; };
                if (!inPane(a) || !inPane(b))
                    continue;
                for (const KeyChord& ca : a.chords)
                    for (const KeyChord& cb : b.chords) {
                        CAPTURE(a.label);
                        CAPTURE(b.label);
                        CHECK_FALSE((ca == cb && ca.hold == cb.hold));
                    }
            }
        }
    }
}

TEST_CASE("keymap: lookups use the key name for printable keys and the key code otherwise") {
    CHECK(findAction({GLFW_KEY_SPACE, "", 0}, Scope::DetailPane) == Action::PlayStop);
    CHECK(findAction({GLFW_KEY_Z, "z", kModCtrl}, Scope::DetailPane) == Action::Undo);
    CHECK(findAction({GLFW_KEY_W, "z", kModCtrl}, Scope::DetailPane) == Action::Undo); // AZERTY: the key labeled Z
    CHECK(findAction({GLFW_KEY_Z, "z", 0}, Scope::DetailPane) == Action::ZoomToSelection);
    CHECK(findAction({GLFW_KEY_T, "t", kModCtrl | kModShift}, Scope::DetailPane) == Action::TransformBox);
    CHECK(findAction({GLFW_KEY_T, "t", kModCtrl | kModShift}, Scope::TopPane) == Action::AddDrumTrack);
    CHECK_FALSE(findAction({GLFW_KEY_G, "g", kModCtrl | kModAlt}, Scope::TopPane).has_value());
    CHECK(shortcutLabel(Action::Redo) == "Ctrl+Shift+Z");
    CHECK(shortcutLabel(Action::GoToStart) == "Home");
}

TEST_CASE("keymap: no shortcut takes another one's key, or one Rack keeps") {
    // The chords with two meanings on purpose. Adding a shortcut that clashes fails here: pick another key, or, when
    // the narrower place is meant to win, name the pair.
    const std::set<std::pair<Action, Action>> meant = {
        {Action::ToolZoom, Action::ZoomToSelection}, // Z: held is the zoom tool, tapped zooms to the selection
        {Action::Stop, Action::LaunchClip},          // in the clips panel Enter launches
        {Action::ClipLeft, Action::NudgeLeft},       // in the clips panel the arrows move between clips
        {Action::ClipRight, Action::NudgeRight},     {Action::ClipUp, Action::TransposeUp},
        {Action::ClipDown, Action::TransposeDown},
    };
    std::set<std::pair<Action, Action>> found;
    for (const KeyConflict& c : keyConflicts()) {
        INFO(chordLabel(c.chord), ": ", actionInfo(c.first).label, " / ",
             c.second ? actionInfo(*c.second).label : "a key Rack keeps");
        CHECK(c.second.has_value());
        if (!c.second)
            continue;
        CHECK((meant.count({c.first, *c.second}) || meant.count({*c.second, c.first})));
        found.insert({c.first, *c.second});
    }
    CHECK(found.size() == meant.size()); // none of the pairs above is out of date
}

TEST_CASE("keymap: the digits are the curve tools, whatever the keyboard writes on them") {
    const Action digits[] = {Action::CurveInvert,   Action::CurveWobble, Action::CurveRamp, Action::CurveSwell,
                             Action::CurveSteps,    Action::CurveJitter, Action::CurveFade, Action::CurveSmooth,
                             Action::CurveSimplify, Action::CurveReverse};
    for (int k = 0; k < 10; k++)
        for (Scope place : {Scope::TopPane, Scope::DetailPane}) {
            CHECK(findAction({GLFW_KEY_0 + k, std::to_string(k), 0}, place) == digits[k]);
            CHECK(findAction({GLFW_KEY_0 + k, "&", 0}, place) == digits[k]); // AZERTY: digits need Shift
            CHECK(shortcutLabel(digits[k]) == std::to_string(k));
            CHECK(isCurveAction(digits[k]));
            CHECK_FALSE(repeatsWhileHeld(digits[k])); // Invert would flicker
        }
    CHECK(findAction({GLFW_KEY_1, "1", kModCtrl}, Scope::DetailPane) == Action::GridNarrower);
    CHECK_FALSE(isCurveAction(Action::Quantize));
}

TEST_CASE("keymap: full editor, track heights and collapse work in every pane, once per press") {
    for (Scope place : {Scope::TopPane, Scope::DetailPane, Scope::Clips}) {
        CHECK(findAction({GLFW_KEY_ENTER, "", kModCtrl}, place) == Action::FullEditor);
        CHECK(findAction({GLFW_KEY_F, "f", kModAlt}, place) == Action::ResetTrackHeights);
        CHECK(findAction({GLFW_KEY_C, "c", kModAlt}, place) == Action::CollapseTracks);
    }
    for (Action a : {Action::FullEditor, Action::ResetTrackHeights, Action::CollapseTracks})
        CHECK_FALSE(repeatsWhileHeld(a));
}

TEST_CASE("resetting the row heights and collapsing tracks go back when done again") {
    EditorState s;
    s.toggleRowHeights(); // nothing to reset or bring back
    s.toggleOpenTracks();
    CHECK_FALSE(s.hasRowHeights());
    CHECK_FALSE(s.hasOpenTracks());

    s.trackHeights[7] = 96;
    s.laneHeights[9] = 120;
    s.openMix = {{7, 0}, {7, 3}};
    s.openAutomation = {1};
    s.foldedGroups = {5};
    s.toggleRowHeights();
    CHECK(s.trackHeight(TrackId(7)) == EditorState::kDefaultTrackHeight);
    CHECK(s.laneHeight(AutomationId(9)) == EditorState::kDefaultLaneHeight);
    CHECK(s.hasOpenTracks()); // the two don't touch each other
    s.toggleOpenTracks();
    CHECK_FALSE(s.hasOpenTracks());
    CHECK(s.foldedGroups.size() == 1);

    s.toggleRowHeights();
    s.toggleOpenTracks();
    CHECK(s.trackHeight(TrackId(7)) == 96);
    CHECK(s.laneHeight(AutomationId(9)) == 120);
    CHECK(s.openMix.size() == 2);
    CHECK(s.openAutomation.size() == 1);

    // A track resized after a reset is reset again, not swapped for the old heights.
    s.toggleRowHeights();
    s.trackHeights[8] = 60;
    s.toggleRowHeights();
    CHECK_FALSE(s.hasRowHeights());
    s.toggleRowHeights();
    CHECK(s.trackHeights.size() == 1);
    CHECK(s.trackHeight(TrackId(8)) == 60);

    s.toggleRowHeights();
    s.forgetSong(); // another song's tracks never get these heights
    s.toggleRowHeights();
    CHECK_FALSE(s.hasRowHeights());
}

TEST_CASE("keymap: every shortcut has a name to show") {
    for (const ActionInfo& info : actionTable())
        for (const KeyChord& chord : info.chords) {
            INFO(info.label);
            CHECK(chordLabel(chord).find('?') == std::string::npos);
        }
}

TEST_CASE("the shortcut sheet shows every key and fits the window with the biggest text it can") {
    std::vector<shortcutSheet::Block> blocks = shortcutSheet::blocks();
    // Every action's first key is on the sheet, in some row.
    std::multiset<std::string> caps;
    for (const shortcutSheet::Block& block : blocks)
        for (const shortcutSheet::Row& row : block.rows) {
            INFO(row.label);
            CHECK_FALSE(row.keys.empty());
            for (const shortcutSheet::Token& token : row.keys)
                if (token.cap)
                    caps.insert(token.text);
        }
    for (const ActionInfo& info : actionTable())
        if (!info.chords.empty()) {
            INFO(info.label);
            CHECK(caps.count(keyLabel(info.chords.front())) > 0);
        }
    // One block per group: no title twice.
    std::set<std::string> titles;
    for (const shortcutSheet::Block& block : blocks)
        CHECK(titles.insert(block.title).second);

    auto fits = [&](float w, float h) {
        shortcutSheet::Layout l = shortcutSheet::layout(blocks, w, h);
        const shortcutSheet::Metrics m;
        CHECK(l.column.size() == blocks.size());
        CHECK((float(l.columns) * (m.column + m.gap) - m.gap) * l.scale <= w + 1);
        std::vector<float> used(size_t(l.columns), 0.f);
        for (size_t i = 0; i < blocks.size(); i++)
            used[size_t(l.column[i])] += m.height(blocks[i]) * l.scale;
        for (float u : used)
            CHECK(u <= l.height + 1);
        return l;
    };
    shortcutSheet::Layout wide = fits(3345, 1254), usual = fits(1512, 898), small = fits(700, 300);
    CHECK(wide.height <= 1254);
    CHECK(wide.scale > 1.3f);
    CHECK(usual.height <= 898);
    CHECK(usual.scale >= 1);
    CHECK(small.scale == 1); // it scrolls rather than shrink
    CHECK(small.height > 300);
}

TEST_CASE("keymap: the clips panel's keys win there and nowhere else") {
    KeyInput enter{GLFW_KEY_ENTER, "", 0}, left{GLFW_KEY_LEFT, "", 0}, numEnter{GLFW_KEY_KP_ENTER, "", 0};
    CHECK(findAction(enter, Scope::Clips) == Action::LaunchClip);
    CHECK(findAction(numEnter, Scope::Clips) == Action::Stop);
    CHECK(findAction(left, Scope::Clips) == Action::ClipLeft);
    for (Scope place : {Scope::TopPane, Scope::DetailPane, Scope::Everywhere}) {
        CHECK(findAction(enter, place) == Action::Stop);
        CHECK(findAction(left, place) == Action::NudgeLeft);
    }
    // The clips panel is in the song pane, so that pane's keys work in it too.
    CHECK(findAction({GLFW_KEY_G, "g", kModCtrl}, Scope::Clips) == Action::GroupTracks);
    CHECK_FALSE(findAction({GLFW_KEY_J, "j", 0}, Scope::Clips).has_value());
}

TEST_CASE("editor state survives a save and load, with separate overlay and panel views") {
    EditorState s;
    s.selectedTrack = TrackId(7);
    s.follow = FollowMode::Continuous;
    s.uiScale = 1.25f;
    s.panelHp = 80;
    ViewState& v = s.overlay;
    s.topFraction = 0.3f;
    v.headerWidth = 220;
    v.hitCurveHeight = 260;
    v.lowerLaneHeight = 130;
    s.inspectorOpen = false;
    s.focus = Pane::Top;
    s.maximized = Pane::Detail;
    s.arranger = {3840, 0.02};
    s.detail = {960, 0.3};
    s.pitch = {40, 14};
    s.trackScroll = 12;
    s.trackHeights[7] = 96;
    s.clipsWide = true;
    v.launcherScrollX = 30;
    v.launcherScrollY = 44;
    s.selectedClip = ClipId(12);
    s.tool = Tool::Slice;
    s.snap.adaptive = false;
    s.snap.division = GridDivision::Eighth;
    s.snap.feel = GridFeel::Triplet;
    s.showSwing = false;
    s.lastLength = 720;
    s.lastVelocity = 0.42f;
    s.audition = false;
    s.scaleHighlight = false;
    s.scaleSnap = true;
    s.scaleFold = true;
    s.chord = ChordStamp{ChordShape::DiatonicSeventh, 2, ChordVoicing::Drop2};

    json::Ref j(s.toJson());
    EditorState t = EditorState::fromJson(j.get());
    CHECK_FALSE(t.showSwing);
    CHECK(t.selectedTrack == s.selectedTrack);
    CHECK(t.selectedClip == s.selectedClip);
    CHECK(t.follow == s.follow);
    CHECK(t.uiScale == s.uiScale);
    CHECK(t.panelHp == 80);
    CHECK(t.tool == Tool::Slice);
    CHECK(t.snap == s.snap);
    CHECK(t.lastLength == 720);
    CHECK(t.lastVelocity == doctest::Approx(0.42f));
    CHECK_FALSE(t.audition);
    CHECK_FALSE(t.scaleHighlight);
    CHECK(t.scaleSnap);
    CHECK(t.scaleFold);
    CHECK(t.chord == s.chord);
    const ViewState& o = t.overlay;
    CHECK(t.topFraction == s.topFraction);
    CHECK(o.headerWidth == v.headerWidth);
    CHECK(o.hitCurveHeight == 260);
    CHECK(o.lowerLaneHeight == 130);
    CHECK(t.inspectorOpen == s.inspectorOpen);
    CHECK(t.focus == s.focus);
    CHECK(t.maximized == s.maximized);
    CHECK(t.arranger == s.arranger);
    CHECK(t.detail == s.detail);
    CHECK(t.pitch == s.pitch);
    CHECK(t.trackScroll == s.trackScroll);
    CHECK(t.clipsWide);
    CHECK(o.launcherScrollX == 30);
    CHECK(o.launcherScrollY == 44);
    CHECK(t.trackHeight(TrackId(7)) == 96);
    CHECK(t.trackHeight(TrackId(8)) == EditorState::kDefaultTrackHeight);
    CHECK(t.panel.headerWidth == ViewState::compact().headerWidth); // the panel keeps its compact defaults

    EditorState fallback = EditorState::fromJson(nullptr);
    CHECK(fallback.topFraction == EditorState().topFraction);
    CHECK(fallback.panelHp == EditorState::kPanelMinHp);
}

TEST_CASE("an editor layout saved by milestone 3 loads as the overlay view") {
    json::Ref old(json_loads(R"({"topFraction": 0.3, "focus": "top", "detail": [960, 0.3],
                                 "follow": "continuous", "selectedTrack": 4, "panelHp": 9999})",
                             0, nullptr));
    EditorState s = EditorState::fromJson(old.get());
    CHECK(s.topFraction == doctest::Approx(0.3));
    CHECK(s.focus == Pane::Top);
    CHECK(s.detail.pxPerTick == doctest::Approx(0.3));
    CHECK(s.follow == FollowMode::Continuous);
    CHECK(s.selectedTrack == TrackId(4));
    CHECK(s.panelHp == EditorState::kPanelMaxHp);
}

TEST_CASE("the mixer shares the notes pane: older saves that had it as its own pane load into the notes pane") {
    EditorState s;
    s.mixerOpen = true;
    s.maximized = Pane::Detail;
    json::Ref j(s.toJson());
    EditorState t = EditorState::fromJson(j.get());
    CHECK(t.mixerOpen);
    CHECK(t.maximized == Pane::Detail);

    json::Ref old(json_loads(R"({"overlay": {"mixerOpen": true, "mixerMax": true}})", 0, nullptr));
    EditorState o = EditorState::fromJson(old.get());
    CHECK(o.mixerOpen);
    CHECK(o.maximized == Pane::Detail);

    json::Ref pane(json_loads(R"({"overlay": {"focus": "mixer", "maximized": "mixer"}})", 0, nullptr));
    EditorState p = EditorState::fromJson(pane.get());
    CHECK(p.focus == Pane::Detail);
    CHECK(p.maximized == Pane::Detail);
    CHECK(p.mixerOpen);
}

TEST_CASE("the device browser finds devices by name and by what they do") {
    auto found = [](const std::string& query) {
        std::vector<std::string> names;
        for (int t = 0; t < kDeviceTypeCount; t++) {
            const devices::TypeInfo& info = devices::deviceInfo(DeviceType(t));
            if (searchMatches(info.name, info.description, info.keywords, query))
                names.push_back(info.name);
        }
        return names;
    };
    CHECK(found("").size() == size_t(kDeviceTypeCount));
    CHECK(found("delay") == std::vector<std::string>{"Echo"});
    CHECK(found("ARP") == std::vector<std::string>{"Arpeggiator"});
    CHECK(found("humanize") == std::vector<std::string>{"Humanize"});
    CHECK(found("  key ").size() >= 2); // Transpose and Scale both work in a key
    CHECK(found("zzz").empty());
    for (int t = 0; t < kDeviceTypeCount; t++) {
        const devices::TypeInfo& info = devices::deviceInfo(DeviceType(t));
        CAPTURE(info.name);
        CHECK(std::string(info.group).size() > 0);
        CHECK(std::string(info.description).size() > 0);
    }
    for (int t = 0; t < kModulatorTypeCount; t++)
        CHECK(std::string(devices::modulatorInfo(ModulatorType(t)).description).size() > 0);
    auto foundModulators = [](const std::string& query) {
        std::vector<std::string> names;
        for (int t = 0; t < kModulatorTypeCount; t++) {
            const devices::TypeInfo& info = devices::modulatorInfo(ModulatorType(t));
            if (searchMatches(info.name, info.description, info.keywords, query))
                names.push_back(info.name);
        }
        return names;
    };
    // The short descriptions dropped these words, so the keywords keep them findable.
    CHECK(foundModulators("sine") == std::vector<std::string>{"LFO"});
    CHECK(foundModulators("build") == std::vector<std::string>{"Ramp"});
}

TEST_CASE("search ranks a name that starts with the query over words elsewhere") {
    CHECK(searchRank("Chord", "", "", "cho") == 4);
    CHECK(searchRank("Verse chords", "", "", "cho") == 3);
    CHECK(searchRank("Unchorded", "", "", "cho") == 2);
    CHECK(searchRank("Lead", "", "chorus", "cho") == 1);
    CHECK(searchRank("Lead", "", "", "cho") == 0);
    // Every word counts, in any order and any field.
    CHECK(searchRank("Verse chords", "Chords · clip 2", "", "chords verse") > 0);
    CHECK(searchRank("Verse chords", "Chords · clip 2", "", "clip verse") > 0);
    CHECK(searchRank("Verse chords", "Chords · clip 2", "", "verse bass") == 0);
    CHECK(searchRank("Anything", "", "", "  ") > 0);
}

TEST_CASE("TimeAxis: a glide ends exactly at its destination, and a scroll by hand ends it") {
    TimeAxis axis;
    axis.setViewWidth(800);
    axis.setContentEnd(kPpq * 400);
    TimeAxis::State from = axis.state();
    TimeAxis there = axis;
    there.scrollTo(kPpq * 40);
    TimeAxis::State to = there.state();
    axis.glideTo(to, 0.12);
    CHECK(axis.left() == doctest::Approx(from.left));
    CHECK(axis.destination().left == doctest::Approx(to.left));
    axis.step(0.06);
    CHECK(axis.left() > from.left);
    CHECK(axis.left() < to.left);
    for (int i = 0; i < 10; i++)
        axis.step(0.06);
    CHECK(axis.left() == doctest::Approx(to.left));

    axis.glideTo(from, 0.12);
    axis.scrollTo(kPpq * 20);
    double held = axis.left();
    axis.step(0.06);
    CHECK(axis.left() == doctest::Approx(held));
}

TEST_CASE("editor state: each clip's own view is saved with the patch") {
    EditorState s;
    ClipView v;
    v.time.left = 960;
    v.time.pxPerTick = 0.25;
    v.pitch = {30, 14};
    v.pitchHeight = 400;
    s.rememberClipView(ClipId(12), v);
    json::Ref saved(s.toJson());
    EditorState back = EditorState::fromJson(saved.get());
    REQUIRE(back.clipViews.count(12) == 1);
    CHECK(back.clipViews[12].time.left == doctest::Approx(960));
    CHECK(back.clipViews[12].time.pxPerTick == doctest::Approx(0.25));
    // It never grows without end.
    for (uint64_t id = 100; id < 1000; id++)
        s.rememberClipView(ClipId(id), v);
    CHECK(s.clipViews.size() <= 512);
    CHECK(s.clipViews.count(999) == 1);
}

TEST_CASE("editor state: each curve of each track keeps its own height on the notes, saved with the patch") {
    EditorState s;
    expr::Curve one = expr::noteCurve(0), two = expr::noteCurve(1);
    s.setCurveRows(TrackId(7), two, 9);
    s.setCurveRows(TrackId(7), expr::Curve::Timbre, 100); // more than it goes
    json::Ref saved(s.toJson());
    EditorState back = EditorState::fromJson(saved.get());
    CHECK(back.curveRowsOf(TrackId(7), two) == doctest::Approx(9));
    CHECK(back.curveRowsOf(TrackId(7), expr::Curve::Timbre) == EditorState::kMaxCurveRows);
    CHECK(back.curveRowsOf(TrackId(7), one) == EditorState::kCurveRows);
    CHECK(back.curveRowsOf(TrackId(8), two) == EditorState::kCurveRows);
    back.forgetSong();
    CHECK(back.noteCurveRows.empty());
}

TEST_CASE("editor state: a view key pressed again brings the whole layout back") {
    EditorState s;
    s.focus = Pane::Top;
    s.maximized = Pane::Top;
    s.clipsWide = true;
    ViewLayout before = s.layout();
    s.focus = Pane::Detail;
    s.maximized.reset();
    s.clipsWide = false;
    s.mixerOpen = true;
    s.restoreLayout(before);
    CHECK(s.focus == Pane::Top);
    CHECK(s.maximized == Pane::Top);
    CHECK(s.clipsWide);
    CHECK_FALSE(s.mixerOpen);
}

TEST_CASE("a new song forgets the old one's selections and per-track views, and keeps the preferences") {
    EditorState s;
    s.selectedTrack = TrackId(7);
    s.selectedClip = ClipId(9);
    s.selectedTracks = {TrackId(7)};
    s.clipSelection = {ArrangementId(3)};
    s.layered = {ClipId(9)};
    s.ghosts = GhostSource::Track;
    s.ghostTrack = TrackId(7);
    s.range.from = 0;
    s.range.to = kPpq;
    s.range.tracks = {TrackId(7)};
    s.trackHeights[7] = 90;
    s.openAutomation.insert(7);
    s.laneHeights[4] = 50;
    s.trackScroll = 120;
    // Preferences
    s.tool = Tool::Draw;
    s.scaleSnap = true;
    s.panelHp = 80;
    s.overlay.headerWidth = 230;

    s.forgetSong();
    CHECK_FALSE(s.selectedTrack.valid());
    CHECK_FALSE(s.selectedClip.valid());
    CHECK(s.selectedTracks.empty());
    CHECK(s.clipSelection.empty());
    CHECK(s.layered.empty());
    CHECK(s.ghosts == GhostSource::None);
    CHECK(s.range.empty());
    CHECK(s.trackHeights.empty());
    CHECK(s.openAutomation.empty());
    CHECK(s.laneHeights.empty());
    CHECK(s.trackScroll == 0);
    CHECK(s.tool == Tool::Draw);
    CHECK(s.scaleSnap);
    CHECK(s.panelHp == 80);
    CHECK(s.overlay.headerWidth == 230);
}

TEST_CASE("TrackAxis: a zoom may leave room past the last track, which scrolling back gives up") {
    TrackAxis axis;
    axis.setViewHeight(400);
    axis.setHeights({100, 100}); // fits: no scrolling
    axis.scrollByPx(50);
    CHECK(axis.scroll() == 0);
    axis.anchorScroll(80);
    CHECK(axis.scroll() == 80);
    axis.setHeights({100, 100}); // a rebuild keeps it
    CHECK(axis.scroll() == 80);
    axis.scrollByPx(20); // no further down than the zoom left it
    CHECK(axis.scroll() == 80);
    axis.scrollByPx(-50);
    CHECK(axis.scroll() == 30);
    axis.scrollByPx(50); // given up: back to the normal end
    CHECK(axis.scroll() == 30);
    axis.scrollTo(0);
    axis.scrollByPx(10);
    CHECK(axis.scroll() == 0);
}

TEST_CASE("note bars: notes less than a pixel apart on one pitch become one bar") {
    std::vector<NoteBar> notes = {{60, 0, 0.3f},    {62, 0.2f, 0.4f}, {60, 0.5f, 0.8f},
                                  {60, 1.0f, 1.2f}, {60, 10, 20},     {62, 30, 31}};
    std::vector<NoteBar> bars;
    mergeNoteBars(notes, 1.5f, bars);
    // Pitch 60: the first three touch (each at least 1.5 px wide); the note at 10 px stands apart.
    REQUIRE(bars.size() == 4);
    CHECK(bars[0].pitch == 60);
    CHECK(bars[0].x0 == doctest::Approx(0));
    CHECK(bars[0].x1 == doctest::Approx(2.5f));
    CHECK(bars[1].pitch == 62);
    CHECK(bars[2].x0 == doctest::Approx(10));
    CHECK(bars[2].x1 == doctest::Approx(20));
    CHECK(bars[3].pitch == 62);
    // Zoomed in, a visible gap keeps notes apart.
    mergeNoteBars({{60, 0, 10}, {60, 12, 20}}, 1.5f, bars);
    CHECK(bars.size() == 2);
}

TEST_CASE("Inspector tab: follows what is selected, and nothing else") {
    InspectorFocus f;
    CHECK(f.tab() == InspectorTab::Clip);
    f.notes(0, 0);
    CHECK(f.tab() == InspectorTab::Clip);

    f.notes(2, 11); // notes selected
    CHECK(f.tab() == InspectorTab::Note);
    f.notes(0, 0); // deselected
    CHECK(f.tab() == InspectorTab::Clip);

    f.show(InspectorTab::Track); // a click on a track's name
    f.notes(0, 0);
    CHECK(f.tab() == InspectorTab::Track);
}

TEST_CASE("Inspector tab: one picked by hand stays until something else is selected") {
    InspectorFocus f;
    f.notes(2, 11);
    f.show(InspectorTab::Track);
    for (int frame = 0; frame < 3; frame++)
        f.notes(2, 11); // the same notes, frame after frame
    CHECK(f.tab() == InspectorTab::Track);
    f.notes(2, 12); // other notes
    CHECK(f.tab() == InspectorTab::Note);
    f.show(InspectorTab::Track);
    f.notes(0, 0); // letting go of the notes leaves a tab picked by hand alone
    CHECK(f.tab() == InspectorTab::Track);
}

TEST_CASE("Inspector sections: folds are remembered in the patch") {
    EditorState s;
    CHECK(s.inspector.sectionOpen("Playback", true));
    CHECK_FALSE(s.inspector.sectionOpen("Devices", false));
    s.inspector.setSection("Playback", false);
    s.inspector.setSection("Devices", true);
    json::Ref saved(s.toJson());
    EditorState back = EditorState::fromJson(saved.get());
    CHECK_FALSE(back.inspector.sectionOpen("Playback", true));
    CHECK(back.inspector.sectionOpen("Devices", false));
    CHECK(back.inspector.sectionOpen("Content", true));
}

TEST_CASE("a level slider catches at 0 dB in a small share of its travel, and less in a fine drag") {
    float zero = kZeroDbFaderPos;
    // A 55 px slider in a track header: one pixel off 0 dB is already free, so small levels can be set.
    CHECK(catches(zero + 0.9f / 55, zero, 55, 1));
    CHECK_FALSE(catches(zero + 1.2f / 55, zero, 55, 1));
    // A long fader never holds for more than 6 px.
    CHECK(catches(zero + 5.f / 600, zero, 600, 1));
    CHECK_FALSE(catches(zero + 7.f / 600, zero, 600, 1));
    // Fine: a tenth of it.
    CHECK_FALSE(catches(zero + 0.2f / 55, zero, 55, 0.1f));
}

TEST_CASE("points of a curve that stand close together count as a crowd") {
    auto spacing = [](const std::vector<float>& x, size_t i) {
        return crowding(i, x.size(), [&](size_t k) { return x[k]; });
    };
    std::vector<float> wobble;
    for (int k = 0; k < 40; k++)
        wobble.push_back(float(k) * 1.5f);
    CHECK(spacing(wobble, 0) == doctest::Approx(1.5f));
    CHECK(spacing(wobble, 20) == doctest::Approx(1.5f));
    CHECK(spacing(wobble, 39) == doctest::Approx(1.5f));
    CHECK(spacing({0, 2, 4, 6, 8}, 4) == doctest::Approx(2));

    // A few points, however close, can each be aimed at, and so can a step: two points on one place.
    CHECK(spacing({10, 12, 14, 16}, 1) > 1000);
    CHECK(spacing({0, 2, 4, 4, 6, 8, 10}, 3) > 1000);
    CHECK(spacing({0, 40, 80, 120, 160, 200, 240}, 3) == doctest::Approx(40));
    CHECK(spacing({}, 0) > 1000);
}
