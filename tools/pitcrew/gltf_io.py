# SPDX-License-Identifier: MPL-2.0
# Copyright (c) 2026 retromodding90 and the Open-rFactor contributors
"""Binary glTF (.glb) read and written for the pit crew generator.

read_glb(path) gives the JSON document and the binary chunk; accessor(doc, binary, index) gives an accessor's data as
a numpy array (one row per element). GlbWriter builds a new file: buffers views, accessors, meshes, skins, nodes,
animations and images are added through its methods, then write(path) lays out the binary chunk (4-byte aligned) and
the JSON chunk.
"""
import json
import struct

import numpy as np

GLB_MAGIC = 0x46546C67
CHUNK_JSON = 0x4E4F534A
CHUNK_BIN = 0x004E4942

COMPONENT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
COMPONENT_OF = {np.dtype(v): k for k, v in COMPONENT.items()}
WIDTH = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
TYPE_OF = {v: k for k, v in WIDTH.items()}


def read_glb(path):
    """The document (dict) and the binary chunk (bytes) of a .glb file."""
    data = open(path, 'rb').read()
    magic, _version, length = struct.unpack_from('<III', data, 0)
    if magic != GLB_MAGIC:
        raise ValueError('%s: not a binary glTF' % path)
    doc, binary, offset = None, b'', 12
    while offset < length:
        size, kind = struct.unpack_from('<II', data, offset)
        chunk = data[offset + 8:offset + 8 + size]
        if kind == CHUNK_JSON:
            doc = json.loads(chunk)
        elif kind == CHUNK_BIN:
            binary = chunk
        offset += 8 + size
    return doc, binary


def accessor(doc, binary, index):
    """An accessor's elements as an array of shape (count, width) (count for a scalar)."""
    acc = doc['accessors'][index]
    view = doc['bufferViews'][acc['bufferView']]
    dtype = np.dtype(COMPONENT[acc['componentType']])
    width = WIDTH[acc['type']]
    start = view.get('byteOffset', 0) + acc.get('byteOffset', 0)
    stride = view.get('byteStride', 0) or dtype.itemsize * width
    count = acc['count']
    raw = np.frombuffer(binary, dtype=np.uint8, count=stride * (count - 1) + dtype.itemsize * width, offset=start)
    rows = np.lib.stride_tricks.as_strided(raw, shape=(count, dtype.itemsize * width), strides=(stride, 1))
    out = np.frombuffer(rows.copy().tobytes(), dtype=dtype).reshape(count, width)
    if acc.get('normalized') and dtype.kind in 'iu':
        out = out.astype(np.float32) / float(np.iinfo(dtype).max)
    return out[:, 0] if width == 1 else out


def image_bytes(doc, binary, index):
    """An image's encoded bytes and its MIME type."""
    img = doc['images'][index]
    view = doc['bufferViews'][img['bufferView']]
    start = view.get('byteOffset', 0)
    return binary[start:start + view['byteLength']], img.get('mimeType', '')


def short_float(v):
    """The shortest number that reads back as the same 32-bit float (the port reads glTF's numbers as such)."""
    return float(np.format_float_positional(np.float32(v), unique=True, trim='0'))


def _short_floats(obj):
    """The document with every number of it written that way (a smaller text to read, the same values)."""
    if isinstance(obj, float):
        return short_float(obj)
    if isinstance(obj, list):
        return [_short_floats(v) for v in obj]
    if isinstance(obj, dict):
        return {k: _short_floats(v) for k, v in obj.items()}
    return obj


