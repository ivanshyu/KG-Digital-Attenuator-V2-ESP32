"""Cross-check controller wiring with the netlist exported by KiCad."""
from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

hardware = Path(__file__).resolve().parents[1] / "hardware"
with tempfile.TemporaryDirectory() as tmp:
    xml = Path(tmp) / "wiring.xml"
    erc = Path(tmp) / "erc.txt"
    for cmd in [["erc", "--exit-code-violations", "--severity-all", "-o", str(erc)],
                ["export", "netlist", "--format", "kicadxml", "-o", str(xml)]]:
        proc = subprocess.run(["kicad-cli", "sch", *cmd, "wiring.kicad_sch"], cwd=hardware)
        if proc.returncode and erc.exists():
            print(erc.read_text())
        proc.check_returncode()
    root = ET.parse(xml)
expected = {
    "GND": {"J1.2", "SP1.2", "J2.3", "R2.2"},
    "V2_5V": {"J1.1", "SP1.1", "R1.1"},
    "SCLK": {"J2.4", "SP1.3"},
    "CS_N": {"J2.6", "SP1.4", "R1.2", "R2.1"},
    "DIN": {"J2.5", "SP1.5"},
}
nets = {}
unused = set()
for net in root.findall("./nets/net"):
    name = net.attrib["name"].lstrip("/")
    nodes = net.findall("node")
    pins = {n.attrib["ref"] + "." + n.attrib["pin"] for n in nodes}
    if name.startswith("unconnected-"):
        assert len(nodes) == 1 and "no_connect" in nodes[0].attrib["pintype"]
        unused.update(pins)
    else:
        assert name not in nets
        nets[name] = pins
assert nets == expected, nets
assert unused == {"J2.1", "J2.2", "J2.7", "J2.8", "J2.9", "J2.10"}, unused
parts = {c.attrib["ref"]: c.findtext("value") for c in root.findall("./components/comp")}
assert parts["R1"] == "4.75 kΩ" and parts["R2"] == "6.98 kΩ", parts
print("KiCad ERC and five control nets, six intentional NCs and two bias values OK")
