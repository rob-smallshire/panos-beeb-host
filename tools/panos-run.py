#!/usr/bin/env python3
"""Compile the library and test programs with PCC, then link and run each test on emulated Panos.

    uv run python tools/panos-run.py [tests/NAME.c ...]      (default: every tests/*.c)

Each test prints a line per check, "ok" or "FAIL", and ends with "ok: 0 failures". This exits non-zero if any test
fails to link, prints FAIL, or doesn't finish. A picture of the screen as each test ends is
saved as build/panos-run/NAME.png. --model runs the machine as another model of B+, model-b-plus-128k for one with
sideways RAM, from the same preset. The library is linked as bh-lib, the AOF objects of src/ joined, as
PCC's own library is made. Work goes to build/panos-run.

--project DIRPATH runs the tests of another project built on this library, laid out as this one is (include, src
and tests): its src/*.c join this library's in bh-lib, and its include and src are searched too. Its work goes to
its own build/panos-run.

PCC is the command that PANOS_PCC names, else a local build in ~/Code/panos-pcc-ns32k, else a release unpacked
under tools/pcc by tools/fetch-pcc.sh.
"""

import argparse
import glob
import json
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT_DIRPATH = Path(__file__).resolve().parent.parent
PRESET = "model-b-plus-32016-copro"
LOCAL_PCC_FILEPATH = Path("~/Code/panos-pcc-ns32k/build/local/panos-pcc/bin/panos-pcc").expanduser()


def find_pcc():
    if os.environ.get("PANOS_PCC"):
        return Path(os.environ["PANOS_PCC"])
    if LOCAL_PCC_FILEPATH.is_file():
        return LOCAL_PCC_FILEPATH
    candidates = sorted(glob.glob(str(ROOT_DIRPATH / "tools" / "pcc" / "panos-pcc-*" / "bin" / "panos-pcc")))
    if not candidates:
        sys.exit("panos-run: no panos-pcc: set PANOS_PCC, build PCC locally, or run tools/fetch-pcc.sh")
    return Path(candidates[-1])


def compile_c(pcc_filepath, source_filepath, out_dirpath, project_dirpaths):
    object_filepath = out_dirpath / (source_filepath.stem + ".aof")
    includes = []
    for project_dirpath in project_dirpaths:
        includes += ["-I", str(project_dirpath / "include"), "-I", str(project_dirpath / "src")]
    subprocess.run([str(pcc_filepath), *includes, "-o", str(object_filepath), str(source_filepath)], check=True)
    return object_filepath


