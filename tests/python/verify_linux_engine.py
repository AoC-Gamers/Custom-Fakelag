"""Check the production packet contract on ELF32 file slices, without executing engine code."""
import argparse
import ctypes as ct
import hashlib
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[2]
NAMES = ('_Z13NET_LagPacketbP11netpacket_s', '_Z13NET_GetPacketiPh',
         '_Z17NET_ProcessSocketiP28IConnectionlessPacketHandler',
         '_Z19NET_ReceiveDatagramiP11netpacket_s', '_Z17NET_GetLoopPacketP11netpacket_s',
         '_ZN8CBitRead12StartReadingEPKviii', '_ZL11net_packets', 'net_time')


class Code(ct.Structure):
    _fields_ = [('data', ct.c_void_p), ('size', ct.c_size_t), ('address', ct.c_uint32)]


def read_symbols(data):
    header = struct.unpack_from('<16sHHIIIIIHHHHHH', data)
    if data[:6] != b'\x7fELF\x01\x01' or header[1:3] != (3, 3) or header[11] != 40:
        raise ValueError('Expected ELF32 little endian i386 shared object')
    sections = [struct.unpack_from('<10I', data, header[6] + i * 40) for i in range(header[12])]
    symbols = {}
    for section in sections:
        if section[1] != 2 or section[9] != 16:
            continue
        names = sections[section[6]]
        strings = data[names[4]:names[4] + names[5]]
        for offset in range(section[4], section[4] + section[5], 16):
            name, addr, size, _, _, index = struct.unpack_from('<IIIBBH', data, offset)
            if name >= len(strings):
                raise ValueError('Invalid string index')
            key = strings[name:strings.index(b'\0', name)].decode('ascii', errors='replace')
            if key not in NAMES:
                continue
            owner = sections[index]
            relative = addr - owner[3]
            is_code = key in NAMES[:6]
            if (key in symbols or not size or relative < 0 or relative + size > owner[5]
                    or not owner[2] & (4 if is_code else 1)):
                raise ValueError(f'Unexpected location or size for {key}')
            pos = owner[4] + relative
            if is_code and pos + size > len(data):
                raise ValueError('Truncated function')
            symbols[key] = (addr, size, pos)
    if set(symbols) != set(NAMES) or symbols['net_time'][1] != 8 or symbols['_ZL11net_packets'][1] < 20:
        raise ValueError('Missing packet symbols or incompatible storage')
    return symbols


def verify(data, validator):
    symbols = read_symbols(data)
    validator.argtypes = (ct.POINTER(Code), ct.c_uint32, ct.c_uint32)
    validator.restype = ct.c_char_p
    functions = (Code * 6)()
    buffers = []
    for i, name in enumerate(NAMES[:6]):
        addr, size, pos = symbols[name]
        buffers.append(ct.create_string_buffer(data[pos:pos+size]))
        functions[i] = Code(ct.addressof(buffers[-1]), size, addr)
    table, clock = (symbols[name][0] for name in NAMES[6:])
    failure = validator(functions, table, clock)
    if failure:
        raise ValueError(failure.decode())
    for index, offset in ((0, 10), (1, 19), (1, 0x46), (1, 0xd5), (1, 0x112),
                          (2, 0x10d), (2, 0x38f), (3, 0x74), (4, 0x164), (5, 0)):
        buf = buffers[index]
        saved = buf[offset]
        buf[offset] = bytes([saved[0] ^ 1])
        if not validator(functions, table, clock):
            raise ValueError(f'Mutation accepted for {NAMES[index]}+{offset}')
        buf[offset] = saved
    digest = hashlib.sha256(data).hexdigest()
    reference = 'unrecognized'
    for path in (ROOT / 'tests/fixtures').glob('linux-engine-*.json'):
        manifest = json.loads(path.read_text())
        if manifest['sha256'] == digest:
            reference = manifest['steam_build_id']
            for name, address in manifest['symbols'].items():
                if symbols[name][0] != int(address, 16):
                    raise ValueError(f'Symbol mismatch: {name}')
    print(f'ELF32 i386: packet contract passed, 10 mutations refused, reference={reference}, SHA256={digest}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('module', type=Path)
    parser.add_argument('checker', type=Path)
    args = parser.parse_args()
    try:
        verify(args.module.read_bytes(), ct.CDLL(str(args.checker.resolve())).ValidatePackets)
    except (IndexError, ValueError, struct.error) as exc:
        raise SystemExit(str(exc)) from exc
