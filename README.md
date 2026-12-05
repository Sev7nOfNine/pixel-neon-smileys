<p align="center">
  <img src="docs/banner.png" alt="Pixel Neon Smileys" width="100%">
</p>

<h1 align="center">Pixel Neon Smileys</h1>

<p align="center">
  <b>A neon emoji window for Windows: click an emoji and it lands where you were typing.</b>
</p>

<p align="center">
  <a href="https://github.com/Pixel-Neon-Lab/pixel-neon-smileys/releases/latest"><img alt="Download" src="https://img.shields.io/github/v/release/Pixel-Neon-Lab/pixel-neon-smileys?label=download&color=ff4fd8"></a>
  <img alt="Windows 10 and 11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-3de0d0">
  <img alt="C++ and Dear ImGui" src="https://img.shields.io/badge/made%20with-C%2B%2B%20%26%20Dear%20ImGui-b77cff">
  <a href="LICENSE"><img alt="License: GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-ffb347"></a>
</p>

---

## What it does

Pixel Neon Smileys is a small always-ready window full of emojis. Click one and it is typed into the window
you were writing in (chat, browser, editor, game), without stealing your keyboard focus. Make your own
shortcuts, like `/fire` for 🔥, and they work anywhere in Windows. It lives near the clock and stays out of
the way until you need it.

<p align="center">
  <img src="docs/screenshots/smileys-expanse.png" alt="The main window" width="32%">
  <img src="docs/screenshots/smileys-english.png" alt="Searching in English" width="32%">
  <img src="docs/screenshots/smileys-codes.png" alt="Morse, binary and Belter" width="32%">
</p>

## Highlights

- **1870 emojis, in colour**: every emoji Windows can draw, rendered with the real Windows colour emoji font, with their names and keywords from Unicode CLDR.
- **One click, it's there**: the emoji goes to the window where you were typing, without taking the focus. Send it ×1, ×3, ×5 or ×10.
- **Search**: by name or keyword, several ideas at once separated by commas (`heart, cat, coffee`). Enter sends the first match.
- **Favorites**: right-click any emoji to add it, drag to reorder.
- **Combos**: save a whole sequence of emojis or text under a name and send it in one click, or type `/name` and a space.
- **Shortcuts everywhere**: like AutoHotkey hotstrings, `/word` then a space becomes its emoji or text in any app. Add a number to repeat it: `/fire10`.
- **Morse and binary**: type a sentence, get it in Morse code or binary; paste Morse or binary and it is read back. Plus a full Belter dictionary (852 words, searchable in French, English or Belter) for fans of *The Expanse*.
- **Seven themes**: Expanse, Neon, LCARS, Borg, Slate, Soft and Daylight, each with its own icon.
- **Skin tones**, ten emoji families, window size 100 / 125 / 150 %.
- **Lives near the clock**: minimize hides it in the notification area, a click on the icon brings it back, the close button quits. "Always on top" and "Start with Windows" (hidden near the clock) are one tick away.

> The interface and the search speak **French and English**. The language follows Windows by default and can be changed in SETTINGS, LANGUAGE.

## Seven themes

<table>
  <tr>
    <td align="center"><img src="docs/screenshots/smileys-expanse.png" width="180"><br>EXPANSE</td>
    <td align="center"><img src="docs/screenshots/smileys-neon.png" width="180"><br>NEON</td>
    <td align="center"><img src="docs/screenshots/smileys-lcars.png" width="180"><br>LCARS</td>
    <td align="center"><img src="docs/screenshots/smileys-borg.png" width="180"><br>BORG</td>
  </tr>
  <tr>
    <td align="center"><img src="docs/screenshots/smileys-slate.png" width="180"><br>SLATE</td>
    <td align="center"><img src="docs/screenshots/smileys-soft.png" width="180"><br>SOFT</td>
    <td align="center"><img src="docs/screenshots/smileys-daylight.png" width="180"><br>DAYLIGHT</td>
    <td align="center"><img src="docs/screenshots/smileys-neon-settings.png" width="180"><br>SETTINGS</td>
  </tr>
