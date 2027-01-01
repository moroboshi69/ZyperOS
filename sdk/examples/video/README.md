# Video

One short clip played round and round, with a pause and a start over: the
smallest whole app with [`zyper/video.h`](../../include/zyper/video.h).

```sh
zyper run                 # A pauses and plays, X for Details > Start Over
```

It needs FFmpeg's development files on your computer (`brew install
ffmpeg`, or `sudo apt install libavcodec-dev libswscale-dev`), and nothing
for a handheld. [Video](../../docs/video.md) says how the calls are used in
an app that takes its stream from the network.

## What it shows

- **Ask before you open.** `zy_video_can` says whether this handheld plays
  the clip's size at its rate. A handheld nobody has measured says no, and
  the app says so in words.
- **One picture a unit.** The clip is cut into its units by the delimiter in
  front of each, and each goes in when its time has come. With low delay
  its picture is out at once.
- **The picture stays.** The app keeps the last picture and draws it in
  every frame, so a clip of 30 pictures a second is smooth on a panel of 60.
- **The clip's clock stops with the app.** A frame moves it a tenth of a
  second at the most, so it goes on where it was after the system's menu.

`data/clip.h264` is a picture `make-clip.py` draws, so nobody else has a
right in it.
