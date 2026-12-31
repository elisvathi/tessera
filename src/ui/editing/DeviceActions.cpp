#include "DeviceActions.hpp"

#include "../../model/DeviceCommands.hpp"
#include "../../model/LaneModulators.hpp"
#include "../../model/Modulators.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../model/Playheads.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../interaction/DeviceTags.hpp"
#include "../widgets/DeviceIcons.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/Menus.hpp"
#include "../widgets/SearchList.hpp"
#include "ClipActions.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::deviceActions {

namespace {

TesseraModule* moduleOf(EditorContext& ctx) { return ctx.module(); }

std::string trackName(const Song& song, TrackId id) {
    const Track* t = song.findTrack(id);
    return t ? t->name : "Track";
}

/// Groups in the order the browser lists them.
template <typename Type>
std::vector<SearchItem> itemsOf(int count, const std::function<void(Type, int)>& pick) {
    std::vector<SearchItem> items;
    // Groups in the order a musician thinks of them; any other group follows.
    std::vector<std::string> order = {"Source", "Pitch", "Rhythm", "Feel", "Motion", "Notes", "Hand"};
    for (int t = 0; t < count; t++) {
        const devices::TypeInfo& info = [&]() -> const devices::TypeInfo& {
            if constexpr (std::is_same_v<Type, DeviceType>)
                return devices::deviceInfo(Type(t));
            else
                return devices::modulatorInfo(Type(t));
        }();
        if (std::find(order.begin(), order.end(), info.group) == order.end())
            order.push_back(info.group);
    }
    for (const std::string& group : order)
        for (int t = 0; t < count; t++) {
            const devices::TypeInfo& info = [&]() -> const devices::TypeInfo& {
                if constexpr (std::is_same_v<Type, DeviceType>)
                    return devices::deviceInfo(Type(t));
                else
                    return devices::modulatorInfo(Type(t));
            }();
            if (info.group != group)
                continue;
            Type type = Type(t);
            items.push_back({info.group, info.name, info.description, info.keywords,
                             [pick, type](int scope) { pick(type, scope); }, tags::iconOf(type)});
        }
    return items;
}

} // namespace

const Track* track(EditorContext& ctx) {
    TesseraModule* m = moduleOf(ctx);
    return m ? m->song().findTrack(ctx.state().selectedTrack) : nullptr;
}

bool stripOpen(EditorContext& ctx) {
    if (!ctx.state().deviceStrip)
        return false;
    const Track* t = track(ctx);
    if (!t)
        return false;
    return !shownDevices(ctx).empty() || !shownModulators(ctx).empty() || !t->devices.empty() ||
           ctx.state().stripOpenedFor == t->id.value || shownChain(ctx).isClip();
}

const Clip* shownNoteClip(EditorContext& ctx) {
    TesseraModule* m = moduleOf(ctx);
    const Track* t = track(ctx);
    const Clip* clip = m && t ? m->song().findClip(clipActions::shownClip(ctx, *t)) : nullptr;
    return clip && !clip->isAudio() ? clip : nullptr;
}

ChainOwner shownChain(EditorContext& ctx) {
    const Track* t = track(ctx);
    if (!t)
        return ChainOwner();
    const Clip* clip = shownNoteClip(ctx);
    if (clip && clip->usesOwnChain() && !ctx.trackChainOpened)
        return ChainOwner(clip->id);
    return ChainOwner(t->id);
}

const std::vector<Device>& shownDevices(EditorContext& ctx) {
    static const std::vector<Device> none;
    TesseraModule* m = moduleOf(ctx);
    const std::vector<Device>* devices = m ? devicesOf(m->song(), shownChain(ctx)) : nullptr;
    return devices ? *devices : none;
}

const std::vector<Modulator>& shownModulators(EditorContext& ctx) {
    static const std::vector<Modulator> none;
    TesseraModule* m = moduleOf(ctx);
    const std::vector<Modulator>* mods = m ? modulatorsOf(m->song(), shownChain(ctx)) : nullptr;
    return mods ? *mods : none;
}

void setStripOpen(EditorContext& ctx, bool open) {
    ctx.state().deviceStrip = open;
    const Track* t = track(ctx);
    ctx.state().stripOpenedFor = open && t ? t->id.value : 0;
}

const devices::ParamInfo* infoOf(const Song& song, const ParamRef& ref) { return settingInfo(song, ref); }

std::string paramName(const Song& song, const ParamRef& ref) {
    const devices::ParamInfo* p = infoOf(song, ref);
    std::string owner;
    if (ref.kind == ParamRef::Kind::Device) {
        if (const Device* d = findDevice(song, DeviceId(ref.owner)))
            owner = d->name.empty() ? devices::deviceInfo(d->type).name : d->name;
    } else if (ref.kind == ParamRef::Kind::Playhead) {
        if (const Playhead* p = findPlayhead(song, PlayheadId(ref.owner)))
            owner = p->name;
    } else if (const Modulator* m = findModulator(song, ModulatorId(ref.owner))) {
        owner = m->name;
    }
    return p ? owner + " · " + p->name : "(missing)";
}

std::string targetName(const Song& song, const Modulation& route) {
    switch (route.kind) {
    case Modulation::Kind::AutoChannel:
        return trackName(song, route.track) + " · AUTO " + std::to_string(route.channel + 1);
    case Modulation::Kind::RackKnob:
        return TesseraModule::targetName(route.knob);
    case Modulation::Kind::Param:
    default:
        return paramName(song, route.target);
    }
}

const char* targetIcon(const Song& song, const Modulation& route) {
    if (route.kind == Modulation::Kind::AutoChannel)
        return icons::dev::kCvOut;
    if (route.kind != Modulation::Kind::Param)
        return icons::dev::kKnob;
    const ParamRef& ref = route.target;
    if (ref.kind == ParamRef::Kind::Playhead)
        return tags::settingIcon(DeviceType::Playheads, ref.param);
    if (ref.kind == ParamRef::Kind::Modulator) {
        const Modulator* m = findModulator(song, ModulatorId(ref.owner));
        return m ? tags::settingIcon(m->type, ref.param) : icons::dev::kKnob;
    }
    const Device* d = ref.kind == ParamRef::Kind::Device ? findDevice(song, DeviceId(ref.owner)) : nullptr;
    // A Playheads device's own settings are not a playhead's.
    return d && d->type != DeviceType::Playheads ? tags::settingIcon(d->type, ref.param) : icons::dev::kKnob;
}

std::string whereName(const Song& song, const ModulatorPlace& place) {
    switch (place.level) {
    case ModLevel::Song:
        return "song";
    case ModLevel::Track:
        return "track";
    case ModLevel::Clip:
        return "clip";
    case ModLevel::Device:
    default: {
        const Device* d = findDevice(song, place.device);
        return d ? (d->name.empty() ? devices::deviceInfo(d->type).name : d->name) : "device";
    }
    }
}

NVGcolor colorOf(ModulatorId id) { return theme::modulatorColor(id.value); }

void setKnob(EditorContext& ctx, const ParamRef& ref, float value) {
    if (TesseraModule* m = moduleOf(ctx))
        m->perform(setParam(m->song(), ref, value));
}

void addDeviceTo(EditorContext& ctx, ChainOwner owner, DeviceType type, int index) {
    TesseraModule* m = moduleOf(ctx);
    if (!m || !devicesOf(m->song(), owner))
        return;
    m->perform(addDevice(m->song(), owner, type, index, m->ids()));
    ctx.state().mixerOpen = false;
    setStripOpen(ctx, true);
}

