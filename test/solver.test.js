"use strict";

import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { gunzipSync } from 'node:zlib';

import { generatePuzzle } from '../src/core/generator.js';
import { Path } from '../src/core/path.js';
import { CELL_COLORS, CUSTOM_TYPE_BASE, blankSign, blockedEdgeSet } from '../src/core/puzzle-io.js';
import { analyzePuzzle, difficultyLabel, ratePuzzle, solvePuzzle } from '../src/core/solver.js';
import { checkSolution } from '../src/core/validator.js';

function replay(puzzle, moves) {
    const path = new Path(puzzle.size, blockedEdgeSet(puzzle.blockedEdges ?? [], puzzle.size[1]));
    for (const move of moves) {
        assert.equal(path.step(move), true, `illegal move ${move}`);
    }
    return path;
}

function assertValidSolution(puzzle, moves) {
    const path = replay(puzzle, moves);
    assert.equal(path.finished, true);
    const result = checkSolution(puzzle.sign, puzzle.size, path, puzzle.palette ?? []);
    assert.equal(result.ok, true, `solution rejected: ${JSON.stringify(result)}`);
}

// 穷举器（与求解器独立实现）：枚举全部自避路径，返回是否有解以及最短解长度
function bruteForce(puzzle) {
    const path = new Path(puzzle.size, blockedEdgeSet(puzzle.blockedEdges ?? [], puzzle.size[1]));
    let shortest = Infinity;
    const dfs = () => {
        for (let d = 0; d < 4; d++) {
            if (!path.step(d)) {
                continue;
            }
            if (path.finished) {
                if (checkSolution(puzzle.sign, puzzle.size, path, puzzle.palette ?? []).ok) {
                    shortest = Math.min(shortest, path.queue.length);
                }
            } else {
                dfs();
            }
            path.back();
        }
    };
    dfs();
    return { solvable: shortest !== Infinity, shortest };
}

function seededRandom(seed) {
    let state = seed >>> 0 || 1;
    return () => {
        state ^= state << 13;
        state >>>= 0;
        state ^= state >>> 17;
        state ^= state << 5;
        state >>>= 0;
        return state / 4294967296;
    };
}

// 随机小题（含书院/红专理实/教学楼/路名/阻断边），供穷举交叉检验
function randomPuzzle(w, h, rng) {
    const sign = blankSign(w, h);
    const blockedEdges = [];
    for (let i = 0; i < w; i++) {
        for (let j = 0; j < h; j++) {
            const roll = rng();
            if (roll < 0.25) {
                sign[i][j][2] = [7 + Math.floor(rng() * 4), 0];
            } else if (roll < 0.4) {
                sign[i][j][2] = [11 + Math.floor(rng() * 2), Math.floor(rng() * 2)];
            } else if (roll < 0.47) {
                sign[i][j][2] = [13, Math.floor(rng() * 5)];
            }
            if (rng() < 0.12) {
                sign[i][j][0] = [1, 0];
            }
            if (rng() < 0.12) {
                sign[i][j][1] = [1, 0];
            }
            if (rng() < 0.05) {
                blockedEdges.push([i, j, Math.floor(rng() * 2)]);
            }
        }
    }
    return { size: [w, h], sign, palette: [], blockedEdges };
}

test('求解器能解出网站生成的题，且解通过判题器', async () => {
    const random = Math.random;
    try {
        for (const [size, level] of [[[3, 3], 20], [[6, 6], 50], [[9, 9], 80]]) {
            Math.random = seededRandom(90210 + level);
            const puzzle = generatePuzzle(size, level);
            const result = await solvePuzzle(puzzle, { maxNodes: 2_000_000 });
            assert.equal(result.status, 'solved', `${size}: ${result.nodes} nodes`);
            assertValidSolution(puzzle, result.moves);
        }
    } finally { Math.random = random; }
});

test('小棋盘穷举交叉检验：可解性与独立判题一致', async () => {
    const rng = seededRandom(20260907);
    let solvable = 0;
    let unsolvable = 0;
    for (let i = 0; i < 120; i++) {
        const w = 1 + Math.floor(rng() * 3);
        const h = 1 + Math.floor(rng() * 3);
        const puzzle = randomPuzzle(w, h, rng);
        const expected = bruteForce(puzzle);
        const solved = await solvePuzzle(puzzle);
        const rated = await ratePuzzle(puzzle);
        if (expected.solvable) {
            solvable++;
            assert.equal(solved.status, 'solved', `#${i} ${w}x${h} should be solvable`);
            assertValidSolution(puzzle, solved.moves);
            assert.equal(rated.status, 'solved');
            assertValidSolution(puzzle, rated.moves);
            assert.ok(rated.moves.length >= expected.shortest);
            assert.equal(rated.samples, 7);
            assert.equal(rated.solvedSamples, 7);
            assert.ok(rated.difficulty >= 0);
        } else {
            unsolvable++;
            assert.equal(solved.status, 'unsolvable', `#${i} ${w}x${h} should be unsolvable`);
            assert.equal(rated.status, 'unsolvable');
        }
    }
    // 样本要两边都覆盖到，否则检验没有意义
    assert.ok(solvable > 10 && unsolvable > 10, `solvable=${solvable} unsolvable=${unsolvable}`);
});