def make_disc(work_dirpath, pcc_filepath, library, tests, model):
    """Beebium's Panos hard disc, with PCC's library, this library as work.bh-lib, and each test as work.NAME-aof.
    Gives the preset to start: Beebium's own, or for another MODEL a copy of it that names that model."""
    import beebium.server
    from oaknut.adfs import ADFS

    preset_filepath = Path(beebium.server.preset_dirpath()) / f"{PRESET}.beebium-preset"
    with zipfile.ZipFile(preset_filepath) as preset:
        for name in preset.namelist():
            if Path(name).suffix in (".dat", ".dsc"):
                (work_dirpath / ("disc" + Path(name).suffix)).write_bytes(preset.read(name))
        settings = json.loads(preset.read("preset.json"))
    if model is None:
        start_preset = PRESET
    else:
        settings["model"] = model
        settings["name"] = settings["name"].replace("Model B+", f"Model B+ ({model})")
        for extension in settings.get("extensions", []):
            if extension.get("name") == "scsi-hard-disc":
                extension["config"]["image"] = str(work_dirpath / "disc.dat")
        start_preset = str(work_dirpath / "preset.json")
        Path(start_preset).write_text(json.dumps(settings, indent=2))
    pcc_library_filepath = Path(subprocess.run([str(pcc_filepath), "--library"], capture_output=True, text=True,
                                               check=True).stdout.strip())
    with ADFS.from_file(work_dirpath / "disc.dat") as disc:
        def put(panos_name, data):
            *directories, leaf = panos_name.split(".")
            name, _, kind = leaf.rpartition("-")
            path = disc.root
            for directory in [*directories, "_" + kind]:
                path = path / directory
                if not path.exists():
                    path.mkdir()
            (path / name).write_bytes(data)

        put("PanosLib.pcc-lib", pcc_library_filepath.read_bytes())
        put("work.bh-lib", library)
        for name, object_filepath in tests.items():
            put(f"work.{name}-aof", object_filepath.read_bytes())
    return start_preset


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("tests", nargs="*", type=Path)
    parser.add_argument("--speed", default="50", help="emulated speed, times the real machine's")
    parser.add_argument("--timeout", type=float, default=600, help="emulated seconds for each test")
    parser.add_argument("--model", help="the Beebium model to run, if not the preset's: model-b-plus-128k")
    parser.add_argument("--project", type=Path, default=ROOT_DIRPATH, help="another project built on this library")
    arguments = parser.parse_args()

    project_dirpath = arguments.project.resolve()
    project_dirpaths = [ROOT_DIRPATH] + ([project_dirpath] if project_dirpath != ROOT_DIRPATH else [])
    pcc_filepath = find_pcc()
    work_dirpath = project_dirpath / "build" / "panos-run"
    if work_dirpath.exists():
        shutil.rmtree(work_dirpath)
    objects_dirpath = work_dirpath / "objects"
    objects_dirpath.mkdir(parents=True)
    (work_dirpath / "console").mkdir()

    library = b"".join(compile_c(pcc_filepath, path, objects_dirpath, project_dirpaths).read_bytes()
                       for dirpath in project_dirpaths for path in sorted((dirpath / "src").glob("*.c")))
    # tests/*_code.c are 6502 code as data, which tests include
    test_filepaths = arguments.tests or sorted(path for path in (project_dirpath / "tests").glob("*.c")
                                               if not path.name.endswith("_code.c"))
    # Panos names: at most 10 characters, letters and digits
    tests = {path.stem.replace("_", "")[:10]: compile_c(pcc_filepath, path.resolve(), objects_dirpath,
                                                        project_dirpaths)
             for path in test_filepaths}
    start_preset = make_disc(work_dirpath, pcc_filepath, library, tests, arguments.model)

    os.environ["BEEBIUM_CONSOLE_DIRPATH"] = str(work_dirpath / "console")
    from beebium.console.session import Console
    console = Console.launch("panos-beeb-host", model=arguments.model, preset=start_preset, server_args=[
        "--speed", arguments.speed, "--scsi-hdd", f"id=disc:image={work_dirpath / 'disc.dat'}"])
    failed = []
    try:
        console.run("*Panos", prompt="->", timeout=120)
        console.run("set dir adfs::0.$.work", prompt="->", timeout=60)
        for name in tests:
            result = console.run(f"link {name} bh,PanosLib:pcc,panos,c,pas", prompt="->", timeout=1800)
            text = result.data.decode("utf-8", "replace").replace("\r", "")
            if not result.at_prompt or "rror" in text:
                print(f"== {name}: the link failed\n{text}")
                failed.append(name)
                continue
            result = console.run(name, prompt="->", timeout=arguments.timeout)
            text = result.data.decode("utf-8", "replace").replace("\r", "")
            # What the screen shows at the end, at 640 by 512 as on a monitor
            picture_filepath = work_dirpath / f"{name}.png"
            console._bbc.video.capture_frame().to_pil_image().convert("RGB").resize((640, 512)).save(picture_filepath)
            print(f"== {name} ({picture_filepath.relative_to(project_dirpath)})\n{text.rstrip()}")
            if not result.at_prompt or "FAIL" in text or "ok: 0 failures" not in text:
                failed.append(name)
    finally:
        console.stop()
    print(f"panos-run: {len(tests) - len(failed)} of {len(tests)} tests pass" + (f"; failed: {', '.join(failed)}" if failed else ""))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
