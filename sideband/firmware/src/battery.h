/*******************************************************************************
 * battery.h - the panel's own pack, read off IO5.
 *
 * Not to be confused with SysInfo::battery in link.h, which is the Bluetooth
 * headset's charge as reported by the desktop. This one is local: an ADC pin,
 * a divider, and a curve measured on this board.
 *
 * Everything here rests on two measurements rather than the schematic, which
 * is wrong about this circuit in several places - see the notes in
 * battery.cpp and ../../JC4827W543/CLAUDE.md.
 ******************************************************************************/
#pragma once
#include <stdint.h>

void battery_begin();

// Sample and smooth. Call from loop(); it throttles itself.
void battery_poll();

// 0-100, or -1 before the first reading has settled.
//
// Only meaningful on battery. While the cable is in, charge current lifts the
// cell well above where the discharge curve says that voltage belongs -
// measured at about 190 mV, which is the difference between reading 4% and
// reading 30%. Callers show battery_charging() instead of a number.
int8_t battery_percent();

// True while the pack is being charged. Derived, not sensed: the charger
// offers no status line to the ESP32 at all.
bool battery_charging();

// True once the charger has reached its constant-voltage point. The one thing
// about a charging pack that the voltage does say reliably: that it is done.
bool battery_full();

// Cell millivolts, smoothed. For logging and the system page.
uint16_t battery_millivolts();
