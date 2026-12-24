"""F16 interactivity fixtures (plan F16 Task 6) under tests/assets/f16/.

Usage:
    python scripts/make_f16_assets.py            # (re)writes every fixture
    python scripts/make_f16_assets.py --check    # exit 1 if a committed fixture differs from what this writes

Layout:
    <name>.gltf      an asset with a behaviour graph;
    <name>.json      a `headless --interact` script for it, with what the graph must have done ("expect");
    <name>.end.gltf  the same asset without graph and animations, whose JSON has the values that the script leaves
                     behind. Both must render the same bytes (tests/golden/f16/cases.json, "sameAs"), so every value is
                     exact in single precision.
    hover.in.json, hover.in.end.gltf   the state while the pointer is still on the node.
    facade.gltf      tests/unit/renderer/test_interactivity_facade.cpp: events in and out, a delay, the active camera, a
                     clearcoat material with a variant, colours written to both, an animation that nothing starts.
    bad/             invalid behaviour graphs; bad/expected.json lists each file with a part of its warning. The asset
                     loads (exit 0) and renders; `--interact` on it is exit 2 (plan decisions D1, D2).

Names:
    click        event/onSelect writes a base colour;
    hover        event/onHoverIn scales the quad, event/onHoverOut restores it;
    animation    an animation started by the graph and stopped at 0.5 s;
    morph        a graph writes the morph weight of a skinned mesh;
    visibility   each click toggles a variable, and the variable the visibility of a node;
    delays       two flow/setDelay, one colour each;
    light        the colour of a light, interpolated for 0.5 s.

Every scene has a large quad behind the one that the graph changes, so that the fit camera is the same for both files.
Stdlib only.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_f06_assets as f06  # noqa: E402  (the textured-quad document)

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "tests" / "assets" / "f16"
GENERATOR = "scripts/make_f16_assets.py"
TYPES = ["bool", "int", "float", "float2", "float3", "float4", "float2x2", "float3x3", "float4x4", "ref"]
EXTENSION_OF_OP = {"event/onSelect": "KHR_node_selectability", "event/onHoverIn": "KHR_node_hoverability",
                   "event/onHoverOut": "KHR_node_hoverability"}


def lit(type_: str, *value) -> dict:
    return {"type": TYPES.index(type_), "value": list(value)}


def source(node: int, socket: str = "value") -> dict:
    return {"node": node, "socket": socket}


def declaration(op: str) -> dict:
    if op not in EXTENSION_OF_OP:
        return {"op": op}
    # The declaration of an operation of another extension lists its sockets.
    sockets = {"hoveredNode": "ref", "controllerIndex": "int", "event": "ref"}
    if op == "event/onSelect":
        sockets = {"selectedNode": "ref", "controllerIndex": "int", "selectionPoint": "float3",
                   "selectionRayOrigin": "float3", "event": "ref"}
    return {"op": op, "extension": EXTENSION_OF_OP[op],
            "outputValueSockets": {k: {"type": TYPES.index(v)} for k, v in sockets.items()}}


class Graph:
    def __init__(self):
        self.ops: list[str] = []
        self.nodes: list[dict] = []
        self.variables: list[dict] = []
        self.events: list[dict] = []

    def node(self, op: str, values: dict | None = None, **config) -> int:
        if op not in self.ops:
            self.ops.append(op)
        n: dict = {"declaration": self.ops.index(op)}
        if values:
            n["values"] = values
        if config:
            n["configuration"] = {k: {"value": v if isinstance(v, list) else [v]} for k, v in config.items()}
        self.nodes.append(n)
        return len(self.nodes) - 1

    def flow(self, node: int, out: str, target: int, socket: str = "in") -> int:
        self.nodes[node].setdefault("flows", {})[out] = {"node": target, "socket": socket}
        return target

    def variable(self, name: str, type_: str, *value) -> int:
        self.variables.append({"name": name, **lit(type_, *value)})
        return len(self.variables) - 1

    def write(self, after: int, out: str, pointer: str, type_: str, value: dict) -> int:
        """pointer/set activated by `out` of `after`."""
        return self.flow(after, out, self.node("pointer/set", {"value": value}, pointer=pointer, type=TYPES.index(type_)))

    def json(self) -> dict:
        g: dict = {"types": [{"signature": t} for t in TYPES],
                   "declarations": [declaration(op) for op in self.ops],
                   "nodes": self.nodes}
        if self.variables:
            g["variables"] = self.variables
        if self.events:
            g["events"] = self.events
        return {"graphs": [g], "graph": 0}


def scene() -> f06.Doc:
    """Node 0: the quad, material 0; node 1: the same quad three times as large behind it, material 1."""
    d = f06.Doc()
    d.doc["asset"]["generator"] = GENERATOR
    d.material["pbrMetallicRoughness"].update(metallicFactor=0.0, roughnessFactor=0.75, baseColorFactor=[1.0, 0.5, 0.25, 1.0])
    d.doc["materials"].append({"name": "back", "pbrMetallicRoughness": {
        "metallicFactor": 0.0, "roughnessFactor": 0.75, "baseColorFactor": [0.25, 0.25, 0.25, 1.0]}})
    d.doc["meshes"].append({"primitives": [{**d.prim, "material": 1}]})
    d.doc["nodes"].append({"name": "back", "mesh": 1, "translation": [0.0, 0.0, -1.0], "scale": [3.0, 3.0, 3.0]})
    d.doc["scenes"] = [{"nodes": [0, 1]}]
    return d


def with_graph(d: f06.Doc, g: Graph) -> f06.Doc:
    d.doc.setdefault("extensions", {})["KHR_interactivity"] = g.json()
    d.use("KHR_interactivity", *sorted({EXTENSION_OF_OP[op] for op in g.ops if op in EXTENSION_OF_OP}))
    return d


def script(actions: list[dict], expect: list[dict], duration: float = 1.0, **more) -> bytes:
    return (json.dumps({"step": 0.0625, "duration": duration, **more, "actions": actions, "expect": expect}, indent=1) +
            "\n").encode()


def base_color(material: int) -> str:
    return f"/materials/{material}/pbrMetallicRoughness/baseColorFactor"


CENTER = [128, 128]


def click(end: bool) -> f06.Doc:
    d = scene()
    color = [0.25, 0.5, 1.0, 1.0]
    if end:
        d.material["pbrMetallicRoughness"]["baseColorFactor"] = color
        return d
    g = Graph()
    count = g.variable("count", "int", 0)
    e = g.node("event/onSelect", nodeIndex=0)
    n = g.write(e, "out", base_color(0), "float4", lit("float4", *color))
    one_more = g.node("math/add", {"a": source(g.node("variable/get", variable=count)), "b": lit("int", 1)})
    g.flow(n, "out", g.node("variable/set", {str(count): source(one_more)}, variables=[count]))
    return with_graph(d, g)


def hover(end: bool, inside: bool = False) -> f06.Doc:
    d = scene()
    if end:
        if inside:
            d.doc["nodes"][0]["scale"] = [1.5, 1.25, 1.0]
        return d
    g = Graph()
    state = g.variable("inside", "bool", False)
    for op, scale, value in (("event/onHoverIn", [1.5, 1.25, 1.0], True), ("event/onHoverOut", [1.0, 1.0, 1.0], False)):
        n = g.write(g.node(op, nodeIndex=0), "out", "/nodes/0/scale", "float3", lit("float3", *scale))
        g.flow(n, "out", g.node("variable/set", {str(state): lit("bool", value)}, variables=[state]))
    return with_graph(d, g)


def animation(end: bool) -> f06.Doc:
    d = scene()
    if end:
        d.doc["nodes"][0]["translation"] = [0.5, 0.25, 0.0]
        return d
    t_in = d.add(f06.f32([0.0, 1.0]), "SCALAR", 2, minmax=([0.0], [1.0]))
    t_out = d.add(f06.f32([0.0, 0.0, 0.0, 1.0, 0.5, 0.0]), "VEC3", 2)
    d.doc["animations"] = [{"name": "move", "samplers": [{"input": t_in, "output": t_out, "interpolation": "LINEAR"}],
                            "channels": [{"sampler": 0, "target": {"node": 0, "path": "translation"}}]}]
    g = Graph()
    done = g.variable("stopped", "bool", False)
    ref = lit("ref", "/animations/0")
    start = g.flow(g.node("event/onStart"), "out", g.node("animation/start", {
        "animation": ref, "startTime": lit("float", 0.0), "endTime": lit("float", 1.0), "speed": lit("float", 1.0)}))
    stop = g.flow(start, "out", g.node("animation/stopAt", {"animation": ref, "stopTime": lit("float", 0.5)}))
    g.flow(stop, "done", g.node("variable/set", {str(done): lit("bool", True)}, variables=[done]))
    return with_graph(d, g)


def morph(end: bool) -> f06.Doc:
    d = scene()
    joints = d.add(struct.pack("<16B", *([0, 0, 0, 0] * 4)), "VEC4", 4, 5121, target=34962)
    weights = d.add(f06.f32([1.0, 0.0, 0.0, 0.0] * 4), "VEC4", 4, target=34962)
    delta = [0.0, -0.5, 0.0, 0.5, 0.0, 0.0, 0.0, 0.5, 0.0, -0.5, 0.0, 0.0]
    target = d.add(f06.f32(delta), "VEC3", 4, target=34962, minmax=([-0.5, -0.5, 0.0], [0.5, 0.5, 0.0]))
    d.doc["meshes"][0]["primitives"][0] = {**d.prim, "targets": [{"POSITION": target}],
                                           "attributes": {**d.prim["attributes"], "JOINTS_0": joints, "WEIGHTS_0": weights}}
    d.doc["nodes"][0].update(skin=0, weights=[0.75 if end else 0.0])
    d.doc["nodes"].append({"name": "joint", "translation": [0.25, 0.0, 0.0]})
    d.doc["skins"] = [{"joints": [2]}]
    d.doc["scenes"] = [{"nodes": [0, 1, 2]}]
    if end:
        return d
    g = Graph()
    g.write(g.node("event/onStart"), "out", "/nodes/0/weights/0", "float", lit("float", 0.75))
    return with_graph(d, g)


def visibility(end: bool) -> f06.Doc:
    d = scene()
    d.use("KHR_node_visibility")
    d.doc["nodes"][0]["extensions"] = {"KHR_node_visibility": {"visible": not end}}
    if end:
        return d
    g = Graph()
    shown = g.variable("shown", "bool", True)
    toggled = g.node("math/not", {"a": source(g.node("variable/get", variable=shown))})
    n = g.flow(g.node("event/onSelect", nodeIndex=0), "out",
               g.node("variable/set", {str(shown): source(toggled)}, variables=[shown]))
    g.write(n, "out", "/nodes/0/extensions/KHR_node_visibility/visible", "bool", source(g.node("variable/get", variable=shown)))
    return with_graph(d, g)


def delays(end: bool) -> f06.Doc:
    d = scene()
    front, back = [0.0, 1.0, 0.5, 1.0], [0.5, 0.0, 0.25, 1.0]
    if end:
        d.material["pbrMetallicRoughness"]["baseColorFactor"] = front
        d.doc["materials"][1]["pbrMetallicRoughness"]["baseColorFactor"] = back
        return d
    g = Graph()
    after = g.node("event/onStart")
    for seconds, material, color in ((0.25, 0, front), (0.5, 1, back)):
        after = g.flow(after, "out", g.node("flow/setDelay", {"duration": lit("float", seconds)}))
        g.write(after, "done", base_color(material), "float4", lit("float4", *color))
    return with_graph(d, g)


def light(end: bool) -> f06.Doc:
    d = scene()
    color = [0.25, 0.5, 1.0]
    d.use("KHR_lights_punctual")
    d.doc["extensions"] = {"KHR_lights_punctual": {"lights": [
        {"type": "directional", "intensity": 3.0, "color": color if end else [1.0, 1.0, 1.0]}]}}
    d.doc["nodes"].append({"name": "light", "extensions": {"KHR_lights_punctual": {"light": 0}}})
    d.doc["scenes"] = [{"nodes": [0, 1, 2]}]
    if end:
        return d
    g = Graph()
    g.flow(g.node("event/onStart"), "out", g.node("pointer/interpolate", {
        "value": lit("float3", *color), "duration": lit("float", 0.5), "p1": lit("float2", 0.0, 0.0),
        "p2": lit("float2", 1.0, 1.0)}, pointer="/extensions/KHR_lights_punctual/lights/0/color", type=TYPES.index("float3")))
    return with_graph(d, g)


def facade() -> f06.Doc:
    """Variables: total (the amount of the last "reset"), opened / hidden (how often the graph received "opened" and
    "_hidden"), late (the delay of 0.5 s ran), eye / look (the active camera). onStart moves node 0 to x = 0.25, the delay
    to x = 0.5. "reset" is logged, then sends "opened" with the amount and "_hidden". "paint" writes the base colours of the
    default material of node 0 and of the one that the variant "green" puts there."""
    d = scene()
    d.ext("KHR_materials_clearcoat", {"clearcoatFactor": 1.0, "clearcoatRoughnessFactor": 0.25})
    f06.variants(d, ["green"], [{"material": 2, "variants": [0]}])
    d.doc["materials"][2]["pbrMetallicRoughness"] = {"baseColorFactor": [0.0, 1.0, 0.0, 1.0], "metallicFactor": 0.0}
    d.doc["nodes"][1]["extensions"] = {"KHR_node_hoverability": {"hoverable": False}, "KHR_node_selectability": {"selectable": False}}
    d.use("KHR_node_hoverability", "KHR_node_selectability")
    t_in = d.add(f06.f32([0.0, 1.0]), "SCALAR", 2, minmax=([0.0], [1.0]))
    t_out = d.add(f06.f32([1.0, 1.0, 1.0, 2.0, 2.0, 2.0]), "VEC3", 2)
    d.doc["animations"] = [{"name": "grow", "samplers": [{"input": t_in, "output": t_out, "interpolation": "LINEAR"}],
                            "channels": [{"sampler": 0, "target": {"node": 0, "path": "scale"}}]}]
    g = Graph()
    amount = {"amount": {"type": TYPES.index("float"), "value": [0.0]}}
    g.events = [{"id": "reset", "values": amount}, {"id": "opened", "values": amount}, {"id": "_hidden"}, {"id": "paint"}]
    total = g.variable("total", "float", 0.0)
    late = g.variable("late", "bool", False)
    eye = g.variable("eye", "float3", 0.0, 0.0, 0.0)
    look = g.variable("look", "float4", 0.0, 0.0, 0.0, 1.0)

    def x(value: float) -> dict:
        return lit("float3", value, 0.0, 0.0)

    start = g.write(g.node("event/onStart"), "out", "/nodes/0/translation", "float3", x(0.25))
    delay = g.flow(start, "out", g.node("flow/setDelay", {"duration": lit("float", 0.5)}))
    moved = g.write(delay, "done", "/nodes/0/translation", "float3", x(0.5))
    g.flow(moved, "out", g.node("variable/set", {str(late): lit("bool", True)}, variables=[late]))
    after = g.node("event/onTick")
    for variable, name, type_ in ((eye, "position", "float3"), (look, "rotation", "float4")):
        get = g.node("pointer/get", pointer=f"/extensions/KHR_interactivity/activeCamera/{name}", type=TYPES.index(type_))
        after = g.flow(after, "out", g.node("variable/set", {str(variable): source(get)}, variables=[variable]))
    reset = g.node("event/receive", event=0)
    after = g.flow(reset, "out", g.node("variable/set", {str(total): source(reset, "amount")}, variables=[total]))
    after = g.flow(after, "out", g.node("debug/log", {"amount": source(reset, "amount")}, severity=1, message="reset {amount}"))
    after = g.flow(after, "out", g.node("event/send", {"amount": source(reset, "amount")}, event=1))
    g.flow(after, "out", g.node("event/send", event=2))
    for event, name in ((1, "opened"), (2, "hidden")):
        count = g.variable(name, "int", 0)
        one_more = g.node("math/add", {"a": source(g.node("variable/get", variable=count)), "b": lit("int", 1)})
        g.flow(g.node("event/receive", event=event), "out",
               g.node("variable/set", {str(count): source(one_more)}, variables=[count]))
    after = g.node("event/receive", event=3)
    for material, color in ((0, [0.0, 0.0, 1.0, 1.0]), (2, [1.0, 0.0, 0.0, 1.0])):
        after = g.write(after, "out", base_color(material), "float4", lit("float4", *color))
    return with_graph(d, g)


SCRIPTS = {
    "click": script([{"t": 0.1, "select": CENTER}], [{"variable": "count", "equals": 1}]),
    "hover": script([{"t": 0.1, "pointer": CENTER}, {"t": 0.5, "pointer": None}],
                    [{"variable": "inside", "equals": False}, {"hovered": None}]),
    "hover.in": script([{"t": 0.1, "pointer": CENTER}], [{"variable": "inside", "equals": True}, {"hovered": 0}]),
    "animation": script([], [{"variable": "stopped", "equals": True}]),
    "morph": script([], []),
    "visibility": script([{"t": t, "select": CENTER} for t in (0.1, 0.3, 0.5)], [{"variable": "shown", "equals": False}]),
    "delays": script([], []),
    "light": script([], []),
}


def fixtures() -> dict[str, bytes]:
    """Relative path under tests/assets/f16 -> file bytes."""
    files: dict[str, bytes] = {}
    for make in (click, hover, animation, morph, visibility, delays, light):
        files[f"{make.__name__}.gltf"] = make(False).bytes()
        files[f"{make.__name__}.end.gltf"] = make(True).bytes()
    files["facade.gltf"] = facade().bytes()
    files["hover.in.end.gltf"] = hover(True, inside=True).bytes()
    for name, data in SCRIPTS.items():
        files[f"{name}.json"] = data

    expected: list[dict] = []

    def bad(name: str, warning: str, change) -> None:
        d = click(False)
        change(d.doc["extensions"]["KHR_interactivity"])
        files[f"bad/{name}"] = d.bytes()
        expected.append({"file": name, "warning": warning})

    def backward(ext: dict) -> None:  # a flow to its own node
        nodes = ext["graphs"][0]["nodes"]
        nodes[1]["flows"]["out"]["node"] = 1

    def unknown_node(ext: dict) -> None:
        ext["graphs"][0]["nodes"][0]["flows"]["out"]["node"] = 99

    def wrong_type(ext: dict) -> None:
        ext["graphs"][0]["nodes"][1]["values"]["value"] = lit("int", 1)

    def no_graph(ext: dict) -> None:
        ext["graph"] = 7

    def deep(ext: dict) -> None:
        extras: list = []
        for _ in range(200):
            extras = [extras]
        ext["extras"] = extras

    bad("flow_to_itself.gltf",
        "KHR_interactivity: graphs[0].nodes[1].flows.out.node: is not the index of a later node", backward)
    bad("flow_to_unknown_node.gltf",
        "KHR_interactivity: graphs[0].nodes[0].flows.out.node: is not the index of a later node", unknown_node)
    bad("value_of_wrong_type.gltf",
        "KHR_interactivity: graphs[0].nodes[1].values.value: is int, the operation needs float4", wrong_type)
    bad("default_graph_missing.gltf", "KHR_interactivity: graph: is not an index into graphs", no_graph)
    bad("nested_too_deep.gltf", "KHR_interactivity is nested deeper than 128 levels", deep)
    required = click(False)
    required.doc["extensions"]["KHR_interactivity"]["graphs"] = []
    required.doc["extensionsRequired"] = ["KHR_interactivity"]
    files["bad/no_graphs_required.gltf"] = required.bytes()
    expected.append({"file": "no_graphs_required.gltf",
                     "warning": "KHR_interactivity: graphs: is not a non-empty array"})
    files["bad/expected.json"] = (json.dumps({"fixtures": expected}, indent=1) + "\n").encode()
    return files


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--check", action="store_true", help="exit 1 if a committed fixture is stale or missing")
    args = ap.parse_args(argv)
    files = fixtures()
    if args.check:
        stale = [rel for rel, data in files.items() if not (OUT / rel).is_file() or (OUT / rel).read_bytes() != data]
        present = {p.relative_to(OUT).as_posix() for p in OUT.rglob("*") if p.is_file()} if OUT.is_dir() else set()
        extra = sorted(present - set(files))
        if stale or extra:
            print("make_f16_assets: stale or missing: " + ", ".join(stale) +
                  (("; not generated: " + ", ".join(extra)) if extra else "") + " (run python scripts/make_f16_assets.py)",
                  file=sys.stderr)
            return 1
        print(f"make_f16_assets: {len(files)} fixtures up to date")
        return 0
    for rel, data in files.items():
        p = OUT / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    print(f"make_f16_assets: wrote {len(files)} files under {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
