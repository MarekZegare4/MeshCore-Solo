#!/usr/bin/env python3
"""The words the keyboards suggest, counted from Tatoeba's sentences.

    tools/wordlist.py FOLDER    writes examples/companion_radio/ui-core/WordLists.gen.h

FOLDER holds pol_sentences.tsv.bz2 and eng_sentences.tsv.bz2, from
https://downloads.tatoeba.org/exports/per_language/ (sentences by Tatoeba's
contributors, CC BY 2.0 FR, https://tatoeba.org). Only how often each word
occurs is kept. The words mesh talk needs and everyday sentences lack are in
EXTRA; UNWANTED are never suggested.

A list is one string, in the order of the words without their accents (as the
search folds them, ui-core/NameSearch.h). A word: how many bytes it shares
with the one before (under 0x20, so it ends that one), how common it is
(0x21..0x7E, a logarithm), its other bytes.
"""
import bz2, collections, math, os, re, sys, unicodedata

OUT = os.path.join(os.path.dirname(__file__), '../examples/companion_radio/ui-core/WordLists.gen.h')
LARGE, SMALL = 4000, 800
LANGS = [('pl', 'pol', 'Polish'), ('en', 'eng', 'English')]

# About as common here as an everyday word: the first counts as much as the
# 60th of the language, the last as the 400th.
EXTRA = {
    'pl': '''cześć hej dzięki spoko okej jasne odbiór słychać słyszysz słyszę zasięg antena bateria węzeł kanał sygnał
        repeater wiadomość pozycja mapa trasa szlak szczyt schronisko przełęcz dolina grań parking przystanek dworzec
        pogoda burza deszcz śnieg wiatr mgła czekam czekamy idę idziemy jadę jedziemy wracam wracamy schodzę schodzimy
        wychodzę wychodzimy jestem jesteśmy będę będziemy zaraz później wkrótce pomoc pomocy wypadek ranny lekarz
        ładowarka powerbank telefon namiot obóz ognisko woda jedzenie spotkanie północ południe wschód zachód lewo prawo''',
    'en': '''hello hey thanks okay sure copy roger over range antenna battery node channel signal repeater message
        position map route trail summit shelter hut pass valley ridge parking station weather storm rain snow wind fog
        waiting coming going heading returning leaving arrived soon later help accident injured doctor charger phone
        tent camp fire water food meeting north south east west left right''',
}
UNWANTED = {
    'pl': 'gówno kurwa kurwy kurwę dupa dupę dupy dupie pieprzyć pieprzony pieprzone pieprzonym cholera cholernie cholerny zabić zabił zabiła zabili zabity zabójca zabójstwo samobójstwo gwałt seks seksu tomie tomowi',
    'en': 'fuck fucking fucked shit shitty bitch bastard ass asshole damn dick pussy sex sexy sexual rape raped suicide kill killed killing murder murdered murderer pissed butt jerk slut whore nigger naked',
}

WORD = re.compile(r"[^\W\d_]+(?:'[^\W\d_]+)?")


def fold(w):
    return ''.join(c for c in unicodedata.normalize('NFD', w.replace('ł', 'l')) if not unicodedata.combining(c))


def words(folder, lang, code):
    low, cap = collections.Counter(), collections.Counter()
    with bz2.open(os.path.join(folder, code + '_sentences.tsv.bz2'), 'rt') as f:
        for line in f:
            for i, w in enumerate(WORD.findall(line.rstrip('\n').split('\t')[2].replace('’', "'"))):
                if not w[0].isupper():
                    low[w] += 1
                elif i:
                    cap[w.lower()] += 1
    ok = re.compile(r"[a-ząćęłńóśźż]{2,20}" if lang == 'pl' else r"[a-z]{2,20}(?:'[a-z]{1,3})?")
    unwanted = set(UNWANTED[lang].split())
    # Written with a capital inside sentences more often than not: a name.
    out = {w: n for w, n in low.items() if cap[w] <= n and ok.fullmatch(w) and w not in unwanted}
    if lang == 'en':
        for w in ["i'm", "i'll", "i've", "i'd"]:
            out[w] = cap[w]
    order = sorted(out.values(), reverse=True)
    extra = EXTRA[lang].split()
    for k, w in enumerate(extra):
        out[w] = max(out.get(w, 0), order[60 + 340 * k // len(extra)])
    return sorted(out.items(), key=lambda x: (-x[1], x[0]))


def pack(top):
    """The string, and where each first letter (a..z) starts in it."""
    most = math.log(top[0][1])
    least = math.log(min(n for _, n in top))
    out, at, prev, letter = bytearray(), [0] * 27, b'', 0
    for w, n in sorted(top, key=lambda x: (fold(x[0]), x[0])):
        first = ord(fold(w)[0]) - ord('a')
        while letter <= first:
            at[letter] = len(out)
            letter, prev = letter + 1, b''
        b = w.encode()
        same = 0
        while same < min(len(b), len(prev), 31) and b[same] == prev[same]:
            same += 1
        out += bytes([same, 0x21 + round((math.log(n) - least) / (most - least) * (0x7E - 0x21))]) + b[same:]
        prev = b
    while letter <= 26:
        at[letter] = len(out)
        letter += 1
    return bytes(out), at


def c_text(b):
    lines, line = [], ''
    for x in b:
        c = chr(x)
        # Octal always has three digits, so it never runs into what follows.
        t = '\\%03o' % x if x < 0x20 or x >= 0x7F else '\\' + c if c in '"\\?' else c
        if len(line) + len(t) > 116:
            lines.append(line)
            line = ''
        line += t
    lines.append(line)
    return '\n'.join('  "%s"' % x for x in lines)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = ['#pragma once', '// Generated by tools/wordlist.py: do not edit. The words the keyboards suggest',
           '// (WordSuggest.h), counted from the sentences of Tatoeba\'s contributors',
           '// (https://tatoeba.org, CC BY 2.0 FR).', '#include <stdint.h>', '', 'namespace wordlists {', '']
    lists = {lang: words(sys.argv[1], lang, code) for lang, code, _ in LANGS}
    for size, cond in ((SMALL, '#if WORDS_SMALL'), (LARGE, '#else')):
        out.append(cond)
        for lang, _, name in LANGS:
            b, at = pack(lists[lang][:size])
            print(f'{name}: {size} words, {len(b)} bytes')
            out += [f'// {name}, {size} words', f'static const char {lang.upper()}[] =', c_text(b) + ';',
                    f'static const uint16_t {lang.upper()}_AT[27] = {{ {", ".join(map(str, at))} }};']
    out += ['#endif', '', '}  // namespace wordlists', '']
    with open(OUT, 'w') as f:
        f.write('\n'.join(out))


if __name__ == '__main__':
    main()
