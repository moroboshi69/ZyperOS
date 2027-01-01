# Each handheld's facts

What an app is told of each handheld: its screen, its sticks, its motor and its LEDs. This table is made from the SDK's facts files, which are written from each handheld's profile.

## The table

<!-- facts-table -->

## How an app uses them

An app never reads this table, and never asks which handheld it runs on. It asks the library:

- `zy_screen_of` for the screen's pixels, its units and its shape.
- `zy_has` for a stick, a shoulder button, a motor or LEDs.
- `zy_mm` for a size in millimeters, so that text is as large to the eye on a small screen as on a large one.

## See your app as one of them

The second column is the name that `zyper run --as` takes.

```sh title="Terminal"
zyper run --as r36splus
```
