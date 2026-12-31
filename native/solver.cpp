// Browser port of TheUSTCer-solver 6f02ac6 (MIT; see native/LICENSE).
//
// ======================= 坐标与编码 =========================================
// 与原项目 src/core/path.js、validator.js、puzzle-io.js 保持一致：
//   格 (x,y)：x∈[0,w)，y∈[0,h)，格下标 C = x*h + y
//   格点 V = x*(h+1) + y，x∈[0,w]，y∈[0,h]
//   边   E = 2*V + axis：axis=0 横边 (x,y)-(x+1,y)；axis=1 竖边 (x,y)-(x,y+1)
//        （即黑路名/封锁边 [x,y,axis] 的同一编码：E = ((x*(h+1)+y)<<1)|axis）
//   方向 d：0 右 / 1 下 / 2 左 / 3 上
//
// 路径：从格点 (0,0) 出发，每次沿一条非封锁边走到未占用格点（不自交），
// 最终必须到达出口角 (w,h)，再向右跨出棋盘到伪节点 (w+1,h)（最后一步 0）。
// 路径经过的边即"墙"，把棋盘切成若干连通区域；判题只看这些区域。
//
// ======================= 剪枝体系与触发时机 ==============================
// 全部剪枝只删除"必然无解"的分支，因此 DFS/BFS 保持完备：有解必能找到，
// 剪枝只影响快慢。分四层：
// 0) 静态判定（build 一次，O(格+边)）：红专/理实全局数量失衡、强制边图
//    分叉（起点/出口角外挂 ≥3 条强制边、起终点挂 ≥2 条）或成环、强制边与
//    "必合并格对"冲突 ⇒ 题面必无解，建图即返回。必合并格对（全局唯一的一对
//    红-专/理-实）的公共边记入 mustMerge[]：搜索中沿它画墙一步即死（见 3')）；
//    相邻两格同楼标记则相反——必须切开（并入强制边，见 1)）。
// 1) 强制边（每步都检查，开销 O(度)）：
//    黑路名边 ∪ "必须切开的边"（相邻两格书院异色、或同为红/专/理/实中同一
//    标记）都必须被路径覆盖。格点一旦占用便不可重访，因此：
//    · 端点处挂着未覆盖强制边 ⇒ 下一步必须沿它走；
//    · 该边另一端已被占用 ⇒ 永远无法覆盖 ⇒ 死；
//    · 同时挂两条不同的强制边 ⇒ 无法两全 ⇒ 死。
// 1b) 度数传播（默认开启）：起终点度数为 1，普通点为 0 或 2。建图时先把
//     必走/禁走推到稳定；搜索走步后在剩余图上只处理受影响的点。推导不画墙，
//     DFS 按日志回滚，BFS 把剩余图跟随状态保存。
// 2) 出口可达（每步做一次廉价 BFS）：出口角 (w,h) 不在端点可达区内即死；
//    可达集同时是第 2b、3 条的输入。
// 2b) 强制边全局必达（剪枝 1 的全局化）：未覆盖强制边必须被走到，而走到它
//    至少要有一个端点在可达集内（可达集单调收缩）。用洪泛规模做"级联门控"：
//    本步规模恰好少 1 = 无口袋合拢，任何端点可达性都没变，免扫描；少 ≥2 才
//    扫一次 O(强制边数) 的全表（见 reqStranded / explore）。
//    动态度数模式则直接沿剩余图洪泛，在同一趟中检查所有剩余必走边。
//    SSE2 且 <=256 个格点时用位集洪泛，表示不同、可达集相同。
// 2c) 潜在区域配对：定期把实际墙和必走边都当作隔断，每个连通块的
//     红/专、理/实数量必须分别平衡；该判据不提前画墙。
// 3) 封闭区域检测（只在"端点从矩形内部到达矩形边界"时触发）：
//    自避路径是一条从边界点 (0,0) 出发的简单弧。一段简单弧不可能在内部
//    围出闭合环路：唯一能与弧合成闭合环路的另一段，只能是矩形边界本身。
//    因此 **当且仅当** 端点从内部某格点走到矩形边界格点的那一刻，墙 + 边界
//    恰好围出一个新的封闭区域（此前任何时刻都不可能出现新封闭区域）。
//    该区域一旦围出便已定型（内部不会再被切开），立即验证规则，违规即整支
//    剪掉；其它时刻无需做区域检测。到达出口角后不再有封闭事件，所以最后
//    只需验证**最终围出的那个区域**（其余封闭区域都在各自封闭时刻验证过、
//    且封闭区域永不改变）。
//    区域的"定型"判据：区域内任意内部格边（两侧格子都在区域内）已
//    不可能被画出 —— 即不存在一条内部格边，其一个端点在"端点可达的未占用
//    格点集 ∪ {端点}"内、另一端未占用、且非封锁边。
// 3') 必合并格对墙检查（在 applyMove 里，O(1)）：切开 mustMerge[] 两侧格
//    的墙一步都画不得 ⇒ 整步撤销返回死。
// （另见 259 行起"融合剪枝（glue）"注释：离开的格点上未画边两侧焊死，
//   同区必违规组合提前判死；建图时把封锁边两侧先焊上。）
//
// 启发顺序：右(0) 下(1) 左(2) 上(3)。
//
// 教学楼形状与组合拼形数据移植自 buildings.js（掩码 → 全朝向 → 组合）。

#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <limits>
#include <new>
#include <map>
#include <set>
#include "learned_order_weights.h"
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

// Compile-time switches for bench/reach_region_ab.py.
#ifndef USTCER_RESIDUAL_REACH
#define USTCER_RESIDUAL_REACH 1
#endif
#ifndef USTCER_BIT_REACH
#define USTCER_BIT_REACH 1
#endif
#ifndef USTCER_REGION_PAIRS
#define USTCER_REGION_PAIRS 1
#endif
#ifndef USTCER_BRIDGES
#define USTCER_BRIDGES 0  // 1: bridges; 2: also test articulation pockets
#endif
#ifndef USTCER_DEGREE_GLUE
#define USTCER_DEGREE_GLUE 2  // 1: DFS only; 2: also in BFS
#endif
#ifndef USTCER_GLUE_COMPONENTS
#define USTCER_GLUE_COMPONENTS 1
#endif
#ifndef USTCER_CHAIN_PROBE
#define USTCER_CHAIN_PROBE 1
#endif
#ifndef USTCER_DIAGONAL
#define USTCER_DIAGONAL 1
#endif
#ifndef USTCER_SEARCH_ORDER
#define USTCER_SEARCH_ORDER 0  // 1: mandatory chains; 2: few continuations; 3: learned
#endif

typedef int32_t i32;
typedef int64_t i64;
typedef uint8_t u8;
typedef uint32_t u32;
enum DegreeMode : i32 { DEGREE_OFF = 0, DEGREE_STATIC = 1, DEGREE_DYNAMIC = 2 };
// Return true if the four output scores should be used; higher is better.
using DirectionPolicy = i32 (*)(const u8*, i32, i32, float*);

#ifdef _WIN32
#define DLLEXPORT extern "C" __declspec(dllexport)
#else
#define DLLEXPORT extern "C"
#endif

// ---------------------------------------------------------------------------
// 教学楼形状：掩码 → 全部朝向（4 旋转 × 2 镜像，去重），以及多栋楼的组合拼形
// ---------------------------------------------------------------------------
struct Pt { int x, y; };
static bool operator<(const Pt& a, const Pt& b) { return a.x != b.x ? a.x < b.x : a.y < b.y; }
static bool operator==(const Pt& a, const Pt& b) { return a.x == b.x && a.y == b.y; }

struct BuildingShapes {
    static const std::vector<std::vector<std::string>> MASKS;
    // 每栋楼的格数（一教5 二教4 三教4 四教4 五教3），形状匹配前的廉价预检用
    static const int CELL_COUNT[5];
    static int cellCountOf(int bi) { return CELL_COUNT[bi]; }

    // 掩码 → 格子坐标集合（'x' 为楼体）
    static std::vector<Pt> cellsOfMask(const std::vector<std::string>& mask) {
        std::vector<Pt> c;
        for (size_t r = 0; r < mask.size(); r++)
            for (size_t col = 0; col < mask[r].size(); col++)
                if (mask[r][col] == 'x') c.push_back({(int)col, (int)r});
        return c;
    }

    // 平移至原点并排序，得到"形状键"（判形时比较键即可，与旋转/镜像无关）
    static std::vector<Pt> normalize(std::vector<Pt> c) {
        int mx = c[0].x, my = c[0].y;
        for (auto& p : c) { mx = std::min(mx, p.x); my = std::min(my, p.y); }
        for (auto& p : c) { p.x -= mx; p.y -= my; }
        std::sort(c.begin(), c.end());
        return c;
    }

    static std::string keyOf(const std::vector<Pt>& c) {
        std::string s;
        for (auto& p : c) { s += (char)('a' + p.x); s += (char)('a' + p.y); s += ';'; }
        return s;
    }

    // 一栋楼的全部朝向（与 buildings.js orientationsOf 同构：4 旋转 × 2 镜像）
    static std::vector<std::vector<Pt>> orientationsOf(int bi) {
        std::vector<Pt> cells = cellsOfMask(MASKS[bi]);
        std::vector<std::vector<Pt>> out;
        std::set<std::string> seen;
        for (int mir = 0; mir < 2; mir++) {
            for (int rot = 0; rot < 4; rot++) {
                std::vector<Pt> n = normalize(cells);
                if (seen.insert(keyOf(n)).second) out.push_back(n);
                for (auto& p : cells) { int t = p.x; p.x = -p.y; p.y = t; }  // 旋转 90°
            }
            for (auto& p : cells) p.x = -p.x;                                // 镜像
        }
        return out;
    }

    static bool connected(const std::vector<Pt>& cells) {
        std::set<i64> set;
        for (auto& p : cells) set.insert((i64)p.x << 32 | (p.y & 0xffffffffLL));
        std::vector<Pt> st(1, cells[0]);
        std::set<i64> vis;
        vis.insert((i64)cells[0].x << 32 | (cells[0].y & 0xffffffffLL));
        const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        while (!st.empty()) {
            Pt p = st.back(); st.pop_back();
            for (int d = 0; d < 4; d++) {
                i64 k = (i64)(p.x + dx[d]) << 32 | ((p.y + dy[d]) & 0xffffffffLL);
                if (set.count(k) && !vis.count(k)) {
                    vis.insert(k);
                    st.push_back({p.x + dx[d], p.y + dy[d]});
                }
            }
        }
        return vis.size() == cells.size();
    }

    // 多栋（互不相同）楼的组合拼形：返回全部"归一化形状键"。
    // 口径与 buildings.js comboShapes 一致：区域必须恰为某种连通、不重叠的拼合。
    static std::vector<std::vector<Pt>> combosOf(std::vector<int> idxs) {
        if (idxs.size() == 1) return orientationsOf(idxs[0]);
        std::vector<std::vector<Pt>> parts = orientationsOf(idxs[0]);
        for (size_t k = 1; k < idxs.size(); k++) {
            std::vector<std::vector<Pt>> next;
            std::set<std::string> seen;
            auto oris = orientationsOf(idxs[k]);
            for (auto& p : parts) {
                int maxX = 0, maxY = 0;
                std::set<i64> pset;                     // p 的坐标集只与 p 有关，提前建好
                for (auto& q : p) {
                    maxX = std::max(maxX, q.x);
                    maxY = std::max(maxY, q.y);
                    pset.insert((i64)q.x << 32 | (q.y & 0xffffffffLL));
                }
                for (auto& o : oris) {
                    for (int dx = -(maxX + 6); dx <= maxX + 6; dx++) {
                        for (int dy = -(maxY + 6); dy <= maxY + 6; dy++) {
                            // 预筛：与已有拼形不重叠、且至少一个格相邻（不筛也可，只省时间）
                            bool touch = false, overlap = false;
                            for (auto& s : o) {
                                Pt t{s.x + dx, s.y + dy};
                                i64 k = (i64)t.x << 32 | (t.y & 0xffffffffLL);
                                if (pset.count(k)) { overlap = true; break; }
                                const int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
                                for (int d = 0; d < 4 && !touch; d++) {
                                    i64 nk = (i64)(t.x + dx4[d]) << 32 |
                                             ((t.y + dy4[d]) & 0xffffffffLL);
                                    if (pset.count(nk)) touch = true;
                                }
                            }
                            if (overlap || !touch) continue;
                            std::vector<Pt> u = p;
                            for (auto& s : o) u.push_back({s.x + dx, s.y + dy});
                            if (!connected(u)) continue;
                            std::vector<Pt> n = normalize(u);
                            if (seen.insert(keyOf(n)).second) next.push_back(n);
                        }
                    }
                }
            }
            parts.swap(next);
        }
        return parts;
    }
};

