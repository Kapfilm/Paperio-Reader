#!/usr/bin/env python3
"""Generate and solve the original Последний свидетель cases (Python 3.10+)."""
import argparse
from functools import lru_cache
from pathlib import Path
from random import Random

APP = Path(__file__).resolve().parents[1] / 'game-store/apps/witness'


def neighbours(i, n):
    r, c = divmod(i, n)
    for y, x in ((r-1, c), (r+1, c), (r, c-1), (r, c+1)):
        if 0 <= y < n and 0 <= x < n:
            yield y*n + x


def floor_plan(rng, n, solution):
    """Grow connected rooms, keeping plans with just one other person near the victim."""
    cells = range(n*n)
    while True:
        rooms = [0] * len(cells)
        for number in range(1, n):
            pairs = [(a, b) for a in cells if not rooms[a]
                     for b in neighbours(a, n) if not rooms[b]]
            if not pairs:
                break
            a, b = rng.choice(pairs)
            rooms[a] = rooms[b] = number
        else:
            while 0 in rooms:
                a, b = rng.choice([(a, b) for a in cells if not rooms[a]
                                   for b in neighbours(a, n) if rooms[b]])
                rooms[a] = rooms[b]
            occupants = [rooms[x] for x in solution]
            if occupants.count(occupants[-1]) == 2:
                return ''.join(map(str, rooms))


def furnish(rng, n, solution):
    # Only sofas and chairs accommodate people. Leave some unoccupied seats.
    items = ['0'] * (n*n)
    seats = rng.sample(solution, 2)
    free = rng.sample([x for x in range(n*n) if x not in solution], n*2)
    for i, x in enumerate(seats):
        items[x] = str(i+1)
    for i, x in enumerate(free):
        items[x] = str(i+1 if i < 5 else rng.randint(1, 5))
    return ''.join(items)


