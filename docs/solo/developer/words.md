# The words the keyboard suggests

[Go back](../README.md)

The words offered over the keyboard come from plain text files, one for each
language:

- [`examples/companion_radio/words/pl.txt`](../../../examples/companion_radio/words/pl.txt) (Polish)
- [`examples/companion_radio/words/en.txt`](../../../examples/companion_radio/words/en.txt) (English)

Corrections are welcome as a pull request; nothing needs to be built for one.

## Changing a list

One word a line, in small letters, **the most common first**. Of the words that
go on from what is typed, those nearer the top are offered.

- **Add** a word beside others you would use as often: near the top only what
  is in every other message, around line 300 a word mesh talk needs (`zasięg`,
  `antenna`).
- **Take out** a line to stop a word being offered: a name, a swear word, a
  misspelling.
- **Move** a line up or down to have it offered sooner or later.

Lines beginning with `#` are comments. A word has 2 to 20 letters, English ones
may end in `'m`, `'ll` and so on. Names of places and people don't belong here:
the keyboard learns the names of your contacts and channels, and the words you
send, by itself.

A list may have up to 6000 words, about 10 bytes of flash each. Boards with
little flash take the first 800.

## Packing them

After an edit, in the repository's folder:

```
python3 tools/wordlist.py
```

It needs Python only. It says which line is wrong, and writes
`ui-core/WordLists.gen.h`, which the firmware is built from: commit it with
the list. If you edited the list on GitHub's page and can't run it, say so in
the pull request and it will be done for you; the check that fails until then
is only this.

## Another language

`python3 tools/wordlist.py count FILE` counts the words of a language's
sentences from [Tatoeba](https://downloads.tatoeba.org/exports/per_language/)
(`XXX_sentences.tsv.bz2`), as a start for its list. The language is then added
to `LANGS` and `LETTERS` in `tools/wordlist.py`, to `Dict` in
`ui-core/WordSuggest.h` and to the **Suggestions** setting. Letters that don't
come down to a to z without their accents (Cyrillic, Greek) aren't supported yet.
