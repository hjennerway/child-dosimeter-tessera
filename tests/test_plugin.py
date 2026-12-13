"""Check the manifest and generate test inputs through Tessera's real message encoder."""

import asyncio
from datetime import datetime, timedelta, timezone
import json
import os
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

import yaml
from jinja2.nativetypes import NativeEnvironment

ROOT = Path(__file__).resolve().parents[1]
TESSERA = Path(os.environ.get("TESSERA_ROOT", ROOT / ".check/tessera"))
sys.path.insert(0, str(TESSERA / "screen_manager/app"))
import plugins  # noqa: E402


class BlueprintLoader(yaml.SafeLoader):
    pass


BlueprintLoader.add_constructor("!input", lambda loader, node: loader.construct_scalar(node))


def template_sensor(attrs):
    blueprint = yaml.load((ROOT / "home-assistant/dose_history.yaml").read_text(), Loader=BlueprintLoader)
    render = NativeEnvironment().from_string
    context = dict(source="sensor.original", state_attr=lambda entity, name: attrs.get(name))
    result = {k: render(v).render(**context) for k, v in blueprint["sensor"]["attributes"].items()}
    # HA evaluates native values after stripping whitespace.
    if isinstance(result["dose_events"], str):
        from ast import literal_eval
        result["dose_events"] = literal_eval(result["dose_events"].strip())
    return result


NOW = datetime(2026, 12, 13, 12, 0, tzinfo=timezone.utc)


def attributes(drug, count=8):
    amount = 120 if drug == "paracetamol" else 100
    ago = timedelta(minutes=94) if drug == "paracetamol" else timedelta(hours=5)
    log = [{"given_at": (NOW - ago - timedelta(hours=6*i, microseconds=123456)).isoformat(),
            "dose_mg": amount} for i in range(count)]
    return dict(child_id="sample_42", child_name="Sam", date_of_birth="2023-06-15",
                weight_kg=14.2, weight_updated_at="2026-12-10", medicine=drug,
                total_24h_mg=amount * min(4, count), max_24h_mg=4 * amount, recommended_dose_mg=amount,
                doses_24h=min(4, count), max_doses_24h=4, last_dose_at=log[0]["given_at"] if log else None,
                consult_warning=None, rule_note="test band", dose_log_48h=log)


def message(primary, secondary=None):
    entry = plugins.read_folder(ROOT)
    host = plugins.Plugins.__new__(plugins.Plugins)
    host.known = lambda plugin, inbox: entry
    states = {}
    options = {"plugin_entity": "sensor.primary", "plugin": {}}
    if secondary:
        options["plugin"]["second_sensor"] = "sensor.secondary"
    for name, attrs in (("primary", primary), ("secondary", secondary)):
        if attrs:
            states["sensor." + name] = dict(state=str(attrs["total_24h_mg"]), attributes=attrs)
    host.manager = SimpleNamespace(ha=SimpleNamespace(states=states, time_zone="UTC"))
    tile = {"entity": "plugin:child_dosimeter.doses", "options": options}
    return asyncio.run(host.tile_message(0, tile))


class TestPlugin(unittest.TestCase):
    def test_manifest(self):
        entry = plugins.read_folder(ROOT)
        self.assertEqual(entry.id, "child_dosimeter")
        self.assertEqual({m.rsplit(".", 1)[1] for m in entry.manifest["permissions"]["home_assistant_actions"]},
                         {"give_dose", "remove_dose", "clear_history"})
        for option in entry.tile("doses")["options"]:
            if option["kind"] == "toggle":
                self.assertIs(type(option["default"]), bool)
                self.assertIn('"' + option["id"] + '"',
                              (ROOT / "components/child_dosimeter/dose_model.cpp").read_text())

    def test_empty(self):
        attrs = message(attributes("paracetamol", 0))["x"]["attributes"]
        self.assertNotIn("last_dose_at", attrs)
        self.assertEqual(attrs["amounts"], [])

    def test_paired(self):
        first, second = attributes("paracetamol"), attributes("ibuprofen")
        helper = template_sensor(second)
        self.assertNotIn("medicine", helper)
        payload = message(first, helper)
        self.assertLessEqual(plugins.json_size(payload["x"]), plugins.X_BUDGET)
        a = payload["x"]["attributes"]
        b = payload["x"]["entities"]["second_sensor"]["attributes"]
        self.assertEqual(b["drug"], "ibuprofen")
        self.assertEqual(b["dose_events"][0], 8)
        self.assertEqual(len(b["dose_events"]), 17)
        self.assertEqual(a["last_dose_at"], int(datetime.fromisoformat(a["t0"]).timestamp()))
        for i in range(8):
            self.assertEqual(a[f"t{i}"], first["dose_log_48h"][i]["given_at"])
            self.assertEqual(a["amounts"][i], first["dose_log_48h"][i]["dose_mg"])
            self.assertEqual(b["dose_events"][1+i*2], second["dose_log_48h"][i]["given_at"])
            self.assertEqual(b["dose_events"][2+i*2], second["dose_log_48h"][i]["dose_mg"])
        if path := os.environ.get("DOSE_FIXTURE"):
            Path(path).write_text(json.dumps(payload), encoding="utf-8")

    def test_extension(self):
        custom = attributes("Custom medicine", 14)
        self.assertEqual(len(message(custom)["x"]["attributes"]["amounts"]), 14)
        flat = message(template_sensor(custom))["x"]["attributes"]
        self.assertEqual(len(flat["dose_events"]), 29)
        self.assertEqual(flat["dose_events"][-2], custom["dose_log_48h"][-1]["given_at"])


if __name__ == "__main__":
    unittest.main()
