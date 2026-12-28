CHECKS += check-sendask
#| the paths an app names for a send to another handheld, as the system takes them
#| (`src/sendask.h`), on folders made here: a path is taken by the app's own view of its two
#| cards and mapped to where it is; refused are a card's own top, a path under no card, a step
#| back, an empty step and a dot name, the system's own folders in any capitals on BOTH cards
#| (and an entry that is one of them under another name), a link on the way or at the end, a
#| file where a folder must be; a file made a link after it was judged is refused when judged
#| again; one bad path refuses the whole list, as do 49 paths and a list that is not whole; and
#| an app that asks again: one send at a time, none inside 3 seconds of the last one's end, so
#| a hundred asked in a second bring up no page
