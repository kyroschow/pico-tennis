// The Three.js scene: renderer, the camera matched to the old VGA view,
// lights, court, net, ball and players.

import * as THREE from 'three';
import { CAM_TILT_DEG, CAM_Y, CAM_Z, FOCAL_PX, VGA_ROWS } from '../game/constants';
import type { Snapshot } from '../game/sim';
import { BallActor, PlayerActor } from './actors';
import { COLORS, toThree } from './coords';
import { buildCourt } from './court';
import { buildNet } from './net';

// The VGA projection used FOCAL_PX pixels of focal length on a 480-row
// screen, so this vertical field of view frames the court the same way
const VERTICAL_FOV_DEG = 2 * Math.atan(VGA_ROWS / 2 / FOCAL_PX) * 180 / Math.PI;

const lerp = (a: number, b: number, t: number): number => a + (b - a) * t;

export class TennisScene {
  readonly renderer: THREE.WebGLRenderer;
  private readonly scene = new THREE.Scene();
  private readonly camera: THREE.PerspectiveCamera;
  private readonly ball = new BallActor();
  private readonly players = [new PlayerActor(0, COLORS.player1), new PlayerActor(1, COLORS.player2)];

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

    this.scene.add(buildCourt(), buildNet(), this.ball.group, ...this.players.map((p) => p.group));

    this.resize();
    new ResizeObserver(() => this.resize()).observe(container);
  }

  /** Place everything between two simulation steps (alpha 0 = prev, 1 = curr). */
  update(prev: Snapshot, curr: Snapshot, alpha: number): void {
    this.ball.place(
      lerp(prev.ball.x, curr.ball.x, alpha),
      lerp(prev.ball.y, curr.ball.y, alpha),
      lerp(prev.ball.z, curr.ball.z, alpha),
    );
    this.players[0].place(lerp(prev.playerX[0], curr.playerX[0], alpha));
    this.players[1].place(lerp(prev.playerX[1], curr.playerX[1], alpha));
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
