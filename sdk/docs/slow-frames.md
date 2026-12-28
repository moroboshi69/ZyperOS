# Pictures and typefaces with no slow frame

A handheld is slow at two things that a computer does not notice: the first drawing of each letter of a typeface, and the decoding of a picture. An app that does either inside a frame shows a frame late. This page says how to do both ahead of the frame.

## A typeface of the app's own

A letter is drawn into its face's texture the first time it
is drawn, not when it is measured, so the first page that shows a face
makes some sixty letters in its one frame, 25 ms on a handheld. An app
that sets its pages ahead calls `zy_font_prepare(font, text, n)` with the
next page's text in its rounds that show nothing, for each face the page
uses, until it says false: 8 new letters a call, and the page's own frame
then makes none. `ZY_DEBUG=1` says on stderr which frame drew how many
letters for the first time, and how long that took.

## A picture

A picture is decoded for tens of milliseconds on a handheld, so
start it and take it by its event (`zy_image_start`, `ZY_EV_IMAGE`,
`zy_image_take`), and no frame waits. Eight pictures may be started and
not yet taken; a ninth `zy_image_start` returns 0 with nothing started. A
page that shows more pictures than the app keeps open keeps the pictures
of the frame it draws: start what the frame shows as far as eight go, take
each as it comes, and start the rest as those are taken. An app that
closes or cancels a picture the frame still shows, to make room for the
one that came, starts that one again at the next frame, and the page
starts its pictures over without end.

`ZY_EV_IMAGE` comes for a picture that was refused too: a damaged file, or one that is too large. `zy_image_take` is then NULL. An app has eight pictures started and not yet taken at the most, and `zy_image_cancel` drops one that it no longer needs. No picture over 8192 pixels a side or over 64 megapixels is opened.
