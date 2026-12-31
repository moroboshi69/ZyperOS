#@ skips: mac
CHECKS += check-rg35xxsp-features
#| the RG35XX SP's own: its 8%/10% default brightness on its 0..2499 ladder, the H616 codec's "DAC
#| Playback Volume" and its speaker and headphone windows, the DAC and line-out switches, its own
#| asound.conf, the lid's 300 ms debounce in the tree, the chip's watchdog stopped for a sleep and
#| the clock that wakes it in the kernel, wpa_supplicant/hostapd/alsa-lib/dropbear in its board
#| config, and the launcher's codec route on the PREPROCESSED source (a comment or a dead #if
#| cannot satisfy it); and its headphone jack: the codec node's detect line on PI3 active high, not
#| deleted and said to be proven, the kernel's jack input device, jackswitch in its image and in
#| init's table, jackswitch's rule for a card with a "Speaker Switch" and no "Playback Mux" (the
#| speaker off while headphones are in a proven jack, `zyaudio=SPK`/`HP` for good; the header the
#| daemon runs), and the launcher reading the switch for the level's window and never writing
#| "Speaker Switch". Diatom's is check-diatom-ports'.