const std::vector<std::vector<std::string>> BuildingShapes::MASKS = {
    {"xox", "xxx"},   // 一教 凹（5 格）
    {"oxo", "xxx"},   // 二教 凸（4 格）
    {"oxx", "xxo"},   // 三教 Z（4 格）
    {"xx",  "xx"},    // 四教 方（4 格）
    {"xxx"},          // 五教 线（3 格）
};

// 与 MASKS 的顺序一一对应
const int BuildingShapes::CELL_COUNT[5] = {5, 4, 4, 4, 3};

// ---------------------------------------------------------------------------
// 求解器
// ---------------------------------------------------------------------------
class Solver {
public:
    int w, h, W, nv, nc;              // 宽、高、格点行距 W=h+1、格点数 (w+1)(h+1)、格数 w*h

    // ---- 静态题面（求解中只读） ----
    std::vector<i32> cellColors; // 0 = no color; normalized by the website.
    std::vector<u8> ct, cs;           // 格子内容 type/sub（下标 C=x*h+y）
    std::vector<u8> blocked;          // 封锁边标记（下标 E；路径永远不能走）
    struct Req {                      // 一条"强制边"（必须被路径覆盖的边）
        int edge;                     //   边编号 E
        int va, vb;                   //   两个端点的格点编号
        int ca, cb;                   //   两侧格子的编号（边界处一侧可能为 -1）
    };
    std::vector<Req> req;             // 强制边表
    std::vector<int> reqByEdge;       // E → 强制边下标，-1 表示不是强制边
    std::vector<std::vector<int>> reqAtV;  // 每个格点上挂着的强制边下标
    std::vector<u8> cov;              // 强制边是否已覆盖（已被路径走过）
    int uncovered = 0;                // 未覆盖的强制边条数（终验要求归零）
    std::vector<u8> mustMerge;        // 边编号→1：两侧格"必须同区"（静态：仅全局唯一的
                                      // 一对红-专/理-实），沿它画墙即死
    std::map<std::string, std::vector<std::vector<Pt>>> comboMemo;  // 组合形状缓存
    std::map<int, std::vector<std::vector<Pt>>> oriMemo;            // 单楼朝向缓存（Python 侧有 _ORIENT_CACHE）

    // 一栋楼的全部朝向，首次用时生成并缓存（组合楼拼形仍走 comboMemo）
    const std::vector<std::vector<Pt>>& singleOrientations(int bi) {
        auto it = oriMemo.find(bi);
        if (it == oriMemo.end())
            it = oriMemo.emplace(bi, BuildingShapes::orientationsOf(bi)).first;
        return it->second;
    }

    // ---- 邻接查表：把热路径（tryMove/bfsReach）里的坐标换算换成查表 ----
    std::vector<int> xOf, yOf;        // 格点编号 → (x,y)
    std::vector<int> nxtV, nxtE;      // [v*4+d]：v 沿方向 d 的目标格点（-1 越界）与边编号

    DegreeMode degreeMode = DEGREE_DYNAMIC;
    // 每点一字节：低四位是可用剩余边，高四位是必走剩余边。
    std::vector<u8> degreeMask, degreePending;
    std::vector<int> degreeQueue;
    struct DegreeChange { int v; u8 oldMask; };
    std::vector<DegreeChange> degreeLog;
    int degreeRequired = 0; // 每条剩余必走边只计一次
    std::vector<u32> probeSeen;  // Deduplicate the two directions of an undirected edge.
    u32 probeStamp = 0;
    // For diagonal separation, bit p encodes an allowed pair of path edges (direction mask p).
    std::vector<uint16_t> diagonalPairs;
    std::vector<int> diagonalVertices;

    // ---- 动态搜索状态（随步进/回溯增减） ----
    std::vector<u8> occ;              // 格点占用表：路径经过即 1（路径标记）
    std::vector<u8> wall;             // 墙表：路径经过的边即 1（格子的切分线）
    std::vector<i32> seal;            // ★ 封闭掩码表（与格数同尺寸，一格一值）：
                                      //   0 = 尚未封闭；1 = 已属于通过验证的封闭区域
                                      //   （该区域已定型并通过全部规则验证，永不改变）。
    struct SealLog { int depth; std::vector<int> cells; };
    std::vector<SealLog> sealLog;     // 密封日志：搜索回溯（撤销墙）时必须同步撤销密封，
                                      // 否则残留的"已密封"标记会让后续分支漏检规则
    std::vector<u8> moves;            // 当前路径方向栈
    std::vector<u8> solution;         // 找到的解（含最后一步出口 0）

    // ---- 检测过程的临时缓冲（自增戳，免清零；不含业务语义） ----
    std::vector<i64> cellVis;         // 本轮 flood 是否访问过（== passStamp）
    i64 passStamp = 0;                // 每次全盘检测 +1
    std::vector<i64> compMark;        // 格子属于本次检测中第几个分量（== compSeq）
    i64 compSeq = 0;                  // 分量编号（持续递增即可，无需清零）
    std::vector<int> compCells;       // 当前分量的格子集合（floodFrom 的收集结果）
    std::vector<int> bfsQ;            // BFS/洪水共用队列（复用避免分配）
    std::vector<i64> vertVis;         // 格点 BFS 访问戳（== vertStamp ⇔ 可达）
    i64 vertStamp = 0;
    int headId = 0;                   // 当前路径端点的格点编号
    int reachSize = 0;
#if USTCER_REGION_PAIRS
    std::vector<int> pairCells, pairQueue;
    std::vector<i64> pairSeen;
    std::vector<int> cellNeighbors, cellEdges;
    i64 pairStamp = 0;
#endif
#if USTCER_BIT_REACH && defined(__SSE2__)
    uint64_t bitSeen[4]{}, bitDirections[4][4]{};
    bool bitReady = false;
#endif

    i64 nodes = 0;                    // 统计：已搜索的 DFS 节点数
    i64 nodeBudget = 0;               // >0 时超预算即放弃（防止难棋无限挂起）
    bool budgetHit = false;
    using Clock = std::chrono::steady_clock;
    Clock::time_point deadline = Clock::time_point::max();
    bool timedOut = false;
    // Base-4 prefix trie flattened into an array; no hash collisions. Index 0 is root.
    static constexpr int deadPrefixSlots = (262144 - 1) / 3;  // depths 0..8
    std::vector<u8> deadPrefixes;
    // A leading sentinel encodes depth. Store full keys so collisions only evict, never prune.
    static constexpr size_t deepSlots = 1u << 15;
    std::vector<uint64_t> deepDead;
    i64 deadPrefixHits = 0;
    // Child slots: 0 unseen, -1 exhausted, >0 open node.
    std::vector<std::array<int, 4>> searchTree;
    i64 sliceLimit = 0, treeReplays = 0;
    bool sliceHit = false;
    bool productionTree = false;
    i64 sliceStart = 0, slices = 0;
    u32 sliceSeed = 1;
    void startTreeSlice() {
        sliceStart = nodes;
        randSeed = sliceSeed ? sliceSeed : 1;
        sliceSeed += 0x9e3779b9u;
        ++slices;
    }
    int freeTreeNode = 0;
    int addTreeNode() {
        if (freeTreeNode) {
            const int index = freeTreeNode;
            freeTreeNode = searchTree[index][0];
            searchTree[index] = {};
            return index;
        }
        if (searchTree.size() >= (size_t)std::numeric_limits<int>::max()) throw std::bad_alloc();
        const int index = (int)searchTree.size();
        searchTree.push_back({});
        return index;
    }
    void exhaustTreeBranch(int parent, int d) {
        int& child = searchTree[parent][d];
        if (productionTree && child > 0) {
            // Descendants have already been released by depth-first unwinding.
            searchTree[child][0] = freeTreeNode;
            freeTreeNode = child;
        }
        child = -1;
    }
    struct TreeBranch {
        Solver& solver;
        int parent, d;
        ~TreeBranch() {
            if (parent >= 0 && !solver.sliceHit && !solver.timedOut && !solver.budgetHit)
                solver.exhaustTreeBranch(parent, d);
        }
    };
    struct CacheDead {
        u8* slot;
        uint64_t* deepSlot;
        uint64_t key;
        const Solver& solver;
        void keepLive() { slot = nullptr; deepSlot = nullptr; }
        ~CacheDead() {
            if ((slot || deepSlot) && !solver.timedOut && !solver.budgetHit && !solver.sliceHit) {
                if (slot) *slot = 1;
                if (deepSlot) *deepSlot = key;
            }
        }
    };
    int searchOrder = USTCER_SEARCH_ORDER;
    DirectionPolicy directionPolicy = nullptr;
    int policyCallsLeft = 0;
    const u8* tracePath = nullptr;
    int traceLength = 0;
    u8* traceRows = nullptr;                  // mask, fixed, chains, few, learned
    const u8* labelPrefix = nullptr;
    int labelDepth = -1, labelBudget = 0;
    i32* labelStatus = nullptr;               // -2 excluded, -3 unknown, 0 dead, 1 solved
    u8* labelWitness = nullptr;
    i32* labelLength = nullptr;
    bool labelReady = false;
    u32 randSeed = 0;                 // 实验钩子：非 0 时每节点用 xorshift 打乱方向顺序
                                      // （默认 0 = 固定顺序，行为与未开钩子完全一致）

    // ---- 融合剪枝（glue）----
    // 自避路径离开某格点 v 后，v 上未画出的内部边永远无法再画（路径不能重访
    // 顶点），于是这些边两侧的格子被永久"焊"进同一终态区域；封锁边同样永远
    // 画不成（也不切开区域），从建图起就焊死。焊死组的内容摘要一旦出现"同区
    // 必违规"的组合（两种书院色、同一红/专/理/实标记出现两次、同一栋楼的
    // 标记格出现两次），该分支必死——比区域封闭/终验更早剪。
    // 注意：13 号教学楼格只是"区域形状标记"，允许与空格/色格/红专格同区
    // （区域格数恰好等于楼格数且形状吻合即可），因此它只参与"同楼重复"判据。
    bool glueOn = true;
    std::vector<i32> glPar;           // 并查集父亲（-1=根）
    std::vector<i32> glSize;          // 根的大小（union by size）
    std::vector<int> glNext, glTail, glDirty;
    std::vector<std::array<int, 4>> glCellEdges;
    struct GlueAgg { int color; u8 markCnt[4]; u8 bldMask; };
    std::vector<GlueAgg> glAgg;       // 内容摘要，仅根上有效
    struct GlueLog { int mvIdx, child, root, oldPar, oldSize, oldTail; GlueAgg oldAggRoot; };
    std::vector<GlueLog> glueLog;     // 回滚日志（与 sealLog 相同的深度策略）

