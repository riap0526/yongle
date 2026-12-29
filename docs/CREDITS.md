# Credits

Back to the [README](../README.md).

*Emperor: Rise of the Middle Kingdom* was made by BreakAway Games and Impressions Games and published by Sierra. Yongle would not exist without them, or without the people and projects on this page.

## Programs and projects

Yongle uses code from:

- **[Augustus](https://github.com/Keriew/augustus)** (AGPL-3.0): the code that makes smooth scrolling start and stop gently (`core/speed.c`, see `third_party/augustus/`). Its display scale, game speed, settings, hotkeys and pause menu were also the models for ours.
- **[Julius](https://github.com/bvschaik/julius)** (AGPL-3.0): the code that packs and unpacks the data in saved games (`core/zip.c`, see `third_party/julius/`). We also studied how it draws the city and keeps time.
- **Libraries**: [SDL3](https://github.com/libsdl-org/SDL) (zlib), [Dear ImGui](https://github.com/ocornut/imgui) (MIT), [MinHook](https://github.com/TsudaKageyu/minhook) (BSD-2-Clause), and miniz and stb (public domain, the copies in SDL and Dear ImGui). Their licenses are in [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).

We learned from these projects, but use no code from them:

- **[OpenRCT2](https://github.com/OpenRCT2/OpenRCT2)**: the approach of starting inside the original program and replacing it step by step.
- **[Akhenaten](https://github.com/dalerank/Akhenaten)**: its description of the `.sg3` image format, which helped us read the game's own images.
- **[zeus-qol](https://github.com/andrehamon/zeus-qol)**: how its improvements for Zeus are structured, its map scaling and its picture of the whole city.
- **[ZeusTools](https://github.com/Remilia-D/ZeusTools)**: its author found the bug in the original game that stops some animations after Windows has run for about 25 days without a restart.

The icon is a Yongle Tongbao, a coin issued by the Yongle Emperor of the Ming dynasty, drawn by a small program. Its characters come from the Noto Serif CJK font (SIL OFL). No AI image generator was used.

## Translators

Yongle doesn't come with a language pack yet. When it does, the `CREDITS.txt` file in each pack will say who translated it and which parts have been checked. With a language pack installed, you can also see the names in the game: Options > General > *Credits*.

If you would like to translate Yongle into your language, see [Making a language pack](LANGUAGE_PACKS.md).

## Bug reports and suggestions

Thank you to everyone who has given us feedback, suggested an idea or reported a bug. Many of the features and fixes in Yongle began that way. We would especially like to thank:

- **Reddit**: grandmapilot, Kaduu01, safetymoose7, Atharaphelun, cxnpmn, TheAccursedHamster, Zer0_1Sum, SkyeMreddit

If you have also sent us feedback and would like to be on this list, or if you would like us to change or remove your name, please tell us on GitHub.
