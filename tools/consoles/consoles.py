"""Gablota's consoles: the pack `consoles.zip` for the companion-assets release. Models from Open Console CAD (MIT), each with
its picture for where Direct3D does not draw it (Linux), and photographs (public domain, Wikimedia Commons) of a few it has none of.

    python consoles.py <work folder> [console ... | -]

The work folder holds raw/ (downloaded when missing) and LICENSE.txt, Open Console CAD's, and gets <name>.lmc, <name>.webp and consoles.zip. Needs
numpy, Pillow and the two programs beside this file (build.cpp with meshoptimizer's sources, preview.cpp) in <work>/bin.
"""
import json
import struct
import subprocess
import sys
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

from gltf import Scene

COMMIT = '1bed395a1c801e1657b756c82894d2aea88afde6'
SOURCE = f'https://raw.githubusercontent.com/tiansongyu/open-console-cad/{COMMIT}'
# What is not the console itself.
APART = ('Controller', 'Accessories', 'Cradle', 'Dock', 'Grip', 'Strap', 'MemoryCard', 'Nunchuk', 'Kinect', 'Cables', 'Stand')
# How it stands: 'flat' as on a shelf, 'up' a handheld with its face to the viewer, 'side' on its left side, 'right' on its
# right one; 'pad': the Wii U's controller alone.
MODELS = {
    '3ds': 'up', 'atari2600': 'flat', 'famicom': 'flat', 'gameboy': 'up', 'gba': 'up', 'megadrive': 'flat', 'n64': 'flat', 'nds': 'up',
    'ps1': 'flat', 'ps2': 'flat', 'ps4': 'flat', 'psp': 'up', 'psv': 'up', 'saturn': 'flat', 'seriesx': 'flat', 'sfc': 'flat',
    'steamdeck': 'up', 'switch': 'up', 'switch2': 'up', 'wii': 'right', 'wiiu': 'pad', 'xbox': 'flat', 'xbox360': 'right', 'xboxone': 'flat',
}
# How each material shines: roughness and how much of a metal it is, by its name in the drawings (they give nearly all of
# them the same dull plastic); 'console/name' goes first.
FINISH = {
    'metal': (0.30, 1), 'chrome': (0.10, 1), 'steel': (0.30, 1), 'gold': (0.25, 1), 'copper': (0.30, 1), 'rubber': (0.80, 0), 'black': (0.50, 0),
    'screen': (0.03, 0), 'bezel': (0.06, 0), 'gloss': (0.05, 0), 'white': (0.40, 0), 'jewel': (0.08, 0), 'led': (0.20, 0), 'wood': (0.35, 0),
    'ps4gloss': (0.04, 0), 'ps4matte': (0.48, 0),
    'psp/accent': (0.05, 0), 'psv/accent': (0.06, 0), 'ps2black': (0.46, 0), 'psgrey': (0.50, 0), 'darkpanel': (0.10, 0),
    'wiiwhite': (0.16, 0), 'wiiuwhite': (0.08, 0), 'indigo': (0.26, 0), 'agblcd': (0.08, 0), 'dmglcd': (0.14, 0), 'dmgbezel': (0.24, 0), 'dmgcase': (0.50, 0),
    '3ds/accent': (0.16, 0.45), 'nds/accent': (0.34, 0.35), 'n64grey': (0.36, 0), 'saturngrey': (0.42, 0), 'mdblack': (0.44, 0),
    'fcred': (0.36, 0), 'fccream': (0.36, 0), 'sfcgray': (0.44, 0), 'sfcface': (0.44, 0), 'atariblack': (0.55, 0), 'xbox/accent': (0.46, 0),
    'ivory': (0.38, 0), 'ventgray': (0.45, 0), 'seriesx/accent': (0.55, 0), 'matte': (0.50, 0), 'xboxone/gloss': (0.05, 0),
    'steamdeck/accent': (0.55, 0), 'shell': (0.48, 0),
}
# Parts the drawings paint wrongly: the console, how the part's name starts, the material it has instead.
PAINT = {('n64', 'DustFlap'): 'n64grey'}
# Consoles Open Console CAD has not (or not well), from Sketchfab, all CC BY 4.0. `turn`: degrees about X, Y and Z, in that order, that stand
# it with its front to the viewer; `drop`: materials and parts left out; `finish`, `tint`: a material's shine and linear colour in
# place of its own; `solid`: a see-through material drawn as if it were not; `wipe`: rectangles of a material's texture painted over (a
# game on a screen); `keep`: only these parts; `pose`: a part and the second of the animation that turns it as wanted; `bright`: what a
# material's texture is multiplied by. raw/<name>.glb comes from the page (signing in is needed) or from Objaverse's copy.
OTHERS = {
    'gamecube': dict(id='ff244730d22e4581a3f505201e63925e', title='Nintendo Gamecube Test', author='SiulLunar', turn=(0, 0, 0),
                     tint={'Mat_1_-1.002': (0.093, 0.072, 0.342), '0109_DarkSlateBlue': (0.093, 0.072, 0.342), 'Mat_1_-1': (0.42, 0.42, 0.44)}, finish={'Mat_1_-1.002': (0.30, 0), 'Mat_1_-1': (0.32, 0.25), 'Material': (0.12, 0)}),
    'gbc': dict(id='03c6fe28d45244d2acd55486e3cfee19', title='Game Boy Color', author='wikiti', turn=(0, 0, 0), solid=('Glass',), wipe={'Glass': [(72, 107, 411, 484, 0x7C8678), (562, 16, 924, 428, 0x0C0C0C)]}, finish={'Glass': (0.05, 0), 'Case': (0.36, 0)}),
    'mastersystem': dict(id='0ec998c9b9de4e7f956cab56bbca3c0f', title='Sega Master System', author='dark_igorek', turn=(0, 0, 0), drop=('cable', 'card', 'cartridge', 'control', 'floor')),
    'amiga': dict(id='9c21f636edd44371ac81ce1c3ff6c987', title='Commodore Amiga 500 || Computer', author='dark_igorek', turn=(0, 0, 0), drop=('amiga500_logo', 'amiga500_mouse', 'Object_14')),
    'dreamcast': dict(id='f82d99e4739e42f4abfc37cb97918cfc', title='Sega Dreamcast', author='zerescas', turn=(0, 0, 0), drop=('Disc', 'Laser', 'Cylinder'), solid=('Case',),
                      bright={'Case': (1, 1, 1)}, pose=('Door Axis', 0)),
    'ps3': dict(id='e6d74e84e4b34f3986052d48cb9e53c2', title='PS3 FAT', author='Pewter03', turn=(0, 0, 0)),
    'ps5': dict(id='8e602d71ddc94bf09731db9151fc7cd3', title='PlayStation 5 Set', author='Taohid Animation', turn=(0, 0, 0), drop=('Sketchfab Model_3',), tint={'Plastic_-_Textured_-_Regular': (0.80, 0.80, 0.81)}, finish={'Plastic_-_Textured_-_Regular': (0.45, 0)}), # That is the box they stand on.
    'dos': dict(id='556af16d476d4144bab11ed744a849e6', title='IBM PC XT 5150', author='denisstephane', turn=(0, 0, 0),
                tint={'Mat.4_0': (0.723, 0.665, 0.539), 'Mat.4_1': (0.723, 0.665, 0.539), 'Mat.25': (0.723, 0.665, 0.539), 'Mat.4': (0.584, 0.533, 0.418), 'marron': (0.397, 0.371, 0.314), 'marron2': (0.397, 0.371, 0.314)}),
}
# Photographs on Wikimedia Commons, all in the public domain; the author.
PHOTOS = {
    'gamecube': ('Nintendo-GameCube-Console-FL.jpg', 'Evan-Amos'),
    'gbc': ('Nintendo-Game-Boy-Color-FL.png', 'Evan-Amos'),
    'dreamcast': ('Sega-Dreamcast-Console-FL.png', 'Evan-Amos, cut out by Gunnar.offel'),
    'mastersystem': ('Sega-Master-System-Console-FL.png', 'Evan-Amos, cut out by Gunnar.offel'),
    'amiga': ('Amiga 500 Plus (transparent background) (no shadow).png', 'Sernot'),
    'dos': ('IBM PC XT (transparent).png', 'Hidalgo944, from Fried Dough'),
}
SIDE = 960 # Of a picture.
REST = ('-0.42', '0.34') # How a console stands at rest: console_model::rest_yaw, rest_pitch.
TRIANGLES = {'xbox360': 170000} # Many small holes.
KINDS = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}


