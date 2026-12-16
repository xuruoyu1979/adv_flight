// Bakes the starter game's world (seed 7) into a flat binary for the firmware.
// Layout:
//   cells    : 1024x1024 uint16 (low byte height, high byte material), 16x16 tiles
//   cloudMap : 512x512  uint8, 16x16 tiles
//   mip      : 256x256 10-bit cells (6-bit height, 4-bit material), LSB first (4x)
//   mip8     : 128x128 10-bit cells, same packing (8x, used while banked)
//   spawnX, spawnY : uint16 LE
import { buildWorld, WORLD_SIZE, CLOUD_SIZE } from '/home/roy/gitrepo/github/sprite-stack-kit/examples/starter/src/world.js'
import { writeFileSync } from 'node:fs'

const w = buildWorld(7)
const cellBytes = WORLD_SIZE * WORLD_SIZE * 2
const cloudBytes = CLOUD_SIZE * CLOUD_SIZE
const MIP = WORLD_SIZE / 4
const mipBytes = MIP * MIP * 10 / 8
const MIP8 = WORLD_SIZE / 8
const mip8Bytes = MIP8 * MIP8 * 10 / 8
const out = Buffer.alloc(cellBytes + cloudBytes + mipBytes + mip8Bytes + 4)
let o = 0
for (let y = 0; y < WORLD_SIZE; y++) {
  for (let x = 0; x < WORLD_SIZE; x++) {
    const src = y * WORLD_SIZE + x
    const idx = (((y >> 4) << 6) | (x >> 4)) * 256 + ((y & 15) << 4) + (x & 15)
    out[o + idx * 2] = w.heights[src]
    out[o + idx * 2 + 1] = w.materials[src]
  }
}
o += cellBytes
for (let y = 0; y < CLOUD_SIZE; y++) {
  for (let x = 0; x < CLOUD_SIZE; x++) {
    const src = y * CLOUD_SIZE + x
    const idx = (((y >> 4) << 5) | (x >> 4)) * 256 + ((y & 15) << 4) + (x & 15)
    out[o + idx] = w.cloudMap[src]
  }
}
o += cloudBytes
// 4x4 downsampled mipmap: mean height, majority material
for (let my = 0; my < MIP; my++) {
  for (let mx = 0; mx < MIP; mx++) {
    let sum = 0
    const counts = new Array(16).fill(0)
    for (let dy = 0; dy < 4; dy++) {
      const y = my * 4 + dy
      for (let dx = 0; dx < 4; dx++) {
        const x = mx * 4 + dx
        const src = y * WORLD_SIZE + x
        sum += w.heights[src]
        counts[w.materials[src]]++
      }
    }
    const mi = my * MIP + mx
    let best = 0
    for (let m = 1; m < 16; m++) if (counts[m] > counts[best]) best = m
    const val = (Math.round(sum / 16) & 63) | ((best & 15) << 6)
    const bit = mi * 10
    for (let b = 0; b < 10; b++) {
      if ((val >> b) & 1) out[o + ((bit + b) >> 3)] |= 1 << ((bit + b) & 7)
    }
  }
}
o += mipBytes
for (let my = 0; my < MIP8; my++) {
  for (let mx = 0; mx < MIP8; mx++) {
    let sum = 0
    const counts = new Array(16).fill(0)
    for (let dy = 0; dy < 8; dy++) {
      const y = my * 8 + dy
      for (let dx = 0; dx < 8; dx++) {
        const x = mx * 8 + dx
        const src = y * WORLD_SIZE + x
        sum += w.heights[src]
        counts[w.materials[src]]++
      }
    }
    const mi = my * MIP8 + mx
    let best = 0
    for (let m = 1; m < 16; m++) if (counts[m] > counts[best]) best = m
    const val = (Math.round(sum / 64) & 63) | ((best & 15) << 6)
    const bit = mi * 10
    for (let b = 0; b < 10; b++) {
      if ((val >> b) & 1) out[o + ((bit + b) >> 3)] |= 1 << ((bit + b) & 7)
    }
  }
}
o += mip8Bytes
out.writeUInt16LE(w.spawnX, o); o += 2
out.writeUInt16LE(w.spawnY, o)
writeFileSync(new URL('../main/world.bin', import.meta.url), out)
console.log('world.bin', out.length, 'spawn', w.spawnX, w.spawnY)