void addModulatorTo(EditorContext& ctx, const ModulatorPlace& place, ModulatorType type) {
    TesseraModule* m = moduleOf(ctx);
    ModulatorId added;
    CommandPtr command = m ? addModulator(m->song(), place, type, m->ids(), &added) : nullptr;
    if (!command)
        return;
    m->perform(std::move(command));
    ctx.state().mixerOpen = false;
    setStripOpen(ctx, true);
    openModulatorSettings(ctx, added);
}

/// A device's own name, or its type's name when it was never renamed.
static std::string shownName(const Device& d) { return d.name.empty() ? devices::deviceInfo(d.type).name : d.name; }

void openDeviceBrowser(EditorContext& ctx, ChainOwner owner, int index) {
    TesseraModule* m = moduleOf(ctx);
    const std::vector<Device>* chain = m ? devicesOf(m->song(), owner) : nullptr;
    if (!chain)
        return;
    const std::vector<Device>& devices = *chain;
    EditorContext* c = &ctx;
    std::function<void(DeviceType, int)> pick = [c, owner, index](DeviceType type, int) {
        addDeviceTo(*c, owner, type, index);
    };
    SearchListOptions options;
    options.placeholder = "Search devices: arp, delay, key…";
    if (index < 0 || index >= int(devices.size()))
        options.footer = devices.empty() ? "adds the first device" : "adds after " + shownName(devices.back());
    else if (index == 0)
        options.footer = "adds before " + shownName(devices.front());
    else
        options.footer = "adds after " + shownName(devices[size_t(index - 1)]);
    if (int(devices.size()) >= kMaxDevices)
        options.footer = owner.isClip() ? "this clip's chain is full (16 devices)" : "this track is full (16 devices)";
    openSearchList(itemsOf<DeviceType>(kDeviceTypeCount, pick), options);
}

void openBranchBrowser(EditorContext& ctx, PlayheadId playhead, int index) {
    TesseraModule* m = moduleOf(ctx);
    const Playhead* p = m ? findPlayhead(m->song(), playhead) : nullptr;
    if (!p)
        return;
    EditorContext* c = &ctx;
    std::function<void(DeviceType, int)> pick = [c, playhead, index](DeviceType type, int) {
        if (TesseraModule* mod = c->module())
            mod->perform(addBranchDevice(mod->song(), playhead, type, index, mod->ids()));
    };
    std::vector<SearchItem> items = itemsOf<DeviceType>(kDeviceTypeCount, pick);
    items.erase(std::remove_if(items.begin(), items.end(),
                               [](const SearchItem& i) { return i.group == std::string("Source"); }),
                items.end());
    SearchListOptions options;
    options.placeholder = "Search devices: arp, delay, key…";
    options.footer = "only " + p->name + " plays through it";
    if (int(p->branch.size()) >= kMaxBranchDevices)
        options.footer = p->name + "'s branch is full (" + std::to_string(kMaxBranchDevices) + " devices)";
    openSearchList(items, options);
}

void openModulatorBrowser(EditorContext& ctx, ChainOwner owner, DeviceId device, const ParamRef& target) {
    TesseraModule* m = moduleOf(ctx);
    const Song* song = m ? &m->song() : nullptr;
    // A knob's own chain: the clip's or the track's it belongs to, whichever is on show.
    if (song && target.valid() && ownerOf(*song, target).valid())
        owner = ownerOf(*song, target);
    const Clip* clip = song && owner.isClip() ? song->findClip(owner.clip) : nullptr;
    TrackId trackId = clip ? trackUsing(*song, clip->id) : owner.track;
    const Track* t = song ? song->findTrack(trackId) : nullptr;
    const std::vector<Device>* chain = song ? devicesOf(*song, owner) : nullptr;
    if (!t || !chain)
        return;
    // The chips name where the new modulator lives; the level decides what it can reach. A clip's own chain has its
    // own modulators instead of the track's.
    std::vector<ModulatorPlace> places = {{ModLevel::Song, TrackId(), DeviceId(), ClipId()}};
    SearchListOptions options;
    options.placeholder = "Search modulators: lfo, envelope, build…";
    options.scopes = {"Whole song"};
    if (clip) {
        places.push_back({ModLevel::Clip, t->id, DeviceId(), clip->id});
        options.scopes.push_back(clip->name.empty() ? "This clip" : clip->name);
    } else {
        places.push_back({ModLevel::Track, t->id, DeviceId(), ClipId()});
        options.scopes.push_back(t->name);
    }
    options.scope = 1;
    for (const Device& d : *chain) {
        places.push_back({ModLevel::Device, t->id, d.id, owner.clip});
        options.scopes.push_back(d.name.empty() ? devices::deviceInfo(d.type).name : d.name);
        if (d.id == device)
            options.scope = int(places.size()) - 1;
    }
    options.footer = "the chip: where it lives and what it reaches";
    if (target.valid()) {
        // Only where a modulator could reach the knob. The chip lit stays lit if it can; otherwise the first.
        Modulation route;
        route.target = target;
        int lit = options.scope, scope = 0, kept = 0;
        for (size_t i = 0; i < places.size(); i++) {
            if (!reachable(*song, places[i], ModulatorId(), route))
                continue;
            if (int(i) == lit)
                scope = kept;
            places[size_t(kept)] = places[i];
            options.scopes[size_t(kept)] = options.scopes[i];
            kept++;
        }
        if (kept == 0)
            return;
        places.resize(size_t(kept));
        options.scopes.resize(size_t(kept));
        options.scope = scope;
        options.footer = "moves " + paramName(*song, target) + " at +50%";
    }
    EditorContext* c = &ctx;
    std::function<void(ModulatorType, int)> pick = [c, places, target](ModulatorType type, int scope) {
        TesseraModule* mod = c->module();
        if (!mod || scope < 0 || scope >= int(places.size()))
            return;
        ModulatorId added;
        const ModulatorPlace& place = places[size_t(scope)];
        // A Curve for a setting turns it all the way, so a point's height is the setting's own value, and is named
        // after it.
        bool curve = type == ModulatorType::Curve && target.valid();
        CommandPtr command =
            curve ? animateWithCurve(mod->song(), place, target, curveName(mod->song(), target), std::nullopt,
                                     mod->ids(), &added)
                  : addModulator(mod->song(), place, type, mod->ids(), &added);
        if (!command)
            return;
        if (target.valid() && !curve) {
            // Made and connected as one undo step, each part on the song the part before left.
            Song work = mod->song();
            command->apply(work);
            Modulation route;
            route.target = target;
            route.amount = 0.5f;
            auto all = std::make_unique<CompoundCommand>("Modulate " + paramName(work, target));
            all->add(std::move(command));
            all->add(addRoute(work, added, route));
            command = std::move(all);
        }
        mod->perform(std::move(command));
        setStripOpen(*c, true);
        openModulatorSettings(*c, added);
    };
    openSearchList(itemsOf<ModulatorType>(kModulatorTypeCount, pick), options);
}

uint32_t freshRoll() { return rack::random::u32() | 1u; }

void openVariationTyping(EditorContext& ctx, DeviceId device, ModulatorId modulator, int32_t now) {
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Seed (1 to " + std::to_string(kMaxVariation) + ")"));
    EditorContext* c = &ctx;
    menu->addChild(
        new MenuTextField(std::to_string(variationNumber(now)), [c, device, modulator](const std::string& text) {
            TesseraModule* m = c->module();
            int value = std::atoi(text.c_str());
            if (!m || value < 1)
                return;
            value = std::min(value, int(kMaxVariation));
            CommandPtr command = modulator.valid() ? setModulatorVariation(m->song(), modulator, value)
                                                   : setDeviceVariation(m->song(), device, value);
            if (command)
                m->perform(std::move(command));
        }));
}