    Solver(int w_, int h_, const u8* ct_, const u8* cs_, const i32* colors)
        : w(w_), h(h_), W(h_ + 1), nv((w_ + 1) * (h_ + 1)), nc(w_ * h_) {
        cellColors.assign(colors, colors + nc);
        ct.assign(ct_, ct_ + nc);
        cs.assign(cs_, cs_ + nc);
        reqByEdge.assign(2 * nv, -1);
        blocked.assign(2 * nv, 0);
        occ.assign(nv, 0);
        wall.assign(2 * nv, 0);
        seal.assign(nc, 0);
        cellVis.assign(nc, 0);
        compMark.assign(nc, 0);
        vertVis.assign(nv, 0);
        xOf.assign(nv, 0);
        yOf.assign(nv, 0);
        nxtV.assign(4 * nv, -1);
        nxtE.assign(4 * nv, 0);
        for (int v = 0; v < nv; v++) {
            int x = v / W, y = v % W;
            xOf[v] = x;
            yOf[v] = y;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX[d], ny = y + DY[d];
                if (nx < 0 || nx > w || ny < 0 || ny > h) continue;
                nxtV[v * 4 + d] = nx * W + ny;
                // 边编号沿用 tryMove 的"左/上端点 + 轴向"口径
                int e = (d == 0) ? (x * W + y) * 2
                      : (d == 1) ? (x * W + y) * 2 + 1
                      : (d == 2) ? (nx * W + y) * 2
                      : (x * W + ny) * 2 + 1;
                nxtE[v * 4 + d] = e;
            }
        }
    }

    // ---- 小工具：编号换算 ----
    static int vid(int x, int y, int h) { return x * (h + 1) + y; }
    static int eid(int x, int y, int axis, int h) { return (x * (h + 1) + y) * 2 + axis; }
    static bool onFrame(int x, int y, int w, int h) {
        return x == 0 || x == w || y == 0 || y == h;   // 格点落在矩形边界上
    }
    int cellId(int x, int y) const { return x * h + y; }

    // 由边编号 E 反解：两个端点 (va,vb) 与两侧格子 (ca,cb)，-1 表示该侧没有格
    void edgeInfo(int e, int& va, int& vb, int& ca, int& cb) {
        int axis = e & 1, V = e >> 1;
        int x = V / (h + 1), y = V % (h + 1);
        if (axis == 0) {   // 横边 (x,y)-(x+1,y)：上方格 (x,y-1)，下方格 (x,y)
            va = V; vb = V + (h + 1);
            ca = (x < w && y - 1 >= 0) ? (x * h + y - 1) : -1;
            cb = (x < w && y < h) ? (x * h + y) : -1;
        } else {           // 竖边 (x,y)-(x,y+1)：左方格 (x-1,y)，右方格 (x,y)
            va = V; vb = V + 1;
            ca = (x - 1 >= 0 && y < h) ? ((x - 1) * h + y) : -1;
            cb = (x < w && y < h) ? (x * h + y) : -1;
        }
    }

    // 登记一条强制边（同一条边只登记一次：黑路名可能与"必须切边"重合）
    void addReq(int e) {
        if (reqByEdge[e] >= 0) return;
        Req r;
        r.edge = e;
        edgeInfo(e, r.va, r.vb, r.ca, r.cb);
        req.push_back(r);
        reqByEdge[e] = (int)req.size() - 1;
    }

    // =======================================================================
    // 融合剪枝：并查集（union by size、无路径压缩，便于按步回滚）
    // =======================================================================
    int glueFind(int a) {
        while (glPar[a] >= 0) a = glPar[a];
        return a;
    }

    void glueUndo() {
        const auto& g = glueLog.back();
        glPar[g.child] = g.oldPar;
        glSize[g.root] = g.oldSize;
        glAgg[g.root] = g.oldAggRoot;
        if (USTCER_GLUE_COMPONENTS) {
            glTail[g.root] = g.oldTail;
            glNext[g.oldTail] = -1;
        }
        glueLog.pop_back();
    }

    static bool glueIncompatible(const GlueAgg& a, const GlueAgg& b) {
        if ((a.color && b.color && a.color != b.color) || (a.bldMask & b.bldMask)) return true;
        for (int i = 0; i < 4; ++i) if (a.markCnt[i] && b.markCnt[i]) return true;
        return false;
    }

    // 焊合两组；冲突时返回 false 且不做任何修改（调用方负责整步回滚）
    bool glueUnion(int a, int b) {
        int ra = glueFind(a), rb = glueFind(b);
        if (ra == rb) return true;
        if (glSize[ra] < glSize[rb]) std::swap(ra, rb);
        GlueAgg& A = glAgg[ra];
        const GlueAgg& B = glAgg[rb];
        if (glueIncompatible(A, B)) return false;
        GlueAgg n;
        n.color = A.color ? A.color : B.color;
        for (int i = 0; i < 4; i++) n.markCnt[i] = A.markCnt[i] + B.markCnt[i];
        n.bldMask = A.bldMask | B.bldMask;
        glueLog.push_back({(int)moves.size(), rb, ra, glPar[rb], glSize[ra],
                           USTCER_GLUE_COMPONENTS ? glTail[ra] : 0, A});
        if (USTCER_GLUE_COMPONENTS) {
            glNext[glTail[ra]] = rb;
            glTail[ra] = glTail[rb];
        }
        glPar[rb] = ra;
        glSize[ra] += glSize[rb];
        glAgg[ra] = n;
        return true;
    }

    // 由边编号取两侧格子（-1 = 该侧没有格）
    void edgeCells(int e, int& ca, int& cb) const {
        int axis = e & 1, V = e >> 1;
        int x = xOf[V], y = yOf[V];
        if (axis == 0) {
            ca = (x < w && y >= 1) ? x * h + y - 1 : -1;
            cb = (x < w && y < h) ? x * h + y : -1;
        } else {
            ca = (x >= 1 && y < h) ? (x - 1) * h + y : -1;
            cb = (x < w && y < h) ? x * h + y : -1;
        }
    }

    // 格点 v 处所有"已死"的内部边（非墙、非封锁、非刚画的 skipE）两侧焊合
    bool glueFuseAt(int v, int skipE) {
        for (int d = 0; d < 4; d++) {
            int e = nxtE[v * 4 + d];
            if (nxtV[v * 4 + d] < 0 || e == skipE) continue;
            if (wall[e] || blocked[e]) continue;   // 路径边；封锁边在 glueInit 已焊
            int ca, cb;
            edgeCells(e, ca, cb);
            if (ca >= 0 && cb >= 0 && !glueUnion(ca, cb)) return false;
        }
        return true;
    }

    // 建图：单格内容摘要 + 内部封锁边两侧从一开始就焊死
    bool glueInit() {
        glPar.assign(nc, -1);
        glSize.assign(nc, 1);
        glAgg.resize(nc);
        if (USTCER_GLUE_COMPONENTS) {
            glNext.assign(nc, -1);
            glTail.resize(nc);
            if (glCellEdges.empty()) {
                glCellEdges.resize(nc);
                for (int x = 0; x < w; ++x) for (int y = 0; y < h; ++y) {
                    glCellEdges[x * h + y] = {x ? eid(x, y, 1, h) : -1,
                                            x + 1 < w ? eid(x + 1, y, 1, h) : -1,
                                            y ? eid(x, y, 0, h) : -1,
                                            y + 1 < h ? eid(x, y + 1, 0, h) : -1};
                }
            }
        }
        for (int C = 0; C < nc; C++) {
            if (USTCER_GLUE_COMPONENTS) glTail[C] = C;
            GlueAgg g;
            std::memset(&g, 0, sizeof g);
            int t = ct[C], s = cs[C];
            g.color = cellColors[C];
            if (t == 11 || t == 12) g.markCnt[(t - 11) * 2 + s] = 1;
            else if (t == 13 && s >= 0 && s < 5) g.bldMask = (u8)(1 << s);
            glAgg[C] = g;
        }
        for (int e = 0; e < 2 * nv; e++) {
            if (!blocked[e] && !(USTCER_GLUE_COMPONENTS && mustMerge[e])) continue;
            int ca, cb;
            edgeCells(e, ca, cb);
            if (ca >= 0 && cb >= 0 && !glueUnion(ca, cb)) return false;
        }
        return true;
    }

    bool cellsMustSeparate(int a, int b) const {
        const int t = ct[a], u = ct[b];
        if (cellColors[a] && cellColors[b]) return cellColors[a] != cellColors[b];
        return t == u && cs[a] == cs[b] &&
               (((t == 11 || t == 12) && cs[a] <= 1) || (t == 13 && cs[a] < 5));
    }

    void buildDiagonalPairs() {
        diagonalPairs.assign(nv, 0);
        for (int x = 1; x < w; ++x) for (int y = 1; y < h; ++y) {
            bool nwse = cellsMustSeparate((x - 1) * h + y - 1, x * h + y);
            bool nesw = cellsMustSeparate(x * h + y - 1, (x - 1) * h + y);
            if (!nwse && !nesw) continue;
            int v = x * W + y;
            for (unsigned p : {3u, 5u, 6u, 9u, 10u, 12u}) {
                // R,D,L,U = 1,2,4,8. Cut both length-two routes between each pair.
                if (nwse && (!(p & 9) || !(p & 6))) continue;
                if (nesw && (!(p & 3) || !(p & 12))) continue;
                diagonalPairs[v] |= 1u << p;
            }
            diagonalVertices.push_back(v);
        }
    }

    unsigned diagonalAt(int v) const {
        return USTCER_DIAGONAL && !diagonalVertices.empty() ? diagonalPairs[v] : 0;
    }

    unsigned diagonalExits(int v, unsigned pairs) const {
        unsigned entry = 0, exits = 0;
        for (int d = 0; d < 4; ++d)
            if (wall[nxtE[4 * v + d]]) { entry = 1u << d; break; }
        for (; pairs; pairs &= pairs - 1) {
            unsigned p = __builtin_ctz(pairs);
            if (p & entry) exits |= p ^ entry;
        }
        return exits;
    }

    // 只从边状态变化的端点传播。推导出的边状态不等于已画出的墙。
    void degreeEnqueue(int v) {
        if (!degreePending[v]) {
            degreePending[v] = 1;
            degreeQueue.push_back(v);
        }
    }

    template<bool logChanges>
    void degreeSet(int v, int d, bool force) {
        int u = nxtV[v * 4 + d];
        unsigned bit = 1u << d, reverse = 1u << ((d + 2) & 3);
        if constexpr (logChanges) {
            degreeLog.push_back({v, degreeMask[v]});
            degreeLog.push_back({u, degreeMask[u]});
        }
        if (force) {
            degreeMask[v] |= bit << 4;
            degreeMask[u] |= reverse << 4;
            ++degreeRequired;
        } else {
            degreeRequired -= (degreeMask[v] & (bit << 4)) != 0;
            degreeMask[v] &= ~(bit | (bit << 4));
            degreeMask[u] &= ~(reverse | (reverse << 4));
        }
        degreeEnqueue(u);
    }

    template<bool logChanges, bool fuse = false>
    bool degreePropagate(int head) {
        static constexpr u8 count[16] = {0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4};
        const int goal = w * W + h;
        for (size_t i = 0; i < degreeQueue.size(); ++i) {
            int v = degreeQueue[i];
            degreePending[v] = 0;
            unsigned can = degreeMask[v] & 15, need = degreeMask[v] >> 4;
            int cap = (v == head || v == goal) ? 1 : 2;
            unsigned pairs = (!occ[v] || v == head) ? diagonalAt(v) : 0;
            bool used = cap == 1 || need != 0 || pairs != 0;
            unsigned keep = can, require = need;
            if (pairs) {
                keep = 0; require = 15;
                if (v == head) {
                    keep = diagonalExits(v, pairs) & can;
                    if ((need & keep) != need || count[need] > 1) keep = 0;
                    else if (need) keep = need;
                    require = count[keep] == 1 ? keep : need;
                } else {
                    for (; pairs; pairs &= pairs - 1) {
                        unsigned p = __builtin_ctz(pairs);
                        if ((p & can) != p || (p & need) != need) continue;
                        keep |= p; require &= p;
                    }
                }
            }
            if (count[need] > cap || (used && count[keep] < cap)) {
                for (++i; i < degreeQueue.size(); ++i) degreePending[degreeQueue[i]] = 0;
                return false;
            }
            if (count[need] == cap || (!used && count[keep] < cap)) keep = need;
            if (used && count[keep] == cap) require = keep;
            unsigned undecided = (can & ~keep) | (require & ~need);
            while (undecided) {
                int d = __builtin_ctz(undecided);
                undecided &= undecided - 1;
                bool ban = !(keep & (1u << d));
                degreeSet<logChanges>(v, d, !ban);
                if constexpr (fuse && (USTCER_DEGREE_GLUE >= 2 || (USTCER_DEGREE_GLUE && logChanges))) {
                    // Only inferred bans: the edge actually walked is removed elsewhere.
                    if (ban && glueOn && !glueForbiddenEdge(nxtE[v * 4 + d])) {
                        for (++i; i < degreeQueue.size(); ++i) degreePending[degreeQueue[i]] = 0;
                        return false;
                    }
                }
            }
        }
        return true;
    }

    // Only components touched by a new union can gain incompatible borders.
    // Comparing whole summaries makes a border mandatory even if both adjacent cells are blank.
    template<bool logChanges>
    bool glueBorders(size_t from) {
        glDirty.clear();
        for (; from < glueLog.size(); ++from) glDirty.push_back(glueFind(glueLog[from].root));
        std::sort(glDirty.begin(), glDirty.end());
        glDirty.erase(std::unique(glDirty.begin(), glDirty.end()), glDirty.end());
        for (int a : glDirty) {
            const auto& agg = glAgg[a];
            if (!(agg.color || agg.bldMask || agg.markCnt[0] || agg.markCnt[1] || agg.markCnt[2] || agg.markCnt[3]))
                continue;
            for (int c = a; c >= 0; c = glNext[c]) for (int e : glCellEdges[c]) {
                if (e < 0) continue;
                int v = e >> 1, d = e & 1;
                unsigned mask = degreeMask[v];
                if (!(mask & (1u << d)) || (mask & (16u << d)) || wall[e]) continue;
                int ca, cb;
                edgeCells(e, ca, cb);
                int b = glueFind(c == ca ? cb : ca);
                if (a == b || !glueIncompatible(agg, glAgg[b])) continue;
                degreeSet<logChanges>(v, d, true);
                degreeEnqueue(v);
            }
        }
        return !degreeQueue.empty();
    }

    template<bool logChanges>
    bool degreeGlueFixpoint(int head, size_t glueFrom) {
        if (!degreePropagate<logChanges, true>(head)) return false;
        if constexpr (USTCER_GLUE_COMPONENTS && (USTCER_DEGREE_GLUE >= 2 || (USTCER_DEGREE_GLUE && logChanges))) {
            while (glueOn && glueFrom < glueLog.size()) {
                degreeQueue.clear();
                const size_t next = glueLog.size();
                if (!glueBorders<logChanges>(glueFrom)) break;
                if (!degreePropagate<logChanges, true>(head)) return false;
                glueFrom = next;
            }
        }
        return true;
    }

    void recordStaticDegrees() {
        for (int v = 0; v < nv; ++v) for (int d = 0; d < 2; ++d) {
            int k = v * 4 + d, e = nxtE[k];
            if (nxtV[k] < 0) continue;
            if (degreeMask[v] & (16u << d)) addReq(e);
            else if (!(degreeMask[v] & (1u << d)) && !mustMerge[e]) blocked[e] = 1;
        }
    }

    bool degreeStatic() {
        degreeMask.assign(nv, 0);
        degreePending.assign(nv, 0);
        degreeQueue.clear();
        degreeQueue.reserve(nv);
        degreeRequired = (int)req.size();
        for (int v = 0; v < nv; ++v) {
            degreeEnqueue(v);
            for (int d = 0; d < 4; ++d) {
                int k = v * 4 + d, e = nxtE[k];
                if (nxtV[k] < 0 || blocked[e] || mustMerge[e]) continue;
                degreeMask[v] |= (1u << d) | (reqByEdge[e] >= 0 ? 16u << d : 0);
            }
        }
        if (!degreePropagate<false>(0)) return false;
        recordStaticDegrees();
        if (degreeMode == DEGREE_DYNAMIC) degreeLog.reserve(8 * nv);
        return true;
    }

    template<bool logChanges>
    bool degreeAdvance(int prev, int head, int dir, size_t glueFrom) {
        const size_t changesFrom = degreeLog.size();
        degreeQueue.clear();
        degreeSet<logChanges>(prev, dir, false);     // 走过的边移出剩余图
        bool done = head == w * W + h;
        if ((degreeMask[prev] >> 4) || done) {
            degreePending[head] = 0;
            return done && degreeRequired == 0;
        }
        unsigned rest = degreeMask[prev] & 15;
        while (rest) {
            int d = __builtin_ctz(rest);
            rest &= rest - 1;
            degreeSet<logChanges>(prev, d, false);  // 已离开的点不能再访问
        }
        if (!degreeGlueFixpoint<logChanges>(head, glueFrom)) return false;
        if constexpr (USTCER_CHAIN_PROBE && USTCER_DEGREE_GLUE >= 2 && logChanges)
            if (degreeRequired && glueOn && !probeChainEnds(head, changesFrom, 4)) return false;
        return true;
    }

    bool glueForbiddenEdge(int e) {
        int a, b;
        edgeCells(e, a, b);
        return a < 0 || b < 0 || glueUnion(a, b);
    }

