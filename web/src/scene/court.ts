// Court surface, lines and surroundings, as the VGA console drew them.

import * as THREE from 'three';
import { COURT_L, HALF_W_DOUBLES, HALF_W_SINGLES, NET_Y, SERVICE_D } from '../game/constants';
import { COLORS, toThree } from './coords';

const LINE_W = 0.06;      // painted line width, m
const LINE_LIFT = 0.004;  // above the court surface, to avoid z-fighting

/** A flat painted line on the court from (x0, y0) to (x1, y1) in game coordinates. */
function courtLine(x0: number, y0: number, x1: number, y1: number, material: THREE.Material): THREE.Mesh {
  const a = toThree(x0, y0, LINE_LIFT);
  const b = toThree(x1, y1, LINE_LIFT);
  const len = a.distanceTo(b);
  const mesh = new THREE.Mesh(new THREE.PlaneGeometry(len + LINE_W, LINE_W), material);
  mesh.rotation.x = -Math.PI / 2;                                // lie flat
  mesh.rotation.z = -Math.atan2(b.z - a.z, b.x - a.x);           // along a -> b
  mesh.position.copy(a.add(b).multiplyScalar(0.5));
  return mesh;
}

export function buildCourt(): THREE.Group {
  const group = new THREE.Group();

  const surround = new THREE.Mesh(
    new THREE.PlaneGeometry(200, 200),
    new THREE.MeshBasicMaterial({ color: COLORS.surround }),
  );
  surround.rotation.x = -Math.PI / 2;
  surround.position.copy(toThree(0, COURT_L / 2, -0.01));
  group.add(surround);

  const court = new THREE.Mesh(
    new THREE.PlaneGeometry(2 * HALF_W_DOUBLES, COURT_L),
    new THREE.MeshBasicMaterial({ color: COLORS.court }),
  );
  court.rotation.x = -Math.PI / 2;
  court.position.copy(toThree(0, COURT_L / 2, 0));
  group.add(court);

  const white = new THREE.MeshBasicMaterial({ color: COLORS.line });
  const lines: [number, number, number, number][] = [
    [-HALF_W_DOUBLES, 0, HALF_W_DOUBLES, 0],                      // baselines
    [-HALF_W_DOUBLES, COURT_L, HALF_W_DOUBLES, COURT_L],
    [0, NET_Y - SERVICE_D, 0, NET_Y + SERVICE_D],                 // center service line
    [0, 0, 0, 0.3],                                               // center marks
    [0, COURT_L, 0, COURT_L - 0.3],
  ];
  for (const s of [-1, 1]) {
    lines.push([s * HALF_W_DOUBLES, 0, s * HALF_W_DOUBLES, COURT_L]);                    // doubles sidelines
    lines.push([s * HALF_W_SINGLES, 0, s * HALF_W_SINGLES, COURT_L]);                    // singles sidelines
    lines.push([-HALF_W_SINGLES, NET_Y + s * SERVICE_D, HALF_W_SINGLES, NET_Y + s * SERVICE_D]); // service lines
  }
  for (const [x0, y0, x1, y1] of lines) group.add(courtLine(x0, y0, x1, y1, white));

  return group;
}
