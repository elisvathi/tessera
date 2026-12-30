#include "PasteActions.hpp"

#include "../../model/PasteNotes.hpp"
#include "../../module/TesseraModule.hpp"
#include "ClipActions.hpp"
#include "NoteClipboard.hpp"

namespace tessera::pasteActions {

void atOriginalTime(EditorContext& ctx, TrackId track, ClipId clip, int slot) {
    TesseraModule* m = ctx.module();
    const NoteClipboard& clipboard = NoteClipboard::get();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    if (!t || clipboard.empty())
        return;
    if (t->type == TrackType::Audio) {
        ctx.toast("Notes can't go on an audio track");
        return;
    }
    edits::NoteList notes = clipboard.pasteAt(0, [m] { return m->newId<NoteId>(); }, t);
    pasteNotes::Target target;
    target.track = track;
    target.clip = clip;
    target.slot = slot;
    pasteNotes::Result r =
        pasteNotes::atOriginalTime(m->song(), clipboard.origin(), std::move(notes), target, m->ids());
    if (r.already) {
        ctx.toast("These notes are already here: select another track to paste them there");
        return;
    }
    if (!r.command) {
        ctx.toast("No room for these notes on this track");
        return;
    }
    m->perform(std::move(r.command), NoteSelection{r.clip, r.notes});
    EditorState& state = ctx.state();
    clipActions::select(ctx, track, r.clip);
    if (r.instance.valid()) {
        state.clipSelection = {r.instance};
        state.songTarget = SongTarget::Clips;
    } else if (const Track* now = m->song().findTrack(track)) {
        clipActions::pickSlot(ctx, track, clipActions::slotOf(*now, r.clip));
    }
}

bool notesCopiedLast() { return NoteClipboard::get().newest() && !NoteClipboard::get().empty(); }

void onSelectedTrack(EditorContext& ctx) {
    const EditorState& state = ctx.state();
    int slot = state.songTarget == SongTarget::Slots ? clipActions::pickedScene(ctx) : -1;
    atOriginalTime(ctx, state.selectedTrack, ClipId(), slot);
}

} // namespace tessera::pasteActions