void openChanceMenu(EditorContext& ctx, DeviceId device, ModulatorId modulator) {
    TesseraModule* m = moduleOf(ctx);
    const Device* d = m && device.valid() ? findDevice(m->song(), device) : nullptr;
    const Modulator* mod = m && modulator.valid() ? findModulator(m->song(), modulator) : nullptr;
    if (!d && !mod)
        return;
    EditorContext* c = &ctx;
    int32_t now = d ? d->variation : mod->variation, number = variationNumber(now);
    bool own = d && !d->line.empty();
    auto set = [c, device, modulator](int32_t next) {
        TesseraModule* m2 = c->module();
        if (!m2)
            return;
        if (CommandPtr command = modulator.valid() ? setModulatorVariation(m2->song(), modulator, next)
                                                   : setDeviceVariation(m2->song(), device, next))
            m2->perform(std::move(command));
    };
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Random seed"));
    menu->addChild(menus::check(
        icons::dev::kShuffle, "New each pass", "", [now] { return now < 1; }, [set, number] { set(-number); }));
    menu->addChild(menus::check(
        icons::dev::kLatch, own ? "Custom pattern" : "Fixed", own ? "" : std::to_string(number),
        [now] { return now >= 1; }, [set, number] { set(number); }));
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::dev::kDice, own ? "Randomize pattern" : "Randomize", "", [c, set, device, own] {
        TesseraModule* m2 = c->module();
        const Device* line = own && m2 ? findDevice(m2->song(), device) : nullptr;
        // An Arpeggiator with its own line: the roll writes a new line in its place.
        if (line)
            m2->perform(setArpLine(m2->song(), device,
                                   chain::generatedLine(rack::random::u64(), int(line->line.size())),
                                   variationNumber(line->variation), "New line"));
        else
            set(int32_t(1 + (rack::random::u32() % uint32_t(kMaxVariation))));
    }));
    if (!own)
        menu->addChild(menus::item(icons::kEdit, "Set seed…", "",
                                   [c, device, modulator, now] { openVariationTyping(*c, device, modulator, now); }));
}

namespace {

/// Keep it for every track in `tracks`, as one undo step; null when nothing there was on New.
CommandPtr keepRolls(const Song& song, uint32_t roll, const std::vector<TrackId>& tracks) {
    auto all = std::make_unique<CompoundCommand>("Keep this variation");
    Song work = song;
    for (TrackId t : tracks)
        if (CommandPtr keep = keepRoll(work, t, roll)) {
            keep->apply(work);
            all->add(std::move(keep));
        }
    return all->empty() ? nullptr : std::move(all);
}

} // namespace

void offerKeepRoll(EditorContext& ctx, std::string text, uint32_t roll, const std::vector<TrackId>& tracks) {
    TesseraModule* m = moduleOf(ctx);
    if (!m || !keepRolls(m->song(), roll, tracks)) {
        ctx.toast(std::move(text));
        return;
    }
    EditorContext* c = &ctx;
    ctx.toast(std::move(text), "Keep it", [c, roll, tracks] {
        if (TesseraModule* mod = c->module())
            if (CommandPtr keep = keepRolls(mod->song(), roll, tracks))
                mod->perform(std::move(keep));
    });
}

void openModulatorBrowserAt(EditorContext& ctx, ModulatorPlace place) {
    TesseraModule* m = moduleOf(ctx);
    if (!m)
        return;
    SearchListOptions options;
    options.placeholder = "Search modulators: lfo, envelope, build…";
    options.footer =
        "adds to " + (place.level == ModLevel::Song ? std::string("the song") : whereName(m->song(), place));
    EditorContext* c = &ctx;
    std::function<void(ModulatorType, int)> pick = [c, place](ModulatorType type, int) {
        TesseraModule* mod = c->module();
        if (!mod)
            return;
        ModulatorId added;
        CommandPtr command = addModulator(mod->song(), place, type, mod->ids(), &added);
        if (!command)
            return;
        mod->perform(std::move(command));
        setStripOpen(*c, true);
        // The section it went into opens, so the new row shows.
        if (place.level == ModLevel::Song)
            c->state().songModsOpen = true;
        else if (place.level == ModLevel::Device)
            c->state().deviceModsOpen[place.device.value] = true;
        else
            c->state().trackModsOpen = true;
        openModulatorSettings(*c, added);
    };
    openSearchList(itemsOf<ModulatorType>(kModulatorTypeCount, pick), options);
}

const Device* playheadsDevice(EditorContext& ctx) {
    for (const Device& d : shownDevices(ctx))
        if (d.type == DeviceType::Playheads)
            return &d;
    return nullptr;
}

const Playhead* shownPlayhead(EditorContext& ctx) {
    const Device* d = playheadsDevice(ctx);
    if (!d || d->playheads.empty())
        return nullptr;
    for (const Playhead& p : d->playheads)
        if (p.id.value == ctx.state().selectedPlayhead)
            return &p;
    return &d->playheads.front();
}

void togglePlayheadOn(EditorContext& ctx, bool solo) {
    TesseraModule* m = ctx.module();
    const Playhead* p = shownPlayhead(ctx);
    if (!m || !p)
        return;
    if (solo)
        m->perform(setPlayheadSolo(m->song(), p->id, !p->solo));
    else
        m->perform(setPlayheadOn(m->song(), p->id, !playheads::isOn(*p)));
}

bool playheadPlaysNow(EditorContext& ctx, const Playhead& p) {
    TesseraModule* m = ctx.module();
    if (!m)
        return playheads::isOn(p);
    return m->liveKnob({ParamRef::Kind::Playhead, p.id.value, uint16_t(playheads::knob::kOn)}) >= 0.5f;
}

void setPlayheadValues(EditorContext& ctx, PlayheadId id, const std::vector<std::pair<int, float>>& values,
                       const std::string& name) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    Song work = m->song();
    auto all = std::make_unique<CompoundCommand>(name);
    for (auto [k, v] : values) {
        CommandPtr command = setParam(work, {ParamRef::Kind::Playhead, id.value, uint16_t(k)},
                                      devices::normalize(devices::playheadInfo().params[size_t(k)], v));
        if (command)
            command->apply(work);
        all->add(std::move(command));
    }
    if (!all->empty())
        m->perform(std::move(all));
}

namespace {

/// A playhead setting's shown value (a choice's index, a number in its units).
float playheadValue(const Playhead& p, int k) {
    return devices::display(devices::playheadInfo().params[size_t(k)], p.params[size_t(k)]);
}

const char* const kDirections[] = {"Forward", "Backward", "Ping-pong", "Freeze"};
const char* const kOrders[] = {"In order", "Outside in", "Inside out", "Odd then even", "Shuffle"};

} // namespace

std::string directionText(const Playhead& p) {
    using namespace playheads::knob;
    int order = int(playheadValue(p, kOrder));
    if (order > 0)
        return kOrders[std::clamp(order, 0, 4)];
    return kDirections[std::clamp(int(playheadValue(p, kDirection)), 0, 3)];
}

