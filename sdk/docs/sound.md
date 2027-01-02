# Sound

An app plays its sound through SDL's audio on the default device: into the
system's mix, through the player's equalizer, at the volume the player set.
Nothing asks a permission for it, and `zy_sound` is only for the system's own
small sounds. There is no microphone.

## Open the default device

Open the default device, `NULL` in `SDL_OpenAudioDevice`, and no other. Most
handhelds give an app no sound card at all: there is no `/dev/snd`, and
ALSA's `hw:0` or `plughw:0` fails. What you get is the whole way to the player's ears through the
default device:

- as many as 16 streams open at once, mixed for you;
- any rate, and one or two channels, converted for you;
- the player's equalizer, volume and headset, with nothing to do for them.

What you cannot do is set the system's volume, choose where the sound goes,
or hear what else plays. System V's shared memory (`shmget`, `semget`) is not
there either on those handhelds.

## The player's music

The player's music from MP4 goes on while your app is open, on most
handhelds. Under a song your app is silent, until the player raises Game
Volume or the song ends. Your app is not told, and there is nothing to do:
go on playing as ever, and keep no clock by what is heard. An app that is
all sound can say on its first screen that Game Volume brings it up.

## When the sound stops

If an open fails, or a stream ends with an error, go on without sound.
Do not try again in a loop: where the sound is gone for your app, it is gone
until the app's next start, and the reason is in the handheld's log.

## With little delay

A game that comes over the network, a rhythm game or an instrument wants its
sound soon after it was made. How soon is mostly what the app asks for: SDL
keeps two buffers of `samples` between the app and the mix, so half the
samples is half that wait.

```c
SDL_AudioSpec want = { .freq = 48000, .format = AUDIO_S16SYS, .channels = 2, .samples = 512 }, have;
SDL_AudioDeviceID out = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
```

- **48000 Hz, two channels, 16 bits**: what the mix runs at, so nothing is
  converted on the way.
- **512 samples** for little delay. It is the piece the mix itself works in
  on most handhelds, and asking for less gives no less. Read what came in
  `have.samples`. An app with no hurry asks for 2048, which wakes it less
  often.
- **Queue no more than you need.** With `SDL_QueueAudio` the sound that
  waits in the queue is delay too: look at `SDL_GetQueuedAudioSize` before
  adding, and drop the oldest where a network gave more than the ear can
  wait for.
- **Fill it on time.** Two buffers of 512 last 21 ms. An app that decodes on
  the same thread and misses that is heard as a crackle: feed the sound from
  a thread or SDL's callback, never from the loop that draws.

A Bluetooth headset adds a delay of its own, which no app can take away.
