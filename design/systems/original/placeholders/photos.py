#!/usr/bin/env python3
"""PHOTOS, the media app's section of the player's own pictures: a camera,
drawn as cells on a grid of 64, each 4 pixels of the 256 one. One pose, as
the card's folders have. Original work: cells typed out here, no source image.

    photos.py OUT_DIR    writes PHOTOS.png and PHOTOS-still.png (256 square)
"""
import sys
from pathlib import Path

from PIL import Image

N, CELL, TOP = 64, 4, 11
COLORS = {
    'a': (22, 27, 48, 255),
    'b': (115, 133, 157, 255),
    'c': (60, 76, 102, 255),
    'd': (252, 146, 122, 255),
    'e': (207, 85, 86, 255),
    'f': (156, 53, 70, 255),
    'g': (255, 253, 240, 255),
    'h': (134, 182, 242, 255),
    'i': (58, 103, 173, 255),
    'j': (253, 215, 97, 255),
    'k': (85, 103, 138, 255),
    'l': (227, 165, 36, 255),
    'm': (251, 242, 208, 255),
    'n': (216, 205, 170, 255),
    'o': (19, 27, 50, 255),
    'p': (38, 50, 76, 255),
    'q': (40, 63, 120, 255),
}
CELLS = [
    '.......................aaaaaaaaaaaaaaaaaaa......................',
    '......................aaaaaaaaaaaaaaaaaaaaa.....................',
    '.....................aaabbbbbbbbbbbbbbbbbaaa....................',
    '..........aaaaaaa...aaabbbbbbbbcccccccccccaaa...................',
    '.........addddddea..aaccccccaaaaaaaaaccccccaa...................',
    '.........aeeeeeefa..aacccccagggghhhhhacccccaa...................',
    '.........aeeeeeefa..aacccccahhhhhhhhhacccccaa...................',
    '.........aaaaaaaaaaaaaaaaaaahhhhhiiiiaaaaaaaaaaaaaaaaaa.........',
    '........aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa........',
    '.......aaabbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbaaa.......',
    '......aaabbbbbbbbbbbbbbbbbbbbbaaaabbbbbbbccccccccccccccaaa......',
    '......aabcccccccccccccccccaaaaaaaaaaaacccccccccaaaaaacccaa......',
    '......aabcccccccccccccccaaaaabbbbbbaaaaaccccccajgjjjjaccaa......',
    '......aabccccccccccccccaaabbbbbbbbkkkkaaacccccajjjjjjaccaa......',
    '......aabcccccccccccccaaabbbbbbbbkkkkkkaaaccccallllllaccaa......',
    '......aabccccccccccccaabbbbbbaaaaaakkkkkkaaccccaaaaaacccaa......',
    '......aabcccccccccccaaabbbbaaaaaaaaaakkkkaaaccccccccccccaa......',
    '......aaggggggggggggaabbbbaaiiiiiiiiaakkkkaaggggggggggggaa......',
    '......aammmmmmmmmmmaabbbbaaiiiiiiiiiiaakkkkaammmmmmmmnnnaa......',
    '......aammmmmmmmmmmaabbbaaihgggiiiiiiiaakkkaammmmmmmmnnnaa......',
    '......aammmmmmmmmmaabbbaaiihhhooooiiiiiaakkkaammmmmmmnnnaa......',
    '......aammmmmmmmmmaabbbaaiihiooooooiiiiaakkpaammmmmmmnnnaa......',
    '......aammmmmmmmmmaabbbaiiiiooooooooiiiqakppaammmmmmmnnnaa......',
    '......aammmmmmmmmmaabbbaiiiiooooooooiiqqapppaammmmmmmnnnaa......',
    '......aammmmmmmmmmaabbbaiiiiooooooooiqqqapppaammmmmmmnnnaa......',
    '......aammmmmmmmmmaabbkaiiiiooooooooqqqqapppaammmmmmmnnnaa......',
    '......aammmmmmmmmmaabkkaiiiiooooooooqqqqapppaammmmmmmnnnaa......',
    '......aammmmmmmmmmaakkkaaiiiiooooooqqqqaapppaammmmmmmnnnaa......',
    '......aammmmmmmmmmaakkkaaiiiiiooooqhhqqaapppaammmmmmmnnnaa......',
    '......aammmmmmmmmmmaakkkaaiiiiiiqqqqqqaapppaammmmmmmmnnnaa......',
    '......aammmmmmmmmmmaakkkkaaiiiiqqqqqqaappppaammmmmmmmnnnaa......',
    '......aannnnnnnnnnnnaakkkkaaiiqqqqqqaappppaannnnnnnnnnnnaa......',
    '......aannnnnnnnnnnnaaakkkkaaaaaaaaaappppaaannnnnnnnnnnnaa......',
    '......aacccccccccccccaakkkkkkaaaaaappppppaacccccccccccppaa......',
    '......aaccccccccccccccaaakkkkkpppppppppaaaccccccccccccppaa......',
    '......aacccccccccccccccaaakkkpppppppppaaacccccccccccccppaa......',
    '......aaccccccccccccccccaaaaappppppaaaaaccccccccccccccppaa......',
    '......aaccccccccccccccccccaaaaaaaaaaaaccccccccccccccccppaa......',
    '......aappppppppppppppppppppppaaaappppppppppppppppppppppaa......',
    '.......aaappppppppppppppppppppppppppppppppppppppppppppaaa.......',
    '........aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa........',
    '.........aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.........',
]


def main():
    out = Path(sys.argv[1])
    small = Image.new('RGBA', (N, N), (0, 0, 0, 0))
    for y, row in enumerate(CELLS):
        for x, c in enumerate(row):
            if c != '.':
                small.putpixel((x, TOP + y), COLORS[c])
    img = small.resize((N * CELL, N * CELL), Image.NEAREST)
    img.save(out / 'PHOTOS.png', optimize=True)
    img.save(out / 'PHOTOS-still.png', optimize=True)


if __name__ == '__main__':
    main()
