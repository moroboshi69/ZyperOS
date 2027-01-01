# Events and settings

Three lists that a maker looks at often: the events that `zy_poll` gives, the roles that text is written in, and the names that the library reads from the environment when an app starts. Each table is made from `zyper/zyper.h` itself, so it says what the library does today.

## Events

`zy_poll` gives the next event, in the order that things happened, and it never waits. Call it until it says false, one time a frame at least. The system's own events come before a button that still waits, so a save is never late because of a press.

```c title="main.c"
zy_event ev;

while (zy_poll(app, &ev)) {
	if (ev.type == ZY_EV_PAUSE || ev.type == ZY_EV_QUIT) save(app);
	if (ev.type == ZY_EV_QUIT) running = false;
	if (ev.type == ZY_EV_DOWN && ev.button == ZY_A) open_item(cursor);
}
```

<!-- events-table -->

An event has its `type`. `ZY_EV_DOWN` and `ZY_EV_UP` have a `button`. `ZY_EV_CARD_DONE`, `ZY_EV_CARD_PROGRESS` and `ZY_EV_IMAGE` have an `id`, the number that the call returned. `ZY_EV_CARD_DONE` has a `result`.

Save at `ZY_EV_PAUSE` and at `ZY_EV_QUIT`: [Saves and folders](saves.md) says how.

## Text roles

The system's typeface in the sizes that the system writes in. Write by role, and your text is the size of the system's own on every handheld: [Design rules](design.md).

<!-- text-roles-table -->

## The environment

An app reads none of these names: it asks the library's calls. The names are how the starter of an app says what the app has: the system on a handheld, `zyper run` on a computer, a check anywhere. You set them when you test: [Test without a handheld](test.md).

<!-- environment-table -->
