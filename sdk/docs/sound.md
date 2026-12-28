# Sound

An app plays its sound through SDL's audio on the default device: into the
system's mix, through the player's equalizer, at the volume the player set.
Nothing asks a permission for it, and `zy_sound` is only for the system's own
small sounds. There is no microphone.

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
