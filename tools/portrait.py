"""Pack only view-dependent paint, contours and open-eye offsets for the live renderer."""
import base64
import gzip
import itertools
import json
import struct
import sys
from pathlib import Path
from female_base import header


def pack(path):
	raw = path.read_bytes()
	data, start = header(raw)
	payload = bytearray()
	groups = []
	first = 0
	for group in data['groups']:
		if not any(t[0] in (1, 5, 6, 7) for t in group['tags']):
			continue

		def store(ref, width):
			offset, size = ref
			pos = len(payload)
			payload.extend(raw[start+offset:start+offset+width*size])
			return pos

		n = group['x'][1]//3
		keys = {k: store(ref, 2) for k, ref in group['offsets'].items() if not k.startswith('C')}
		style = group['tags'][0][0]
		height = store(group['x'], 2) if style in (1,6) else None
		color = store(group['color'], 1)
		side = store(group['extra'], 1) if group.get('extra') else None
		if len(payload)%2:
			payload.append(0)
		outline = None
		for tag, ink, (offset, count) in group['tags']:
			if tag != 0:
				continue
			indices = list(itertools.accumulate(struct.unpack_from('<%di'%count, raw, start+offset)))
			assert min(indices) >= 0 and max(indices) < n
			outline = [len(payload), count, ink]
			payload.extend(struct.pack('<%dH'%count, *indices))
		groups.append(dict(first=first, n=n, keys=keys, style=style, height=height, color=color, side=side, outline=outline))
		first += n
		if len(payload)%2:
			payload.append(0)
	return dict(groups=groups, angles=data['angles'], size=first, data=base64.b64encode(gzip.compress(payload,mtime=0)).decode())


if __name__ == '__main__':
	Path(sys.argv[2]).write_text('export const portraitData = '+json.dumps(pack(Path(sys.argv[1])))+';\n')
