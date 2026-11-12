// The net: posts, a light-blue mesh of strands, and the white tape sagging
// from the posts to the center height, as the VGA console drew it.

import * as THREE from 'three';
import { NET_H_CENTER, NET_H_POST, NET_Y, POST_X } from '../game/constants';
import { COLORS, toThree } from './coords';

// Spacing of the vertical mesh strands
const STRAND_M = 1.0;
const TAPE_H = 0.05;
const POST_R = 0.04;

// Height of the tape at x: it sags linearly from the posts to the center
const tapeHeight = (x: number): number => NET_H_CENTER + (NET_H_POST - NET_H_CENTER) * Math.abs(x) / POST_X;

export function buildNet(): THREE.Group {
  const group = new THREE.Group();

  // Mesh strands: vertical ones offset half a spacing so none covers the
  // center service line, plus three horizontal ones following the sag
  const pts: THREE.Vector3[] = [];
  for (let k = 0; (k + 0.5) * STRAND_M < POST_X; k++) {
    for (const s of [-1, 1]) {
      const x = s * (k + 0.5) * STRAND_M;
      pts.push(toThree(x, NET_Y, 0), toThree(x, NET_Y, tapeHeight(x)));
    }
  }
  for (let i = 1; i <= 3; i++) {
    const f = i / 4;
    pts.push(toThree(-POST_X, NET_Y, f * NET_H_POST), toThree(0, NET_Y, f * NET_H_CENTER));
    pts.push(toThree(0, NET_Y, f * NET_H_CENTER), toThree(POST_X, NET_Y, f * NET_H_POST));
  }
  group.add(new THREE.LineSegments(
    new THREE.BufferGeometry().setFromPoints(pts),
    new THREE.LineBasicMaterial({ color: COLORS.netMesh }),
  ));

  // A faint fill so the net reads as a surface, not just lines
  const fillShape = new THREE.Shape([
    new THREE.Vector2(-POST_X, 0), new THREE.Vector2(POST_X, 0),
    new THREE.Vector2(POST_X, NET_H_POST), new THREE.Vector2(0, NET_H_CENTER),
    new THREE.Vector2(-POST_X, NET_H_POST),
  ]);
  const fill = new THREE.Mesh(
    new THREE.ShapeGeometry(fillShape),
    new THREE.MeshBasicMaterial({ color: 0x000000, transparent: true, opacity: 0.18, side: THREE.DoubleSide, depthWrite: false }),
  );
  fill.position.copy(toThree(0, NET_Y, 0));
  group.add(fill);

  const white = new THREE.MeshLambertMaterial({ color: COLORS.line });

  // Tape: one thin box from each post top to the center
  for (const s of [-1, 1]) {
    const a = toThree(s * POST_X, NET_Y, NET_H_POST);
    const b = toThree(0, NET_Y, NET_H_CENTER);
    const len = a.distanceTo(b);
    const tape = new THREE.Mesh(new THREE.BoxGeometry(len, TAPE_H, 0.02), white);
    tape.position.copy(a.clone().add(b).multiplyScalar(0.5));
    tape.rotation.z = Math.atan2(b.y - a.y, b.x - a.x);
    group.add(tape);
  }

  // Posts
  for (const s of [-1, 1]) {
    const post = new THREE.Mesh(new THREE.CylinderGeometry(POST_R, POST_R, NET_H_POST, 12), white);
    post.position.copy(toThree(s * POST_X, NET_Y, NET_H_POST / 2));
    group.add(post);
  }

  return group;
}
