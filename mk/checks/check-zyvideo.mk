CHECKS += check-zyvideo
#| libzyvideo (`sdk/video/`, `zyper/video.h`), H.264 and HEVC pictures for an app: its map, its
#| header and `sdk/abi/zyvideo-1.txt` have the same names and the built library exports exactly
#| those; every device builds it with its soname on the FFmpeg its MP4 player has and carries it, no
#| image's FFmpeg has a part under the GPL (`tools/ffmpeg-license-check.py`: every config, fragment,
#| select and configure option, and each handheld's package list; x264 as a program's own is no
#| fault), and the level promises none of FFmpeg's own names; the
#| decoder alone with no SDL in the build (`tools/zyvideo-check.c`), under the address and
#| undefined-behavior sanitizers: with low delay each unit's own picture at once and the newest
#| alone, a file's pictures all in their order with the last after the end, a lost unit and a cut one
#| false until the next key picture, a size larger than the one opened refused, the facts' `video`
#| lines read, and 600 damaged copies of each of five short streams (`tools/zyvideo/`, made by its
#| `make-streams.py`) opened both ways with a good stream right after each; under the thread and the
#| address sanitizer what may run at the same time: one thread putting and one taking, a video
#| opened and closed 40 times while another decodes, the whole program stopped and let go on 25 times; and as an app has it with no window
#| (`tools/zyvideo-check.app.c`): each picture a texture of the app's renderer drawn in its own gray,
#| 10 bit too, the one an app holds still there where a new size's texture cannot be made, two open at the most, and yes to what the handheld's facts name and to nothing more;
#| a handheld whose facts name none measures itself with the film of the image (`sdk/video/measure.h264`), in a made-up clock and as an app has it: 60, 30 or none, kept in the app's cache, measured once more after less than 60, answered with a full card too, and no without the film
#| (`tools/zyvideo-check.sh`; the runs are skipped without FFmpeg's development files)

check-zyvideo:
	@sh tools/zyvideo-check.sh
