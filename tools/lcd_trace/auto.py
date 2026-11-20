"""Decode a set of lcdtest photos into an LCD map, with no hand-picked corners.

  auto.py OUT PHOTO ... (in frame order; see src/lcdtest.c)
  auto.py OUT --first N PHOTO ...   when the set starts at frame N instead of 0

Every photo is lined up on the all-on photo by matching features over the whole board, so
hand-held shots are fine. A pixel belongs to a segment if the all-on photo is clearly darker
there than the brightest any photo got. Its COM is the darkest of the four com photos, and
each bit of its SEG number comes from whichever of segbitN and its inverse is darker, so no
threshold is guessed. Writes OUT/map.png (each region labelled COM.SEG), OUT/cells.json
and OUT/aligned/ for checking. Needs opencv-python-headless and numpy.
"""
import json
import os
import sys

import cv2
import numpy as np

FRAMES = (["off", "all"] + [f"com{c}" for c in range(4)]
          + [f"segbit{b}" for b in range(6)] + [f"nsegbit{b}" for b in range(6)])
WIDTH = 2000  # photos are scaled to this width first


def load(path):
    img = cv2.imread(path)
    if img is None:
        sys.exit(f"can't read {path}")
    return cv2.resize(img, (WIDTH, round(img.shape[0] * WIDTH / img.shape[1])), interpolation=cv2.INTER_AREA)


def enhance(img):
    return cv2.createCLAHE(3.0, (8, 8)).apply(cv2.cvtColor(img, cv2.COLOR_BGR2GRAY))


def align(photos, ref_name):
    """Warp every photo onto the reference photo's pixels."""
    sift = cv2.SIFT_create(8000)
    ref = photos[ref_name]
    kr, dr = sift.detectAndCompute(enhance(ref), None)
    matcher = cv2.BFMatcher()
    out = {}
    for name, img in photos.items():
        if name == ref_name:
            out[name] = img
            continue
        kp, de = sift.detectAndCompute(enhance(img), None)
        good = [a for a, b in matcher.knnMatch(de, dr, k=2) if a.distance < 0.75 * b.distance]
        src = np.float32([kp[m.queryIdx].pt for m in good])
        dst = np.float32([kr[m.trainIdx].pt for m in good])
        hom, inliers = cv2.findHomography(src, dst, cv2.RANSAC, 3.0)
        print(f"{name:8s} matches {len(good):5d} inliers {int(inliers.sum()):5d}")
        out[name] = cv2.warpPerspective(img, hom, (ref.shape[1], ref.shape[0]), flags=cv2.INTER_LINEAR)
    return out


def refine(aligned, ref_name, box):
    """A second pass on the LCD crop alone, where the shapes that matter are."""
    x0, y0, x1, y1 = box
    sift = cv2.SIFT_create(4000)
    ref = aligned[ref_name][y0:y1, x0:x1]
    kr, dr = sift.detectAndCompute(enhance(ref), None)
    matcher = cv2.BFMatcher()
    out = {}
    for name, img in aligned.items():
        crop = img[y0:y1, x0:x1]
        if name == ref_name:
            out[name] = crop
            continue
        kp, de = sift.detectAndCompute(enhance(crop), None)
        good = [a for a, b in matcher.knnMatch(de, dr, k=2) if a.distance < 0.8 * b.distance]
        src = np.float32([kp[m.queryIdx].pt for m in good])
        dst = np.float32([kr[m.trainIdx].pt for m in good])
        near = np.linalg.norm(src - dst, axis=1) < 15
        if near.sum() >= 12:
            hom, _ = cv2.findHomography(src[near], dst[near], cv2.RANSAC, 1.5)
            crop = cv2.warpPerspective(crop, hom, (ref.shape[1], ref.shape[0]), flags=cv2.INTER_LINEAR)
        out[name] = crop
    return out


