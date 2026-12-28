# The four examples

The SDK has four small apps. Each is one `main.c` that you can read in one sitting, and a whole folder that you can copy. Start from the one that is nearest to your app.

## Copy one and run it

```sh title="Terminal"
cp -R ZyperOS/sdk/examples/saves my-app
cd my-app
zyper run
```

Then change `id`, `name`, `by` and `source` in its `zyper.manifest`: the id is your app's name for the system, and it never changes after. The source is your own repository: the store refuses one that the app was not built from. Put your own name in its `LICENSE` too.

## Hello Buttons

![The example Hello Buttons: every button of the handheld, and a count of presses](../examples/hello-buttons/shots/1.png "sdk/examples/hello-buttons")

The smallest whole app. It draws every button as the handheld prints it, lit while you hold it, and counts your presses in its own folder. **X** opens Details, with a row that opens the keyboard and a row that asks before it sets the count back.

Read it for: the buttons, a save, the Details menu, the keyboard, a question, the status bar, the motor.

## List and Details

![The example List and Details: a list with a cursor](../examples/list-and-details/shots/1.png "sdk/examples/list-and-details")

A list of items and a page for each. The cursor goes round on a press and stops at the end when held. A long name slides under the cursor. **A** opens an item and **B** goes back. **X** opens Details, with a row of the app's own, Favorite and Delete in it. Delete asks first, and a favorite has no Delete row.

Read it for: a list that moves as the system's lists move, and an empty list that says so in words.

## Saves

![The example Saves: settings that are kept](../examples/saves/shots/1.png "sdk/examples/saves")

Settings and progress that live through a quit, a pause and a start. One small file, written when the system says so and only when something changed. The file has its format's version in it. An older save is brought up. A damaged one, or one from a newer version, is never guessed at: the app starts clean and says so one time.

Read it for: a save that you can still read after your app's next version.

## Network

![The example Network: a fetch, with its state in words](../examples/network/shots/1.png "sdk/examples/network")

An app that asks for the internet, with its reason. It asks `zy_allowed` before it opens a socket, fetches one small text on a thread of its own while every frame is drawn, and says each state in words: not allowed, no network, nothing at the address, a slow answer.

Read it for: work that takes time, with no frame that waits for it. It uses plain HTTP: its README says what HTTPS needs, and that the SDK does not promise it yet.

## They are checked

`make check-sdk` builds each example, drives it by a button script with no window, and compares its saves and its pictures with what the script did. So an example cannot stop working without a check that fails.
