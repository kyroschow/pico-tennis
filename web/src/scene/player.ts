// A player: two spheres in the player's color, a body and a head, a racket
// held out from the body (racket.ts), and a blob shadow.

import * as THREE from 'three';
import { BODY_CENTER_H, BODY_R, type RacketPose } from '../pose';
import { setFromGame } from './coords';
import { Racket } from './racket';

const HEAD_R = 0.22, HEAD_H = 1.5;   // radius, height of the center (m)
const SHADOW_LIFT = 0.006;

export class PlayerActor {
  /** Placed at the player's feet */
  readonly group = new THREE.Group();
  readonly racket = new Racket();

  constructor(color: number) {
    const material = new THREE.MeshLambertMaterial({ color });
    const body = new THREE.Mesh(new THREE.SphereGeometry(BODY_R, 32, 20), material);
    body.position.y = BODY_CENTER_H;
    const head = new THREE.Mesh(new THREE.SphereGeometry(HEAD_R, 24, 16), material);
    head.position.y = HEAD_H;

    const shadow = new THREE.Mesh(
      new THREE.CircleGeometry(BODY_R * 0.9, 24),
      new THREE.MeshBasicMaterial({ color: 0x000000, transparent: true, opacity: 0.35, depthWrite: false }),
    );
    shadow.rotation.x = -Math.PI / 2;
    shadow.position.y = SHADOW_LIFT;

    this.group.add(shadow, body, head);
  }

  /** Feet at (x, y); the racket at pose (game frame), with smoothing step k */
  update(x: number, y: number, pose: RacketPose, k: number): void {
    setFromGame(this.group, x, y, 0);
    // The racket lives in the scene, not the player group: its pose is in world coordinates
    this.racket.place(pose, k);
  }
}