test('落单的红 / 阻断边上的路名 / 相邻异色被阻断 → 无解', async () => {
    const lone = { size: [3, 3], sign: blankSign(3, 3), palette: [], blockedEdges: [] };
    lone.sign[1][1][2] = [11, 0];
    assert.equal((await solvePuzzle(lone)).status, 'unsolvable');
    assert.equal((await solvePuzzle(lone)).nodes, 0);   // 静态失衡：build 即判无解，不进入搜索

    const roadOnBlocked = { size: [3, 3], sign: blankSign(3, 3), palette: [], blockedEdges: [[1, 1, 0]] };
    roadOnBlocked.sign[1][1][0] = [1, 0];
    assert.equal((await solvePuzzle(roadOnBlocked)).status, 'unsolvable');

    const gluedColors = { size: [3, 3], sign: blankSign(3, 3), palette: [], blockedEdges: [[1, 1, 1]] };
    gluedColors.sign[0][1][2] = [7, 0];
    gluedColors.sign[1][1][2] = [8, 0];
    assert.equal((await solvePuzzle(gluedColors)).status, 'unsolvable');
});

test('静态判定：红专失衡 / 强制边分叉 0 节点判无解；同楼相邻必须切开', async () => {
    // 红专失衡：只有红没有专（与 C++ 原版 lone_red_4x4 同构）
    const lone = { size: [4, 4], sign: blankSign(4, 4), palette: [], blockedEdges: [] };
    lone.sign[2][2][2] = [11, 0];
    assert.equal((await solvePuzzle(lone)).status, 'unsolvable');
    assert.equal((await solvePuzzle(lone)).nodes, 0);

    // 强制边分叉：四条黑路汇聚于内部格点 (1,1)，简单弧最多用掉两条相邻边
    const fork = { size: [3, 3], sign: blankSign(3, 3), palette: [], blockedEdges: [] };
    fork.sign[1][0][1][0] = 1;   // 竖边 (1,0)-(1,1)
    fork.sign[1][1][1][0] = 1;   // 竖边 (1,1)-(1,2)
    fork.sign[0][1][0][0] = 1;   // 横边 (0,1)-(1,1)
    fork.sign[1][1][0][0] = 1;   // 横边 (1,1)-(2,1)
    assert.equal((await solvePuzzle(fork)).status, 'unsolvable');
    assert.equal((await solvePuzzle(fork)).nodes, 0);

    // 同楼标记相邻必须切开（方向回归，评审 #4 指出）：两格五教上下相邻 → 必须能解出
    const sameBld = { size: [3, 2], sign: blankSign(3, 2), palette: [], blockedEdges: [] };
    sameBld.sign[0][0][2] = [13, 4];
    sameBld.sign[0][1][2] = [13, 4];
    const sameResult = await solvePuzzle(sameBld);
    assert.equal(sameResult.status, 'solved');
    assertValidSolution(sameBld, sameResult.moves);

    // 同楼三格成行 + 公共边黑路名：切开三列后各列一条三格直线、各含一枚五教 → 可解
    const bld = { size: [3, 3], sign: blankSign(3, 3), palette: [], blockedEdges: [] };
    bld.sign[0][1][2] = [13, 4];
    bld.sign[1][1][2] = [13, 4];
    bld.sign[2][1][2] = [13, 4];
    bld.sign[1][1][1][0] = 1;    // 五教相邻格的公共竖边上有黑路
    const bldResult = await solvePuzzle(bld);
    assert.equal(bldResult.status, 'solved');
    assertValidSolution(bld, bldResult.moves);
});

test('自定义色按实际颜色参与书院判定', async () => {
    // 两个自定义色项：一个与书院橙同色，一个是新颜色
    const palette = [
        { color: CELL_COLORS[0].toUpperCase(), chars: ['甲'] },
        { color: '#101010', chars: ['乙'] },
    ];
    const sameColor = { size: [2, 1], sign: blankSign(2, 1), palette, blockedEdges: [] };
    sameColor.sign[0][0][2] = [7, 0];
    sameColor.sign[1][0][2] = [CUSTOM_TYPE_BASE, 0];
    // 2×1 只有一条路走到出口，两格必然同区：同色应可解
    const sameResult = await solvePuzzle(sameColor);
    assert.equal(sameResult.status, 'solved');
    assertValidSolution(sameColor, sameResult.moves);

    const differentColor = { size: [2, 1], sign: blankSign(2, 1), palette, blockedEdges: [] };
    differentColor.sign[0][0][2] = [7, 0];
    differentColor.sign[1][0][2] = [CUSTOM_TYPE_BASE + 1, 0];
    assert.equal((await solvePuzzle(differentColor)).status, 'solved');
    assertValidSolution(differentColor, (await solvePuzzle(differentColor)).moves);
});

