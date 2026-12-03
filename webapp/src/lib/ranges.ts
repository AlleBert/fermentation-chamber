// Setpoint ranges, in one place.
//
// These four numbers were written out per component, and the copies disagreed:
// one slider offered 10-40 while the device accepts 15-40, so the UI could offer
// a value the firmware would refuse. The firmware is the authority
// (firmware/include/Config.h: TEMP_MIN/TEMP_MAX/HUMIDITY_MIN/HUMIDITY_MAX), and
// shared/api-contract.json records the same numbers for the contract check.
//
// 0 is not part of either range: it is the documented "disable the loop" value,
// accepted on both transports.

export const TEMP_MIN = 15;
export const TEMP_MAX = 40;
export const HUMIDITY_MIN = 40;
export const HUMIDITY_MAX = 90;

/** True for a value the device accepts: 0 (off) or inside the range. */
export function isValidTemp(value: number): boolean {
    return value < 0.1 || (value >= TEMP_MIN && value <= TEMP_MAX);
}

export function isValidHumidity(value: number): boolean {
    return value < 0.1 || (value >= HUMIDITY_MIN && value <= HUMIDITY_MAX);
}
