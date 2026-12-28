# Design tokens

The numbers that ZyperOS's own screens are made of: each color, type size, space, corner and time, as an app has them in `zyper/tokens.h`. This page is made from that header.

## How to use them

Draw colors from `zy_theme_of`, which has the theme that is on, with the player's own accent and background. The color constants here are the two themes as they ship. Use them for a picture that you make ahead, such as an icon.

Sizes are in the canvas's units: 768 high on every handheld.

```c title="main.c"
#include <zyper/tokens.h>
```

<!-- tokens-table -->
