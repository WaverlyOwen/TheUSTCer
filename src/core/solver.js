import { colorKeyOf } from "./puzzle-io.js";
import { solvePuzzle as solveFallback } from "./solver-fallback.js";

const RATING_SEEDS = [1, 17, 101, 2027, 65537, 20270107, 0x9e3779b9];
const RATING_NODE_LIMIT = 250_000;
const clock = () => performance.now();
function newDeadline(ms) {
    if (ms === Infinity) return Infinity;
    if (!Number.isFinite(ms) || ms < 0) throw new RangeError("Invalid solver time budget");
    return clock() + ms;
}
let wasmModule;

function loadWasm() {
    return wasmModule ??= (async () => {
        if (typeof WebAssembly !== "object") return null;
        const { default: createModule } = await import("./wasm/solver.mjs");
        const asset = new URL("./wasm/solver.wasm", import.meta.url);
        if (globalThis.process?.versions?.node) {
            const name = "node:fs/promises";
            const { readFile } = await import(/* @vite-ignore */ name);
            return createModule({ wasmBinary: await readFile(asset), printErr() {} });
        }
        return createModule({ locateFile: () => asset.href, printErr() {} });
    })().catch(error => {
        // Browsers without SIMD cannot instantiate this binary. Do not mask
        // missing assets or unrelated runtime failures as unsolvable puzzles.
        if (error instanceof WebAssembly.CompileError ||
            (error instanceof WebAssembly.RuntimeError && /CompileError/.test(error.message))) return null;
        wasmModule = undefined; // Allow retry after a transient asset loading failure.
        throw error;
    });
}

function packPuzzle(puzzle) {
    const { size: [w, h], sign, palette = [], blockedEdges = [] } = puzzle;
    if (!Number.isInteger(w) || !Number.isInteger(h) || w < 1 || h < 1 || w > 64 || h > 64) {
        throw new RangeError("Unsupported puzzle size");
    }
    const nv = (w + 1) * (h + 1), nc = w * h;
    const types = new Uint8Array(nc), subs = new Uint8Array(nc), colors = new Int32Array(nc);
    const ids = new Map(), roads = [];
    const edge = (x, y, axis) => 2 * (x * (h + 1) + y) + axis;
    for (let x = 0; x < w; ++x) for (let y = 0; y < h; ++y) {
        const [right, down, cell] = sign[x][y];
        const c = x * h + y, [t, sub] = cell;
        const key = colorKeyOf(cell, palette);
        if (key !== null) {
            if (!ids.has(key)) ids.set(key, ids.size + 1);
            colors[c] = ids.get(key);
        } else if ((t === 11 || t === 12) && (sub === 0 || sub === 1) ||
                   t === 13 && Number.isInteger(sub) && sub >= 0 && sub < 5) {
            types[c] = t;
            subs[c] = sub;
        } else if (t === 11 || t === 12 || t === 13) {
            throw new RangeError("Invalid puzzle marker");
        }
        if (right[0]) roads.push(edge(x, y, 0));
        if (down[0]) roads.push(edge(x, y, 1));
    }
    const blocks = [];
    for (const [x, y, axis] of blockedEdges) {
        if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || y < 0 || x > w || y > h ||
            (axis !== 0 && axis !== 1)) {
            throw new RangeError("Invalid blocked edge");
        }
        // The record format permits unused frame slots. Path ignores them,
        // including the exit step, so they must not make a valid record fail.
        if ((axis === 0 && x < w) || (axis === 1 && y < h)) blocks.push(edge(x, y, axis));
    }
    return { w, h, nv, types, subs, colors, roads, blocks };
}

function runWasm(m, p, { maxNodes, deadline, seed }) {
    const allocations = [];
    const alloc = size => {
        const ptr = m._malloc(size);
        if (!ptr) throw new Error("Solver ran out of memory");
        allocations.push(ptr);
        return ptr;
    };
    const put8 = data => { const ptr = alloc(data.length); m.HEAPU8.set(data, ptr); return ptr; };
    const put32 = data => {
        if (!data.length) return 0;
        const ptr = alloc(4 * data.length); m.HEAP32.set(data, ptr >>> 2); return ptr;
    };
    let handle = 0;
    try {
        const ct = put8(p.types), cs = put8(p.subs), color = put32(p.colors);
        const roads = put32(p.roads), blocks = put32(p.blocks);
        const out = alloc(p.nv), meta = alloc(24), ix = meta >>> 2;
        const left = deadline - clock();
        if (left <= 0) return { status: "budget", moves: null, nodes: 0, slices: 0 };
        const start = m._solve_tree_start(p.w, p.h, ct, cs, color, roads, p.roads.length,
            blocks, p.blocks.length, BigInt(maxNodes === Infinity ? 0 : maxNodes),
            left === Infinity ? 0 : left / 1000, seed, 2, meta);
        if (start !== 2) throw new Error(`Solver initialization failed (${start})`);
        handle = m.HEAP32[ix];
        let result;
        do { result = m._solve_tree_step(handle, out, p.nv, meta, meta + 8, meta + 16); } while (result === 2);
        if (result !== 1 && result !== 0 && result !== -3) throw new Error(`Solver failed (${result})`);
        const view = new DataView(m.HEAPU8.buffer);
        const nodes = Number(view.getBigInt64(meta + 8, true));
        const slices = Number(view.getBigInt64(meta + 16, true));
        return { status: result === 1 ? "solved" : result === 0 ? "unsolvable" : "budget",
            moves: result === 1 ? Array.from(m.HEAPU8.subarray(out, out + m.HEAP32[ix])) : null, nodes, slices };
    } finally {
        if (handle) m._solve_tree_free(handle);
        for (const ptr of allocations) m._free(ptr);
    }
}