#if USTCER_BRIDGES
    std::vector<int> cutOrder, cutLow;
    std::vector<std::pair<int, int>> goalBridges;
    int cutClock;

    // Root at the path head. A side subtree separated from the goal by a
    // bridge (or one articulation vertex) cannot be visited by a simple path.
    bool inspectCuts(int v, int parent, bool& hasGoal, bool& hasRequired) {
        cutOrder[v] = cutLow[v] = ++cutClock;
        hasGoal = v == w * W + h;
        hasRequired = (degreeMask[v] >> 4) != 0 || (!occ[v] && diagonalAt(v));
        for (unsigned can = degreeMask[v] & 15; can; can &= can - 1) {
            int d = __builtin_ctz(can), u = nxtV[v * 4 + d];
            if (u == parent) continue;
            if (cutOrder[u]) {
                cutLow[v] = std::min(cutLow[v], cutOrder[u]);
                continue;
            }
            bool childGoal, childRequired;
            if (!inspectCuts(u, v, childGoal, childRequired)) return false;
            cutLow[v] = std::min(cutLow[v], cutLow[u]);
            bool bridge = cutLow[u] > cutOrder[v];
            bool pocket = bridge || (USTCER_BRIDGES >= 2 && cutLow[u] == cutOrder[v]);
            if (pocket && !childGoal && childRequired) return false;
            if (bridge && childGoal && !(degreeMask[v] & (16u << d)))
                goalBridges.emplace_back(v, d);
            hasGoal |= childGoal;
            hasRequired |= childRequired;
        }
        return true;
    }
