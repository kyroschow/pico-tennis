// The ball with its shadow, and the players, as the VGA console drew them:
// a yellow ball drawn larger than life over a black shadow straight below it,
// and placeholder boxes for the players.

import * as THREE from 'three';
import { BALL_DRAW_R_M, HIT_LINE_Y, STAND_OFFSET_Y } from '../game/constants';
import { COLORS, setFromGame } from './coords';

const SHADOW_LIFT = 0.006;
const PLAYER_H = 1.8;
const PLAYER_W = PLAYER_H / 3;
const PLAYER_D = 0.3;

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

export class PlayerActor {
  readonly group = new THREE.Group();

  constructor(private readonly player: number, color: number) {
    const body = new THREE.Mesh(
      new THREE.BoxGeometry(PLAYER_W, PLAYER_H, PLAYER_D),
      new THREE.MeshLambertMaterial({ color }),
    );
    body.position.y = PLAYER_H / 2;
    const shadow = new THREE.Mesh(
      new THREE.CircleGeometry(PLAYER_W * 0.7, 20),
      new THREE.MeshBasicMaterial({ color: COLORS.shadow, transparent: true, opacity: 0.35, depthWrite: false }),
    );
    shadow.rotation.x = -Math.PI / 2;
    shadow.position.y = SHADOW_LIFT;
    this.group.add(body, shadow);
  }

  /** Players stand half a meter behind their own baseline. */
  place(x: number): void {
    setFromGame(this.group, x, HIT_LINE_Y[this.player] + STAND_OFFSET_Y[this.player], 0);
  }
}
