"""Makes assets/vocals/pronunciations.z from the CMU Pronouncing Dictionary (BSD-2-Clause, see cmudict-LICENSE.txt).

    python scripts/make_dictionary.py path/to/cmudict.dict      from https://github.com/cmusphinx/cmudict

One word per line with its first pronunciation, sorted by bytes so that Sonarium can search the text directly, compressed with zlib.
"""
import pathlib
import sys
import zlib

ADDED = {"pharaoh's": "F EH1 R OW0 Z", "ra": "R AA1"}  # missing there, or read as an abbreviation

words = {}
for line in pathlib.Path(sys.argv[1]).read_text(encoding="utf-8").splitlines():
    word, *sounds = line.split("#")[0].split()
    if "(" not in word:
        words[word] = " ".join(sounds)
words.update(ADDED)
text = "".join(f"{word} {words[word]}\n" for word in sorted(words, key=str.encode))
target = pathlib.Path(__file__).parent.parent / "assets/vocals/pronunciations.z"
target.write_bytes(zlib.compress(text.encode(), 9))
print(f"{len(words)} words, {target.stat().st_size} bytes")
