// The racket: a rectangle (the handle) and an oval (the head), drawn larger
// than life like the ball. Its origin is the grip; the head points along
// local +y and the string bed faces local +z. Dimensions are in pose.ts, so
// the sim knows how far the racket reaches.

import * as THREE from 'three';
import { HANDLE_L, HEAD_L, HEAD_W, RACKET_DRAW_SCALE, type RacketPose } from '../pose';
import { setFromGame, toThree } from './coords';

const HANDLE_W = 0.035, HANDLE_D = 0.02;
const RIM = 0.12;   // rim thickness, as a fraction of the head's half-size
const FRAME_COLOR = 0x1a1a1a;
const STRINGS_COLOR = 0xffffff;

export class Racket {
  readonly group = new THREE.Group();
  private readonly target = new THREE.Quaternion();
  private readonly basis = new THREE.Matrix4();
  private readonly axisX = new THREE.Vector3();
  private hasPose = false;

  constructor() {
    const frame = new THREE.MeshBasicMaterial({ color: FRAME_COLOR, side: THREE.DoubleSide });
    const handle = new THREE.Mesh(new THREE.BoxGeometry(HANDLE_W, HANDLE_L, HANDLE_D), frame);
    handle.position.y = HANDLE_L / 2;

    // A unit circle and ring, squashed into the oval head
    const strings = new THREE.Mesh(
      new THREE.CircleGeometry(0.5, 40),
      new THREE.MeshBasicMaterial({
        color: STRINGS_COLOR, transparent: true, opacity: 0.7, side: THREE.DoubleSide, depthWrite: false,
      }),
    );
    const rim = new THREE.Mesh(new THREE.RingGeometry(0.5 * (1 - RIM), 0.5, 40), frame);
    for (const m of [strings, rim]) {
      m.scale.set(HEAD_W, HEAD_L, 1);
      m.position.y = HANDLE_L + HEAD_L / 2;
    }

    const body = new THREE.Group();
    body.add(handle, strings, rim);
    body.scale.setScalar(RACKET_DRAW_SCALE);
    this.group.add(body);
  }

  /**
   * Put the grip at pose.grip and turn toward pose (game frame). k is the
   * smoothing step, 0..1: 1 snaps, smaller eases toward the target.
   */
  place(pose: RacketPose, k: number): void {
    setFromGame(this.group, pose.grip.x, pose.grip.y, pose.grip.z);
    // Local +y = long axis, +z = string-bed normal, +x = y × z
    const y = toThree(pose.dir.x, pose.dir.y, pose.dir.z);
    const z = toThree(pose.normal.x, pose.normal.y, pose.normal.z);
    this.axisX.crossVectors(y, z);
    this.basis.makeBasis(this.axisX, y, z);
    this.target.setFromRotationMatrix(this.basis);
    if (!this.hasPose) {
      this.group.quaternion.copy(this.target);
      this.hasPose = true;
    } else {
      this.group.quaternion.slerp(this.target, k);
    }
  }
}