#endif

    template<bool logChanges>
    bool checkCuts(int head, int depth) {
#if USTCER_BRIDGES
        if (degreeMode != DEGREE_DYNAMIC || (!degreeRequired && diagonalVertices.empty()) || (depth & 15)) return true;
        do {
            cutOrder.assign(nv, 0);
            cutLow.resize(nv);
            goalBridges.clear();
            cutClock = 0;
            bool goal, required;
            if (!inspectCuts(head, -1, goal, required) || !goal) return false;
            if (goalBridges.empty()) return true;
            degreeQueue.clear();
            for (auto [v, d] : goalBridges) {
                degreeSet<logChanges>(v, d, true);
                degreeEnqueue(v);
            }
            if (!degreeGlueFixpoint<logChanges>(head, glueLog.size()) || !bfsReach(xOf[head], yOf[head])) return false;
        } while (true);
#else
        (void)head; (void)depth;
        return true;
#endif
    }

    struct DegreeRollback {
        Solver& solver;
        size_t mark;
        int required;
        ~DegreeRollback() {
            while (solver.degreeLog.size() > mark) {
                auto c = solver.degreeLog.back();
                solver.degreeLog.pop_back();
                solver.degreeMask[c.v] = c.oldMask;
            }
            solver.degreeRequired = required;
        }
    };

    // A forced cycle cannot be part of a simple start-to-goal path. The trial
    // edge may close an existing chain directly or through implied forced edges.
    bool trialClosesChain(int v, int d) const {
        for (int u = nxtV[v * 4 + d]; u != v; u = nxtV[u * 4 + d]) {
            unsigned forward = (degreeMask[u] >> 4) & ~(1u << ((d + 2) & 3));
            if (!forward) return false;
            d = __builtin_ctz(forward);
        }
        return true;
    }

    // Probe one undecided edge at an end of a mandatory chain. No recursive probes
    // or changes to path walls/occupancy. Commit only a failed assumption's negation.
    bool probeChainEnds(int head, size_t from, int budget, bool atRoot = false) {
        if (probeSeen.empty()) probeSeen.assign(2 * nv, 0);
        if (++probeStamp == 0) {
            std::fill(probeSeen.begin(), probeSeen.end(), 0);
            ++probeStamp;
        }
        const int goal = w * W + h;
        int rootScan = 0;
        while (budget && ((atRoot && rootScan < nv) || from < degreeLog.size())) {
            int v = atRoot && rootScan < nv ? rootScan++ : degreeLog[from++].v;
            if (v == head || v == goal || occ[v]) continue;
            for (int d = 0; d < 4 && budget; ++d) {
                unsigned mask = degreeMask[v], need = mask >> 4;
                if (!need || (need & (need - 1))) break;
                if (!(mask & (1u << d)) || (need & (1u << d))) continue;
                int e = nxtE[v * 4 + d];
                if (probeSeen[e] == probeStamp) continue;
                if (timeExpired()) return true;
                probeSeen[e] = probeStamp;
                --budget;
                const size_t glueFrom = glueLog.size();
                bool viable;
                {
                    DegreeRollback rollback{*this, degreeLog.size(), degreeRequired};
                    degreeQueue.clear();
                    degreeSet<true>(v, d, true);
                    degreeEnqueue(v);
                    viable = degreeGlueFixpoint<true>(head, glueFrom) && !trialClosesChain(v, d);
                    while (glueLog.size() > glueFrom) glueUndo();
                }
                if (viable) continue;
                if (!glueForbiddenEdge(e)) return false;
                degreeQueue.clear();
                degreeSet<true>(v, d, false);
                degreeEnqueue(v);
                if (!degreeGlueFixpoint<true>(head, glueFrom)) return false;
            }
        }
        return true;
    }

    // ---- 建图：静态题面 → 上述结构 ----
    bool build(int roadCnt, const i32* roadEdge, int blockedCnt, const i32* blockedEdge) {
        for (int i = 0; i < blockedCnt; i++) {
            int e = blockedEdge[i];
            if (e < 0 || e >= 2 * nv) return false;
            blocked[e] = 1;
        }
        // 强制边来源 1：题面给出的黑路名（a==1 的路名边，必须被路径经过）
        for (int i = 0; i < roadCnt; i++) {
            int e = roadEdge[i];
            if (e < 0 || e >= 2 * nv || nxtV[(e >> 1) * 4 + (e & 1)] < 0) return false;
            addReq(e);
        }
        // 强制边来源 2：内部格边两侧"必须分开"：
        //   · 两侧都是书院格且颜色不同 —— 同区异色必违规，必须用墙隔开；
        //   · 两侧同为红/专/理/实中的同一标记 —— 同区出现两个同标记必违规；
        //   · 两侧同为同一栋楼的标记 —— 同区域重复楼标记违规（validator 语义），
        //     两格必须分属不同区域。
        // 两格相邻时，"分开"的唯一手段就是让路径沿它们的公共边走，故该边必须覆盖。
        for (int x = 0; x < w; x++) {                 // 横边（y 行线在格行之间）
            for (int y = 1; y < h; y++) {
                int A = x * h + y - 1, B = x * h + y;
                if (cellsMustSeparate(A, B)) addReq(eid(x, y, 0, h));
            }
        }
        for (int x = 1; x < w; x++) {                 // 竖边
            for (int y = 0; y < h; y++) {
                int A = (x - 1) * h + y, B = x * h + y;
                if (cellsMustSeparate(A, B)) addReq(eid(x, y, 1, h));
            }
        }
        // 封锁边上的强制边永远无法覆盖 ⇒ 题面必无解，直接返回
        for (size_t i = 0; i < req.size(); i++)
            if (blocked[req[i].edge]) return false;
        // ===================== 静态必无解判定（建图一次，O(格+边)） =====================
        // 1) 红专/理实"成对"是逐区域规则：每个区域里红数==专数（且 ≤1）。对全部
        //    区域求和即得全局红数必须==专数（理实同理），失衡 ⇒ 无论如何划分都存在
        //    "有红无专"的区域，必无解。
        // 2) 每条强制边最终都必须被覆盖，而路径是简单弧：一个格点至多被经过一次、
        //    用掉两条相邻边。故起点 (0,0)/出口角 (w,h) 之外挂 ≥3 条强制边的格点
        //    （起点/出口角挂 ≥2 条）永远覆盖不全 ⇒ 无解。
        // 3) 强制边图成环：环上每个格点挂两条强制边，从环外任意格点进环时必然面对
        //    两条未覆盖强制边（规则 1 判死），从 (0,0) 出发沿环走则终点必是已占用
        //    格点——环永远无法整体覆盖 ⇒ 无解。
        // 4) "必须同区"的格对（仅全局唯一的一对红-专 / 理-实；同楼相邻已由来源 2
        //    并入强制边）之间不能画墙：其公共边记入 mustMerge[]，搜索中沿它走一步
        //    即死；若该边本身还是强制边（题面要求画开它），题面直接无解。
        {
            int markCnt[4] = {0, 0, 0, 0};       // 0红 1专 2理 3实（与 regionSatisfied 同口径）
            int markPos[4] = {-1, -1, -1, -1};
            for (int C = 0; C < nc; C++) {
                int t = ct[C], s = cs[C];
                if ((t == 11 || t == 12) && s <= 1) {
                    int m = (t - 11) * 2 + s;
                    markCnt[m]++;
                    if (markCnt[m] == 1) markPos[m] = C;
                }
            }
            if (markCnt[0] != markCnt[1] || markCnt[2] != markCnt[3]) return false;
            mustMerge.assign(2 * nv, 0);
            auto mustMergePair = [&](int A, int B) {
                // 楼标记相反——同楼相邻必须切开，已并入强制边来源 2
                for (int g = 0; g < 2; g++)
                    if (markCnt[g * 2] == 1 && markCnt[g * 2 + 1] == 1 &&
                        ((A == markPos[g * 2] && B == markPos[g * 2 + 1]) ||
                         (A == markPos[g * 2 + 1] && B == markPos[g * 2])))
                        return true;
                return false;
            };
            for (int x = 0; x < w; x++)          // 横边（行线 y∈[1,h)）
                for (int y = 1; y < h; y++) {
                    int A = x * h + y - 1, B = x * h + y;
                    if (mustMergePair(A, B)) mustMerge[eid(x, y, 0, h)] = 1;
                }
            for (int x = 1; x < w; x++)          // 竖边（列线 x∈[1,w)）
                for (int y = 0; y < h; y++) {
                    int A = (x - 1) * h + y, B = x * h + y;
                    if (mustMergePair(A, B)) mustMerge[eid(x, y, 1, h)] = 1;
                }
            for (size_t i = 0; i < req.size(); i++)
                if (mustMerge[req[i].edge]) return false;   // 强制边要求画开必合并格对
        }
        if (USTCER_DIAGONAL && degreeMode != DEGREE_OFF) buildDiagonalPairs();
        if (degreeMode != DEGREE_OFF && !degreeStatic()) return false;
        if (glueOn && !glueInit()) return false;
        if (USTCER_GLUE_COMPONENTS && USTCER_DEGREE_GLUE >= 2 && glueOn && degreeMode != DEGREE_OFF) {
            degreeQueue.clear();
            const size_t from = glueLog.size();
            if (glueBorders<false>(0)) {
                if (!degreeGlueFixpoint<false>(0, from)) return false;
            }
            if (USTCER_CHAIN_PROBE && degreeRequired && !probeChainEnds(0, 0, 256, true)) return false;
            degreeLog.clear();   // The root inferences belong to every search branch.
            recordStaticDegrees();
        }
        // 检查传播后的必走图（关闭传播时仍保留原有的度数上限与判环）。
        const int exitV = w * W + h;
        std::vector<int> deg(nv, 0), uf(nv, -1);
        auto ufFind = [&](int a) {
            while (uf[a] >= 0) a = uf[a];
            return a;
        };
        for (const auto& r : req) {
            for (int v : {r.va, r.vb})
                if (++deg[v] > ((v == 0 || v == exitV) ? 1 : 2)) return false;
            int a = ufFind(r.va), b = ufFind(r.vb);
            if (a == b) return false;
            if (uf[a] > uf[b]) std::swap(a, b);
            uf[a] += uf[b];
            uf[b] = a;
        }
        // 建"格点 → 强制边"索引，供每步 O(度) 的强制检查用
        reqAtV.assign(nv, {});
        for (size_t i = 0; i < req.size(); i++) {
            reqAtV[req[i].va].push_back((int)i);
            reqAtV[req[i].vb].push_back((int)i);
        }
        uncovered = (int)req.size();
        cov.assign(req.size(), 0);
#if USTCER_REGION_PAIRS
        for (int c = 0; c < nc; ++c)
            if (ct[c] == 11 || ct[c] == 12) pairCells.push_back(c);
        if (!pairCells.empty()) {
            pairSeen.assign(nc, 0);
            pairQueue.reserve(nc);
            cellNeighbors.assign(4 * nc, -1);
            cellEdges.resize(4 * nc);
            for (int v = 0; v < nv; ++v) for (int d = 0; d < 2; ++d) {
                int k = 4 * v + d;
                if (nxtV[k] < 0) continue;
                int e = nxtE[k], a, b;
                edgeCells(e, a, b);
                if (a < 0 || b < 0) continue;
                int side = d ^ 1;  // 横墙两侧是上/下，竖墙两侧是左/右
                cellNeighbors[4 * a + side] = b;
                cellEdges[4 * a + side] = e;
                cellNeighbors[4 * b + side + 2] = a;
                cellEdges[4 * b + side + 2] = e;
            }
        }
#endif
        return true;
    }

    // =======================================================================
    // 封闭区域的规则验证（判题器 validator.js 语义）
    // 检测顺序按"便宜 → 昂贵"安排，任何一步不过立即返回，避免白做功：
    //   书院异色  → 红专/理实成对 → 区域内是否有未覆盖强制边 → 教学楼形状
    //   （教学楼判形要归一化 + 查朝向/组合表，最贵，放最后；
    //     前面先用"区域格数 == 楼格数"之类的廉价条件挡掉大多数不匹配）
    // comp      = 本区域（已封闭）的格子集合
    // compSeq   = 本次检测中该区域的编号（查 compMark 用）
    // =======================================================================
    bool regionSatisfied(const std::vector<int>& comp, i64 compSeqVal) {
        // 第一步：扫一遍格子，顺手收集所有判据（任一书院异色立刻判负）
        int color = 0;
        int pairCnt[4] = {0, 0, 0, 0};  // 红/专/理/实 各自的格数
        std::vector<int> bld;           // 区域里的教学楼编号
        bool bldOk = false;             // 教学楼判据已通过廉价预检（格数对得上）
        std::vector<int> bldIdxs;       // 去重排序后的教学楼编号
        for (int C : comp) {
            int t = ct[C], s = cs[C];
            if (cellColors[C]) {
                if (!color) color = cellColors[C];
                else if (color != cellColors[C]) return false;
            } else if (t == 11 || t == 12) {
                pairCnt[(t - 11) * 2 + s]++;
            } else if (t == 13) {
                bld.push_back(s);
            }
        }
        // 第二步：教学楼"格数预检"（比判形便宜得多，先挡掉绝大多数不匹配；
        // 单楼要求 5/4/4/4/3 格，组合楼要求各楼格数之和）
        if (!bld.empty()) {
            std::vector<int> idxs = bld;
            std::sort(idxs.begin(), idxs.end());
            for (size_t i = 1; i < idxs.size(); i++)
                if (idxs[i] == idxs[i - 1]) return false;   // 同一栋楼出现两次 → 违规
            idxs.erase(std::unique(idxs.begin(), idxs.end()), idxs.end());
            int need = 0;
            for (int b : idxs) need += BuildingShapes::cellCountOf(b);
            if ((int)comp.size() != need) return false;     // 格数对不上，形状必不可能对
            bldOk = true;
            bldIdxs = idxs;
        }
        // 第三步：红专（0/1）、理实（2/3）各自至多一对且成对出现（缺半、多用都违规）
        for (int g = 0; g < 2; g++) {
            int a = pairCnt[g * 2], b = pairCnt[g * 2 + 1];
            if (a > 1 || b > 1) return false;
            if ((a > 0) != (b > 0)) return false;
        }
        // 第四步：区域内不得有未覆盖的强制边。
        // 未覆盖 ⇒ 该边不是墙 ⇒ 两侧格直接相邻 ⇒ 必然同在本区域内；封闭后
        // 永远无法再画 ⇒ 该路名/切分永远完不成，违规。
        for (size_t i = 0; i < req.size(); i++) {
            if (cov[i]) continue;
            int ca = req[i].ca, cb = req[i].cb;
            if (ca >= 0 && cb >= 0 && compMark[ca] == compSeqVal && compMark[cb] == compSeqVal)
                return false;
        }
        // 第五步：教学楼判形（最贵：归一化 + 查朝向/组合表，只有走到这里才做）
        if (bldOk && !regionMatchesBuildings(comp, bldIdxs)) return false;
        return true;
    }

    bool regionMatchesBuildings(const std::vector<int>& comp, const std::vector<int>& idxs) {
        // 把区域归一化成"形状键"，再去朝向表/组合表里查
        std::vector<Pt> rc;
        for (int C : comp) rc.push_back({C / h, C % h});
        std::vector<Pt> rn = BuildingShapes::normalize(rc);
        if (idxs.size() == 1) {
            for (auto& o : singleOrientations(idxs[0]))
                if (o == rn) return true;
            return false;
        }
        std::string key;
        for (int b : idxs) key += (char)('0' + b);
        auto it = comboMemo.find(key);
        if (it == comboMemo.end())
            it = comboMemo.emplace(key, BuildingShapes::combosOf(idxs)).first;
        for (auto& o : it->second)
            if (o == rn) return true;
        return false;
    }

    // =======================================================================
    // 区域扫描工具：对每个"尚未密封 / 本轮未访问"的连通分量调用一次 visit，
    // visit 返回 false 即立即终止并报失败。统一管理 passStamp / compSeq / flood，
    // 三个调用方（closureScan / finish / check_solution 重放判题）共用这段，
    // 规则验证逻辑只写在 visit 里。
    // =======================================================================
    template <typename F>
    bool eachUnsealed(F visit) {
        passStamp++;
        for (int seed = 0; seed < nc; seed++) {
            if (seal[seed] != 0 || cellVis[seed] == passStamp) continue;
            i64 tag = ++compSeq;
            floodFrom(seed, tag);
            if (!visit(compCells, tag)) return false;
        }
        return true;
    }

    // =======================================================================
    // 封闭事件检测。只在"端点从矩形内部走到矩形边界"的那一步之后调用
    // （拓扑上只有此刻才会围出新区域，见文件头注释）。