def smoothed(p, given, i):
    """One vertex a corner, facing as the faces round it do: those within 19 degrees of its own, the large ones most. The
    drawings' own direction is finer and kept where it agrees; along some bevels it is wrong, which a mirror shows at once."""
    faces = i.reshape(-1, 3)
    corners = p[faces]
    given = given[faces].astype(np.float64)
    cross = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]).astype(np.float64)
    size = np.linalg.norm(cross, axis=1)
    kept = size > 1e-12
    source = faces[kept].reshape(-1)
    faces, corners, given, cross, size = faces[kept], corners[kept], given[kept].reshape(-1, 3), cross[kept], size[kept]
    way = cross / size[:, None]
    step = max(1e-9, float(np.abs(p).max()) * 2e-6)
    _, place = np.unique(np.round(corners.reshape(-1, 3) / step).astype(np.int64), axis=0, return_inverse=True)
    place = place.reshape(-1)
    face = np.repeat(np.arange(len(faces)), 3)
    order = np.argsort(place, kind='stable')
    count = np.bincount(place)
    start = np.concatenate([[0], np.cumsum(count)[:-1]])
    total = np.zeros((len(place), 3))
    for most in range(int(count.max()) if len(count) else 0): # The most-th face round each corner's place.
        has = np.nonzero(count[place] > most)[0]
        other = face[order[start[place[has]] + most]]
        near = np.einsum('ij,ij->i', way[face[has]], way[other]) > 0.9455
        np.add.at(total, has[near], cross[other[near]])
    length = np.linalg.norm(total, axis=1)
    n = np.where(length[:, None] > 1e-12, total / np.maximum(length, 1e-12)[:, None], way[face])
    given = given / np.maximum(np.linalg.norm(given, axis=1), 1e-12)[:, None]
    # Along a sharp edge that curves (an arched lid's rim) what the faces say depends on how they happen to be cut; there
    # the surface must face square to the edge's own way.
    corner = place.reshape(-1, 3)
    ends = np.stack([corner, np.roll(corner, -1, axis=1)], axis=2).reshape(-1, 2)
    ends = np.sort(ends, axis=1)
    edge, first, which, uses = np.unique(ends, axis=0, return_index=True, return_inverse=True, return_counts=True)
    which = which.reshape(-1)
    second = np.zeros(len(edge), np.int64)
    second[which] = np.arange(len(which)) # Its last use; with `first`, both faces of an edge used twice.
    sharp = (uses != 2) | (np.einsum('ij,ij->i', way[first // 3], way[second // 3]) <= 0.9455)
    spot = np.zeros((len(count), 3))
    spot[place] = corners.reshape(-1, 3)
    sharp &= edge[:, 0] != edge[:, 1]
    degree = np.bincount(edge[sharp].reshape(-1), minlength=len(count))
    sides = np.zeros((2, len(count), 3)) # The ways of a place's two sharp edges, each away from it.
    seen = np.zeros(len(count), np.int64)
    for a, b in np.concatenate([edge[sharp], edge[sharp][:, ::-1]]):
        if degree[a] == 2:
            sides[seen[a], a] = spot[b] - spot[a]
            seen[a] += 1
    long0, long1 = np.linalg.norm(sides[0], axis=1), np.linalg.norm(sides[1], axis=1)
    both = (degree == 2) & (long0 > 0) & (long1 > 0)
    d0, d1 = sides[0] / np.maximum(long0, 1e-12)[:, None], sides[1] / np.maximum(long1, 1e-12)[:, None]
    both &= np.einsum('ij,ij->i', d0, d1) < -0.86 # It goes on, within 30 degrees.
    along = d0 * long1[:, None] - d1 * long0[:, None] # The circle's tangent through three places.
    along /= np.maximum(np.linalg.norm(along, axis=1), 1e-12)[:, None]
    along[~both] = 0
    t = along[place]
    n = n - t * np.einsum('ij,ij->i', n, t)[:, None]
    n = n / np.maximum(np.linalg.norm(n, axis=1), 1e-12)[:, None]
    agrees = (np.einsum('ij,ij->i', given, way[face]) > 0.978) & (np.einsum('ij,ij->i', given, n) > 0.978) # 12 degrees.
    n = np.where(agrees[:, None], given, n)
    return corners.reshape(-1, 3), n.astype(np.float32), np.arange(len(face), dtype=np.uint32), source


def mesh_of(path, stance, name):
    data = path.read_bytes()
    size = struct.unpack('<I', data[12:16])[0]
    scene, blob = json.loads(data[20:20 + size]), memoryview(data)[28 + size:]

    def read(index):
        a = scene['accessors'][index]
        view = scene['bufferViews'][a['bufferView']]
        width = {'SCALAR': 1, 'VEC3': 3}[a['type']]
        assert 'byteStride' not in view or view['byteStride'] == width * np.dtype(KINDS[a['componentType']]).itemsize
        start = view.get('byteOffset', 0) + a.get('byteOffset', 0)
        out = np.frombuffer(blob, KINDS[a['componentType']], a['count'] * width, start)
        return out.reshape(-1, 3) if width == 3 else out

    places, normals, materials, indices, base = [], [], [], [], 0
    named = {x.get('name'): k for k, x in enumerate(scene['materials'])}
    for node in scene['nodes']:
        part = (node.get('extras') or {}).get('assembly', '')
        if 'mesh' not in node or ((part not in ('Controller', 'Display', 'PadInternal')) if stance == 'pad' else part.startswith(APART)):
            continue
        paint = next((look for (console, part), look in PAINT.items() if console == name and node.get('name', '').startswith(part)), None)
        for piece in scene['meshes'][node['mesh']]['primitives']:
            p = read(piece['attributes']['POSITION']) + np.array(node.get('translation', [0, 0, 0]), np.float32)
            p, n, i, _ = smoothed(p, read(piece['attributes']['NORMAL']), read(piece['indices']))
            places.append(p)
            normals.append(n)
            materials.append(np.full(len(p), piece['material'] if paint is None else named[paint], np.uint32))
            indices.append(i + base)
            base += len(p)
    p, n, m, i = np.concatenate(places), np.concatenate(normals), np.concatenate(materials), np.concatenate(indices)
    # The drawings lie on their backs: X across, Y to the rear, Z up. Here Y is up and Z towards the viewer.
    turn = {'flat': [[1, 0, 0], [0, 0, 1], [0, -1, 0]], 'up': [[1, 0, 0], [0, 1, 0], [0, 0, 1]], 'pad': [[1, 0, 0], [0, 1, 0], [0, 0, 1]],
            'side': [[0, 0, -1], [1, 0, 0], [0, -1, 0]], 'right': [[0, 0, 1], [-1, 0, 0], [0, -1, 0]]}[stance]
    turn = np.array(turn, np.float32)
    p, n = p @ turn.T, n @ turn.T
    used = p[np.unique(i)]
    low, high = used.min(0), used.max(0)
    p = p - (low + high) / 2
    p = p / np.linalg.norm(p[np.unique(i)], axis=1).max()
    looks = []
    for x in scene['materials']:
        r = x['pbrMetallicRoughness']
        finish = FINISH.get(f"{name}/{x.get('name')}") or FINISH.get(x.get('name')) or (0.45, 0)
        looks.append(r['baseColorFactor'][:3] + list(finish) + [-1])
    return looks, p.astype(np.float32), n.astype(np.float32), m, i, np.zeros((len(p), 2), np.float32), []


def other_mesh_of(path, spec):
    scene = Scene(path)
    if 'pose' in spec:
        scene.pose(*spec['pose'])
    places, normals, materials, spots, base = [], [], [], [], 0
    for names, p, n, uv, i, m in scene.pieces():
        named = [scene.materials[m].get('name', ''), *names]
        if any(name.startswith(tuple(spec.get('drop', ()))) for name in named) or (scene.materials[m].get('alphaMode') == 'BLEND' and named[0] not in spec.get('solid', ())):
            continue
        if spec.get('keep') and not any(name.startswith(tuple(spec['keep'])) for name in named):
            continue
        i = i.reshape(-1, 3)
        if n is None:
            flat = np.cross(p[i[:, 1]] - p[i[:, 0]], p[i[:, 2]] - p[i[:, 0]])
            n = np.zeros_like(p)
            np.add.at(n, i.reshape(-1), np.repeat(flat, 3, axis=0))
        p, n, _, source = smoothed(p.astype(np.float32), n, i.reshape(-1))
        if not len(p):
            continue
        uv = uv[source].astype(np.float64) if uv is not None else np.zeros((len(p), 2))
        corners = uv.reshape(-1, 3, 2) # Each triangle by whole pictures nearest the first one.
        corners = corners - np.floor(corners.min(axis=1, keepdims=True))
        places.append(p)
        normals.append(n)
        spots.append(corners.reshape(-1, 2))
        materials.append(np.full(len(p), m, np.uint32))
        base += len(p)
    p, n, m, uv = np.concatenate(places).astype(np.float64), np.concatenate(normals), np.concatenate(materials), np.concatenate(spots)
    x, y, z = np.radians(spec['turn'])
    turn = np.array([[np.cos(z), -np.sin(z), 0], [np.sin(z), np.cos(z), 0], [0, 0, 1]]) @ np.array([[np.cos(y), 0, np.sin(y)], [0, 1, 0], [-np.sin(y), 0, np.cos(y)]]) @ np.array([[1, 0, 0], [0, np.cos(x), -np.sin(x)], [0, np.sin(x), np.cos(x)]])
    p, n = p @ turn.T, n @ turn.T
    p = p - (p.min(0) + p.max(0)) / 2
    p = p / np.linalg.norm(p, axis=1).max()
    used, m = np.unique(m, return_inverse=True)
    looks, pictures, slots = [], [], {}
    for k, one in enumerate(used):
        x = scene.materials[one]
        r = x.get('pbrMetallicRoughness') or {}
        other = (x.get('extensions') or {}).get('KHR_materials_pbrSpecularGlossiness')
        colour = list(spec.get('bright', {}).get(x.get('name')) or (other.get('diffuseFactor') if other else r.get('baseColorFactor')) or (1, 1, 1, 1))[:3]
        rough, metal = (1 - other.get('glossinessFactor', 1), 0) if other else (r.get('roughnessFactor', 1), r.get('metallicFactor', 1))
        if not other and 'metallicRoughnessTexture' in r:
            mean = np.asarray(scene.image(r['metallicRoughnessTexture']['index']).convert('RGB')).reshape(-1, 3).mean(0) / 255
            rough, metal = rough * mean[1], metal * mean[2]
        rough, metal = spec.get('finish', {}).get(x.get('name'), (rough, metal))
        texture = (other.get('diffuseTexture') if other else r.get('baseColorTexture')) or {}
        slot = -1
        if x.get('name') in spec.get('tint', {}):
            colour = spec['tint'][x['name']]
        elif 'index' in texture:
            image = scene.image(texture['index']).convert('RGB')
            for *box, paint in spec.get('wipe', {}).get(x.get('name'), ()):
                image.paste((paint >> 16, paint >> 8 & 255, paint & 255), tuple(box))
            spread = np.asarray(image).reshape(-1, 3)
            if spread.std(0).max() < 4: # One plain colour.
                mean = spread.mean(0) / 255
                colour = list(np.array(colour) * np.where(mean <= 0.04045, mean / 12.92, ((mean + 0.055) / 1.055) ** 2.4))
            else:
                slot = slots.setdefault(texture['index'], len(slots))
                if slot == len(pictures):
                    pictures.append(image)
        looks.append([*colour, float(np.clip(rough, 0.03, 1)), float(np.clip(metal, 0, 1)), slot])
        if slot < 0:
            uv[m == k] = 0
    side = min(1024, max([image.width for image in pictures] + [image.height for image in pictures] + [64]))
    return looks, p.astype(np.float32), n.astype(np.float32), m.astype(np.uint32), np.arange(len(p), dtype=np.uint32), uv.astype(np.float32), [image.resize((side, side), Image.LANCZOS) for image in pictures]


def drawn(work, name):
    """The model as the launcher draws it at rest."""
    raw = work / 'picture.bgra'
    subprocess.run([work / 'bin' / 'preview.exe', work / f'{name}.lmc', str(SIDE * 2), raw, *REST], check=True, stdout=subprocess.DEVNULL)
    data = raw.read_bytes()
    raw.unlink()
    side = int((len(data) // 4) ** 0.5)
    return Image.frombuffer('RGBa', (side, side), data, 'raw', 'BGRa', 0, 1).resize((SIDE, SIDE), Image.BOX).convert('RGBA')


def photo(work, name):
    title = PHOTOS[name][0]
    raw = work / 'raw' / (name + Path(title).suffix)
    if not raw.exists():
        request = urllib.request.Request('https://commons.wikimedia.org/wiki/Special:FilePath/' + urllib.parse.quote(title), headers={'User-Agent': 'console-photo-lookup/1.0'})
        raw.write_bytes(urllib.request.urlopen(request, timeout=120).read())
    image = Image.open(raw)
    if image.mode == 'RGB': # On white: what the corners reach goes, and a pixel of its edge with it.
        filled = image.copy()
        for corner in ((0, 0), (image.width - 1, 0), (0, image.height - 1), (image.width - 1, image.height - 1)):
            ImageDraw.floodfill(filled, corner, (255, 0, 255), thresh=36)
        kept = Image.fromarray((np.any(np.asarray(filled) != (255, 0, 255), axis=2) * 255).astype(np.uint8))
        image.putalpha(kept.filter(ImageFilter.MinFilter(5)).filter(ImageFilter.GaussianBlur(1)))
    image = image.convert('RGBA')
    image = image.crop(image.getchannel('A').point(lambda a: 255 if a > 40 else 0).getbbox()).convert('RGBa')
    scale = SIDE * 0.86 / max(image.size)
    image = image.resize((round(image.width * scale), round(image.height * scale)), Image.LANCZOS)
    square = Image.new('RGBa', (SIDE, SIDE))
    square.paste(image, ((SIDE - image.width) // 2, (SIDE - image.height) // 2))
    return square.convert('RGBA')


def main():
    work = Path(sys.argv[1])
    known = {**MODELS, **OTHERS}
    names = [name for name in sys.argv[2:] if name in known] if len(sys.argv) > 2 else list(known) # '-': only the pack again.
    (work / 'raw').mkdir(parents=True, exist_ok=True)
    for name in names:
        raw = work / 'raw' / f'{name}.glb'
        if name in OTHERS and not raw.exists():
            sys.exit(f"{raw} is missing: https://sketchfab.com/3d-models/{OTHERS[name]['id']}")
        if not raw.exists():
            urllib.request.urlretrieve(f'{SOURCE}/site/public/models/{name}.glb', raw)
        looks, p, n, m, i, uv, pictures = other_mesh_of(raw, OTHERS[name]) if name in OTHERS else mesh_of(raw, MODELS[name], name)
        with open(work / 'mesh.bin', 'wb') as out:
            out.write(struct.pack('<3I', len(looks), len(p), len(i)))
            out.write(b''.join(struct.pack('<5fi', *map(float, look[:5]), int(look[5])) for look in looks))
            table = np.empty(len(p), np.dtype([('p', '<f4', 3), ('n', '<f4', 3), ('m', '<u4'), ('uv', '<f4', 2)]))
            table['p'], table['n'], table['m'], table['uv'] = p, n, m, uv
            out.write(table.tobytes())
            out.write(i.tobytes())
        files = []
        for k, picture in enumerate(pictures):
            files.append(work / f'texture{k}.jpg')
            picture.save(files[-1], quality=90, subsampling=0)
        subprocess.run([work / 'bin' / 'build.exe', work / 'mesh.bin', work / f'{name}.lmc', str(TRIANGLES.get(name, 110000)), *files], check=True)
        for file in files:
            file.unlink()
    (work / 'mesh.bin').unlink(missing_ok=True)
    done = [name for name in known if (work / f'{name}.lmc').exists()]
    photos = [name for name in PHOTOS if name not in done]
    for name in done:
        drawn(work, name).save(work / f'{name}.webp', quality=90, method=6)
    for name in photos:
        photo(work, name).save(work / f'{name}.webp', quality=90, method=6)
    credits = '\n'.join(f'{name}.webp: "{title}", {author}, public domain, Wikimedia Commons' for name, (title, author) in PHOTOS.items() if name in photos)
    credits += ''.join(f'\n{name}.lmc, {name}.webp: "{OTHERS[name]["title"]}" by {OTHERS[name]["author"]}, CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/), changed: simplified, relit, extras left out. https://sketchfab.com/3d-models/{OTHERS[name]["id"]}' for name in done if name in OTHERS)
    with zipfile.ZipFile(work / 'consoles.zip', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as pack:
        for name in done:
            pack.write(work / f'{name}.lmc', f'{name}.lmc')
        for name in [*done, *photos]:
            pack.write(work / f'{name}.webp', f'{name}.webp', zipfile.ZIP_STORED)
        pack.write(work / 'LICENSE.txt', 'LICENSE.txt')
        pack.writestr('CREDITS.txt', credits.strip() + '\n')
        pack.writestr('version.txt', '3.1\n') # pack_version in src/app/console_pack.cpp.
    print(len(done), 'models,', len(photos), 'photographs,', (work / 'consoles.zip').stat().st_size // 1024, 'KB')


if __name__ == '__main__':
    main()
