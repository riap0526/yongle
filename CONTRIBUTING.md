# Contributing

Contributions are welcome. For anything beyond a small fix, please open an issue first to discuss it. To build and test, see [docs/BUILDING.md](docs/BUILDING.md).

## Code

- Keep the two layers apart: nothing game-specific (addresses, structures) in `src/core/`.
- `src/core/`, `proxy/` and `CMakeLists.txt` are shared with [Pericles](https://github.com/riap0526/pericles), our project for Zeus. Pericles doesn't have `src/games/emperor/`, so if shared code or a shared test needs a file from that folder, Pericles can no longer be built. You won't notice this when you build Yongle. Put tests that need those files in `src/games/emperor/`.
- Every hook must check the game's bytes before installing and fall back to the original behavior on failure.
- If a feature fails while the game is running, it should switch itself off, write the reason to the log and let the original game's code take over. `Guarded` in `src/core/diag/guard.h` switches it off and logs the error, but the code that calls it still has to go back to what the original game does.
- A feature that is off or not in use shouldn't do any work in the background, such as running a timer.
- Before you call one of the game's functions, check its calling convention in the disassembly, because a decompiler can get it wrong. A call with the wrong one can crash the game.
- Don't change the game's state from a timer or while the window is being painted. Do it from the game's main loop.
- Run the offline tests before submitting.

## Saves and settings

- Display and interface features must not change the city in a saved game.
- The original game must still work after `ddraw.dll` is removed. It can't open our `.svx` saves, but it must be able to open its own saves and the `.sav` files that Yongle exports.
- New settings go in `emperor_engine.ini`. In the game's own settings file, only write values that the original game understands.

## Text, images and other people's work

- Players should be able to translate every text that you add to the game. Write whole sentences, and give each text a key, as explained in `src/core/lang/strings.h`. Text is UTF-8, so one letter can be more than one byte.
- Never add files from the game (art, text, data) or derived from them to the repository. A translation that you made yourself is the exception: see [Making a language pack](docs/LANGUAGE_PACKS.md) for what it needs.
- No AI-generated or AI-upscaled images (backgrounds, artwork, interface graphics): the project keeps the original art style, so such contributions will not be accepted.
- If you want to add a library or include code from another project, please open an issue first so that we can check the license.
- By contributing you agree that your contribution is licensed under the AGPL-3.0. Translations are released under CC0 1.0 instead.

## What happens to your pull request

We review pull requests on GitHub, but we can't use the merge button. The public code is exported from a private repository, and the next export would overwrite the merge. When your pull request is ready, we copy the changes to the private repository, test them there, sometimes make small adjustments, and publish them with a later version. Then we close the pull request. You will be listed as a co-author of the public commit.
