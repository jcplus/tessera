// Who sits for the hair stand, and the cuts she is given one after another.
const FACE = { archetype: "biped", params: { sex: 1, age: 17, height: 1.62, weight: 0.36, female_base: 1, base_face: 1, hair: 0.95, head: 1, sleeves: 0, dress: 0, hat: 0, pack: 0, groomed: 1 }, colors: { shirt: 0x3d4652, trousers: 0x30343b, shoes: 0x2c2624, skin: 0xf0d3bd, eyes: 0x2c6f72, hair: 0x6f5848 } };
export const LOOKS = [FACE];
export const CUTS = [
  { name: "绘制 · 短发", cut: { style: "tufts", length: 0.2, density: 0.9, volume: 0.3, wave: 0.05, fringe: 0.42, stiff: 0.6, clump: 0.8, part: -0.2, color: 0x7a5a48 } },
  { name: "绘制 · 长发", cut: { style: "tufts", length: 0.55, density: 0.9, volume: 0.4, wave: 0.12, fringe: 0.45, stiff: 0.55, clump: 0.8, part: 0.1, color: 0x51608f } },
  { name: "绘制 · 双马尾", cut: { style: "tufts", tie: "twin", length: 0.6, density: 0.9, volume: 0.35, wave: 0.15, fringe: 0.45, stiff: 0.6, clump: 0.7, part: 0, color: 0xd9b26a } },
  { name: "自然 · 直长发", cut: { style: "strands", length: 0.45, density: 1, volume: 0.3, wave: 0.12, fringe: 0, stiff: 0.45, clump: 0.5, part: 0.3, color: 0x4a2f20 } },
  { name: "自然 · 卷发", cut: { style: "strands", length: 0.36, density: 1, volume: 0.65, wave: 0.5, curl: 0.7, fringe: 0, stiff: 0.5, clump: 0.7, part: 0.3, color: 0x8a5a30 } },
  { name: "自然 · 马尾", cut: { style: "strands", tie: "tail", length: 0.5, density: 1, volume: 0.2, wave: 0.2, fringe: 0.45, stiff: 0.6, clump: 0.55, part: 0, color: 0x1d1714 } },
  { name: "自然 · 短发", cut: { style: "strands", length: 0.12, density: 1, volume: 0.45, wave: 0.2, fringe: 0.3, stiff: 0.7, clump: 0.6, part: 0.4, color: 0xb08a55 } },
];