void openDirectionMenu(EditorContext& ctx, PlayheadId id) {
    TesseraModule* m = moduleOf(ctx);
    const Playhead* p = m ? findPlayhead(m->song(), id) : nullptr;
    if (!p)
        return;
    using namespace playheads::knob;
    int direction = int(playheadValue(*p, kDirection)), order = int(playheadValue(*p, kOrder));
    int step = int(playheadValue(*p, kOrderStep));
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Direction"));
    for (int d = 0; d < 4; d++)
        menu->addChild(menus::check(
            kDirections[d], "", [=] { return order == 0 && direction == d; },
            [c, id, d] { setPlayheadValues(*c, id, {{kDirection, float(d)}, {kOrder, 0}}, "Set direction"); }));
    menu->addChild(menus::separator());
    menu->addChild(menus::label("Steps in another order"));
    const std::vector<std::string>& steps = playheads::orderStepNames();
    for (int o = 1; o < 5; o++)
        menu->addChild(
            menus::submenu(kOrders[o], order == o ? steps[size_t(step)] + " ✓" : "", [=, &steps](rack::ui::Menu* sub) {
                sub->addChild(menus::label("Step size"));
                for (int s = 0; s < int(steps.size()); s++)
                    sub->addChild(menus::check(
                        steps[size_t(s)], "", [=] { return order == o && step == s; },
                        [c, id, o, s] {
                            setPlayheadValues(*c, id, {{kOrder, float(o)}, {kOrderStep, float(s)}}, "Set order");
                        }));
            }));
}

void showCurve(EditorContext& ctx, ModulatorId id) {
    // The curve is drawn under the notes: with the devices in their place, show the notes.
    if (ctx.devicesFillPane)
        setStripOpen(ctx, false);
    ctx.state().curveModulator = id.value;
    ctx.state().curveOpenedOn = ctx.state().selectedTrack;
    ctx.state().lowerLane = kCurveLane;
}

void openModulatorSettings(EditorContext& ctx, ModulatorId id) {
    TesseraModule* m = moduleOf(ctx);
    const Modulator* mod = m ? findModulator(m->song(), id) : nullptr;
    if (!mod)
        return;
    ctx.state().openModulator = id.value;
    if (mod->type == ModulatorType::Curve)
        showCurve(ctx, id);
}

void showModulator(EditorContext& ctx, ModulatorId id) {
    TesseraModule* m = moduleOf(ctx);
    ModulatorPlace place;
    const Modulator* mod = m ? findModulator(m->song(), id, &place) : nullptr;
    if (!mod)
        return;
    if (place.track.valid())
        ctx.state().selectedTrack = place.track;
    if (ctx.state().maximized == Pane::Top)
        ctx.state().maximized.reset();
    setStripOpen(ctx, true);
    openModulatorSettings(ctx, id);
}

bool curveShown(EditorContext& ctx, ModulatorId id) {
    return id.valid() && ctx.state().lowerLane == kCurveLane && ctx.state().curveModulator == id.value;
}

ModulatorId curveOn(const Song& song, const ParamRef& target) {
    ModulatorId found;
    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace&) {
        if (found.valid() || m.type != ModulatorType::Curve)
            return;
        for (const Modulation& r : m.routes)
            if (r.kind == Modulation::Kind::Param && r.target == target)
                found = m.id;
    });
    return found;
}

std::string curveName(const Song& song, const ParamRef& target) {
    std::string name = paramName(song, target);
    for (size_t at = name.find(" · "); at != std::string::npos; at = name.find(" · "))
        name.replace(at, std::string(" · ").size(), " ");
    if (target.kind == ParamRef::Kind::Playhead)
        if (const Playhead* p = findPlayhead(song, PlayheadId(target.owner)))
            if (const devices::ParamInfo* info = devices::playheadParamInfo(target.param))
                name = p->name + " " + info->name;
    return name;
}

void openPlayheadMenu(EditorContext& ctx, PlayheadId id) {
    TesseraModule* m = moduleOf(ctx);
    const Playhead* p = m ? findPlayhead(m->song(), id) : nullptr;
    if (!p)
        return;
    EditorContext* c = &ctx;
    auto run = [c](auto make) {
        if (TesseraModule* mod = c->module())
            mod->perform(make(mod->song(), mod));
    };
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(p->name));
    menu->addChild(new MenuTextField(p->name, [run, id](const std::string& name) {
        run([&](const Song& s, TesseraModule*) { return renamePlayhead(s, id, name); });
    }));
    int channel = p->channel;
    menu->addChild(menus::submenu(
        icons::kMidi, "Channel", channel == 0 ? "Each note's own" : std::to_string(channel),
        [run, id, channel](rack::ui::Menu* sub) {
            sub->addChild(menus::hint("Pick it on a Track Out to give this playhead its own sound"));
            for (int ch = 0; ch <= 16; ch++)
                sub->addChild(menus::check(
                    ch == 0 ? "Each note's own" : "Channel " + std::to_string(ch), "",
                    [channel, ch] { return channel == ch; },
                    [run, id, ch] {
                        run([&](const Song& s, TesseraModule*) { return setPlayheadChannel(s, id, ch); });
                    }));
        }));
    bool solo = p->solo;
    menu->addChild(menus::check(
        "Solo", "", [solo] { return solo; },
        [run, id, solo] { run([&](const Song& s, TesseraModule*) { return setPlayheadSolo(s, id, !solo); }); }));
    // On and the rarer settings, each its own choice list, with the same Modulate, automate… as the settings' tags on
    // the card.
    using namespace playheads::knob;
    menu->addChild(menus::separator());
    for (int k : {kOn, kNotes, kOnJump, kInvert, kLength, kFixedLength, kPath, kPathCycle}) {
        const devices::ParamInfo& info = devices::playheadInfo().params[size_t(k)];
        float now = k == kOn ? (playheads::isOn(*p) ? 1.f : 0.f) : playheadValue(*p, k);
        std::vector<std::string> choices =
            info.kind == devices::ParamInfo::Kind::Toggle ? std::vector<std::string>{"Off", "On"} : info.choices;
        ParamRef ref{ParamRef::Kind::Playhead, id.value, uint16_t(k)};
        bool curved = curveOn(m->song(), ref).valid();
        std::string shown = choices[size_t(std::clamp(int(now), 0, int(choices.size()) - 1))];
        menu->addChild(menus::submenu(info.name, curved ? shown + " ~" : shown, [=](rack::ui::Menu* sub) {
            for (int i = 0; i < int(choices.size()); i++)
                sub->addChild(menus::check(
                    choices[size_t(i)], k == kOn ? "Shift+M" : "", [now, i] { return int(now) == i; },
                    [c, run, id, k, i, name = std::string(info.name)] {
                        if (k == kOn)
                            run([&](const Song& s, TesseraModule*) { return setPlayheadOn(s, id, i == 1); });
                        else
                            setPlayheadValues(*c, id, {{k, float(i)}}, "Set " + name);
                    }));
            sub->addChild(menus::separator());
            sub->addChild(
                menus::item(icons::kAutomation, "Modulate, automate…", "", [c, ref] { openKnobMenu(*c, ref); }));
        }));
    }
    menu->addChild(
        menus::item(icons::kDraw, "Draw its path in the time map", "", [c] { c->state().lowerLane = kTimeMapLane; }));
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kDuplicate, "Duplicate", "", [run, id] {
        run([&](const Song& s, TesseraModule* mod) { return duplicatePlayhead(s, id, mod->ids()); });
    }));
    menu->addChild(menus::item(icons::kDelete, "Delete", "", [run, id] {
        run([&](const Song& s, TesseraModule*) { return removePlayhead(s, id); });
    }));
}

