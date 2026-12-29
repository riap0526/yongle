# Roadmap

Back to the [README](../README.md). Plans change with what players report; ideas are welcome as a feature request.

## Next version

What we expect in the next release. It is not final and may change.

- **A bigger window for loading, saving and deleting games**, with more saves on screen, sorting and a filter box.
- **Larger cities**, past the original game's limit of 4,000 buildings. Saves will be in Yongle's own format, and you can export them for the original game.

## Planned

For later releases. The order is not decided yet.

- **A display scale for the interface only**, so the city can stay at its own size.
- **Extra keys** that the original game doesn't have, such as undo.
- **A preview of the saved city** in the load and save windows.
- **Gameplay quality-of-life options** in the Options window, chosen with players' feedback.

## Longer term

- **Localization**: language packs work now for Western European languages and for Chinese, and [anyone can make one](LANGUAGE_PACKS.md). Next are a simpler format for translating the game's own text, support for more languages, such as Polish and Greek, and typing player names in Chinese. We also plan to let you use the speech and the videos from your own copy of the game in another language.
- Fixing the original's bugs; better support for custom scenarios.
- Smoother movement of people and animations between simulation steps.
- Eventually, a **reimplementation** that no longer needs the original executable.

## Done

- **v0.1.0**: the game in a borderless full-screen window or a resizable window at any resolution, laid out for the screen; display scale and *Auto*; frames at the monitor's refresh rate; full-screen pictures and the China map at their own size; pixel-smooth scrolling; steady game speed; the in-game Display options; the settings panel; screenshots and problem reports.
- **v0.1.1**: full screen covers the whole screen on GOG installs.
- **v0.1.2**: Direct3D 9 when the Steam overlay is in the game, screenshots without freezes, no more jumping city when the computer cannot keep up, more diagnostics in the log.
- **v0.1.3**: smoother frame pacing and a higher frame rate on both renderers (Yongle's own work and the graphics driver run on other processor cores, while the game keeps the single core its compatibility settings give it); `renderer = auto` back to Direct3D 11 for everyone, since Steam's FPS counter no longer makes it stop for seconds at a time; screenshots no longer slow the game down; display options for the loading screens, the menus and the China map's backdrop; output scaling (sharp, nearest, smooth) in Display options, without a restart; music and sounds pause when you switch to another program; ambient sounds at a steady rate whatever the resolution; clicks on the sidebar or the top bar no longer reach the city.
- **v0.2.0**: Options in the game's own style (the game's options and Yongle's in one window, F6); key rebinding with two keys per action; Esc closes windows and opens a Pause menu; city zoom with the mouse wheel; full city and minimap screenshots; the display scale for every screen; master volume; the game's unused nature sounds; Yongle's files where it can always write them; skipping the intro movie; full screen no longer pushed up by the compatibility setting of GOG installs.
- **v0.2.1**: drag scrolling with the middle mouse button; the edge scrolling width; difficulty and auto defend in Options; a black frame for the menus; nature sounds played the way the game designed them; steady scroll speeds; a notice for other versions of the game; fixes for the empire map at 768 pixels high, odd resolutions, Esc and changing the resolution.
- **v0.3.0**: game speed, pause and info below the side panel; colorblind mode for the building preview; new messages keep coming when the message list is full; Check for updates in Options; several messages at once in the side panel's message box; clearer speed settings; the top menus clickable across the whole row.

See [CHANGELOG.md](../CHANGELOG.md) for each release in detail.
