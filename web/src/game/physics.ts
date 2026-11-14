// One fixed step of ball flight: gravity, the net and the bounce. Shared by
// the simulation and the shot prediction in movement.ts, so a prediction
// matches what actually happens exactly.

import {
  BALL_R, BOUNCE_COEF, BOUNCE_FRICTION, DT, G, NET_DAMPING, NET_H_CENTER, NET_Y, POST_X,
} from './constants';

export interface Vec3 { x: number; y: number; z: number }

export interface BallStep {
  net: boolean;       // hit the net this step (and was knocked back)
  bounced: boolean;   // bounced this step
  bounceVz: number;   // vertical speed just after the bounce
}

/** Advance the ball by DT (semi-implicit Euler, as the original console.c). */
export function stepBall(b: Vec3, v: Vec3): BallStep {
  const prevY = b.y;
  v.z -= G * DT;
  b.x += v.x * DT;
  b.y += v.y * DT;
  b.z += v.z * DT;

  // Net: crossing the net plane below the net height
  let net = false;
  if ((prevY - NET_Y) * (b.y - NET_Y) < 0 && b.z < NET_H_CENTER && Math.abs(b.x) < POST_X) {
    b.y = prevY;
    v.y = -NET_DAMPING * v.y;
    v.x *= NET_DAMPING;
    net = true;
  }

  let bounced = false;
  if (b.z < BALL_R && v.z < 0) {
    b.z = BALL_R;
    v.z = -v.z * BOUNCE_COEF;
    v.x *= BOUNCE_FRICTION;
    v.y *= BOUNCE_FRICTION;
    bounced = true;
  }
  return { net, bounced, bounceVz: v.z };
}