void openDeviceMenu(EditorContext& ctx, DeviceId id, std::function<void(rack::ui::Menu*)> view,
                    std::function<void(rack::ui::Menu*)> edit) {
    TesseraModule* m = moduleOf(ctx);
    TrackId trackId;
    const Device* d = m ? findDevice(m->song(), id, &trackId) : nullptr;
    if (!d)
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    // A device that was never renamed shows its type's name on its card; the menu shows the same.
    std::string shown = d->name.empty() ? devices::deviceInfo(d->type).name : d->name;
    menu->addChild(menus::label(shown));
    menu->addChild(new MenuTextField(shown, [c, id](const std::string& name) {
        if (TesseraModule* mod = c->module())
            mod->perform(renameDevice(mod->song(), id, name));
    }));
    bool on = d->on;
    menu->addChild(menus::item(icons::kPower, on ? "Switch off" : "Switch on", "", [c, id, on] {
        if (TesseraModule* mod = c->module())
            mod->perform(setDeviceOn(mod->song(), id, !on));
    }));
    ChainOwner chain = ownerOf(m->song(), id);
    menu->addChild(menus::item(icons::kWobble, "Add a modulator to this device…", "",
                               [c, chain, id] { openModulatorBrowser(*c, chain, id); }));
    view(menu);
    if (d->type == DeviceType::Playheads) {
        menu->addChild(menus::separator());
        // The settings every playhead shares, set once.
        const devices::TypeInfo& info = devices::deviceInfo(DeviceType::Playheads);
        for (int k = 0; k < int(info.params.size()); k++) {
            const devices::ParamInfo& p = info.params[size_t(k)];
            int now = int(devices::display(p, d->params[size_t(k)]));
            std::vector<std::string> choices = p.choices;
            if (choices.empty())
                for (int v = int(p.min); v <= int(p.max); v++)
                    choices.push_back(std::to_string(v) + " " + p.unit);
            int first = p.choices.empty() ? int(p.min) : 0;
            menu->addChild(menus::submenu(
                p.name, choices[size_t(std::clamp(now - first, 0, int(choices.size()) - 1))], [=](rack::ui::Menu* sub) {
                    for (int i = 0; i < int(choices.size()); i++)
                        sub->addChild(menus::check(
                            choices[size_t(i)], "", [now, i, first] { return now == i + first; },
                            [c, id, k, i, first, p] {
                                setKnob(*c, {ParamRef::Kind::Device, id.value, uint16_t(k)},
                                        devices::normalize(p, float(i + first)));
                            }));
                }));
        }
    }
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kReset, "Reset all settings", "", [c, id] {
        TesseraModule* mod = c->module();
        const Device* dev = mod ? findDevice(mod->song(), id) : nullptr;
        if (!dev)
            return;
        auto all = std::make_unique<CompoundCommand>(
            "Reset " + whereName(mod->song(), {ModLevel::Device, TrackId(), dev->id, ClipId()}));
        const devices::TypeInfo& info = devices::deviceInfo(dev->type);
        for (size_t k = 0; k < info.params.size(); k++)
            all->add(setParam(mod->song(), {ParamRef::Kind::Device, id.value, uint16_t(k)},
                              devices::defaultNormalized(info.params[k])));
        if (!all->empty())
            mod->perform(std::move(all));
    }));
    bool pitch = d->type == DeviceType::Transpose || d->type == DeviceType::Scale || d->type == DeviceType::Chord ||
                 d->type == DeviceType::Random;
    const Track* t = m->song().findTrack(trackId);
    if (pitch && t && t->type == TrackType::Drum) {
        bool affect = d->affectDrumLanes;
        menu->addChild(menus::check(
            "Change drum lanes", "", [affect] { return affect; },
            [c, id, affect] {
                if (TesseraModule* mod = c->module())
                    mod->perform(setDeviceDrumLanes(mod->song(), id, !affect));
            }));
    }
    menu->addChild(menus::separator());
    edit(menu);
}

void performChainEdit(EditorContext& ctx, CommandPtr command, const std::string& done, bool offerUndo) {
    TesseraModule* m = ctx.module();
    if (!m || !command)
        return;
    std::vector<ClipId> own;
    for (const auto& [id, clip] : m->song().clips)
        if (clip.hasOwnChain)
            own.push_back(id);
    m->perform(std::move(command));
    std::string text = done;
    for (ClipId id : own)
        if (const Clip* clip = m->song().findClip(id); clip && !clip->hasOwnChain) {
            text += (text.empty() ? "" : " · ") + (clip->name.empty() ? std::string("The clip") : clip->name) +
                    " plays through the track's devices again";
            break;
        }
    if (text.empty())
        return;
    if (!offerUndo) {
        ctx.toast(text);
        return;
    }
    // Only while it is still the last edit: the button never undoes something else.
    int at = APP->history->actionIndex;
    ctx.toast(text, "Undo", [at] {
        if (APP->history->actionIndex == at)
            APP->history->undo();
    });
}

void addDrift(EditorContext& ctx, const ParamRef& ref, bool bounce) {
    TesseraModule* m = moduleOf(ctx);
    if (!m)
        return;
    TrackId track = trackOf(m->song(), ref);
    const devices::ParamInfo* info = infoOf(m->song(), ref);
    if (!track.valid() || !info || info->max <= info->min)
        return;
    // A step is one key step or 1/16 for Pitch and Time, 10% for Length and Velocity; the drift goes four steps.
    float unit = info->kind == devices::ParamInfo::Kind::Integer ? 1.f : 10.f;
    float amount = 4 * unit / (info->max - info->min);
    std::vector<float> steps = bounce ? std::vector<float>{0, 0.25f, 0.5f, 0.75f, 1, 0.75f, 0.5f, 0.25f}
                                      : std::vector<float>{0, 0.25f, 0.5f, 0.75f, 1};
    // Each step is made on the song as the steps before left it: chain edits replace whole chains.
    Song work = m->song();
    auto all = std::make_unique<CompoundCommand>("Drift " + paramName(work, ref) + " per pass");
    auto step = [&](CommandPtr command) {
        if (command)
            command->apply(work);
        all->add(std::move(command));
    };
    ModulatorId mod;
    step(addModulator(work, {ModLevel::Track, track, DeviceId()}, ModulatorType::Steps, m->ids(), &mod));
    if (!findModulator(work, mod))
        return;
    step(renameModulator(work, mod, "Drift"));
    step(setSteps(work, mod, steps));
    const devices::TypeInfo& stepsInfo = devices::modulatorInfo(ModulatorType::Steps);
    step(setParam(work, {ParamRef::Kind::Modulator, mod.value, uint16_t(mods::knob::kStepCount)},
                  devices::normalize(stepsInfo.params[mods::knob::kStepCount], float(steps.size()))));
    step(setParam(work, {ParamRef::Kind::Modulator, mod.value, uint16_t(mods::knob::kStepPerPass)}, 1));
    Modulation route;
    route.target = ref;
    route.amount = std::clamp(amount, -1.f, 1.f);
    step(addRoute(work, mod, route));
    m->perform(std::move(all));
}

void newMotion(EditorContext& ctx, ClipId clip, const std::vector<NoteId>& notes) {
    TesseraModule* m = moduleOf(ctx);
    const Track* t = track(ctx);
    if (!m || !t || notes.empty())
        return;
    // Made on the song as the step before left it: the notes can only join a device that exists.
    Song work = m->song();
    DeviceId added;
    CommandPtr add = addDevice(work, t->id, DeviceType::Motion, -1, m->ids(), &added);
    if (!add) {
        ctx.toast("This track has no room for another device");
        return;
    }
    add->apply(work);
    std::string name = findDevice(work, added)->name;
    auto all = std::make_unique<CompoundCommand>("New " + name);
    all->add(std::move(add));
    all->add(setNotesMotion(work, clip, notes, added));
    m->perform(std::move(all));
    ctx.state().selectedDevice = added.value;
    setStripOpen(ctx, true);
}