def unary_domains(n, rooms, items):
    """Build all possible one-person predicates. Positions and operands are zero based."""
    playable = {x for x, item in enumerate(items) if item in '012'}
    for j in range(n):
        yield 'R', j, {x for x in playable if x//n == j}
        yield 'C', j, {x for x in playable if x%n == j}
        if j < n-1:
            inside = {x for x in playable if rooms[x] == str(j+1)}
            yield 'I', j, inside
            yield 'N', j, playable - inside
    for j in range(5):
        places = {x for x, kind in enumerate(items) if kind == str(j+1)}
        if j < 2:
            yield 'F', j, places
        yield 'A', j, playable & {y for x in places for y in neighbours(x, n)}
        yield 'S', j, {x for x in playable if any(x//n == y//n for y in places)}
        yield 'D', j, {x for x in playable if any(x%n == y%n for y in places)}


def relation(op, a, b, n):
    delta = b//n - a//n if op in 'UV' else b%n - a%n
    return delta == 1 if op in 'VH' else delta > 0


@lru_cache(None)
def masks(n):
    """Restrict other people's positions after assigning a cell."""
    return {op: [sum(1 << y for y in range(n*n)
                     if x//n != y//n and x%n != y%n and
                     (op == '*' or relation(op, x, y, n) if op.isupper() or op == '*'
                      else relation(op.upper(), y, x, n)))
                 for x in range(n*n)] for op in '*ULVHulvh'}


def unique(n, playable, domains, clues):
    restrictions = masks(n)
    allowed = [playable] * n
    edges = [['*']*n for _ in range(n)]
    for op, i, j in clues:
        if op in 'ULVH':
            edges[i][j], edges[j][i] = op, op.lower()
        else:
            allowed[i] &= domains[op, j]

    def count(state, left):
        if not left:
            return 1
        i = min(left, key=lambda k: state[k].bit_count())
        remaining = left - {i}
        choices = state[i]
        total = 0
        while choices:
            bit = choices & -choices
            choices ^= bit
            x = bit.bit_length()-1
            other = state.copy()
            for j in remaining:
                other[j] &= restrictions[edges[i][j]][x]
                if not other[j]:
                    break
            else:
                total += count(other, remaining)
                if total > 1:
                    return total
        return total

    return count(allowed, set(range(n))) == 1


def deduce(rng, n, solution, rooms, items):
    domains = {(op, j): sum(1 << x for x in positions)
               for op, j, positions in unary_domains(n, rooms, items)}
    playable = sum(1 << x for x, kind in enumerate(items) if kind in '012')
    clues = []
    for i, x in enumerate(solution):
        for ops in ('AFSD', 'IN', 'RC'):
            possible = [(op, i, j) for (op, j), domain in domains.items()
                        if op in ops and domain & (1 << x) and domain != playable]
            if possible:
                clues.append(rng.choice(possible))
        for j, y in enumerate(solution[:i]):
            choices = [(op, a, b) for op in 'ULVH' for a, b in ((i, j), (j, i))
                       if relation(op, solution[a], solution[b], n)]
            clues.append(rng.choice(choices))
    # Prefer evidence about the setting over explicit coordinates.
    rng.shuffle(clues)
    for clue in sorted(clues, key=lambda c: c[0] not in 'RC'):
        clues.remove(clue)
        if not unique(n, playable, domains, clues):
            clues.append(clue)
    ops = [c[0] for c in clues]
    if (sum(op in 'AFSD' for op in ops) >= 2 and any(op in 'IN' for op in ops)
            and any(op in 'ULVH' for op in ops) and any(i == n-1 for _, i, _ in clues)
            and len(clues) <= 18):
        rng.shuffle(clues)
        return ''.join(f'{op}{i+1}{j+1}' for op, i, j in clues)


def generate():
    rng = Random(13071982)
    for n in (5, 6, 7):
        seen = set()
        while len(seen) < 200:
            solution = tuple(r*n+c for r, c in zip(rng.sample(range(n), n), rng.sample(range(n), n)))
            if solution in seen:
                continue
            rooms = floor_plan(rng, n, solution)
            items = furnish(rng, n, solution)
            clues = deduce(rng, n, solution, rooms, items)
            if clues:
                location = 1 + ((n-5)*200 + len(seen)) % 6
                seen.add(solution)
                answer = ''.join(f'{x//n+1}{x%n+1}' for x in solution)
                yield str(location) + rooms + answer + items + clues + '\n'


def verify(records):
    """Independent full search on serialized clues. Do not assume the culprit condition."""
    assert len(records) == len(set(records)) == 600
    for index, line in enumerate(records):
        n = 5 + index // 200
        assert line.endswith('\n') and int(line[0]) in range(1, 7)
        rooms = line[1:1+n*n]
        for room in map(str, range(1, n)):
            group = {rooms.index(room)}
            for _ in range(rooms.count(room)):
                group |= {b for a in group for b in neighbours(a, n) if rooms[b] == room}
            assert len(group) == rooms.count(room) >= 2
        pos = 1 + n*n
        solution = [(int(line[k])-1)*n + int(line[k+1])-1 for k in range(pos, pos+2*n, 2)]
        pos += 2*n
        items = line[pos:pos+n*n]
        assert set(items) == set('012345')
        packed = line[pos+n*n:-1]
        assert len(packed) % 3 == 0 and 0 < len(packed) <= 54
        domains = [{x for x, obj in enumerate(items) if obj in '012'} for _ in range(n)]
        edges = []
        for off in range(0, len(packed), 3):
            op, a, b = packed[off:off+3]
            i, j = int(a)-1, int(b)-1
            assert 0 <= i < n and 0 <= j < n
            if op in 'ULVH':
                edges.append((op, i, j))
                continue
            assert op in 'RCINAFSD'
            for x in list(domains[i]):
                row, col = divmod(x, n)
                if not {'R': row == j, 'C': col == j, 'I': rooms[x] == b, 'N': rooms[x] != b,
                        'F': items[x] == b, 'A': any(items[z] == b for z in neighbours(x, n)),
                        'S': b in items[row*n:row*n+n], 'D': b in items[col::n]}[op]:
                    domains[i].remove(x)

        def solve(state, free):
            if not free:
                yield state
                return
            k = min(free, key=lambda i: len(domains[i]))
            for x in domains[k]:
                if any(y is not None and (x//n == y//n or x%n == y%n) for y in state):
                    continue
                trial = state.copy()
                trial[k] = x
                for op, i, j in edges:
                    a, b = trial[i], trial[j]
                    if a is None or b is None:
                        continue
                    if not {'U': a//n < b//n, 'L': a%n < b%n,
                            'V': a//n+1 == b//n, 'H': a%n+1 == b%n}[op]:
                        break
                else:
                    yield from solve(trial, free - {k})

        assert list(solve([None]*n, set(range(n)))) == [solution], index
        assert sum(rooms[x] == rooms[solution[-1]] for x in solution[:-1]) == 1


LUA = '''-- Generated by scripts/generate_witness.py. Offsets every ten cases.
local witnessData=[[
%s]]
local witnessOffsets={%s}
local function witnessCase(id)
 local n=5+(id-1)//200
 local i=witnessOffsets[1+(id-1)//10]
 for j=1,(id-1)%%10 do i=witnessData:find("\\n",i,true)+1 end
 local loc=tonumber(witnessData:sub(i,i))
 local rooms=witnessData:sub(i+1,i+n*n)
 local answer=witnessData:sub(i+n*n+1,i+n*n+2*n)
 local p=i+n*n+2*n+1
 local items=witnessData:sub(p,p+n*n-1)
 local clues={}
 for k=p+n*n,witnessData:find("\\n",p,true)-1,3 do
  clues[#clues+1]=witnessData:sub(k,k+2)
 end
 return loc,rooms,answer,clues,items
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
    offsets = ','.join(str(1+sum(map(len, records[:i]))) for i in range(0, 600, 10))
    lua = (LUA % (raw, offsets)).encode('utf-8')
    assert len(lua) <= 90*1024
    if check:
        assert bank.read_bytes() == lua
    else:
        data.write_bytes(raw.encode('ascii'))
        bank.write_bytes(lua)
    print(f'Verified {len(records)} cases, each with exactly one placement and one culprit.')
