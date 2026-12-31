"""Rebuild the checked-in browser solver with Emscripten 4.0.23."""
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
compiler = os.environ.get("EMXX") or shutil.which("em++")
if not compiler:
    raise SystemExit("Activate Emscripten 4.0.23 or set EMXX to its em++ executable.")

subprocess.run([
    compiler, "native/solver.cpp", "-std=c++17", "-O3", "-flto", "-msimd128", "-msse2",
    "-fexceptions", "-sDISABLE_EXCEPTION_CATCHING=0", "-sALLOW_MEMORY_GROWTH=1",
    "-sSTACK_SIZE=2097152", "-sENVIRONMENT=web,worker", "-sMODULARIZE=1", "-sEXPORT_ES6=1",
    '-sEXPORTED_FUNCTIONS=["_malloc","_free","_solve_tree_start","_solve_tree_step","_solve_tree_free"]',
    '-sEXPORTED_RUNTIME_METHODS=["HEAPU8","HEAP32"]',
    "-o", "src/core/wasm/solver.mjs",
], cwd=ROOT, check=True)
