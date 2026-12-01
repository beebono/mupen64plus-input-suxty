#!/usr/bin/env python3
"""Regenerates the microphone mode's word data from src/vru_words_en.c and PocketSphinx's cmudict:
  data/voice/game-en.dict   pronunciations of every word of the game's phrases (PocketSphinx dictionary format)
  src/vru_phrases_en.c      each label's phrase, as the recogniser's grammar spells it

usage: gen_vru_voice.py

Labels whose words are all in cmudict use its pronunciations. The others (Pokemon names, Pikachu's calls, ...) become
one word each, pronounced from the game's own VRU codes: a code -> phones table is learned from the labels cmudict
covers (hard EM over alignments, 0-2 phones per code), with r-coloured vowels and codes it never saw handled apart.
"""
import collections
import math
import os
import re

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.join(here, '..')
SEP = {'0003', '0006'}

cmu = collections.defaultdict(list)
for line in open(os.path.join(root, 'ext/pocketsphinx/model/en-us/cmudict-en-us.dict'), encoding='latin-1'):
    w, ph = line.split(' ', 1)
    cmu[re.sub(r'\(\d+\)$', '', w)].append(ph.split('#')[0].split())
table = re.findall(r'\{ "([0-9A-F]+)", "((?:[^"\\]|\\.)*)",', open(os.path.join(root, 'src/vru_words_en.c'), encoding='utf-8').read())
table = [(h, l.replace('\\"', '"')) for h, l in table]


def tokens(label):
    return [t for t in re.split(r"[ \-!?,.()]+", label.lower()) if t]


def syms(h):
    return [h[i:i + 4] for i in range(0, len(h), 4) if h[i:i + 4] not in SEP]


def prons(label):
    out = [[]]
    for t in tokens(label):
        if t not in cmu:
            return None
        out = [a + b for a in out for b in cmu[t][:3]][:12]
    return out


def align(sy, ph, P):
    n, m = len(sy), len(ph)
    best = [[-1e30] * (m + 1) for _ in range(n + 1)]
    back = [[None] * (m + 1) for _ in range(n + 1)]
    best[0][0] = 0.0
    for i in range(n):
        for j in range(m + 1):
            if best[i][j] < -1e29:
                continue
            for k in (0, 1, 2):
                if j + k > m:
                    break
                e = tuple(ph[j:j + k])
                p = P[sy[i]].get(e, 1e-4) if P else (0.2 if k == 0 else 1.0 if k == 1 else 0.3)
                v = best[i][j] + math.log(p)
                if v > best[i + 1][j + k]:
                    best[i + 1][j + k] = v
                    back[i + 1][j + k] = (j, e)
    if best[n][m] < -1e29:
        return None
    path, j = [], m
    for i in range(n, 0, -1):
        pj, e = back[i][j]
        path.append((sy[i - 1], e))
        j = pj
    return best[n][m], path[::-1]


def best_path(sy, pr, P):
    cands = [c for c in (align(sy, p, P) for p in pr) if c is not None]
    return max(cands)[1] if cands else None


train = [(syms(h), prons(l)) for h, l in table if prons(l)]
P = None
for _ in range(8):                                       # hard EM
    cnt = collections.defaultdict(collections.Counter)
    for sy, pr in train:
        path = best_path(sy, pr, P)
        for s, e in path or ():
            cnt[s][e] += 1
    P = {s: {e: k / sum(c.values()) for e, k in c.items()} for s, c in cnt.items()}

# r-coloured vowels: their R lands on the next code in training; a vowel code mostly followed by an R gets it
after_r, seen = collections.Counter(), collections.Counter()
for sy, pr in train:
    path = best_path(sy, pr, P) or []
    for i, (s, e) in enumerate(path):
        if int(s, 16) < 0x300 and e:
            seen[s] += 1
            nxt = next((f for _, f in path[i + 1:] if f), ())
            if nxt[:1] == ('R',) or e[-1:] == ('R',):
                after_r[s] += 1
RHOTIC = {s for s in seen if after_r[s] / seen[s] >= 0.6}


def code_phones(s):
    if s in P and P[s]:
        return list(max(P[s].items(), key=lambda x: x[1])[0])
    v = int(s, 16)                                       # unseen: the nearest learned code of the same kind
    near = sorted((abs(int(k, 16) - v), k) for k in P if P[k] and (int(k, 16) >= 0x300) == (v >= 0x300))
    return code_phones(near[0][1]) if near and near[0][0] <= 12 else []


def pronounce(h):
    out = []
    for s in syms(h):
        ph = code_phones(s)
        v = int(s, 16)
        rh = s in RHOTIC or (s not in P and any(abs(int(k, 16) - v) <= 3 for k in RHOTIC))
        if out and out[-1] == 'R' and ph[:1] == ['R']:
            ph = ph[1:]
        if rh and ph and ph[-1] != 'R':
            ph = ph + ['R']
        out += ph
    return out


words = {}                                               # dictionary word -> [pronunciations]
phrase = {}                                              # label -> phrase
for h, label in table:
    if prons(label):
        phrase[label] = ' '.join(tokens(label))
        for t in tokens(label):
            words[t] = [' '.join(p) for p in cmu[t]]
    else:
        key = re.sub(r'[^a-z]', '', label.lower())
        phrase[label] = key
        p = ' '.join(pronounce(h))
        if p and p not in words.setdefault(key, []):
            words[key].append(p)

os.makedirs(os.path.join(root, 'data/voice'), exist_ok=True)
with open(os.path.join(root, 'data/voice/game-en.dict'), 'w') as f:
    for w in sorted(words):
        for i, p in enumerate(words[w]):
            f.write('%s %s\n' % (w if i == 0 else '%s(%d)' % (w, i + 1), p))
with open(os.path.join(root, 'src/vru_phrases_en.c'), 'w', encoding='utf-8') as f:
    f.write('/* Generated by tools/gen_vru_voice.py: do not edit. Each English label\'s phrase in the recogniser\'s\n'
            ' * grammar (data/voice/game-en.dict pronounces its words). */\n\n#include "vru.h"\n\n')
    f.write('const vru_phrase g_vru_phrases_en[] = {\n')
    for label in sorted(phrase):
        f.write('    { "%s", "%s" },\n' % (label.replace('"', '\\"'), phrase[label]))
    f.write('};\n\nconst int g_vru_phrases_en_count = %d;\n' % len(phrase))
print('%d labels (%d pronounced from the VRU codes), %d dictionary words, %d rhotic codes'
      % (len(phrase), sum(1 for l in phrase if not prons(l)), len(words), len(RHOTIC)))