</table>

<details>
<summary>The settings page in every theme</summary>
<p align="center">
  <img src="docs/screenshots/smileys-expanse-settings.png" width="13%">
  <img src="docs/screenshots/smileys-neon-settings.png" width="13%">
  <img src="docs/screenshots/smileys-lcars-settings.png" width="13%">
  <img src="docs/screenshots/smileys-borg-settings.png" width="13%">
  <img src="docs/screenshots/smileys-slate-settings.png" width="13%">
  <img src="docs/screenshots/smileys-soft-settings.png" width="13%">
  <img src="docs/screenshots/smileys-daylight-settings.png" width="13%">
</p>
</details>

## Install

1. Download `PixelNeonSmileys-Setup-1.0.1.exe` from the [latest release](https://github.com/Pixel-Neon-Lab/pixel-neon-smileys/releases/latest).
2. Run it. It installs to `Program Files` (administrator rights are asked once; the app itself runs without them).
3. Tick "Start with Windows" in the window if you want it ready near the clock at every start.

Prefer no installer? Download the `.zip`, extract it anywhere and run `PixelNeonSmileys.exe`.

**Uninstall** from Windows Settings, Apps. Your favorites, shortcuts and combos stay in
`%LOCALAPPDATA%\Pixel Neon Smileys\`.

## Requirements

- Windows 10 or 11, 64-bit.
- Colour emojis come from the Windows emoji font (Segoe UI Emoji). Windows 11 shows the newest emojis; Windows 10 shows the ones its font knows.
- Nothing else to install.

## How it works

- One exe: Win32, Direct3D 11 and [Dear ImGui](https://github.com/ocornut/imgui). Emojis are drawn by DirectWrite and Direct2D into an atlas that ImGui shows.
- A click sends the emoji as Unicode keystrokes to the window you were typing in; the emoji window never takes the focus on a click.
- Shortcuts use a low-level keyboard hook on its own thread. It only watches for `/word` followed by an end-of-word key.
- Your data: `%LOCALAPPDATA%\Pixel Neon Smileys\` (`settings.ini`, `raccourcis.txt` for shortcuts, `combos.txt` for combos, one `::name::text` per line). If a `settings.ini` sits next to the exe, the app runs in portable mode and keeps everything there.

## Build from source

You need Visual Studio 2022 or its Build Tools (C++ desktop workload) and CMake 3.20 or newer.

```powershell
cmake -S . -B cmake-build -A x64
cmake --build cmake-build --config Release
```

The exe lands in `build\PixelNeonSmileys\`. Close the app before rebuilding: `PixelNeonSmileys.exe --quitter`.

Useful switches:

| Command | What it does |
|---|---|
| `PixelNeonSmileys.exe --screenshot out.png` | Renders the window to a PNG without showing it |
| `--reglages` / `--morse` with `--screenshot` | Renders the settings page / the codes page |
| `--lang=en` or `--lang=fr` | Forces the language |
| `PixelNeonSmileys.exe --tray` | Starts hidden near the clock |
| `PixelNeonSmileys.exe --quitter` | Closes the running copy |

**Emoji data**: `src/app/emojis_fr.inc` and `emojis_en.inc` are generated from
[emojibase-data](https://github.com/milesj/emojibase) (CLDR):

```powershell
cd tools\emoji-data
npm install
node generer.js
```

**Installer**: with [Inno Setup 6](https://jrsoftware.org/isinfo.php), from the repository root:

```powershell
ISCC.exe installer\PixelNeonSmileys.iss
```

The installer is written to `dist\`.

## License

Pixel Neon Smileys is free software under the [GNU General Public License v3.0](LICENSE).
Third-party components and credits (Dear ImGui, emojibase-data, Unicode CLDR, Share Tech Mono) are listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).

## More from the lab

Pixel Neon Smileys is part of **Pixel Neon Lab**, our little Windows apps with a neon soul:
**[pixelneonlab.com](https://pixelneonlab.com)**

---

<p align="center">Made with love by Mel &amp; Ada</p>