void appendMotionItems(rack::ui::Menu* menu, EditorContext& ctx, ClipId clip, const std::vector<NoteId>& notes,
                       DeviceId current) {
    const Track* t = track(ctx);
    if (!t || notes.empty())
        return;
    EditorContext* c = &ctx;
    for (const Device& d : t->devices) {
        if (d.type != DeviceType::Motion)
            continue;
        DeviceId id = d.id;
        menu->addChild(menus::check(
            "Move with " + d.name, "", [current, id] { return current == id; },
            [c, clip, notes, id] {
                if (TesseraModule* mod = c->module())
                    mod->perform(setNotesMotion(mod->song(), clip, notes, id));
            }));
    }
    menu->addChild(menus::item(icons::kAdd, "New motion", "", [c, clip, notes] { newMotion(*c, clip, notes); }));
    if (current.valid())
        menu->addChild(menus::item(icons::kClear, "Leave motion", "", [c, clip, notes] {
            if (TesseraModule* mod = c->module())
                mod->perform(setNotesMotion(mod->song(), clip, notes, DeviceId()));
        }));
}

void openMotionMenu(EditorContext& ctx, ClipId clip, const std::vector<NoteId>& notes, DeviceId current) {
    if (!moduleOf(ctx) || notes.empty())
        return;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(notes.size() == 1 ? "1 note" : std::to_string(notes.size()) + " notes"));
    appendMotionItems(menu, ctx, clip, notes, current);
}

void openKnobMenu(EditorContext& ctx, const ParamRef& ref) {
    TesseraModule* m = moduleOf(ctx);
    if (!m)
        return;
    const Song& song = m->song();
    const devices::ParamInfo* p = infoOf(song, ref);
    const float* value = findParam(song, ref);
    if (!p || !value || !p->movable())
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(std::string(p->name) + " · " + devices::format(*p, *value)));
    float def = devices::defaultNormalized(*p);
    menu->addChild(menus::item(icons::kReset, "Reset to " + devices::format(*p, def), "double-click",
                               [c, ref, def] { setKnob(*c, ref, def); }));
    const Device* owner = ref.kind == ParamRef::Kind::Device ? findDevice(song, DeviceId(ref.owner)) : nullptr;
    if (owner && owner->type == DeviceType::Motion && p->kind != devices::ParamInfo::Kind::Toggle)
        menu->addChild(menus::submenu(icons::kMotion, "Drift per pass", "", [c, ref](rack::ui::Menu* sub) {
            sub->addChild(menus::item("Up a little each pass, 4 passes, then back down", "",
                                      [c, ref] { addDrift(*c, ref, true); }));
            sub->addChild(menus::item("Up a little each pass, 4 passes, then start again", "",
                                      [c, ref] { addDrift(*c, ref, false); }));
        }));
    menu->addChild(menus::item(icons::kEdit, "Type a value…", "", [c, ref] { openTyping(*c, ref); }));

    // Modulators that may reach this knob, and those already on it.
    std::vector<std::pair<ModulatorId, std::string>> can;
    std::vector<std::pair<ModulatorId, int>> on;
    forEachModulator(song, [&](const Modulator& mod, const ModulatorPlace& place) {
        Modulation route;
        route.target = ref;
        for (size_t k = 0; k < mod.routes.size(); k++)
            if (mod.routes[k].kind == Modulation::Kind::Param && mod.routes[k].target == ref)
                on.push_back({mod.id, int(k)});
        if (routeProblem(song, mod.id, route).empty())
            can.push_back({mod.id, mod.name + " (" + whereName(song, place) + ")"});
    });
    menu->addChild(menus::separator());
    menu->addChild(menus::submenu(icons::kWobble, "Modulate with", "", [c, ref, can](rack::ui::Menu* sub) {
        if (can.empty())
            sub->addChild(menus::hint("No modulator can reach this knob"));
        for (const auto& [id, name] : can)
            sub->addChild(menus::item(name, "+50%", [c, ref, id = id] {
                TesseraModule* mod = c->module();
                if (!mod)
                    return;
                Modulation route;
                route.target = ref;
                route.amount = 0.5f;
                mod->perform(addRoute(mod->song(), id, route));
            }));
        sub->addChild(menus::separator());
        // A device's knob: the new modulator lives on that device unless another chip is picked.
        DeviceId device = ref.kind == ParamRef::Kind::Device ? DeviceId(ref.owner) : DeviceId();
        sub->addChild(menus::item(icons::kAdd, "A new modulator…", "+50%",
                                  [c, ref, device] { openModulatorBrowser(*c, shownChain(*c), device, ref); }));
    }));
    if (!on.empty()) {
        menu->addChild(menus::submenu(icons::kDelete, "Remove modulation", "", [c, on](rack::ui::Menu* sub) {
            TesseraModule* mod = c->module();
            if (!mod)
                return;
            for (const auto& [id, index] : on) {
                const Modulator* mm = findModulator(mod->song(), id);
                if (!mm)
                    continue;
                char amount[16];
                snprintf(amount, sizeof(amount), "%+.0f%%", double(mm->routes[size_t(index)].amount) * 100);
                sub->addChild(menus::item(mm->name, amount, [c, id = id, index = index] {
                    if (TesseraModule* m2 = c->module())
                        m2->perform(removeRoute(m2->song(), id, index));
                }));
            }
        }));
    }
    // Automation (docs/DEVICES.md §1.3): a lane sets the knob while the song plays.
    menu->addChild(menus::separator());
    std::vector<FoundLane> lanes = lanesTurning(song, ref);
    if (!lanes.empty()) {
        LaneOwner owner = lanes.front().owner;
        AutomationId id = lanes.front().lane->id;
        menu->addChild(menus::item(icons::kAutomation, "Show its lane", owner.track.valid() ? "timeline" : "clip",
                                   [c, owner, id] { showLane(*c, owner, id); }));
    } else {
        TrackId trackId = trackOf(song, ref);
        if (!trackId.valid())
            if (const Track* t = track(ctx))
                trackId = t->id; // a song modulator's setting: the track on show
        const Track* t = song.findTrack(trackId);
        // A clip's own devices are automated in the clip, so the lane travels with them.
        ChainOwner chain = ownerOf(song, ref);
        ClipId clip = chain.isClip() ? chain.clip : t ? clipActions::shownClip(ctx, *t) : ClipId();
        auto* arranger = menus::item(icons::kAutomation, "Automate in the timeline",
                                     chain.isClip() ? "own devices: in the clip" : "",
                                     [c, ref, trackId] { automateKnob(*c, ref, LaneOwner::ofTrack(trackId)); });
        arranger->disabled = !trackId.valid() || chain.isClip();
        menu->addChild(arranger);
        auto* inClip = menus::item(icons::kAutomation, "Automate in this clip", "",
                                   [c, ref, clip] { automateKnob(*c, ref, LaneOwner::ofClip(clip)); });
        inClip->disabled = !clip.valid();
        menu->addChild(inClip);
    }
}

