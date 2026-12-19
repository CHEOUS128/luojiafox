"""Run board-independent regressions. Use --firmware to clean-build both boards too."""
import argparse
import csv
import re
import sys
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BOARD = ROOT / "src/chassis"
COMMON = ROOT / "src/common"
HOST = ROOT / "tests/host"


def check_module_dependencies():
    """Keep the application responsible for wiring the chassis together."""
    app_headers = {p.name for p in (BOARD / "application").rglob("*.h")}
    forbidden = []
    # Check direct dependencies in both directions, including headers.
    edges = {}
    module_stems = {p.stem for p in (BOARD / "module").rglob("*.h")}
    for path in (BOARD / "module").rglob("*"):
        if path.suffix not in (".c", ".h"):
            continue
        for header in re.findall(r'^\s*#\s*include\s*[<"]([^>"]+)', path.read_text(encoding="utf-8-sig"), re.M):
            target = Path(header).stem
            if target in module_stems and target != path.stem:
                edges.setdefault(path.stem, set()).add(target)
            if Path(header).name in app_headers:
                forbidden.append(f"{path.relative_to(ROOT)} -> {header}")
    if forbidden:
        raise RuntimeError("Module includes an application header: " + ", ".join(forbidden))
    visited = set()

    def visit(node, chain):
        if node in chain:
            raise RuntimeError("Module cycle: " + " -> ".join([*chain, node]))
        if node not in visited:
            for dependency in sorted(edges.get(node, ())):
                visit(dependency, [*chain, node])
            visited.add(node)

    for node in edges:
        visit(node, [])
    for start, blocked in (("chassis_control", "chassis_recovery"),
                           ("chassis_recovery", "chassis_control")):
        pending, seen = [start], set()
        while pending:
            node = pending.pop()
            if node in seen:
                continue
            seen.add(node)
            if node in {blocked, "chassis_types", "chassis_actuators"}:
                raise RuntimeError(f"Unexpected dependency from {start} to {node}")
            pending.extend(edges.get(node, ()))
    print("PASS: no module include cycles or application headers in chassis modules", flush=True)


def check_profile(flags, tmp):
    """Exercise the selector with a host-only fixture that cannot enter an ARM preset."""
    header = tmp / "test_profile.h"
    header.write_text(
        '#include "profiles/balance_04.h"\n'
        '#undef CHASSIS_PROFILE_NAME\n#define CHASSIS_PROFILE_NAME "host_only"\n'
        '#undef CHASSIS_GIMBAL_FORWARD_DEG\n#define CHASSIS_GIMBAL_FORWARD_DEG 1.25f\n',
        encoding="utf-8")
    source = tmp / "profile.c"
    source.write_text(
        '#include "chassis_config.h"\n#include "chassis_tuning.h"\n'
        '#include <string.h>\n'
        'int main(void) { chassis_tuning_reset(); return strcmp(CHASSIS_PROFILE_NAME, "host_only") || '
        'chassis_parameters.motion.forward_deg != 1.25f || '
        'chassis_tuning_sample()->motion.forward_deg != 1.25f; }\n', encoding="utf-8")
    exe = tmp / "profile.exe"
    subprocess.run([*flags, "-I" + str(tmp), '-DCHASSIS_PROFILE_HEADER="test_profile.h"',
                    source, BOARD / "config/chassis_tuning.c", "-lm", "-o", exe], check=True)
    subprocess.run([exe], check=True, timeout=10)
    print("PASS: host-only calibration selection and parameter defaults", flush=True)


def check_foundation(flags):
    """Build the UI types, memory pool and sound logic without board include paths."""
    paths = ROOT / "src/gimbal/components"
    support, ui = paths / "support", paths / "ui"
    sound = COMMON / "application/sound"
    tests = HOST / "foundation"
    portable = [*flags, "-Wextra", "-Werror"]
    # Public headers must be self-contained. Avoid test stubs when checking includes.
    for header in (support / "heap_pool.h", support / "heap_allocator.h", ui / "rm_ui_types.h",
                   ui / "rm_ui_wire.h", ui / "rm_client_ui.h", sound / "sound_player.h",
                   sound / "sound_score.h"):
        subprocess.run([*portable, "-x", "c", "-fsyntax-only", "-"],
                       input=f'#include "{header.as_posix()}"\n' * 2, text=True, check=True)
    subprocess.run([*portable, "-fsyntax-only", support / "heap_pool.c",
                    sound / "sound_score.c", sound / "sound_player.c"], check=True)
    print("PASS: standalone headers and HAL-free sources", flush=True)
    cases = (
        ("headers", [ui], [tests / "headers.c"]),
        ("memory", [support, tests], [tests / "memory.c", support / "heap_pool.c",
                                     support / "heap_allocator.c"]),
        ("sound", [sound, HOST, COMMON / "bsp/boards", COMMON / "include"],
         [HOST / "sound.c", sound / "sound_player.c", sound / "sound_score.c",
          COMMON / "bsp/boards/bsp_buzzer.c"]),
    )
    with tempfile.TemporaryDirectory() as tmp:
        for name, includes, files in cases:
            exe = Path(tmp) / (name + ".exe")
            subprocess.run([*portable, *("-I" + str(p) for p in includes), *files, "-o", exe], check=True)
            subprocess.run([exe], check=True, timeout=15)


