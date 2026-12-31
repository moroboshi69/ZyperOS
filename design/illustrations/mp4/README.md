# MP4 demo artwork

Use these original sample images for ZyperOS MP4 demo screenshots. Keep the files off user cards.
The host screenshot tool and the tour use the same sample library from \`tools/readme-shots.py\`.
The launcher does not add these images to a real library.

- **albums** contains nine square covers.
- **clips** contains nine widescreen stills. Violet Exit belongs to Mira Vale's Evening Mile.
- **posters** contains six portrait covers for shows and films.

The team generated the original artwork for the MP4 design prototypes.
Use the test pattern for decoder checks. Keep the empty art fixtures for fallback tests.

\`\`\`sh
make native
python3 tools/readme-shots.py --no-page mp4 nowplaying nowplaying-cassette video-controls video-full
\`\`\`