void openModulatorMenu(EditorContext& ctx, ModulatorId id, std::function<void(rack::ui::Menu*)> top) {
    TesseraModule* m = moduleOf(ctx);
    const Modulator* mod = m ? findModulator(m->song(), id) : nullptr;
    if (!mod)
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(mod->name));
    menu->addChild(new MenuTextField(mod->name, [c, id](const std::string& name) {
        if (TesseraModule* m2 = c->module())
            m2->perform(renameModulator(m2->song(), id, name));
    }));
    if (top) {
        top(menu);
        menu->addChild(menus::separator());
    }
    if (mod->type == ModulatorType::Curve) {
        menu->addChild(menus::item(icons::kAutomation, "Show its curve", "", [c, id] { showCurve(*c, id); }));
        menu->addChild(menus::item(icons::kJack, "CV out…", "", [c, id] { openCvOutMenu(*c, id); }));
    }
    menu->addChild(menus::item(icons::kTurnKnob, "Map to settings", "", [c, id] { c->mappingModulator = id.value; }));
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kDelete, "Remove", "", [c, id] {
        if (TesseraModule* m2 = c->module()) {
            performChainEdit(*c, removeModulator(m2->song(), id));
            if (c->state().openModulator == id.value)
                c->state().openModulator = 0;
            if (c->mappingModulator == id.value)
                c->mappingModulator = 0;
        }
    }));
}

void drawCurveIcon(NVGcontext* vg, rack::math::Rect r, int index, NVGcolor color, float width) {
    auto [bend, strength] = playheads::curveShape(index);
    nvgBeginPath(vg);
    for (int i = 0; i <= 20; i++) {
        double f = double(i) / 20;
        float x = r.pos.x + float(f) * r.size.x;
        float y = r.getBottom() - float(playheads::warp(bend, strength, f)) * r.size.y;
        if (i == 0)
            nvgMoveTo(vg, x, y);
        else
            nvgLineTo(vg, x, y);
    }
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, width);
    nvgLineJoin(vg, NVG_ROUND);
    nvgStroke(vg);
}

namespace {

/// The Curve setting's list: each shape drawn beside its name, the families apart.
void openCurveMenu(EditorContext& ctx, const ParamRef& ref, const devices::ParamInfo& info, int current) {
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(ref.param == playheads::knob::kSpeedCurve ? "Speed curve: how the speed rises and falls"
                                                                          : "Curve: how the repeats are spaced"));
    const std::vector<std::string>& names = playheads::curveNames();
    for (int i = 0; i < int(names.size()); i++) {
        if (i > 0 && playheads::curveShape(i).first != playheads::curveShape(i - 1).first)
            menu->addChild(menus::separator());
        float n = devices::normalize(info, float(i));
        menus::Row row;
        row.text = names[size_t(i)];
        row.picture = [i](NVGcontext* vg, rack::math::Rect r, NVGcolor ink) { drawCurveIcon(vg, r, i, ink, 1.3f); };
        row.checked = [i, current] { return i == current; };
        row.action = [c, ref, n] { setKnob(*c, ref, n); };
        menu->addChild(menus::row(std::move(row)));
    }
}

} // namespace

namespace {

/// The note curve slot that choice `i` of the setting at `ref` stands for, or -1: only a Note modulator's Follows has
/// them, after Velocity, Pitch, Release, Timbre and Pressure.
int followedSlot(const Song& song, const ParamRef& ref, int i) {
    if (ref.kind != ParamRef::Kind::Modulator || ref.param != mods::knob::kFollows || i < 5)
        return -1;
    const Modulator* m = findModulator(song, ModulatorId(ref.owner));
    return m && m->type == ModulatorType::Note ? i - 5 : -1;
}

/// The track whose note curves a modulator setting at `ref` hears; null for a song modulator.
const Track* trackOfModulator(const Song& song, const ParamRef& ref) {
    ModulatorPlace place;
    if (ref.kind != ParamRef::Kind::Modulator || !findModulator(song, ModulatorId(ref.owner), &place))
        return nullptr;
    return song.findTrack(place.track);
}

} // namespace

std::string choiceText(const Song& song, const ParamRef& ref, const devices::ParamInfo& p, int i) {
    int slot = followedSlot(song, ref, i);
    if (slot < 0)
        return p.choices.empty() ? std::string() : p.choices[size_t(std::clamp(i, 0, int(p.choices.size()) - 1))];
    const Track* t = trackOfModulator(song, ref);
    const NoteCurveDef* curve = t ? findNoteCurve(*t, slot) : nullptr;
    return curve ? curve->name : "Curve " + std::to_string(slot + 1) + " (none)";
}

void openChoiceMenu(EditorContext& ctx, const ParamRef& ref) {
    TesseraModule* m = moduleOf(ctx);
    if (!m)
        return;
    const devices::ParamInfo* p = infoOf(m->song(), ref);
    const float* value = findParam(m->song(), ref);
    if (!p || !value)
        return;
    EditorContext* c = &ctx;
    const Modulator* mod =
        ref.kind == ParamRef::Kind::Modulator ? findModulator(m->song(), ModulatorId(ref.owner)) : nullptr;
    // A switch that is really a choice of two (an LFO's polarity).
    if (mod && !tags::choiceOfTwo(mod->type, ref.param, true).empty()) {
        rack::ui::Menu* two = menus::open();
        two->addChild(menus::label("Polarity"));
        bool now = *value >= 0.5f;
        for (bool on : {true, false})
            two->addChild(menus::check(
                tags::choiceIcon(mod->type, ref.param, on), tags::choiceOfTwo(mod->type, ref.param, on), "",
                [now, on] { return now == on; }, [c, ref, on] { setKnob(*c, ref, on ? 1.f : 0.f); }));
        return;
    }
    if (p->kind != devices::ParamInfo::Kind::Choice)
        return;
    int current = int(devices::display(*p, *value));
    if (ref.kind == ParamRef::Kind::Playhead &&
        (ref.param == playheads::knob::kCurve || ref.param == playheads::knob::kSpeedCurve)) {
        openCurveMenu(ctx, ref, *p, current);
        return;
    }
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(p->name));
    const Track* t = trackOfModulator(m->song(), ref);
    for (size_t i = 0; i < p->choices.size(); i++) {
        // Only the note curves the track has are offered (the one chosen stays, so it can be seen).
        int slot = followedSlot(m->song(), ref, int(i));
        if (slot >= 0 && !(t && findNoteCurve(*t, slot)) && current != int(i))
            continue;
        float n = devices::normalize(*p, float(i));
        const char* icon = mod ? tags::choiceIcon(mod->type, ref.param, int(i)) : "";
        menu->addChild(menus::check(
            icon[0] ? icon : nullptr, choiceText(m->song(), ref, *p, int(i)), "",
            [current, i] { return current == int(i); }, [c, ref, n] { setKnob(*c, ref, n); }));
    }
}

void openTyping(EditorContext& ctx, const ParamRef& ref) {
    TesseraModule* m = moduleOf(ctx);
    if (!m)
        return;
    const devices::ParamInfo* p = infoOf(m->song(), ref);
    const float* value = findParam(m->song(), ref);
    if (!p || !value)
        return;
    EditorContext* c = &ctx;
    devices::ParamInfo info = *p;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(std::string(p->name) + (p->unit[0] ? std::string(" (") + p->unit + ")" : "")));
    char current[32];
    if (p->kind == devices::ParamInfo::Kind::Choice)
        snprintf(current, sizeof(current), "%s", devices::format(*p, *value).c_str());
    else
        snprintf(current, sizeof(current), "%g", std::round(double(devices::display(*p, *value)) * 100) / 100);
    auto* field = new MenuTextField(current, [c, ref, info](const std::string& text) {
        float n = -1;
        if (info.kind == devices::ParamInfo::Kind::Choice) {
            for (size_t i = 0; i < info.choices.size(); i++)
                if (info.choices[i] == text)
                    n = devices::normalize(info, float(i));
        } else {
            char* end = nullptr;
            double v = std::strtod(text.c_str(), &end);
            if (end != text.c_str())
                n = devices::normalize(info, float(v));
        }
        if (n >= 0)
            setKnob(*c, ref, n);
    });
    menu->addChild(field);
    APP->event->setSelectedWidget(field);
}