async function prepare(puzzle) {
    const m = await loadWasm();
    if (m) {
        const packed = packPuzzle(puzzle);
        return opts => runWasm(m, packed, opts);
    }
    return ({ maxNodes, deadline, seed }) => solveFallback(puzzle, {
        maxNodes, deadline, seed,
    });
}

export async function solvePuzzle(puzzle, { maxNodes = Infinity, timeBudgetMs = Infinity, seed = 1 } = {}) {
    if (maxNodes !== Infinity && (!Number.isSafeInteger(maxNodes) || maxNodes < 0)) {
        throw new RangeError("Invalid solver node budget");
    }
    const deadline = newDeadline(timeBudgetMs);
    if (!maxNodes || clock() >= deadline) return { status: "budget", moves: null, nodes: 0, slices: 0 };
    return (await prepare(puzzle))({ maxNodes, deadline, seed: (seed >>> 0) || 1 });
}

export const DIFFICULTY_TIERS = [[2, "入门"], [3, "简单"], [4, "中等"], [5, "困难"], [Infinity, "极难"]];

export function difficultyLabel(difficulty) {
    return !Number.isFinite(difficulty) ? "未知" : DIFFICULTY_TIERS.find(([upper]) => difficulty < upper)[1];
}

// Median node count across independent seeds. Unfinished samples contribute
// [expanded nodes, Infinity], not a manufactured solution or exact score.
export async function ratePuzzle(puzzle, { timeBudgetMs = 8000, maxNodes = RATING_NODE_LIMIT } = {}) {
    const deadline = newDeadline(timeBudgetMs);
    const empty = { status: "budget", moves: null, nodes: 0, difficulty: null, difficultyIsBound: false,
        samples: 0, solvedSamples: 0 };
    if (!Number.isSafeInteger(maxNodes) || maxNodes < 0) throw new RangeError("Invalid rating node budget");
    if (!maxNodes || clock() >= deadline) return empty;
    const run = await prepare(puzzle);
    const lower = [], upper = [];
    let moves = null, nodes = 0, solvedSamples = 0;
    for (const seed of RATING_SEEDS) {
        const start = clock(), remaining = RATING_SEEDS.length - lower.length;
        if (start >= deadline) break;
        const r = run({ maxNodes, seed, deadline: start + (deadline - start) / remaining });
        nodes += r.nodes;
        if (r.status === "unsolvable") return { ...empty, status: "unsolvable", nodes };
        if (r.status === "solved") {
            solvedSamples++;
            moves ??= r.moves;
        }
        lower.push(r.nodes);
        upper.push(r.status === "solved" ? r.nodes : Infinity);
    }
    const samples = lower.length;
    while (lower.length < RATING_SEEDS.length) { lower.push(0); upper.push(Infinity); }
    lower.sort((a, b) => a - b); upper.sort((a, b) => a - b);
    const mid = RATING_SEEDS.length >> 1, certain = lower[mid] === upper[mid];
    return { status: certain ? "solved" : "budget", moves, nodes, samples, solvedSamples,
        difficulty: certain || lower[mid] > 0 ? Math.log10(Math.max(1, lower[mid])) : null,
        difficultyIsBound: !certain && lower[mid] > 0 };
}

export async function analyzePuzzle(puzzle, { timeBudgetMs = 3000, rate = true, ...options } = {}) {
    const deadline = newDeadline(timeBudgetMs);
    const result = await solvePuzzle(puzzle, { ...options, timeBudgetMs });
    if (!rate || result.status !== "solved" || clock() >= deadline) {
        return { ...result, difficulty: null, difficultyIsBound: false, shortest: false };
    }
    const rating = await ratePuzzle(puzzle, { timeBudgetMs: deadline - clock() });
    return { ...result, nodes: result.nodes + rating.nodes, difficulty: rating.difficulty,
        difficultyIsBound: rating.difficultyIsBound, shortest: false };
}