class GlbWriter:
    """A new binary glTF built piece by piece; short_floats: its numbers written as 32-bit floats (the PS Vita's
    model)."""

    def __init__(self, short_floats=False):
        self.short_floats = short_floats
        self.doc = {'asset': {'version': '2.0', 'generator': 'Open-rFactor pit crew generator'},
                    'scene': 0, 'scenes': [{'nodes': []}], 'nodes': [], 'meshes': [], 'skins': [],
                    'animations': [], 'materials': [], 'textures': [], 'images': [], 'samplers': [],
                    'accessors': [], 'bufferViews': [], 'buffers': [{'byteLength': 0}]}
        self.blob = bytearray()
        self.pack = bytearray()   # the packed view's bytes (packed): laid out at write
        self.packed_at = []       # the accessors over it

    def view(self, data, target=None):
        """A buffer view over these bytes (4-byte aligned); its index."""
        while len(self.blob) % 4:
            self.blob.append(0)
        entry = {'buffer': 0, 'byteOffset': len(self.blob), 'byteLength': len(data)}
        if target:
            entry['target'] = target
        self.blob.extend(data)
        self.doc['bufferViews'].append(entry)
        return len(self.doc['bufferViews']) - 1

    def accessor(self, array, normalized=False, target=None, bounds=False):
        """An accessor over a numpy array of shape (count,) or (count, width); its index."""
        array = np.ascontiguousarray(array)
        width = 1 if array.ndim == 1 else array.shape[1]
        entry = {'bufferView': self.view(array.tobytes(), target), 'componentType': COMPONENT_OF[array.dtype],
                 'count': int(array.shape[0]), 'type': TYPE_OF[width]}
        if normalized:
            entry['normalized'] = True
        if bounds:
            flat = array.reshape(array.shape[0], width).astype(np.float64)
            entry['min'] = [float(v) for v in flat.min(axis=0)]
            entry['max'] = [float(v) for v in flat.max(axis=0)]
        self.doc['accessors'].append(entry)
        return len(self.doc['accessors']) - 1

    def packed(self, array, bounds=False, normalized=False):
        """An accessor over a numpy array kept in the file's one packed view (an animation's keys: thousands of small
        arrays, one view for all of them); its index."""
        array = np.ascontiguousarray(array)
        width = 1 if array.ndim == 1 else array.shape[1]
        while len(self.pack) % 4:
            self.pack.append(0)
        entry = {'bufferView': -1, 'byteOffset': len(self.pack), 'componentType': COMPONENT_OF[array.dtype],
                 'count': int(array.shape[0]), 'type': TYPE_OF[width]}
        if normalized:
            entry['normalized'] = True
        if bounds:
            flat = array.reshape(array.shape[0], width).astype(np.float64)
            entry['min'] = [float(v) for v in flat.min(axis=0)]
            entry['max'] = [float(v) for v in flat.max(axis=0)]
        self.pack.extend(array.tobytes())
        self.doc['accessors'].append(entry)
        self.packed_at.append(len(self.doc['accessors']) - 1)
        return self.packed_at[-1]

    def add(self, kind, entry):
        """An entry appended to the document's list of that kind; its index."""
        self.doc[kind].append(entry)
        return len(self.doc[kind]) - 1

    def write(self, path):
        if self.pack:
            v = self.view(bytes(self.pack))
            for i in self.packed_at:
                self.doc['accessors'][i]['bufferView'] = v
            self.pack, self.packed_at = bytearray(), []
        while len(self.blob) % 4:
            self.blob.append(0)
        self.doc['buffers'][0]['byteLength'] = len(self.blob)
        for kind in [k for k, v in self.doc.items() if isinstance(v, list) and not v]:
            del self.doc[kind]
        doc = _short_floats(self.doc) if self.short_floats else self.doc
        text = json.dumps(doc, separators=(',', ':')).encode('utf-8')
        text += b' ' * (-len(text) % 4)
        total = 12 + 8 + len(text) + 8 + len(self.blob)
        with open(path, 'wb') as f:
            f.write(struct.pack('<III', GLB_MAGIC, 2, total))
            f.write(struct.pack('<II', len(text), CHUNK_JSON))
            f.write(text)
            f.write(struct.pack('<II', len(self.blob), CHUNK_BIN))
            f.write(bytes(self.blob))