test('教学楼题：区域形状必须吻合', async () => {
    // 2×2 棋盘，左上格标四教（方 2×2）：整盘一区才吻合，唯一解是绕外圈
    const square = { size: [2, 2], sign: blankSign(2, 2), palette: [], blockedEdges: [] };
    square.sign[0][0][2] = [13, 3];
    const result = await solvePuzzle(square);
    assert.equal(result.status, 'solved');
    assertValidSolution(square, result.moves);

    // 五教（直线 3 格）放进 2×2 不可能
    const line = { size: [2, 2], sign: blankSign(2, 2), palette: [], blockedEdges: [] };
    line.sign[0][0][2] = [13, 4];
    assert.equal((await solvePuzzle(line)).status, 'unsolvable');
});

test('节点预算与时间预算会以 budget 状态返回', async () => {
    const puzzle = { size: [6, 6], sign: blankSign(6, 6) };
    const tight = await solvePuzzle(puzzle, { maxNodes: 1 });
    assert.equal(tight.status, 'budget');
    assert.ok(tight.nodes <= 2);
    const timed = await solvePuzzle(puzzle, { timeBudgetMs: 0 });
    assert.equal(timed.status, 'budget');
    assert.equal(timed.nodes, 0);
    const censored = await ratePuzzle(puzzle, { maxNodes: 1 });
    assert.equal(censored.status, 'budget');
    assert.equal(censored.difficultyIsBound, true);
    assert.equal(censored.solvedSamples, 0);
    assert.equal(censored.moves, null);
    // 预算中断后求解器状态必须干净，可以直接复用同一题再解
    const again = await solvePuzzle(puzzle, { maxNodes: 5_000_000 });
    assert.equal(again.status, 'solved');
});

test('analyzePuzzle 给出合法解与随机采样难度分', async () => {
    const puzzle = { size: [6, 6], sign: blankSign(6, 6) };
    const result = await analyzePuzzle(puzzle, { timeBudgetMs: 4000 });
    assert.equal(result.status, 'solved');
    assertValidSolution(puzzle, result.moves);
    assert.ok(typeof result.difficulty === 'number');
    assert.equal(result.shortest, false);
    assert.deepEqual(await ratePuzzle(puzzle), await ratePuzzle(puzzle));
    assert.ok(['入门', '简单', '中等', '困难', '极难'].includes(difficultyLabel(result.difficulty)));
    assert.equal(difficultyLabel(null), '未知');
    assert.equal(difficultyLabel(5.2), '极难');
    assert.equal(difficultyLabel(1.5), '入门');
});

test('默认搜索跨切片续搜，累计预算不重置', async () => {
    const compressed = readFileSync(new URL('../scripts/fixtures/website-solver-60.json.gz', import.meta.url));
    const { w, h, sign, palette, blockedEdges } = JSON.parse(gunzipSync(compressed)).find(p => p.seed === 90510);
    const puzzle = { size: [w, h], sign, palette, blockedEdges };
    const tight = await solvePuzzle(puzzle, { maxNodes: 3000 });
    assert.deepEqual([tight.status, tight.nodes, tight.slices], ['budget', 3000, 2]);
    const solved = await solvePuzzle(puzzle, { maxNodes: 20_000 });
    assert.equal(solved.status, 'solved');
    assert.ok(solved.slices > 2);
    assertValidSolution(puzzle, solved.moves);
});

test('旧记录可保留外框占位阻断边，出口语义不变', async () => {
    const puzzle = { size: [2, 2], sign: blankSign(2, 2), blockedEdges: [[2, 2, 0], [0, 2, 1]] };
    const result = await solvePuzzle(puzzle);
    assert.equal(result.status, 'solved');
    assertValidSolution(puzzle, result.moves);
});

test('无 WebAssembly 时仍可求解和采样评级', async () => {
    const wasm = globalThis.WebAssembly;
    try {
        globalThis.WebAssembly = undefined;
        const fallback = await import('../src/core/solver.js?fallback-test');
        const puzzle = { size: [3, 3], sign: blankSign(3, 3) };
        assertValidSolution(puzzle, (await fallback.solvePuzzle(puzzle)).moves);
        const rating = await fallback.ratePuzzle(puzzle);
        assert.equal(rating.status, 'solved');
        assert.equal(rating.solvedSamples, 7);
    } finally { globalThis.WebAssembly = wasm; }
});
