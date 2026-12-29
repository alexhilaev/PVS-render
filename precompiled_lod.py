"""Compile far geometry, not runtime geometry simplification.

Each stair flight becomes two flat landings and ONE full-height riser at
its middle boundary. Other stair-divider edges are removed from the far stream;
enclosing walls/openings remain. Window recipes remove only tiny lips.
"""


def compile_lod(vertices, sectors, segs, leaves, runs, threshold):
    if not 0 <= threshold <= 16384:
        raise ValueError('PRECOMPILED_LOD must be between 0 and 16384 world units')
    far_sectors = list(sectors)
    flags = [0]*len(segs)
    sets, kinds, proxies = [], [], []
    internal_stair_segs, proxy_riser_segs = set(), set()
    if threshold:
        sector_uses = {}
        for run in runs:
            for sector in run['sectors']:
                sector_uses[sector] = sector_uses.get(sector, 0)+1
        for run in runs:
            chain = run['sectors']
            pairs = list(zip(chain, chain[1:]))
            if (len(chain) < 3 or any(sector_uses[s] != 1 for s in chain) or
                    any(not 0 < sectors[b][0]-sectors[a][0] <= 32 or
                        sectors[a][1] != sectors[b][1] for a,b in pairs)):
                continue
            split = len(chain)//2
            low, high = chain[0], chain[-1]
            changed = set()
            for index, sector in enumerate(chain):
                floor = sectors[low if index < split else high][0]
                if floor != sectors[sector][0]:
                    far_sectors[sector] = (floor, *sectors[sector][1:])
                    changed.add(sector)
            affected = {leaf for leaf,(first,count,_) in enumerate(leaves)
                        if any(front in changed or back in changed
                               for a,b,front,back,*_ in segs[first:first+count])}
            if not affected:
                continue
            sets.append(affected); kinds.append({'stairs'})
            adjacent_pairs = {pair for pair in pairs} | {(b,a) for a,b in pairs}
            central = (chain[split-1], chain[split])
            internal_stair_segs.update(i for i,(_,_,front,back,*_) in enumerate(segs)
                                       if back >= 0 and (front,back) in adjacent_pairs)
            proxy_riser_segs.update(i for i,(_,_,front,back,*_) in enumerate(segs)
                                    if back >= 0 and
                                    ((front,back)==central or (front,back)==(central[1],central[0])))
            proxies.append(dict(sectors=list(chain),near_risers=len(chain)-1,
                                far_risers=1,split=split,
                                floor=sectors[low][0],top=sectors[high][0]))
        for leaf,(first,count,_) in enumerate(leaves):
            affected = False
            for i in range(first,first+count):
                a,b,f,bk,*_ = segs[i]
                if bk < 0 or f == bk:
                    continue
                front, back = sectors[f], sectors[bk]
                upper, lower = front[1]-back[1], back[0]-front[0]
                x,y = vertices[a]; u,v = vertices[b]
                if (upper > 0 and lower > 0 and back[1]-back[0] >= 32 and
                        (x-u)**2+(y-v)**2 <= 96**2):
                    flags[i] = (1 if upper <= 8 else 0) | (2 if lower <= 8 else 0)
                    affected |= bool(flags[i])
            if affected:
                sets.append({leaf}); kinds.append({'window'})
    merged = []
    for ids, kind in zip(sets, kinds):
        remaining = []
        for other, other_kind in merged:
            if ids & other:
                ids |= other; kind |= other_kind
            else:
                remaining.append((other,other_kind))
        merged = remaining+[(ids,kind)]
    again = True
    while again:
        again = False
        for i in range(len(merged)):
            for j in range(i):
                if merged[i][0] & merged[j][0]:
                    merged[j][0].update(merged[i][0]); merged[j][1].update(merged[i][1])
                    merged.pop(i); again = True; break
            if again:
                break
    if len(merged) > 255:
        raise ValueError('LOD exceeds 255 coherent groups')
    leaf_group, boxes, groups = [0]*len(leaves), [], []
    for ids, kind in merged:
        points = [vertices[v] for leaf in ids
                  for a,b,*_ in segs[leaves[leaf][0]:leaves[leaf][0]+leaves[leaf][1]]
                  for v in (a,b)]
        boxes.append((min(x for x,y in points)-4,min(y for x,y in points)-4,
                      max(x for x,y in points)+4,max(y for x,y in points)+4))
        for leaf in ids:
            leaf_group[leaf] = len(boxes)
        groups.append(dict(kind='+'.join(sorted(kind)),leaves=sorted(ids)))
    ranges, encoded, omitted = [], [], 0
    for leaf,(first,count,_) in enumerate(leaves):
        start = len(encoded)
        if leaf_group[leaf]:
            for i in range(first,first+count):
                a,b,f,bk,*_ = segs[i]
                if i in internal_stair_segs and i not in proxy_riser_segs:
                    omitted += 1
                elif bk >= 0 and far_sectors[f][:2] == far_sectors[bk][:2]:
                    omitted += 1
                else:
                    encoded.append(i)
        ranges.append((start,len(encoded)-start))
    for group in groups:
        ids = group['leaves']
        group['near_segments'] = sum(leaves[leaf][1] for leaf in ids)
        group['far_segments'] = sum(ranges[leaf][1] for leaf in ids)
    return dict(ranges=ranges if threshold else [],segs=encoded,
                leaf_group=leaf_group if threshold else [],boxes=boxes,
                sectors=far_sectors if threshold else [],
                flags=flags if threshold else [],groups=groups,omitted=omitted,
                proxies=proxies,windows=sum(bool(f) for f in flags),threshold=threshold)

