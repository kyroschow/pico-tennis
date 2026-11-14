// The Three.js scene: renderer, the camera matched to the old VGA view,
// lights, court, net, ball and players.

import * as THREE from 'three';
import { CAM_FOLLOW_M, CAM_FOLLOW_TAU_S, CAM_TILT_DEG, CAM_Y, CAM_Z, FOCAL_PX, VGA_ROWS } from '../game/constants';
import type { Snapshot } from '../game/sim';
import { anglesTo, bodyCenter, racketPose, swingAngles, type Angles } from '../pose';
import { BallActor } from './actors';
import { COLORS, toThree } from './coords';
import { buildCourt } from './court';
import { buildNet } from './net';
import { PlayerActor } from './player';

// The VGA projection used FOCAL_PX pixels of focal length on a 480-row
// screen, so this vertical field of view frames the court the same way
const VERTICAL_FOV_DEG = 2 * Math.atan(VGA_ROWS / 2 / FOCAL_PX) * 180 / Math.PI;

const lerp = (a: number, b: number, t: number): number => a + (b - a) * t;

// Height to keep in view above the far player's feet: the head circle (top at
// 1.72 m) and a racket held high, plus a little
const FAR_HEAD_M = 2.1;
// Smoothing time constants: the racket (the stroke is already smooth; this
// only softens jumps, e.g. a new point), and the grip changing sides
const RACKET_TAU_S = 0.02;
const GRIP_SIDE_TAU_S = 0.1;

export class TennisScene {
  readonly renderer: THREE.WebGLRenderer;
  private readonly scene = new THREE.Scene();
  private readonly camera: THREE.PerspectiveCamera;
  private readonly ball = new BallActor();
  private readonly players = [new PlayerActor(COLORS.player1), new PlayerActor(COLORS.player2)];
  private camY = CAM_Y;
  private camTilt = CAM_TILT_DEG;
  // Racket side per player: +1 forehand (their right), -1 backhand, sliding between
  private readonly gripSide = [1, 1];
  // Each player's last planned contact, as stroke angles, kept for the follow-through
  private readonly contactAngles: Angles[] = [{ az: 90, el: 0 }, { az: 90, el: 0 }];

  constructor(private readonly container: HTMLElement) {
    this.renderer = new THREE.WebGLRenderer({ antialias: true });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    container.appendChild(this.renderer.domElement);

    this.camera = new THREE.PerspectiveCamera(VERTICAL_FOV_DEG, 4 / 3, 0.1, 200);
    this.camera.position.copy(toThree(0, CAM_Y, CAM_Z));
    this.camera.rotation.x = -CAM_TILT_DEG * Math.PI / 180;

    this.scene.background = new THREE.Color(COLORS.surround);
    this.scene.add(new THREE.HemisphereLight(0xffffff, 0x445544, 1.6));
    const sun = new THREE.DirectionalLight(0xffffff, 1.4);
    sun.position.set(-6, 15, 8);
    this.scene.add(sun);

    this.scene.add(
      buildCourt(), buildNet(), this.ball.group,
      ...this.players.map((p) => p.group), ...this.players.map((p) => p.racket.group),
    );

    this.resize();
    new ResizeObserver(() => this.resize()).observe(container);
  }

  /**
   * Place everything between two simulation steps (alpha 0 = prev, 1 = curr).
   * dtS is the time since the last update, for the camera's smoothing.
   */
  update(prev: Snapshot, curr: Snapshot, alpha: number, dtS: number): void {
    const ball = {
      x: lerp(prev.ball.x, curr.ball.x, alpha),
      y: lerp(prev.ball.y, curr.ball.y, alpha),
      z: lerp(prev.ball.z, curr.ball.z, alpha),
    };
    this.ball.place(ball.x, ball.y, ball.z);
    const dt = Math.min(dtS, 0.25);

    // Camera, smoothed so it eases instead of jumping:
    //  - back with the near player when they'd leave the bottom of the view;
    //  - tilted up a little when the far player backs up, so their head stays
    //    below the top edge (the VGA framing has it just inside at the baseline)
    const k = 1 - Math.exp(-dt / CAM_FOLLOW_TAU_S);
    const nearY = lerp(prev.playerY[0], curr.playerY[0], alpha);
    const farY = lerp(prev.playerY[1], curr.playerY[1], alpha);
    this.camY += (Math.min(CAM_Y, nearY - CAM_FOLLOW_M) - this.camY) * k;
    const headAngle = Math.atan2(CAM_Z - FAR_HEAD_M, farY - this.camY) * 180 / Math.PI;
    this.camTilt += (Math.min(CAM_TILT_DEG, headAngle + VERTICAL_FOV_DEG / 2) - this.camTilt) * k;
    this.camera.position.copy(toThree(0, this.camY, CAM_Z));
    this.camera.rotation.x = -this.camTilt * Math.PI / 180;

    // Players and their strokes: ready, take-back, forward swing to the
    // planned contact, follow-through. (Following a connected remote's IMU
    // comes with PKT_POSE; until then every racket plays this stroke.)
    const kSide = 1 - Math.exp(-dt / GRIP_SIDE_TAU_S);
    const kRacket = 1 - Math.exp(-dt / RACKET_TAU_S);
    for (let p = 0; p < 2; p++) {
      const x = lerp(prev.playerX[p], curr.playerX[p], alpha);
      const y = lerp(prev.playerY[p], curr.playerY[p], alpha);
      const side = curr.forehand[p] ? 1 : -1;
      this.gripSide[p] += (side - this.gripSide[p]) * kSide;
      const center = bodyCenter(x, y);
      // Aim the stroke at where the ball will be met, seen from where the player is now
      const contact = curr.contact[p];
      if (contact) this.contactAngles[p] = anglesTo(p, center, contact, side);
      const a = prev.swingTau[p], b = curr.swingTau[p];
      const tau = a !== null && b !== null && b >= a ? lerp(a, b, alpha) : b;
      const angles = swingAngles(tau, this.contactAngles[p], curr.volley[p]);
      this.players[p].update(x, y, racketPose(p, center, this.gripSide[p], angles), kRacket);
    }
  }

  render(): void {
    this.renderer.render(this.scene, this.camera);
  }

  private resize(): void {
    const w = Math.max(1, this.container.clientWidth);
    const h = Math.max(1, this.container.clientHeight);
    this.renderer.setSize(w, h, false);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
  }
}
