# Network

One small text fetched from the internet, with every state on the way said
in full: not allowed, no network, nothing at the address, a slow answer, no
answer, an answer that is no text.

```sh
python3 serve.py          # a server on this computer; it prints its address
zyper run                 # X for Details > Change Address, type that address, then A
```

`serve.py` has a path for each state (`/hello.txt`, `/moved`, `/missing`,
`/silent`) and `--slow SECONDS` for the slow answer, so every screen of the
app can be seen with no internet, and `ZY_NET_STATE=off zyper run` shows the
one with Wi-Fi off. `zyper run` allows an app everything its
manifest asks for; to see the screen of a player who said no, start the
program with `ZY_ALLOWED` empty ([the SDK's README](../../README.md), "What
an app is given when it starts").

## What it shows

- **Ask first.** The manifest says `asks internet` with a reason the
  player reads, and the app asks `zy_allowed(app, "internet")` before it
  opens a socket. With a no it says so and tries nothing. On a handheld the
  box refuses a socket to an app without the permission anyway (`EPERM`),
  and the app says the same for that.
- **No frame waits.** The fetch runs on a thread of the app's own. The
  thread touches nothing of SDL's drawing and nothing of libzyper; the
  loop looks once a frame whether it is done (one atomic flag), and draws
  a ring that turns meanwhile. Its sockets never block: every wait is a
  `poll` of a tenth of a second, so B stops a fetch at once and a time-out
  of 10 seconds is the app's own.
- **Wi-Fi off.** With no network (`zy_net`) nothing is tried. The app says
  so and tells the system it wants one (`zy_net_wanted`): the menu MENU
  opens over it then has **Turn On Wi-Fi**, the system's own row, and the
  press is the player's. When there is a network `ZY_EV_NET` comes, and the
  fetch the player asked for starts. Where the system has no such menu (a
  computer) the call says so, and the words name no button.
- **A fetch that is left.** B, and the app's end, do not wait for the
  thread. The fetch is handed to it with one atomic exchange, and it frees
  it when it ends. From that exchange on the app reads nothing of the
  fetch, since the thread may free it in the same moment: the thread's
  handle is kept by the app, outside the fetch, and the thread is let go
  by it (`pthread_detach`). The thread keeps the same rule the other way:
  once it has said done, the fetch is the app's, and it touches it no
  more.
- **A script can wait for it.** The app calls `zy_mark(app, "fetched")`
  when a result is taken, so a script says `until fetched` and never
  counts frames against the network ([docs/script.md](../../docs/script.md)).

## What it cannot do yet

- **HTTPS.** It fetches over plain HTTP alone, so that every step can be
  read in one file. An app that needs HTTPS uses libcurl, which is in the
  API level's promise, with the certificates `zy_ca_file` names
  ([the SDK's README](../../README.md)). An address that starts with
  `https://`, and a server that sends every request on to HTTPS (most do),
  are said as what they are: "That address answers over HTTPS only".
- **The name servers' time.** `getaddrinfo` cannot be hurried or stopped.
  While it asks, B still gives the screen back at once, and the thread
  ends when the C library's own time-out does. `zy_lookup_start` looks a
  name up the same way with the thread in the library.
- **A sign-in page.** A network that answers every request with its own
  sign-in page looks like a server that sent the wrong text.

## What the library lacks

For a maker to do this safely, with none of the code above, libzyper needs:

| | |
|---|---|
| A fetch call | Started and never waited for, as a picture is (`zy_image_start`): a request's number at once, its result as an event of `zy_poll`, its bytes taken on the app's thread, and a cancel. With a most size, so an answer cannot fill the memory. |
| A time-out | For the whole fetch, said by the app and kept by the library. |
| A sign-in page told apart | Whether the network wants a sign-in first, as the system itself finds out. |

Until they are there, this file is the pattern: a thread, sockets that never
block, one flag, and every state in words.