def normalise(img):
    """Divide out uneven lighting: each pixel over the bright background around it."""
    g = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY).astype(np.float32)
    h, w = g.shape
    small = cv2.resize(g, (w // 8, h // 8), interpolation=cv2.INTER_AREA)
    bg = cv2.GaussianBlur(cv2.dilate(small, np.ones((9, 9), np.uint8)), (0, 0), 4)
    return g / np.maximum(cv2.resize(bg, (w, h), interpolation=cv2.INTER_LINEAR), 1)


def main():
    args = sys.argv[1:]
    if len(args) < 3:
        sys.exit(__doc__)
    out_dir, args = args[0], args[1:]
    first = 0
    if args[0] == "--first":
        first, args = int(args[1]), args[2:]
    names = FRAMES[first:first + len(args)]
    os.makedirs(f"{out_dir}/aligned", exist_ok=True)
    photos = {n: load(p) for n, p in zip(names, args)}

    aligned = align(photos, "all")
    # Every LCD segment flips between each segbit photo and its inverse; a moving hand or a
    # change of light doesn't do that in all six pairs. So take the smallest flip of the pairs.
    gray = {n: cv2.GaussianBlur(cv2.cvtColor(img, cv2.COLOR_BGR2GRAY), (5, 5), 0).astype(np.float32)
            for n, img in aligned.items()}
    pairs = [(f"segbit{b}", f"nsegbit{b}") for b in range(6)
             if f"segbit{b}" in gray and f"nsegbit{b}" in gray]
    flips = np.min([np.abs(gray[a] - gray[b]) for a, b in pairs], 0)
    dark = (flips > 30).astype(np.uint8)
    dark = cv2.morphologyEx(dark, cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
    # The LCD is the biggest cluster of segments: close the gaps between them and take it.
    blob = cv2.dilate(dark, np.ones((41, 41), np.uint8))
    n, lab, st, _ = cv2.connectedComponentsWithStats(blob)
    if n < 2:
        sys.exit("found no pixels that flip in every segbit pair: check the frame order and LCD drive")
    big =1 + int(np.argmax(st[1:, 4]))
    x, y, w, h = st[big][:4]
    box = (max(x - 20, 0), max(y - 20, 0), x + w + 20, y + h + 20)
    print("LCD box", box)

    crops = refine(aligned, "all", box)
    for name, img in crops.items():
        cv2.imwrite(f"{out_dir}/aligned/{FRAMES.index(name):02d}_{name}.png", img)
    norm = {n: normalise(img) for n, img in crops.items()}
    bright = np.max(np.stack(list(norm.values())), 0)
    depth = bright - norm["all"]
    seg_px = depth > 0.25
    # How dark each frame is at each pixel, as a fraction of the all-on darkening.
    lit = {n: (bright - v) / np.maximum(depth, 1e-3) for n, v in norm.items()}

    com = np.argmax(np.stack([lit[f"com{c}"] for c in range(4)], -1), -1)
    com_margin = np.sort(np.stack([lit[f"com{c}"] for c in range(4)], -1), -1)
    com_margin = com_margin[..., -1] - com_margin[..., -2]
    seg = np.zeros(com.shape, np.int32)
    bit_margin = np.full(com.shape, 9.0, np.float32)
    for b in range(6):
        on, off = lit.get(f"segbit{b}"), lit.get(f"nsegbit{b}")
        if on is None and off is None:
            continue
        if on is None:
            on = 1 - off
        if off is None:
            off = 1 - on
        seg |= (on > off).astype(np.int32) << b
        bit_margin = np.minimum(bit_margin, np.abs(on - off))
    good = seg_px & (com_margin > 0.3) & (bit_margin > 0.3)

    code = np.where(good, com * 64 + seg + 1, 0)
    hh, ww = code.shape
    vis = cv2.cvtColor(cv2.cvtColor(crops["all"], cv2.COLOR_BGR2GRAY), cv2.COLOR_GRAY2BGR) // 3 + 170
    rng = np.random.RandomState(7)
    cells = []
    for u in np.unique(code):
        if u == 0:
            continue
        m = (code == u).astype(np.uint8)
        k, lab, st, cen = cv2.connectedComponentsWithStats(m, connectivity=8)
        parts = [i for i in range(1, k) if st[i][4] >= 15]
        area = sum(int(st[i][4]) for i in parts)
        if area < 40:
            continue
        c, s = (u - 1) // 64, (u - 1) % 64
        colour = tuple(int(v) for v in rng.randint(0, 200, 3))
        for i in parts:
            vis[lab == i] = colour
        big_part = max(parts, key=lambda i: st[i][4])
        cx, cy = cen[big_part]
        x, y, w, h = (int(v) for v in st[big_part][:4])
        cells.append(dict(com=int(c), seg=int(s), area=area, x=x, y=y, w=w, h=h,
                          cx=round(float(cx) / ww, 4), cy=round(float(cy) / hh, 4)))
    for cell in cells:
        t = f"{cell['com']}.{cell['seg']}"
        p = (int(cell["cx"] * ww) - 14, int(cell["cy"] * hh) + 4)
        cv2.putText(vis, t, p, 0, 0.38, (255, 255, 255), 3, cv2.LINE_AA)
        cv2.putText(vis, t, p, 0, 0.38, (0, 0, 0), 1, cv2.LINE_AA)
    cv2.imwrite(f"{out_dir}/map.png", vis)
    cells.sort(key=lambda c: (c["seg"], c["com"]))
    json.dump(cells, open(f"{out_dir}/cells.json", "w"), indent=0)
    used = sorted({c["seg"] for c in cells})
    print(f"segment pixels {int(seg_px.sum())}, decoded {int(good.sum())}; {len(cells)} cells on SEG lines {used}")


if __name__ == "__main__":
    main()
