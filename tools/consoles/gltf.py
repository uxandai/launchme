"""Reads what the pack needs of a .glb: every piece of mesh in the scene's own place, its texture coordinates and its material."""
import io
import json
import struct

import numpy as np
from PIL import Image

KINDS = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
WIDTHS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}


class Scene:
    def __init__(self, path):
        data = path.read_bytes()
        size = struct.unpack('<I', data[12:16])[0]
        self.scene, self.blob = json.loads(data[20:20 + size]), memoryview(data)[28 + size:]
        self.materials = self.scene.get('materials') or [{}]

    def pose(self, node, time):
        """Turns the node so named as the scene's animation has it at that moment (its nearest key)."""
        for animation in self.scene['animations']:
            for channel in animation['channels']:
                target = channel['target']
                if target['path'] == 'rotation' and self.scene['nodes'][target['node']].get('name') == node:
                    keys = animation['samplers'][channel['sampler']]
                    at = int(np.abs(self.read(keys['input']) - time).argmin())
                    self.scene['nodes'][target['node']]['rotation'] = self.read(keys['output'])[at].tolist()

    def read(self, index):
        a = self.scene['accessors'][index]
        view = self.scene['bufferViews'][a['bufferView']]
        kind, width = np.dtype(KINDS[a['componentType']]), WIDTHS[a['type']]
        stride = view.get('byteStride') or width * kind.itemsize
        start = view.get('byteOffset', 0) + a.get('byteOffset', 0)
        out = np.lib.stride_tricks.as_strided(np.frombuffer(self.blob, np.uint8, (a['count'] - 1) * stride + width * kind.itemsize, start), (a['count'], width * kind.itemsize), (stride, 1))
        out = np.ascontiguousarray(out).view(kind)
        if a.get('normalized'):
            out = out / np.float32(np.iinfo(kind).max)
        return out.reshape(-1) if width == 1 else out

    def image(self, texture):
        source = self.scene['images'][self.scene['textures'][texture]['source']]
        view = self.scene['bufferViews'][source['bufferView']]
        start = view.get('byteOffset', 0)
        return Image.open(io.BytesIO(bytes(self.blob[start:start + view['byteLength']])))

    def pieces(self):
        """(the names from the root down, places, normals or None, coordinates or None, indices, material) of each."""
        nodes = self.scene['nodes']
        below = {child for node in nodes for child in node.get('children', [])}

        def own(node):
            if 'matrix' in node:
                return np.array(node['matrix'], np.float64).reshape(4, 4).T
            x, y, z, w = node.get('rotation', (0, 0, 0, 1))
            turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
            out = np.eye(4)
            out[:3, :3] = turn * np.array(node.get('scale', (1, 1, 1)))
            out[:3, 3] = node.get('translation', (0, 0, 0))
            return out

        def walk(index, above, names):
            node = nodes[index]
            place, names = above @ own(node), [*names, node.get('name', '')]
            if 'mesh' in node:
                mesh = self.scene['meshes'][node['mesh']]
                for piece in mesh['primitives']:
                    if piece.get('mode', 4) != 4:
                        continue
                    at = piece['attributes']
                    p = self.read(at['POSITION']) @ place[:3, :3].T + place[:3, 3]
                    n = self.read(at['NORMAL']) @ np.linalg.inv(place[:3, :3]) if 'NORMAL' in at else None
                    uv = self.read(at['TEXCOORD_0']) if 'TEXCOORD_0' in at else None
                    i = self.read(piece['indices']).astype(np.uint32) if 'indices' in piece else np.arange(len(p), dtype=np.uint32)
                    if np.linalg.det(place[:3, :3]) < 0: # Mirrored: its faces turn over.
                        i = i.reshape(-1, 3)[:, ::-1].reshape(-1)
                    yield [*names, mesh.get('name', '')], p, n, uv, i, piece.get('material', 0)
            for child in node.get('children', []):
                yield from walk(child, place, names)

        for index in self.scene['scenes'][self.scene.get('scene', 0)]['nodes'] if 'scenes' in self.scene else [k for k in range(len(nodes)) if k not in below]:
            yield from walk(index, np.eye(4), [])
