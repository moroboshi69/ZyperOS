#!/bin/sh
# SPDX-License-Identifier: MIT
# The four books the reader ships with (data/books/), made from Project
# Gutenberg's files of them by tools/clean-book.py, which takes everything
# of Project Gutenberg's own out. Each book's text is in the public domain:
# its author died before 1955. Every cover is the book's own and was looked
# at: a cover drawn by Project Gutenberg carries its name, and such a book
# is made with "drop-cover" after its name here.
#
#     sh make-books.sh SOURCE_DIR OUT_DIR
#
# SOURCE_DIR holds each file as https://www.gutenberg.org/ebooks/N gives it
# (the "EPUB3 with images" form), in a folder of its own. Run it again only
# to take a book anew.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$1
out=$2
mkdir -p "$out"
book() { python3 -I "$here/clean-book.py" "$src/$1" "$out/$2.epub" "$2" ${3:-}; }
book alice-pictures/alice.epub       alice            # 28885, Arthur Rackham's pictures
book sherlock/sherlock-holmes.epub   sherlock-holmes  # 1661
book dom-casmurro/dom-casmurro.epub  dom-casmurro     # 55752
book quijote/quijote.epub            don-quijote      # 2000
