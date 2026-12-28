"""Pack neutral portrait, trunk and hands from unpacked binary streams."""
import json
import struct
import sys
from pathlib import Path


def header(raw):
	n = struct.unpack_from('<I', raw)[0]
	return json.loads(raw[4:4+n]), n+4


def pack(folder):
	raw = (folder/'PORTRAIT').read_bytes()
	data, start = header(raw)
	out = bytearray()
	for group in data['groups']:
		if not any(style in (1, 5, 6, 7) for style, _, _ in group['tags']):
			continue

		def block(key, width):
			offset, count = group[key]
			return raw[start+offset:start+offset+count*width]

		n = group['x'][1]//3
		assert 0 < n < 65536
		indices = []
		for style, _, (offset, count) in group['tags']:
			if not style:  # reversed outline pass
				continue
			i = 0
			for delta in struct.unpack_from('<%di' % count, raw, start+offset):
				i += delta
				assert 0 <= i < n
				indices.append(i)
		closed = group['offsets'].get('C0')
		out += struct.pack('<III', 4 if closed else 1, n, len(indices))
		out += block('x', 2)+block('normal', 2)+block('color', 1)
		out += struct.pack('<%dH' % len(indices), *indices)
		if closed:
			offset, count = closed
			assert count == n*3
			out += raw[start+offset:start+offset+2*count]

	raw = (folder/'ACTOR').read_bytes()
	meta, offset = header(raw)
	for kind, n, count in meta['meshes']:
		uv = (offset+26*n+3) & ~3
		end = uv+8*n+2*count
		if kind == 4:
			out += struct.pack('<III', 2, n, count)
			for side in meta['limbs']:
				for point in side:
					out += struct.pack('<3d', *point)
			out += raw[offset:offset+26*n]+raw[uv:end]
			break
		offset = (end+3) & ~3
	else:
		raise ValueError('missing body')
	hands = (folder/'HANDS').read_bytes()
	n, count = struct.unpack_from('<II', hands)
	assert len(hands) == 8+28*n+2*count
	out += struct.pack('<I', 3)+hands
	return out


if __name__ == '__main__':
	Path(sys.argv[2]).write_bytes(pack(Path(sys.argv[1])))