// 前提：调用前刚执行过 bfsReach，这里复用 vertexReached 的可达集。
    // 返回 false 表示本状态必无解：新封闭区域违反规则。
    // =======================================================================
    bool closureScan() {
        // 找出这一步围出的新封闭区域：对尚未封闭的格做分区，
        // 凡"定型"（内部格边已全不可画）者立即验证并写入 seal 掩码表
        return eachUnsealed([this](const std::vector<int>& comp, i64 tag) {
            if (!compIsFinal(tag)) return true;          // 还开着的区域：继续等它封闭
            if (!regionSatisfied(comp, tag)) return false;
            sealLog.push_back({(int)moves.size(), comp});
            for (int C : comp) seal[C] = 1;
            return true;
        });
    }

    // 从 seed 出发按"非墙"邻接收集一个连通分量（结果放成员 compCells）
    void floodFrom(int seed, i64 tag) {
        compCells.clear();
        bfsQ.clear();
        bfsQ.push_back(seed);
        cellVis[seed] = passStamp;
        compMark[seed] = tag;
        compCells.push_back(seed);
        for (size_t r = 0; r < bfsQ.size(); r++) {
            int C = bfsQ[r];
            int x = C / h, y = C % h;
            // 四邻共享边：上/下是横边（左端点 (x,y)/(x,y+1)），左/右是竖边
            int nbs[4][3] = {
                {x, y - 1, eid(x, y, 0, h)},        // 上
                {x, y + 1, eid(x, y + 1, 0, h)},    // 下
                {x - 1, y, eid(x, y, 1, h)},        // 左
                {x + 1, y, eid(x + 1, y, 1, h)},    // 右
            };
            for (auto& nb : nbs) {
                int nx = nb[0], ny = nb[1];
                if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
                int N = nx * h + ny;
                if (cellVis[N] == passStamp || wall[nb[2]]) continue;   // 有墙即不通
                cellVis[N] = passStamp;
                compMark[N] = tag;
                compCells.push_back(N);
                bfsQ.push_back(N);
            }
        }
    }

    // 分量 comp（compMark == tag 的那些格）是否已定型：
    // 不存在任何"仍可能被画出"的内部格边（两端格都在分量内）。
    bool compIsFinal(i64 tag) {
        for (int C : compCells) {
            int x = C / h, y = C % h;
            int sides[4][3] = {
                {x, y - 1, eid(x, y, 0, h)},
                {x, y + 1, eid(x, y + 1, 0, h)},
                {x - 1, y, eid(x, y, 1, h)},
                {x + 1, y, eid(x + 1, y, 1, h)},
            };
            for (auto& sd : sides) {
                int nx = sd[0], ny = sd[1];
                if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
                int N = nx * h + ny;
                if (compMark[N] != tag) continue;   // 跨区域边，切不到本区域
                if (edgeDrawable(sd[2])) return false;
            }
        }
        return true;
    }

    bool residualReach() const { return USTCER_RESIDUAL_REACH && degreeMode == DEGREE_DYNAMIC; }

    bool possibleRegionPairs(int depth) {
#if USTCER_REGION_PAIRS
        // Sample every eighth step; other steps retain the original checks.
        if ((depth & 7) || pairCells.empty()) return true;
        const i64 stamp = ++pairStamp;
        const bool dynamic = degreeMode == DEGREE_DYNAMIC;
        for (int seed : pairCells) {
            if (pairSeen[seed] == stamp) continue;
            int balance[2]{};
            pairQueue.clear();
            pairQueue.push_back(seed);
            pairSeen[seed] = stamp;
            for (size_t i = 0; i < pairQueue.size(); ++i) {
                int c = pairQueue[i];
                if (ct[c] == 11 || ct[c] == 12) balance[ct[c] - 11] += cs[c] == 0 ? 1 : -1;
                for (int k = 4 * c; k < 4 * c + 4; ++k) {
                    int n = cellNeighbors[k];
                    if (n < 0 || pairSeen[n] == stamp) continue;
                    int e = cellEdges[k];
                    if (wall[e] || reqByEdge[e] >= 0) continue;
                    if (dynamic && (degreeMask[e >> 1] & (16u << (e & 1)))) continue;
                    pairSeen[n] = stamp;
                    pairQueue.push_back(n);
                }
            }
            // Every final region is contained in a possible component, so
            // its pair counts must also balance when summed over that component.
            if (balance[0] || balance[1]) return false;
        }
#else
        (void)depth;
#endif
        return true;
    }

    bool vertexReached(int v) const {
#if USTCER_BIT_REACH && defined(__SSE2__)
        if (nv <= 256 && W < 64) return (bitSeen[v / 64] >> (v % 64)) & 1;
#endif
        return vertVis[v] == vertStamp;
    }

    // 边此刻起是否还可能被画成墙：某端点在"可达集 ∪ 端点"中、另一端未占用
    // （可达集只随时间收缩、占用只增不减，故现在画不成的边以后也画不成）
    bool edgeDrawable(int e) {
        if (blocked[e]) return false;
        int a = e >> 1, b = (e & 1) ? a + 1 : a + (h + 1);
        if (residualReach()) return (degreeMask[a] & (1u << (e & 1))) && vertexReached(a);
        auto freeOther = [&](int u, int v2) {
            return vertexReached(u) && !occ[v2];
        };
        return freeOther(a, b) || freeOther(b, a);
    }

#if USTCER_BIT_REACH && defined(__SSE2__)
    // Translate a wave using the existing vertex IDs; direction masks suppress
    // row wrap and blocked edges. Pack 16 adjacency bytes per SSE2 operation.
    template<int N, bool residual>
    bool bitReach() {
        uint64_t wave[N]{}, freeNodes[N]{}, allowed[4][N]{}, required[2][N]{};
        if constexpr (!residual) {
            if (!bitReady) {
                for (int v = 0; v < nv; ++v) for (int d = 0; d < 4; ++d) {
                    int k = v * 4 + d;
                    if (nxtV[k] >= 0 && !blocked[nxtE[k]])
                        bitDirections[d][v / 64] |= uint64_t(1) << (v % 64);
                }
                bitReady = true;
            }
        }
        const auto& bytes = residual ? degreeMask : occ;
        for (int v = 0; v < nv; v += 16) {
            __m128i x;
            if (nv - v >= 16) x = _mm_loadu_si128(reinterpret_cast<const __m128i*>(bytes.data() + v));
            else {
                alignas(16) u8 rest[16]{};
                memcpy(rest, bytes.data() + v, nv - v);
                x = _mm_load_si128(reinterpret_cast<const __m128i*>(rest));
            }
            int word = v / 64, shift = v % 64;
            auto put = [&](uint64_t& dst, __m128i b) { dst |= uint64_t(_mm_movemask_epi8(b)) << shift; };
            if constexpr (residual) {
                put(allowed[0][word], _mm_slli_epi64(x, 7));
                put(allowed[1][word], _mm_slli_epi64(x, 6));
                put(allowed[2][word], _mm_slli_epi64(x, 5));
                put(allowed[3][word], _mm_slli_epi64(x, 4));
                put(required[0][word], _mm_slli_epi64(x, 3));
                put(required[1][word], _mm_slli_epi64(x, 2));
            } else {
                put(freeNodes[word], _mm_cmpeq_epi8(x, _mm_setzero_si128()));
            }
        }
        const int goal = w * W + h;
        for (int i = 0; i < N; ++i) bitSeen[i] = 0;
        bitSeen[headId / 64] = wave[headId / 64] = uint64_t(1) << (headId % 64);
        while (true) {
            uint64_t right[N], down[N], left[N], up[N];
            for (int i = 0; i < N; ++i) {
                right[i] = wave[i] & (residual ? allowed[0][i] : bitDirections[0][i]);
                down[i]  = wave[i] & (residual ? allowed[1][i] : bitDirections[1][i]);
                left[i]  = wave[i] & (residual ? allowed[2][i] : bitDirections[2][i]);
                up[i]    = wave[i] & (residual ? allowed[3][i] : bitDirections[3][i]);
            }
            uint64_t more = 0;
            for (int i = 0; i < N; ++i) {
                uint64_t next = (right[i] << W) | (down[i] << 1) | (left[i] >> W) | (up[i] >> 1);
                if (i > 0) next |= (right[i - 1] >> (64 - W)) | (down[i - 1] >> 63);
                if (i + 1 < N) next |= (left[i + 1] << (64 - W)) | (up[i + 1] << 63);
                if constexpr (!residual) next &= freeNodes[i];
                wave[i] = next & ~bitSeen[i];
                bitSeen[i] |= wave[i];
                more |= wave[i];
            }
            if (!more) break;
        }
        if (!vertexReached(goal)) return false;
        int count = 0;
        reachSize = 0;
        for (int i = 0; i < N; ++i) {
            reachSize += __builtin_popcountll(bitSeen[i]);
            if constexpr (residual) {
                count += __builtin_popcountll(bitSeen[i] & required[0][i]);
                count += __builtin_popcountll(bitSeen[i] & required[1][i]);
            }
        }
        return !residual || count == degreeRequired;
    }

    template<bool residual>
    bool bitReachBySize() {
        switch ((nv + 63) / 64) {
            case 1: return bitReach<1, residual>();
            case 2: return bitReach<2, residual>();
            case 3: return bitReach<3, residual>();
            default: return bitReach<4, residual>();
        }
    }
