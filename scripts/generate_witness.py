#!/usr/bin/env python3
"""Build the original Последний свидетель puzzle bank. Requires Python 3.10+."""
import argparse
import itertools
from pathlib import Path
from random import Random

APP = Path(__file__).resolve().parents[1] / 'game-store/apps/witness'
STRIDE = 120
ROW, COLUMN = 'RUVT', 'CLHW'


def possibilities(n):
    """Each bit represents one possible ordering of people along an axis."""
    people = range(1, n + 1)
    orders = list(itertools.permutations(people))
    masks = {}
    for i in people:
        for j in people:
            masks['0' + str(i) + str(j)] = sum(
                1 << k for k, order in enumerate(orders) if order[i-1] == j)
            if i == j:
                continue
            for delta in range(3):
                masks[f'{delta+1}{i}{j}'] = sum(
                    1 << k for k, p in enumerate(orders)
                    if (p[j-1] - p[i-1] == delta if delta else p[j-1] > p[i-1]))
    return orders, masks


def axis(rng, orders, masks, codes):
    """Select true statements, then remove redundant clues in random order."""
    target = rng.randrange(len(orders))
    bit = 1 << target
    n = len(orders[target])
    candidates = [key for key, m in masks.items() if m & bit]
    rng.shuffle(candidates)
    # Fewer given coordinates on large boards.
    selected = [k for k in candidates if k[0] == '0'][:7-n]
    selected += [k for k in candidates if k[0] != '0' and (n > 5 or k[0] != '3')]
    all_bits = (1 << len(orders)) - 1
    for clue in list(reversed(selected)):
        remaining = all_bits
        for other in selected:
            if other != clue:
                remaining &= masks[other]
        if remaining == bit:
            selected.remove(clue)
    return orders[target], [codes[int(c[0])] + c[1:] for c in selected]


def neighbours(i, n):
    r, c = divmod(i, n)
    for y, x in ((r-1, c), (r+1, c), (r, c-1), (r, c+1)):
        if 0 <= y < n and 0 <= x < n:
            yield y*n + x


def floor_plan(rng, rows, cols):
    """Grow connected rooms from pairs of adjacent cells."""
    n = len(rows)
    cells = range(n*n)
    occupied = [(r-1)*n+c-1 for r, c in zip(rows, cols)]
    while True:
        rooms = [0] * len(cells)
        for number in range(1, n+1):
            a, b = rng.choice([(a, b) for a in cells if not rooms[a]
                               for b in neighbours(a, n) if not rooms[b]])
            rooms[a] = rooms[b] = number
        while 0 in rooms:
            a, b = rng.choice([(a, b) for a in cells if not rooms[a]
                               for b in neighbours(a, n) if rooms[b]])
            rooms[a] = rooms[b]
        placements = [rooms[x] for x in occupied]
        options = [k for k in placements if placements.count(k) == 1 and rooms.count(k) >= 4]
        if options:
            marked = rng.choice(options)
            return ''.join(str(1 if k == marked else marked if k == 1 else k) for k in rooms)


def generate():
    rng = Random(721438)
    for n in (5, 6, 7):
        orders, masks = possibilities(n)
        seen = set()
        while len(seen) < 200:
            rows, vertical = axis(rng, orders, masks, ROW)
            cols, horizontal = axis(rng, orders, masks, COLUMN)
            clues = vertical + horizontal
            if len(clues) > 18 or (rows, cols) in seen:
                continue
            location = 1 + ((n-5)*200 + len(seen)) % 6
            seen.add((rows, cols))
            rooms = floor_plan(rng, rows, cols)
            answer = ''.join(f'{r}{c}' for r, c in zip(rows, cols))
            rng.shuffle(clues)
            record = str(location) + rooms + answer + ''.join(clues)
            yield record.ljust(STRIDE - 1, '.') + '\n'


def verify(records):
    """Independently solve the serialized clues, without relying on marked occupancy."""
    assert len(records) == len(set(records)) == 600
    for index, line in enumerate(records):
        n = 5 + index // 200
        assert len(line) == STRIDE and line.endswith('\n')
        assert int(line[0]) in range(1, 7)
        rooms = line[1:1+n*n]
        for room in map(str, range(1, n+1)):
            group = {rooms.index(room)}
            for _ in range(rooms.count(room)):
                group |= {b for a in group for b in neighbours(a, n) if rooms[b] == room}
            assert len(group) == rooms.count(room) >= 2
        pos = 1 + n*n
        packed = line[pos+2*n:-1].rstrip('.')
        assert len(packed) % 3 == 0 and 0 < len(packed) <= 54
        tests = [[], []]
        for off in range(0, len(packed), 3):
            op, a, b = packed[off:off+3]
            i, j = int(a)-1, int(b)-1
            assert 0 <= i < n and 0 <= j < n
            test = tests[0 if op in ROW else 1]
            if op in 'RC':
                test.append(lambda p, i=i, j=j: p[i] == j)
            elif op in 'UL':
                test.append(lambda p, i=i, j=j: p[i] < p[j])
            else:
                assert op in 'VHTW'
                test.append(lambda p, i=i, j=j, gap=1 if op in 'VH' else 2: p[i]+gap == p[j])
        for direction, conditions in enumerate(tests):
            expected = tuple(int(v)-1 for v in line[pos+direction:pos+2*n:2])
            assert [p for p in itertools.permutations(range(n))
                    if all(check(p) for check in conditions)] == [expected]
        assert sum(rooms[(int(line[k])-1)*n + int(line[k+1])-1] == '1'
                   for k in range(pos, pos+2*n, 2)) == 1


LUA = '''-- Generated by scripts/generate_witness.py. One 120-byte record per case.
local witnessData=[[
%s]]
local function witnessCase(id)
 local n=5+(id-1)//200
 local i=1+120*(id-1)
 local loc=tonumber(witnessData:sub(i,i))
 local rooms=witnessData:sub(i+1,i+n*n)
 local answer=witnessData:sub(i+n*n+1,i+n*n+2*n)
 local clues={}
 local letters={"А","Б","В","Г","Д","Е","Ж"}
 local words={R=" в ряду ",C=" в столбце ",U=" выше ",L=" левее ",
  V=" на ряд выше ",H=" на столбец левее ",T=" на 2 ряда выше ",W=" на 2 столбца левее "}
 for k=i+1+n*n+2*n,i+116,3 do
  local op=witnessData:sub(k,k)
  if op=="." then break end
  local who=letters[tonumber(witnessData:sub(k+1,k+1))]
  local arg=witnessData:sub(k+2,k+2)
  clues[#clues+1]=who..words[op]..((op=="R" or op=="C") and arg or letters[tonumber(arg)])
 end
 return loc,rooms,answer,clues
end
'''


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true', help='Verify existing bank without changes')
    check = parser.parse_args().check
    data = APP / 'data.txt'
    bank = APP / 'bank.lua'
    records = data.read_bytes().decode('ascii').splitlines(True) if check else list(generate())
    verify(records)
    raw = ''.join(records)
    lua = (LUA % raw).encode('utf-8')
    if check:
        assert bank.read_bytes() == lua
    else:
        data.write_bytes(raw.encode('ascii'))
        bank.write_bytes(lua)
    print(f'Verified {len(records)} cases, each with exactly one solution and one witness.')