def run_tests(compiler, foundation_only=False):
    local = ROOT / "build/host-cc.txt"
    if not compiler and local.is_file():
        compiler = local.read_text(encoding="utf-8-sig").strip()
    cc = shutil.which(compiler or "gcc")
    if not cc:
        raise SystemExit("Host GCC or Clang required. Set CC or pass --cc <path>.")
    os.environ["PATH"] = str(Path(cc).parent) + os.pathsep + os.environ["PATH"]
    check_foundation([cc, "-std=c11", "-O2", "-fshort-enums", "-Wall"])
    if foundation_only:
        return
    check_module_dependencies()
    modules = [BOARD / "module" / name for name in ("state", "motion", "estimation", "behavior", "control")]
    # Compile portable modules with neither application nor hardware include directories.
    pure_includes = [HOST, COMMON / "include", COMMON / "protocols", BOARD / "config",
                     BOARD / "components/algorithm", COMMON / "components/controller",
                     BOARD / "components/controller", *modules]
    pure_sources = [BOARD / "module" / f"{unit}.c" for unit in (
        "estimation/chassis_contact", "behavior/chassis_collision", "behavior/chassis_climb",
        "motion/chassis_motion", "motion/chassis_position", "motion/chassis_follow",
        "state/chassis_reference", "state/chassis_command", "behavior/chassis_mode",
        "behavior/chassis_recovery", "control/chassis_control")]
    subprocess.run([cc, "-std=c11", "-fsyntax-only", "-Werror=implicit-function-declaration",
                    "-fshort-enums", *("-I" + str(p) for p in pure_includes), *pure_sources], check=True)
    print("PASS: behavior modules without board or CAN headers", flush=True)

    common_flags = [cc, "-std=c11", "-O2", "-fshort-enums", "-Wall",
                    "-Werror=implicit-function-declaration", "-fno-strict-aliasing"]
    portable = [*common_flags, *("-I" + str(p) for p in pure_includes)]
    includes = [COMMON / "bsp/boards", *(BOARD / name for name in (
        "service", "application/runtime", "application/communication", "protocols",
        "service/can_service", "components/devices"))]
    flags = [*portable, *("-I" + str(p) for p in includes)]
    support = [COMMON / "components/controller/pid.c", BOARD / "components/algorithm/user_lib.c"]
    # Link both sides separately. A new cross-call must fail even if it bypasses the header checks.
    behavior = [p for p in pure_sources if p.parent.name != "control"]
    controller = [BOARD / name for name in (
        "module/control/chassis_control.c", "components/algorithm/chassis_leg_math.c",
        "components/algorithm/lqr.c", "components/controller/chassis_balance.c")]
    runtime = [BOARD / name for name in (
        "application/runtime/chassis_step.c", "service/motor_cmd.c",
        "application/runtime/chassis_diagnostics.c", "config/chassis_tuning.c")]
    cases = (
        ("menu", "GIMBAL", common_flags, [HOST / "menu_input.c"]),
        ("control", "CHASSIS", flags, [HOST / "control.c", *behavior, *controller, *runtime, *support]),
        ("behavior", "CHASSIS", portable, [HOST / "behavior.c", *behavior, *support]),
        ("controller", "CHASSIS", portable, [HOST / "controller.c", *controller, *support]),
        ("uart52", "CHASSIS", flags, [HOST / "uart.c"]),
        ("uart8", "GIMBAL", flags, [HOST / "uart.c"]),
    )
    with tempfile.TemporaryDirectory() as tmp:
        check_profile(portable, Path(tmp))
        for name, board, options, files in cases:
            exe = Path(tmp) / (name + ".exe")
            subprocess.run([*options, "-DROBOT_BOARD_" + board, *files, "-lm", "-o", exe], check=True)
            if name == "control":
                dump, output = Path(tmp) / "startup.bin", Path(tmp) / "startup.csv"
                subprocess.run([exe, dump], check=True, timeout=15)
                subprocess.run([sys.executable, ROOT / "tools/chassis/startup_csv.py", dump, output], check=True)
                with output.open(encoding="utf-8-sig") as stream:
                    rows = list(csv.DictReader(stream))
                stages = [row["stage"] for row in rows]
                if list(dict.fromkeys(stages)) != ["SYNC", "SWING", "RETRACT", "BLEND", "IDLE"]:
                    raise RuntimeError(f"unexpected stages {set(stages)}")
                first = rows[stages.index("RETRACT")]
                if first["mit_ready"] != "15" or abs(float(first["left_ref_m"]) - .26) > 1e-6:
                    raise RuntimeError("unsynchronized retraction in exported trace")
            else:
                subprocess.run([exe], check=True, timeout=15)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default=os.getenv("CC"))
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument("--firmware", action="store_true")
    scope.add_argument("--foundation-only", action="store_true", help="Only test portable support and sound")
    args = parser.parse_args()
    run_tests(args.cc, args.foundation_only)
    if args.firmware:
        for preset in ("chassis", "gimbal"):
            subprocess.run(["cmake", "--preset", preset], cwd=ROOT, check=True)
            subprocess.run(["cmake", "--build", "--preset", preset, "--clean-first"], cwd=ROOT, check=True)
