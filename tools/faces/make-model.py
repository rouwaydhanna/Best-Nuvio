#!/usr/bin/env python3
"""Turns the two face models into the files the app reads (src/face_net.c).

    python3 tools/faces/make-model.py yunet.onnx sface.onnx

They come from OpenCV Zoo (github.com/opencv/opencv_zoo):
  models/face_detection_yunet/face_detection_yunet_2023mar.onnx    MIT, finds faces
  models/face_recognition_sface/face_recognition_sface_2021dec.onnx  Apache 2.0, tells them apart
Writes deploy/app/art/faces/find.bin and tell.bin. Needs numpy and onnx.

The file: "RFN1", the number of steps, 13 numbers per step (see STEP in face_net.c),
then the weights. A normalization is folded into the layer before it. The weights of the
1x1 layers and of the last one are one byte each with one scale per output, which makes
the package 10 MB larger instead of 39; the rest stay as they are.
"""
import hashlib, os, struct, sys
import numpy as np, onnx
from onnx import numpy_helper

SHA = {"find": "8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4",
       "tell": "0ba9fbfa01b5270c96627c4ef784da859931e02f04419c829e83484087c34e79"}
CONV, DEPTH, POOL, TWICE, ADD, SCALE, FULL = range(7)       # as in face_net.c
NONE, RELU, PRELU, SIGMOID = range(4)
HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "../../deploy/app/art/faces")


class File:
    def __init__(self): self.steps, self.blob, self.names = [], b"", {}
    def put(self, a):
        if a is None: return -1
        self.blob += b"\0" * (-len(self.blob) % 16)
        at = len(self.blob); self.blob += a.tobytes(); return at
    def id(self, name): return self.names.setdefault(name, len(self.names))
    def step(self, kind, a, b, out, cin, cout, k, stride, act, w=None, scale=None, bias=None, slope=None):
        # `scale` says that w holds bytes. Slope and scale never meet in a DEPTH step.
        self.steps.append([kind, self.id(a), self.id(b) if b else -1, self.id(out), cin, cout, k, stride, act,
                           self.put(w), self.put(scale), self.put(bias), self.put(slope)])
    def save(self, name, outs):
        head = b"RFN1" + struct.pack("<2i", len(self.steps), len(outs)) + struct.pack("<%di" % len(outs), *[self.id(o) for o in outs])
        head += b"".join(struct.pack("<13i", *s) for s in self.steps)
        head += b"\0" * (-(len(head) + 4) % 16)
        head += struct.pack("<i", len(head) + 4)            # the last number before the weights: where they start
        os.makedirs(OUT, exist_ok=True)
        with open(os.path.join(OUT, name), "wb") as f: f.write(head + self.blob)
        print(name, len(self.steps), "steps", len(head) + len(self.blob), "bytes")


def f32(a): return np.ascontiguousarray(a, np.float32)

def bytes_of(w):
    """One row per output: the largest weight of the row becomes 127."""
    s = np.abs(w).max(1) / 127.0; s[s == 0] = 1.0
    return np.clip(np.rint(w / s[:, None]), -127, 127).astype(np.int8), f32(s)

def convert(path, name, outs):
    data = open(path, "rb").read()
    if hashlib.sha256(data).hexdigest() != SHA[name]: sys.exit("%s is not the file this was written for" % path)
    g = onnx.load_from_string(data).graph
    init = {i.name: numpy_helper.to_array(i) for i in g.initializer}
    nodes, by_in = list(g.node), {}
    for n in nodes:
        for i in n.input: by_in.setdefault(i, []).append(n)
    f, done, alias = File(), set(), {}
    real = lambda x: alias.get(x, x)
    f.id(g.input[0].name)
    only = lambda t, kind: (by_in.get(t) or [None])[0] if len(by_in.get(t, [])) == 1 and by_in[t][0].op_type == kind else None
    for n in nodes:
        if id(n) in done: continue
        at = {a.name: onnx.helper.get_attribute_value(a) for a in n.attribute}
        a, o = real(n.input[0]), n.output[0]
        if n.op_type in ("Conv", "Gemm"):
            w, b = init[n.input[1]].astype(np.float64), init[n.input[2]].astype(np.float64) if len(n.input) > 2 else None
            if b is None: b = np.zeros(w.shape[0])
            bn = only(o, "BatchNormalization")
            if bn is not None:
                ga, be, me, va = (init[x].astype(np.float64) for x in bn.input[1:5])
                m = ga / np.sqrt(va + next(x.f for x in bn.attribute if x.name == "epsilon"))
                w, b = w * m.reshape(-1, *[1] * (w.ndim - 1)), (b - me) * m + be
                done.add(id(bn)); o = bn.output[0]
            act, slope = NONE, None
            for kind, code in (("Relu", RELU), ("PRelu", PRELU)):
                r = only(o, kind)
                if r is None: continue
                act = code; done.add(id(r)); o = r.output[0]
                if code == PRELU: slope = f32(init[r.input[1]].reshape(-1))
            if n.op_type == "Gemm":
                q, s = bytes_of(w); f.step(FULL, a, None, o, w.shape[1], w.shape[0], 1, 1, act, q, s, f32(b), slope); continue
            group, k, st = at.get("group", 1), w.shape[2], at["strides"][0]
            if k == 3 and w.shape[1] == 1: f.step(DEPTH, a, None, o, group, group, 3, st, act, f32(w), None, f32(b), slope)
            elif k == 3: f.step(CONV, a, None, o, w.shape[1], w.shape[0], 3, st, act, f32(w.reshape(w.shape[0], -1)), None, f32(b), slope)
            else:
                q, s = bytes_of(w.reshape(w.shape[0], -1)); f.step(CONV, a, None, o, w.shape[1], w.shape[0], 1, st, act, q, s, f32(b), slope)
        elif n.op_type == "BatchNormalization":
            ga, be, me, va = (init[x].astype(np.float64) for x in n.input[1:5]); m = ga / np.sqrt(va + at["epsilon"])
            f.step(SCALE, a, None, o, len(m), len(m), 1, 1, NONE, f32(m), None, f32(be - me * m))
        elif n.op_type == "MaxPool": f.step(POOL, a, None, o, 0, 0, 2, 2, NONE)
        elif n.op_type == "Resize": f.step(TWICE, a, None, o, 0, 0, 2, 1, NONE)
        elif n.op_type == "Add": f.step(ADD, a, real(n.input[1]), o, 0, 0, 1, 1, NONE)
        elif n.op_type in ("Sub", "Mul"):                   # (x - 127.5) / 128 is done by faces.c
            alias[o] = a
        elif n.op_type in ("Dropout", "Flatten", "Transpose", "Reshape", "Sigmoid"): alias[o] = a
        else: sys.exit("no step for " + n.op_type)
    f.save(name + ".bin", [real(o) for o in outs or [g.output[0].name]])


if __name__ == "__main__":
    if len(sys.argv) != 3: sys.exit(__doc__)
    convert(sys.argv[1], "find", [k + "_" + s for s in ("8", "16", "32") for k in ("cls", "obj", "bbox", "kps")])
    convert(sys.argv[2], "tell", None)