namespace {

/// Sends modulator `id` onto a new automation lane of `trackId`, as one undo step, and shows the lane. With `learn`,
/// the next knob touched in the rack is mapped to the lane.
void sendToNewLane(EditorContext& ctx, ModulatorId id, TrackId trackId, bool learn) {
    TesseraModule* m = moduleOf(ctx);
    const Track* t = m ? m->song().findTrack(trackId) : nullptr;
    const Modulator* mod = m ? findModulator(m->song(), id) : nullptr;
    if (!t || !mod)
        return;
    int output = freeLaneOutput(m->song(), trackId);
    if (output < 0) {
        ctx.toast("All 8 AUTO channels of " + t->name + " have a lane");
        return;
    }
    AutomationEnvelope lane = makeLane(m->newId<AutomationId>(), output, 0);
    // A lane waiting for a knob keeps its plain name, so the knob can name it.
    if (!learn)
        lane.name = mod->name;
    Song work = m->song();
    auto all = std::make_unique<CompoundCommand>("Send " + mod->name + " to a new lane");
    CommandPtr add = addLane(work, LaneOwner::ofTrack(trackId), lane);
    if (!add)
        return;
    add->apply(work);
    all->add(std::move(add));
    Modulation route;
    route.kind = Modulation::Kind::AutoChannel;
    route.track = trackId;
    route.channel = int8_t(output);
    route.amount = 1;
    CommandPtr send = addRoute(work, id, route);
    if (!send) {
        ctx.toast(routeProblem(work, id, route));
        return;
    }
    all->add(std::move(send));
    m->perform(std::move(all));
    ctx.state().showLaneRows(trackId.value, false);
    if (learn) {
        m->startLearn(trackId, lane.id);
        ctx.toast("Touch a knob in the rack: " + mod->name + " turns it through the new lane");
    }
}

/// The lanes of `trackId` that go out on an AUTO channel, each sending modulator `id` onto it, then "New lane".
void appendLaneItems(rack::ui::Menu* menu, EditorContext& ctx, ModulatorId id, TrackId trackId) {
    TesseraModule* m = moduleOf(ctx);
    const Track* t = m ? m->song().findTrack(trackId) : nullptr;
    const Modulator* mod = m ? findModulator(m->song(), id) : nullptr;
    if (!t || !mod)
        return;
    EditorContext* c = &ctx;
    for (const AutomationEnvelope& lane : t->automation) {
        if (!drivesOutput(lane))
            continue;
        int ch = lane.outputIndex;
        bool sent = std::any_of(mod->routes.begin(), mod->routes.end(), [&](const Modulation& r) {
            return r.kind == Modulation::Kind::AutoChannel && r.track == trackId && r.channel == ch;
        });
        std::string label = lane.name + "  (AUTO " + std::to_string(ch + 1) + ")";
        menu->addChild(menus::check(
            label, "", [sent] { return sent; },
            [c, id, trackId, ch, sent] {
                TesseraModule* m2 = c->module();
                if (!m2 || sent)
                    return;
                Modulation route;
                route.kind = Modulation::Kind::AutoChannel;
                route.track = trackId;
                route.channel = int8_t(ch);
                route.amount = 1;
                if (CommandPtr command = addRoute(m2->song(), id, route))
                    m2->perform(std::move(command));
                else
                    c->toast(routeProblem(m2->song(), id, route));
            }));
    }
    menu->addChild(
        menus::item(icons::kAdd, "New lane", "", [c, id, trackId] { sendToNewLane(*c, id, trackId, false); }));
}

} // namespace

void openCvOutMenu(EditorContext& ctx, ModulatorId id) {
    TesseraModule* m = moduleOf(ctx);
    ModulatorPlace place;
    const Modulator* mod = m ? findModulator(m->song(), id, &place) : nullptr;
    if (!mod)
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    // Everything that leaves Tessera goes through a lane: its AUTO jack, and the knobs it turns (DECISIONS §211).
    menu->addChild(menus::label("Send " + mod->name + " out through an automation lane"));
    TrackId knobTrack = place.level == ModLevel::Song ? (track(ctx) ? track(ctx)->id : TrackId()) : place.track;
    if (place.level == ModLevel::Song) {
        menu->addChild(menus::submenu(icons::kAutomation, "Lane of", "", [c, id](rack::ui::Menu* sub) {
            TesseraModule* m2 = c->module();
            if (!m2)
                return;
            for (const Track& t : m2->song().tracks) {
                TrackId tid = t.id;
                sub->addChild(
                    menus::submenu(t.name, "", [c, id, tid](rack::ui::Menu* s) { appendLaneItems(s, *c, id, tid); }));
            }
        }));
    } else {
        appendLaneItems(menu, ctx, id, place.track);
    }
    menu->addChild(menus::separator());
    auto* knob = menus::item(icons::kTurnKnob, "Knob in the rack, on a new lane…", "",
                             [c, id, knobTrack] { sendToNewLane(*c, id, knobTrack, true); });
    knob->disabled = !knobTrack.valid();
    menu->addChild(knob);
}

NVGcolor laneColor(const Song& song, const FoundLane& found) {
    if (found.lane && found.lane->color)
        return theme::track(found.lane->color);
    TrackId track = found.owner.track.valid() ? found.owner.track : clipActions::trackOf(song, found.owner.clip);
    const Track* t = song.findTrack(track);
    return t ? theme::track(t->color) : theme::colors().accent;
}

void automateKnob(EditorContext& ctx, const ParamRef& ref, LaneOwner owner) {
    TesseraModule* m = moduleOf(ctx);
    if (!m || !owner.valid())
        return;
    const Song& song = m->song();
    const devices::ParamInfo* info = infoOf(song, ref);
    if (info && !info->movable())
        return;
    const float* value = findParam(song, ref);
    if (!info || !value)
        return;
    using Kind = devices::ParamInfo::Kind;
    bool steps = info->kind == Kind::Choice || info->kind == Kind::Toggle || info->kind == Kind::Integer;
    AutomationEnvelope lane = makeKnobLane(m->newId<AutomationId>(), ref, paramName(song, ref), *value, steps, 0);
    CommandPtr command = addLane(song, owner, lane);
    if (!command)
        return;
    m->perform(std::move(command));
    showLane(ctx, owner, lane.id);
}

void showLane(EditorContext& ctx, LaneOwner owner, AutomationId lane) {
    TesseraModule* m = moduleOf(ctx);
    if (!m)
        return;
    if (owner.track.valid()) {
        if (ctx.state().maximized == Pane::Detail)
            ctx.state().maximized.reset();
        const AutomationEnvelope* l = findLane(m->song(), owner, lane);
        ctx.state().showLaneRows(owner.track.value, owner.track == m->song().master.id, l ? l->part : 0);
        return;
    }
    TrackId track = clipActions::trackOf(m->song(), owner.clip);
    if (track.valid())
        ctx.state().selectedTrack = track;
    ctx.state().selectedClip = owner.clip;
    ctx.state().lowerLane = lane.value;
    // A clip's lane is drawn under the notes: with the devices in their place, show the notes.
    if (ctx.devicesFillPane)
        setStripOpen(ctx, false);
}

} // namespace tessera::deviceActions
