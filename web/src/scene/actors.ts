// The ball with its shadow, as the VGA console drew it: a yellow ball drawn
// larger than life over a black shadow straight below it. Players are in
// player.ts.

import * as THREE from 'three';
import { BALL_DRAW_R_M } from '../game/constants';
import { COLORS, setFromGame } from './coords';

const SHADOW_LIFT = 0.006;

export class BallActor {
  readonly group = new THREE.Group();
  private readonly ball: THREE.Mesh;
  private readonly shadow: THREE.Mesh;

  constructor() {
    this.ball = new THREE.Mesh(
      new THREE.SphereGeometry(BALL_DRAW_R_M, 20, 14),
      new THREE.MeshLambertMaterial({ color: COLORS.ball, emissive: 0x333300 }),
    );
    // The shadow straight below the ball: its distance from the ball shows the height
    this.shadow = new THREE.Mesh(
      new THREE.CircleGeometry(BALL_DRAW_R_M, 20),
      new THREE.MeshBasicMaterial({ color: COLORS.shadow, transparent: true, opacity: 0.7, depthWrite: false }),
    );
    this.shadow.rotation.x = -Math.PI / 2;
    this.group.add(this.ball, this.shadow);
  }

  place(x: number, y: number, z: number): void {
    setFromGame(this.ball, x, y, z);
    setFromGame(this.shadow, x, y, SHADOW_LIFT);
  }
}
