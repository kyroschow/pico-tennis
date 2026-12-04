// How the console reads a swing's direction from gyro X at its peak, for the
// dashboard's labels. Mirrors firmware/game/game_const.h (AIM_DEADBAND_DPS) and
// aim_side() in firmware/game/movement.c: change them together.
// ################## BEGIN AI-GENERATED CODE ##################
export const AIM_DEADBAND_DPS = 100;

/** -1 to the player's left (gyro X positive), +1 to their right, 0 straight */
export function aimSide(aimDps: number): number {
  return aimDps > AIM_DEADBAND_DPS ? -1 : aimDps < -AIM_DEADBAND_DPS ? 1 : 0;
}
// ################### END AI-GENERATED CODE ###################