#endif

    // 从路径端点 BFS，求"可达的未占用格点"（穿过封锁边不允许）。
    // 同时用于：出口可达剪枝、以及 edgeDrawable 的定型判定。
    bool bfsReachGraph(int hx, int hy) {
        vertStamp++;
        headId = vid(hx, hy, h);
#if USTCER_BIT_REACH && defined(__SSE2__)
        if (nv <= 256 && W < 64)
            return residualReach() ? bitReachBySize<true>() : bitReachBySize<false>();
#endif
        bfsQ.clear();
        bfsQ.push_back(headId);
        vertVis[headId] = vertStamp;
        if (residualReach()) {
            static constexpr u8 count[16] = {0,1,1,2,1,2,2,3,1,2,2,3,2,3,3,4};
            int required = 0;
            for (size_t r = 0; r < bfsQ.size(); ++r) {
                int v = bfsQ[r];
                unsigned mask = degreeMask[v];
                required += count[(mask >> 4) & 3];   // 右/下：每条边只计一次
                for (unsigned can = mask & 15; can; can &= can - 1) {
                    int t = nxtV[v * 4 + __builtin_ctz(can)];
                    if (vertVis[t] == vertStamp) continue;
                    vertVis[t] = vertStamp;
                    bfsQ.push_back(t);
                }
            }
            reachSize = (int)bfsQ.size();
            return vertexReached(w * W + h) && required == degreeRequired;
        }
        for (size_t r = 0; r < bfsQ.size(); r++) {
            int v = bfsQ[r];
            for (int d = 0; d < 4; d++) {
                int t = nxtV[v * 4 + d];                 // -1 = 越界
                if (t < 0 || blocked[nxtE[v * 4 + d]]) continue;
                if (occ[t] || vertVis[t] == vertStamp) continue;
                vertVis[t] = vertStamp;
                bfsQ.push_back(t);
            }
        }
        reachSize = (int)bfsQ.size();
        return vertexReached(w * W + h);
    }

    bool bfsReach(int hx, int hy) {
        if (!bfsReachGraph(hx, hy)) return false;
        if (USTCER_DIAGONAL) for (int v : diagonalVertices)
            if (!occ[v] && !vertexReached(v)) return false;
        return true;
    }

    // =======================================================================
    // 终验：到达出口角后，除"最终围出的区域"外，其余区域都已在封闭时刻
    // 验证过（seal>0）且永不改变，所以这里只验证 seal==0 的剩余区域，
    // 并确认所有强制边已覆盖。无需全盘重检。
    // =======================================================================
    bool finish() {
        if (uncovered != 0) return false;            // 还有黑路名/必须切边没走
        if (USTCER_DIAGONAL) for (int v : diagonalVertices) if (!occ[v]) return false;
        // 其余区域在各自封闭时刻已验过（seal>0）且永不改变，
        // 这里只验证 seal==0 的剩余区域
        return eachUnsealed([this](const std::vector<int>& comp, i64 tag) {
            return regionSatisfied(comp, tag);
        });
    }

    // ---- 走步（含强制边的两步检查） ----
    // 方向表：0右 1下 2左 3上（与游戏 answer 编码一致）
    static const int DX[4], DY[4];

    // 几何合法性：不越界、边非封锁、目标格点未占用
    bool tryMove(int x, int y, int d, int& nx, int& ny, int& e) {
        int t = nxtV[(x * W + y) * 4 + d];     // -1 表示越界
        if (t < 0) return false;
        e = nxtE[(x * W + y) * 4 + d];
        if (blocked[e]) return false;
        if (occ[t]) return false;
        nx = xOf[t]; ny = yOf[t];
        return true;
    }

    // 执行一步：占用新格点、画墙、覆盖强制边，然后检查"新格点处是否有
    // 未覆盖强制边且另一端已被占用"（该边从此无法覆盖 → 死，撤销返回 false）。
    bool applyMove(int d, int nx, int ny, int e) {
        int nv = vid(nx, ny, h);
        occ[nv] = 1;
        wall[e] = 1;
        int r0 = reqByEdge[e];                        // 本步走的边若恰是强制边：覆盖它
        if (r0 >= 0 && !cov[r0]) { cov[r0] = 1; uncovered--; }
        moves.push_back((u8)d);
        if (mustMerge[e]) {                           // 墙把"必须同区"的两格切开 ⇒ 死
            undoMove(nx, ny, e);
            return false;
        }
        for (int r : reqAtV[nv]) {
            if (cov[r]) continue;
            int other = req[r].va == nv ? req[r].vb : req[r].va;
            if (occ[other]) {
                undoMove(nx, ny, e);
                return false;
            }
        }
        // 融合剪枝：旧端点 vOld 离开端点地位，其未画内部边全部"死"掉，焊两侧格。
        // 焊出同区必违规的组合 ⇒ 本分支必死，撤销返回 false。
        if (glueOn) {
            int vOld = (nx - DX[d]) * W + (ny - DY[d]);
            if (!glueFuseAt(vOld, e)) {
                undoMove(nx, ny, e);
                return false;
            }
        }
        return true;
    }

    void undoMove(int nx, int ny, int e) {
        int nv = vid(nx, ny, h);
        occ[nv] = 0;
        wall[e] = 0;
        int r = reqByEdge[e];
        if (r >= 0 && cov[r]) { cov[r] = 0; uncovered++; }
        moves.pop_back();
        // 回溯撤销墙之后，此前"密封"出的区域不再成立：
        // 把与刚撤销这一步同深度的密封记录全部回滚（seal 归零），
        // 防止残留标记让后续分支漏检规则
        while (!sealLog.empty() && sealLog.back().depth == (int)moves.size() + 1) {
            for (int C : sealLog.back().cells) seal[C] = 0;
            sealLog.pop_back();
        }
        // 融合剪枝的焊合同样按深度回滚
        while (!glueLog.empty() && glueLog.back().mvIdx == (int)moves.size() + 1) glueUndo();
    }

    // 剪枝 2b（强制边全局必达）：是否存在"永远走不到"的未覆盖强制边 —— 两端都
    // 不在可达集（vertVis 戳，含端点自身）内。可达集只收缩不扩张，此刻不可达
    // = 永远不可达，该边再也覆盖不上 ⇒ 本状态必死。返回 true 表示"已出现死局"。
    bool reqStranded() {
        if (residualReach()) return false;  // bfsReach 已检查包含动态推导边的全部剩余必走边
        for (size_t i = 0; i < req.size(); i++) {
            if (cov[i]) continue;
            if (!vertexReached(req[i].va) && !vertexReached(req[i].vb))
                return true;
        }
        return false;
    }

    static constexpr size_t learnedFeatures = sizeof(learnedWeights) / sizeof(learnedWeights[0]);
    using OrderFeatures = std::array<int, learnedFeatures>;

    OrderFeatures candidateFeatures(int head, int d) const {
        int v = nxtV[4 * head + d], goal = w * W + h;
        unsigned adj = (degreeMask[v] & 15) & ~(1u << ((d + 2) & 3));
        int exits = __builtin_popcount(adj), need = degreeMask[v] >> 4;
        int nearReq = 0, nearTight = 0;
        unsigned nexts = need ? adj & need : adj;
        for (; nexts; nexts &= nexts - 1) {
            int u = nxtV[4 * v + __builtin_ctz(nexts)];
            nearReq += (degreeMask[u] >> 4) != 0;
            nearTight += __builtin_popcount(degreeMask[u] & 15) <= 2;
        }
        int e = nxtE[4 * head + d], a, b;
        edgeCells(e, a, b);
        int clues = (a >= 0 && ct[a] >= 7) + (b >= 0 && ct[b] >= 7);
        bool requiredAround = degreeRequired != 0, towardGoal = d < 2;
        bool boundary = onFrame(xOf[v], yOf[v], w, h);
        bool fromInterior = !onFrame(xOf[head], yOf[head], w, h);
        int dist = (w - xOf[v]) + (h - yOf[v]);
        int boardMoves = (int)moves.size(), prev = boardMoves ? moves.back() : -1;
        return {d == 0, d == 1, d == 2, exits == 1, exits == 2, need != 0, nearReq,
                nearTight, boundary, boundary && fromInterior, clues, d == prev,
                v == goal && !requiredAround, v == goal && requiredAround,
                requiredAround && towardGoal, requiredAround && exits <= 1,
                requiredAround && boundary, dist <= 3, towardGoal && boardMoves > (w + h),
                towardGoal && nv > 121, (need != 0) && nv > 121, (exits == 1) && nv > 121,
                towardGoal && degreeRequired >= 5, nearReq && degreeRequired >= 5};
    }

#ifdef USTCER_TRAIN_ORDER
    struct TrainingRow {
        int mask, result[4], cost[4];
        int features[4][learnedFeatures];
    };
    TrainingRow* trainingOut = nullptr;
    int trainingCap = 0, trainingSize = 0, probeBudget = 0, probeDir = -1;
    size_t probeDepth = 0;
    u32 sampleSeed = 1;

    void sampleState(int x, int y, int stampSize) {
        if (!trainingOut || probeDir >= 0 || trainingSize >= trainingCap) return;
        int head = x * W + y;
        unsigned mask = degreeMask[head] & 15;
        if ((degreeMask[head] >> 4) || !(mask & (mask - 1))) return;
        sampleSeed ^= sampleSeed << 13; sampleSeed ^= sampleSeed >> 17; sampleSeed ^= sampleSeed << 5;
        if (!moves.empty() && (sampleSeed & 31)) return;
        auto& row = trainingOut[trainingSize++];
        row = {}; row.mask = (int)mask;
        i64 oldNodes = nodes, oldBudget = nodeBudget;
        bool oldHit = budgetHit;
        u32 oldSeed = randSeed;
        probeDepth = moves.size();
        for (; mask; mask &= mask - 1) {
            int d = __builtin_ctz(mask);
            auto features = candidateFeatures(head, d);
            std::copy(features.begin(), features.end(), row.features[d]);
            nodes = 0; nodeBudget = probeBudget; budgetHit = false;
            randSeed = 0; probeDir = d;
            bool solved = explore(x, y, stampSize);
            row.result[d] = solved ? 1 : budgetHit ? -3 : 0;
            row.cost[d] = (int)nodes;
        }
        nodes = oldNodes; nodeBudget = oldBudget; budgetHit = oldHit;
        randSeed = oldSeed; probeDir = -1; solution.clear();
    }
