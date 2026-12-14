"""Read registration metadata from compiled test descriptors."""
import struct

DESCRIPTOR_SIZE = 32

def metadata_manifest(objects):
    """Read policies from the same compiled descriptors as the ROM registry."""
    exports = {s.name: (o, s, 0) for o in objects for s in o.symbols
               if s.info >> 4 and 0 < s.section < len(o.sections)}

    def raw(ref, offset=0, size=4):
        o, s, add = ref
        if o.sections[s.section].kind == 8: return bytes(size)
        return o.contents(s.section)[s.value + add + offset:s.value + add + offset + size]

    def word(ref, offset=0): return struct.unpack(">I", raw(ref, offset))[0]

    def pointer(ref, offset=0):
        o, s, add = ref
        rel = o.relocations[s.section].get(s.value + add + offset)
        if rel is None: return None
        i, kind = rel
        if kind != 2: raise ValueError("metadata pointer must use R_MIPS_32")
        symbol = o.symbols[i]
        target = (o, symbol, 0) if 0 < symbol.section < len(o.sections) else exports.get(symbol.name)
        if target is None: raise ValueError(f"unresolved metadata {symbol.name}")
        return target[0], target[1], target[2] + word(ref, offset)

    def string(ref):
        if ref is None: return None
        o, symbol, add = ref
        return o.contents(symbol.section)[symbol.value + add:].split(b"\0", 1)[0].decode("ascii")

    def shifted(ref, offset): return ref[0], ref[1], ref[2] + offset

    tests, services, stacks = [], {}, {}
    for obj in objects:
        for symbol in obj.symbols:
            if not 0 < symbol.section < len(obj.sections) or not obj.names[symbol.section].startswith(".rodata.accu64.tests."): continue
            if not symbol.size: continue
            for offset in range(0, symbol.size - DESCRIPTOR_SIZE, DESCRIPTOR_SIZE):
                ref = obj, symbol, offset
                ident, = struct.unpack(">H", raw(ref, 0, 2))
                row = dict(id=ident, table=symbol.name, name=string(pointer(ref, 4)), flags=word(ref, 24))
                row.update(zip(("observation", "on_demand", "expansion"), map(bool, raw(ref, 12, 3))))
                meta = pointer(ref, 28)
                row["ranges"], row["values"], row["aliases"], row["placements"] = [], [], [], []
                row["prefills"] = []
                if meta:
                    size = word(meta)
                    if size: stacks[(str(meta[0].path), meta[1].name, meta[2])] = size
                    service = pointer(meta, 8)
                    if service:
                        if service[2] or not service[1].info >> 4: raise ValueError("service must name a global object")
                        services[service[1].name] = word(service)
                    params = pointer(meta, 12)
                    row["parameter_filter"] = bool(params and pointer(params, 24))
                    row["custom_selector"] = bool(params and pointer(params, 28))
                    if params:
                        ranges, values, aliases = pointer(params, 0), pointer(params, 8), pointer(params, 16)
                        for i in range(word(params, 4)):
                            r = shifted(ranges, 16 * i)
                            row["ranges"].append([word(r), word(r, 4), word(r, 8), string(pointer(r, 12))])
                        row["values"] = [word(values, 4 * i) for i in range(word(params, 12))]
                        for i in range(word(params, 20)):
                            a = shifted(aliases, 16 * i)
                            row["aliases"].append(dict(name=string(pointer(a)), value=word(a, 8), bytes=word(a, 12)))
                    catalog = pointer(meta, 16)
                    if catalog:
                        row["catalog"] = dict(name=string(pointer(catalog)), command=string(pointer(catalog,4)),
                            initial=word(pointer(catalog,8)), max=word(catalog,12), modes=word(meta,20))
                    trace = pointer(meta,36)
                    if trace:
                        row["trace"] = dict(name=string(pointer(trace)), label=string(pointer(trace,4)), kind=word(trace,8))
                    detail = pointer(meta,32)
                    if detail:
                        row["detail"] = dict(label=string(pointer(detail)), format=word(detail,4))
                    row["persistent_capture"] = bool(pointer(meta,28))
                    placements = pointer(meta, 44)
                    for i in range(word(meta, 48)):
                        place = shifted(placements, i * 24)
                        row["placements"].append(dict(object=string(pointer(place)), section=string(pointer(place,4)),
                            rank=word(place,8), alignment=word(place,12),
                            end_symbol=string(pointer(place,16)), start_symbol=string(pointer(place,20))))
                    prefills = pointer(meta, 52)
                    for i in range(word(meta, 56)):
                        contract = shifted(prefills, 28 * i)
                        forbidden = pointer(contract, 12)
                        row["prefills"].append(dict(object=string(pointer(contract)),
                            body=string(pointer(contract,4)), span=string(pointer(contract,8)),
                            forbidden=[string(pointer(forbidden,4*j)) for j in range(word(contract,16))],
                            alignment=word(contract,20), capacity=word(contract,24)))
                tests.append(row)
    return dict(tests=sorted(tests, key=lambda r: r["id"]), stack_bytes=sum(stacks.values()),
                services=sorted(services, key=lambda name: (services[name], name)))

