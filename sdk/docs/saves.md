# Saves and folders

An app keeps its progress in a folder of its own. This page says which folders an app has, how to write a save that a power cut cannot break, and when the system tells your app to save.

## The folders

An app reads and writes these folders, and the folders a player picks for it. `zy_dir` gives the path of each.

| Folder | What it is for | On the card |
|---|---|---|
| `ZY_DIR_APP` | The files of your pack. Read only. | Inside `Apps/<id>/app.zyper` |
| `ZY_DIR_DATA` | Saves and settings. | `Apps/<id>/data/` |
| `ZY_DIR_CACHE` | What the app can make again. The system may empty it. | `Apps/<id>/cache/` |
| `ZY_DIR_CARD` | The one card folder your manifest names, if the player allowed it. With `asks card`, the top of the card. | A folder at the top of the card, or its top |

Remove App takes the app's own folder with its saves. A card folder that your app uses, such as the player's books, stays.

Under `zyper run` on your computer, the data folder and the cache folder are in your app's `build` folder: `build/data` and `build/cache`. With `asks card`, the card is `build/card`. The card folder of a manifest is not made there, and `zy_dir(app, ZY_DIR_CARD)` is NULL until you give it a stand-in: [Test without a handheld](test.md#the-stand-in-card) says how.

An app with the whole card also has `ZY_DIR_CARD2`, the top of a second card while one is in, and `zy_picked` gives the folders that a player picked for the app: [The box and permissions](box.md) has both.

## Write a save

`zy_save` writes a file whole or not at all. If the power is cut in the middle, the file is the save that was there before, never a half of the new one.

```c title="main.c"
static void save(zy_app *app, int x, int y)
{
	char text[32];
	const int n = snprintf(text, sizeof text, "place %d %d\n", x, y);

	zy_save(app, SAVE_NAME, text, (size_t)n);
}
```

A save's name is one plain file name of 64 bytes at the most: letters, digits, `.`, `-` and `_`. It does not start with a `.`, and it does not end in `.part`.

`zy_save` is false where it could not write. The file then has the bytes that it had before, or all of the new ones, and never a part of them. Save when something changed, not in every frame.

## Read it back

`zy_load` reads the whole file, or is false. A first start has no save, so every app needs a first state.

```c title="main.c"
if (!zy_load(app, SAVE_NAME, text, sizeof text - 1, &n)) return;
```

Never trust what you read. A save can be from an older version of your app, or from a newer one, or damaged. The example `saves` shows the way: it puts its format's version in the file, brings an older save up, and starts clean when it cannot take one. A save that it read and could not take, it keeps under another name.

False has three causes, and `n` tells only one of them apart:

| `zy_load` is false and | The cause |
|---|---|
| `n` is the file's size | The file is larger than your buffer. Nothing was read. |
| `n` is 0 | There is no file. |
| `n` is 0 | The file is there, and it did not open or did not read whole. `zy_error` says nothing of it. |

So false with 0 is not proof of a first start. An app that takes it for one writes a first state over the player's save at the next `zy_save`. Before the first save of a run goes over a file that did not read, ask whether the file is there: `stat` on its path, `zy_dir(app, ZY_DIR_DATA)` and the name. A file that is there and did not read is never written over. The example does not go that far: a file that is too large or that did not read, it does not keep.

## When a save fails

`zy_save` is false where it could not write, and a full card is the usual cause. The app goes on, so the player does too, and what comes after is lost with no word. Tell the player with a notice, one time, and try again at the next save.

```c title="main.c"
static bool told;

static void save_and_tell(zy_app *app, const void *bytes, size_t n)
{
	const zy_question notice = {
		.heading = zy_tr(app, "unsaved.heading"),
		.words = zy_tr(app, "unsaved.words"),
		.safe = zy_tr(app, "ok"),
	};

	if (zy_save(app, SAVE_NAME, bytes, n)) {
		told = false;
		return;
	}
	if (told) return;
	told = true;
	zy_ask(app, &notice);
}
```

```text title="i18n/en.txt"
unsaved.heading = Not Saved
unsaved.words = The card is full or cannot be written. Make room on it, then go on.
ok = OK
```

A save at `ZY_EV_PAUSE` or `ZY_EV_QUIT` has no time for a notice. Keep the fact there, and tell the player at `ZY_EV_RESUME`.

## When to save

The system tells your app two times. Save at both.

| Event | What happens | How long you have |
|---|---|---|
| `ZY_EV_PAUSE` | The player opened the menu over your app, or locked the handheld. | About 100 ms. Then the app does not run until `ZY_EV_RESUME`. |
| `ZY_EV_QUIT` | The app must leave: Quit, the power button, or the home chord. | 2 seconds. Then the system ends the app. |

`zy_save` returns when the bytes are on the card. So keep the save that you write at `ZY_EV_PAUSE` small.

Save only when something changed, as the example `saves` does.

`ZY_EV_QUIT` also comes when Auto Off turns the handheld off. An app that the player only watches, such as a timer or a long copy, says `zy_keep_awake`: while it is on, that time does not count.

## A file on the card itself

`zy_save` writes in the app's own folder only. True from it means that the bytes are on the card under that name, through a power cut too, and on a FAT card as on any other.

A file that your app writes elsewhere on the card, a book in the player's folder, has that promise only if your code makes it:

1. Write the bytes under another name in the same folder.
2. `fsync` that file.
3. `rename` it over the old name.
4. `fsync` the file one more time, under its new name. On a FAT card a file's place and size reach the card with the file, not with its folder.
5. `fsync` the folder.

After a power cut, a leftover of step 1 can be the same bytes as the file under a second name. Leave one that has the file's own size and time as it is: emptied or removed, it frees the bytes under the file.

`zy_save` does the same for its own files. After a power cut, the app's folder can hold a hidden file whose name ends in `.zyperos-kept`, with or without a number. The library puts it there so that no save is lost, and it never removes one. Do not remove, rename or write it from your app.

## An app has no save state

A game in an emulator can be frozen and put back by the system. An app cannot. The system's menu over an app has Continue and Quit, and no Save State. What your app does not save at `ZY_EV_QUIT` is gone.