#endif

    void orderCandidates(int head, int* dirs, int& count, int order) const {
        if (!order || degreeMode != DEGREE_DYNAMIC) return;
        int score[4];
        count = 0;
        unsigned available = degreeMask[head] & 15;
        if (order == 3 && !(available & (available - 1))) {
            if (available) dirs[count++] = __builtin_ctz(available);
            return;
        }
        for (unsigned can = available; can; can &= can - 1) {
            int d = __builtin_ctz(can), v = nxtV[4 * head + d];
            unsigned mask = degreeMask[v] >> 4;
            int value;
            if (order == 3) {
                auto features = candidateFeatures(head, d);
                value = 0;
                for (size_t f = 0; f < learnedFeatures; ++f) value -= features[f] * learnedWeights[f];
            } else if (v == w * W + h) value = degreeRequired ? 8 : -1;
            else if (order == 1) {
                value = mask ? 0 : 2;
                if (!mask) for (unsigned next = degreeMask[v] & 15; next; next &= next - 1) {
                    int u = nxtV[4 * v + __builtin_ctz(next)];
                    if (u != head && (degreeMask[u] >> 4)) { value = 1; break; }
                }
            } else {
                value = mask ? 1 : __builtin_popcount(degreeMask[v] & 15) - 1;
            }
            int i = count++;
            for (; i > 0 && score[i - 1] > value; --i) {
                score[i] = score[i - 1]; dirs[i] = dirs[i - 1];
            }
            score[i] = value; dirs[i] = d;
        }
    }

    void applyDirectionPolicy(int* dirs, int count) {
        if (!directionPolicy || policyCallsLeft <= 0 || count < 2) return;
        --policyCallsLeft;
        int mask = 0;
        for (int i = 0; i < count; ++i) mask |= 1 << dirs[i];
        float score[4]{};
        if (!directionPolicy(moves.data(), (i32)moves.size(), mask, score)) return;
        for (int i = 0; i < count; ++i) if (!std::isfinite(score[dirs[i]])) return;
        std::stable_sort(dirs, dirs + count, [&](int a, int b) { return score[a] > score[b]; });
    }

    // =======================================================================
    // DFS 主循环
    // =======================================================================
    // stampSize：本状态（端点 (x,y)）可达集大小 —— 由父节点的 bfsReach（或 solve 的
    // 起点洪泛）算出并随递归传入，用于"级联断连"门控（见剪枝 2b）。
    bool timeExpired() {
        return timedOut || (deadline != Clock::time_point::max() && (timedOut = Clock::now() >= deadline));
    }

    bool explore(int x, int y, int stampSize, int onlyDir = -1,
                 int prefixKey = -1, uint64_t deepKey = 0, int treeParent = -1, int treeDir = -1) {
        if (timeExpired()) return false;
        if (sliceLimit && nodes - sliceStart >= sliceLimit) {
            // A prefix longer than a slice cannot be replayed from the root within a
            // slice. For such a prefix, start the next slice without unwinding the stack.
            if (productionTree && (i64)moves.size() >= sliceLimit) startTreeSlice();
            else { sliceHit = true; return false; }
        }
        if (nodeBudget > 0 && nodes >= nodeBudget) { budgetHit = true; return false; }
        nodes++;
        int treeNode = -1;
        if (treeParent >= 0) {
            if (treeDir < 0) {
                treeNode = 0;
                if (searchTree.empty()) searchTree.push_back({});
                else ++treeReplays;
            } else {
                treeNode = searchTree[treeParent][treeDir];
                if (treeNode == 0) {
                    treeNode = addTreeNode();
                    searchTree[treeParent][treeDir] = treeNode;
                } else {
                    ++treeReplays;
                }
            }
        }
        int headV = vid(x, y, h);
#ifdef USTCER_TRAIN_ORDER
        sampleState(x, y, stampSize);
#endif

        // ---- 剪枝 1：端点处的强制边分析（每步都做，开销 O(度)）----
        // 端点挂着未覆盖强制边 ⇒ 下一步唯一；另一端已占用 ⇒ 死；
        // 两条不同的强制边 ⇒ 无法两全 ⇒ 死。
        int forced = -1;
        for (int r : reqAtV[headV]) {
            if (cov[r]) continue;
            int other = req[r].va == headV ? req[r].vb : req[r].va;
            if (occ[other]) return false;
            if (forced == -1) forced = other;
            else if (forced != other) return false;
        }
        int dirs[4], nDirs = 0;
        if (degreeMode == DEGREE_DYNAMIC && (degreeMask[headV] >> 4))
            forced = nxtV[headV * 4 + __builtin_ctz((unsigned)degreeMask[headV] >> 4)];
        if (forced >= 0) {                             // 被强制边拴住：只有一个孩子
            int fx = xOf[forced], fy = yOf[forced];
            dirs[nDirs++] = (fx == x + 1) ? 0 : (fx == x - 1) ? 2 : (fy == y + 1) ? 1 : 3;
        } else if (randSeed) {                         // 实验钩子：Fisher-Yates + xorshift
            for (int i = 0; i < 4; i++) dirs[i] = i;
            for (int i = 3; i > 0; i--) {
                u32 r = randSeed;
                r ^= r << 13; r ^= r >> 17; r ^= r << 5;
                randSeed = r;
                int j = (int)(r % (u32)(i + 1));
                std::swap(dirs[i], dirs[j]);
            }
            nDirs = 4;
        } else {                                       // 启发顺序：右 下 左 上
            dirs[nDirs++] = 0; dirs[nDirs++] = 1; dirs[nDirs++] = 2; dirs[nDirs++] = 3;
            orderCandidates(headV, dirs, nDirs, searchOrder);
            applyDirectionPolicy(dirs, nDirs);
        }
        if (labelDepth >= 0) {
            const int depth = (int)moves.size();
            if (depth < labelDepth) {
                onlyDir = labelPrefix[depth];
            } else {
                // Suspend prefix replay during each independent, budgeted subtree search.
                const int savedDepth = labelDepth;
                labelDepth = -1;
                const i64 savedNodes = nodes, savedBudget = nodeBudget;
                const bool savedHit = budgetHit;
                for (int i = 0; i < nDirs; ++i) {
                    const int d = dirs[i];
                    if (!(degreeMask[headV] & (1u << d))) continue;
                    nodes = 0; nodeBudget = labelBudget; budgetHit = false;
                    bool found = explore(x, y, stampSize, d);
                    labelStatus[d] = found ? 1 : budgetHit ? -3 : 0;
                    if (found) {
                        labelLength[d] = (i32)solution.size();
                        std::copy(solution.begin(), solution.end(), labelWitness + d * nv);
                        solution.clear();
                    }
                }
                labelDepth = savedDepth;
                nodes = savedNodes; nodeBudget = savedBudget; budgetHit = savedHit;
                labelReady = true;
                return false;
            }
        }
        if (tracePath) {
            const auto depth = (int)moves.size();
            if (!nDirs || depth >= traceLength) return false;
            unsigned mask = 0;
            for (int i = 0; i < nDirs; ++i) mask |= 1u << dirs[i];
            mask &= degreeMask[headV] & 15;
            if (!(mask & (1u << tracePath[depth]))) return false;
            auto* row = traceRows + depth * 5;
            row[0] = (u8)mask;
            row[1] = (u8)__builtin_ctz(mask);
            for (int o = 1; o <= 3; ++o) {
                int candidates[4], count = 0;
                orderCandidates(headV, candidates, count, o);
                for (int i = 0; i < count; ++i) if (mask & (1u << candidates[i])) {
                    row[o + 1] = (u8)candidates[i]; break;
                }
            }
            dirs[0] = tracePath[depth]; nDirs = 1;
        }
#ifdef USTCER_TRAIN_ORDER
        if (probeDir >= 0 && moves.size() == probeDepth) {
            dirs[0] = probeDir; nDirs = 1;
        }
#endif
        unsigned local = 15;
        if (degreeMode == DEGREE_STATIC) if (unsigned pairs = diagonalAt(headV)) local = diagonalExits(headV, pairs);
        for (int i = 0; i < nDirs; i++) {
            int d = dirs[i], nx, ny, e;
            if (onlyDir >= 0 && d != onlyDir) continue;
            if (!(local & (1u << d))) continue;
            if (degreeMode == DEGREE_DYNAMIC && !(degreeMask[headV] & (1u << d))) continue;
            if (treeNode >= 0 && searchTree[treeNode][d] < 0) { ++deadPrefixHits; continue; }
            TreeBranch treeBranch{*this, treeNode, d};
            int childKey = prefixKey < 0 ? -1 : 4 * prefixKey + d + 1;
            if (childKey >= deadPrefixSlots) childKey = -1;
            u8* slot = childKey < 0 ? nullptr : &deadPrefixes[childKey];
            if (slot && *slot) { ++deadPrefixHits; continue; }
            uint64_t nextDeep = 0, *deepSlot = nullptr;
            if (deepKey && moves.size() < 24) {
                nextDeep = (deepKey << 2) | d;
                // Mix high prefix bits into the table index. Equality still uses the full key.
                uint64_t mix = (nextDeep ^ (nextDeep >> 23)) * UINT64_C(0x9E3779B97F4A7C15);
                deepSlot = &deepDead[(mix ^ (mix >> 32)) & (deepSlots - 1)];
                if (*deepSlot == nextDeep) { ++deadPrefixHits; continue; }
            }
            CacheDead cacheDead{slot, deepSlot, nextDeep, *this};
            if (!tryMove(x, y, d, nx, ny, e)) continue;
            const size_t glueFrom = glueLog.size();
            if (!applyMove(d, nx, ny, e)) continue;
            DegreeRollback rollback{*this, degreeLog.size(), degreeRequired};
            if (degreeMode == DEGREE_DYNAMIC && !degreeAdvance<true>(headV, nx * W + ny, d, glueFrom)) {
                undoMove(nx, ny, e);
                continue;
            }

            if (nx == w && ny == h) {
                // 出口角 (w,h)：格点不可重访，走到这里只能立刻出口，
                // 其它走法都再也回不到终点。
                bool ok = finish();
                if (ok) {
                    solution = moves;
                    solution.push_back(0);             // 补上跨出棋盘的一步（answer 格式）
                }
                undoMove(nx, ny, e);
                if (ok) {
                    cacheDead.keepLive();
                    treeBranch.parent = -1;
                    return true;
                }
                continue;
            }

            // ---- 剪枝 2（出口可达，每步都做，只花一次廉价 BFS）----
            // 出口角 (w,h) 一旦不在端点可达区内（被自身路径/封锁边隔断），
            // 任何延续都到不了终点；同时可达集也是下面定型判定的输入。
            if (!bfsReach(nx, ny) || !checkCuts<true>(nx * W + ny, (int)moves.size())
                || !possibleRegionPairs((int)moves.size())) {
                undoMove(nx, ny, e);
                continue;
            }
            // ---- 剪枝 2b（强制边全局必达，见 reqStranded）。动态剩余图已做检查；
            // 其它模式沿用触发门控：每步可达集
            // 只会因"刚占用的那个格点"而缩小；恰好少 1 = 无级联断连，任何未覆盖
            // 强制边端点的可达性都没变，无需扫描；少 ≥2 = 有格点口袋合拢
            // （级联），此刻才做一次 O(强制边数) 的扫描。----
            int childStamp = reachSize;
            if (childStamp <= stampSize - 2 && reqStranded()) {
                undoMove(nx, ny, e);
                continue;
            }
            // ---- 剪枝 3（封闭区域，仅当"端点从矩形内部到达矩形边界"时
            // 才会围出新区域，见文件头注释；此时验证新封闭区域）----
            bool good = true;
            if (onFrame(nx, ny, w, h) && !onFrame(x, y, w, h)) {
                good = closureScan();
            }
            if (good && explore(nx, ny, childStamp, -1, childKey, nextDeep, treeNode, d)) {
                undoMove(nx, ny, e);
                cacheDead.keepLive();
                treeBranch.parent = -1;
                return true;
            }
            undoMove(nx, ny, e);
            if (timedOut || sliceHit || budgetHit) return false;
        }
        return false;
    }

    bool prepareRoot() {
        occ[0] = 1;                                    // 起点 (0,0)（矩形边界角）
        moves.clear();
        solution.clear();
        if (!bfsReach(0, 0)) return false;             // 起点处出口已不可达 ⇒ 无解
        if (reqStranded()) return false;               // 起点处已有强制边永远走不到 ⇒ 无解
        if (!checkCuts<false>(0, 0)) return false;
        if (!possibleRegionPairs(0)) return false;
        return true;
    }

    bool solve() {
        return prepareRoot() && explore(0, 0, reachSize);
    }
};

const int Solver::DX[4] = {1, 0, -1, 0};
const int Solver::DY[4] = {0, 1, 0, -1};

static Solver::Clock::time_point deadlineAfter(Solver::Clock::time_point start, double seconds) {
    using namespace std::chrono;
    const auto unlimited = Solver::Clock::time_point::max();
    if (seconds <= 0 || seconds >= duration<double>(unlimited - start).count()) return unlimited;
    return start + duration_cast<Solver::Clock::duration>(duration<double>(seconds));
}

// The production continuation entry yields after one slice so callers can interrupt
// between slices without losing the tree. The deadline covers the entire session.
struct TreeSession {
    Solver solver;
    bool ready;
    int rootReach;
    TreeSession(i32 w, i32 h, const u8* ct, const u8* cs, const i32* colors, const i32* road, i32 nr,
                const i32* blocked, i32 nb, i64 maxNodes, double seconds, u32 seed, i32 degreeMode,
                Solver::Clock::time_point start)
        : solver(w, h, ct, cs, colors), ready(false), rootReach(0) {
        solver.degreeMode = static_cast<DegreeMode>(degreeMode);
        solver.productionTree = true;
        solver.sliceSeed = seed;
        solver.sliceLimit = 1500;
        solver.nodeBudget = maxNodes;
        solver.deadline = deadlineAfter(start, seconds);
        ready = !solver.timeExpired() && solver.build(nr, road, nb, blocked) && solver.prepareRoot();
        rootReach = solver.reachSize;
    }
};

DLLEXPORT i32 solve_tree_start(i32 w, i32 h, const u8* ct, const u8* cs, const i32* colors, const i32* road, i32 nr,
                              const i32* blocked, i32 nb, i64 maxNodes, double seconds, u32 seed,
                              i32 degreeMode, void** handle) {
    const auto start = Solver::Clock::now();
    if (!handle) return -1;
    *handle = nullptr;
    if (!ct || !cs || !colors || w < 1 || h < 1 || w > 64 || h > 64 || nr < 0 || nb < 0
        || (nr && !road) || (nb && !blocked) || maxNodes < 0 || seconds < 0 || !std::isfinite(seconds)
        || degreeMode < DEGREE_OFF || degreeMode > DEGREE_DYNAMIC) return -1;
    try {
        *handle = new TreeSession(w, h, ct, cs, colors, road, nr, blocked, nb, maxNodes, seconds, seed, degreeMode, start);
        return 2;  // continue via solve_tree_step
    } catch (const std::bad_alloc&) { return -4; }
}

DLLEXPORT i32 solve_tree_step(void* handle, u8* out, i32 cap, i32* len, i64* nodes, i64* slices) {
    if (!handle || !out || !len || !nodes || !slices) return -1;
    auto& session = *static_cast<TreeSession*>(handle);
    auto& sv = session.solver;
    *len = 0; *nodes = sv.nodes; *slices = sv.slices;
    if (sv.timeExpired() || (sv.nodeBudget > 0 && sv.nodes >= sv.nodeBudget)) return -3;
    if (!session.ready) return 0;
    bool found;
    sv.sliceHit = false;
    sv.startTreeSlice();
    try {
        found = sv.explore(0, 0, session.rootReach, -1, -1, 0, 0);
    } catch (const std::bad_alloc&) { return -4; }
    *nodes = sv.nodes; *slices = sv.slices;
    if (sv.timeExpired() || sv.budgetHit) return -3;
    if (!found) return sv.sliceHit ? 2 : 0;
    if ((i32)sv.solution.size() > cap) return -2;
    *len = (i32)sv.solution.size();
    std::memcpy(out, sv.solution.data(), sv.solution.size());
    return 1;
}

DLLEXPORT void solve_tree_free(void* handle) { delete static_cast<TreeSession*>(handle); }
