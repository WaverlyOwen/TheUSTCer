import assert from "node:assert/strict";
import { readFileSync, writeFileSync } from "node:fs";
import { resolve, join } from "node:path";
import { pathToFileURL } from "node:url";
import { createHash } from "node:crypto";
import { gunzipSync } from "node:zlib";

import { generatePuzzle } from "../src/core/generator.js";
import { challengeGenerationOptions } from "../src/core/game-state.js";
import { Path } from "../src/core/path.js";
import { blockedEdgeSet, serializePuzzle } from "../src/core/puzzle-io.js";
import { checkSolution } from "../src/core/validator.js";

const sizes = [[6, 6], [9, 9], [12, 10], [16, 16], [20, 20]];
const verify = (puzzle, moves) => {
    const path = new Path(puzzle.size, blockedEdgeSet(puzzle.blockedEdges, puzzle.size[1]));
    for (const d of moves) assert.ok(path.step(d), `illegal move ${d}`);
    assert.ok(path.finished && checkSolution(puzzle.sign, puzzle.size, path, puzzle.palette).ok);
};
const asPuzzle = ({ w, h, sign, palette, blockedEdges }) => ({ size: [w, h], sign, palette, blockedEdges });
const percentile = (xs, p) => xs.length ? xs.toSorted((a, b) => a - b)[Math.ceil(p * xs.length) - 1] : null;

function generate(output, count) {
    const corpus = [];
    const savedRandom = Math.random;
    try {
        for (const [i, size] of sizes.entries()) {
            for (let j = 0; j < count; j++) {
                const seed = 90210 + 100 * i + j;
                let state = seed;
                Math.random = () => {
                    state ^= state << 13; state ^= state >>> 17; state ^= state << 5;
                    return (state >>> 0) / 2 ** 32;
                };
                const difficulty = i < 2 ? "standard" : "hard";
                const options = challengeGenerationOptions({ difficulty, buildings: true, colleges: true, pairs: true, roads: true });
                const generated = generatePuzzle(size, i < 2 ? 40 : 90, options);
                const record = serializePuzzle(generated);
                verify(asPuzzle(record), record.answer);
                delete record.answer;  // Never pass generator witnesses to either solver.
                delete record.createdAt;
                corpus.push({ ...record, seed, difficulty });
            }
            console.log(`${size.join("x")}: generated and validated ${count}`);
        }
    } finally { Math.random = savedRandom; }
    writeFileSync(output, JSON.stringify(corpus));
}

async function compare(baseline, input, output, solveMs = 1000, rateMs = 1200) {
    const old = await import(pathToFileURL(join(resolve(baseline), "src/core/solver.js")));
    const current = await import("../src/core/solver.js");
    const file = readFileSync(input);
    const bytes = input.endsWith(".gz") ? gunzipSync(file) : file;
    const corpus = JSON.parse(bytes);
    const rows = [];
    // Report warm solver times (no Vite, Worker launch, corpus generation or validation).
    await current.analyzePuzzle(asPuzzle(corpus[0]), { rate: false, timeBudgetMs: solveMs });
    old.analyzePuzzle(asPuzzle(corpus[0]), { rate: false, timeBudgetMs: solveMs });
    for (const [i, record] of corpus.entries()) {
        const puzzle = asPuzzle(record);
        for (const [task, budget] of [["solve", solveMs], ["rate", rateMs]]) {
            if (!budget) continue;
            const row = { size: puzzle.size.join("x"), seed: record.seed, task };
            const order = i % 2 ? [["before", old], ["after", current]] : [["after", current], ["before", old]];
            for (const [tag, engine] of order) {
                const start = performance.now();
                const opts = { rate: false, timeBudgetMs: budget };
                const run = task === "solve" ? engine.analyzePuzzle : engine.ratePuzzle;
                const result = await run(puzzle, opts);
                const ms = performance.now() - start;
                assert.notEqual(result.status, "unsolvable", `generated puzzle ${record.seed}`);
                if (result.moves) verify(puzzle, result.moves);
                row[tag] = { status: result.status, nodes: result.nodes, ms, difficulty: result.difficulty };
            }
            rows.push(row);
        }
    }
    const summary = [];
    for (const task of ["solve", "rate"]) {
        for (const size of [...sizes.map(s => s.join("x")), "all"]) {
            const chunk = rows.filter(r => r.task === task && (size === "all" || size === r.size));
            if (!chunk.length) continue;
            const done = r => r.status === "solved";
            const both = chunk.filter(r => done(r.before) && done(r.after));
            const metric = tag => ({
                done: chunk.filter(r => done(r[tag])).length,
                totalMs: Math.round(chunk.reduce((sum, r) => sum + r[tag].ms, 0)),
                pairedMedianMs: percentile(both.map(r => r[tag].ms), 0.5),
                pairedP90Ms: percentile(both.map(r => r[tag].ms), 0.9),
                pairedNodes: both.reduce((sum, r) => sum + r[tag].nodes, 0),
            });
            const report = { task, size, count: chunk.length, both: both.length, before: metric("before"), after: metric("after") };
            summary.push(report);
            console.log(JSON.stringify(report));
        }
    }
    writeFileSync(output, JSON.stringify({ node: process.version, budgets: { solveMs, rateMs },
        corpusSha256: createHash("sha256").update(bytes).digest("hex"), summary, rows }, null, 2));
}

const [mode, first, second, third, fourth, fifth] = process.argv.slice(2);
if (mode === "generate") generate(first, Number(second ?? 12));
else if (mode === "compare") await compare(first, second, third, Number(fourth ?? 1000), Number(fifth ?? 1200));
else throw new Error("Usage: bench-solver.mjs generate <corpus.json> [per size] | compare <baseline worktree> <corpus.json> <result.json> [solve ms] [rate ms]");
