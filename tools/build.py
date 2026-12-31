"""Stage an Arduino sketch in build/ and compile locally. Never flash a device."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
FQBN = ("esp32:esp32:esp32s3:FlashSize=16M,FlashMode=qio,PSRAM=opi,"
        "USBMode=hwcdc,CDCOnBoot=cdc,PartitionScheme=app3M_fat9M_16MB")
MODES = ("volume", "stages", "relays")


def stage(mode, lvgl):
    src = ROOT / "firmware"
    app = src / ("volume" if mode == "volume" else "diagnostics")
    sketch = ROOT / "build" / mode / ("dial_" + mode)
    sketch.mkdir(parents=True, exist_ok=True)
    for folder in (src / "common", app):
        for file in folder.iterdir():
            if file.suffix in {".cpp", ".h"}:
                shutil.copyfile(file, sketch / file.name)
    code = next(app.glob("*.ino")).read_text(encoding="utf-8")
    if mode == "volume":
        from numerals import generate
        if not (lvgl / "scripts/built_in_font/Montserrat-Medium.ttf").is_file():
            raise SystemExit("Specify --lvgl with the LVGL 8.4.0 source directory. See docs/build.md.")
        generate(lvgl, sketch)
        html = (app / "remote.html").read_text(encoding="utf-8")
        if ')DIALWEB"' in html:
            raise SystemExit("Reserved raw-string delimiter in remote.html")
        (sketch / "web_page.h").write_text(
            '#pragma once\nstatic const char webPage[] = R"DIALWEB(' + html + ')DIALWEB";\n',
            encoding="utf-8")
    else:
        flag = "constexpr bool stageMode = true;"
        if code.count(flag) != 1 or "constexpr bool linkMode = true;" not in code:
            raise SystemExit("Review diagnostic mode flags before building.")
        if mode == "relays":
            code = code.replace(flag, "constexpr bool stageMode = false;")
    (sketch / (sketch.name + ".ino")).write_text(code, encoding="utf-8")
    return sketch


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("mode", choices=(*MODES, "all"))
    p.add_argument("--cli", default=os.getenv("ARDUINO_CLI", "arduino-cli"))
    p.add_argument("--config-file", type=Path)
    p.add_argument("--lvgl", type=Path, default=Path.home() / "Documents/Arduino/libraries/lvgl")
    p.add_argument("--stage-only", action="store_true")
    p.add_argument("--jobs", type=int, default=4)
    args = p.parse_args()
    cli = [args.cli, "compile"]
    if args.config_file:
        cli += ["--config-file", str(args.config_file)]
    # Log messages from the panel libraries use __FILE__. Avoid embedding
    # local home and build directories in shareable images.
    if os.name == "posix":
        flags = " ".join(f'"-ffile-prefix-map={prefix}{path}={name}"'
                         for path, name in [(Path.home(), "home"), (ROOT, "project")]
                         for prefix in ("", "/"))
        for lang in ("c","cpp"):
            cli += ["--build-property", f"compiler.{lang}.extra_flags={flags}"]
    for mode in MODES if args.mode == "all" else [args.mode]:
        sketch = stage(mode, args.lvgl)
        print(sketch, flush=True)
        if args.stage_only:
            continue
        out = sketch.parent / "out"
        subprocess.run([*cli, "--fqbn", FQBN, "--build-path", str(out),
                        "--jobs", str(args.jobs), str(sketch)], check=True)
        print("Application image", out / (sketch.name + ".ino.bin"), flush=True)


if __name__ == "__main__":
    main()
