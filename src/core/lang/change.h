// The language changed while the game runs ([ui] language, core/lang/setting.h). The player's choice is only noted when it is
// made: the options window is still open then, with its texts in the old language. The change is made at the start of a
// pass of the game's loop, once the game layer says that nothing on the screen holds a text (Game::ready).
//
// The order: the language is read and checked beside the one in use (core/lang/pack.h Prepare; not usable: nothing
// changes); what the game holds is kept; our own texts change; the game's two functions load its files again; what was
// made of the old texts is made again (Game::rebuilt). lang_load frees the old buffers before it loads; their
// pointers are cleared first, so that it does not: whoever still holds an old text shows it, and what the game held can be
// put back whole. A change costs the game about 1.4 MB (Zeus), 0.9 MB (Emperor), which stay taken.
//
// Failure: a load that fails or faults is undone (everything as it was, in one language), then English is loaded the same
// way and the setting set to it. When that fails too, the language before stays. After a fault the language is not changed
// any more in this run. So at every exit the game's texts, ours and the files the game would open are of one language.
//
// A language whose own fonts had an error (core/lang/font_text.h) is changed to English the same way at the next pass that
// allows it.
//
// Threads: the game thread.
#pragma once

#include "core/lang/originals.h"
#include "core/lang/pack.h"

namespace core::lang::change {

// Where the game keeps what its two functions load (core/lang/hooks.h), the same layout in both games.
struct Memory {
    Memory(unsigned long text, unsigned long messages, unsigned long textIndex, unsigned long messagesIndex,
           unsigned long events, unsigned long eventNames)
        : text(text), messages(messages), textIndex(textIndex), messagesIndex(messagesIndex), events(events),
          eventNames(eventNames)
    {
    }
    unsigned long text, messages;           // the pointers to the two buffers
    unsigned long textIndex, messagesIndex; // read into in place: 0x1f5c bytes (the index and the file's start), 0x13898
    unsigned long events;                   // keyed_text_load's object: names, sentences, their text, count, 0
    unsigned long eventNames;               // its table of names
};

struct Game {
    using Ready_fn = bool (*)();
    using Rebuilt_fn = void (*)();

    Game(const GameFiles &files, const char *text, const char *messages, const char *events, const Memory &memory,
         const originals::Names &names, Ready_fn ready, Rebuilt_fn rebuilt)
        : files(files), text(text), messages(messages), events(events), memory(memory), names(names), ready(ready),
          rebuilt(rebuilt)
    {
    }

    const GameFiles &files;
    const char *text, *messages, *events; // the names of its files; text: when it has not asked for one yet
    Memory memory;
    originals::Names names; // the texts that stay English in every language
    Ready_fn ready;     // no window of ours open, no box or message of the game that keeps a text while it is open
    Rebuilt_fn rebuilt; // after a change: what the game and the game layer made of the old texts, the screen drawn again
};

// After hooks::Attach. Without both hooks, or with the pretended language, a choice is not carried out: the setting goes
// back, and the player is told.
void Attach(const Game &game);

// At the start of a pass of the game's loop, before anything of ours that may end the pass.
void OnLoop();

// The offline tests: as Attach, whatever hooks there are; base: the folder with the files.
void AttachForTest(const Game &game, const char *base);

} // namespace core::lang::change
