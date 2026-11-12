import * as THREE from 'three';

// The game uses x across the court, y along it from the near baseline, z up.
// Three.js uses y up, so (x, y, z) in the game is (x, z, -y) in the scene and
// the far baseline sits at scene z = -23.77.
export const toThree = (x: number, y: number, z: number): THREE.Vector3 => new THREE.Vector3(x, z, -y);

export function setFromGame(obj: THREE.Object3D, x: number, y: number, z: number): void {
  obj.position.set(x, z, -y);
}

// The old VGA console's 16-color palette, so the first 3D version looks the same
export const COLORS = {
  surround: 0x006400,  // DARK_GREEN
  court: 0x0000ff,     // BLUE
  line: 0xffffff,      // WHITE
  netMesh: 0x87cefa,   // LIGHT_BLUE
  ball: 0xffff00,      // YELLOW
  shadow: 0x000000,    // BLACK
  player1: 0xff0000,   // RED
  player2: 0xffa500,   // ORANGE
} as const;
