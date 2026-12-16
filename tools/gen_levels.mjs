// Packs the three Worldfight levels (seed 7) for direct flash mapping:
//   per level (0x200000 bytes):
//     cells    : 1024x1024 15-bit cells (h6 | mat5<<6 | thick3<<11 | shaded<<14),
//                16x16 tiles, 480 B/tile (0x1E0000)
//     mipCells : 256x256 15-bit cells as raw little-endian uint16 (0x20000),
//                copied to RAM at runtime for direct indexing
// Blob is flashed at 0x1F0000 (0x600000 bytes, ends at 0x7F0000).
import { buildWorld, WORLD_SIZE, CLOUD_BASE, SUN_X, SUN_Y } from '/home/roy/gitrepo/github/sprite-stack-kit/examples/worldfight/src/world.js'
import { writeFileSync } from 'node:fs'

const LEVEL_BYTES = 0x200000
const CELLS_BYTES = 0x1E0000
const out = Buffer.alloc(LEVEL_BYTES * 3)

function cloudAt(w, x, y) {
  return w.cloudMap[((y & 511) << 9) | (x & 511)]
}

function packCells(base, size, getCell) {
  const tiles = size / 16
  const tileSize = 480
  for (let ty = 0; ty < tiles; ty++) {
    for (let tx = 0; tx < tiles; tx++) {
      const tileOff = base + (ty * tiles + tx) * tileSize
      for (let inner = 0; inner < 256; inner++) {
        const x = tx * 16 + (inner & 15)
        const y = ty * 16 + (inner >> 4)
        const val = getCell(x, y)
        const bit = inner * 15
        const byte = tileOff + (bit >> 3)
        const shift = bit & 7
        const v = val << shift
        out[byte] |= v & 255
        if (byte + 1 < tileOff + tileSize) out[byte + 1] |= (v >> 8) & 255
        if (byte + 2 < tileOff + tileSize) out[byte + 2] |= (v >> 16) & 255
      }
    }
  }
}

function makeVal(w, h, mat, x, y) {
  const thick = cloudAt(w, x, y) & 7
  const lift = CLOUD_BASE - h
  const sx = Math.trunc(x - SUN_X * lift)
  const sy = Math.trunc(y - SUN_Y * lift)
  const shaded = cloudAt(w, sx, sy) > 1 ? 1 : 0
  return (h & 63) | ((mat & 31) << 6) | (thick << 11) | (shaded << 14)
}

for (let level = 0; level < 3; level++) {
  const w = buildWorld(7, { level })
  const base = level * LEVEL_BYTES
  packCells(base, WORLD_SIZE, (x, y) => {
    const src = (y << 10) | x
    return makeVal(w, w.heights[src], w.materials[src], x, y)
  })

  const MIP = 256
  const mh = new Uint8Array(MIP * MIP)
  const mm = new Uint8Array(MIP * MIP)
  for (let my = 0; my < MIP; my++) {
    for (let mx = 0; mx < MIP; mx++) {
      let sum = 0
      const counts = new Array(32).fill(0)
      for (let dy = 0; dy < 4; dy++) {
        const y = my * 4 + dy
        for (let dx = 0; dx < 4; dx++) {
          const x = mx * 4 + dx
          const src = (y << 10) | x
          sum += w.heights[src]
          counts[w.materials[src]]++
        }
      }
      let best = 0
      for (let m = 1; m < 32; m++) if (counts[m] > counts[best]) best = m
      const mi = (my << 8) | mx
      mh[mi] = Math.round(sum / 16) & 63
      mm[mi] = best & 31
    }
  }
  for (let y = 0; y < MIP; y++) {
    for (let x = 0; x < MIP; x++) {
      const mi = (y << 8) | x
      const val = makeVal(w, mh[mi], mm[mi], x * 4 + 2, y * 4 + 2)
      out.writeUInt16LE(val, base + CELLS_BYTES + mi * 2)
    }
  }
}
writeFileSync(new URL('../main/levels.bin', import.meta.url), out)
console.log('levels.bin', out.length)
