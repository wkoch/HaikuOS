"""Read package names, versions and hashes from a HaikuPorts hpkr v2 index.

Layout and tags: headers/private/package/hpkg/HPKGDefsPrivate.h and
headers/os/package/hpkg/{HPKGDefs,PackageAttributes}.h in Haiku. Reject
other formats rather than guessing. This is not a dependency solver.
"""
import struct
import zlib


def heap(raw):
    header = struct.Struct('>4sHHQHHIQQIIQQQ')
    (magic, start, version, size, minor, codec, chunk, packed, length,
     info, _, packages, pool, strings) = header.unpack_from(raw)
    if (magic != b'hpkr' or version != 2 or minor > 1 or start != header.size
            or size != len(raw) or packed != size-start or codec != 1 or chunk != 65536
            or not 0 < length <= 64*1024**2 or info+packages != length or pool >= packages):
        raise ValueError('Formato do índice HaikuPorts incompatível')
    count = (length-1)//chunk
    end = size-count*2
    sizes = struct.unpack_from(f'>{count}H', raw, end)
    data = bytearray()
    for i in range(count+1):
        n = sizes[i]+1 if i < count else end-start
        expected = min(chunk, length-len(data))
        if not 0 < n <= expected or start+n > end:
            raise ValueError('Bloco de índice inválido')
        block = raw[start:start+n]
        if n != expected:
            reader = zlib.decompressobj()
            block = reader.decompress(block, expected+1)
            if len(block) != expected or not reader.eof or reader.unused_data:
                raise ValueError('Compressão do índice inválida')
        data.extend(block)
        start += n
    table = data[info:info+pool].split(b'\0')
    if len(table) != strings+2:
        raise ValueError('Tabela de strings inválida')
    return table[:strings], data[info+pool:]


def select(raw, names):
    table, data = heap(raw)
    pos = 0

    def leb():
        nonlocal pos
        value = 0
        for shift in range(0, 64, 7):
            byte = data[pos]
            pos += 1
            value |= (byte & 127) << shift
            if byte < 128:
                return value
        raise ValueError('Inteiro inválido no índice')

    def attrs(depth=0):
        nonlocal pos
        if depth > 12:
            raise ValueError('Índice excede a profundidade esperada')
        while code := leb():
            tag = code-1
            kind, encoding = (tag >> 7) & 7, (tag >> 11) & 3
            if kind == 3 and encoding == 1:
                value = table[leb()]
            elif kind == 3 and encoding == 0:
                end = data.index(0, pos)
                value = data[pos:end]
                pos = end+1
            elif kind in (1, 2):
                end = pos + (1 << encoding)
                value = int.from_bytes(data[pos:end], 'big')
                pos = end
            else:
                raise ValueError('Tipo de atributo incompatível')
            children = list(attrs(depth+1)) if tag & 1024 else []
            yield tag & 127, value, children

    selected = {}
    for key, name, fields in attrs():
        if key != 54:
            raise ValueError('Atributo inesperado na raiz')
        name = name.decode()
        if name not in names:
            continue
        if name in selected:
            raise ValueError(f'Pacote duplicado no índice: {name}')
        values = {k: v for k, v, _ in fields}
        parts = {k: v for key, _, children in fields if key == 22 for k, v, _ in children}
        arch = {0: 'any', 4: 'x86_64'}[values[21]]
        version = values[22].decode()
        for k, prefix in ((23, '.'), (24, '.'), (36, '~')):
            if k in parts:
                version += prefix + parts[k].decode()
        filename = f'{name}-{version}-{parts[25]}-{arch}.hpkg'
        selected[name] = (filename, values[35].decode())
    if pos != len(data) or selected.keys() != names:
        raise ValueError('Índice incompleto. Revise a lista de dependências do Firefox.')
    return dict(selected.values())
