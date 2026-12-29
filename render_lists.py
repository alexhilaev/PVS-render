"""Offline camera-region arrangement and exact BSP-order render streams.

BSP partitions are extended through the camera domain. Integer halfplanes
(cross <= 0 / cross >= 1) preserve the runtime's strict side test, including
cameras exactly on a split. Fractions are used for all geometric proofs.
"""
from fractions import Fraction


def compile_render_lists(nodes, leaves, root, vertices=None, segs=None, sectors=None, leaf_bounds=None, render_distance=None, visibility_compiler=None):
    def cross(node, p):
        x, y, dx, dy, _ = node
        return dx*(p[1]-y)-dy*(p[0]-x)

    def clip(poly, node, positive):
        # Integer camera coordinates make the open positive halfplane >= 1.
        values = [cross(node, p)-(1 if positive else 0) for p in poly]
        output = []
        for i, a in enumerate(poly):
            b = poly[(i+1) % len(poly)]
            va, vb = values[i], values[(i+1) % len(poly)]
            ina, inb = (va >= 0, vb >= 0) if positive else (va <= 0, vb <= 0)
            if ina:
                output.append(a)
            if ina != inb:
                t = va/(va-vb)
                output.append((a[0]+(b[0]-a[0])*t, a[1]+(b[1]-a[1])*t))
        return list(dict.fromkeys(output))

    locator, regions, region_chunks, chunks, chunk_leaves = [], [], [], [], []
    chunk_ids, order_ids = {}, {}
    max_depth = 0
    masks, mask_ids, region_masks = [], {}, []
    stride = (len(leaves)+7)//8
    eligible = []
    if vertices is not None:
        for first,count,_ in leaves:
            edges = []
            for a,b,front,back,*_ in segs[first:first+count]:
                if back >= 0 and sectors[front][:2] == sectors[back][:2]:
                    continue
                x,y = vertices[a]
                u,v = vertices[b]
                edges.append((x,y,u-x,v-y))
            eligible.append(edges)

    def intern_mask(bits):
        key = bytes(bits)
        if key not in mask_ids:
            mask_ids[key] = len(mask_ids)
            masks.extend(bits)
        return mask_ids[key]

    def visibility(poly, order):
        context = visibility_compiler.compile_region(poly, order) if visibility_compiler is not None else None
        # Homogeneous integer coordinates make every sign proof exact without
        # millions of Fraction operations in the segment/region cross product.
        points = []
        for x,y in poly:
            denominator = x.denominator*y.denominator
            points.append((x.numerator*y.denominator,y.numerator*x.denominator,denominator))
        lo_x,hi_x = min(p[0] for p in poly),max(p[0] for p in poly)
        lo_y,hi_y = min(p[1] for p in poly),max(p[1] for p in poly)
        # Outward integer envelope; distance to it is a lower bound.
        box = (lo_x.numerator//lo_x.denominator,lo_y.numerator//lo_y.denominator,
               -((-hi_x.numerator)//hi_x.denominator),-((-hi_y.numerator)//hi_y.denominator))
        facing,near = bytearray(stride),bytearray(stride)
        for leaf in range(len(leaves)):
            possible = not eligible or any(
                dx*(py-y*d)-dy*(px-x*d) <= -d
                for x,y,dx,dy in eligible[leaf] for px,py,d in points)
            if not possible:
                continue
            if context is not None and visibility_compiler.hidden(leaf, leaves[leaf][2], context):
                continue
            facing[leaf//8] |= 1 << (leaf%8)
            close = True
            if leaf_bounds is not None:
                a,b,c,e = leaf_bounds[leaf][:4]
                dx,dy = max(a-box[2],box[0]-c,0),max(b-box[3],box[1]-e,0)
                radius = 1024 if render_distance is None else render_distance
                close = not radius or dx*dx+dy*dy <= radius*radius
            if close:
                near[leaf//8] |= 1 << (leaf%8)
        return intern_mask(facing),intern_mask(near)

    def emit_order(sides, poly):
        order = []
        def visit(ref):
            if ref & 0x8000:
                order.append(ref & 0x7fff)
            else:
                ch = nodes[ref][4]
                side = sides[ref]
                visit(ch[side])
                visit(ch[side ^ 1])
        visit(root)
        key = tuple(order)
        if key not in order_ids:
            first = len(region_chunks)
            for start in range(0, len(order), 8):
                part = tuple(order[start:start+8])
                if part not in chunk_ids:
                    chunk_ids[part] = len(chunks)
                    chunks.append((len(chunk_leaves), len(part)))
                    chunk_leaves.extend(part)
                region_chunks.append(chunk_ids[part])
            order_ids[key] = len(regions)
            regions.append((first, len(region_chunks)-first))
            region_masks.append(visibility(poly, order))
        return 0x80000000 | order_ids[key]

    def build(poly, pending, sides, depth):
        nonlocal max_depth
        max_depth = max(max_depth, depth)
        if len(locator) > 100000 or len(regions) > 100000:
            raise ValueError('render-list camera arrangement exceeds budget')
        split = []
        for ref in pending:
            values = [cross(nodes[ref], p) for p in poly]
            low, high = min(values), max(values)
            if high <= 0:
                sides[ref] = 0
            elif low >= 1:
                sides[ref] = 1
            else:
                # Only split if both integer-side relaxations are nonempty.
                a, b = clip(poly, nodes[ref], False), clip(poly, nodes[ref], True)
                if not a:
                    sides[ref] = 1
                elif not b:
                    sides[ref] = 0
                else:
                    balance = float(abs(high+low-1)/(high-low))
                    split.append((balance, ref, a, b))
        if not split:
            return emit_order(sides, poly)
        _, ref, a, b = min(split, key=lambda v: (v[0], v[1]))
        rest = [v[1] for v in split if v[1] != ref]
        index = len(locator)
        locator.append(None)
        left = build(a, rest, {**sides, ref: 0}, depth+1)
        right = build(b, rest, {**sides, ref: 1}, depth+1)
        locator[index] = (ref, (left, right))
        return index

    box = [(Fraction(x), Fraction(y)) for x, y in
           [(-8192, -8192), (8192, -8192), (8192, 8192), (-8192, 8192)]]
    entry = build(box, list(range(len(nodes))), {}, 0)
    # Choose dictionary granularity offline. Larger chunks reduce region-stream
    # overhead but share less often; use the smallest actual ROM representation.
    def pack(width):
        ranges, stream, dictionary, items, ids = [], [], [], [], {}
        for region,order in enumerate(order_ids):
            if render_distance is not None:
                mask_id = region_masks[region][int(render_distance > 0)]
                offset = mask_id*stride
                order = tuple(leaf for leaf in order if masks[offset+leaf//8] & (1 << (leaf%8)))
            first = len(stream)
            for start in range(0, len(order), width):
                part = order[start:start+width]
                if part not in ids:
                    ids[part] = len(dictionary)
                    dictionary.append((len(items), len(part)))
                    items.extend(part)
                stream.append(ids[part])
            ranges.append((first, len(stream)-first))
        cost = len(dictionary)*6+(len(stream)+len(items))*2
        return cost, width, ranges, stream, dictionary, items
    _, width, regions, region_chunks, chunks, chunk_leaves = min(
        (pack(width) for width in (4,8,16,32,64)), key=lambda data: data[0])
    if len(chunks) >= 65536 or len(leaves) >= 32768:
        raise ValueError('render-list dictionary exceeds word indices')
    if len(mask_ids) >= 65536:
        raise ValueError('render-list visibility masks exceed word indices')
    size = len(masks)+len(region_masks)*4+2+len(locator)*10 + (len(regions)+len(chunks))*6 + (len(region_chunks)+len(chunk_leaves))*2 + 4
    return dict(locator=locator, regions=regions, region_chunks=region_chunks,
                chunks=chunks, chunk_leaves=chunk_leaves, root=entry,
                masks=masks, region_masks=region_masks, mask_stride=stride, chunk_width=width,
                bytes=size, depth=max_depth)
