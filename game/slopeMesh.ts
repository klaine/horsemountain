/**
 * A lattice of heights drawn with as few triangles as show its shape (asked: "Could the terrain be somehow triangle optimized after
 * first carving it with 1m or 2m lattice? In a way that keepa detail where it matters the most"): each square tile of it begun as two
 * triangles, and each halved, from its right angle to the middle of its long side, wherever the land stands further from it than is
 * allowed; so that a ledge or a crest has every point of the lattice, and an open snowfield a few large triangles. (The way of Evans,
 * Kirkpatrick and Townsend's right-triangulated networks, as Agafonkin's MARTINI goes about it.) Within a tile no two triangles meet
 * but at their corners, so there are no cracks; between two tiles there may be, no deeper than what is allowed, which skirts hide.
 */

/** How many squares of the lattice a tile is across: a power of two. */
export const FIT_TILE = 128;
type Fit = (
  i0: number, j0: number, within: number, height: (i: number, j: number) => number, drawn: (i: number, j: number) => boolean,
  emit: (ai: number, aj: number, bi: number, bj: number, ci: number, cj: number) => void, side: (ai: number, aj: number, bi: number, bj: number) => void,
) => boolean;

/** What cuts tiles `T` squares across (a power of two): with what it works in, kept from tile to tile. */
function fitter(T: number): Fit {
  const G = T + 1, TRIANGLES = T * T * 2 - 2, PARENTS = TRIANGLES - T * T;

  /** The two ends of each triangle's long side, from the largest to the smallest: the same for every tile, so worked out once. */
  let ends: Uint8Array | null = null;
  const endsOf = (): Uint8Array => {
    if (ends) return ends;
    ends = new Uint8Array(TRIANGLES * 4);
    for (let i = 0; i < TRIANGLES; i++) {
      let id = i + 2, ax = 0, ay = 0, bx = 0, by = 0, cx = 0, cy = 0;
      if (id & 1) bx = by = cx = T; else ax = ay = cy = T;
      while ((id >>= 1) > 1) {
        const mx = (ax + bx) >> 1, my = (ay + by) >> 1;
        if (id & 1) { bx = ax; by = ay; ax = cx; ay = cy; } else { ax = bx; ay = by; bx = cx; by = cy; }
        cx = mx; cy = my;
      }
      ends[i * 4] = ax; ends[i * 4 + 1] = ay; ends[i * 4 + 2] = bx; ends[i * 4 + 3] = by;
    }
    return ends;
  };

  const heights = new Float32Array(G * G), off = new Float32Array(G * G), open = new Uint8Array(T * T);

  /**
   * The triangles of the tile whose first corner is (`i0`, `j0`): `height` gives the lattice's heights, `drawn` whether a square of it is
   * drawn (a square that is not, and all about it, is cut to single squares, and left out), `within` how far, in metres, the land may
   * stand from its triangles. Each is given to `emit` by its corners' places in the lattice, facing up; and each side of one that lies on
   * the tile's edge or against a square not drawn to `side`. False if nothing of the tile is drawn.
   */
  return (i0, j0, within, height, drawn, emit, side) => {
    let any = false;
    off.fill(0);
    for (let j = 0; j < T; j++) for (let i = 0; i < T; i++) {
      const is = drawn(i0 + i, j0 + j);
      open[j * T + i] = is ? 1 : 0;
      if (is) any = true;
      else { const k = j * G + i; off[k] = off[k + 1] = off[k + G] = off[k + G + 1] = Infinity; }
    }
    if (!any) return false;
    for (let j = 0; j < G; j++) for (let i = 0; i < G; i++) heights[j * G + i] = height(i0 + i, j0 + j);
    const at = endsOf();
    for (let i = TRIANGLES - 1; i >= 0; i--) {
      const ax = at[i * 4], ay = at[i * 4 + 1], bx = at[i * 4 + 2], by = at[i * 4 + 3], mx = (ax + bx) >> 1, my = (ay + by) >> 1, m = my * G + mx;
      const far = Math.abs((heights[ay * G + ax] + heights[by * G + bx]) / 2 - heights[m]);
      // (No land at one of the three: cut on down, to where the squares say what is drawn.)
      let most = Math.max(off[m], far === far ? far : Infinity);
      if (i < PARENTS) {
        const cx = mx + my - ay, cy = my + ax - mx;
        most = Math.max(most, off[((ay + cy) >> 1) * G + ((ax + cx) >> 1)], off[((by + cy) >> 1) * G + ((bx + cx) >> 1)]);
      }
      off[m] = most;
    }
    const isOpen = (i: number, j: number) => i >= 0 && j >= 0 && i < T && j < T && open[j * T + i] === 1;
    const edge = (ax: number, ay: number, bx: number, by: number) => {
      if (ax !== bx && ay !== by) return;
      const x = Math.min(ax, bx), y = Math.min(ay, by);
      if (ax === bx ? x === 0 || x === T || !isOpen(x - 1, y) || !isOpen(x, y) : y === 0 || y === T || !isOpen(x, y - 1) || !isOpen(x, y)) side(i0 + ax, j0 + ay, i0 + bx, j0 + by);
    };
    const cut = (ax: number, ay: number, bx: number, by: number, cx: number, cy: number) => {
      const mx = (ax + bx) >> 1, my = (ay + by) >> 1;
      if (Math.abs(ax - cx) + Math.abs(ay - cy) > 1 && off[my * G + mx] > within) { cut(cx, cy, ax, ay, mx, my); cut(bx, by, cx, cy, mx, my); return; }
      // (The square it lies in, if it is of one: by its least corner. A larger one lies in drawn squares only, or it had been cut.)
      if (!isOpen(Math.min(ax, bx, cx), Math.min(ay, by, cy))) return;
      // (Turned to face up, as the lattice's own squares are: x across, z down it.)
      if ((bx - ax) * (cy - ay) - (by - ay) * (cx - ax) > 0) emit(i0 + ax, j0 + ay, i0 + cx, j0 + cy, i0 + bx, j0 + by);
      else emit(i0 + ax, j0 + ay, i0 + bx, j0 + by, i0 + cx, j0 + cy);
      edge(ax, ay, bx, by); edge(bx, by, cx, cy); edge(cx, cy, ax, ay);
    };
    cut(0, 0, T, T, T, 0);
    cut(T, T, 0, 0, 0, T);
    return true;
  };
}

export const fitTile = fitter(FIT_TILE);
/** The same for a tile a quarter as far across: a piece of the country at sixteen metres under each of its finer tiles (`slopeTiles.ts`). */
export const FIT_SMALL = 32, fitSmall = fitter(FIT_SMALL);
