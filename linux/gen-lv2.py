#!/usr/bin/env python3
"""Generate LV2 metadata (manifest.ttl, miraeq.ttl), C port tables (ports.h, ports.c),
and CLI schema metadata (ports.json) from schema/controls.json and presets/.

Usage:
  ./gen-lv2.py            # write generated files next to this script
  ./gen-lv2.py --check    # verify on-disk files match generated output
"""
import argparse
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def load_json(path):
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)


def expand_controls(schema):
    controls = []
    seen = set()
    in_runtime_prefix = True
    settings_first = None

    for item in schema["controls"]:
        sym = item["symbol"]
        if sym in seen:
            raise ValueError(f"Duplicate control symbol: {sym}")
        seen.add(sym)
        if item["min"] >= item["max"]:
            raise ValueError(f"Invalid bounds for {sym}: {item['min']} >= {item['max']}")
        scope = item["scope"]
        if scope == "runtime":
            if not in_runtime_prefix:
                raise ValueError(f"Runtime control {sym} appears after setting controls")
        elif scope == "setting":
            if in_runtime_prefix:
                settings_first = sym
                in_runtime_prefix = False
        else:
            raise ValueError(f"Unknown scope {scope!r} for {sym}")
        controls.append(item)

    eq = schema["eq_bands"]
    for b in range(1, eq["count"] + 1):
        for field in eq["fields"]:
            sym = f"eq{b}_{field['suffix']}"
            if sym in seen:
                raise ValueError(f"Duplicate EQ symbol: {sym}")
            seen.add(sym)
            controls.append({
                "symbol": sym,
                "name": f"Band {b} {field['label']}",
                "min": field["min"],
                "max": field["max"],
                "kind": field["kind"],
                "scope": "setting",
            })

    if settings_first is None:
        raise ValueError("Schema must contain at least one setting control")
    return controls, settings_first


def resolve_preset(preset_dir, name, visited=None):
    if visited is None:
        visited = set()
    if name in visited:
        raise ValueError(f"Preset inheritance cycle detected at {name!r}")
    visited.add(name)

    data = load_json(os.path.join(preset_dir, f"{name}.json"))
    if "extends" in data:
        base_controls, base_bands = resolve_preset(preset_dir, data["extends"], visited)
    else:
        base_controls, base_bands = {}, []

    controls = dict(base_controls)
    controls.update(data.get("controls", {}))
    controls.update(data.get("overrides", {}))
    bands = data.get("bands", base_bands)
    return controls, bands


def flatten_preset(controls_schema, preset_dir, name):
    raw_controls, bands = resolve_preset(preset_dir, name)
    flat = dict(raw_controls)
    for i, band in enumerate(bands, 1):
        flat[f"eq{i}_type"] = band["type"]
        flat[f"eq{i}_freq"] = band["freq"]
        flat[f"eq{i}_gain"] = band["gain"]
        flat[f"eq{i}_bw"] = band["bw"]

    schema_syms = {c["symbol"] for c in controls_schema}
    extra = set(flat) - schema_syms
    missing = schema_syms - set(flat)
    if extra:
        raise ValueError(f"Preset {name!r} has unknown keys: {sorted(extra)}")
    if missing:
        raise ValueError(f"Preset {name!r} is missing keys: {sorted(missing)}")

    for c in controls_schema:
        sym = c["symbol"]
        val = float(flat[sym])
        if not math.isfinite(val):
            raise ValueError(f"Preset {name!r} {sym} is not finite: {val}")
        if val < c["min"] or val > c["max"]:
            raise ValueError(f"Preset {name!r} {sym}={val} out of [{c['min']}, {c['max']}]")
        if c["kind"] == "int" and val != round(val):
            raise ValueError(f"Preset {name!r} {sym}={val} must be an integer")
        if c["kind"] == "toggle" and val not in (0.0, 1.0):
            raise ValueError(f"Preset {name!r} {sym}={val} must be 0 or 1")
        flat[sym] = val
    return flat


def ttl_extra(kind):
    if kind == "toggle":
        return "lv2:portProperty lv2:toggled ;"
    if kind == "int":
        return "lv2:portProperty lv2:integer ;"
    return ""


