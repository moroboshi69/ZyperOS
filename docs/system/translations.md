# Translations

ZyperOS is in eleven languages, and its words get to a screen in a different way in each part of it. This page says where the words of each part are, what makes them from their source, and which check holds each. [Translate ZyperOS](../contributing/translate.md) has the translator's side: how to fix a translation and how to add a string.

## The eleven languages

English, 简体中文, Español, Português (Brasil), Français, Deutsch, 日本語, Italiano, Tiếng Việt, 한국어 and Русский, in that order wherever they are listed. Their codes are `en`, `zh-Hans`, `es`, `pt-BR`, `fr`, `de`, `ja`, `it`, `vi`, `ko` and `ru`.

English is the source of every translation.

Each part keeps its own list of them:

| Part | Its list |
|---|---|
| The launcher, and the pages the handheld serves | `LANGS` in `tools/i18n.py` |
| The website and these docs | `site/i18n/languages.json` |
| The Board | `LANGS` in `portal/src/i18n.js` |
| ZyperOS Installer for Android | The `values` folders in `android/app/src/main/res/` |

## The launcher

Every word a player reads is a block in `res/strings/`, with one line for each language.

```sh title="Terminal"
make strings
```

It runs `tools/i18n.py`, which writes the IDs to `src/i18n_ids.h` and the words of the handheld's web pages to `res/web/i18n/`. Each build also writes the words as tables into `src/i18n_tables.c`, which is never committed. So the words are compiled into the launcher, and it loads no language file when it runs.

- **`T(S_MENU_LANGUAGE)`** is the string in the language that is on. A string from `T()` lasts as long as the program: keep it, never free it.
- **A count** has two forms, one and many. `TN()` picks between them. Chinese, Japanese, Vietnamese and Korean have one form.
- **`%d` and `%s`** are not checked by the compiler in a translated string. `make check-strings` holds every language to English's.

### Which language is on

The language is the setting `language` of the handheld's database, and English until someone picks another. The first step of the tutorial asks for it, and **Language** in **MENU** changes it later. A change shows at once: the launcher takes the other table, opens the fonts that language needs, and starts Diatom again.

The launcher writes the language to two more places on the card:

- **A file named `language`** under `.userdata/`. When the database cannot be read and is made again, the language comes back from this file.
- **`zylang` in `theme.txt`** on the boot partition, for the pictures that show before the launcher runs.

### A language that does not exist

`tools/desk --lang xx` shows a language made from English: every string about 40% longer, with accents, in brackets. A text that does not fit there will not fit in a real language. A build for your computer also prints a line when a string is cut or drawn off the screen, and `make check-i18n-shots` fails on one, in every language and on every handheld's screen.

## Fonts follow the text

The launcher uses Lexend for Latin text, including Vietnamese, and Inter for Russian. Chinese, Japanese and Korean each have a separate font set. The launcher opens each set on first use.

A line can have characters that the font it was asked in lacks: a game named in Japanese, in an English menu. The launcher then draws the line in the first of its sets that has them all. `make check-cjkface` holds that.

`make check-strings` fails when a string has a character that its language's fonts lack. For Chinese and Japanese, whose fonts are cuts with only the characters ZyperOS writes, `make cjk-font` then makes the cut again. [design/DESIGN.md](../../design/DESIGN.md) has the fonts in its section on type.

## Before the launcher runs

The first pictures of a start are drawn by plastron's splash, which has no font. Its words are pictures that a tool made before, one for each language:

| Words | From the strings | Made by |
|---|---|---|
| The line of a first start, and of an update | `boot.setup` and `boot.update` | `design/tools/genfirststart.py` |
| A slow start, its steps, and the check of the card | `boot.slow` and the strings beside it | `design/tools/genbootslow.py` |
| Files of the maker that a TrimUI card lacks | The `boot.closed` strings | `design/tools/genclosed.py` |

The splash knows the language from `zylang`: the boot loader reads it from `theme.txt` and gives it to the kernel's command line. A new card has none, and starts in English.

A change to one of these strings needs its tool run again and the pictures committed. `make check-genbootslow` holds the slow start's. For the two others, run `make check-genfirststart` and `make check-genclosed` yourself: they need Pillow. The step on a card without the maker's files names a button of ZyperOS Installer. It has the word that the Installer has in that language (`installer/ui/lang`), and `check-lang.mjs` compares the two.

## Diatom has no words

Diatom has no font and draws no words. For a notice over a game, the launcher draws the words into a picture, and Diatom shows the picture. [How a game starts](game-start.md) has the socket between the two.

Diatom does get the language, as `--language`, for the cores alone: a core with a menu or options of its own can show them in it.

## The pages the handheld serves

Use `web.` IDs for File Transfer, `play.` for ZyperNet's page for a guest and `watch.` for Share Screen.
`make strings` writes one file per language in `res/web/i18n/`.
The handheld serves the file for its selected language.

For [ZyperNet](zypernet.md), edit the **Multiplayer** menu in `res/strings/multiplayer.txt`.
The **Host** and **Join** labels come from `res/strings/link.txt`.
The same file has the words about the other players: their names, and the notices as one joins or leaves.

Edit `res/strings/play.txt` for shared controls and `res/strings/play_n64.txt` for Nintendo 64.
Nintendo DS uses `res/strings/play_ds.txt` and `res/strings/play_ds_loading.txt`.

Edit the browser labels for **Standard**, **Overlay** and **Screen Only** in `res/strings/play_display.txt`.

## The website, these docs and the Board

- **The website and these docs** have tables of English text to translation, in `site/i18n/`. A text with no translation shows in English. `make check-blog` holds the site's and `make check-docs` these docs'. [Translate these pages](../contributing/translate.md#translate-these-pages) has the docs' tables.
- **The Board** has one file for each language in `portal/src/i18n/`, with the English text as the key. Its test fails on a key that a language lacks, on a key that no code uses, and on a value in braces that a translation lost. `make check-board` runs it, and needs Node 22. What people post stays as they wrote it.

## The installers

ZyperOS Installer for Android is translated, in the `values` folders of `android/app/src/main/res/`. Its strings are its own, with the glossary's terms. ZyperOS Installer for a computer is in English only.

## For your change

- **A new string, or a changed one:** [Translate ZyperOS](../contributing/translate.md) says how. It comes with all eleven languages, and `make check-strings` holds it.
- **A string that the splash draws** (its ID begins with `boot.`): run its tool again and commit the pictures.
- **A new word on the Board:** add it to the ten translation files of `portal/src/i18n/`, as [portal/src/i18n/README.md](../../portal/src/i18n/README.md) says.
- **A text that must fit a narrow place:** look at it with `tools/desk --lang xx` before you ask for a review.
- **A new language** is not one column. Each list above gets it, every string gets its line, `res/strings/GLOSSARY.md` gets its terms, a script that Lexend does not write needs its own fonts, and the splash needs its pictures. Post it on the Board first.
