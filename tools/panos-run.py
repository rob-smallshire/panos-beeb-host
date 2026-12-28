#!/usr/bin/env python3
"""Compile the library and test programs with PCC, link each test, and run it on emulated Panos.

    uv run python tools/panos-run.py [tests/NAME.c ...]      (default: every tests/*.c)

Each test prints a line per check, "ok" or "FAIL", and ends with "ok: 0 failures". This exits non-zero if any test
fails to link, prints FAIL, or doesn't finish. A picture of the screen as each test ends is
saved as build/panos-run/NAME.png. --model runs the machine as another model of B+, model-b-plus-128k for one with
sideways RAM, from the same preset. The library, bh.lib, is the AOF objects of src/ joined, as PCC's own library is
made. Each test is linked on this machine with panos-pcc --link (PCC 0.6.0 or later), with Acorn's libraries from the
Panos disc in Beebium's preset, and put on that disc as NAME-rif. Work goes to build/panos-run.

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


def link(pcc_filepath, work_dirpath, objects_dirpath, name, object_filepath):
    """The test linked on this machine, with bh.lib, PCC's library and Acorn's, as OBJECTS_DIRPATH/NAME.rif."""
    from oaknut.adfs import ADFS

    libraries_dirpath = work_dirpath / "acorn-libraries"
    if not libraries_dirpath.exists():
        libraries_dirpath.mkdir()
        with ADFS.from_file(work_dirpath / "disc.dat") as disc:
            entries = {entry.name.lower(): entry for entry in (disc.root / "PanosLib" / "_lib").iterdir()}
            for library in ("C", "Pas", "Panos"):
                (libraries_dirpath / f"{library}-lib").write_bytes(entries[library.lower()].read_bytes())
    rif_filepath = objects_dirpath / f"{name}.rif"
    result = subprocess.run([str(pcc_filepath), "--link", "-o", str(rif_filepath), str(object_filepath),
                             "-l", str(objects_dirpath / "bh.lib")],
                            env=dict(os.environ, PANOS_LIBRARIES_DIRPATH=str(libraries_dirpath)),
                            capture_output=True, text=True)
    return rif_filepath if result.returncode == 0 else result.stdout + result.stderr


def make_disc(work_dirpath, model):
    """Beebium's Panos hard disc, copied to WORK_DIRPATH. Gives the preset to start: Beebium's own, or for another
    MODEL a copy of it that names that model."""
    import beebium.server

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
    return start_preset


def put_programs(work_dirpath, programs):
    """Each linked test on the disc, as work.NAME-rif."""
    from oaknut.adfs import ADFS

    with ADFS.from_file(work_dirpath / "disc.dat") as disc:
        directory = disc.root
        for part in ("work", "_rif"):
            directory = directory / part
            if not directory.exists():
                directory.mkdir()
        for name, rif_filepath in programs.items():
            (directory / name).write_bytes(rif_filepath.read_bytes())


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
    (objects_dirpath / "bh.lib").write_bytes(library)
    start_preset = make_disc(work_dirpath, arguments.model)
    failed = []
    programs = {}
    for name, object_filepath in tests.items():
        linked = link(pcc_filepath, work_dirpath, objects_dirpath, name, object_filepath)
        if isinstance(linked, Path):
            programs[name] = linked
        else:
            print(f"== {name}: the link failed\n{linked}")
            failed.append(name)
    put_programs(work_dirpath, programs)

    os.environ["BEEBIUM_CONSOLE_DIRPATH"] = str(work_dirpath / "console")
    from beebium.console.session import Console
    console = Console.launch("panos-beeb-host", model=arguments.model, preset=start_preset, server_args=[
        "--speed", arguments.speed, "--scsi-hdd", f"id=disc:image={work_dirpath / 'disc.dat'}"])
    try:
        console.run("*Panos", prompt="->", timeout=120)
        console.run("set dir adfs::0.$.work", prompt="->", timeout=60)
        for name in programs:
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