def render_ports_ttl(n_audio, controls_schema, defaults):
    out, idx = [], 0
    for kind, direction in (("in", "Input"), ("out", "Output")):
        for c in range(n_audio):
            out.append(
                f'[ a lv2:AudioPort , lv2:{direction}Port ; lv2:index {idx} ; '
                f'lv2:symbol "{kind}_{c}" ; lv2:name "{kind} {c}" ]'
            )
            idx += 1
    for c in controls_schema:
        sym = c["symbol"]
        extra = ttl_extra(c["kind"])
        out.append(
            f'[ a lv2:InputPort , lv2:ControlPort ; lv2:index {idx} ; lv2:symbol "{sym}" ; lv2:name "{c["name"]}" ;\n'
            f'        lv2:minimum {float(c["min"])} ; lv2:maximum {float(c["max"])} ; '
            f'lv2:default {float(defaults[sym])} ; {extra} ]'
        )
        idx += 1
    out.append(
        f'[ a lv2:OutputPort , lv2:ControlPort ; lv2:index {idx} ; lv2:symbol "latency" ; lv2:name "Latency" ;\n'
        f'        lv2:portProperty lv2:reportsLatency , lv2:integer ]'
    )
    return " ,\n    ".join(out)


def generate(schema_path, preset_dir, rich_name, default_name):
    schema = load_json(schema_path)
    controls_schema, settings_first = expand_controls(schema)
    rich = flatten_preset(controls_schema, preset_dir, rich_name)
    defaults = flatten_preset(controls_schema, preset_dir, default_name)

    uri_tpl = schema["uri_template"]
    name_tpl = schema["name_template"]
    variants = schema["variants"]
    nbands = schema["eq_bands"]["count"]

    ttl_header = (
        "# Generated by gen-lv2.py; edit schema/controls.json or presets/ instead.\n"
        "@prefix lv2: <http://lv2plug.in/ns/lv2core#> .\n"
        "@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .\n\n"
    )

    manifest_lines = [ttl_header]
    for v in variants:
        manifest_lines.append(
            f"<{uri_tpl.format(v)}> a lv2:Plugin ; lv2:binary <miraeq.so> ; rdfs:seeAlso <miraeq.ttl> .\n"
        )

    miraeq_ttl_lines = [ttl_header + "@prefix doap: <http://usefulinc.com/ns/doap#> .\n\n"]
    for v, n in variants.items():
        miraeq_ttl_lines.append(
            f'<{uri_tpl.format(v)}> a lv2:Plugin , lv2:EQPlugin ;\n'
            f'    doap:name "{name_tpl.format(n)}" ;\n'
            f'    lv2:optionalFeature lv2:hardRTCapable ;\n'
            f'    lv2:port\n'
            f'    {render_ports_ttl(n, controls_schema, defaults)} .\n\n'
        )

    ports_h = [
        "/* Generated by gen-lv2.py; edit schema/controls.json or presets/ instead. */\n",
        "#ifndef J813_MIRAEQ_PORTS_H\n",
        "#define J813_MIRAEQ_PORTS_H\n\n",
        "enum mq_control {\n",
    ]
    for c in controls_schema:
        ports_h.append(f"    MQC_{c['symbol'].upper()},\n")
    ports_h.extend([
        "    MQC_NUM_INPUTS,\n",
        "    MQC_LATENCY = MQC_NUM_INPUTS,\n",
        "    MQC_COUNT\n",
        "};\n\n",
        f"#define MQC_SETTINGS_FIRST MQC_{settings_first.upper()}\n",
        f"#define MQ_NBANDS_PORTS {nbands}\n",
        f'#define MQ_URI_2CH "{uri_tpl.format("2ch")}"\n',
        f'#define MQ_URI_12CH "{uri_tpl.format("12ch")}"\n\n',
        "enum mq_control_flag {\n",
        "    MQC_FLAG_RUNTIME = 1u << 0,\n",
        "    MQC_FLAG_TOGGLED = 1u << 1,\n",
        "    MQC_FLAG_INTEGER = 1u << 2,\n",
        "};\n\n",
        "typedef struct {\n",
        "    const char *symbol;\n",
        "    float min_val;\n",
        "    float max_val;\n",
        "    float rich_default;\n",
        "    float default_val;\n",
        "    unsigned char flags;\n",
        "} mq_control_desc;\n\n",
        "extern const mq_control_desc mq_control_descs[MQC_NUM_INPUTS];\n",
        "extern const float mq_rich_defaults[MQC_NUM_INPUTS];\n",
        "extern const float mq_port_defaults[MQC_NUM_INPUTS];\n",
        "extern const char *const mq_control_names[MQC_NUM_INPUTS];\n\n",
        "#endif\n",
    ])

    ports_c = [
        "/* Generated by gen-lv2.py; edit schema/controls.json or presets/ instead. */\n",
        '#include "ports.h"\n\n',
        "const mq_control_desc mq_control_descs[MQC_NUM_INPUTS] = {\n",
    ]
    for c in controls_schema:
        sym = c["symbol"]
        flags = []
        if c["scope"] == "runtime":
            flags.append("MQC_FLAG_RUNTIME")
        if c["kind"] == "toggle":
            flags.append("MQC_FLAG_TOGGLED")
        elif c["kind"] == "int":
            flags.append("MQC_FLAG_INTEGER")
        flag_expr = " | ".join(flags) if flags else "0"
        ports_c.append(
            f'    {{ "{sym}", {float(c["min"])!r}f, {float(c["max"])!r}f, '
            f'{float(rich[sym])!r}f, {float(defaults[sym])!r}f, {flag_expr} }},\n'
        )
    ports_c.append("};\n\n")

    for name, values in (("mq_rich_defaults", rich), ("mq_port_defaults", defaults)):
        ports_c.append(f"const float {name}[MQC_NUM_INPUTS] = {{\n")
        for c in controls_schema:
            sym = c["symbol"]
            ports_c.append(f"    {float(values[sym])!r}f,\n")
        ports_c.append("};\n\n")

    ports_c.append("const char *const mq_control_names[MQC_NUM_INPUTS] = {\n")
    for c in controls_schema:
        ports_c.append(f'    "{c["symbol"]}",\n')
    ports_c.append("};\n")

    ports_json = json.dumps(
        {
            "schema_version": 1,
            "default_preset": default_name,
            "controls": [
                {
                    "symbol": c["symbol"],
                    "name": c["name"],
                    "min": c["min"],
                    "max": c["max"],
                    "kind": c["kind"],
                    "scope": c["scope"],
                    "default": defaults[c["symbol"]],
                }
                for c in controls_schema
            ],
        },
        indent=2,
    ) + "\n"

    return {
        "manifest.ttl": "".join(manifest_lines),
        "miraeq.ttl": "".join(miraeq_ttl_lines).rstrip() + "\n",
        "ports.h": "".join(ports_h),
        "ports.c": "".join(ports_c),
        "ports.json": ports_json,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--schema", default=os.path.join(HERE, "schema", "controls.json"))
    ap.add_argument("--preset-dir", default=os.path.join(HERE, "presets"))
    ap.add_argument("--rich-preset", default="miraeq-rich")
    ap.add_argument("--default-preset", default="j813-rich")
    ap.add_argument("--out-dir", default=HERE)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()

    outputs = generate(args.schema, args.preset_dir, args.rich_preset, args.default_preset)
    if args.check:
        mismatches = []
        for filename, expected in outputs.items():
            path = os.path.join(args.out_dir, filename)
            if not os.path.exists(path):
                mismatches.append(f"{filename} (missing)")
                continue
            with open(path, "r", encoding="utf-8") as f:
                actual = f.read()
            if actual != expected:
                mismatches.append(filename)
        if mismatches:
            sys.stderr.write(f"gen-lv2.py --check failed; out of date: {', '.join(mismatches)}\n")
            sys.exit(1)
        print("gen-lv2.py --check: up to date")
        return

    for filename, content in outputs.items():
        with open(os.path.join(args.out_dir, filename), "w", encoding="utf-8") as f:
            f.write(content)
    print("wrote " + ", ".join(outputs.keys()))


if __name__ == "__main__":
    main()
